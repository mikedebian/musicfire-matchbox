#define _GNU_SOURCE
#include "decoder.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
    AVFormatContext *fmt;
    AVCodecContext *cc;
    SwrContext *swr;
    AVPacket *pkt;
    AVFrame *fr;
    int si, eof;
    int16_t *buf; int bufn, bufpos, bufcap;
    int silent; long long pos;
} ff_st;
static int ff_fill(mm_decoder *d)
{
    ff_st *s = d->st;
    for (;;) {
        int r = avcodec_receive_frame(s->cc, s->fr);
        if (r == 0) {
            int out = (int)swr_get_out_samples(s->swr, s->fr->nb_samples) + 32;
            if (out > s->bufcap) { s->bufcap = out; s->buf = realloc(s->buf, (size_t)out * (size_t)d->channels * 2); }
            uint8_t *o[1] = { (uint8_t *)s->buf };
            int n = swr_convert(s->swr, o, out, (const uint8_t **)s->fr->extended_data, s->fr->nb_samples);
            av_frame_unref(s->fr);
            if (n < 0) return -1;
            s->bufn = n; s->bufpos = 0;
            if (n > 0) return 1;
            continue;
        }
        if (r == AVERROR_EOF) return 0;
        if (r != AVERROR(EAGAIN)) return -1;
        if (s->eof) return 0;
        r = av_read_frame(s->fmt, s->pkt);
        if (r < 0) { s->eof = 1; avcodec_send_packet(s->cc, NULL); continue; }
        if (s->pkt->stream_index == s->si) avcodec_send_packet(s->cc, s->pkt);
        av_packet_unref(s->pkt);
    }
}
static long ff_read(mm_decoder *d, int16_t *out, long frames)
{
    ff_st *s = d->st;
    long got = 0;
    if (s->silent) {
        if (frames > d->total_frames - s->pos) frames = (long)(d->total_frames - s->pos);
        if (frames < 0) frames = 0;
        memset(out, 0, (size_t)frames * (size_t)d->channels * 2);
        s->pos += frames;
        return frames;
    }
    while (got < frames) {
        if (s->bufpos >= s->bufn) {
            int r = ff_fill(d);
            if (r < 0) return got ? got : -1;
            if (r == 0) break;
        }
        long take = s->bufn - s->bufpos;
        if (take > frames - got) take = frames - got;
        memcpy(out + got * d->channels, s->buf + (long)s->bufpos * d->channels, (size_t)take * (size_t)d->channels * 2);
        s->bufpos += (int)take; got += take;
    }
    return got;
}
static int ff_seek(mm_decoder *d, long long frame)
{
    ff_st *s = d->st;
    if (s->silent) { s->pos = frame; return 0; }
    AVStream *st = s->fmt->streams[s->si];
    int64_t ts = av_rescale_q(frame, (AVRational){ 1, d->rate }, st->time_base);
    if (av_seek_frame(s->fmt, s->si, ts, AVSEEK_FLAG_BACKWARD) < 0) return -1;
    avcodec_flush_buffers(s->cc);
    s->eof = 0; s->bufn = s->bufpos = 0;
    return 0;
}
static void ff_close(mm_decoder *d)
{
    ff_st *s = d->st;
    if (!s) return;
    avcodec_free_context(&s->cc);
    avformat_close_input(&s->fmt);
    swr_free(&s->swr);
    av_packet_free(&s->pkt);
    av_frame_free(&s->fr);
    free(s->buf);
    free(s);
}
static void meta(char *dst, size_t n, AVDictionary *m, const char *k1, const char *k2)
{
    AVDictionaryEntry *e = av_dict_get(m, k1, NULL, 0);
    if (!e && k2) e = av_dict_get(m, k2, NULL, 0);
    if (e && e->value && !dst[0]) { size_t l = strnlen(e->value, n - 1); memcpy(dst, e->value, l); dst[l] = 0; }
}
mm_decoder *mm_dec_ffmpeg_open(const char *path)
{
    av_log_set_level(AV_LOG_QUIET);
    ff_st *s = calloc(1, sizeof *s);
    if (avformat_open_input(&s->fmt, path, NULL, NULL) < 0) { free(s); return NULL; }
    const AVCodec *codec = NULL;
    if (avformat_find_stream_info(s->fmt, NULL) < 0) goto fail;
    if ((s->si = av_find_best_stream(s->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0)) < 0 || !codec) {
        if (av_find_best_stream(s->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0) < 0 || s->fmt->duration <= 0) goto fail;
        mm_decoder *d = calloc(1, sizeof *d);
        s->silent = 1;
        d->rate = 44100; d->channels = 2;
        d->total_frames = s->fmt->duration * d->rate / AV_TIME_BASE;
        d->kbps = (int)(s->fmt->bit_rate / 1000);
        meta(d->title, sizeof d->title, s->fmt->metadata, "title", NULL);
        meta(d->artist, sizeof d->artist, s->fmt->metadata, "artist", "author");
        d->read = ff_read; d->seek = ff_seek; d->close = ff_close;
        d->st = s;
        return d;
    }
    s->cc = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(s->cc, s->fmt->streams[s->si]->codecpar);
    if (avcodec_open2(s->cc, codec, NULL) < 0) goto fail;
    int ch = s->cc->ch_layout.nb_channels > 1 ? 2 : 1;
    AVChannelLayout ol; av_channel_layout_default(&ol, ch);
    if (swr_alloc_set_opts2(&s->swr, &ol, AV_SAMPLE_FMT_S16, s->cc->sample_rate, &s->cc->ch_layout, s->cc->sample_fmt, s->cc->sample_rate, 0, NULL) < 0 ||
        swr_init(s->swr) < 0) goto fail;
    s->pkt = av_packet_alloc();
    s->fr = av_frame_alloc();
    mm_decoder *d = calloc(1, sizeof *d);
    d->rate = s->cc->sample_rate; d->channels = ch;
    AVStream *st = s->fmt->streams[s->si];
    if (st->duration > 0) d->total_frames = av_rescale_q(st->duration, st->time_base, (AVRational){ 1, d->rate });
    else if (s->fmt->duration > 0) d->total_frames = s->fmt->duration * d->rate / AV_TIME_BASE;
    else d->total_frames = -1;
    d->kbps = (int)((s->cc->bit_rate ? s->cc->bit_rate : s->fmt->bit_rate) / 1000);
    AVDictionary *m = s->fmt->metadata;
    meta(d->title, sizeof d->title, m, "title", NULL);
    meta(d->artist, sizeof d->artist, m, "artist", "author");
    meta(d->album, sizeof d->album, m, "album", "WM/AlbumTitle");
    m = st->metadata;
    meta(d->title, sizeof d->title, m, "title", NULL);
    meta(d->artist, sizeof d->artist, m, "artist", NULL);
    meta(d->album, sizeof d->album, m, "album", NULL);
    d->read = ff_read; d->seek = ff_seek; d->close = ff_close;
    d->st = s;
    return d;
fail:
    { mm_decoder tmp = { .st = s }; ff_close(&tmp); }
    return NULL;
}
