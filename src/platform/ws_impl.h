#ifndef MMJB_WS_IMPL_H
#define MMJB_WS_IMPL_H
#include "window.h"
typedef struct {
    const char *name;
#define OP(r,n,p,a) r (*n) p;
#define OPV(r,n,p,a) r (*n) p;
#include "ws_ops.def"
#undef OP
#undef OPV
} mm_ws_ops;
struct mm_ws {
    const mm_ws_ops *ops;
    mm_ws_callbacks cb;
    int running;
    int ready_now;
    long long wake_us;
    int timer_ms;
    long long next_tick, oneshot_at;
    struct { long long us, next; void (*cb)(void *user, mm_ws *ws); } aux[MM_WS_SLOTS];
    struct { int fd; void (*cb)(void *user, mm_ws *ws); } watch[MM_WS_SLOTS];
};
extern int mm_ws_main_dialog;
extern void (*mm_ws_caption)(mm_canvas *c, const char *title, int active);
mm_ws *mm_ws_wayland_open(int w, int h, const char *title, const char *app_id, mm_ws_callbacks cb);
mm_ws *mm_ws_x11_open(int w, int h, const char *title, const char *app_id, mm_ws_callbacks cb);
#endif
