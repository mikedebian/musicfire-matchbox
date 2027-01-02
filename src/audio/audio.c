#define _GNU_SOURCE
#include "audio.h"
#include "decoder.h"
#include "devices.h"
#include "eq.h"
#include "lv2host.h"
#define VIS_RING 65536
#include <alsa/asoundlib.h>
#include <pthread.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <math.h>
enum { CMD_NONE, CMD_PLAY, CMD_STOP, CMD_QUIT };
struct opener { mm_audio *a; char *path; unsigned gen; volatile int cancel; };
struct mm_audio {
    pthread_t th;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_cond_t idle;
    int busy;
    char device[128];
    int explicit_dev;
    char opened[128];
    mm_decoder *dec;
    snd_pcm_t *pcm;
    int pcm_rate, pcm_ch;
    mm_audio_state state;
    int cmd;
    int paused;
    long long seek_to;
    long long frames_played;
    long long base;
    double volume;
    double paused_pos;
    int evpipe[2];
    char err[256];
    int pcm_paused;
    int need_drop;
    int reopen;
    mm_eq *eq;
    int eq_on, eq_v[MM_EQ_VALUES], eq_dirty;
    int eq_src;
    int eq_reset;
    int eq_level;
    int16_t *vis_ring;
    unsigned long long vis_total;
    int vis_rate;
    long long vis_play_at;
    double vis_at;
    long long vis_floor;
    unsigned vis_gen;
    mm_lv2_inst *dsp, *dsp_new; int dsp_new_set;
    mm_lv2_inst **dsp_old; int ndsp_old;
    int dsp_on;
    struct { int port; float v; } dsp_pend[256]; int ndsp_pend;
    float *dsp_vals; int ndsp_vals, dsp_watch;
    int dsp_want_rate, dsp_want_ch;
    int dsp_bad;
    unsigned open_gen;
    struct opener *opener;
    int openers;
    pthread_cond_t openers_cv;
    int open_ok; unsigned open_done_gen; mm_audio_info open_info;
    long long delay_frames;
    double delay_at;
};
static double mono_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void post_event(mm_audio *a, mm_audio_event ev)
{
    char c = (char)ev;
    if (write(a->evpipe[1], &c, 1) < 0) { }
}
static void close_pcm(mm_audio *a)
{
    if (a->pcm) { snd_pcm_drop(a->pcm); snd_pcm_close(a->pcm); a->pcm = NULL; }
}
static int try_open(mm_audio *a, const char *dev, int rate, int ch, char *why, size_t nwhy)
{
    int e;
    if ((e = snd_pcm_open(&a->pcm, dev, SND_PCM_STREAM_PLAYBACK, 0)) < 0) {
        snprintf(why, nwhy, "%s", snd_strerror(e));
        a->pcm = NULL;
        return -1;
    }
    if ((e = snd_pcm_set_params(a->pcm, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED,
                                (unsigned)ch, (unsigned)rate, 1, 500000)) < 0) {
        snprintf(why, nwhy, "rejects %d Hz/%d ch (%s)", rate, ch, snd_strerror(e));
        snd_pcm_close(a->pcm); a->pcm = NULL;
        return -1;
    }
    snprintf(a->opened, sizeof a->opened, "%s", dev);
    return 0;
}
static int open_pcm(mm_audio *a, int rate, int ch)
{
    if (a->pcm && a->pcm_rate == rate && a->pcm_ch == ch) return 0;
    close_pcm(a);
    char cand[24][128];
    int n;
    if (a->explicit_dev) { snprintf(cand[0], 128, "%s", a->device); n = 1; }
    else n = mm_alsa_candidates(a->device, cand, 24);
    char msg[256] = "", why[160];
    size_t k = 0;
    for (int i = 0; i < n; i++) {
        if (try_open(a, cand[i], rate, ch, why, sizeof why) == 0) {
            a->pcm_rate = rate; a->pcm_ch = ch;
            if (i > 0) fprintf(stderr, "mfmb: sound output '%s' unavailable, using '%s'\n", cand[0], cand[i]);
            return 0;
        }
        if (k < sizeof msg) k += (size_t)snprintf(msg + k, sizeof msg - k, "%s%s: %s", i ? "; " : "", cand[i], why);
    }
    if (!n) snprintf(a->err, sizeof a->err, "no ALSA playback device found (is a sound card configured?)");
    else snprintf(a->err, sizeof a->err, "no usable sound output (%s)", msg);
    return -1;
}
static int interrupted(const mm_audio *a, const mm_decoder *d)
{
    return a->cmd != CMD_NONE || a->paused || a->state != MM_AUDIO_PLAYING || a->seek_to >= 0 || a->dec != d
        || a->need_drop || a->reopen;
}
static void vis_push(mm_audio *a, const int16_t *buf, long n, int ch, int rate)
{
    unsigned long long t = __atomic_load_n(&a->vis_total, __ATOMIC_RELAXED);
    for (long i = 0; i < n; i++) {
        int16_t *o = a->vis_ring + ((t + (unsigned long long)i) % VIS_RING) * 2;
        o[0] = buf[i * ch];
        o[1] = ch > 1 ? buf[i * ch + 1] : buf[i * ch];
    }
    __atomic_store_n(&a->vis_rate, rate, __ATOMIC_RELAXED);
    __atomic_store_n(&a->vis_total, t + (unsigned long long)n, __ATOMIC_RELEASE);
}
static void vis_mark(mm_audio *a)
{
    a->vis_play_at = a->vis_floor = (long long)__atomic_load_n(&a->vis_total, __ATOMIC_RELAXED);
    a->vis_at = mono_now();
    a->vis_gen++;
}
static void dsp_retire(mm_audio *a, mm_lv2_inst *in)
{
    mm_lv2_inst **n = realloc(a->dsp_old, (size_t)(a->ndsp_old + 1) * sizeof *n);
    if (!n) return;
    a->dsp_old = n;
    a->dsp_old[a->ndsp_old++] = in;
    post_event(a, MM_AUDIO_EV_DSP);
}
static void *thread_main(void *p)
{
    mm_audio *a = p;
    int16_t buf[4096 * 8];
    int dsp_was_on = 0;
    long pn = 0, po = 0;
    mm_decoder *pd = NULL;
    pthread_mutex_lock(&a->mu);
    for (;;) {
        if (a->reopen) {
            a->reopen = 0;
            if (a->state == MM_AUDIO_STOPPED) { close_pcm(a); a->pcm_paused = 0; pn = po = 0; }
        }
        if (a->need_drop) {
            a->need_drop = 0;
            if (a->pcm) { snd_pcm_drop(a->pcm); snd_pcm_prepare(a->pcm); }
            a->pcm_paused = 0;
            pn = po = 0;
            a->eq_reset = 1; vis_mark(a);
        }
        int want_paused = a->paused && a->state == MM_AUDIO_PAUSED && a->pcm;
        if (want_paused && !a->pcm_paused) {
            snd_pcm_pause(a->pcm, 1);
            a->pcm_paused = 1;
        } else if (!want_paused && a->pcm_paused) {
            if (a->pcm && snd_pcm_pause(a->pcm, 0) < 0) snd_pcm_prepare(a->pcm);
            a->pcm_paused = 0;
        }
        if (a->cmd == CMD_QUIT) break;
        if (a->cmd == CMD_NONE && (a->state != MM_AUDIO_PLAYING || a->paused)) {
            pthread_cond_wait(&a->cv, &a->mu);
            continue;
        }
        if (a->cmd == CMD_STOP) {
            a->cmd = CMD_NONE;
            close_pcm(a);
            a->pcm_paused = 0;
            pn = po = 0;
            continue;
        }
        if (a->cmd == CMD_PLAY) {
            a->cmd = CMD_NONE;
            pn = po = 0;
            a->eq_reset = 1; vis_mark(a);
            if (!a->dec || open_pcm(a, a->dec->rate, a->dec->channels)) {
                a->state = MM_AUDIO_STOPPED;
                post_event(a, MM_AUDIO_EV_ERROR);
                continue;
            }
            snd_pcm_drop(a->pcm);
            snd_pcm_prepare(a->pcm);
            a->pcm_paused = 0;
            a->delay_frames = 0; a->delay_at = mono_now();
        }
        if (a->state != MM_AUDIO_PLAYING || a->paused || !a->dec || !a->pcm) continue;
        if (a->seek_to >= 0) {
            long long f = a->seek_to;
            a->seek_to = -1;
            snd_pcm_drop(a->pcm);
            snd_pcm_prepare(a->pcm);
            pn = po = 0;
            a->eq_reset = 1; vis_mark(a);
            if (a->dec->seek && a->dec->seek(a->dec, f) == 0) { a->base = f; a->frames_played = 0; }
        }
        mm_decoder *d = a->dec;
        if (pd != d) { pn = po = 0; a->eq_reset = 1; vis_mark(a); }
        double vol = a->volume;
        int eq_dirty = a->eq_dirty, eq_on = a->eq_on, eq_v[MM_EQ_VALUES], eq_reset = a->eq_reset, eq_src = a->eq_src;
        if (a->dsp_new_set) {
            if (a->dsp) dsp_retire(a, a->dsp);
            a->dsp = a->dsp_new; a->dsp_new = NULL; a->dsp_new_set = 0;
            dsp_was_on = 0;
            a->dsp_want_rate = a->dsp_want_ch = 0;
        }
        for (int i = 0; i < a->ndsp_pend; i++) mm_lv2_set(a->dsp, a->dsp_pend[i].port, a->dsp_pend[i].v);
        a->ndsp_pend = 0;
        mm_lv2_inst *dsp = a->dsp && a->dsp_on && eq_src ? a->dsp : NULL;
        memcpy(eq_v, a->eq_v, sizeof eq_v);
        a->eq_dirty = 0; a->eq_reset = 0;
        int eq_level = -1, dsp_fit = 1;
        long n;
        a->busy = 1;
        pthread_mutex_unlock(&a->mu);
        if (po < pn) n = pn;
        else {
            long want = (long)(sizeof buf / sizeof buf[0]) / d->channels;
            if (want > 2048) want = 2048;
            n = d->read(d, buf, want);
            po = 0; pn = n > 0 ? n : 0; pd = d;
            if (!a->eq && (eq_on || eq_dirty)) a->eq = mm_eq_new();
            if (a->eq) {
                if (eq_dirty) mm_eq_set(a->eq, eq_on, eq_v);
                if (eq_reset) mm_eq_reset(a->eq);
                if (n > 0 && eq_src) {
                    int peak = 0;
                    mm_eq_process(a->eq, buf, n, d->channels, d->rate, &peak);
                    if (eq_on) eq_level = mm_eq_limit_level(eq_v[0], peak);
                }
            }
            if (dsp && n > 0) {
                if (mm_lv2_rate(dsp) == d->rate && mm_lv2_channels(dsp) == d->channels) {
                    if (!dsp_was_on || eq_reset) mm_lv2_reset(dsp);
                    mm_lv2_run(dsp, buf, n, d->channels);
                } else dsp_fit = 0;
            }
            dsp_was_on = dsp != NULL && dsp_fit;
            if (n > 0 && a->vis_ring) vis_push(a, buf, n, d->channels, d->rate);
            if (n > 0 && vol < 0.999) {
                double g = vol <= 0 ? 0 : pow(10.0, (vol - 1.0) * 2.0);
                for (long i = 0; i < n * d->channels; i++) buf[i] = (int16_t)lrint(buf[i] * g);
            }
        }
        long wrote = 0;
        int failed = 0, cut = 0;
        while (po < pn) {
            pthread_mutex_lock(&a->mu);
            cut = interrupted(a, d);
            pthread_mutex_unlock(&a->mu);
            if (cut) break;
            snd_pcm_sframes_t w = snd_pcm_writei(a->pcm, buf + po * d->channels, (snd_pcm_uframes_t)(pn - po));
            if (w < 0) {
                w = snd_pcm_recover(a->pcm, (int)w, 1);
                if (w < 0) {
                    snprintf(a->err, sizeof a->err, "ALSA write failed: %s", snd_strerror((int)w));
                    failed = 1;
                    break;
                }
                continue;
            }
            po += w;
            wrote += w;
        }
        snd_pcm_sframes_t dl = 0;
        int have_dl = !failed && snd_pcm_delay(a->pcm, &dl) == 0;
        pthread_mutex_lock(&a->mu);
        a->busy = 0;
        pthread_cond_broadcast(&a->idle);
        if (have_dl) {
            a->delay_frames = dl > 0 ? dl : 0; a->delay_at = mono_now();
            a->vis_play_at = (long long)__atomic_load_n(&a->vis_total, __ATOMIC_RELAXED) - (pn - po) - a->delay_frames;
            a->vis_at = a->delay_at;
        }
        if (eq_level >= 0 && eq_level != a->eq_level) { a->eq_level = eq_level; post_event(a, MM_AUDIO_EV_EQLEVEL); }
        if (dsp && dsp == a->dsp) {
            if (!dsp_fit && (a->dsp_want_rate != d->rate || a->dsp_want_ch != d->channels)) {
                a->dsp_want_rate = d->rate; a->dsp_want_ch = d->channels;
                post_event(a, MM_AUDIO_EV_DSP);
            }
            int bad = mm_lv2_bad(dsp);
            if (bad && !a->dsp_bad) { a->dsp_bad = bad; post_event(a, MM_AUDIO_EV_DSP); }
            if (a->dsp_watch && a->dsp_vals)
                for (int i = 0; i < a->ndsp_vals && i < mm_lv2_nports(dsp); i++) a->dsp_vals[i] = mm_lv2_get(dsp, i);
        }
        if (a->dec != d) { pn = po = 0; continue; }
        a->frames_played += wrote;
        if ((failed || n < 0) && a->state != MM_AUDIO_PLAYING) continue;
        if (failed || n < 0) {
            if (n < 0) snprintf(a->err, sizeof a->err, "decoding error");
            a->state = MM_AUDIO_STOPPED;
            close_pcm(a);
            a->pcm_paused = 0;
            pn = po = 0;
            post_event(a, MM_AUDIO_EV_ERROR);
            continue;
        }
        if (cut || n != 0) continue;
        for (;;) {
            if (interrupted(a, d)) break;
            snd_pcm_sframes_t q = 0;
            snd_pcm_state_t st = snd_pcm_state(a->pcm);
            if (st == SND_PCM_STATE_PREPARED) { snd_pcm_start(a->pcm); st = snd_pcm_state(a->pcm); }
            if (st != SND_PCM_STATE_RUNNING || snd_pcm_delay(a->pcm, &q) < 0 || q <= 0) {
                a->state = MM_AUDIO_STOPPED;
                close_pcm(a);
                a->pcm_paused = 0;
                post_event(a, MM_AUDIO_EV_END);
                break;
            }
            a->delay_frames = q; a->delay_at = mono_now();
            a->vis_play_at = (long long)__atomic_load_n(&a->vis_total, __ATOMIC_RELAXED) - q;
            a->vis_at = a->delay_at;
            double s = (double)q / d->rate + 0.005;
            snd_pcm_uframes_t bsz = 0, psz = 0;
            if (snd_pcm_get_params(a->pcm, &bsz, &psz) == 0 && bsz > 0) {
                double cap = (double)(bsz / 2) / d->rate;
                if (cap > 0.001 && s > cap) s = cap;
            }
            struct timespec dl2;
            clock_gettime(CLOCK_REALTIME, &dl2);
            long ns = dl2.tv_nsec + (long)((s - (long)s) * 1e9);
            dl2.tv_sec += (time_t)s + ns / 1000000000L;
            dl2.tv_nsec = ns % 1000000000L;
            pthread_cond_timedwait(&a->cv, &a->mu, &dl2);
        }
    }
    close_pcm(a);
    mm_eq_free(a->eq); a->eq = NULL;
    pthread_mutex_unlock(&a->mu);
    return NULL;
}
mm_audio *mm_audio_new(const char *device)
{
    mm_audio *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    snprintf(a->device, sizeof a->device, "%s", device ? device : "");
    pthread_mutex_init(&a->mu, NULL);
    pthread_cond_init(&a->cv, NULL);
    pthread_cond_init(&a->idle, NULL);
    pthread_cond_init(&a->openers_cv, NULL);
    a->volume = 1.0;
    a->seek_to = -1;
    a->eq_level = -1;
    a->vis_ring = calloc(VIS_RING * 2, sizeof(int16_t));
    for (int i = 0; i < MM_EQ_VALUES; i++) a->eq_v[i] = 50;
    if (pipe2(a->evpipe, O_NONBLOCK | O_CLOEXEC)) { free(a); return NULL; }
    if (pthread_create(&a->th, NULL, thread_main, a)) { close(a->evpipe[0]); close(a->evpipe[1]); free(a); return NULL; }
    return a;
}
void mm_audio_free(mm_audio *a)
{
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    a->cmd = CMD_QUIT;
    a->open_gen++;
    if (a->opener) { a->opener->cancel = 1; a->opener = NULL; }
    while (a->openers) pthread_cond_wait(&a->openers_cv, &a->mu);
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
    pthread_join(a->th, NULL);
    mm_decoder_close(a->dec);
    mm_lv2_free(a->dsp); mm_lv2_free(a->dsp_new);
    for (int i = 0; i < a->ndsp_old; i++) mm_lv2_free(a->dsp_old[i]);
    free(a->dsp_old); free(a->dsp_vals);
    close(a->evpipe[0]); close(a->evpipe[1]);
    pthread_mutex_destroy(&a->mu);
    pthread_cond_destroy(&a->cv);
    pthread_cond_destroy(&a->idle);
    pthread_cond_destroy(&a->openers_cv);
    free(a->vis_ring);
    free(a);
}
static void fill_info(mm_decoder *d, mm_audio_info *info)
{
    if (!info) return;
    memset(info, 0, sizeof *info);
    snprintf(info->title, sizeof info->title, "%s", d->title);
    snprintf(info->artist, sizeof info->artist, "%s", d->artist);
    snprintf(info->album, sizeof info->album, "%s", d->album);
    info->kbps = d->kbps; info->rate = d->rate; info->channels = d->channels;
    info->duration = d->total_frames > 0 ? (double)d->total_frames / d->rate : 0;
}
static void wait_idle(mm_audio *a)
{
    if (a->busy && a->dec && a->dec->interrupt) a->dec->interrupt(a->dec, 1);
    while (a->busy) pthread_cond_wait(&a->idle, &a->mu);
    if (a->dec && a->dec->interrupt) a->dec->interrupt(a->dec, 0);
}
static void drop_opener(mm_audio *a)
{
    a->open_gen++;
    if (a->opener) { a->opener->cancel = 1; a->opener = NULL; }
}
static mm_decoder *install(mm_audio *a, mm_decoder *d, const char *path)
{
    a->state = MM_AUDIO_STOPPED;
    pthread_cond_signal(&a->cv);
    wait_idle(a);
    mm_decoder *old = a->dec;
    a->dec = d;
    a->state = MM_AUDIO_STOPPED;
    a->paused = 0;
    a->seek_to = -1;
    a->base = a->frames_played = 0;
    a->need_drop = 1;
    a->eq_src = strncmp(path, "cdda://", 7) != 0;
    pthread_cond_signal(&a->cv);
    return old;
}
int mm_audio_open(mm_audio *a, const char *path, mm_audio_info *info)
{
    pthread_mutex_lock(&a->mu);
    drop_opener(a);
    pthread_mutex_unlock(&a->mu);
    mm_decoder *d = mm_decoder_open(path);
    if (!d) {
        pthread_mutex_lock(&a->mu);
        snprintf(a->err, sizeof a->err, "unsupported or unreadable file: %s", path);
        pthread_mutex_unlock(&a->mu);
        return -1;
    }
    fill_info(d, info);
    pthread_mutex_lock(&a->mu);
    mm_decoder *old = install(a, d, path);
    pthread_mutex_unlock(&a->mu);
    mm_decoder_close(old);
    return 0;
}
static void *open_main(void *p)
{
    struct opener *o = p;
    mm_audio *a = o->a;
    mm_decoder *d = mm_decoder_open_cancel(o->path, &o->cancel);
    mm_decoder *old = NULL;
    pthread_mutex_lock(&a->mu);
    if (!o->cancel && o->gen == a->open_gen) {
        a->opener = NULL;
        a->open_done_gen = o->gen;
        if (d) {
            fill_info(d, &a->open_info);
            old = install(a, d, o->path);
            d = NULL;
            a->open_ok = 0;
        } else {
            a->open_ok = -1;
            snprintf(a->err, sizeof a->err, "the stream could not be opened: %s", o->path);
        }
        post_event(a, MM_AUDIO_EV_OPENED);
    }
    a->openers--;
    pthread_cond_signal(&a->openers_cv);
    pthread_mutex_unlock(&a->mu);
    mm_decoder_close(old);
    mm_decoder_close(d);
    free(o->path); free(o);
    return NULL;
}
unsigned mm_audio_open_async(mm_audio *a, const char *path)
{
    struct opener *o = calloc(1, sizeof *o);
    if (!o || !(o->path = strdup(path))) { free(o); return 0; }
    o->a = a;
    pthread_mutex_lock(&a->mu);
    drop_opener(a);
    o->gen = a->open_gen;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    int bad = pthread_create(&th, &at, open_main, o);
    pthread_attr_destroy(&at);
    if (bad) {
        pthread_mutex_unlock(&a->mu);
        free(o->path); free(o);
        return 0;
    }
    a->opener = o;
    a->openers++;
    unsigned g = o->gen;
    pthread_mutex_unlock(&a->mu);
    return g;
}
int mm_audio_open_result(mm_audio *a, unsigned gen, mm_audio_info *info)
{
    pthread_mutex_lock(&a->mu);
    int r = gen && gen == a->open_done_gen && gen == a->open_gen ? a->open_ok : -2;
    if (r == 0 && info) *info = a->open_info;
    pthread_mutex_unlock(&a->mu);
    return r;
}
unsigned mm_audio_stream_meta(mm_audio *a, char *name, size_t nn, char *title, size_t tn)
{
    if (name && nn) name[0] = 0;
    if (title && tn) title[0] = 0;
    pthread_mutex_lock(&a->mu);
    unsigned g = a->dec && a->dec->stream_meta ? a->dec->stream_meta(a->dec, name, nn, title, tn) : 0;
    pthread_mutex_unlock(&a->mu);
    return g;
}
int mm_audio_opening(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    int r = a->opener != NULL;
    pthread_mutex_unlock(&a->mu);
    return r;
}
int mm_audio_play(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    int ok = a->dec != NULL;
    if (ok) {
        if (a->state == MM_AUDIO_PAUSED || a->paused) {
            a->paused = 0;
            a->state = MM_AUDIO_PLAYING;
        } else if (a->state == MM_AUDIO_STOPPED) {
            a->state = MM_AUDIO_PLAYING;
            a->cmd = CMD_PLAY;
        }
        pthread_cond_signal(&a->cv);
    }
    pthread_mutex_unlock(&a->mu);
    return ok ? 0 : -1;
}
void mm_audio_pause(mm_audio *a, int pause)
{
    pthread_mutex_lock(&a->mu);
    if (pause && a->state == MM_AUDIO_PLAYING) {
        pthread_mutex_unlock(&a->mu);
        double pp = mm_audio_position(a);
        pthread_mutex_lock(&a->mu);
        a->paused_pos = pp;
        a->paused = 1;
        a->state = MM_AUDIO_PAUSED;
        pthread_cond_signal(&a->cv);
    } else if (!pause && a->state == MM_AUDIO_PAUSED) {
        a->paused = 0;
        a->state = MM_AUDIO_PLAYING;
        pthread_cond_signal(&a->cv);
    }
    pthread_mutex_unlock(&a->mu);
}
void mm_audio_stop(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    drop_opener(a);
    a->state = MM_AUDIO_STOPPED;
    pthread_cond_signal(&a->cv);
    wait_idle(a);
    a->state = MM_AUDIO_STOPPED;
    a->paused = 0;
    a->cmd = CMD_STOP;
    a->seek_to = -1;
    if (a->dec && a->dec->seek) a->dec->seek(a->dec, 0);
    a->base = a->frames_played = 0;
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
}
int mm_audio_seek(mm_audio *a, double seconds)
{
    pthread_mutex_lock(&a->mu);
    int r = -1;
    if (a->dec && a->dec->seek) {
        long long f = (long long)(seconds * a->dec->rate);
        if (f < 0) f = 0;
        if (a->dec->total_frames > 0 && f > a->dec->total_frames) f = a->dec->total_frames;
        if (a->state == MM_AUDIO_PLAYING) a->seek_to = f;
        else {
            wait_idle(a);
            a->dec->seek(a->dec, f); a->base = f; a->frames_played = 0;
        }
        r = 0;
        pthread_cond_signal(&a->cv);
    }
    pthread_mutex_unlock(&a->mu);
    return r;
}
void mm_audio_set_volume(mm_audio *a, double v)
{
    pthread_mutex_lock(&a->mu);
    a->volume = v < 0 ? 0 : v > 1 ? 1 : v;
    pthread_mutex_unlock(&a->mu);
}
double mm_audio_position(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    double r = 0;
    if (a->dec && a->state == MM_AUDIO_PAUSED) r = a->paused_pos;
    else if (a->dec) {
        long long f = a->base + a->frames_played;
        if (a->seek_to >= 0) f = a->seek_to;
        else if (a->pcm && a->state != MM_AUDIO_STOPPED) {
            double q = (double)a->delay_frames - (mono_now() - a->delay_at) * a->dec->rate;
            if (q > 0 && q < f) f -= (long long)q;
        }
        r = (double)f / a->dec->rate;
    }
    pthread_mutex_unlock(&a->mu);
    return r;
}
double mm_audio_duration(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    double r = a->dec && a->dec->total_frames > 0 ? (double)a->dec->total_frames / a->dec->rate : 0;
    pthread_mutex_unlock(&a->mu);
    return r;
}
const char *mm_audio_error(mm_audio *a) { return a->err; }
int mm_audio_event_fd(mm_audio *a) { return a->evpipe[0]; }
mm_audio_event mm_audio_take_event(mm_audio *a)
{
    char c;
    return read(a->evpipe[0], &c, 1) == 1 ? (mm_audio_event)c : MM_AUDIO_EV_NONE;
}
void mm_audio_set_device(mm_audio *a, const char *device)
{
    pthread_mutex_lock(&a->mu);
    if (!a->explicit_dev) {
        snprintf(a->device, sizeof a->device, "%s", device ? device : "");
        a->reopen = 1;
        pthread_cond_signal(&a->cv);
    }
    pthread_mutex_unlock(&a->mu);
}
void mm_audio_set_eq(mm_audio *a, int on, const int v[11])
{
    pthread_mutex_lock(&a->mu);
    a->eq_on = on != 0;
    memcpy(a->eq_v, v, sizeof a->eq_v);
    a->eq_dirty = 1;
    if (!on) a->eq_level = -1;
    pthread_mutex_unlock(&a->mu);
}
int mm_audio_eq_level(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    int l = a->eq_level;
    pthread_mutex_unlock(&a->mu);
    return l;
}
unsigned mm_audio_vis_gen(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    unsigned g = a->vis_gen;
    pthread_mutex_unlock(&a->mu);
    return g;
}
int mm_audio_vis_pcm(mm_audio *a, int16_t *dst, int frames, int *rate)
{
    memset(dst, 0, sizeof(int16_t) * 2 * (size_t)frames);
    if (rate) *rate = 44100;
    if (!a->vis_ring || frames <= 0 || frames > VIS_RING / 2) return 0;
    pthread_mutex_lock(&a->mu);
    int playing = a->dec && a->state == MM_AUDIO_PLAYING && a->seek_to < 0;
    int r = __atomic_load_n(&a->vis_rate, __ATOMIC_RELAXED);
    long long pos = a->vis_play_at + (long long)((mono_now() - a->vis_at) * (r > 0 ? r : 44100));
    long long floor_ = a->vis_floor;
    pthread_mutex_unlock(&a->mu);
    if (rate && r > 0) *rate = r;
    if (!playing) return 0;
    long long total = (long long)__atomic_load_n(&a->vis_total, __ATOMIC_ACQUIRE);
    if (pos > total) pos = total;
    long long from = pos - frames;
    for (int i = 0; i < frames; i++) {
        long long f = from + i;
        if (f < 0 || f < floor_ || f < total - VIS_RING) continue;
        const int16_t *src = a->vis_ring + (size_t)(f % VIS_RING) * 2;
        dst[i * 2] = src[0]; dst[i * 2 + 1] = src[1];
    }
    long long now = (long long)__atomic_load_n(&a->vis_total, __ATOMIC_ACQUIRE);
    if (now - from > VIS_RING) { memset(dst, 0, sizeof(int16_t) * 2 * (size_t)frames); return 0; }
    return 1;
}
void mm_audio_set_dsp(mm_audio *a, mm_lv2_inst *in)
{
    pthread_mutex_lock(&a->mu);
    if (a->dsp_new_set && a->dsp_new) dsp_retire(a, a->dsp_new);
    a->dsp_new = in; a->dsp_new_set = 1;
    a->ndsp_pend = 0;
    a->dsp_bad = 0;
    free(a->dsp_vals);
    a->ndsp_vals = mm_lv2_nports(in);
    a->dsp_vals = a->ndsp_vals ? calloc((size_t)a->ndsp_vals, sizeof *a->dsp_vals) : NULL;
    for (int i = 0; i < a->ndsp_vals; i++) a->dsp_vals[i] = mm_lv2_get(in, i);
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
}
mm_lv2_inst *mm_audio_dsp(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    mm_lv2_inst *in = a->dsp_new_set ? a->dsp_new : a->dsp;
    pthread_mutex_unlock(&a->mu);
    return in;
}
void mm_audio_dsp_enable(mm_audio *a, int on)
{
    pthread_mutex_lock(&a->mu);
    a->dsp_on = on != 0;
    pthread_mutex_unlock(&a->mu);
}
void mm_audio_dsp_control(mm_audio *a, int port, float v)
{
    pthread_mutex_lock(&a->mu);
    int i;
    for (i = 0; i < a->ndsp_pend; i++) if (a->dsp_pend[i].port == port) break;
    if (i < (int)(sizeof a->dsp_pend / sizeof a->dsp_pend[0])) {
        a->dsp_pend[i].port = port; a->dsp_pend[i].v = v;
        if (i == a->ndsp_pend) a->ndsp_pend++;
    }
    if (a->dsp_new_set && a->dsp_new) mm_lv2_set(a->dsp_new, port, v);
    if (port >= 0 && port < a->ndsp_vals) a->dsp_vals[port] = v;
    pthread_mutex_unlock(&a->mu);
}
int mm_audio_dsp_values(mm_audio *a, float *out, int n, int watch)
{
    pthread_mutex_lock(&a->mu);
    a->dsp_watch = watch;
    int k = n < a->ndsp_vals ? n : a->ndsp_vals;
    if (out && k > 0) memcpy(out, a->dsp_vals, (size_t)k * sizeof *out);
    pthread_mutex_unlock(&a->mu);
    return k;
}
mm_lv2_inst *mm_audio_dsp_reclaim(mm_audio *a)
{
    pthread_mutex_lock(&a->mu);
    mm_lv2_inst *in = a->ndsp_old ? a->dsp_old[--a->ndsp_old] : NULL;
    pthread_mutex_unlock(&a->mu);
    return in;
}
int mm_audio_dsp_wanted(mm_audio *a, int *rate, int *channels, int *bad)
{
    pthread_mutex_lock(&a->mu);
    *rate = a->dsp_want_rate; *channels = a->dsp_want_ch; *bad = a->dsp_bad;
    pthread_mutex_unlock(&a->mu);
    return *rate > 0;
}
