#define _GNU_SOURCE
#include "convert.h"
#include "tags.h"
#include "../audio/decoder.h"
#include <libswresample/swresample.h>
#include <libavutil/channel_layout.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define QMAX 64
struct mm_converter {
    char **src; int n;
    char dir[1024];
    mm_conv_out o;
    pthread_t th;
    pthread_mutex_t mu;
    int pipe[2];
    mm_conv_event q[QMAX]; int qh, qn;
    volatile int cancel;
};
static void emit(mm_converter *c, const mm_conv_event *e)
{
    pthread_mutex_lock(&c->mu);
    if (c->qn == QMAX) { c->qh = (c->qh + 1) % QMAX; c->qn--; }
    c->q[(c->qh + c->qn) % QMAX] = *e;
    c->qn++;
    pthread_mutex_unlock(&c->mu);
    char b = 1;
    ssize_t w = write(c->pipe[1], &b, 1);
    (void)w;
}
int mm_conv_poll(mm_converter *c, mm_conv_event *ev)
{
    char drain[64];
    while (read(c->pipe[0], drain, sizeof drain) > 0) {}
    pthread_mutex_lock(&c->mu);
    int got = c->qn > 0;
    if (got) { *ev = c->q[c->qh]; c->qh = (c->qh + 1) % QMAX; c->qn--; }
    pthread_mutex_unlock(&c->mu);
    return got;
}
int mm_conv_fd(const mm_converter *c) { return c->pipe[0]; }
void mm_conv_out_name(const char *src, const char *dir, mm_enc_fmt f, char *out, size_t n)
{
    const char *b = strrchr(src, '/');
    b = b ? b + 1 : src;
    const char *dot = strrchr(b, '.');
    int stem = dot ? (int)(dot - b) : (int)strlen(b);
    snprintf(out, n, "%s/%.*s.%s", dir, stem, b, mm_enc_ext(f));
}
static void unique(char *p, size_t n)
{
    struct stat st;
    if (stat(p, &st)) return;
    char base[1000], ext[16] = "";
    snprintf(base, sizeof base, "%s", p);
    char *dot = strrchr(base, '.'), *sl = strrchr(base, '/');
    if (dot && (!sl || dot > sl)) { snprintf(ext, sizeof ext, "%s", dot); *dot = 0; }
    for (int i = 2; i < 1000; i++) {
        snprintf(p, n, "%.990s (%d)%s", base, i, ext);
        if (stat(p, &st)) return;
    }
}
static int convert_one(mm_converter *c, int idx, const char *src, char *msg, size_t mn)
{
    mm_decoder *d = mm_decoder_open(src);
    if (!d) { snprintf(msg, mn, "Unable to Convert File"); return -1; }
    mm_tags t = { 0 };
    mm_fileinfo fi;
    if (!mm_tags_read(src, &fi)) {
        snprintf(t.title, sizeof t.title, "%s", fi.t.title); snprintf(t.artist, sizeof t.artist, "%s", fi.t.artist);
        snprintf(t.album, sizeof t.album, "%s", fi.t.album); snprintf(t.genre, sizeof t.genre, "%s", fi.t.genre);
        t.year = fi.t.year; t.track = fi.t.track;
    }
    mm_conv_event ev = { MM_CONV_EV_START, idx, 0, "", "" };
    mm_conv_out_name(src, c->dir, c->o.enc.fmt, ev.path, sizeof ev.path);
    unique(ev.path, sizeof ev.path);
    int orate = d->rate, och = d->channels;
    if (c->o.enc.fmt == MM_ENC_WAV) {
        if (c->o.wav_rate > 0) orate = c->o.wav_rate;
        if (c->o.wav_ch > 0) och = c->o.wav_ch;
    }
    if (och > 2) och = 2;
    SwrContext *swr = NULL;
    if (orate != d->rate || och != d->channels) {
        AVChannelLayout il, ol;
        av_channel_layout_default(&il, d->channels); av_channel_layout_default(&ol, och);
        if (swr_alloc_set_opts2(&swr, &ol, AV_SAMPLE_FMT_S16, orate, &il, AV_SAMPLE_FMT_S16, d->rate, 0, NULL) < 0 || swr_init(swr) < 0) {
            swr_free(&swr); mm_decoder_close(d); snprintf(msg, mn, "Unable to Convert File: resampler"); return -1;
        }
    }
    char err[256] = "";
    mm_encoder *e = mm_enc_open(ev.path, &c->o.enc, &t, orate, och, err, sizeof err);
    if (!e) { swr_free(&swr); mm_decoder_close(d); snprintf(msg, mn, "%s", err[0] ? err : "Unable to Convert File"); return -1; }
    emit(c, &ev);
    enum { CH = 4096 };
    int16_t in[CH * 8], out[CH * 4 + 1024];
    long long done = 0;
    int last = -1, rc = 0;
    for (;;) {
        if (c->cancel) { rc = 1; break; }
        long got = d->read(d, in, CH);
        if (got < 0) { rc = -1; snprintf(msg, mn, "Unable to Convert File: read error"); break; }
        const int16_t *pcm = in;
        long frames = got;
        if (swr) {
            const uint8_t *ip[1] = { (const uint8_t *)in };
            uint8_t *op[1] = { (uint8_t *)out };
            int cap = (int)(sizeof out / sizeof out[0] / (size_t)och);
            int k = swr_convert(swr, op, cap, got ? ip : NULL, (int)got);
            if (k < 0) { rc = -1; break; }
            pcm = out; frames = k;
        }
        if (frames > 0 && mm_enc_write(e, pcm, frames)) { rc = -1; snprintf(msg, mn, "Unable to Convert File: write error"); break; }
        if (got == 0 && swr && frames > 0) continue;
        if (got == 0) break;
        done += got;
        int pct = d->total_frames > 0 ? (int)(done * 100 / d->total_frames) : 0;
        if (pct != last) { last = pct; mm_conv_event p = { MM_CONV_EV_PROGRESS, idx, pct, "", "" }; emit(c, &p); }
    }
    swr_free(&swr);
    mm_decoder_close(d);
    if (rc) { mm_enc_abort(e); return rc; }
    if (mm_enc_close(e)) { snprintf(msg, mn, "Unable to Convert File: write error"); unlink(ev.path); return -1; }
    mm_conv_event dn = { MM_CONV_EV_DONE, idx, 100, "", "" };
    snprintf(dn.path, sizeof dn.path, "%s", ev.path);
    emit(c, &dn);
    return 0;
}
static int copy_one(mm_converter *c, int idx, const char *src, char *msg, size_t mn)
{
    int in = open(src, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (in < 0 || fstat(in, &st)) { if (in >= 0) close(in); snprintf(msg, mn, "Unable to read the file"); return -1; }
    mm_conv_event ev = { MM_CONV_EV_START, idx, 0, "", "" };
    const char *b = strrchr(src, '/');
    snprintf(ev.path, sizeof ev.path, "%.600s/%.400s", c->dir, b ? b + 1 : src);
    unique(ev.path, sizeof ev.path);
    int out = open(ev.path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (out < 0) { close(in); snprintf(msg, mn, "Unable to write to the destination folder"); return -1; }
    emit(c, &ev);
    char buf[1 << 16];
    long long done = 0;
    int last = -1, rc = 0;
    for (;;) {
        if (c->cancel) { rc = 1; break; }
        ssize_t r = read(in, buf, sizeof buf);
        if (r < 0) { rc = -1; snprintf(msg, mn, "Unable to read the file"); break; }
        if (r == 0) break;
        for (ssize_t o = 0; o < r;) {
            ssize_t w = write(out, buf + o, (size_t)(r - o));
            if (w <= 0) { rc = -1; snprintf(msg, mn, "Unable to write the file (is the disk full?)"); break; }
            o += w;
        }
        if (rc) break;
        done += r;
        int pct = st.st_size > 0 ? (int)(done * 100 / st.st_size) : 100;
        if (pct != last) { last = pct; mm_conv_event p = { MM_CONV_EV_PROGRESS, idx, pct, "", "" }; emit(c, &p); }
    }
    close(in);
    if (close(out) && !rc) { rc = -1; snprintf(msg, mn, "Unable to write the file (is the disk full?)"); }
    if (rc) { unlink(ev.path); return rc; }
    mm_conv_event dn = { MM_CONV_EV_DONE, idx, 100, "", "" };
    snprintf(dn.path, sizeof dn.path, "%s", ev.path);
    emit(c, &dn);
    return 0;
}
static void *run(void *arg)
{
    mm_converter *c = arg;
    int ok = 0;
    for (int i = 0; i < c->n && !c->cancel; i++) {
        char msg[256] = "";
        int r = c->o.copy ? copy_one(c, i, c->src[i], msg, sizeof msg) : convert_one(c, i, c->src[i], msg, sizeof msg);
        if (r == 0) ok++;
        else if (r < 0) {
            mm_conv_event f = { MM_CONV_EV_FAIL, i, 0, "", "" };
            snprintf(f.path, sizeof f.path, "%s", c->src[i]);
            snprintf(f.msg, sizeof f.msg, "%s", msg);
            emit(c, &f);
            break;
        }
    }
    mm_conv_event e = { MM_CONV_EV_FINISHED, ok, c->cancel, "", "" };
    emit(c, &e);
    return NULL;
}
mm_converter *mm_conv_start(char *const *src, int n, const char *dir, const mm_conv_out *o)
{
    mm_converter *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->src = calloc((size_t)n + 1, sizeof *c->src);
    for (int i = 0; i < n; i++) c->src[i] = strdup(src[i]);
    c->n = n;
    snprintf(c->dir, sizeof c->dir, "%s", dir);
    c->o = *o;
    pthread_mutex_init(&c->mu, NULL);
    if (pipe2(c->pipe, O_NONBLOCK | O_CLOEXEC) || pthread_create(&c->th, NULL, run, c)) {
        for (int i = 0; i < n; i++) free(c->src[i]);
        free(c->src); free(c);
        return NULL;
    }
    return c;
}
void mm_conv_free(mm_converter *c)
{
    if (!c) return;
    c->cancel = 1;
    pthread_join(c->th, NULL);
    close(c->pipe[0]); close(c->pipe[1]);
    pthread_mutex_destroy(&c->mu);
    for (int i = 0; i < c->n; i++) free(c->src[i]);
    free(c->src);
    free(c);
}
