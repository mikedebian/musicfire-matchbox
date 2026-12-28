#include "region.h"
#include <stdlib.h>
void mm_poly_add(mm_poly *p, int x, int y)
{
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 32;
        p->pt = realloc(p->pt, sizeof(mm_point) * p->cap);
    }
    p->pt[p->n++] = (mm_point){ x, y };
}
void mm_poly_free(mm_poly *p) { free(p->pt); p->pt = NULL; p->n = p->cap = 0; }
typedef struct { double x; int dir; } xing;
static int cmp_x(const void *a, const void *b)
{
    double d = ((const xing *)a)->x - ((const xing *)b)->x;
    return d < 0 ? -1 : d > 0;
}
void mm_blit_poly(mm_canvas *dst, int dx, int dy, const mm_canvas *src, const mm_poly *poly)
{
    if (!poly || poly->n < 3) { mm_blit(dst, dx, dy, src, 0, 0, src->w, src->h); return; }
    xing *xs = malloc(sizeof(xing) * poly->n);
    for (int y = 0; y < src->h; y++) {
        double sy = y;
        int nx = 0;
        for (int i = 0; i < poly->n; i++) {
            mm_point a = poly->pt[i], b = poly->pt[(i + 1) % poly->n];
            if (a.y == b.y) continue;
            int dir = b.y > a.y ? 1 : -1;
            double y0 = a.y < b.y ? a.y : b.y, y1 = a.y < b.y ? b.y : a.y;
            if (sy < y0 || sy >= y1) continue;
            xs[nx++] = (xing){ a.x + (sy - a.y) * (double)(b.x - a.x) / (b.y - a.y), dir };
        }
        qsort(xs, nx, sizeof(xing), cmp_x);
        int wind = 0;
        for (int i = 0; i + 1 < nx; i++) {
            wind += xs[i].dir;
            if (!wind) continue;
            int x0 = (int)(xs[i].x + 0.5), x1 = (int)(xs[i + 1].x + 0.5);
            if (x0 < 0) x0 = 0;
            if (x1 > src->w) x1 = src->w;
            if (x1 > x0) mm_blit(dst, dx + x0, dy + y, src, x0, y, x1 - x0, 1);
        }
    }
    free(xs);
}
void mm_rects_add(mm_rects *s, mm_rect r)
{
    if (r.w <= 0 || r.h <= 0) return;
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 64;
        s->r = realloc(s->r, sizeof(mm_rect) * s->cap);
    }
    s->r[s->n++] = r;
}
void mm_rects_free(mm_rects *s) { free(s->r); s->r = NULL; s->n = s->cap = 0; }
void mm_blit_rects(mm_canvas *dst, int dx, int dy, const mm_canvas *src, const mm_rects *s)
{
    for (int i = 0; i < s->n; i++)
        mm_blit(dst, dx + s->r[i].x, dy + s->r[i].y, src, s->r[i].x, s->r[i].y, s->r[i].w, s->r[i].h);
}
