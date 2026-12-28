#define _GNU_SOURCE
#include "decoder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <vorbis/vorbisfile.h>
#include <FLAC/stream_decoder.h>
static void comment(mm_decoder *d, const char *c, size_t len)
{
    static const struct { const char *k; size_t off; } keys[] = {
        { "TITLE=", offsetof(mm_decoder, title) }, { "ARTIST=", offsetof(mm_decoder, artist) },
        { "ALBUM=", offsetof(mm_decoder, album) } };
    for (size_t i = 0; i < 3; i++) {
        size_t kl = strlen(keys[i].k);
        if (len > kl && !strncasecmp(c, keys[i].k, kl)) {
            char *dst = (char *)d + keys[i].off;
            size_t n = len - kl < 255 ? len - kl : 255;
            memcpy(dst, c + kl, n);
            dst[n] = 0;
        }
    }
}
static long ogg_read(mm_decoder *d, int16_t *buf, long frames)
{
    OggVorbis_File *vf = d->st;
    long want = frames * d->channels * 2, got = 0;
    while (got < want) {
        int bs;
        long n = ov_read(vf, (char *)buf + got, (int)(want - got), 0, 2, 1, &bs);
        if (n == 0) break;
        if (n == OV_HOLE) continue;
        if (n < 0) return got ? got / (d->channels * 2) : -1;
        got += n;
    }
    return got / (d->channels * 2);
}
static int ogg_seek(mm_decoder *d, long long frame) { return ov_pcm_seek(d->st, frame) ? -1 : 0; }
static void ogg_close(mm_decoder *d) { if (d->st) { ov_clear(d->st); free(d->st); } }
mm_decoder *mm_dec_ogg_open(const char *path)
{
    OggVorbis_File *vf = calloc(1, sizeof *vf);
    if (ov_fopen(path, vf)) { free(vf); return NULL; }
    vorbis_info *vi = ov_info(vf, -1);
    if (!vi || vi->channels < 1 || vi->channels > 8) { ov_clear(vf); free(vf); return NULL; }
    mm_decoder *d = calloc(1, sizeof *d);
    d->st = vf;
    d->rate = (int)vi->rate;
    d->channels = vi->channels;
    ogg_int64_t t = ov_pcm_total(vf, -1);
    d->total_frames = t > 0 ? t : -1;
    d->kbps = (int)(ov_bitrate(vf, -1) / 1000);
    vorbis_comment *vc = ov_comment(vf, -1);
    for (int i = 0; vc && i < vc->comments; i++) comment(d, vc->user_comments[i], (size_t)vc->comment_lengths[i]);
    d->read = ogg_read; d->seek = ogg_seek; d->close = ogg_close;
    return d;
}
typedef struct {
    FLAC__StreamDecoder *dec;
    mm_decoder *d;
    int bits;
    int16_t *pend;
    long npend, cap, pos;
    int eof, error;
} flac_st;
static FLAC__StreamDecoderWriteStatus f_write(const FLAC__StreamDecoder *dec, const FLAC__Frame *fr,
                                              const FLAC__int32 *const b[], void *u)
{
    (void)dec;
    flac_st *s = u;
    long n = (long)fr->header.blocksize;
    int ch = s->d->channels;
    if (s->npend + n > s->cap) {
        s->cap = (s->npend + n) * 2;
        s->pend = realloc(s->pend, (size_t)s->cap * (size_t)ch * sizeof *s->pend);
    }
    int sh = s->bits > 16 ? s->bits - 16 : 0, up = s->bits < 16 ? 16 - s->bits : 0;
    for (long i = 0; i < n; i++)
        for (int c = 0; c < ch; c++) {
            FLAC__int32 v = b[c < (int)fr->header.channels ? c : 0][i];
            s->pend[(s->npend + i) * ch + c] = (int16_t)(sh ? v >> sh : v << up);
        }
    s->npend += n;
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
static void f_meta(const FLAC__StreamDecoder *dec, const FLAC__StreamMetadata *m, void *u)
{
    (void)dec;
    flac_st *s = u;
    if (m->type == FLAC__METADATA_TYPE_STREAMINFO) {
        s->d->rate = (int)m->data.stream_info.sample_rate;
        s->d->channels = (int)m->data.stream_info.channels;
        s->bits = (int)m->data.stream_info.bits_per_sample;
        s->d->total_frames = m->data.stream_info.total_samples ? (long long)m->data.stream_info.total_samples : -1;
    } else if (m->type == FLAC__METADATA_TYPE_VORBIS_COMMENT) {
        for (FLAC__uint32 i = 0; i < m->data.vorbis_comment.num_comments; i++)
            comment(s->d, (const char *)m->data.vorbis_comment.comments[i].entry,
                    m->data.vorbis_comment.comments[i].length);
    }
}
static void f_err(const FLAC__StreamDecoder *dec, FLAC__StreamDecoderErrorStatus st, void *u)
{ (void)dec; (void)st; ((flac_st *)u)->error = 1; }
static long flac_read(mm_decoder *d, int16_t *buf, long frames)
{
    flac_st *s = d->st;
    long done = 0;
    while (done < frames) {
        if (s->pos < s->npend) {
            long n = s->npend - s->pos;
            if (n > frames - done) n = frames - done;
            memcpy(buf + done * d->channels, s->pend + s->pos * d->channels, (size_t)n * (size_t)d->channels * sizeof *buf);
            s->pos += n; done += n;
            continue;
        }
        s->npend = s->pos = 0;
        if (s->eof) break;
        if (!FLAC__stream_decoder_process_single(s->dec)) return done ? done : -1;
        if (FLAC__stream_decoder_get_state(s->dec) == FLAC__STREAM_DECODER_END_OF_STREAM) s->eof = 1;
    }
    return done;
}
static int flac_seek(mm_decoder *d, long long frame)
{
    flac_st *s = d->st;
    s->npend = s->pos = 0;
    s->eof = 0;
    if (!FLAC__stream_decoder_seek_absolute(s->dec, (FLAC__uint64)frame)) {
        FLAC__stream_decoder_flush(s->dec);
        return -1;
    }
    return 0;
}
static void flac_close(mm_decoder *d)
{
    flac_st *s = d->st;
    if (!s) return;
    FLAC__stream_decoder_delete(s->dec);
    free(s->pend);
    free(s);
}
mm_decoder *mm_dec_flac_open(const char *path)
{
    mm_decoder *d = calloc(1, sizeof *d);
    flac_st *s = calloc(1, sizeof *s);
    s->d = d;
    s->dec = FLAC__stream_decoder_new();
    FLAC__stream_decoder_set_metadata_respond(s->dec, FLAC__METADATA_TYPE_VORBIS_COMMENT);
    if (FLAC__stream_decoder_init_file(s->dec, path, f_write, f_meta, f_err, s) != FLAC__STREAM_DECODER_INIT_STATUS_OK ||
        !FLAC__stream_decoder_process_until_end_of_metadata(s->dec) || !d->rate || d->channels < 1) {
        FLAC__stream_decoder_delete(s->dec);
        free(s); free(d);
        return NULL;
    }
    d->st = s;
    if (d->total_frames > 0) {
        FILE *f = fopen(path, "rb");
        if (f) { fseek(f, 0, SEEK_END); d->kbps = (int)(ftell(f) * 8 / ((double)d->total_frames / d->rate) / 1000); fclose(f); }
    }
    d->read = flac_read; d->seek = flac_seek; d->close = flac_close;
    return d;
}
