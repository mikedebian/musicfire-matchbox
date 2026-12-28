#include "canvas.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
int mm_canvas_init(mm_canvas *c, int w, int h)
{
    c->px = calloc((size_t)w * h, sizeof(uint32_t));
    c->w = w; c->h = h; c->stride = w; c->owns = 1; c->alpha = 0;
    return c->px ? 0 : -1;
}
void mm_canvas_wrap(mm_canvas *c, uint32_t *px, int w, int h, int stride)
{
    c->px = px; c->w = w; c->h = h; c->stride = stride; c->owns = 0; c->alpha = 0;
}
uint32_t mm_over(uint32_t d, uint32_t s)
{
    unsigned sa = s >> 24;
    if (sa == 255) return s;
    if (!sa) return d;
    unsigned da = d >> 24, k = da * (255 - sa) / 255, oa = sa + k;
    unsigned r = (((s >> 16) & 255) * sa + ((d >> 16) & 255) * k) / oa;
    unsigned g = (((s >> 8) & 255) * sa + ((d >> 8) & 255) * k) / oa;
    unsigned b = ((s & 255) * sa + (d & 255) * k) / oa;
    return oa << 24 | r << 16 | g << 8 | b;
}
void mm_fill_blend(mm_canvas *dst, mm_rect r, uint32_t color)
{
    if ((color >> 24) == 255) { mm_fill(dst, r, color); return; }
    if (!(color >> 24)) return;
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > dst->w) r.w = dst->w - r.x;
    if (r.y + r.h > dst->h) r.h = dst->h - r.y;
    for (int y = 0; y < r.h; y++) {
        uint32_t *p = dst->px + (size_t)(r.y + y) * dst->stride + r.x;
        for (int x = 0; x < r.w; x++) p[x] = mm_over(p[x], color);
    }
}
void mm_canvas_free(mm_canvas *c)
{
    if (c->owns) free(c->px);
    c->px = NULL; c->w = c->h = 0;
}
static int clip_rect(int *x, int *y, int *w, int *h, int cw, int ch)
{
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > cw) *w = cw - *x;
    if (*y + *h > ch) *h = ch - *y;
    return *w > 0 && *h > 0;
}
void mm_fill(mm_canvas *dst, mm_rect r, uint32_t color)
{
    if (!clip_rect(&r.x, &r.y, &r.w, &r.h, dst->w, dst->h)) return;
    for (int y = 0; y < r.h; y++) {
        uint32_t *p = dst->px + (size_t)(r.y + y) * dst->stride + r.x;
        for (int x = 0; x < r.w; x++) p[x] = color;
    }
}
void mm_blit(mm_canvas *dst, int dx, int dy, const mm_canvas *src, int sx, int sy, int w, int h)
{
    if (!src || !src->px) return;
    if (sx < 0) { dx -= sx; w += sx; sx = 0; }
    if (sy < 0) { dy -= sy; h += sy; sy = 0; }
    if (sx + w > src->w) w = src->w - sx;
    if (sy + h > src->h) h = src->h - sy;
    if (dx < 0) { sx -= dx; w += dx; dx = 0; }
    if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (dx + w > dst->w) w = dst->w - dx;
    if (dy + h > dst->h) h = dst->h - dy;
    if (w <= 0 || h <= 0) return;
    if (src->alpha) {
        for (int y = 0; y < h; y++) {
            uint32_t *d = dst->px + (size_t)(dy + y) * dst->stride + dx;
            const uint32_t *s = src->px + (size_t)(sy + y) * src->stride + sx;
            for (int x = 0; x < w; x++) d[x] = mm_over(d[x], s[x]);
        }
        return;
    }
    for (int y = 0; y < h; y++)
        memcpy(dst->px + (size_t)(dy + y) * dst->stride + dx,
               src->px + (size_t)(sy + y) * src->stride + sx, (size_t)w * 4);
}
void mm_tile(mm_canvas *dst, mm_rect r, const mm_canvas *src)
{
    if (!src || !src->px || src->w <= 0 || src->h <= 0) return;
    for (int y = r.y; y < r.y + r.h; y += src->h)
        for (int x = r.x; x < r.x + r.w; x += src->w) {
            int w = src->w, h = src->h;
            if (x + w > r.x + r.w) w = r.x + r.w - x;
            if (y + h > r.y + r.h) h = r.y + r.h - y;
            mm_blit(dst, x, y, src, 0, 0, w, h);
        }
}
void mm_draw_masked(mm_canvas *dst, int dx, int dy, const mm_canvas *img, const mm_canvas *mask)
{
    if (!img) return;
    for (int y = 0; y < img->h; y++) {
        int ty = dy + y;
        if (ty < 0 || ty >= dst->h) continue;
        for (int x = 0; x < img->w; x++) {
            int tx = dx + x;
            if (tx < 0 || tx >= dst->w) continue;
            uint32_t p = img->px[y * img->stride + x];
            if (mask) { if (x >= mask->w || y >= mask->h || (mask->px[y * mask->stride + x] & 0xffffff) == 0) continue; }
            else if (!(p >> 24)) continue;
            dst->px[ty * dst->stride + tx] = p | 0xff000000u;
        }
    }
}
int mm_canvas_scale(const mm_canvas *s, int w, int h, mm_canvas *d)
{
    if (!s || w <= 0 || h <= 0 || s->w <= 0 || s->h <= 0 || mm_canvas_init(d, w, h)) return -1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint32_t r = 0, g = 0, b = 0, n = 0;
            if (s->w >= w && s->h >= h) {
                int x0 = (int)((long long)x * s->w / w), x1 = (int)((long long)(x + 1) * s->w / w);
                int y0 = (int)((long long)y * s->h / h), y1 = (int)((long long)(y + 1) * s->h / h);
                if (x1 <= x0) x1 = x0 + 1;
                if (y1 <= y0) y1 = y0 + 1;
                for (int yy = y0; yy < y1; yy++)
                    for (int xx = x0; xx < x1; xx++) {
                        uint32_t p = s->px[yy * s->stride + xx];
                        r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; n++;
                    }
                d->px[y * d->stride + x] = 0xff000000u | (r / n) << 16 | (g / n) << 8 | (b / n);
            } else {
                double fx = (x + 0.5) * s->w / w - 0.5, fy = (y + 0.5) * s->h / h - 0.5;
                if (fx < 0) fx = 0;
                if (fy < 0) fy = 0;
                int ix = (int)fx, iy = (int)fy, ix1 = ix + 1 < s->w ? ix + 1 : ix, iy1 = iy + 1 < s->h ? iy + 1 : iy;
                double ax = fx - ix, ay = fy - iy;
                uint32_t p00 = s->px[iy * s->stride + ix], p01 = s->px[iy * s->stride + ix1],
                         p10 = s->px[iy1 * s->stride + ix], p11 = s->px[iy1 * s->stride + ix1];
                uint32_t o = 0xff000000u;
                for (int sh = 0; sh <= 16; sh += 8) {
                    double v = (1 - ay) * ((1 - ax) * (p00 >> sh & 255) + ax * (p01 >> sh & 255)) +
                               ay * ((1 - ax) * (p10 >> sh & 255) + ax * (p11 >> sh & 255));
                    o |= (uint32_t)(v + 0.5) << sh;
                }
                d->px[y * d->stride + x] = o;
            }
        }
    }
    return 0;
}
