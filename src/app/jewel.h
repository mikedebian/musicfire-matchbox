#ifndef MMJB_JEWEL_H
#define MMJB_JEWEL_H
#include "../gfx/canvas.h"
#include <time.h>
int mm_jc_init(const char *data_dir);
int mm_jc_layouts(void);
const char *mm_jc_layout_name(int k);
int mm_jc_default_layout(void);
const char *mm_jc_data_dir(void);
typedef struct { char title[256]; char time[16]; } mm_jc_track;
enum { MM_JC_PICTURE = 0, MM_JC_COLLAGE = 1, MM_JC_BLANK = 2, MM_JC_SAME_AS_BACK = 3 };
typedef struct {
    int layout;
    int front; const char *front_pic; int fill_collage, collage_n;
    const mm_canvas *const *art; int nart;
    int inside; const char *inside_pic; int inside_lighten, inside_tracks;
    int back; const char *back_pic; int back_lighten, back_tracks;
    const char *side_title, *back_title;
    int message; const char *message_text;
    int label; const char *label_pic; int label_tile, label_lighten;
    const mm_jc_track *tracks; int ntracks;
    const char *mmart;
    double paper_w, paper_h;
    time_t now;
} mm_jc_req;
typedef struct mm_jcdoc mm_jcdoc;
mm_jcdoc *mm_jc_prepare(const mm_jc_req *r);
void mm_jc_free(mm_jcdoc *d);
int mm_jc_pages(const mm_jcdoc *d);
void mm_jc_page_inches(const mm_jcdoc *d, int page, double *w, double *h, int *landscape);
void mm_jc_render(mm_jcdoc *d, int page, mm_canvas *c, double dpi);
#define MM_JC_DEVICE_DPI 300.0
typedef struct { int kind; double x, y, w, h; } mm_jc_box;
#endif
