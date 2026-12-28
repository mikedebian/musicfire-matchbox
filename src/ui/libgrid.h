#ifndef MMJB_LIBGRID_H
#define MMJB_LIBGRID_H
#include "../gfx/canvas.h"
#include "../app/library.h"
#include "skinext.h"
#define MM_LG_MAXCOLS 7
typedef struct { int group, track; } mm_lgrow;
typedef struct mm_libgrid {
    mm_library *lib;
    int built_gen, built_view, built_sort, built_desc;
    int view;
    int sort_col, sort_desc;
    int ncols, cols[MM_LG_MAXCOLS];
    char **gname; int ngroups;
    int *gstart, *gcount;
    int *order;
    char **expanded; int nexp;
    mm_lgrow *rows; int nrows;
    int first;
    unsigned char *sel; int anchor, cursor;
    long long click_ms; int click_row;
    int sb_drag, sb_y0, sb_first0;
    mm_rect body;
    const mm_canvas *track_icon, *track_mask;
    const mm_canvas *grp_img[2], *grp_mask[2], *tree_img[2], *tree_mask[2];
    const mm_liststyle *style;
    mm_theme *theme;
    int sb_hover, sb_press;
} mm_libgrid;
enum { MM_LG_NONE, MM_LG_REDRAW, MM_LG_PLAY };
void mm_libgrid_init(mm_libgrid *g, mm_library *lib);
void mm_libgrid_update(mm_libgrid *g);
void mm_libgrid_render(mm_libgrid *g, mm_canvas *c, mm_rect body, const int *colx, int ncolx,
                       uint32_t fg, uint32_t bg, uint32_t hfg, uint32_t hbg);
int mm_libgrid_pointer(mm_libgrid *g, int kind, int x, int y, int mods);
int mm_libgrid_wheel(mm_libgrid *g, int notches);
void mm_libgrid_metrics(int rowh, int sbw, const char *font);
int mm_libgrid_sb_part(const mm_libgrid *g, int x, int y);
void mm_draw_vscroll(mm_canvas *c, mm_rect s, int first, int rows, int vis);
int mm_libgrid_rclick(mm_libgrid *g, int x, int y);
int mm_libgrid_key(mm_libgrid *g, unsigned code, int mods);
int mm_libgrid_selected(mm_libgrid *g, int *out, int max);
void mm_libgrid_expand_all(mm_libgrid *g, int on);
void mm_libgrid_select_all(mm_libgrid *g);
int mm_libgrid_find(mm_libgrid *g, const char *what, int flags, int *pos, int *col);
void mm_libgrid_reveal(mm_libgrid *g, int track);
#endif
