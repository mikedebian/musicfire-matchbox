#ifndef MMJB_WINDOW_H
#define MMJB_WINDOW_H
#include "../gfx/canvas.h"
#include <stdint.h>
#include <stddef.h>
#define MM_WS_MAX_WIN 15
#define MM_WS_DIALOG_WIN 3
#define MM_WS_RECORDER_WIN 4
#define MM_WS_MODAL_WIN 5
#define MM_WS_MODAL2_WIN 6
#define MM_WS_PREVIEW_WIN 7
#define MM_WS_BALLOON_WIN 8
#define MM_WS_MEDIA_WIN 9
#define MM_WS_SPLASH_WIN 10
#define MM_WS_EQ_WIN 11
#define MM_WS_VIS_WIN 12
#define MM_WS_WELCOME_WIN 13
#define MM_WS_DSP_WIN 14
typedef struct mm_ws mm_ws;
typedef enum { MM_WS_AUTO, MM_WS_WAYLAND, MM_WS_X11 } mm_ws_backend;
int mm_ws_backend_parse(const char *s, mm_ws_backend *b);
const char *mm_ws_backend_name(mm_ws *ws);
typedef enum { MM_PTR_MOTION, MM_PTR_DOWN, MM_PTR_UP, MM_PTR_LEAVE, MM_PTR_RDOWN, MM_PTR_WHEEL } mm_ptr_kind;
int mm_ws_wheel(mm_ws *ws);
void mm_ws_move_on_map(mm_ws *ws, int idx, uint32_t serial);
int mm_ws_child_open(mm_ws *ws, int idx, int parent, int w, int h, int x, int y);
void mm_ws_child_move(mm_ws *ws, int idx, int x, int y);
typedef enum { MM_CURSOR_ARROW, MM_CURSOR_SIZE_NS, MM_CURSOR_SIZE_NWSE, MM_CURSOR_SIZE_WE, MM_CURSOR_SIZE_NESW, MM_CURSOR_HAND } mm_cursor;
mm_cursor mm_cursor_for_edges(unsigned edges);
typedef struct {
    void *user;
    void (*paint)(void *user, int win, mm_canvas *c);
    void (*pointer)(void *user, mm_ws *ws, int win, mm_ptr_kind k, int x, int y, uint32_t serial);
    void (*timer)(void *user, mm_ws *ws);
    void (*oneshot)(void *user, mm_ws *ws);
    void (*close)(void *user, mm_ws *ws, int win);
    void (*key)(void *user, mm_ws *ws, int win, unsigned code, unsigned mods, int ch);
    void (*configure)(void *user, mm_ws *ws, int win, int w, int h, int activated);
    void (*idle)(void *user, mm_ws *ws);
    void (*moved)(void *user, mm_ws *ws, int win, int x, int y);
} mm_ws_callbacks;
typedef struct {
    void *user;
    void (*paint)(void *user, int level, mm_canvas *c);
    void (*pointer)(void *user, mm_ws *ws, int level, mm_ptr_kind k, int x, int y);
    void (*dismissed)(void *user, mm_ws *ws);
} mm_ws_popup_callbacks;
void mm_ws_main_is_dialog(int on);
mm_ws *mm_ws_open(mm_ws_backend b, int w, int h, const char *title, const char *app_id, mm_ws_callbacks cb);
int mm_ws_run(mm_ws *ws);
void mm_ws_close(mm_ws *ws);
void mm_ws_destroy(mm_ws *ws);
int mm_ws_win_open(mm_ws *ws, int win, int w, int h, const char *title);
void mm_ws_win_close(mm_ws *ws, int win);
int mm_ws_win_is_open(mm_ws *ws, int win);
void mm_ws_move(mm_ws *ws, int win, uint32_t serial);
void mm_ws_minimize(mm_ws *ws, int win);
void mm_ws_maximize(mm_ws *ws, int win);
int mm_ws_set_above(mm_ws *ws, int idx, int on);
int mm_ws_above_supported(mm_ws *ws);
int mm_ws_above_pos(mm_ws *ws, int idx, int *x, int *y);
void mm_ws_set_above_pos(mm_ws *ws, int idx, int x, int y);
void mm_ws_set_resizable(mm_ws *ws, int win, int on, int minw, int minh, int maxw, int maxh);
void mm_ws_begin_resize(mm_ws *ws, int win, uint32_t serial, unsigned edges);
int mm_ws_positions(mm_ws *ws);
int mm_ws_win_rect(mm_ws *ws, int win, mm_rect *r);
void mm_ws_win_place(mm_ws *ws, int win, int x, int y);
int mm_ws_pointer_root(mm_ws *ws, int *x, int *y);
int mm_ws_work_area(mm_ws *ws, int x, int y, mm_rect *r);
void mm_ws_restack(mm_ws *ws, const int *wins, int n);
void mm_ws_set_owned(mm_ws *ws, int win, int on);
void mm_ws_redraw(mm_ws *ws);
void mm_ws_redraw_win(mm_ws *ws, int win);
void mm_ws_animate(mm_ws *ws, int win);
int mm_ws_can_update(mm_ws *ws, int win);
int mm_ws_update_rect(mm_ws *ws, int win, mm_rect r, void (*paint)(void *u, mm_canvas *c, mm_rect r), void *u);
void mm_ws_resize(mm_ws *ws, int win, int w, int h);
void mm_ws_set_timer(mm_ws *ws, int ms);
void mm_ws_set_oneshot(mm_ws *ws, int ms);
void mm_ws_set_cursor(mm_ws *ws, mm_cursor c);
void mm_ws_set_caption_painter(void (*fn)(mm_canvas *c, const char *title, int active));
int mm_ws_clip_set(mm_ws *ws, const char *mime, const void *data, size_t n);
int mm_ws_clip_get(mm_ws *ws, const char *const *mimes, unsigned char **data, size_t *n, char *got, size_t gn);
int mm_ws_popup_open(mm_ws *ws, int win, int ax, int ay, int aw, int ah, int w, int h,
                        uint32_t serial, mm_ws_popup_callbacks cb);
