#ifndef MMJB_MENU_H
#define MMJB_MENU_H
#include "../gfx/canvas.h"
#include "menudata.h"
enum { MM_MI_SEPARATOR = 1, MM_MI_GRAYED = 2, MM_MI_CHECKED = 4, MM_MI_RADIO = 8 };
typedef struct {
    char text[96];
    char accel[48];
    int id;
    int flags;
    const mm_menu_def *sub;
    size_t nsub;
} mm_menu_item;
typedef struct {
    mm_menu_item items[64];
    int n;
    int hover;
    int child;
    int w, h;
} mm_menu;
void mm_menu_from_def(mm_menu *mn, const mm_menu_def *d, size_t n);
void mm_menu_layout(mm_menu *mn);
void mm_menu_render(const mm_menu *mn, mm_canvas *c);
int mm_menu_hit(const mm_menu *mn, int x, int y);
int mm_menu_item_y(const mm_menu *mn, int i);
#endif
