#ifndef MMJB_MEDIAWND_H
#define MMJB_MEDIAWND_H
#include "../skin/theme.h"
#include "media.h"
typedef struct {
    mm_theme *theme;
    int w, h;
    int hover_close, press_close;
    unsigned resize_edges;
    const char *section, *label;
} mm_mediawnd;
unsigned mm_mediawnd_edges(const mm_mediawnd *v, int x, int y);
enum { MM_MW_NONE = 0, MM_MW_REDRAW, MM_MW_CLOSE, MM_MW_MOVE, MM_MW_RESIZE };
void mm_mediawnd_min_size(mm_theme *t, int *w, int *h);
mm_rect mm_mediawnd_content(const mm_mediawnd *v);
void mm_mediawnd_render(mm_mediawnd *v, mm_canvas *c, mm_media *media);
void mm_mediawnd_render_with(mm_mediawnd *v, mm_canvas *c, void (*fn)(void *u, mm_canvas *c, mm_rect r), void *u);
int mm_mediawnd_pointer(mm_mediawnd *v, int kind, int x, int y);
#endif
