#define _GNU_SOURCE
#include "decoder.h"
#include <cdio/cdio.h>
#include <cdio/logging.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SECT 2352
#define READ_CHUNK 16
#define RING_SECTORS (75 * 4)
typedef struct {
    CdIo_t *cdio;
    lsn_t first, last;
    pthread_t th;
    pthread_mutex_t mu;
    pthread_cond_t more, room;
    unsigned char *ring;
    int head, count;
    lsn_t next;
    unsigned gen;
    int quit, failed;
    int skip;
    unsigned char cur[SECT];
    int cur_off, cur_len;
    long long stalls;
} cdda_st;
int mm_cdda_parse(const char *path, char *dev, size_t n, int *track)
{
    if (strncmp(path, "cdda://", 7)) return -1;
    const char *h = strrchr(path + 7, '#');
    if (!h) return -1;
    size_t l = (size_t)(h - (path + 7));
    if (l >= n) return -1;
    memcpy(dev, path + 7, l); dev[l] = 0;
    *track = atoi(h + 1);
    return *track > 0 ? 0 : -1;
}
static int read_chunk(cdda_st *s, unsigned char *buf, lsn_t lsn, int n)
{
    if (cdio_read_audio_sectors(s->cdio, buf, lsn, (uint32_t)n) == DRIVER_OP_SUCCESS) return 0;
    if (cdio_read_audio_sectors(s->cdio, buf, lsn, (uint32_t)n) == DRIVER_OP_SUCCESS) return 0;
    int bad = 0;
    for (int i = 0; i < n; i++)
        if (cdio_read_audio_sectors(s->cdio, buf + (size_t)i * SECT, lsn + i, 1) != DRIVER_OP_SUCCESS) {
            memset(buf + (size_t)i * SECT, 0, SECT);
            bad++;
        }
    return bad == n ? -1 : 0;
}
static void *reader(void *arg)
{
    cdda_st *s = arg;
    unsigned char *chunk = malloc((size_t)READ_CHUNK * SECT);
    pthread_mutex_lock(&s->mu);
    while (!s->quit) {
        if (!chunk || s->failed || s->next > s->last || s->count + READ_CHUNK > RING_SECTORS) {
            pthread_cond_wait(&s->room, &s->mu);
            continue;
        }
        lsn_t lsn = s->next;
        int n = s->last - lsn + 1 < READ_CHUNK ? (int)(s->last - lsn + 1) : READ_CHUNK;
        unsigned gen = s->gen;
        pthread_mutex_unlock(&s->mu);
        int r = read_chunk(s, chunk, lsn, n);
        pthread_mutex_lock(&s->mu);
        if (gen != s->gen) continue;
        if (r) { s->failed = 1; pthread_cond_signal(&s->more); continue; }
        for (int i = 0; i < n; i++) {
            int slot = (s->head + s->count) % RING_SECTORS;
            memcpy(s->ring + (size_t)slot * SECT, chunk + (size_t)i * SECT, SECT);
            s->count++;
        }
        s->next += n;
        pthread_cond_signal(&s->more);
    }
    pthread_mutex_unlock(&s->mu);
    free(chunk);
    return NULL;
}
static long cd_read(mm_decoder *d, int16_t *out, long frames)
{
    cdda_st *s = d->st;
    long got = 0;
    pthread_mutex_lock(&s->mu);
    while (got < frames) {
        if (s->cur_off >= s->cur_len) {
            if (!s->count && !s->failed && s->next <= s->last) s->stalls++;
            while (!s->count && !s->failed && s->next <= s->last && !s->quit)
                pthread_cond_wait(&s->more, &s->mu);
            if (!s->count) break;
            memcpy(s->cur, s->ring + (size_t)s->head * SECT, SECT);
            s->head = (s->head + 1) % RING_SECTORS;
            s->count--;
            s->cur_off = s->skip * 4; s->skip = 0;
            s->cur_len = SECT;
            if (RING_SECTORS - s->count >= READ_CHUNK) pthread_cond_signal(&s->room);
        }
        long take = (s->cur_len - s->cur_off) / 4;
        if (take > frames - got) take = frames - got;
        const unsigned char *p = s->cur + s->cur_off;
        for (long i = 0; i < take * 2; i++) out[got * 2 + i] = (int16_t)(p[2 * i] | p[2 * i + 1] << 8);
        s->cur_off += (int)take * 4; got += take;
    }
    int failed = s->failed && !s->count;
    pthread_mutex_unlock(&s->mu);
    return got ? got : failed ? -1 : 0;
}
static int cd_seek(mm_decoder *d, long long frame)
{
    cdda_st *s = d->st;
    lsn_t sec = s->first + (lsn_t)(frame / 588);
    if (sec > s->last) sec = s->last;
    pthread_mutex_lock(&s->mu);
    s->gen++;
    s->head = s->count = 0;
    s->cur_off = s->cur_len = 0;
    s->next = sec;
    s->skip = (int)(frame % 588);
    s->failed = 0;
    pthread_cond_signal(&s->room);
    pthread_mutex_unlock(&s->mu);
    return 0;
}
static void cd_close(mm_decoder *d)
{
    cdda_st *s = d->st;
    if (!s) return;
    pthread_mutex_lock(&s->mu);
    s->quit = 1;
    pthread_cond_signal(&s->room);
    pthread_cond_signal(&s->more);
    pthread_mutex_unlock(&s->mu);
    pthread_join(s->th, NULL);
    pthread_cond_destroy(&s->more); pthread_cond_destroy(&s->room);
    pthread_mutex_destroy(&s->mu);
    cdio_destroy(s->cdio);
    free(s->ring);
    free(s);
}
mm_decoder *mm_dec_cdda_open(const char *path)
{
    char dev[512]; int track;
    if (mm_cdda_parse(path, dev, sizeof dev, &track)) return NULL;
    cdio_loglevel_default = CDIO_LOG_ERROR;
    cdda_st *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->cdio = cdio_open(dev, DRIVER_UNKNOWN);
    if (!s->cdio || cdio_get_track_format(s->cdio, (track_t)track) != TRACK_FORMAT_AUDIO) {
        if (s->cdio) cdio_destroy(s->cdio);
        free(s);
        return NULL;
    }
    s->first = cdio_get_track_lsn(s->cdio, (track_t)track);
    s->last = cdio_get_track_last_lsn(s->cdio, (track_t)track);
    s->ring = malloc((size_t)RING_SECTORS * SECT);
    if (s->first < 0 || s->last < s->first || !s->ring) { cdio_destroy(s->cdio); free(s->ring); free(s); return NULL; }
    s->next = s->first;
    pthread_mutex_init(&s->mu, NULL);
    pthread_cond_init(&s->more, NULL); pthread_cond_init(&s->room, NULL);
    if (pthread_create(&s->th, NULL, reader, s)) {
        pthread_cond_destroy(&s->more); pthread_cond_destroy(&s->room); pthread_mutex_destroy(&s->mu);
        cdio_destroy(s->cdio); free(s->ring); free(s);
        return NULL;
    }
    mm_decoder *d = calloc(1, sizeof *d);
    d->rate = 44100; d->channels = 2;
    d->total_frames = (long long)(s->last - s->first + 1) * 588;
    d->kbps = 1411;
    snprintf(d->title, sizeof d->title, "Track %d", track);
    d->read = cd_read; d->seek = cd_seek; d->close = cd_close;
    d->st = s;
    return d;
}
