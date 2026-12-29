#ifndef MMJB_SKINEXT_H
#define MMJB_SKINEXT_H
#include "../gfx/canvas.h"
#include "../gfx/text.h"
#include "../skin/theme.h"
typedef struct {
    int on;
    uint32_t top, bottom;
    uint32_t row, alt, sel, grid, hdiv, htext, border;
    uint32_t border_top; int has_border_top;
    int has_sel, has_htext;
#define MM_LS_DECORS 16
    const mm_canvas *decor[MM_LS_DECORS];
    int anchor[MM_LS_DECORS], ox[MM_LS_DECORS], oy[MM_LS_DECORS];
    int rep[MM_LS_DECORS], str[MM_LS_DECORS];
    int minh[MM_LS_DECORS], maxh[MM_LS_DECORS];
    const mm_canvas *header;
    int hcap[2];
    const mm_canvas *check;
    const mm_canvas *group;
    const mm_canvas *hicon, *sort;
    const mm_canvas *hends;
    const mm_canvas *corners;
    int hstretch;
    int has_shadow; uint32_t shadow;
    int rowh, headh;
    char font[64];
    uint32_t text, seltext; int has_text, has_seltext;
    int colw[8], ncolw;
} mm_liststyle;
void mm_liststyle_get(mm_theme *t, const char *list, mm_liststyle *s);
int mm_text_size(void);
void mm_liststyle_back(mm_canvas *c, mm_rect r, const mm_liststyle *s);
void mm_liststyle_row(mm_canvas *c, mm_rect r, const mm_liststyle *s, int index, int selected);
int mm_liststyle_header(mm_canvas *c, mm_rect cell, const mm_liststyle *s);
int mm_liststyle_check(mm_canvas *c, int x, int y, const mm_liststyle *s, int on);
void mm_liststyle_text(mm_canvas *c, mm_font *f, const char *s, mm_rect r, int align, uint32_t color, const mm_liststyle *st);
int mm_liststyle_header_row(mm_canvas *c, mm_rect r, const mm_liststyle *s);
void mm_liststyle_corners(mm_canvas *c, mm_rect r, const mm_liststyle *s);
enum { MM_SB_NONE, MM_SB_UP, MM_SB_DOWN, MM_SB_THUMB, MM_SB_PGUP, MM_SB_PGDN };
int mm_sb_skinned(mm_theme *t);
int mm_sb_width(mm_theme *t);
void mm_sb_draw(mm_canvas *c, mm_theme *t, mm_rect s, int first, int rows, int vis, int hover, int press);
int mm_sb_part(mm_rect s, int first, int rows, int vis, int x, int y);
void mm_slider_fill(mm_canvas *c, mm_theme *t, const char *sec, mm_rect track, int pos_px);
#endif
