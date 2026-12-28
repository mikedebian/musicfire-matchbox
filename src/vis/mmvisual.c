#include "mmvisual.h"
#include "smokehd.h"
#include "render_sw.h"
#include <time.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
const char *const mm_vis_module_name[MM_VIS_MODULES] = { "Spectrometer", "Stereo Spectrometer", "Amazing Colors", "Dancing Stars" };
#define BW 288
#define M 44
#define BH (177 + 128 + 1)
#define AT(x,y) (((y) + M) * BW + (x) + M)
struct mm_vis {
    int module;
    char skin[64];
    unsigned rnd;
    uint32_t pal[256];
    int pal_next;
    int color_off;
    int transform;
    int rot, zoom;
    int flip;
    double peak[3][19], speed[3][19];
    uint8_t spec[2][576];
    uint32_t *col;
    int *src;
    uint32_t frame[200 * 200], prev[200 * 200];
    double acc;
    int have_frame;
    int want_w, want_h;
    long cap;
    mm_smokehd *hd;
    int hd_started;
    double q, q_at;
    uint32_t *mix; size_t nmix;
    int nsub_want, nsub, sub;
    long subs_done;
    double D, dt_est, tp1, tp2, behind;
    mm_smokehd_step *base;
};
static int vrand(mm_vis *v) { v->rnd = v->rnd * 214013u + 2531011u; return (int)((v->rnd >> 16) & 0x7fff); }
int mm_vis_module(const mm_vis *v) { return v->module; }
static void pal_set(mm_vis *v, int which)
{
    for (int k = 0; k < 256; k++) {
        int64_t r = 0;
        int lo = -256 + 2 * k, c1 = lo < 0 ? (3 * k) / 2 + 0x40 : 255, c2 = lo < 0 ? 0 : lo;
        switch (which) {
        case 0: {
            int64_t acc = (int64_t)k * 0xffff00;
            int32_t acc32 = (int32_t)(uint32_t)acc;
            r = (int64_t)(k * k) / 255 + ((int64_t)acc32 - ((k - 128) * (k - 128)) / 65 + 0xffff) * 0x100;
            break;
        }
        case 1: r = ((int64_t)(c2 * 256 + k) * 256) + c1; break;
        case 2: {
            int i2 = 255 - k, i3 = 3 * k, i5 = k - 127, i4 = i2 * i2, i1 = (i5 - 1) * i5;
            r = ((int64_t)(i4 / 255 + (i3 / 4) * 256) * 256 - i1 / 64) + 0x4000ff;
            break;
        }
        case 3: r = ((int64_t)(c1 * 256 + c2) * 256) + k; break;
        case 4: {
            int u = -256 + 2 * k, c = u < 0x80 ? (4 * k) / 3 : 255, u1 = u < 0 ? 0 : u;
            r = (int64_t)(u1 * 256 + c) * 256 + (k >> 1) + 0x80;
            break;
        }
        case 5: r = (int64_t)(c2 + k * 256) * 256 + c1; break;
        default: r = ((int64_t)(c1 * 256 + k) * 256) + c2; break;
        }
        v->pal[k] = (uint32_t)r;
    }
}
static void pal_next(mm_vis *v) { v->pal_next %= 7; pal_set(v, v->pal_next); v->pal_next++; }
static int edges[20];
static void make_edges(void)
{
    if (edges[19]) return;
    for (int i = 0; i < 19; i++) {
        int64_t e = ((int64_t)576 * (30 * i) * (30 * i) * 0x1948b0fdLL) >> 47;
        if (i && e <= edges[i - 1]) e = edges[i - 1] + 1;
        edges[i] = (int)e;
    }
    edges[19] = 0x240;
}
int mm_vis_band(const uint8_t spec[2][576], int b, int *left, int *right)
{
    make_edges();
    int lo = edges[b], hi = edges[b + 1], sl = 0, sr = 0;
    for (int i = lo; i < hi; i++) { sl += spec[0][i]; sr += spec[1][i]; }
    int w = (b * 50) / 19 + 90, n = hi - lo;
    int l = ((w * sl) / 100) / n, r = ((w * sr) / 100) / n;
    if (left) *left = l;
    if (right) *right = r;
    return (r + l) / 2;
}
static const uint8_t logtab[64] = { 0, 0, 6, 10, 12, 14, 16, 17, 18, 19, 20, 21, 22, 22, 23, 23, 24, 24, 25, 25, 26, 26, 27, 27,
    28, 28, 28, 29, 29, 29, 29, 30, 30, 30, 31, 31, 31, 31, 31, 32, 32, 32, 32, 33, 33, 33, 33, 33, 34, 34, 34, 34, 34, 34, 35, 35,
    35, 35, 35, 35, 35, 36, 36, 36 };
