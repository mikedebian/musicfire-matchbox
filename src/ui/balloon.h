#ifndef MMJB_BALLOON_H
#define MMJB_BALLOON_H
#include "../gfx/canvas.h"
typedef struct {
    const char *title, *text;
    int w, h, tail;
    mm_rect close;
    int hot;
    const mm_canvas *icon;
    const mm_canvas *cls[3];
} mm_balloon;
void mm_balloon_layout(mm_balloon *b, const char *title, const char *text);
void mm_balloon_render(const mm_balloon *b, mm_canvas *c);
int mm_balloon_pointer(mm_balloon *b, int kind, int x, int y);
#endif
