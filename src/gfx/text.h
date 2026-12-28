#ifndef MMJB_TEXT_H
#define MMJB_TEXT_H
#include "canvas.h"
typedef struct mm_font mm_font;
enum { MM_ALIGN_LEFT = 0, MM_ALIGN_CENTER = 1, MM_ALIGN_RIGHT = 2 };
enum { MM_TEXT_CLEARTYPE = 0, MM_TEXT_GRAY = 1, MM_TEXT_MONO = 2 };
void mm_text_set_mode(int mode);
int mm_text_get_mode(void);
int mm_text_init(void);
void mm_text_shutdown(void);
mm_font *mm_font_get(const char *spec);
int mm_text_width(mm_font *f, const char *utf8);
void mm_text_metrics(mm_font *f, int *asc, int *desc);
void mm_text_draw_base(mm_canvas *c, mm_font *f, const char *utf8, int x, int base, uint32_t color);
void mm_text_draw(mm_canvas *c, mm_font *f, const char *utf8, mm_rect r,
                      int align, uint32_t color);
void mm_text_draw_scrolled(mm_canvas *c, mm_font *f, const char *utf8, mm_rect r, int xoff, uint32_t color);
void mm_text_draw_clip(mm_canvas *c, mm_font *f, const char *utf8, int x, int base, mm_rect clip, uint32_t color);
void mm_text_draw_ex(mm_canvas *c, mm_font *f, const char *utf8, mm_rect r,
                         int align, uint32_t color, int underline_first);
#endif
