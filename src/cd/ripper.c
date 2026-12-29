#define _GNU_SOURCE
#include "ripper.h"
#include "cdspeed.h"
#include "songdetect.h"
#include "../audio/devices.h"
#include <alsa/asoundlib.h>
#include <cdio/cdio.h>
#include <cdio/audio.h>
#include <cdio/paranoia/cdda.h>
#include <cdio/paranoia/paranoia.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define QMAX 256
struct mm_ripper {
    mm_rip_cfg c;
    mm_cd_disc d;
    int sel[MM_CD_MAX_TRACKS];
    pthread_t th;
    pthread_mutex_t mu;
    mm_enc_opts next_enc; int has_next;
    int pipe[2];
    mm_rip_event q[QMAX]; int qh, qn;
    volatile int stop, cancel, running;
};
void mm_naming_defaults(mm_naming *n)
{
    memset(n, 0, sizeof *n);
    const char *h = getenv("HOME");
    const char *xm = getenv("XDG_MUSIC_DIR");
    if (xm && *xm) snprintf(n->dir, sizeof n->dir, "%s", xm);
    else snprintf(n->dir, sizeof n->dir, "%s/Music", h ? h : ".");
    n->sub_artist = n->sub_album = 1;
    snprintf(n->order, sizeof n->order, "ALTN");
    n->use[0] = n->use[1] = 0; n->use[2] = 1; n->use[3] = 1;
    snprintf(n->sep, sizeof n->sep, " - ");
}
static void safe(char *dst, size_t n, const char *s)
{
    size_t k = 0;
    while (*s == '.' || *s == ' ') s++;
    for (; *s && k + 1 < n; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch < 32 || ch == '/' || ch == '\\') dst[k++] = '-';
        else if (ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') dst[k++] = '_';
        else dst[k++] = (char)ch;
    }
    while (k && (dst[k - 1] == ' ' || dst[k - 1] == '.')) k--;
    dst[k] = 0;
    if (!k) snprintf(dst, n, "_");
}
void mm_rip_path(const mm_naming *n, const mm_cd_disc *d, int i, const char *ext, char *out, size_t outn)
{
    const mm_cd_track *t = &d->t[i];
    const char *artist = t->artist[0] ? t->artist : d->artist;
    char a[256], l[256], ti[256], num[16], part[256];
    safe(a, sizeof a, artist[0] ? artist : "Unknown Artist");
    safe(l, sizeof l, d->album[0] ? d->album : "Unknown Album");
    safe(ti, sizeof ti, t->title[0] ? t->title : "Track");
    snprintf(num, sizeof num, "%02d", t->num);
    size_t k = (size_t)snprintf(out, outn, "%s", n->dir);
    while (k > 1 && out[k - 1] == '/') out[--k] = 0;
    if (n->sub_artist && k < outn) k += (size_t)snprintf(out + k, outn - k, "/%s", a);
    if (n->sub_album && k < outn) k += (size_t)snprintf(out + k, outn - k, "/%s", l);
    char name[1024] = "";
    size_t nk = 0;
    for (const char *o = n->order; *o; o++) {
        int idx = *o == 'A' ? 0 : *o == 'L' ? 1 : *o == 'T' ? 2 : *o == 'N' ? 3 : -1;
        if (idx < 0 || !n->use[idx]) continue;
        const char *v = idx == 0 ? a : idx == 1 ? l : idx == 2 ? ti : num;
        snprintf(part, sizeof part, "%s", v);
        if (nk && nk < sizeof name) nk += (size_t)snprintf(name + nk, sizeof name - nk, "%s", n->sep);
        if (nk < sizeof name) nk += (size_t)snprintf(name + nk, sizeof name - nk, "%s", part);
    }
    if (!nk) snprintf(name, sizeof name, "%s", ti);
    if (k < outn) snprintf(out + k, outn - k, "/%s.%s", name, ext);
}
int mm_mkdirs_for(const char *path)
{
    char p[1100];
    snprintf(p, sizeof p, "%s", path);
    char *sl = strrchr(p, '/');
    if (!sl) return 0;
    *sl = 0;
    for (char *s = p + 1; *s; s++) {
        if (*s != '/') continue;
        *s = 0;
        if (mkdir(p, 0755) && errno != EEXIST) return -1;
        *s = '/';
    }
    if (mkdir(p, 0755) && errno != EEXIST) return -1;
    return 0;
}
static void emit(mm_ripper *r, const mm_rip_event *e)
{
    pthread_mutex_lock(&r->mu);
    if (r->qn == QMAX) {
        r->qh = (r->qh + 1) % QMAX; r->qn--;
    }
    r->q[(r->qh + r->qn) % QMAX] = *e;
    r->qn++;
    pthread_mutex_unlock(&r->mu);
    char b = 1;
    ssize_t w = write(r->pipe[1], &b, 1);
    (void)w;
}
int mm_rip_poll(mm_ripper *r, mm_rip_event *ev)
{
    char drain[64];
    while (read(r->pipe[0], drain, sizeof drain) > 0) {}
    pthread_mutex_lock(&r->mu);
    int got = r->qn > 0;
    if (got) { *ev = r->q[r->qh]; r->qh = (r->qh + 1) % QMAX; r->qn--; }
    pthread_mutex_unlock(&r->mu);
    return got;
}
int mm_rip_fd(const mm_ripper *r) { return r->pipe[0]; }
int mm_rip_running(const mm_ripper *r) { return r->running; }
void mm_rip_stop(mm_ripper *r) { r->stop = 1; }
void mm_rip_set_encoder(mm_ripper *r, const mm_enc_opts *enc)
{
    pthread_mutex_lock(&r->mu);
    r->next_enc = *enc; r->has_next = 1;
    pthread_mutex_unlock(&r->mu);
}
void mm_rip_cancel(mm_ripper *r) { r->cancel = 1; }
static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9; }
static void unique_path(char *p, size_t n)
{
    if (access(p, F_OK)) return;
    char base[1024], ext[32] = "";
    snprintf(base, sizeof base, "%s", p);
    char *dot = strrchr(base, '.'), *sl = strrchr(base, '/');
    if (dot && (!sl || dot > sl)) { snprintf(ext, sizeof ext, "%s", dot); *dot = 0; }
    for (int i = 2; i < 1000; i++) {
        snprintf(p, n, "%.900s (%d)%s", base, i, ext);
        if (access(p, F_OK)) return;
    }
}
static int analog_open(mm_ripper *r, snd_pcm_t **pcm, char *err, size_t errn)
{
    const char *dev = r->c.capture[0] ? r->c.capture : "default";
    mm_alsa_select_input(dev, r->c.analog_input);
    int rc = snd_pcm_open(pcm, dev, SND_PCM_STREAM_CAPTURE, 0);
    if (rc >= 0) rc = snd_pcm_set_params(*pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 44100, 1, 500000);
    if (rc < 0) {
        snprintf(err, errn, "%.100s: the recording input cannot be opened (%.100s)", dev, snd_strerror(rc));
        if (*pcm) snd_pcm_close(*pcm);
        *pcm = NULL;
        return -1;
    }
    return 0;
}
static int analog_read(snd_pcm_t *pcm, int16_t *buf, int frames)
{
    for (int n = 0; n < frames; ) {
        snd_pcm_sframes_t k = snd_pcm_readi(pcm, buf + 2 * n, (snd_pcm_uframes_t)(frames - n));
        if (k < 0 && snd_pcm_recover(pcm, (int)k, 1) < 0) return -1;
        if (k > 0) n += (int)k;
    }
    return 0;
}
static void *rip_thread(void *u)
{
    mm_ripper *r = u;
    mm_rip_event e;
    CdIo_t *cdio = cdio_open(r->c.dev, DRIVER_UNKNOWN);
    cdrom_drive_t *drv = cdio && !r->c.analog ? cdio_cddap_identify_cdio(cdio, CDDA_MESSAGE_FORGETIT, NULL) : NULL;
    snd_pcm_t *pcm = NULL;
    char err[256] = "";
    if (!cdio || (!r->c.analog && (!drv || cdio_cddap_open(drv))) || (r->c.analog && analog_open(r, &pcm, err, sizeof err))) {
        memset(&e, 0, sizeof e);
        e.kind = MM_RIP_EV_FINISHED; e.track = -1;
        if (err[0]) snprintf(e.msg, sizeof e.msg, "%s", err);
        else snprintf(e.msg, sizeof e.msg, "%.200s: cannot open the drive for audio extraction", r->c.dev);
        if (drv) cdio_cddap_close_no_free_cdio(drv);
        if (cdio) cdio_destroy(cdio);
        r->running = 0;
        emit(r, &e);
        return NULL;
    }
    cdrom_paranoia_t *par = NULL;
    if (!r->c.analog) {
        mm_cd_speed_result sr;
        int ok = mm_cd_set_speed(cdio, r->c.speed, &sr) == 0;
        par = cdio_paranoia_init(drv);
        cdio_paranoia_modeset(par, r->c.paranoia ? (PARANOIA_MODE_FULL ^ PARANOIA_MODE_NEVERSKIP) : PARANOIA_MODE_DISABLE);
    }
    int done = 0;
    for (int i = 0; i < r->d.ntracks && !r->stop && !r->cancel; i++) {
        if (!r->sel[i] || !r->d.t[i].audio) continue;
        const mm_cd_track *t = &r->d.t[i];
        pthread_mutex_lock(&r->mu);
        if (r->has_next) { r->c.enc = r->next_enc; r->has_next = 0; }
        pthread_mutex_unlock(&r->mu);
        char path[1024];
        mm_rip_path(&r->c.naming, &r->d, i, mm_enc_ext(r->c.enc.fmt), path, sizeof path);
        unique_path(path, sizeof path);
        memset(&e, 0, sizeof e);
        e.kind = MM_RIP_EV_TRACK_START; e.track = i;
        e.enc = r->c.enc;
        snprintf(e.path, sizeof e.path, "%s", path);
        emit(r, &e);
        err[0] = 0;
        if (mm_mkdirs_for(path)) {
            e.kind = MM_RIP_EV_TRACK_FAIL;
            snprintf(e.msg, sizeof e.msg, "Unable to create song directory %s", r->c.naming.dir);
            emit(r, &e);
            break;
        }
        mm_tags tags = { 0 };
        snprintf(tags.title, sizeof tags.title, "%s", t->title);
        snprintf(tags.artist, sizeof tags.artist, "%s", t->artist[0] ? t->artist : r->d.artist);
        snprintf(tags.album, sizeof tags.album, "%s", r->d.album);
        snprintf(tags.genre, sizeof tags.genre, "%s", r->d.genre);
        tags.year = r->d.year; tags.track = t->num; tags.ntracks = r->d.ntracks;
        if (r->c.enc.fmt == MM_ENC_WMA) {
            if (r->c.wm_title[0]) snprintf(tags.title, sizeof tags.title, "%s", r->c.wm_title);
            if (r->c.wm_author[0]) snprintf(tags.artist, sizeof tags.artist, "%s", r->c.wm_author);
            snprintf(tags.comment, sizeof tags.comment, "%s", r->c.wm_desc);
            snprintf(tags.rating, sizeof tags.rating, "%s", r->c.wm_rating);
            snprintf(tags.copyright, sizeof tags.copyright, "%s", r->c.wm_copyright);
        }
        mm_encoder *enc = mm_enc_open(path, &r->c.enc, &tags, 44100, 2, err, sizeof err);
        if (!enc) {
            e.kind = MM_RIP_EV_TRACK_FAIL; snprintf(e.msg, sizeof e.msg, "%s", err);
            emit(r, &e);
            break;
        }
        int first = t->lsn, count = t->sectors;
        if (r->c.offset_s > 0 && r->c.offset_s * 75 < count) { first += r->c.offset_s * 75; count -= r->c.offset_s * 75; }
        if (r->c.clip) {
            int s0 = r->c.clip_start_s * 75, len = r->c.clip_len_s * 75;
            if (s0 >= count) s0 = 0;
            first += s0; count -= s0;
            if (len > 0 && len < count) count = len;
        }
        int fail = 0;
        if (pcm) {
            msf_t m0, m1;
            cdio_lsn_to_msf(first, &m0);
            cdio_lsn_to_msf(first + count, &m1);
            snd_pcm_drop(pcm);
            snd_pcm_prepare(pcm);
            if (cdio_audio_play_msf(cdio, &m0, &m1) != DRIVER_OP_SUCCESS) { fail = 1; snprintf(err, sizeof err, "the drive cannot play audio"); }
        } else cdio_paranoia_seek(par, first, SEEK_SET);
        double t0 = now_s(), last = 0;
        long long total = (long long)count * 588;
        int whole = r->c.normalize_pct > 0;
        int16_t *trackbuf = whole && !fail ? malloc((size_t)total * 4) : NULL;
        if (whole && !trackbuf) whole = 0;
        int peak = 0, pkl = 0, pkr = 0;
        for (int s = 0; s < count && !fail; s++) {
            if (r->cancel) break;
            int16_t sec[CDIO_CD_FRAMESIZE_RAW / 2];
            if (pcm) {
                if (analog_read(pcm, sec, 588)) { fail = 1; snprintf(err, sizeof err, "recording input: read error"); break; }
            } else {
                int16_t *buf = cdio_paranoia_read_limited(par, NULL, r->c.paranoia ? (r->c.retries > 0 ? r->c.retries : 20) : 1);
                if (!buf) { fail = 2; snprintf(err, sizeof err, "read error at sector %d", first + s); break; }
                memcpy(sec, buf, sizeof sec);
            }
            long long f0 = (long long)s * 588;
            long long fi = (long long)r->c.fade_in_s * 44100, fo = (long long)r->c.fade_out_s * 44100;
            if (fi > 0 || fo > 0)
                for (int k = 0; k < 588; k++) {
                    long long f = f0 + k;
                    double g = 1.0;
                    if (fi > 0 && f < fi) g = (double)f / (double)fi;
                    if (fo > 0 && total - f < fo) { double g2 = (double)(total - f) / (double)fo; if (g2 < g) g = g2; }
                    if (g < 1.0) { sec[2 * k] = (int16_t)(sec[2 * k] * g); sec[2 * k + 1] = (int16_t)(sec[2 * k + 1] * g); }
                }
            for (int k = 0; k < 1176; k += 2) {
                int a = sec[k] < 0 ? -sec[k] : sec[k], b = sec[k + 1] < 0 ? -sec[k + 1] : sec[k + 1];
                if (a > pkl) pkl = a;
                if (b > pkr) pkr = b;
            }
            if (whole) {
                memcpy(trackbuf + f0 * 2, sec, sizeof sec);
                for (int k = 0; k < 1176; k++) { int v = sec[k] < 0 ? -sec[k] : sec[k]; if (v > peak) peak = v; }
            } else if (mm_enc_write(enc, sec, CDIO_CD_FRAMESIZE_RAW / 4)) { fail = 1; snprintf(err, sizeof err, "write error: %.200s", path); break; }
            double tn = now_s();
            if (tn - last > 0.25 || s == count - 1) {
                last = tn;
                e.kind = MM_RIP_EV_PROGRESS;
                e.pct = (int)((long long)(s + 1) * 100 / count);
                double el = tn - t0;
                e.speed_x10 = el > 0 ? (int)((s + 1) / 75.0 / el * 10.0) : 0;
                e.peak_l = pkl; e.peak_r = pkr; pkl = pkr = 0;
                emit(r, &e);
            }
        }
        if (pcm) cdio_audio_stop(cdio);
        if (whole && !r->cancel && !fail) {
            double g = peak > 0 ? 32767.0 * r->c.normalize_pct / 100.0 / peak : 1.0;
            for (long long k = 0; k < total * 2; k++) {
                double v = trackbuf[k] * g;
                trackbuf[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            for (long long k = 0; k < total && !fail; k += 44100) {
                long n = (long)(total - k < 44100 ? total - k : 44100);
                if (mm_enc_write(enc, trackbuf + k * 2, n)) { fail = 1; snprintf(err, sizeof err, "write error: %.200s", path); }
            }
        }
        free(trackbuf);
        if (fail == 2 && !r->cancel) {
            mm_enc_abort(enc);
            e.kind = MM_RIP_EV_ANALOG_RETRY;
            snprintf(e.msg, sizeof e.msg, "error(%d): %.200s, retry in analog activated.", -1, err);
            emit(r, &e);
            sleep(2);
            if (!r->c.analog_input[0]) snprintf(r->c.analog_input, sizeof r->c.analog_input, "CD");
            if (analog_open(r, &pcm, err, sizeof err)) { e.kind = MM_RIP_EV_TRACK_FAIL; snprintf(e.msg, sizeof e.msg, "%s", err); emit(r, &e); continue; }
            i--;
            continue;
        }
        if (r->cancel || fail) {
            mm_enc_abort(enc);
            if (fail) { e.kind = MM_RIP_EV_TRACK_FAIL; snprintf(e.msg, sizeof e.msg, "%s", err); emit(r, &e); }
            if (r->cancel) break;
            continue;
        }
        if (mm_enc_close(enc)) {
            e.kind = MM_RIP_EV_TRACK_FAIL; snprintf(e.msg, sizeof e.msg, "write error: %.200s", path); emit(r, &e);
            continue;
        }
        done++;
        e.kind = MM_RIP_EV_TRACK_DONE;
        emit(r, &e);
    }
    if (pcm) snd_pcm_close(pcm);
    if (par) cdio_paranoia_free(par);
    if (drv) cdio_cddap_close_no_free_cdio(drv);
    cdio_destroy(cdio);
    memset(&e, 0, sizeof e);
    e.kind = r->cancel ? MM_RIP_EV_CANCELLED : MM_RIP_EV_FINISHED;
    e.track = -1; e.pct = done;
    r->running = 0;
    emit(r, &e);
    return NULL;
}
void mm_rip_capture_name(int source, int num, char *out, size_t n)
{
    snprintf(out, n, source == MM_SRC_MIC ? "mic in track %02d" : source == MM_SRC_MIXER ? "mixer in track %02d" : "line in track %02d", num);
}
typedef struct {
    mm_encoder *enc;
    char path[1024];
    long long frames, skipped;
    int16_t *whole; long long cap;
    int peak;
} cap_song;
static void cap_effects_stream(const mm_rip_cfg *c, int16_t *pcm, int n, long long f0)
{
    long long fi = (long long)c->fade_in_s * 44100;
    if (fi <= 0 || f0 >= fi) return;
    for (int k = 0; k < n; k++) {
        long long f = f0 + k;
        if (f >= fi) break;
        double g = (double)f / (double)fi;
        pcm[2 * k] = (int16_t)(pcm[2 * k] * g); pcm[2 * k + 1] = (int16_t)(pcm[2 * k + 1] * g);
    }
}
static int cap_open(mm_ripper *r, int i, cap_song *sg, char *err, size_t errn)
{
    memset(sg, 0, sizeof *sg);
    pthread_mutex_lock(&r->mu);
    if (r->has_next) { r->c.enc = r->next_enc; r->has_next = 0; }
    pthread_mutex_unlock(&r->mu);
    mm_rip_path(&r->c.naming, &r->d, i, mm_enc_ext(r->c.enc.fmt), sg->path, sizeof sg->path);
    unique_path(sg->path, sizeof sg->path);
    if (mm_mkdirs_for(sg->path)) { snprintf(err, errn, "Unable to create song directory %s", r->c.naming.dir); return -1; }
    mm_tags tags = { 0 };
    snprintf(tags.title, sizeof tags.title, "%s", r->d.t[i].title);
    snprintf(tags.artist, sizeof tags.artist, "%s", r->d.artist);
    snprintf(tags.album, sizeof tags.album, "%s", r->d.album);
    tags.track = r->d.t[i].num;
    sg->enc = mm_enc_open(sg->path, &r->c.enc, &tags, 44100, 2, err, errn);
    return sg->enc ? 0 : -1;
}
static int cap_write(mm_ripper *r, cap_song *sg, int16_t *pcm, int n)
{
    long long off = (long long)r->c.offset_s * 44100;
    if (sg->skipped < off) {
        long long sk = off - sg->skipped < n ? off - sg->skipped : n;
        sg->skipped += sk; pcm += sk * 2; n -= (int)sk;
        if (n <= 0) return 0;
    }
    cap_effects_stream(&r->c, pcm, n, sg->frames);
    int whole = r->c.fade_out_s > 0 || r->c.normalize_pct > 0;
    if (whole) {
        if (sg->frames + n > sg->cap) {
            long long nc = sg->cap ? sg->cap * 2 : 44100LL * 60;
            while (nc < sg->frames + n) nc *= 2;
            int16_t *nb = realloc(sg->whole, (size_t)nc * 4);
            if (!nb) return -1;
            sg->whole = nb; sg->cap = nc;
        }
        memcpy(sg->whole + sg->frames * 2, pcm, (size_t)n * 4);
        for (int k = 0; k < 2 * n; k++) { int v = pcm[k] < 0 ? -pcm[k] : pcm[k]; if (v > sg->peak) sg->peak = v; }
    } else if (mm_enc_write(sg->enc, pcm, n)) return -1;
    sg->frames += n;
    return 0;
}
static int cap_close(mm_ripper *r, cap_song *sg)
{
    int fail = 0;
    if (sg->whole) {
        long long total = sg->frames, fo = (long long)r->c.fade_out_s * 44100;
        double gn = r->c.normalize_pct > 0 && sg->peak > 0 ? 32767.0 * r->c.normalize_pct / 100.0 / sg->peak : 1.0;
        for (long long f = 0; f < total; f++) {
            double g = gn;
            if (fo > 0 && total - f < fo) g *= (double)(total - f) / (double)fo;
            if (g == 1.0) continue;
            for (int ch = 0; ch < 2; ch++) {
                double v = sg->whole[2 * f + ch] * g;
                sg->whole[2 * f + ch] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
        }
        for (long long k = 0; k < total && !fail; k += 44100)
            if (mm_enc_write(sg->enc, sg->whole + k * 2, (long)(total - k < 44100 ? total - k : 44100))) fail = 1;
        free(sg->whole); sg->whole = NULL;
    }
    if (fail) { mm_enc_abort(sg->enc); sg->enc = NULL; return -1; }
    int rc = mm_enc_close(sg->enc);
    sg->enc = NULL;
    return rc;
}
static void *cap_thread(void *u)
{
    mm_ripper *r = u;
    mm_rip_event e;
    memset(&e, 0, sizeof e);
    const char *dev = r->c.capture[0] ? r->c.capture : "default";
    snd_pcm_t *pcm = NULL;
    int rc = snd_pcm_open(&pcm, dev, SND_PCM_STREAM_CAPTURE, 0);
    if (rc >= 0) rc = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 44100, 1, 500000);
    if (rc < 0) {
        e.kind = MM_RIP_EV_FINISHED; e.track = -1;
        snprintf(e.msg, sizeof e.msg, "%.100s: the recording input cannot be opened (%.100s)", dev, snd_strerror(rc));
        if (pcm) snd_pcm_close(pcm);
        r->running = 0;
        emit(r, &e);
        return NULL;
    }
    mm_songdet sd;
    mm_songdet_init(&sd, r->c.asd, r->c.asd_gap_ms, r->c.asd_level);
    static int16_t buf[MM_SD_FRAMES * 2];
    cap_song sg = { 0 };
    int i = 0, open = 0, done = 0, fail = 0, pkl = 0, pkr = 0;
    char err[256] = "";
    double last = 0;
    snd_pcm_uframes_t bsz = 0, psz = 0;
    if (snd_pcm_get_params(pcm, &bsz, &psz) < 0 || psz == 0) psz = MM_SD_FRAMES;
    while (!r->stop && !r->cancel) {
        snd_pcm_sframes_t n = 0;
        while (n < MM_SD_FRAMES && !r->stop && !r->cancel) {
            snd_pcm_sframes_t want = MM_SD_FRAMES - n;
            if ((snd_pcm_uframes_t)want > psz) want = (snd_pcm_sframes_t)psz;
            snd_pcm_sframes_t k = snd_pcm_readi(pcm, buf + 2 * n, (snd_pcm_uframes_t)want);
            if (k < 0) {
                k = snd_pcm_recover(pcm, (int)k, 1);
                if (k < 0) { fail = 1; snprintf(err, sizeof err, "recording input: %.200s", snd_strerror((int)k)); break; }
                continue;
            }
            n += k;
        }
        if (fail) break;
        if (n < MM_SD_FRAMES) {
            if (open && n > 0 && !r->cancel && cap_write(r, &sg, buf, (int)n)) { fail = 1; snprintf(err, sizeof err, "write error: %.200s", sg.path); }
            break;
        }
        int act = mm_songdet_buffer(&sd, buf, (int)n);
        if (act == MM_SD_DROP) continue;
        if (!open) {
            if (cap_open(r, i, &sg, err, sizeof err)) { fail = 1; break; }
            open = 1;
            memset(&e, 0, sizeof e);
            e.kind = MM_RIP_EV_TRACK_START; e.track = i; e.enc = r->c.enc;
            snprintf(e.path, sizeof e.path, "%s", sg.path);
            emit(r, &e);
            last = 0;
        }
        for (int k = 0; k < 2 * (int)n; k += 2) {
            int a = buf[k] < 0 ? -buf[k] : buf[k], b = buf[k + 1] < 0 ? -buf[k + 1] : buf[k + 1];
            if (a > pkl) pkl = a;
            if (b > pkr) pkr = b;
        }
        if (cap_write(r, &sg, buf, (int)n)) { fail = 1; snprintf(err, sizeof err, "write error: %.200s", sg.path); break; }
        double tn = now_s();
        if (tn - last > 0.25 || act == MM_SD_WRITE_END) {
            last = tn;
            memset(&e, 0, sizeof e);
            e.kind = MM_RIP_EV_PROGRESS; e.track = i; e.pct = 0; e.frames = sg.frames;
            e.peak_l = pkl; e.peak_r = pkr; pkl = pkr = 0;
            emit(r, &e);
        }
        if (act == MM_SD_WRITE_END) {
            open = 0;
            memset(&e, 0, sizeof e);
            e.track = i;
            snprintf(e.path, sizeof e.path, "%s", sg.path);
            if (cap_close(r, &sg)) { e.kind = MM_RIP_EV_TRACK_FAIL; snprintf(e.msg, sizeof e.msg, "write error: %.200s", e.path); emit(r, &e); }
            else { e.kind = MM_RIP_EV_TRACK_DONE; emit(r, &e); done++; }
            if (i + 1 >= MM_CD_MAX_TRACKS) break;
            i++;
            r->d.ntracks = i + 1;
            mm_cd_track *t = &r->d.t[i];
            memset(t, 0, sizeof *t);
            t->num = i + 1; t->audio = 1;
            mm_rip_capture_name(r->c.source, t->num, t->title, sizeof t->title);
            memset(&e, 0, sizeof e);
            e.kind = MM_RIP_EV_TRACK_NEW; e.track = i;
            snprintf(e.msg, sizeof e.msg, "%s", t->title);
            emit(r, &e);
            mm_songdet_new_song(&sd);
        }
    }
    snd_pcm_close(pcm);
    if (open) {
        memset(&e, 0, sizeof e);
        e.track = i;
        snprintf(e.path, sizeof e.path, "%s", sg.path);
        if (r->cancel || fail) { free(sg.whole); mm_enc_abort(sg.enc); }
        else if (sg.frames == 0) { free(sg.whole); mm_enc_abort(sg.enc); }
        else if (cap_close(r, &sg)) { e.kind = MM_RIP_EV_TRACK_FAIL; snprintf(e.msg, sizeof e.msg, "write error: %.200s", e.path); emit(r, &e); }
        else { e.kind = MM_RIP_EV_TRACK_DONE; emit(r, &e); done++; }
    }
    if (fail) { memset(&e, 0, sizeof e); e.kind = MM_RIP_EV_TRACK_FAIL; e.track = i; snprintf(e.msg, sizeof e.msg, "%s", err); emit(r, &e); }
    memset(&e, 0, sizeof e);
    e.kind = r->cancel ? MM_RIP_EV_CANCELLED : MM_RIP_EV_FINISHED;
    e.track = -1; e.pct = done;
    r->running = 0;
    emit(r, &e);
    return NULL;
}
mm_ripper *mm_rip_start_capture(const mm_rip_cfg *c, const mm_cd_disc *d, char *err, size_t errn)
{
    mm_ripper *r = calloc(1, sizeof *r);
    if (!r) { snprintf(err, errn, "out of memory"); return NULL; }
    r->c = *c; r->d = *d;
    if (r->d.ntracks < 1) r->d.ntracks = 1;
    r->d.t[0].num = 1; r->d.t[0].audio = 1;
    if (!r->d.t[0].title[0]) mm_rip_capture_name(c->source, 1, r->d.t[0].title, sizeof r->d.t[0].title);
    pthread_mutex_init(&r->mu, NULL);
    if (pipe2(r->pipe, O_NONBLOCK | O_CLOEXEC)) { snprintf(err, errn, "pipe: %m"); free(r); return NULL; }
    r->running = 1;
    if (pthread_create(&r->th, NULL, cap_thread, r)) {
        snprintf(err, errn, "cannot start the recording thread");
        close(r->pipe[0]); close(r->pipe[1]); free(r);
        return NULL;
    }
    return r;
}
mm_ripper *mm_rip_start(const mm_rip_cfg *c, const mm_cd_disc *d, const int *sel, char *err, size_t errn)
{
    int any = 0;
    for (int i = 0; i < d->ntracks; i++) any |= sel[i] && d->t[i].audio;
    if (!any) { snprintf(err, errn, "You must first select a track before starting a recording."); return NULL; }
    mm_ripper *r = calloc(1, sizeof *r);
    r->c = *c; r->d = *d;
    for (int i = 0; i < d->ntracks; i++) r->sel[i] = sel[i];
    pthread_mutex_init(&r->mu, NULL);
    if (pipe2(r->pipe, O_NONBLOCK | O_CLOEXEC)) { snprintf(err, errn, "pipe: %m"); free(r); return NULL; }
    r->running = 1;
    if (pthread_create(&r->th, NULL, rip_thread, r)) {
        snprintf(err, errn, "cannot start the recording thread");
        close(r->pipe[0]); close(r->pipe[1]); free(r);
        return NULL;
    }
    return r;
}
void mm_rip_free(mm_ripper *r)
{
    if (!r) return;
    r->cancel = 1;
    pthread_join(r->th, NULL);
    close(r->pipe[0]); close(r->pipe[1]);
    pthread_mutex_destroy(&r->mu);
    free(r);
}
