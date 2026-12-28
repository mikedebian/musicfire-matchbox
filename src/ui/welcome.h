#ifndef MMJB_WELCOME_H
#define MMJB_WELCOME_H
#include "../gfx/canvas.h"
#define MM_GS_HOME "Getting_Started.htm"
typedef struct mm_gs_doc mm_gs_doc;
typedef struct {
    char dir[512];
    char page[128];
    char hist[16][128]; int nhist;
    char visited[32][128]; int nvisited;
    mm_gs_doc *doc;
    int scroll, content_h, view_h, lay_w;
    mm_rect view;
    int hover, press;
    int drag, drag_y, drag_scroll;
    long long t0;
    char pending[256];
    long long next_due;
} mm_welcome;
void mm_welcome_init(mm_welcome *g, const char *dir);
void mm_welcome_reset(mm_welcome *g);
int mm_welcome_open(mm_welcome *g, const char *file);
void mm_welcome_render(mm_welcome *g, mm_canvas *c, mm_rect r);
int mm_welcome_pointer(mm_welcome *g, int kind, int x, int y, int wheel, int *hand, int *inside);
int mm_welcome_animating(const mm_welcome *g);
int mm_welcome_open_fill(mm_welcome *g, const char *file, const char *const *keys, const char *const *vals, int n);
int mm_welcome_next_ms(const mm_welcome *g);
int mm_welcome_open_raw(mm_welcome *g, const char *file, const char *marker, const char *html);
#endif