static void fft2048(float *re, float *im)
{
    static int rev[2048];
    static float cs[1024], sn[1024];
    if (!rev[1]) {
        for (int i = 0; i < 2048; i++) { int r = 0; for (int b = 0; b < 11; b++) if (i & (1 << b)) r |= 1 << (10 - b); rev[i] = r; }
        for (int i = 0; i < 1024; i++) { cs[i] = (float)cos(2 * M_PI * i / 2048); sn[i] = (float)-sin(2 * M_PI * i / 2048); }
    }
    for (int i = 0; i < 2048; i++) { int j = rev[i]; if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (int len = 2; len <= 2048; len <<= 1) {
        int h = len >> 1, st = 2048 / len;
        for (int i = 0; i < 2048; i += len)
            for (int k = 0; k < h; k++) {
                float wr = cs[k * st], wi = sn[k * st];
                int a = i + k, b = a + h;
                float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
            }
    }
}
void mm_vis_analyse(const int16_t *pcm, uint8_t spec[2][576])
{
    static float re[2048], im[2048];
    for (int ch = 0; ch < 2; ch++) {
        for (int i = 0; i < 2048; i++) { re[i] = pcm[i * 2 + ch]; im[i] = 0; }
        fft2048(re, im);
        for (int k = 0; k < 576; k++) {
            double m = hypot(re[k], im[k]) / 32.0;
            unsigned u = (unsigned)(m / 16.0);
            int c = 0;
            while (u > 63) { c += 36; u >>= 6; }
            spec[ch][k] = (uint8_t)((c + logtab[u]) * 2);
        }
    }
}
static void make_map(mm_vis *v)
{
    static const int shift[4][2] = { { 2, 1 }, { -2, 1 }, { 1, -2 }, { -1, -2 } };
    for (int y = 0; y < 200; y++)
        for (int x = 0; x < 200; x++) {
            int e = AT(x, y);
            if (v->transform < 4) v->src[e] = e + shift[v->transform][1] * BW + shift[v->transform][0];
            else {
                int u = x - 100, w = y - 100;
                int dy = (60 * w + v->rot * u) / v->zoom - w, dx = (60 * u - v->rot * w) / v->zoom - u;
                v->src[e] = e + dy * BW + dx;
            }
        }
}
static inline uint32_t blur4(const uint32_t *c, int s, int a, int b, int d)
{
    uint32_t t = ((c[s] & 0xfcfcfc) + (c[s + a] & 0xfcfcfc) + (c[s + b] & 0xfcfcfc) + (c[s + d] & 0xfcfcfc)) >> 2;
    return t - ((t & 0xc0c0c0) >> 6);
}
static void pass_shift(mm_vis *v, int up, int side)
{
    for (int yi = 0; yi < 200; yi++) {
        int y = up ? 199 - yi : yi;
        for (int x = 0; x < 200; x++) {
            int e = AT(x, y), s = v->src[e];
            uint32_t t = blur4(v->col, s, BW, BW + side, side);
            v->col[e] = t;
            v->frame[y * 200 + x] = t;
        }
    }
}
static void quad(mm_vis *v, int x0, int x1, int y0, int y1, int nr, int nc)
{
    int dx = x1 >= x0 ? 1 : -1, dy = y1 >= y0 ? 1 : -1;
    for (int y = y0;; y += dy) {
        for (int x = x0;; x += dx) {
            int e = AT(x, y), s = v->src[e];
            uint32_t t = blur4(v->col, s, nr * BW, nr * BW + nc, nc);
            v->col[e] = t;
            v->frame[y * 200 + x] = t;
            if (x == x1) break;
        }
        if (y == y1) break;
    }
}
static void pass_d60(mm_vis *v)
{
    quad(v, 100, 199, 0, 99, 1, -1);
    quad(v, 199, 100, 100, 199, -1, -1);
    quad(v, 99, 0, 199, 100, -1, 1);
    quad(v, 0, 99, 99, 0, 1, 1);
}
static void pass_36a0(mm_vis *v)
{
    quad(v, 199, 100, 99, 0, 1, -1);
    quad(v, 99, 0, 0, 99, 1, 1);
    quad(v, 0, 99, 100, 199, -1, 1);
    quad(v, 100, 199, 199, 100, -1, -1);
}
static const signed char disc[20][20][2] = {
#define P(a,b) { a, b }
    { P(0,0) }, { P(0,1) }, { P(0,1), P(-1,2) }, { P(-1,2), P(-2,3), P(-2,3) },
    { P(-1,2), P(-2,3), P(-3,4), P(-3,4) }, { P(-1,2), P(-3,4), P(-3,4), P(-4,5), P(-4,5) },
    { P(-1,2), P(-3,4), P(-4,5), P(-4,5), P(-5,6), P(-5,6) },
    { P(-2,3), P(-3,4), P(-4,5), P(-5,6), P(-6,7), P(-6,7), P(-6,7) },
    { P(-2,3), P(-4,5), P(-5,6), P(-6,7), P(-6,7), P(-7,8), P(-7,8), P(-7,8) },
    { P(-2,3), P(-4,5), P(-5,6), P(-6,7), P(-7,8), P(-7,8), P(-8,9), P(-8,9), P(-8,9) },
    { P(-2,3), P(-4,5), P(-6,7), P(-7,8), P(-7,8), P(-8,9), P(-8,9), P(-9,10), P(-9,10), P(-9,10) },
    { P(-2,3), P(-5,6), P(-6,7), P(-7,8), P(-8,9), P(-9,10), P(-9,10), P(-9,10), P(-10,11), P(-10,11), P(-10,11) },
    { P(-2,3), P(-5,6), P(-6,7), P(-7,8), P(-8,9), P(-9,10), P(-10,11), P(-10,11), P(-10,11), P(-11,12), P(-11,12), P(-11,12) },
    { P(-3,4), P(-5,6), P(-7,8), P(-8,9), P(-9,10), P(-10,11), P(-10,11), P(-11,12), P(-11,12), P(-12,13), P(-12,13), P(-12,13), P(-12,13) },
    { P(-3,4), P(-5,6), P(-7,8), P(-8,9), P(-9,10), P(-10,11), P(-11,12), P(-11,12), P(-12,13), P(-12,13), P(-13,14), P(-13,14), P(-13,14), P(-13,14) },
    { P(-3,4), P(-6,7), P(-7,8), P(-9,10), P(-10,11), P(-11,12), P(-11,12), P(-12,13), P(-13,14), P(-13,14), P(-13,14), P(-14,15), P(-14,15), P(-14,15), P(-14,15) },
    { P(-3,4), P(-6,7), P(-8,9), P(-9,10), P(-10,11), P(-11,12), P(-12,13), P(-13,14), P(-13,14), P(-14,15), P(-14,15), P(-14,15), P(-15,16), P(-15,16), P(-15,16), P(-15,16) },
    { P(-3,4), P(-6,7), P(-8,9), P(-9,10), P(-11,12), P(-12,13), P(-12,13), P(-13,14), P(-14,15), P(-14,15), P(-15,16), P(-15,16), P(-15,16), P(-16,17), P(-16,17), P(-16,17), P(-16,17) },
    { P(-3,4), P(-6,7), P(-8,9), P(-10,11), P(-11,12), P(-12,13), P(-13,14), P(-14,15), P(-14,15), P(-15,16), P(-15,16), P(-16,17), P(-16,17), P(-16,17), P(-17,18), P(-17,18), P(-17,18), P(-17,18) },
    { P(-3,4), P(-6,7), P(-8,9), P(-10,11), P(-11,12), P(-12,13), P(-13,14), P(-14,15), P(-15,16), P(-15,16), P(-16,17), P(-16,17), P(-17,18), P(-17,18), P(-17,18), P(-18,19), P(-18,19), P(-18,19), P(-18,19) },
#undef P
};
static void put_span(mm_vis *v, mm_smokehd_step *job, int r, int x0, int x1, uint32_t color)
{
    if (!job) { for (int x = x0; x < x1; x++) v->col[r * BW + x] |= color; return; }
    if (job->nspan < (int)(sizeof job->span / sizeof *job->span))
        job->span[job->nspan++] = (mm_smokehd_span){ (short)r, (short)x0, (short)x1, color };
}
static void draw_discs(mm_vis *v, mm_smokehd_step *job)
{
    int cx = 0x3a;
    for (int k = 0; k < 19; k++) {
        uint32_t color = v->pal[((k * 255) / 19 + v->color_off) & 0xff];
        int a = mm_vis_band((const uint8_t (*)[576])v->spec, k, NULL, NULL);
        if (a <= 0) continue;
        a = (a * 200 - 200) / 200;
        int s = (a >> 4) + 2;
        if (s > 19) s = 19;
        int bot = 0xf4 - a, mid = bot - s, top = mid - s, p = 0;
        if (job && job->ndisc < 19) {
            int x0 = disc[s][s - 1][0], x1 = disc[s][s - 1][1];
            job->disc[job->ndisc].cx = (float)(cx + (x0 + x1) / 2.0);
            job->disc[job->ndisc].cy = (float)(mid + 1);
            job->disc[job->ndisc].rx = (float)((x1 - x0) / 2.0);
            job->disc[job->ndisc].ry = (float)s;
            job->disc[job->ndisc++].color = color;
        }
        if (top < 0x2b) { p = 0x2b - top; top = 0x2b; }
        if (mid > 0xf3) mid = 0xf3;
        if (bot > 0xf3) bot = 0xf3;
        int r = top + 1;
        for (; r <= mid; r++, p++)
            put_span(v, job, r, cx + disc[s][p][0], cx + disc[s][p][1], color);
        for (; r <= bot; r++) {
            if (p > 0) p--;
            put_span(v, job, r, cx + disc[s][p][0], cx + disc[s][p][1], color);
        }
        cx += 9;
    }
}
static void draw_dots(mm_vis *v)
{
    uint32_t color = v->pal[v->color_off & 0xff];
    for (int k = 0; k < 200; k++) {
        int a = v->spec[0][(k * 0x240) / 200] >> 1;
        v->col[(110 + a) * BW + M + k] |= color;
        v->col[(177 + a) * BW + M + k] |= color;
    }
}
static void smoke_step_job(mm_vis *v, mm_smokehd_step *job)
{
    int changed = 0;
    int r = vrand(v);
    if (r < 600) {
        int t = vrand(v) & 7;
        if (v->transform != t) { changed = 1; v->transform = t; }
    } else if (r < 5000) v->color_off = (v->color_off + (vrand(v) & 0xf)) & 0xff;
    else if (r < 6000) pal_next(v);
    int nrot = v->rot, nzoom = v->zoom, regen = changed;
    if (v->transform >= 4) {
        int r2 = vrand(v);
        if (r2 < 400) { if (v->rot != -11) { nrot = -11; regen = 1; } }
        else if (r2 < 800) { if (v->rot != 11) { nrot = 11; regen = 1; } }
        else if (r2 < 1400) { if (v->rot != 0) { nrot = 0; regen = 1; } }
        else if (r2 < 4000) { int z = vrand(v) % 11 + 0x38; if (z != v->zoom) { nzoom = z; regen = 1; } }
    }
    if (regen) {
        v->rot = nrot; v->zoom = nzoom;
        if (!job) make_map(v);
        v->flip = !v->flip;
    }
    if (job) {
        job->nspan = 0; job->ndisc = 0;
        job->dots = v->module != MM_VIS_COLORS;
        job->nsub = 1; job->sub = 0; job->period_ms = 1000.0 / MM_VIS_STEP_HZ;
        job->transform = v->transform; job->rot = v->rot; job->zoom = v->zoom;
        job->order = v->rot > 0 ? 0 : (v->rot < 0 || !v->flip) ? 1 : 0;
        job->dot_color = v->pal[v->color_off & 0xff];
        memcpy(job->spec0, v->spec[0], sizeof job->spec0);
        if (!job->dots) draw_discs(v, job);
        vrand(v);
        return;
    }
    if (v->module == MM_VIS_COLORS) draw_discs(v, NULL); else draw_dots(v);
    vrand(v);
    memcpy(v->prev, v->frame, sizeof v->frame);
    int side = v->transform == 1 || v->transform == 2 || v->transform == 4 ? 1 : -1;
    switch (v->transform) {
    case 0: case 1: pass_shift(v, 0, side); break;
    case 2: case 3: pass_shift(v, 1, side); break;
    default:
        if (v->rot > 0) pass_d60(v);
        else if (v->rot < 0 || !v->flip) pass_36a0(v);
        else pass_d60(v);
    }
    v->have_frame = 1;
}
static void smoke_step(mm_vis *v) { smoke_step_job(v, NULL); }
mm_vis *mm_vis_new(int module, const char *skin)
{
    if (module < 0 || module >= MM_VIS_MODULES) return NULL;
    mm_vis *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->col = calloc(BW * BH, sizeof *v->col);
    v->src = calloc(BW * BW, sizeof *v->src);
    if (!v->col || !v->src) { mm_vis_free(v); return NULL; }
    v->module = module;
    snprintf(v->skin, sizeof v->skin, "%s", skin ? skin : "MMVS");
    v->rot = 11; v->zoom = 61;
    make_edges();
    pal_next(v);
    make_map(v);
    v->rnd = 12345u;
    if ((module == MM_VIS_SPECTROMETER || module == MM_VIS_STEREO) && strncmp(v->skin, "MMVS", 4)) {
        v->pal_next = !strcasecmp(v->skin, "dell") ? 6 : !strcasecmp(v->skin, "Reverb") ? 1 : 0;
        pal_next(v);
    }
    return v;
}
void mm_vis_free(mm_vis *v)
{
    if (!v) return;
    mm_smokehd_free(v->hd);
    free(v->mix); free(v->base);
    free(v->col); free(v->src); free(v);
}
#define STEP (1.0 / MM_VIS_STEP_HZ)
#define HD_MAX_W 3840
#define HD_MAX_H 2160
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int hd_mode(const mm_vis *v) { return v->want_w > 200 || v->want_h > 200; }
static void hd_size(const mm_vis *v, int *w, int *h)
{
    double q = v->q > 0 ? v->q : 1;
    int W = v->want_w < HD_MAX_W ? v->want_w : HD_MAX_W, H = v->want_h < HD_MAX_H ? v->want_h : HD_MAX_H;
    long cap = v->cap > 0 ? v->cap : 500000;
    if ((long)W * H > cap) q *= sqrt((double)cap / ((double)W * H));
    *w = (int)(W * q); *h = (int)(H * q);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}
static void hd_enter(mm_vis *v)
{
    if (!v->hd) v->hd = mm_smokehd_new();
    if (!v->hd) return;
    int w, h;
    if (v->q <= 0) v->q = 1;
    hd_size(v, &w, &h);
    mm_smokehd_resize(v->hd, w, h, v->frame, 200, 200);
    v->hd_started = 0;
}
static void hd_leave(mm_vis *v)
{
    if (!v->hd) return;
    mm_smokehd_drop(v->hd);
    v->subs_done += mm_smokehd_completed(v->hd);
    int w, h;
    const uint32_t *c = mm_smokehd_cur(v->hd, &w, &h);
    if (c) {
        for (int y = 0; y < 200; y++)
            for (int x = 0; x < 200; x++) {
                uint32_t p = c[(size_t)(y * h / 200) * w + x * w / 200];
                v->frame[y * 200 + x] = v->prev[y * 200 + x] = v->col[AT(x, y)] = p;
            }
    }
    mm_smokehd_free(v->hd); v->hd = NULL;
    make_map(v);
}
static void hd_next(mm_vis *v, mm_smokehd_step *job)
{
    if (!v->base && !(v->base = malloc(sizeof *v->base))) { smoke_step_job(v, job); job->nsub = 1; job->sub = 0; job->count = 1; return; }
    if (v->sub == 0) {
        v->nsub = v->nsub_want > 0 ? v->nsub_want : 1;
        smoke_step_job(v, job);
        *v->base = *job;
    } else *job = *v->base;
    job->nsub = v->nsub; job->sub = v->sub; job->count = 1;
    job->period_ms = 1000.0 / (MM_VIS_STEP_HZ * v->nsub);
    v->sub = (v->sub + 1) % v->nsub;
}
static void hd_fill(mm_vis *v, double now)
{
    while (mm_smokehd_room(v->hd) > 0) {
        double start = v->tp2;
        if (start - v->D > v->dt_est) break;
        int ns = v->sub == 0 ? (v->nsub_want > 0 ? v->nsub_want : 1) : v->nsub;
        double p = 1.0 / (MM_VIS_STEP_HZ * ns);
        mm_smokehd_step job;
        hd_next(v, &job);
        job.stamp = v->tp1 + p;
        job.due = start - v->D > 0 ? now + (start - v->D) : 0;
        mm_smokehd_start(v->hd, &job);
        v->tp2 = v->tp1; v->tp1 += p;
    }
}
static void hd_update(mm_vis *v, double dt)
{
    if (!v->hd) { hd_enter(v); if (!v->hd) return; }
    int w, h, cw, ch;
    hd_size(v, &w, &h);
    mm_smokehd_cur(v->hd, &cw, &ch);
    double now = mono(), ms = mm_smokehd_step_ms(v->hd);
    double per = 1000.0 / (MM_VIS_STEP_HZ * (v->nsub > 0 ? v->nsub : 1));
    if (v->hd_started && now - v->q_at > 1.0) {
        if (ms > 0.7 * per && v->q > 0.2) { v->q *= 0.8; v->q_at = now; hd_size(v, &w, &h); }
        else if (ms < 0.44 * per && v->q < 1) { v->q = v->q * 1.15 < 1 ? v->q * 1.15 : 1; v->q_at = now; hd_size(v, &w, &h); }
    }
    if (w != cw || h != ch) { mm_smokehd_resize(v->hd, w, h, NULL, 0, 0); v->hd_started = 0; }
    if (dt > 0) v->dt_est = v->dt_est > 0 ? v->dt_est + 0.3 * (dt - v->dt_est) : dt;
    if (v->dt_est > 0.25) v->dt_est = 0.25;
    if (!v->hd_started) {
        v->D = 0; v->tp2 = 0; v->tp1 = 0;
        mm_smokehd_step job;
        int ns = v->sub == 0 ? (v->nsub_want > 0 ? v->nsub_want : 1) : v->nsub;
        hd_next(v, &job);
        job.stamp = v->tp1 = 1.0 / (MM_VIS_STEP_HZ * ns); job.due = 0;
        mm_smokehd_start(v->hd, &job);
        mm_smokehd_wait(v->hd);
        mm_smokehd_collect(v->hd);
        v->hd_started = 1; v->have_frame = 1;
        hd_fill(v, now);
        return;
    }
    v->D += dt;
    double latest;
    mm_smokehd_stamps(v->hd, NULL, NULL, &latest);
    double lim = v->dt_est + per / 1000.0;
    if (v->D - latest > lim) { v->behind += v->D - latest - lim; v->D = latest + lim; }
    mm_smokehd_advance(v->hd, v->D);
    hd_fill(v, now);
}
void mm_vis_set_size(mm_vis *v, int w, int h)
{
    int was = hd_mode(v);
    v->want_w = w; v->want_h = h;
    if (was && !hd_mode(v)) hd_leave(v);
}
void mm_vis_set_cap(mm_vis *v, long pixels) { v->cap = pixels; }
void mm_vis_set_simrate(mm_vis *v, int hz)
{
    int n = hz / MM_VIS_STEP_HZ;
    v->nsub_want = n < 1 ? 1 : n > 12 ? 12 : n;
}
static unsigned hd_t(mm_vis *v)
{
    double a, b;
    mm_smokehd_stamps(v->hd, &a, &b, NULL);
    double t = b > a ? (v->D - a) / (b - a) : 1;
    return (unsigned)(t <= 0 ? 0 : t >= 1 ? 256 : t * 256);
}
int mm_vis_get_frame(mm_vis *v, mm_vis_present_t *f)
{
    memset(f, 0, sizeof *f);
    if (v->module < MM_VIS_COLORS) return f->kind = MM_VISF_DRAW;
    int t = (int)(v->acc * MM_VIS_STEP_HZ * 256);
    f->t = v->hd ? hd_t(v) : (unsigned)(t < 0 ? 0 : t > 256 ? 256 : t);
    if (v->hd) { f->cur = mm_smokehd_cur(v->hd, &f->w, &f->h); f->prev = mm_smokehd_prev(v->hd); }
    else { f->cur = v->frame; f->prev = v->prev; f->w = f->h = 200; }
    return f->kind = f->cur ? MM_VISF_SMOKE : MM_VISF_DRAW;
}
void mm_vis_update(mm_vis *v, const uint8_t spec[2][576], double dt)
{
    memcpy(v->spec, spec, sizeof v->spec);
    if (dt < 0) dt = 0;
    if (dt > 1) dt = 1;
    if (v->module >= MM_VIS_COLORS && hd_mode(v)) { hd_update(v, dt); return; }
    if (v->module >= MM_VIS_COLORS) {
        v->acc += dt;
        int n = 0;
        if (!v->have_frame) { smoke_step(v); v->acc = 0; }
        while (v->acc >= 1.0 / MM_VIS_STEP_HZ && n < 4) { smoke_step(v); v->acc -= 1.0 / MM_VIS_STEP_HZ; n++; v->subs_done++; }
        if (v->acc > 1.0 / MM_VIS_STEP_HZ) v->acc = 0;
        return;
    }
    double ticks = dt * MM_VIS_STEP_HZ;
    for (int k = 0; k < 19; k++) {
        int l, r, a = mm_vis_band(spec, k, &l, &r);
        int lv[3] = { a, (l * 100) / 200, (r * 100) / 200 };
        for (int s = 0; s < 3; s++) {
            if (v->speed[s][k] < v->peak[s][k]) { v->peak[s][k] -= v->speed[s][k] * ticks; v->speed[s][k] += ticks; }
            else { v->peak[s][k] = 0; v->speed[s][k] = 0; }
            if (v->peak[s][k] <= lv[s]) { v->peak[s][k] = lv[s]; v->speed[s][k] = 0; }
        }
    }
}
static inline uint32_t from_colorref(uint32_t c) { return 0xff000000u | (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff); }
static void fill(mm_canvas *c, mm_rect clip, int x0, int y0, int x1, int y1, uint32_t argb)
{
    if (x0 < clip.x) x0 = clip.x;
    if (y0 < clip.y) y0 = clip.y;
    if (x1 > clip.x + clip.w) x1 = clip.x + clip.w;
    if (y1 > clip.y + clip.h) y1 = clip.y + clip.h;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = c->px + (size_t)y * c->stride;
        for (int x = x0; x < x1; x++) row[x] = argb;
    }
}
#define SX(q_) (r.x + (int)((long)(q_) * r.w / 200))
#define SY(q_) (r.y + (int)((long)(q_) * r.h / 200))
static void render_spectrometer(mm_vis *v, mm_canvas *c, mm_rect r)
{
    fill(c, r, r.x, r.y, r.x + r.w, r.y + r.h, 0xff000000u);
    for (int k = 0; k < 19; k++) {
        int a = mm_vis_band((const uint8_t (*)[576])v->spec, k, NULL, NULL);
        int bx = (600 + 1000 * k) / 100, bw = ((1600 + 1000 * k) / 100 - bx) - 2;
        if (a > 0) {
            int x0 = SX(bx), x1 = SX(bx + bw), y0 = SY(200 - a), y1 = SY(200);
            if (y0 < r.y) y0 = r.y;
            for (int y = y0; y < y1; y++) {
                int yo = (int)((long)(y - r.y) * 200 / r.h), kk = 200 - yo;
                uint32_t *row = c->px + (size_t)y * c->stride;
                for (int x = x0; x < x1 && x < r.x + r.w; x++) {
                    int xo = (int)((long)(x - r.x) * 200 / r.w), ci = kk / 2 + xo;
                    row[x] = (kk & 3) == 0 || yo == 0 ? 0xff000000u : from_colorref(v->pal[ci > 255 ? 255 : ci]);
                }
            }
        }
        int p = (int)lrint(v->peak[0][k]);
        fill(c, r, SX(bx), SY(200 - p), SX(bx + bw), SY(204 - p), 0xffffffffu);
    }
}
static void render_stereo(mm_vis *v, mm_canvas *c, mm_rect r)
{
    fill(c, r, r.x, r.y, r.x + r.w, r.y + r.h, 0xff000000u);
    for (int k = 0, ci = 2; ci < 0xf9; k++, ci += 0xd) {
        int l, rr;
        mm_vis_band((const uint8_t (*)[576])v->spec, k, &l, &rr);
        int lv = (l * 100) / 200, rv = (rr * 100) / 200;
        int top4 = 60 + 100 * k, bot = 200 - top4 / 10, top = bot - (((top4 + 100) / 10 - top4 / 10) - 2);
        uint32_t col = from_colorref(v->pal[ci & 0xff]);
        fill(c, r, SX(100 - lv), SY(top), SX(100), SY(bot), col);
        fill(c, r, SX(101), SY(top), SX(101 + rv), SY(bot), col);
        int pl = (int)lrint(v->peak[1][k]), pr = (int)lrint(v->peak[2][k]);
        fill(c, r, SX(0x60 - pl), SY(top), SX(100 - pl), SY(bot), 0xffffffffu);
        fill(c, r, SX(0x65 + pr), SY(top), SX(0x69 + pr), SY(bot), 0xffffffffu);
    }
}
static inline uint32_t lerp32(uint32_t a, uint32_t b, unsigned w)
{
    uint32_t rb = (((a & 0xff00ff) * (256 - w) + (b & 0xff00ff) * w) >> 8) & 0xff00ff;
    uint32_t g = (((a & 0x00ff00) * (256 - w) + (b & 0x00ff00) * w) >> 8) & 0x00ff00;
    return rb | g;
}
static void put_scaled(mm_canvas *c, mm_rect r, const uint32_t *src, int sw, int sh, int area)
{
    if (sw == r.w && sh == r.h) {
        for (int y = 0; y < r.h; y++) {
            uint32_t *o = c->px + (size_t)(r.y + y) * c->stride + r.x;
            const uint32_t *in = src + (size_t)y * sw;
            for (int x = 0; x < r.w; x++) o[x] = 0xff000000u | in[x];
        }
        return;
    }
    if (area && r.w <= sw && r.h <= sh) {
        for (int y = 0; y < r.h; y++) {
            int y0 = (int)((long)y * sh / r.h), y1 = (int)((long)(y + 1) * sh / r.h);
            if (y1 <= y0) y1 = y0 + 1;
            uint32_t *o = c->px + (size_t)(r.y + y) * c->stride + r.x;
            for (int x = 0; x < r.w; x++) {
                int x0 = (int)((long)x * sw / r.w), x1 = (int)((long)(x + 1) * sw / r.w);
                if (x1 <= x0) x1 = x0 + 1;
                unsigned sr = 0, sg = 0, sb = 0, n = (unsigned)((x1 - x0) * (y1 - y0));
                for (int yy = y0; yy < y1; yy++) {
                    const uint32_t *in = src + (size_t)yy * sw;
                    for (int xx = x0; xx < x1; xx++) { uint32_t p = in[xx]; sr += p >> 16 & 255; sg += p >> 8 & 255; sb += p & 255; }
                }
                o[x] = 0xff000000u | (sr / n) << 16 | (sg / n) << 8 | (sb / n);
            }
        }
        return;
    }
    static int *xs; static uint16_t *xw; static int cap;
    if (r.w > cap) {
        free(xs); free(xw);
        xs = malloc(sizeof *xs * (size_t)r.w); xw = malloc(sizeof *xw * (size_t)r.w);
        cap = xs && xw ? r.w : 0;
        if (!cap) return;
    }
    static uint32_t *row; static int rcap;
    if (sw + 1 > rcap) { free(row); row = malloc(sizeof *row * (size_t)(sw + 1)); rcap = row ? sw + 1 : 0; if (!row) return; }
    for (int x = 0; x < r.w; x++) {
        int fx = (int)(((long)x * 2 + 1) * sw * 128 / r.w) - 128;
        if (fx < 0) fx = 0;
        int sx = fx >> 8, wx = fx & 255;
        if (sx >= sw - 1) { sx = sw - 1; wx = 0; }
        xs[x] = sx; xw[x] = (uint16_t)wx;
    }
    for (int y = 0; y < r.h; y++) {
        int fy = (int)(((long)y * 2 + 1) * sh * 128 / r.h) - 128;
        if (fy < 0) fy = 0;
        int sy = fy >> 8, wy = fy & 255;
        if (sy >= sh - 1) { sy = sh - 1; wy = 0; }
        const uint32_t *ra = src + (size_t)sy * sw, *rb = src + (size_t)(sy < sh - 1 ? sy + 1 : sy) * sw;
        for (int i = 0; i < sw; i++) row[i] = lerp32(ra[i], rb[i], (unsigned)wy);
        row[sw] = row[sw - 1];
        uint32_t *out = c->px + (size_t)(r.y + y) * c->stride + r.x;
        for (int x = 0; x < r.w; x++) out[x] = 0xff000000u | lerp32(row[xs[x]], row[xs[x] + 1], xw[x]);
    }
}
static void render_smoke(mm_vis *v, mm_canvas *c, mm_rect r)
{
    int t = v->hd ? (int)hd_t(v) : (int)(v->acc * MM_VIS_STEP_HZ * 256);
    if (t > 256) t = 256;
    if (t < 0) t = 0;
    const uint32_t *a = v->prev, *b = v->frame;
    int sw = 200, sh = 200;
    if (v->hd) { b = mm_smokehd_cur(v->hd, &sw, &sh); a = mm_smokehd_prev(v->hd); if (!b) return; }
    size_t n = (size_t)sw * sh;
    if (n > v->nmix) { free(v->mix); v->mix = malloc(n * sizeof *v->mix); v->nmix = v->mix ? n : 0; if (!v->mix) return; }
    mm_vis_sw_blend(a, b, v->mix, n, (unsigned)t);
    put_scaled(c, r, v->mix, sw, sh, v->hd != NULL);
}
void mm_vis_render(mm_vis *v, mm_canvas *c, mm_rect r)
{
    if (r.w <= 0 || r.h <= 0) return;
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > c->w) r.w = c->w - r.x;
    if (r.y + r.h > c->h) r.h = c->h - r.y;
    if (r.w <= 0 || r.h <= 0) return;
    switch (v->module) {
    case MM_VIS_SPECTROMETER: render_spectrometer(v, c, r); break;
    case MM_VIS_STEREO: render_stereo(v, c, r); break;
    default: render_smoke(v, c, r); break;
    }
}
void mm_vis_reset(mm_vis *v)
{
    memset(v->peak, 0, sizeof v->peak);
    memset(v->speed, 0, sizeof v->speed);
    memset(v->spec, 0, sizeof v->spec);
}
