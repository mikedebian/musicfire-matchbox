#include "bmp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
int mm_bmp_decode(const unsigned char *d, size_t len, mm_canvas *out)
{
    if (len < 54 || d[0] != 'B' || d[1] != 'M') return -1;
    uint32_t off = rd32(d + 10), hs = rd32(d + 14);
    if (hs < 40 || 14 + hs > len) return -1;
    int32_t w = (int32_t)rd32(d + 18), h = (int32_t)rd32(d + 22);
    int bpp = rd16(d + 28);
    uint32_t comp = rd32(d + 30), ncol = rd32(d + 46);
    int rle = (comp == 1 && bpp == 8) || (comp == 2 && bpp == 4);
    int has_alpha = 0;
    if (comp == 3) {
        if (bpp != 32 || 14 + 40 + 12 > len) return -1;
        uint32_t rm = rd32(d + 54), gm = rd32(d + 58), bm = rd32(d + 62), am = hs >= 56 ? rd32(d + 66) : 0;
        if (rm != 0x00ff0000u || gm != 0x0000ff00u || bm != 0x000000ffu || (am && am != 0xff000000u)) return -1;
        has_alpha = am != 0;
        comp = 0;
    }
    if ((comp != 0 && !rle) || w <= 0 || h == 0 || w > 16384) return -1;
    int topdown = h < 0; if (h < 0) h = -h;
    if (h > 16384 || (rle && topdown)) return -1;
    uint32_t pal[256] = { 0 };
    if (bpp <= 8) {
        if (!ncol) ncol = 1u << bpp;
        if (ncol > 256) return -1;
        const unsigned char *pp = d + 14 + hs;
        if (pp + ncol * 4 > d + len) return -1;
        for (uint32_t i = 0; i < ncol; i++)
            pal[i] = mm_rgb(pp[i * 4 + 2], pp[i * 4 + 1], pp[i * 4 + 0]);
    } else if (bpp != 24 && bpp != 32) return -1;
    if (rle) {
        if (off >= len || mm_canvas_init(out, w, h)) return -1;
        for (size_t i = 0; i < (size_t)w * h; i++) out->px[i] = pal[0];
        const unsigned char *q = d + off, *e = d + len;
        int x = 0, y = 0;
#define PUT(v) do { if (x < w && y < h) out->px[(size_t)(h - 1 - y) * w + x] = pal[(v) & 0xff]; x++; } while (0)
        while (q + 1 < e && y < h) {
            int n = q[0], v = q[1];
            q += 2;
            if (n) {
                for (int i = 0; i < n; i++) PUT(bpp == 8 ? v : (i & 1) ? v & 15 : v >> 4);
            } else if (v == 0) { x = 0; y++; }
            else if (v == 1) break;
            else if (v == 2) { if (q + 1 >= e) break; x += q[0]; y += q[1]; q += 2; }
            else {
                int bytes = bpp == 8 ? v : (v + 1) / 2;
                if (q + bytes > e) break;
                for (int i = 0; i < v; i++) PUT(bpp == 8 ? q[i] : (i & 1) ? q[i / 2] & 15 : q[i / 2] >> 4);
                q += (bytes + 1) & ~1;
            }
        }
#undef PUT
        return 0;
    }
    size_t rowbytes = ((size_t)w * bpp + 31) / 32 * 4;
    if (off + rowbytes * h > len) return -1;
    if (mm_canvas_init(out, w, h)) return -1;
    for (int y = 0; y < h; y++) {
        const unsigned char *row = d + off + rowbytes * (size_t)(topdown ? y : h - 1 - y);
        uint32_t *o = out->px + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            switch (bpp) {
            case 1: o[x] = pal[(row[x >> 3] >> (7 - (x & 7))) & 1]; break;
            case 4: o[x] = pal[(row[x >> 1] >> ((x & 1) ? 0 : 4)) & 15]; break;
            case 8: o[x] = pal[row[x]]; break;
            case 24: o[x] = mm_rgb(row[x * 3 + 2], row[x * 3 + 1], row[x * 3]); break;
            case 32: o[x] = has_alpha ? (uint32_t)row[x * 4 + 3] << 24 | (uint32_t)row[x * 4 + 2] << 16 | (uint32_t)row[x * 4 + 1] << 8 | row[x * 4]
                                      : mm_rgb(row[x * 4 + 2], row[x * 4 + 1], row[x * 4]); break;
            }
        }
    }
    out->alpha = has_alpha;
    return 0;
}
int mm_bmp_load(const char *path, mm_canvas *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (64 << 20)) { fclose(f); return -1; }
    unsigned char *buf = malloc((size_t)n);
    int rc = -1;
    if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n)
        rc = mm_bmp_decode(buf, (size_t)n, out);
    free(buf);
    fclose(f);
    return rc;
}
int mm_ico_load(const char *path, int size, mm_canvas *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    unsigned char *d = malloc(1 << 20);
    size_t len = d ? fread(d, 1, 1 << 20, f) : 0;
    fclose(f);
    int rc = -1;
    if (len < 6 || rd16(d + 2) != 1) goto done;
    int n = rd16(d + 4), best = -1, bestbpp = 0;
    for (int i = 0; i < n && 6 + 16 * (size_t)(i + 1) <= len; i++) {
        const unsigned char *e = d + 6 + 16 * i;
        int w = e[0] ? e[0] : 256;
        uint32_t off = rd32(e + 12);
        if (w != size || off + 40 > len) continue;
        int bpp = rd16(d + off + 14);
        if (bpp > 24 || bpp <= bestbpp) continue;
        best = i; bestbpp = bpp;
    }
    if (best < 0) goto done;
    {
        const unsigned char *e = d + 6 + 16 * best;
        uint32_t off = rd32(e + 12), sz = rd32(e + 8);
        if (off + sz > len) goto done;
        const unsigned char *h = d + off;
        uint32_t hs = rd32(h);
        int32_t w = (int32_t)rd32(h + 4), hh = (int32_t)rd32(h + 8) / 2;
        int bpp = rd16(h + 14);
        uint32_t ncol = rd32(h + 32);
        if (hs < 40 || w <= 0 || hh <= 0 || w > 256 || hh > 256) goto done;
        if (bpp <= 8 && !ncol) ncol = 1u << bpp;
        uint32_t pal[256] = { 0 };
        const unsigned char *pp = h + hs;
        for (uint32_t i = 0; bpp <= 8 && i < ncol && i < 256; i++) pal[i] = mm_rgb(pp[i * 4 + 2], pp[i * 4 + 1], pp[i * 4]);
        const unsigned char *xorp = pp + (bpp <= 8 ? ncol * 4 : 0);
        size_t xrow = ((size_t)w * bpp + 31) / 32 * 4, arow = ((size_t)w + 31) / 32 * 4;
        const unsigned char *andp = xorp + xrow * hh;
        if (andp + arow * hh > d + len) goto done;
        if (mm_canvas_init(out, w, hh)) goto done;
        for (int y = 0; y < hh; y++) {
            const unsigned char *r = xorp + xrow * (size_t)(hh - 1 - y), *a = andp + arow * (size_t)(hh - 1 - y);
            for (int x = 0; x < w; x++) {
                uint32_t c;
                switch (bpp) {
                case 1: c = pal[(r[x >> 3] >> (7 - (x & 7))) & 1]; break;
                case 4: c = pal[(r[x >> 1] >> ((x & 1) ? 0 : 4)) & 15]; break;
                case 8: c = pal[r[x]]; break;
                default: c = mm_rgb(r[x * 3 + 2], r[x * 3 + 1], r[x * 3]); break;
                }
                out->px[y * out->stride + x] = (a[x >> 3] >> (7 - (x & 7))) & 1 ? 0 : c;
            }
        }
        rc = 0;
    }
done:
    free(d);
    return rc;
}
