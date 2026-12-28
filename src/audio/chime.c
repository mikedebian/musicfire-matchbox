#define _GNU_SOURCE
#include "chime.h"
#include "devices.h"
#include <alsa/asoundlib.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/vorbisfile.h>
#include <math.h>
#include <unistd.h>
typedef struct { char path[1024], dev[128]; } job;
static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static int load_ogg(const char *path, mm_chime_wav *w)
{
    OggVorbis_File vf;
    if (ov_fopen(path, &vf)) return -1;
    vorbis_info *vi = ov_info(&vf, -1);
    if (!vi || vi->channels < 1 || vi->channels > 2 || vi->rate < 4000 || vi->rate > 192000) { ov_clear(&vf); return -1; }
    size_t cap = (size_t)vi->rate * vi->channels * 2 * 30, n = 0;
    unsigned char *d = malloc(cap);
    int bs;
    while (d && n < cap) {
        long r = ov_read(&vf, (char *)d + n, (int)(cap - n > 65536 ? 65536 : cap - n), 0, 2, 1, &bs);
        if (r <= 0) break;
        n += (size_t)r;
    }
    w->format = 1; w->channels = vi->channels; w->rate = (int)vi->rate; w->bits = 16;
    ov_clear(&vf);
    if (!d || !n) { free(d); memset(w, 0, sizeof *w); return -1; }
    w->data = d; w->size = n;
    return 0;
}
int mm_chime_load(const char *path, mm_chime_wav *w)
{
    memset(w, 0, sizeof *w);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    unsigned char h[12];
    if (fread(h, 1, 4, f) == 4 && !memcmp(h, "OggS", 4)) { fclose(f); return load_ogg(path, w); }
    rewind(f);
    int ok = fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4);
    while (ok) {
        unsigned char c[8];
        if (fread(c, 1, 8, f) != 8) break;
        uint32_t n = le32(c + 4);
        if (!memcmp(c, "fmt ", 4) && n >= 16 && n < 1024) {
            unsigned char fm[1024];
            if (fread(fm, 1, n, f) != n) break;
            w->format = le16(fm); w->channels = le16(fm + 2); w->rate = (int)le32(fm + 4); w->bits = le16(fm + 14);
            if (n & 1) fgetc(f);
        } else if (!memcmp(c, "data", 4) && n < 64u * 1024 * 1024) {
            w->data = malloc(n ? n : 1);
            if (!w->data || fread(w->data, 1, n, f) != n) { free(w->data); w->data = NULL; break; }
            w->size = n;
            break;
        } else if (fseek(f, (long)n + (n & 1), SEEK_CUR)) break;
    }
    fclose(f);
    if (!w->data || w->format != 1 || (w->bits != 8 && w->bits != 16) || w->channels < 1 || w->channels > 2 || w->rate < 4000 || w->rate > 192000) {
        free(w->data); memset(w, 0, sizeof *w);
        return -1;
    }
    return 0;
}
static void *run(void *u)
{
    job *j = u;
    mm_chime_wav w;
    if (mm_chime_load(j->path, &w)) { free(j); return NULL; }
    snd_pcm_t *pcm = NULL;
    char cand[24][128];
    int n = mm_alsa_candidates(j->dev, cand, 24);
    snd_pcm_format_t fmt = w.bits == 16 ? SND_PCM_FORMAT_S16_LE : SND_PCM_FORMAT_U8;
    for (int i = 0; i < n && !pcm; i++) {
        if (snd_pcm_open(&pcm, cand[i], SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0) { pcm = NULL; continue; }
        snd_pcm_nonblock(pcm, 0);
        if (snd_pcm_set_params(pcm, fmt, SND_PCM_ACCESS_RW_INTERLEAVED, (unsigned)w.channels, (unsigned)w.rate, 1, 200000) < 0) {
            snd_pcm_close(pcm); pcm = NULL;
        }
    }
    if (pcm) {
        size_t fsz = (size_t)w.channels * (size_t)w.bits / 8, frames = w.size / fsz, off = 0;
        while (off < frames) {
            snd_pcm_sframes_t k = snd_pcm_writei(pcm, w.data + off * fsz, frames - off);
            if (k < 0) k = snd_pcm_recover(pcm, (int)k, 1);
            if (k < 0) break;
            off += (size_t)k;
        }
        snd_pcm_drain(pcm);
        snd_pcm_close(pcm);
    }
    free(w.data);
    free(j);
    return NULL;
}
int mm_chime_play(const char *path, const char *device)
{
    job *j = calloc(1, sizeof *j);
    if (!j) return -1;
    snprintf(j->path, sizeof j->path, "%s", path);
    snprintf(j->dev, sizeof j->dev, "%s", device && *device ? device : "default");
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    int r = pthread_create(&t, &a, run, j);
    pthread_attr_destroy(&a);
    if (r) { free(j); return -1; }
    return 0;
}
static int readable(const char *p) { return access(p, R_OK) == 0; }
int mm_chime_done_path(char *out, size_t n, const char *cfgdir)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%.900s/%.60s/tada.wav", x, cfgdir);
    else snprintf(out, n, "%.900s/.config/%.60s/tada.wav", h ? h : ".", cfgdir);
    if (readable(out)) return MM_DONE_USER;
    const char *dd = getenv("XDG_DATA_DIRS");
    char buf[2048];
    snprintf(buf, sizeof buf, "%s", dd && *dd ? dd : "/usr/local/share:/usr/share");
    for (char *s = strtok(buf, ":"); s; s = strtok(NULL, ":")) {
        snprintf(out, n, "%.1000s/sounds/freedesktop/stereo/complete.oga", s);
        if (readable(out)) return MM_DONE_THEME;
    }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(out, n, "%.900s/%.60s-done.wav", rt && *rt ? rt : "/tmp", cfgdir);
    if (readable(out)) return MM_DONE_MADE;
    FILE *f = fopen(out, "wb");
    if (!f) return -1;
    enum { R = 22050, N = R * 2 / 5 };
    unsigned char hd[44] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\0\0\0\0\0\0\0\0\x02\0\x10\0data";
    uint32_t v;
    v = 36 + N * 2; memcpy(hd + 4, &v, 4);
    v = R; memcpy(hd + 24, &v, 4);
    v = R * 2; memcpy(hd + 28, &v, 4);
    v = N * 2; memcpy(hd + 40, &v, 4);
    int ok = fwrite(hd, 1, 44, f) == 44;
    for (int i = 0; i < N && ok; i++) {
        int half = i >= N / 2, k = half ? i - N / 2 : i;
        double fr = half ? 880 : 659.25, env = exp(-k / (R * 0.08)) * (k < 100 ? k / 100.0 : 1);
        int16_t smp = (int16_t)(9000 * env * sin(2 * 3.14159265 * fr * i / R));
        ok = fwrite(&smp, 2, 1, f) == 1;
    }
    if (fclose(f) || !ok) { unlink(out); return -1; }
    return MM_DONE_MADE;
}
