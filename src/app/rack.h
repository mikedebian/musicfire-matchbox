#ifndef MMJB_RACK_H
#define MMJB_RACK_H
#include "../gfx/canvas.h"
enum { MM_RACK_MAX = 16, MM_RACK_SNAP = 14 };
typedef struct {
    mm_rect r;
    int visible;
} mm_rack_win;
int mm_rack_touching(mm_rect a, mm_rect b);
int mm_rack_docked_under(mm_rect a, mm_rect b);
unsigned mm_rack_group(const mm_rack_win *w, int n, int player);
int mm_rack_snap_move(mm_rect *r, int self, const mm_rack_win *w, int n, const int *order, int norder, unsigned targets, int self_in_group);
unsigned mm_rack_snap_size(mm_rect *r, unsigned edges, int self, const mm_rack_win *w, int n, unsigned targets);
int mm_rack_on_screen(mm_rect r, mm_rect work);
unsigned mm_rack_beyond(const mm_rack_win *w, int n, int self, unsigned edge);
#endif
