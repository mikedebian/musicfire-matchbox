#include "video.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
struct mm_video {
    AVFormatContext *fmt;
    AVCodecContext *cc;
    AVPacket *pkt;
    AVFrame *fr;
    int si, eof;
    double tb, sar;
    pthread_t th;
    pthread_mutex_t mu;
    int quit, seek, playing, aw, ah;
    double clock, clock_at, seek_to;
    uint32_t *front, *back;
    int fw, fh, bw, bh, fresh;
};
static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
static double clock_now(mm_video *v) { return v->clock + (v->playing ? now_s() - v->clock_at : 0); }
static void to_rgb(const AVFrame *f, uint32_t *out, int w, int h)
{
    int fmt = f->format, cx = 1, cy = 1, nv = 0;
    switch (fmt) {
    case AV_PIX_FMT_YUV420P: case AV_PIX_FMT_YUVJ420P: break;
    case AV_PIX_FMT_NV12: nv = 1; break;
    case AV_PIX_FMT_YUV422P: case AV_PIX_FMT_YUVJ422P: cy = 0; break;
    case AV_PIX_FMT_YUV444P: case AV_PIX_FMT_YUVJ444P: cx = 0; cy = 0; break;
    default: memset(out, 0, (size_t)w * h * 4); return;
    }
    int full = fmt == AV_PIX_FMT_YUVJ420P || fmt == AV_PIX_FMT_YUVJ422P || fmt == AV_PIX_FMT_YUVJ444P || f->color_range == AVCOL_RANGE_JPEG;
    int hd = f->colorspace == AVCOL_SPC_BT709 || (f->colorspace == AVCOL_SPC_UNSPECIFIED && f->height >= 720);
    int rv = hd ? 1836 : 1634, gu = hd ? 218 : 401, gv = hd ? 546 : 832, bu = hd ? 2163 : 2066;
    if (full) { rv = hd ? 1613 : 1436; gu = hd ? 192 : 352; gv = hd ? 479 : 731; bu = hd ? 1900 : 1815; }
    int ys = full ? 1024 : 1192, yo = full ? 0 : 16;
    for (int y = 0; y < h; y++) {
        int sy = (int)((long long)y * f->height / h), cyy = sy >> cy;
        const uint8_t *Y = f->data[0] + (size_t)sy * f->linesize[0];
        const uint8_t *U = f->data[1] + (size_t)cyy * f->linesize[1], *V = nv ? U + 1 : f->data[2] + (size_t)cyy * f->linesize[2];
        uint32_t *o = out + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            int sx = (int)((long long)x * f->width / w), c = nv ? (sx >> 1) * 2 : sx >> cx;
            int yy = (Y[sx] - yo) * ys, u = U[c] - 128, vv = V[c] - 128;
            int r = (yy + rv * vv) >> 10, g = (yy - gu * u - gv * vv) >> 10, b = (yy + bu * u) >> 10;
            r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
            o[x] = 0xff000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
        }
    }
}
static void fit(const mm_video *v, int aw, int ah, int *w, int *h)
{
    double ar = v->cc->width * v->sar / (v->cc->height ? v->cc->height : 1);
    *w = aw; *h = (int)(aw / ar + 0.5);
    if (*h > ah) { *h = ah; *w = (int)(ah * ar + 0.5); }
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}
static int next_frame(mm_video *v)
{
    for (;;) {
        int r = avcodec_receive_frame(v->cc, v->fr);
        if (r == 0) return 1;
        if (r == AVERROR_EOF) return 0;
        if (v->eof) return 0;
        if (av_read_frame(v->fmt, v->pkt) < 0) { v->eof = 1; avcodec_send_packet(v->cc, NULL); continue; }
        if (v->pkt->stream_index == v->si) avcodec_send_packet(v->cc, v->pkt);
        av_packet_unref(v->pkt);
    }
}
static void *run(void *p)
{
    mm_video *v = p;
    int have = 0;
    while (1) {
        pthread_mutex_lock(&v->mu);
        int quit = v->quit, seek = v->seek, aw = v->aw, ah = v->ah;
        double t = clock_now(v), to = v->seek_to;
        v->seek = 0;
        pthread_mutex_unlock(&v->mu);
        if (quit) break;
        if (seek) {
            av_seek_frame(v->fmt, v->si, (int64_t)(to / v->tb), AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(v->cc);
            v->eof = 0; have = 0;
        }
        if (!have && !(have = next_frame(v))) { struct timespec s = { 0, 10000000 }; nanosleep(&s, NULL); continue; }
        int64_t ts = v->fr->best_effort_timestamp;
        double pts = ts == AV_NOPTS_VALUE ? t : ts * v->tb;
        if (pts > t + 0.005) { struct timespec s = { 0, 5000000 }; nanosleep(&s, NULL); continue; }
        have = 0;
        if (pts < t - 0.25 || aw <= 0 || ah <= 0) { av_frame_unref(v->fr); continue; }
        int w, h;
        fit(v, aw, ah, &w, &h);
        if (w != v->bw || h != v->bh) { free(v->back); v->back = malloc((size_t)w * h * 4); v->bw = w; v->bh = h; }
        if (v->back) to_rgb(v->fr, v->back, w, h);
        av_frame_unref(v->fr);
        pthread_mutex_lock(&v->mu);
        uint32_t *x = v->front; v->front = v->back; v->back = x;
        int tw = v->fw, th = v->fh; v->fw = v->bw; v->fh = v->bh; v->bw = tw; v->bh = th;
        v->fresh = 1;
        pthread_mutex_unlock(&v->mu);
    }
    return NULL;
}
mm_video *mm_video_open(const char *path)
{
    mm_video *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    av_log_set_level(AV_LOG_QUIET);
    const AVCodec *codec = NULL;
    if (avformat_open_input(&v->fmt, path, NULL, NULL) < 0) { free(v); return NULL; }
    if (avformat_find_stream_info(v->fmt, NULL) < 0 || (v->si = av_find_best_stream(v->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0)) < 0 || !codec
        || (v->fmt->streams[v->si]->disposition & AV_DISPOSITION_ATTACHED_PIC)) goto fail;
    AVStream *st = v->fmt->streams[v->si];
    v->cc = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(v->cc, st->codecpar);
    v->cc->thread_count = 0;
    if (avcodec_open2(v->cc, codec, NULL) < 0 || v->cc->width <= 0 || v->cc->height <= 0) goto fail;
    v->tb = av_q2d(st->time_base);
    AVRational sar = av_guess_sample_aspect_ratio(v->fmt, st, NULL);
    v->sar = sar.num > 0 && sar.den > 0 ? av_q2d(sar) : 1;
    v->pkt = av_packet_alloc(); v->fr = av_frame_alloc();
    pthread_mutex_init(&v->mu, NULL);
    v->clock_at = now_s();
    if (pthread_create(&v->th, NULL, run, v)) { pthread_mutex_destroy(&v->mu); goto fail; }
    return v;
fail:
    avcodec_free_context(&v->cc);
    avformat_close_input(&v->fmt);
    av_packet_free(&v->pkt); av_frame_free(&v->fr);
    free(v);
    return NULL;
}
void mm_video_close(mm_video *v)
{
    if (!v) return;
    pthread_mutex_lock(&v->mu); v->quit = 1; pthread_mutex_unlock(&v->mu);
    pthread_join(v->th, NULL);
    pthread_mutex_destroy(&v->mu);
    avcodec_free_context(&v->cc);
    avformat_close_input(&v->fmt);
    av_packet_free(&v->pkt); av_frame_free(&v->fr);
    free(v->front); free(v->back);
    free(v);
}
void mm_video_set(mm_video *v, double t, int playing, int aw, int ah)
{
    pthread_mutex_lock(&v->mu);
    if (playing && v->playing && (t < clock_now(v) - 1.0 || t > clock_now(v) + 1.0)) { v->seek = 1; v->seek_to = t; }
    if (!playing && (t < v->clock - 0.5 || t > v->clock + 0.5)) { v->seek = 1; v->seek_to = t; }
    v->clock = t; v->clock_at = now_s(); v->playing = playing;
    v->aw = aw; v->ah = ah;
    pthread_mutex_unlock(&v->mu);
}
int mm_video_take(mm_video *v, mm_canvas *out)
{
    pthread_mutex_lock(&v->mu);
    int got = v->fresh && v->front;
    if (got) {
        if (out->w != v->fw || out->h != v->fh || !out->px) {
            mm_canvas_free(out);
            if (mm_canvas_init(out, v->fw, v->fh)) got = 0;
        }
        if (got) for (int y = 0; y < v->fh; y++) memcpy(out->px + (size_t)y * out->stride, v->front + (size_t)y * v->fw, (size_t)v->fw * 4);
        v->fresh = 0;
    }
    pthread_mutex_unlock(&v->mu);
    return got;
}
