#ifndef MMJB_THEME_H
#define MMJB_THEME_H
#include "../gfx/canvas.h"
#include "ini.h"
#include "../gfx/region.h"
typedef struct mm_theme mm_theme;
mm_theme *mm_theme_load(const char *dir);
void mm_theme_free(mm_theme *t);
const mm_ini *mm_theme_ini(const mm_theme *t);
int mm_theme_file(const mm_theme *t, const char *file, char *out, size_t n);
const mm_canvas *mm_theme_bitmap(mm_theme *t, const char *file);
const char *mm_theme_control_bitmap(const char *control);
int mm_theme_control_rows(const char *control);
uint32_t mm_theme_color(const mm_theme *t, const char *sec, const char *key, uint32_t def);
int mm_theme_dim(const mm_theme *t, const char *sec, mm_rect *out);
#define MM_THEME_NOINT (-999)
int mm_theme_ui_int(const mm_theme *t, const char *sec, const char *key);
int mm_theme_corner(const mm_theme *t, const char *sec, const char *key, int *pts, int max_pts);
int mm_theme_small_region(mm_theme *t, const mm_canvas *bkg, mm_rects *out);
#endif
