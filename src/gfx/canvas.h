#ifndef MMJB_CANVAS_H
#define MMJB_CANVAS_H
#include <stdint.h>
typedef struct { int x, y, w, h; } mm_rect;
typedef struct {
    uint32_t *px;
    int w, h;
    int stride;
    int owns;
    int alpha;
} mm_canvas;
static inline mm_rect mm_rect_ltrb(int l, int t, int r, int b) {
    mm_rect rc = { l, t, r - l, b - t }; return rc;
}
static inline uint32_t mm_rgb(int r, int g, int b) {
    return 0xff000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
int mm_canvas_init(mm_canvas *c, int w, int h);
void mm_canvas_wrap(mm_canvas *c, uint32_t *px, int w, int h, int stride);
void mm_canvas_free(mm_canvas *c);
void mm_fill(mm_canvas *dst, mm_rect r, uint32_t color);
void mm_fill_blend(mm_canvas *dst, mm_rect r, uint32_t color);
uint32_t mm_over(uint32_t d, uint32_t s);
void mm_blit(mm_canvas *dst, int dx, int dy, const mm_canvas *src, int sx, int sy, int w, int h);
void mm_tile(mm_canvas *dst, mm_rect r, const mm_canvas *src);
int mm_canvas_scale(const mm_canvas *src, int w, int h, mm_canvas *dst);
void mm_draw_masked(mm_canvas *dst, int dx, int dy, const mm_canvas *img, const mm_canvas *mask);
#endif
