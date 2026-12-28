#ifndef MMJB_REGION_H
#define MMJB_REGION_H
#include "canvas.h"
typedef struct { int x, y; } mm_point;
typedef struct {
    mm_point *pt;
    int n, cap;
} mm_poly;
void mm_poly_add(mm_poly *p, int x, int y);
void mm_poly_free(mm_poly *p);
void mm_blit_poly(mm_canvas *dst, int dx, int dy, const mm_canvas *src, const mm_poly *poly);
typedef struct { mm_rect *r; int n, cap; } mm_rects;
void mm_rects_add(mm_rects *s, mm_rect r);
void mm_rects_free(mm_rects *s);
void mm_blit_rects(mm_canvas *dst, int dx, int dy, const mm_canvas *src, const mm_rects *s);
#endif
