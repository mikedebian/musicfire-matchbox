#include "image.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
const char *mm_image_mime(const void *data, size_t n)
{
    const unsigned char *p = data;
    if (n >= 3 && p[0] == 0xff && p[1] == 0xd8) return "image/jpeg";
    if (n >= 8 && !memcmp(p, "\x89PNG", 4)) return "image/png";
    if (n >= 2 && p[0] == 'B' && p[1] == 'M') return "image/bmp";
    if (n >= 6 && !memcmp(p, "GIF8", 4)) return "image/gif";
    return NULL;
}
static enum AVCodecID codec_of(const char *mime)
{
    if (!mime) return AV_CODEC_ID_NONE;
    if (!strcmp(mime, "image/jpeg")) return AV_CODEC_ID_MJPEG;
    if (!strcmp(mime, "image/png")) return AV_CODEC_ID_PNG;
    if (!strcmp(mime, "image/bmp")) return AV_CODEC_ID_BMP;
    if (!strcmp(mime, "image/gif")) return AV_CODEC_ID_GIF;
    return AV_CODEC_ID_NONE;
}
static inline uint32_t clamp8(int v) { return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static inline uint32_t yuv(int y, int u, int v, int full)
{
    int c = full ? y : (y - 16) * 298 / 256, d = u - 128, e = v - 128;
    int r = c + (full ? 359 * e / 256 : 409 * e / 256);
    int g = c - (full ? (88 * d + 183 * e) / 256 : (100 * d + 208 * e) / 256);
    int b = c + (full ? 454 * d / 256 : 516 * d / 256);
    return 0xff000000u | clamp8(r) << 16 | clamp8(g) << 8 | clamp8(b);
}
static int keep_alpha;
static int convert(const AVFrame *f, mm_canvas *out)
{
    int w = f->width, h = f->height;
    if (w <= 0 || h <= 0 || mm_canvas_init(out, w, h)) return -1;
    enum AVPixelFormat fmt = f->format;
    for (int y = 0; y < h; y++) {
        uint32_t *d = out->px + y * out->stride;
        const uint8_t *s0 = f->data[0] + y * f->linesize[0];
        switch (fmt) {
        case AV_PIX_FMT_YUVJ420P: case AV_PIX_FMT_YUV420P:
        case AV_PIX_FMT_YUVJ422P: case AV_PIX_FMT_YUV422P:
        case AV_PIX_FMT_YUVJ444P: case AV_PIX_FMT_YUV444P:
        case AV_PIX_FMT_YUVJ440P: case AV_PIX_FMT_YUV440P: {
            int full = fmt == AV_PIX_FMT_YUVJ420P || fmt == AV_PIX_FMT_YUVJ422P || fmt == AV_PIX_FMT_YUVJ444P || fmt == AV_PIX_FMT_YUVJ440P;
            int hs = (fmt == AV_PIX_FMT_YUVJ444P || fmt == AV_PIX_FMT_YUV444P || fmt == AV_PIX_FMT_YUVJ440P || fmt == AV_PIX_FMT_YUV440P) ? 0 : 1;
            int vs = (fmt == AV_PIX_FMT_YUVJ420P || fmt == AV_PIX_FMT_YUV420P || fmt == AV_PIX_FMT_YUVJ440P || fmt == AV_PIX_FMT_YUV440P) ? 1 : 0;
            const uint8_t *u = f->data[1] + (y >> vs) * f->linesize[1], *v = f->data[2] + (y >> vs) * f->linesize[2];
            for (int x = 0; x < w; x++) d[x] = yuv(s0[x], u[x >> hs], v[x >> hs], full);
            break;
        }
        case AV_PIX_FMT_GRAY8:
            for (int x = 0; x < w; x++) d[x] = 0xff000000u | (uint32_t)s0[x] * 0x010101u;
            break;
        case AV_PIX_FMT_RGB24:
            for (int x = 0; x < w; x++) d[x] = 0xff000000u | (uint32_t)s0[3 * x] << 16 | (uint32_t)s0[3 * x + 1] << 8 | s0[3 * x + 2];
            break;
        case AV_PIX_FMT_BGR24:
            for (int x = 0; x < w; x++) d[x] = 0xff000000u | (uint32_t)s0[3 * x + 2] << 16 | (uint32_t)s0[3 * x + 1] << 8 | s0[3 * x];
            break;
        case AV_PIX_FMT_RGBA: case AV_PIX_FMT_BGRA: case AV_PIX_FMT_ARGB: case AV_PIX_FMT_ABGR: case AV_PIX_FMT_BGR0: case AV_PIX_FMT_RGB0:
            for (int x = 0; x < w; x++) {
                const uint8_t *q = s0 + 4 * x;
                int r, g, b, a = 255;
                switch (fmt) {
                case AV_PIX_FMT_RGBA: r = q[0]; g = q[1]; b = q[2]; a = q[3]; break;
                case AV_PIX_FMT_BGRA: b = q[0]; g = q[1]; r = q[2]; a = q[3]; break;
                case AV_PIX_FMT_ARGB: a = q[0]; r = q[1]; g = q[2]; b = q[3]; break;
                case AV_PIX_FMT_ABGR: a = q[0]; b = q[1]; g = q[2]; r = q[3]; break;
                case AV_PIX_FMT_BGR0: b = q[0]; g = q[1]; r = q[2]; break;
                default: r = q[0]; g = q[1]; b = q[2]; break;
                }
                if (keep_alpha) { d[x] = (uint32_t)a << 24 | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b; continue; }
                r = (r * a + 255 * (255 - a)) / 255; g = (g * a + 255 * (255 - a)) / 255; b = (b * a + 255 * (255 - a)) / 255;
                d[x] = 0xff000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
            }
            break;
        case AV_PIX_FMT_PAL8: {
            const uint32_t *pal = (const uint32_t *)f->data[1];
            for (int x = 0; x < w; x++) d[x] = 0xff000000u | (pal[s0[x]] & 0xffffff);
            break;
        }
        case AV_PIX_FMT_GRAY16BE: case AV_PIX_FMT_GRAY16LE:
            for (int x = 0; x < w; x++) { uint32_t g = s0[2 * x + (fmt == AV_PIX_FMT_GRAY16LE)]; d[x] = 0xff000000u | g * 0x010101u; }
            break;
        case AV_PIX_FMT_RGB48BE: case AV_PIX_FMT_RGBA64BE:
            for (int x = 0; x < w; x++) { int k = fmt == AV_PIX_FMT_RGB48BE ? 6 : 8; const uint8_t *q = s0 + k * x; d[x] = 0xff000000u | (uint32_t)q[0] << 16 | (uint32_t)q[2] << 8 | q[4]; }
            break;
        case AV_PIX_FMT_MONOBLACK: case AV_PIX_FMT_MONOWHITE:
            for (int x = 0; x < w; x++) { int bit = s0[x >> 3] >> (7 - (x & 7)) & 1; if (fmt == AV_PIX_FMT_MONOWHITE) bit = !bit; d[x] = bit ? 0xffffffffu : 0xff000000u; }
            break;
        default:
            mm_canvas_free(out);
            return -1;
        }
    }
    return 0;
}
int mm_image_decode(const void *data, size_t n, mm_canvas *out)
{
    memset(out, 0, sizeof *out);
    enum AVCodecID id = codec_of(mm_image_mime(data, n));
    const AVCodec *codec = id != AV_CODEC_ID_NONE ? avcodec_find_decoder(id) : NULL;
    if (!codec) return -1;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    AVPacket *pkt = av_packet_alloc();
    AVFrame *fr = av_frame_alloc();
    int r = -1;
    if (ctx && pkt && fr && avcodec_open2(ctx, codec, NULL) == 0 && av_new_packet(pkt, (int)n) == 0) {
        memcpy(pkt->data, data, n);
        if (avcodec_send_packet(ctx, pkt) == 0) {
            avcodec_send_packet(ctx, NULL);
            if (avcodec_receive_frame(ctx, fr) == 0) r = convert(fr, out);
        }
    }
    av_frame_free(&fr);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    return r;
}
int mm_image_load(const char *path, mm_canvas *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (64L << 20)) { fclose(f); return -1; }
    unsigned char *b = malloc((size_t)n);
    int ok = b && fread(b, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    int r = ok ? mm_image_decode(b, (size_t)n, out) : -1;
    free(b);
    return r;
}
unsigned char *mm_image_png(const mm_canvas *c, size_t *n)
{
    *n = 0;
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_PNG);
    if (!codec) return NULL;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    AVFrame *fr = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();
    unsigned char *out = NULL;
    if (!ctx || !fr || !pkt) goto done;
    ctx->width = c->w; ctx->height = c->h; ctx->pix_fmt = AV_PIX_FMT_RGB24; ctx->time_base = (AVRational){ 1, 1 };
    if (avcodec_open2(ctx, codec, NULL) < 0) goto done;
    fr->format = AV_PIX_FMT_RGB24; fr->width = c->w; fr->height = c->h;
    if (av_frame_get_buffer(fr, 0) < 0) goto done;
    for (int y = 0; y < c->h; y++) {
        uint8_t *d = fr->data[0] + y * fr->linesize[0];
        const uint32_t *s = c->px + y * c->stride;
        for (int x = 0; x < c->w; x++) { d[3 * x] = (uint8_t)(s[x] >> 16); d[3 * x + 1] = (uint8_t)(s[x] >> 8); d[3 * x + 2] = (uint8_t)s[x]; }
    }
    if (avcodec_send_frame(ctx, fr) < 0) goto done;
    avcodec_send_frame(ctx, NULL);
    if (avcodec_receive_packet(ctx, pkt) == 0) {
        out = malloc((size_t)pkt->size);
        if (out) { memcpy(out, pkt->data, (size_t)pkt->size); *n = (size_t)pkt->size; }
    }
done:
    av_packet_free(&pkt);
    av_frame_free(&fr);
    avcodec_free_context(&ctx);
    return out;
}
int mm_image_load_anim(const char *path, mm_canvas **frames, int **delays, int *n)
{
    *frames = NULL; *delays = NULL; *n = 0;
    AVFormatContext *fc = NULL;
    if (avformat_open_input(&fc, path, NULL, NULL) < 0) return -1;
    int si = avformat_find_stream_info(fc, NULL) >= 0 ? av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0) : -1;
    const AVCodec *codec = si >= 0 ? avcodec_find_decoder(fc->streams[si]->codecpar->codec_id) : NULL;
    AVCodecContext *ctx = codec ? avcodec_alloc_context3(codec) : NULL;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *fr = av_frame_alloc();
    int cap = 0;
    if (!ctx || !pkt || !fr || avcodec_parameters_to_context(ctx, fc->streams[si]->codecpar) < 0 || avcodec_open2(ctx, codec, NULL) < 0) goto done;
    AVRational tb = fc->streams[si]->time_base;
    int eof = 0;
    while (*n < 256) {
        int64_t dur = 0;
        if (!eof) {
            int rr = av_read_frame(fc, pkt);
            if (rr < 0) { eof = 1; avcodec_send_packet(ctx, NULL); }
            else {
                if (pkt->stream_index == si) { dur = pkt->duration; avcodec_send_packet(ctx, pkt); }
                av_packet_unref(pkt);
                if (pkt->stream_index != si && rr >= 0) continue;
            }
        }
        int got = avcodec_receive_frame(ctx, fr);
        if (got == AVERROR(EAGAIN)) { if (eof) break; continue; }
        if (got < 0) break;
        if (*n == cap) {
            cap = cap ? cap * 2 : 8;
            *frames = realloc(*frames, sizeof **frames * (size_t)cap);
            *delays = realloc(*delays, sizeof **delays * (size_t)cap);
        }
        keep_alpha = 1;
        int ok = convert(fr, &(*frames)[*n]) == 0;
        keep_alpha = 0;
        int64_t d = fr->duration > 0 ? fr->duration : dur;
        (*delays)[*n] = (int)(d * 1000 * tb.num / (tb.den ? tb.den : 100));
        av_frame_unref(fr);
        if (ok) (*n)++;
    }