void mm_ws_popup_redraw(mm_ws *ws);
void mm_ws_popup_close(mm_ws *ws, int from_level);
enum { MM_MOD_SHIFT = 1, MM_MOD_CTRL = 2, MM_MOD_ALT = 4 };
unsigned mm_ws_modifiers(mm_ws *ws);
void mm_ws_set_aux_timer(mm_ws *ws, int ms, void (*cb)(void *user, mm_ws *ws));
void mm_ws_watch_fd(mm_ws *ws, int fd, void (*cb)(void *user, mm_ws *ws));
#define MM_WS_SLOTS 26
enum { MM_WS_SLOT_AUDIO = 0, MM_WS_SLOT_CD = 1, MM_WS_SLOT_REC = 2, MM_WS_SLOT_SCAN = 3, MM_WS_SLOT_LIB = 4, MM_WS_SLOT_IPC = 5, MM_WS_SLOT_PORTAL = 6, MM_WS_SLOT_CONV = 7, MM_WS_SLOT_ART = 8, MM_WS_SLOT_MARQUEE = 9, MM_WS_SLOT_LYRICS = 10, MM_WS_SLOT_PRINT = 11, MM_WS_SLOT_SPLASH = 12, MM_WS_SLOT_VIS = 13, MM_WS_SLOT_NETPAGE = 14, MM_WS_SLOT_MBINFO = 15, MM_WS_SLOT_BURN = 16, MM_WS_SLOT_PORTDEV = 17, MM_WS_SLOT_STAG = 18, MM_WS_SLOT_WALLPAPER = 19, MM_WS_SLOT_DSPSCAN = 20, MM_WS_SLOT_DSPUI = 21, MM_WS_SLOT_DDF = 22, MM_WS_SLOT_UPDATE = 23, MM_WS_SLOT_VIDEO = 24, MM_WS_SLOT_RADIO = 25 };
void mm_ws_slot_timer(mm_ws *ws, int slot, int ms, void (*cb)(void *user, mm_ws *ws));
void mm_ws_slot_fd(mm_ws *ws, int slot, int fd, void (*cb)(void *user, mm_ws *ws));
void mm_ws_slot_timer_us(mm_ws *ws, int slot, long long us, void (*cb)(void *user, mm_ws *ws));
int mm_ws_vis_open(mm_ws *ws, int parent, void (*done)(void *user, mm_ws *ws));
void mm_ws_vis_close(mm_ws *ws);
void mm_ws_vis_place(mm_ws *ws, int x, int y, int w, int h);
int mm_ws_vis_ready(mm_ws *ws);
uint32_t *mm_ws_vis_buffer(mm_ws *ws, int w, int h);
int mm_ws_vis_commit(mm_ws *ws);
#endif
