#ifndef MMJB_CONTROLS_H
#define MMJB_CONTROLS_H
#include "../skin/theme.h"
enum { MM_ROW_NORMAL = 0 };
int mm_ctl_rect(mm_theme *t, const char *sec, int win_w, int win_h, mm_rect *out);
typedef struct { int no_origin; int mirror_left; } mm_place;
int mm_ctl_rect_ex(mm_theme *t, const char *sec, int win_w, int win_h, mm_place pl, mm_rect *out);
int mm_draw_pushbtn_ex(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, int row, mm_place pl);
int mm_draw_pushbtn(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, int row);
int mm_draw_textbtn_at(mm_canvas *c, mm_theme *t, const char *sec, mm_rect r, const char *text, int state);
int mm_menubar_layout(mm_theme *t, int ww, int wh, const char *const *secs, const char *const *texts, int n, mm_rect *out);
int mm_draw_label(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, const char *text);
int mm_marquee_active(void);
int mm_marquee_tick(void);
typedef struct { int vert, min, max, kw, kh, nl; } mm_slider_geom;
#define MM_SLIDER_SKIN_LEVELS (-0x7fffffff - 1)
int mm_slider_geom_get(mm_theme *t, const char *sec, mm_slider_geom *g);
int mm_slider_drag_level(int p, int mn, int mx, int nl);
int mm_draw_slider(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, int level, int nl, int row, mm_rect *knob_out);
int mm_slider_knob_rect(mm_theme *t, const char *sec, mm_rect win, int level, int nl, mm_rect *k);
#endif
