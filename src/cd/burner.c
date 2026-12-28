#define _GNU_SOURCE
#include "burner.h"
#include "../audio/decoder.h"
#include <libburn/libburn.h>
#include <libisofs/libisofs.h>
#include <libswresample/swresample.h>
#include <libavutil/channel_layout.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define CD_RATE 44100
#define SECTOR_AUDIO 2352
static pthread_mutex_t g_init_mx = PTHREAD_MUTEX_INITIALIZER;
static int g_inited;
static void lib_init(void)
{
    pthread_mutex_lock(&g_init_mx);
    if (!g_inited) {
        g_inited = burn_initialize() ? 1 : -1;
        if (g_inited > 0) {
            burn_msgs_set_severities("SORRY", "NEVER", "mfmb: libburn: ");
            iso_init();
            iso_set_msgs_severities("SORRY", "NEVER", "mfmb: libisofs: ");
        }
        struct sigaction sa = { 0 };
        sa.sa_handler = SIG_IGN;
        sigaction(SIGPIPE, &sa, NULL);
    }
    pthread_mutex_unlock(&g_init_mx);
}
int mm_burn_scan(mm_burn_drive *out, int max)
{
    lib_init();
    int n = 0;
    struct burn_drive_info *di = NULL;
    unsigned int cnt = 0;
    int sr = 0;
    if (g_inited > 0)
        for (int i = 0; i < 600 && (sr = burn_drive_scan(&di, &cnt)) == 0; i++) usleep(50000);
    if (sr > 0) {
        for (unsigned int i = 0; i < cnt && n < max; i++) {
            if (!di[i].write_cdr && !di[i].write_cdrw) continue;
            char adr[BURN_DRIVE_ADR_LEN] = "";
            if (burn_drive_get_adr(&di[i], adr) <= 0) continue;
            snprintf(out[n].addr, sizeof out[n].addr, "%s", adr);
            snprintf(out[n].name, sizeof out[n].name, "%.20s %.40s (%.80s)", di[i].vendor, di[i].product, adr);
            n++;
        }
        for (unsigned int i = 0; i < cnt; i++) burn_drive_info_forget(&di[i], 0);
        burn_drive_info_free(di);
    }
    return n;
}
int mm_burn_speeds(const char *addr, int *kbs, int max)
{
    lib_init();
    if (g_inited <= 0) return 0;
    struct burn_drive_info *di = NULL;
    char a[300]; snprintf(a, sizeof a, "%s", addr);
    if (burn_drive_scan_and_grab(&di, a, 1) != 1) return 0;
    struct burn_speed_descriptor *sl = NULL;
    int n = 0;
    if (burn_drive_get_speedlist(di[0].drive, &sl) > 0) {
        for (struct burn_speed_descriptor *s = sl; s && n < max; s = s->next) {
            if (s->write_speed <= 0) continue;
            int dup = 0;
            for (int i = 0; i < n; i++) if (kbs[i] == s->write_speed) dup = 1;
            if (!dup) kbs[n++] = s->write_speed;
        }
        burn_drive_free_speedlist(&sl);
    }
    burn_drive_release(di[0].drive, 0);
    burn_drive_info_free(di);
    for (int i = 1; i < n; i++) for (int k = i; k > 0 && kbs[k] > kbs[k - 1]; k--) { int t = kbs[k]; kbs[k] = kbs[k - 1]; kbs[k - 1] = t; }
    return n;
}
typedef struct { mm_decoder *d; SwrContext *swr; } pcm44;
static int pcm_open(pcm44 *p, const char *path)
{
    memset(p, 0, sizeof *p);
    p->d = mm_decoder_open(path);
    if (!p->d) return -1;
    if (p->d->rate != CD_RATE || p->d->channels != 2) {
        AVChannelLayout il, ol;
        av_channel_layout_default(&il, p->d->channels); av_channel_layout_default(&ol, 2);
        if (swr_alloc_set_opts2(&p->swr, &ol, AV_SAMPLE_FMT_S16, CD_RATE, &il, AV_SAMPLE_FMT_S16, p->d->rate, 0, NULL) < 0 || swr_init(p->swr) < 0) {
            swr_free(&p->swr); mm_decoder_close(p->d); p->d = NULL; return -1;
        }
    }
    return 0;
}
static long pcm_read(pcm44 *p, int16_t *out, long max, int *flushed)
{
    enum { CH = 4096 };
    int16_t in[CH * 8];
    for (;;) {
        long want = max < CH ? max : CH;
        if (!p->swr) return p->d->read(p->d, out, want);
        if (*flushed) return 0;
        long got = p->d->read(p->d, in, want / 2 > 0 ? want / 2 : 1);
        if (got < 0) return -1;
        const uint8_t *ip[1] = { (const uint8_t *)in };
        uint8_t *op[1] = { (uint8_t *)out };
        int k = swr_convert(p->swr, op, (int)max, got ? ip : NULL, (int)got);
        if (k < 0) return -1;
        if (got == 0) { if (k == 0) *flushed = 1; return k; }
        if (k > 0) return k;
    }
}
static void pcm_close(pcm44 *p) { swr_free(&p->swr); mm_decoder_close(p->d); p->d = NULL; }
long long mm_burn_audio_frames(const char *path)
{
    mm_decoder *d = mm_decoder_open(path);
    long long f = d && d->total_frames > 0 && d->rate > 0 ? d->total_frames * CD_RATE / d->rate : -1;
    mm_decoder_close(d);
    return f;
}
static int pcm_to_fd(const char *path, int fd, long long bytes, volatile int *cancel)
{
    pcm44 p;
    int16_t buf[4096 * 2];
    if (pcm_open(&p, path)) return -1;
    int flushed = 0, rc = 0;
    long long left = bytes;
    while (left > 0 && !*cancel) {
        long want = (long)(left / 4 < 4096 ? left / 4 : 4096);
        if (want <= 0) break;
        long got = p.d ? pcm_read(&p, buf, want, &flushed) : 0;
        if (got < 0) { rc = -1; break; }
        if (got == 0) { memset(buf, 0, (size_t)want * 4); got = want; }
        const char *b = (const char *)buf;
        size_t n = (size_t)got * 4;
        while (n) { ssize_t w = write(fd, b, n); if (w <= 0) { rc = -1; break; } b += w; n -= (size_t)w; }
        if (rc) break;
        left -= (long long)got * 4;
    }
    pcm_close(&p);
    return *cancel ? -1 : rc;
}
struct mm_burner {
    mm_burn_job j;
    char addr[256];
    pthread_t th, feed_th;
    int pipe[2];
    pthread_mutex_t mu;
    volatile int cancel;
    long long *bytes;
    int *feed_fd; int feeding;
    char **cache;
    struct burn_drive *drive;
};
static void emit(mm_burner *b, const mm_burn_event *e)
{
    pthread_mutex_lock(&b->mu);
    if (write(b->pipe[1], e, sizeof *e) < 0) {}
    pthread_mutex_unlock(&b->mu);
}
static void phase(mm_burner *b, int testing, const char *t)
{
    mm_burn_event e = { MM_BURN_EV_PHASE, testing, 0, 0, 0, 0, 0, "" };
    snprintf(e.text, sizeof e.text, "%s", t);
    emit(b, &e);
}
int mm_burn_fd(const mm_burner *b) { return b->pipe[0]; }
int mm_burn_poll(mm_burner *b, mm_burn_event *ev) { return read(b->pipe[0], ev, sizeof *ev) == (ssize_t)sizeof *ev; }
void mm_burn_cancel(mm_burner *b) { b->cancel = 1; }
static void last_error(char *out, size_t n)
{
    char msg[BURN_MSGS_MESSAGE_LEN], sev[80];
    int code, prio;
    while (burn_msgs_obtain("SORRY", &code, msg, &prio, sev) == 1) snprintf(out, n, "%.380s", msg);
}
static void *feeder(void *arg)
{
    mm_burner *b = arg;
    for (int i = 0; i < b->j.n && !b->cancel; i++) {
        pcm_to_fd(b->j.files[i], b->feed_fd[i], b->bytes[i], &b->cancel);
        close(b->feed_fd[i]); b->feed_fd[i] = -1;
    }
    for (int i = 0; i < b->j.n; i++) if (b->feed_fd[i] >= 0) { close(b->feed_fd[i]); b->feed_fd[i] = -1; }
    return NULL;
}
static struct burn_source *with_fifo(mm_burner *b, struct burn_source *s, int chunk)
{
    if (!s || b->j.cache_mb <= 0) return s;
    int chunks = (int)((long long)b->j.cache_mb * 1048576 / chunk);
    if (chunks < 2) chunks = 2;
    struct burn_source *f = burn_fifo_source_new(s, chunk, chunks, 0);
    burn_source_free(s);
    return f;
}
static struct burn_disc *make_disc(mm_burner *b, char *err, size_t en)
{
    struct burn_disc *disc = burn_disc_create();
    struct burn_session *ses = burn_session_create();
    burn_disc_add_session(disc, ses, BURN_POS_END);
    if (!b->j.data) {
        if (!b->j.hdcache) {
            b->feed_fd = calloc((size_t)b->j.n, sizeof *b->feed_fd);
            for (int i = 0; i < b->j.n; i++) b->feed_fd[i] = -1;
        }
        for (int i = 0; i < b->j.n; i++) {
            struct burn_track *t = burn_track_create();
            burn_track_define_data(t, 0, 0, 1, BURN_AUDIO);
            burn_track_set_byte_swap(t, 0);
            if (i > 0) burn_track_set_pregap_size(t, b->j.gap2 ? 150 : -1, 0);
            struct burn_source *s;
            if (b->j.hdcache) s = burn_file_source_new(b->cache[i], NULL);
            else {
                int pf[2];
                if (pipe2(pf, O_CLOEXEC)) { snprintf(err, en, "Unable to prepare the audio data"); burn_track_free(t); break; }
                b->feed_fd[i] = pf[1];
                s = burn_fd_source_new(pf[0], -1, b->bytes[i]);
            }
            s = with_fifo(b, s, SECTOR_AUDIO);
            if (!s || burn_track_set_source(t, s) != BURN_SOURCE_OK) { snprintf(err, en, "Unable to prepare track %d", i + 1); if (s) burn_source_free(s); burn_track_free(t); break; }
            burn_source_free(s);
            burn_session_add_track(ses, t, BURN_POS_END);
            burn_track_free(t);
        }
    } else {
        IsoImage *img = NULL;
        IsoWriteOpts *wo = NULL;
        struct burn_source *s = NULL;
        if (iso_image_new(b->j.volid[0] ? b->j.volid : "MFMB", &img) < 0 || iso_write_opts_new(&wo, 0) < 0) snprintf(err, en, "Unable to create the CD's file system");
        else {
            iso_write_opts_set_rockridge(wo, 1);
            iso_write_opts_set_joliet(wo, 1);
            iso_write_opts_set_iso_level(wo, 2);
            IsoDir *root = iso_image_get_root(img);
            for (int i = 0; i < b->j.n && !err[0]; i++) {
                const char *base = strrchr(b->j.files[i], '/');
                base = base ? base + 1 : b->j.files[i];
                char name[256];
                snprintf(name, sizeof name, "%s", base);
                int r = (int)ISO_NODE_NAME_NOT_UNIQUE;
                for (int k = 2; r == (int)ISO_NODE_NAME_NOT_UNIQUE && k < 1000; k++) {
                    r = iso_tree_add_new_node(img, root, name, b->j.files[i], NULL);
                    if (r == (int)ISO_NODE_NAME_NOT_UNIQUE) {
                        const char *dot = strrchr(base, '.');
                        int stem = dot ? (int)(dot - base) : (int)strlen(base);
                        snprintf(name, sizeof name, "%.*s (%d)%s", stem, base, k, dot ? dot : "");
                    }
                }
                if (r < 0) snprintf(err, en, "Unable to add the following file to CD:\n\n\t%s", b->j.files[i]);
            }
            if (!err[0] && iso_image_create_burn_source(img, wo, &s) < 0) snprintf(err, en, "Unable to create the CD's file system");
        }
        if (wo) iso_write_opts_free(wo);
        if (img) iso_image_unref(img);
        if (s) {
            s = with_fifo(b, s, 2048);
            struct burn_track *t = burn_track_create();
            burn_track_define_data(t, 0, 0, 1, BURN_MODE1);
            if (burn_track_set_source(t, s) != BURN_SOURCE_OK) snprintf(err, en, "Unable to prepare the data track");
            burn_source_free(s);
            burn_session_add_track(ses, t, BURN_POS_END);
            burn_track_free(t);
        }
    }
    burn_session_free(ses);
    return disc;
}
static int pass(mm_burner *b, int simulate, char *err, size_t en)
{
    struct burn_drive *d = b->drive;
    if (burn_disc_get_status(d) != BURN_DISC_BLANK) {
        int st = burn_disc_get_status(d);
        snprintf(err, en, "%s", st == BURN_DISC_EMPTY ? "You do not have a blank CD in the CD-R drive\nPlease put one in, wait a few moments and try again!"
                                                      : "Music CD in drive is not blank");
        return 0;
    }
    char pn[80] = ""; int prof = 0;
    burn_disc_get_profile(d, &prof, pn);
    int stdio = !strncmp(b->addr, "stdio:", 6);
    if (!b->j.data && !stdio && prof != 0x09 && prof != 0x0a) { snprintf(err, en, "An audio CD needs a CD-R or CD-RW disc (this one: %s)", pn[0] ? pn : "unknown"); return 0; }
    if (!b->j.data && stdio) { snprintf(err, en, "An audio CD cannot be written to an image file"); return 0; }
    phase(b, simulate, b->j.data ? "Preparing data" : "Preparing Audio Data");
    struct burn_disc *disc = make_disc(b, err, en);
    if (err[0]) { burn_disc_free(disc); return 0; }
    struct burn_write_opts *o = burn_write_opts_new(d);
    burn_write_opts_set_perform_opc(o, 0);
    burn_write_opts_set_multi(o, 0);
    burn_write_opts_set_simulate(o, simulate);
    burn_write_opts_set_underrun_proof(o, 1);
    burn_drive_set_speed(d, 0, b->j.speed_kbs);
    char reasons[BURN_REASONS_LEN];
    if (!b->j.data) burn_write_opts_set_write_type(o, BURN_WRITE_SAO, BURN_BLOCK_SAO);
    else if (burn_write_opts_auto_write_type(o, disc, reasons, 0) == BURN_WRITE_NONE) {
        snprintf(err, en, "The disc cannot be written: %.300s", reasons);
        burn_write_opts_free(o); burn_disc_free(disc); return 0;
    }
    if (!b->j.data && !b->j.hdcache) { b->feeding = 1; pthread_create(&b->feed_th, NULL, feeder, b); }
    burn_disc_write(o, disc);
    burn_write_opts_free(o);
    struct burn_progress p;
    int last = -1, last_tr = -1;
    enum burn_drive_status s;
    while ((s = burn_drive_get_status(d, &p)) == BURN_DRIVE_SPAWNING) usleep(100000);
    while ((s = burn_drive_get_status(d, &p)) != BURN_DRIVE_IDLE) {
        if (b->cancel) burn_drive_cancel(d);
        int tracks = p.tracks > 0 ? p.tracks : 1;
        int pm = (int)((p.track + (p.sectors > 0 ? (double)p.sector / p.sectors : 0)) * 1000 / tracks);
        if (pm > 1000) pm = 1000;
        if (s == BURN_DRIVE_WRITING && p.track != last_tr) {
            last_tr = p.track;
            char t[80]; snprintf(t, sizeof t, b->j.data ? "Writing User Data" : "Writing Track %d", p.track + 1);
            phase(b, simulate, t);
        } else if (s == BURN_DRIVE_WRITING_LEADIN && last_tr != -2) { last_tr = -2; phase(b, simulate, "Writing Table Of Contents"); }
        else if (s == BURN_DRIVE_WRITING_PREGAP && last_tr != -3) { last_tr = -3; phase(b, simulate, "Writing Track Gap"); }
        else if ((s == BURN_DRIVE_WRITING_LEADOUT || s == BURN_DRIVE_CLOSING_SESSION) && last_tr != -4) { last_tr = -4; phase(b, simulate, "Close Session Start"); }
        if (pm != last) {
            last = pm;
            mm_burn_event e = { MM_BURN_EV_PROGRESS, simulate, p.track + 1, tracks, pm, 0, 0, "" };
            emit(b, &e);
        }
        usleep(200000);
    }
    int ok = burn_drive_wrote_well(d) && !b->cancel;
    if (!ok && !b->cancel) { last_error(err, en); if (!err[0]) snprintf(err, en, "CD Burning Failed"); }
    burn_disc_free(disc);
    if (b->feeding) { pthread_join(b->feed_th, NULL); b->feeding = 0; free(b->feed_fd); b->feed_fd = NULL; }
    return ok;
}
static int fill_cache(mm_burner *b, char *err, size_t en)
{
    b->cache = calloc((size_t)b->j.n, sizeof *b->cache);
    for (int i = 0; i < b->j.n && !b->cancel; i++) {
        char p[1200];
        snprintf(p, sizeof p, "%s/mfmb-cd-%d-%02d.cdda", b->j.tmpdir, (int)getpid(), i + 1);
        int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) { snprintf(err, en, "The temporary directory you have selected is invalid.\nPlease change the directory and try again."); return 0; }
        b->cache[i] = strdup(p);
        char t[80]; snprintf(t, sizeof t, "Preparing Audio Data (%d of %d)", i + 1, b->j.n);
        phase(b, 0, t);
        int r = pcm_to_fd(b->j.files[i], fd, b->bytes[i], &b->cancel);
        if (close(fd) || r) { if (!b->cancel) snprintf(err, en, "Unexpected failure writing file (disk full?)"); return 0; }
    }
    return !b->cancel;
}
static void *run(void *arg)
{
    mm_burner *b = arg;
    char err[400] = "";
    int ok = 0;
    phase(b, 0, "Preparing CD-ROM Drive...");
    struct burn_drive_info *di = NULL;
    if (g_inited <= 0) snprintf(err, sizeof err, "The CD writing library (libburn) could not start");
    else if (burn_drive_scan_and_grab(&di, b->addr, 1) != 1) snprintf(err, sizeof err, "You can only create a CD if you have a CD-R drive");
    else {
        b->drive = di[0].drive;
        for (int i = 0; i < 50 && burn_disc_get_status(b->drive) == BURN_DISC_UNREADY; i++) usleep(100000);
        if (!b->j.data) {
            b->bytes = calloc((size_t)b->j.n, sizeof *b->bytes);
            for (int i = 0; i < b->j.n && !err[0]; i++) {
                long long f = mm_burn_audio_frames(b->j.files[i]);
                if (f <= 0) snprintf(err, sizeof err, "Missing File: %s", b->j.files[i]);
                b->bytes[i] = f * 4;
            }
            if (!err[0] && b->j.hdcache) fill_cache(b, err, sizeof err);
        }
        if (!err[0] && !b->cancel && b->j.mode != MM_BURN_WRITE) ok = pass(b, 1, err, sizeof err);
        if (!err[0] && !b->cancel && b->j.mode != MM_BURN_TEST) ok = pass(b, 0, err, sizeof err);
        burn_drive_release(b->drive, b->j.eject && !b->cancel);
        burn_drive_info_free(di);
    }
    if (b->cache) for (int i = 0; i < b->j.n; i++) if (b->cache[i]) { unlink(b->cache[i]); free(b->cache[i]); }
    free(b->cache); b->cache = NULL;
    mm_burn_event e = { MM_BURN_EV_DONE, b->j.mode == MM_BURN_TEST, 0, 0, 1000, ok && !b->cancel && !err[0], b->cancel, "" };
    snprintf(e.text, sizeof e.text, "%s", err);
    emit(b, &e);
    return NULL;
}
mm_burner *mm_burn_start(const char *addr, const mm_burn_job *j)
{
    lib_init();
    mm_burner *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->j = *j;
    b->j.files = calloc((size_t)j->n + 1, sizeof *b->j.files);
    for (int i = 0; i < j->n; i++) b->j.files[i] = strdup(j->files[i]);
    snprintf(b->addr, sizeof b->addr, "%s", addr);
    pthread_mutex_init(&b->mu, NULL);
    if (pipe2(b->pipe, O_CLOEXEC)) { free(b); return NULL; }
    fcntl(b->pipe[0], F_SETFL, O_NONBLOCK);
    if (pthread_create(&b->th, NULL, run, b)) { mm_burn_free(b); return NULL; }
    return b;
}
void mm_burn_free(mm_burner *b)
{
    if (!b) return;
    b->cancel = 1;
    if (b->th) pthread_join(b->th, NULL);
    if (b->pipe[0] > 0) { close(b->pipe[0]); close(b->pipe[1]); }
    pthread_mutex_destroy(&b->mu);
    for (int i = 0; i < b->j.n; i++) free(b->j.files[i]);
    free(b->j.files); free(b->bytes);
    free(b);
}
