#ifndef MMJB_SMOKEHD_H
#define MMJB_SMOKEHD_H
#include <stdint.h>
typedef struct mm_smokehd mm_smokehd;
typedef struct { short row, x0, x1; uint32_t color; } mm_smokehd_span;
typedef struct {
    int dots;
    int transform, rot, zoom;
    int order;
    int nsub, sub;
    double period_ms;
    int count;
    double due;
    double stamp;
    uint32_t dot_color;
    uint8_t spec0[576];
    mm_smokehd_span span[800];
    int nspan;
    struct { float cx, cy, rx, ry; uint32_t color; } disc[19];
    int ndisc;
} mm_smokehd_step;
mm_smokehd *mm_smokehd_new(void);
void mm_smokehd_free(mm_smokehd *h);
int mm_smokehd_resize(mm_smokehd *h, int w, int hh, const uint32_t *init, int iw, int ih);
int mm_smokehd_start(mm_smokehd *h, const mm_smokehd_step *s);
int mm_smokehd_room(mm_smokehd *h);
int mm_smokehd_collect(mm_smokehd *h);
int mm_smokehd_advance(mm_smokehd *h, double t);
void mm_smokehd_stamps(mm_smokehd *h, double *prev, double *cur, double *latest);
long mm_smokehd_completed(mm_smokehd *h);
void mm_smokehd_wait(mm_smokehd *h);
void mm_smokehd_drop(mm_smokehd *h);
const uint32_t *mm_smokehd_cur(mm_smokehd *h, int *w, int *hh);
const uint32_t *mm_smokehd_prev(mm_smokehd *h);
double mm_smokehd_step_ms(mm_smokehd *h);
#endif
