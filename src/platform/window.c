#include "ws_impl.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
int mm_ws_main_dialog;
void (*mm_ws_caption)(mm_canvas *c, const char *title, int active);
void mm_ws_main_is_dialog(int on) { mm_ws_main_dialog = on; }
void mm_ws_set_caption_painter(void (*fn)(mm_canvas *c, const char *title, int active)) { mm_ws_caption = fn; }
mm_cursor mm_cursor_for_edges(unsigned e)
{
    if ((e & 3) && (e & 12)) return ((e & 1) != 0) == ((e & 4) != 0) ? MM_CURSOR_SIZE_NWSE : MM_CURSOR_SIZE_NESW;
    if (e & 3) return MM_CURSOR_SIZE_NS;
    if (e & 12) return MM_CURSOR_SIZE_WE;
    return MM_CURSOR_ARROW;
}
int mm_ws_backend_parse(const char *s, mm_ws_backend *b)
{
    if (!strcmp(s, "auto")) *b = MM_WS_AUTO;
    else if (!strcmp(s, "wayland")) *b = MM_WS_WAYLAND;
    else if (!strcmp(s, "x11")) *b = MM_WS_X11;
    else return -1;
    return 0;
}
const char *mm_ws_backend_name(mm_ws *ws) { return ws->ops->name; }
mm_ws *mm_ws_open(mm_ws_backend b, int w, int h, const char *title, const char *app_id, mm_ws_callbacks cb)
{
    mm_ws *ws = NULL;
    if (b == MM_WS_AUTO || b == MM_WS_WAYLAND) ws = mm_ws_wayland_open(w, h, title, app_id, cb);
    const char *wd = getenv("WAYLAND_DISPLAY"), *xd = getenv("DISPLAY");
    if (!ws && (b == MM_WS_X11 || (b == MM_WS_AUTO && !(wd && *wd) && xd && *xd)))
        ws = mm_ws_x11_open(w, h, title, app_id, cb);
    if (!ws && b == MM_WS_X11) fprintf(stderr, "mfmb: cannot connect to an X11 display (DISPLAY unset?)\n");
    else if (!ws && b == MM_WS_WAYLAND) fprintf(stderr, "mfmb: cannot connect to a Wayland display (WAYLAND_DISPLAY unset?)\n");
    else if (!ws) fprintf(stderr, "mfmb: no display: neither Wayland (WAYLAND_DISPLAY) nor X11 (DISPLAY) answers\n");
    if (!ws) return NULL;
    for (int i = 0; i < MM_WS_SLOTS; i++) ws->watch[i].fd = -1;
    ws->cb = cb; ws->running = 1;
    return ws;
}
#define OP(r,n,p,a) r mm_ws_ ##n p { return ws->ops->n a; }
#define OPV(r,n,p,a) r mm_ws_ ##n p { ws->ops->n a; }
#include "ws_ops.def"
#undef OP
#undef OPV
static long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
static long long now_ms(void) { return now_us() / 1000; }
int mm_ws_run(mm_ws *ws)
{
    while (ws->running) {
        if (ws->cb.idle) ws->cb.idle(ws->cb.user, ws);
        ws->ready_now = 0; ws->wake_us = 0;
        int dfd = ws->ops->loop_prepare(ws);
        int timeout = ws->ready_now ? 0 : -1;
        if (ws->wake_us) {
            long long d = (ws->wake_us - now_us() + 999) / 1000;
            int t = d < 0 ? 0 : (int)d;
            if (timeout < 0 || t < timeout) timeout = t;
        }
        if (ws->timer_ms > 0) {
            long long d = ws->next_tick - now_ms();
            timeout = d < 0 ? 0 : (int)d;
        }
        if (ws->oneshot_at) {
            long long d = ws->oneshot_at - now_ms();
            int t = d < 0 ? 0 : (int)d;
            if (timeout < 0 || t < timeout) timeout = t;
        }
        for (int i = 0; i < MM_WS_SLOTS; i++) {
            if (ws->aux[i].us <= 0) continue;
            long long d = (ws->aux[i].next - now_us() + 999) / 1000;
            int t = d < 0 ? 0 : (int)d;
            if (timeout < 0 || t < timeout) timeout = t;
        }
        struct pollfd pfds[1 + MM_WS_SLOTS] = { { dfd, POLLIN, 0 } };
        int slot_of[1 + MM_WS_SLOTS], np = 1;
        for (int i = 0; i < MM_WS_SLOTS; i++)
            if (ws->watch[i].cb && ws->watch[i].fd >= 0) { pfds[np] = (struct pollfd){ ws->watch[i].fd, POLLIN, 0 }; slot_of[np++] = i; }
        int r = poll(pfds, (nfds_t)np, timeout);
        int perr = r < 0 ? errno : 0;
        for (int k = 1; r > 0 && k < np; k++)
            if ((pfds[k].revents & (POLLIN | POLLHUP)) && ws->watch[slot_of[k]].cb && ws->watch[slot_of[k]].fd == pfds[k].fd)
                ws->watch[slot_of[k]].cb(ws->cb.user, ws);
        int readable = r > 0 && (pfds[0].revents & POLLIN);
        if (ws->ops->loop_dispatch(ws, readable) < 0) break;
        if (r < 0 && perr != EINTR) break;
        if (ws->oneshot_at && now_ms() >= ws->oneshot_at) {
            ws->oneshot_at = 0;
            if (ws->cb.oneshot) ws->cb.oneshot(ws->cb.user, ws);
        }
        if (ws->timer_ms > 0 && now_ms() >= ws->next_tick) {
            ws->next_tick = now_ms() + ws->timer_ms;
            if (ws->cb.timer) ws->cb.timer(ws->cb.user, ws);
        }
        for (int i = 0; i < MM_WS_SLOTS; i++)
            if (ws->aux[i].us > 0 && ws->aux[i].cb && now_us() >= ws->aux[i].next) {
                long long nx = ws->aux[i].next + ws->aux[i].us, t = now_us();
                ws->aux[i].next = nx > t ? nx : t + ws->aux[i].us;
                ws->aux[i].cb(ws->cb.user, ws);
            }
    }
    return 0;
}
void mm_ws_slot_timer(mm_ws *ws, int slot, int ms, void (*cb)(void *user, mm_ws *ws))
{
    if (slot < 0 || slot >= MM_WS_SLOTS) return;
    mm_ws_slot_timer_us(ws, slot, (long long)ms * 1000, cb);
}
void mm_ws_slot_timer_us(mm_ws *ws, int slot, long long us, void (*cb)(void *user, mm_ws *ws))
{
    if (slot < 0 || slot >= MM_WS_SLOTS) return;
    ws->aux[slot].us = us; ws->aux[slot].cb = cb;
    ws->aux[slot].next = now_us() + us;
}
void mm_ws_slot_fd(mm_ws *ws, int slot, int fd, void (*cb)(void *user, mm_ws *ws))
{
    if (slot < 0 || slot >= MM_WS_SLOTS) return;
    ws->watch[slot].fd = cb ? fd : -1; ws->watch[slot].cb = cb;
}
void mm_ws_set_aux_timer(mm_ws *ws, int ms, void (*cb)(void *user, mm_ws *ws)) { mm_ws_slot_timer(ws, 0, ms, cb); }
void mm_ws_watch_fd(mm_ws *ws, int fd, void (*cb)(void *user, mm_ws *ws)) { mm_ws_slot_fd(ws, 0, fd, cb); }
void mm_ws_set_timer(mm_ws *ws, int ms)
{
    ws->timer_ms = ms;
    ws->next_tick = now_ms() + ms;
}
void mm_ws_set_oneshot(mm_ws *ws, int ms) { ws->oneshot_at = ms > 0 ? now_ms() + ms : 0; }
void mm_ws_close(mm_ws *ws) { ws->running = 0; }