done:
    av_frame_free(&fr);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    avformat_close_input(&fc);
    return *n ? 0 : -1;
}
unsigned char *mm_image_jpeg(const mm_canvas *c, size_t *n)
{
    *n = 0;
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
    if (!codec || c->w <= 0 || c->h <= 0) return NULL;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    AVFrame *fr = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();
    unsigned char *out = NULL;
    if (!ctx || !fr || !pkt) goto done;
    ctx->width = c->w; ctx->height = c->h; ctx->pix_fmt = AV_PIX_FMT_YUVJ420P; ctx->time_base = (AVRational){ 1, 1 };
    ctx->flags |= AV_CODEC_FLAG_QSCALE;
    ctx->global_quality = FF_QP2LAMBDA * 2;
    if (avcodec_open2(ctx, codec, NULL) < 0) goto done;
    fr->format = AV_PIX_FMT_YUVJ420P; fr->width = c->w; fr->height = c->h;
    fr->quality = ctx->global_quality;
    if (av_frame_get_buffer(fr, 0) < 0) goto done;
    for (int y = 0; y < c->h; y += 2)
        for (int x = 0; x < c->w; x += 2) {
            int sr = 0, sg = 0, sb = 0, k = 0;
            for (int dy = 0; dy < 2 && y + dy < c->h; dy++)
                for (int dx = 0; dx < 2 && x + dx < c->w; dx++) {
                    uint32_t p = c->px[(y + dy) * c->stride + x + dx];
                    int a = (int)(p >> 24), r = (int)(p >> 16) & 255, g = (int)(p >> 8) & 255, b = (int)p & 255;
                    r = (r * a + 255 * (255 - a)) / 255; g = (g * a + 255 * (255 - a)) / 255; b = (b * a + 255 * (255 - a)) / 255;
                    int Y = (77 * r + 150 * g + 29 * b + 128) >> 8;
                    fr->data[0][(y + dy) * fr->linesize[0] + x + dx] = (uint8_t)(Y > 255 ? 255 : Y);
                    sr += r; sg += g; sb += b; k++;
                }
            sr /= k; sg /= k; sb /= k;
            int cb = 128 + ((-43 * sr - 85 * sg + 128 * sb + 128) >> 8), cr = 128 + ((128 * sr - 107 * sg - 21 * sb + 128) >> 8);
            fr->data[1][(y / 2) * fr->linesize[1] + x / 2] = (uint8_t)(cb < 0 ? 0 : cb > 255 ? 255 : cb);
            fr->data[2][(y / 2) * fr->linesize[2] + x / 2] = (uint8_t)(cr < 0 ? 0 : cr > 255 ? 255 : cr);
        }
    if (avcodec_send_frame(ctx, fr) < 0) goto done;
    avcodec_send_frame(ctx, NULL);
    if (avcodec_receive_packet(ctx, pkt) == 0) {
        out = malloc((size_t)pkt->size);
        if (out) { memcpy(out, pkt->data, (size_t)pkt->size); *n = (size_t)pkt->size; }
    }
done:
    av_packet_free(&pkt);
    av_frame_free(&fr);
    avcodec_free_context(&ctx);
    return out;
}
