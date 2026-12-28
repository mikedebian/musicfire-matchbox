#define _GNU_SOURCE
#include "ws_impl.h"
#include <xcb/xcb.h>
#include <xcb/shm.h>
#include <xcb/shape.h>
#include <xcb/present.h>
#include <xcb/render.h>
#include <xcb/xkb.h>
#include <xcb/xcb_cursor.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-x11.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct x11 x11;
typedef struct {
    uint32_t *px;
    size_t size;
    int w, h;
    xcb_shm_seg_t seg;
    int busy;
} xpic;
typedef struct {
    x11 *x;
    int idx, open, mapped;
    int framed;
    int raise_on_map;
    xcb_window_t id;
    int w, h;
    int resizable, minw, minh, maxw, maxh;
    int activated, dirty, again;
    int frame;
    int have_pic;
    int parent, sub;
    int sx, sy;
    int rx, ry;
    int placed;
    int map_later;
    int nreq; int reqx[16], reqy[16];
    int want_ssd;
    char title[160];
    xpic pic;
    xcb_rectangle_t *rects; int nrects;
    int move_pending; uint32_t move_time;
} xwin;
typedef struct {
    xcb_window_t id;
    int x, y, w, h;
    xpic pic;
} xpop;
struct x11 {
    mm_ws base;
    xcb_connection_t *c;
    xcb_screen_t *scr;
    xcb_window_t root, hidden;
    xcb_gcontext_t gc;
    const char *app_id;
    int shm;
    uint8_t shm_event;
    uint8_t present_op;
    uint32_t present_serial;
    long long frame_at;
    int shape_input;
    xcb_render_pictformat_t rfmt;
    struct xvis {
        int parent;
        xcb_window_t id;
        xcb_pixmap_t pm; int pmw, pmh;
        xcb_render_picture_t src, dst;
        xpic b[2], *cur;
        int dx, dy, dw, dh;
        int frame, shown, held;
        void (*done)(void *user, mm_ws *ws);
    } *vis;
    int can_moveresize, can_above, can_restack;
    struct { int on, x, y; } pend[MM_WS_MAX_WIN];
    int owned[MM_WS_MAX_WIN];
    xwin win[MM_WS_MAX_WIN];
    xpop pops[4];
    int npops;
    mm_ws_popup_callbacks pcb;
    xcb_window_t ptr_win;
    int px, py, root_x, root_y;
    uint32_t last_time;
    unsigned state;
    int wheel;
    mm_cursor cursor;
    xcb_cursor_context_t *cctx;
    xcb_cursor_t cursors[6];
    int entering;
    struct xkb_context *xkb; struct xkb_keymap *xkm; struct xkb_state *xks;
    int32_t kbd_dev;
    xcb_generic_event_t **backlog; int nbacklog, capbacklog;
    unsigned char *clip; size_t clipn; char clip_mime[64]; int clip_own;
    struct { xcb_window_t req; xcb_atom_t prop, type; size_t off; int on; } incr;
    struct { int on, win, px, py, wx, wy; } drag;
    int above[MM_WS_MAX_WIN], above_x[MM_WS_MAX_WIN], above_y[MM_WS_MAX_WIN], above_pos[MM_WS_MAX_WIN];
};
enum { A_WM_PROTOCOLS, A_WM_DELETE_WINDOW, A_WM_CHANGE_STATE, A_NET_WM_NAME, A_UTF8_STRING, A_NET_WM_PID,
       A_MOTIF_WM_HINTS, A_NET_WM_STATE, A_NET_WM_STATE_ABOVE, A_NET_WM_STATE_MAXIMIZED_VERT, A_NET_WM_STATE_MAXIMIZED_HORZ,
       A_NET_WM_WINDOW_TYPE, A_NET_WM_WINDOW_TYPE_NORMAL, A_NET_WM_WINDOW_TYPE_DIALOG, A_NET_WM_WINDOW_TYPE_SPLASH,
       A_NET_WM_WINDOW_TYPE_UTILITY, A_NET_WM_STATE_SKIP_TASKBAR, A_NET_WM_STATE_SKIP_PAGER,
       A_NET_WORKAREA, A_NET_RESTACK_WINDOW,
       A_NET_WM_MOVERESIZE, A_NET_SUPPORTED, A_CLIPBOARD, A_TARGETS, A_INCR, A_MMJB_SEL, A_COUNT };
static const char *atom_names[A_COUNT] = { "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_CHANGE_STATE", "_NET_WM_NAME", "UTF8_STRING", "_NET_WM_PID",
       "_MOTIF_WM_HINTS", "_NET_WM_STATE", "_NET_WM_STATE_ABOVE", "_NET_WM_STATE_MAXIMIZED_VERT", "_NET_WM_STATE_MAXIMIZED_HORZ",
       "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL", "_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_WINDOW_TYPE_SPLASH",
       "_NET_WM_WINDOW_TYPE_UTILITY", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER",
       "_NET_WORKAREA", "_NET_RESTACK_WINDOW",
       "_NET_WM_MOVERESIZE", "_NET_SUPPORTED", "CLIPBOARD", "TARGETS", "INCR", "MFMB_SELECTION" };
static xcb_atom_t atoms[A_COUNT];
#define OP(r,n,p,a) static r xb_ ##n p;
#define OPV(r,n,p,a) static r xb_ ##n p;
#include "ws_ops.def"
#undef OP
#undef OPV
static long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
static xcb_atom_t atom(x11 *x, const char *name)
{
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(x->c, xcb_intern_atom(x->c, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_ATOM_NONE;
    free(r);
    return a;
}
static void client_msg(x11 *x, xcb_window_t w, xcb_atom_t type, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3, uint32_t d4)
{
    xcb_client_message_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.response_type = XCB_CLIENT_MESSAGE;
    ev.format = 32; ev.window = w; ev.type = type;
    ev.data.data32[0] = d0; ev.data.data32[1] = d1; ev.data.data32[2] = d2; ev.data.data32[3] = d3; ev.data.data32[4] = d4;
    xcb_send_event(x->c, 0, x->root, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, (const char *)&ev);
}
static void pic_free(x11 *x, xpic *p)
{
    if (p->seg) xcb_shm_detach(x->c, p->seg);
    if (p->px) { if (p->seg) munmap(p->px, p->size); else free(p->px); }
    memset(p, 0, sizeof *p);
}
static int pic_alloc(x11 *x, xpic *p, int w, int h)
{
    pic_free(x, p);
    p->w = w; p->h = h;
    p->size = (size_t)w * h * 4;
    if (!p->size) p->size = 4;
    if (x->shm) {
        int fd = memfd_create("mfmb-x11", MFD_CLOEXEC);
        if (fd >= 0 && ftruncate(fd, (off_t)p->size) == 0) {
            p->px = mmap(NULL, p->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (p->px != MAP_FAILED) {
                p->seg = xcb_generate_id(x->c);
                xcb_shm_attach_fd(x->c, p->seg, fd, 0);
                return 0;
            }
            p->px = NULL;
        }
        if (fd >= 0) close(fd);
    }
    p->px = calloc(1, p->size);
    return p->px ? 0 : -1;
}
static void pic_put(x11 *x, xpic *p, xcb_drawable_t d, int rx, int ry, int rw, int rh)
{
    if (rw <= 0 || rh <= 0) return;
    if (p->seg) {
        xcb_shm_put_image(x->c, d, x->gc, (uint16_t)p->w, (uint16_t)p->h, (uint16_t)rx, (uint16_t)ry, (uint16_t)rw, (uint16_t)rh,
                          (int16_t)rx, (int16_t)ry, x->scr->root_depth, XCB_IMAGE_FORMAT_Z_PIXMAP, 1, p->seg, 0);
        p->busy = 1;
        return;
    }
    uint32_t max = xcb_get_maximum_request_length(x->c) * 4 - 64;
    int band = (int)(max / ((uint32_t)rw * 4)); if (band < 1) band = 1;
    uint32_t *row = malloc((size_t)rw * 4 * (size_t)(band < rh ? band : rh));
    for (int y = ry; y < ry + rh; y += band) {
        int n = ry + rh - y < band ? ry + rh - y : band;
        for (int k = 0; k < n; k++) memcpy(row + (size_t)k * rw, p->px + (size_t)(y + k) * p->w + rx, (size_t)rw * 4);
        xcb_put_image(x->c, XCB_IMAGE_FORMAT_Z_PIXMAP, d, x->gc, (uint16_t)rw, (uint16_t)n, (int16_t)rx, (int16_t)y, 0,
                      x->scr->root_depth, (uint32_t)rw * 4 * (uint32_t)n, (const uint8_t *)row);
    }
    free(row);
}
static void win_shape(xwin *w)
{
    x11 *x = w->x;
    const uint32_t *px = w->pic.px;
    int cap = 64, n = 0, start = 0;
    xcb_rectangle_t *r = malloc(sizeof *r * (size_t)cap);
    for (int y = 1; y <= w->h; y++) {
        int same = y < w->h;
        for (int k = 0; same && k < w->w; k++)
            if ((px[(size_t)y * w->w + k] >> 31) != (px[(size_t)start * w->w + k] >> 31)) same = 0;
        if (same) continue;
        const uint32_t *row = px + (size_t)start * w->w;
        for (int k = 0; k < w->w;) {
            while (k < w->w && !(row[k] >> 31)) k++;
            int k0 = k;
            while (k < w->w && (row[k] >> 31)) k++;
            if (k > k0) {
                if (n == cap) { cap *= 2; r = realloc(r, sizeof *r * (size_t)cap); }
                r[n++] = (xcb_rectangle_t){ (int16_t)k0, (int16_t)start, (uint16_t)(k - k0), (uint16_t)(y - start) };
            }
        }
        start = y;
    }
    if (n == 1 && r[0].x == 0 && r[0].y == 0 && r[0].width == w->w && r[0].height == w->h) n = 0;
    if (n == w->nrects && (!n || (w->rects && !memcmp(r, w->rects, sizeof *r * (size_t)n)))) { free(r); return; }
    int had = w->nrects > 0;
    free(w->rects);
    w->rects = n ? r : NULL; w->nrects = n;
    if (!n) free(r);
    if (n) xcb_shape_rectangles(x->c, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED, w->id, 0, 0, (uint32_t)n, w->rects);
    else if (had) xcb_shape_mask(x->c, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, w->id, 0, 0, XCB_NONE);
}
static void win_pace(xwin *w)
{
    x11 *x = w->x;
    if (!w->mapped) return;
    w->frame = 1;
    if (x->present_op) xcb_present_notify_msc(x->c, w->id, ++x->present_serial, 0, 1, 0);
    else if (!x->frame_at) x->frame_at = now_us() + 16667;
}
static void win_draw(xwin *w)
{
    x11 *x = w->x;
    if (!w->open) return;
    if (w->frame || w->pic.busy) { w->dirty = 1; return; }
    if (w->pic.w != w->w || w->pic.h != w->h || !w->pic.px)
        if (pic_alloc(x, &w->pic, w->w, w->h)) { w->dirty = 1; return; }
    mm_canvas c;
    mm_canvas_wrap(&c, w->pic.px, w->w, w->h, w->w);
    if (x->base.cb.paint) x->base.cb.paint(x->base.cb.user, w->idx, &c);
    win_shape(w);
    w->have_pic = 1;
    if (w->mapped) { pic_put(x, &w->pic, w->id, 0, 0, w->w, w->h); win_pace(w); }
    w->dirty = w->again;
    w->again = 0;
}
static int xb_can_update(mm_ws *ws, int win)
{
    x11 *x = (x11 *)ws;
    if (win < 0 || win >= MM_WS_MAX_WIN) return 0;
    xwin *w = &x->win[win];
    return w->open && w->mapped && w->have_pic && !w->frame && !w->dirty && !w->pic.busy && w->pic.w == w->w && w->pic.h == w->h;
}
static int xb_update_rect(mm_ws *ws, int win, mm_rect r, void (*paint)(void *u, mm_canvas *c, mm_rect r), void *u)
{
    x11 *x = (x11 *)ws;
    if (!xb_can_update(ws, win)) return 0;
    xwin *w = &x->win[win];
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > w->w) r.w = w->w - r.x;
    if (r.y + r.h > w->h) r.h = w->h - r.y;
    if (r.w <= 0 || r.h <= 0) return 0;
    mm_canvas c;
    mm_canvas_wrap(&c, w->pic.px, w->w, w->h, w->w);
    paint(u, &c, r);
    pic_put(x, &w->pic, w->id, r.x, r.y, r.w, r.h);
    win_pace(w);
    return 1;
}
static void set_string(x11 *x, xcb_window_t id, xcb_atom_t prop, xcb_atom_t type, const char *s, size_t n)
{
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, id, prop, type, 8, (uint32_t)n, s);
}
static void set_size_hints(xwin *w)
{
    uint32_t h[18] = { 16 | 32 | 512 };
    h[17] = XCB_GRAVITY_STATIC;
    if (w->placed) { h[0] |= 1 | 4; h[1] = (uint32_t)w->rx; h[2] = (uint32_t)w->ry; }
    h[5] = (uint32_t)(w->resizable ? w->minw : w->w); h[6] = (uint32_t)(w->resizable ? w->minh : w->h);
    h[7] = (uint32_t)(w->resizable ? (w->maxw > 0 ? w->maxw : 32767) : w->w);
    h[8] = (uint32_t)(w->resizable ? (w->maxh > 0 ? w->maxh : 32767) : w->h);
    xcb_change_property(w->x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 32, 18, h);
}
static int xb_win_open(mm_ws *ws, int idx, int width, int height, const char *title)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return -1;
    xwin *w = &x->win[idx];
    if (w->open) { xb_resize(ws, idx, width, height); return 0; }
    int rs = w->resizable, a = w->minw, b = w->minh, c = w->maxw, e = w->maxh;
    memset(w, 0, sizeof *w);
    w->resizable = rs; w->minw = a; w->minh = b; w->maxw = c; w->maxh = e;
    w->x = x; w->idx = idx; w->w = width; w->h = height; w->parent = -1;
    snprintf(w->title, sizeof w->title, "%s", title ? title : "");
    w->want_ssd = idx == MM_WS_DIALOG_WIN || (idx >= MM_WS_MODAL_WIN && idx != MM_WS_MEDIA_WIN && idx != MM_WS_SPLASH_WIN && idx != MM_WS_WELCOME_WIN) || (idx == 0 && mm_ws_main_dialog);
    w->id = xcb_generate_id(x->c);
    uint32_t mask = XCB_CW_BACK_PIXMAP | XCB_CW_EVENT_MASK;
    uint32_t vals[] = { XCB_BACK_PIXMAP_NONE,
                        XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
                        XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW | XCB_EVENT_MASK_KEY_PRESS |
                        XCB_EVENT_MASK_FOCUS_CHANGE };
    xcb_create_window(x->c, XCB_COPY_FROM_PARENT, w->id, x->root, 0, 0, (uint16_t)width, (uint16_t)height, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, x->scr->root_visual, mask, vals);
    set_string(x, w->id, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, w->title, strlen(w->title));
    set_string(x, w->id, atoms[A_NET_WM_NAME], atoms[A_UTF8_STRING], w->title, strlen(w->title));
    char cls[160]; int n = snprintf(cls, sizeof cls, "%s", x->app_id); n += 1 + snprintf(cls + n + 1, sizeof cls - (size_t)n - 1, "%s", x->app_id);
    set_string(x, w->id, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, cls, (size_t)n + 1);
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_WM_PROTOCOLS], XCB_ATOM_ATOM, 32, 1, &atoms[A_WM_DELETE_WINDOW]);
    uint32_t pid = (uint32_t)getpid();
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_NET_WM_PID], XCB_ATOM_CARDINAL, 32, 1, &pid);
    uint32_t wmh[9] = { 1 | 2, 1, 1 };
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 32, 9, wmh);
    set_size_hints(w);
    if (!w->want_ssd) {
        uint32_t motif[5] = { 2, 0, 0, 0, 0 };
        xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_MOTIF_WM_HINTS], atoms[A_MOTIF_WM_HINTS], 32, 5, motif);
    }
    xcb_atom_t type = idx == MM_WS_SPLASH_WIN ? atoms[A_NET_WM_WINDOW_TYPE_SPLASH] : w->want_ssd ? atoms[A_NET_WM_WINDOW_TYPE_DIALOG] : atoms[A_NET_WM_WINDOW_TYPE_NORMAL];
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_NET_WM_WINDOW_TYPE], XCB_ATOM_ATOM, 32, 1, &type);
    int owner = -1;
    if (idx == 1 || idx == 2 || idx == MM_WS_RECORDER_WIN || idx == MM_WS_PREVIEW_WIN) ;
    else if (idx == MM_WS_MODAL2_WIN && x->win[MM_WS_MODAL_WIN].open) owner = MM_WS_MODAL_WIN;
    else if (idx == MM_WS_MODAL_WIN && x->win[MM_WS_VIS_WIN].open) owner = MM_WS_VIS_WIN;
    else if (idx == MM_WS_MODAL_WIN && x->win[MM_WS_DIALOG_WIN].open) owner = MM_WS_DIALOG_WIN;
    else if (idx > 0 && x->win[0].open) owner = 0;
    if (owner >= 0) xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, &x->win[owner].id);
    w->raise_on_map = owner >= 0;
    if (x->owned[idx] && idx > 0 && x->win[0].open) { owner = 0; xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, &x->win[0].id); }
    {
        xcb_atom_t st[3]; int ns = 0;
        if (x->above[idx]) st[ns++] = atoms[A_NET_WM_STATE_ABOVE];
        if (x->owned[idx]) { st[ns++] = atoms[A_NET_WM_STATE_SKIP_TASKBAR]; st[ns++] = atoms[A_NET_WM_STATE_SKIP_PAGER]; }
        if (ns) xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_NET_WM_STATE], XCB_ATOM_ATOM, 32, (uint32_t)ns, st);
    }
    if (x->pend[idx].on) {
        x->pend[idx].on = 0;
        w->rx = x->pend[idx].x; w->ry = x->pend[idx].y;
        uint32_t pos[2] = { (uint32_t)w->rx, (uint32_t)w->ry };
        xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
        w->placed = 1;
        set_size_hints(w);
    }
    if (x->present_op) xcb_present_select_input(x->c, xcb_generate_id(x->c), w->id, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
    w->open = 1;
    win_draw(w);
    if (x->above[idx] && x->above_pos[idx]) {
        uint32_t pos[2] = { (uint32_t)x->above_x[idx], (uint32_t)x->above_y[idx] };
        xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
    }
    if (idx == 0) w->map_later = 1;
    else xcb_map_window(x->c, w->id);
    return 0;
}
static void panel_place(x11 *x, xwin *w)
{
    xwin *p = &x->win[w->parent];
    uint32_t pos[2] = { (uint32_t)(p->rx + w->sx), (uint32_t)(p->ry + w->sy) };
    xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
}
static int root_pos(x11 *x, xcb_window_t id, int *rx, int *ry);
static int xb_child_open(mm_ws *ws, int idx, int parent, int width, int height, int px, int py)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN || parent < 0 || parent >= MM_WS_MAX_WIN || !x->win[parent].open) return -1;
    xwin *w = &x->win[idx];
    if (w->open && (!w->sub || w->parent != parent)) xb_win_close(ws, idx);
    if (w->open) { xb_resize(ws, idx, width, height); xb_child_move(ws, idx, px, py); return 0; }
    xwin *p = &x->win[parent];
    if (p->mapped) root_pos(x, p->id, &p->rx, &p->ry);
    memset(w, 0, sizeof *w);
    w->x = x; w->idx = idx; w->w = width; w->h = height; w->parent = parent; w->sub = 1; w->sx = px; w->sy = py;
    w->id = xcb_generate_id(x->c);
    uint32_t vals[] = { XCB_BACK_PIXMAP_NONE,
                        XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
                        XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW | XCB_EVENT_MASK_KEY_PRESS };
    xcb_create_window(x->c, XCB_COPY_FROM_PARENT, w->id, x->root, (int16_t)(p->rx + px), (int16_t)(p->ry + py), (uint16_t)width, (uint16_t)height, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, x->scr->root_visual, XCB_CW_BACK_PIXMAP | XCB_CW_EVENT_MASK, vals);
    char cls[160]; int n = snprintf(cls, sizeof cls, "%s", x->app_id); n += 1 + snprintf(cls + n + 1, sizeof cls - (size_t)n - 1, "%s", x->app_id);
    set_string(x, w->id, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, cls, (size_t)n + 1);
    uint32_t wmh[9] = { 1 | 2, 0, 1 };
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 32, 9, wmh);
    uint32_t h[18] = { 1 | 4 | 16 | 32 | 512 };
    h[1] = (uint32_t)(p->rx + px); h[2] = (uint32_t)(p->ry + py);
    h[5] = h[7] = (uint32_t)width; h[6] = h[8] = (uint32_t)height; h[17] = XCB_GRAVITY_STATIC;
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 32, 18, h);
    uint32_t motif[5] = { 2, 0, 0, 0, 0 };
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_MOTIF_WM_HINTS], atoms[A_MOTIF_WM_HINTS], 32, 5, motif);
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_NET_WM_WINDOW_TYPE], XCB_ATOM_ATOM, 32, 1, &atoms[A_NET_WM_WINDOW_TYPE_UTILITY]);
    xcb_atom_t st[2] = { atoms[A_NET_WM_STATE_SKIP_TASKBAR], atoms[A_NET_WM_STATE_SKIP_PAGER] };
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, atoms[A_NET_WM_STATE], XCB_ATOM_ATOM, 32, 2, st);
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, &p->id);
    if (x->present_op) xcb_present_select_input(x->c, xcb_generate_id(x->c), w->id, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
    w->open = 1;
    win_draw(w);
    xcb_map_window(x->c, w->id);
    return 0;
}
static void xb_child_move(mm_ws *ws, int idx, int px, int py)
{
    x11 *x = (x11 *)ws;
    xwin *w = &x->win[idx];
    if (!w->open || !w->sub) return;
    w->sx = px; w->sy = py;
    panel_place(x, w);
}
static void xb_win_close(mm_ws *ws, int idx)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return;
    xwin *w = &x->win[idx];
    if (!w->open) return;
    if (x->vis && x->vis->parent == idx) xb_vis_close(ws);
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (i != idx && x->win[i].open && x->win[i].sub && x->win[i].parent == idx) xb_win_close(ws, i);
    if (x->ptr_win == w->id) x->ptr_win = XCB_NONE;
    if (x->drag.on && x->drag.win == idx) { x->drag.on = 0; xcb_ungrab_pointer(x->c, XCB_CURRENT_TIME); }
    xcb_destroy_window(x->c, w->id);
    pic_free(x, &w->pic);
    free(w->rects);
    int rs = w->resizable, a = w->minw, b = w->minh, c = w->maxw, e = w->maxh;
    memset(w, 0, sizeof *w);
    w->resizable = rs; w->minw = a; w->minh = b; w->maxw = c; w->maxh = e;
}
static int xb_win_is_open(mm_ws *ws, int idx) { x11 *x = (x11 *)ws; return idx >= 0 && idx < MM_WS_MAX_WIN && x->win[idx].open; }
static void xb_resize(mm_ws *ws, int idx, int width, int height)
{
    x11 *x = (x11 *)ws;
    xwin *w = &x->win[idx];
    if (!w->open) return;
    if (width == w->w && height == w->h) { win_draw(w); return; }
    w->w = width; w->h = height;
    if (!w->sub) set_size_hints(w);
    uint32_t sz[2] = { (uint32_t)width, (uint32_t)height };
    xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, sz);
    w->have_pic = 0;
    win_draw(w);
}
static void xb_redraw(mm_ws *ws) { x11 *x = (x11 *)ws; for (int i = 0; i < MM_WS_MAX_WIN; i++) win_draw(&x->win[i]); }
static void xb_redraw_win(mm_ws *ws, int idx) { x11 *x = (x11 *)ws; if (idx >= 0 && idx < MM_WS_MAX_WIN) win_draw(&x->win[idx]); }
static void xb_animate(mm_ws *ws, int idx) { x11 *x = (x11 *)ws; if (idx >= 0 && idx < MM_WS_MAX_WIN) x->win[idx].again = 1; }
static void moveresize(x11 *x, xwin *w, uint32_t dir)
{
    if (!x->can_moveresize || !w->open || w->sub) return;
    xcb_ungrab_pointer(x->c, XCB_CURRENT_TIME);
    client_msg(x, w->id, atoms[A_NET_WM_MOVERESIZE], (uint32_t)x->root_x, (uint32_t)x->root_y, dir, 1, 1);
}
static void xb_move(mm_ws *ws, int idx, uint32_t serial) { (void)serial; x11 *x = (x11 *)ws; moveresize(x, &x->win[idx], 8); }
static void xb_move_on_map(mm_ws *ws, int idx, uint32_t serial)
{
    x11 *x = (x11 *)ws;
    xwin *w = &x->win[idx];
    if (w->open && w->mapped) xb_move(ws, idx, serial);
    else { w->move_pending = 1; w->move_time = serial; }
}
static void xb_set_resizable(mm_ws *ws, int idx, int on, int minw, int minh, int maxw, int maxh)
{
    x11 *x = (x11 *)ws;
    xwin *w = &x->win[idx];
    if (w->resizable == on && w->minw == minw && w->minh == minh && w->maxw == maxw && w->maxh == maxh) return;
    w->resizable = on; w->minw = minw; w->minh = minh; w->maxw = maxw; w->maxh = maxh;
    if (w->open && !w->sub) set_size_hints(w);
}
static void xb_begin_resize(mm_ws *ws, int idx, uint32_t serial, unsigned edges)
{
    (void)serial;
    x11 *x = (x11 *)ws;
    static const int dir[16] = { -1, 1, 5, -1, 7, 0, 6, -1, 3, 2, 4, -1, -1, -1, -1, -1 };
    if (dir[edges & 15] >= 0) moveresize(x, &x->win[idx], (uint32_t)dir[edges & 15]);
}
static void xb_minimize(mm_ws *ws, int idx)
{
    x11 *x = (x11 *)ws;
    if (x->win[idx].open && !x->win[idx].sub) client_msg(x, x->win[idx].id, atoms[A_WM_CHANGE_STATE], 3, 0, 0, 0, 0);
}
static void xb_maximize(mm_ws *ws, int idx)
{
    x11 *x = (x11 *)ws;
    if (x->win[idx].open && !x->win[idx].sub)
        client_msg(x, x->win[idx].id, atoms[A_NET_WM_STATE], 1, atoms[A_NET_WM_STATE_MAXIMIZED_VERT], atoms[A_NET_WM_STATE_MAXIMIZED_HORZ], 1, 0);
}
static int root_pos(x11 *x, xcb_window_t id, int *rx, int *ry)
{
    xcb_translate_coordinates_reply_t *r = xcb_translate_coordinates_reply(x->c, xcb_translate_coordinates(x->c, id, x->root, 0, 0), NULL);
    if (!r) return 0;
    *rx = r->dst_x; *ry = r->dst_y;
    free(r);
    return 1;
}
static int xb_set_above(mm_ws *ws, int idx, int on)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return -1;
    if (on && !x->can_above) { x->above[idx] = 0; return -1; }
    x->above[idx] = !!on;
    xwin *w = &x->win[idx];
    if (w->open && !w->sub) client_msg(x, w->id, atoms[A_NET_WM_STATE], on ? 1 : 0, atoms[A_NET_WM_STATE_ABOVE], 0, 1, 0);
    return 0;
}
static int xb_above_supported(mm_ws *ws) { return ((x11 *)ws)->can_above; }
static int xb_above_pos(mm_ws *ws, int idx, int *px, int *py)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return 0;
    if (x->win[idx].open && x->win[idx].mapped && root_pos(x, x->win[idx].id, px, py)) return 1;
    if (!x->above_pos[idx]) return 0;
    *px = x->above_x[idx]; *py = x->above_y[idx];
    return 1;
}
static void xb_set_above_pos(mm_ws *ws, int idx, int px, int py)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return;
    x->above_x[idx] = px; x->above_y[idx] = py; x->above_pos[idx] = 1;
}
static void popup_draw(x11 *x, int i)
{
    xpop *p = &x->pops[i];
    if (!p->pic.px) return;
    mm_canvas c;
    mm_canvas_wrap(&c, p->pic.px, p->w, p->h, p->w);
    if (x->pcb.paint) x->pcb.paint(x->pcb.user, i, &c);
    pic_put(x, &p->pic, p->id, 0, 0, p->w, p->h);
}
static void screen_area(x11 *x, int *sw, int *sh) { *sw = x->scr->width_in_pixels; *sh = x->scr->height_in_pixels; }
static int xb_popup_open(mm_ws *ws, int win, int ax, int ay, int aw, int ah, int w, int h, uint32_t serial, mm_ws_popup_callbacks cb)
{
    x11 *x = (x11 *)ws;
    (void)serial;
    if (x->npops >= 4 || (x->npops == 0 && (win < 0 || win >= MM_WS_MAX_WIN || !x->win[win].open))) return -1;
    int ox, oy;
    if (x->npops == 0) { if (!root_pos(x, x->win[win].id, &ox, &oy)) return -1; }
    else { ox = x->pops[x->npops - 1].x; oy = x->pops[x->npops - 1].y; }
    if (aw <= 0) aw = 1;
    if (ah <= 0) ah = 1;
    int sw, sh;
    screen_area(x, &sw, &sh);
    int px = ox + ax, py = oy + ay;
    if (px + w > sw) { int fx = ox + ax + aw - w; px = fx >= 0 ? fx : sw - w; }
    if (py + h > sh) { int fy = oy + ay + ah - h; py = fy >= 0 ? fy : sh - h; }
    if (px < 0) px = 0;
    if (py < 0) py = 0;
    int i = x->npops;
    xpop *p = &x->pops[i];
    memset(p, 0, sizeof *p);
    if (i == 0) x->pcb = cb;
    p->x = px; p->y = py; p->w = w; p->h = h;
    if (pic_alloc(x, &p->pic, w, h)) return -1;
    p->id = xcb_generate_id(x->c);
    uint32_t vals[] = { XCB_BACK_PIXMAP_NONE, 1,
                        XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE |
                        XCB_EVENT_MASK_POINTER_MOTION | XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW };
    xcb_create_window(x->c, XCB_COPY_FROM_PARENT, p->id, x->root, (int16_t)px, (int16_t)py, (uint16_t)w, (uint16_t)h, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, x->scr->root_visual, XCB_CW_BACK_PIXMAP | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, vals);
    x->npops = i + 1;
    xcb_map_window(x->c, p->id);
    popup_draw(x, i);
    if (i == 0)
        free(xcb_grab_pointer_reply(x->c, xcb_grab_pointer(x->c, 1, p->id,
                 XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION |
                 XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW,
                 XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE, XCB_CURRENT_TIME), NULL));
    return i;
}
static void xb_popup_redraw(mm_ws *ws) { x11 *x = (x11 *)ws; for (int i = 0; i < x->npops; i++) popup_draw(x, i); }
static void xb_popup_close(mm_ws *ws, int from)
{
    x11 *x = (x11 *)ws;
    if (from < 0) from = 0;
    while (x->npops > from) {
        xpop *p = &x->pops[--x->npops];
        if (x->ptr_win == p->id) x->ptr_win = XCB_NONE;
        xcb_destroy_window(x->c, p->id);
        pic_free(x, &p->pic);
        memset(p, 0, sizeof *p);
    }
    if (!x->npops) {
        xcb_ungrab_pointer(x->c, XCB_CURRENT_TIME);
        memset(&x->pcb, 0, sizeof x->pcb);
    }
}
static void apply_cursor(x11 *x)
{
    if (!x->cctx || x->ptr_win == XCB_NONE) return;
    static const char *names[][8] = {
        { "left_ptr", "default", "arrow", "top_left_arrow", NULL },
        { "ns-resize", "sb_v_double_arrow", "size_ver", "row-resize", "v_double_arrow", "00008160000006810000408080010102", "top_side", NULL },
        { "nwse-resize", "bottom_right_corner", "size_fdiag", "se-resize", "c7088f0f3e6c8088236ef8e1e3e70000", NULL },
        { "ew-resize", "sb_h_double_arrow", "size_hor", "col-resize", "h_double_arrow", "028006030e0e7ebffc7f7070c0600140", "right_side", NULL },
        { "nesw-resize", "bottom_left_corner", "size_bdiag", "sw-resize", "fcf1c3c7cd4491d801f1e1c78f100000", NULL },
        { "pointer", "hand2", "hand1", "pointing_hand", "hand", "left_ptr", NULL } };
    int c = (int)x->cursor;
    if (!x->cursors[c])
        for (int i = 0; i < 8 && names[c][i] && !x->cursors[c]; i++) x->cursors[c] = xcb_cursor_load_cursor(x->cctx, names[c][i]);
    uint32_t v = x->cursors[c];
    xcb_change_window_attributes(x->c, x->ptr_win, XCB_CW_CURSOR, &v);
}
static void xb_set_cursor(mm_ws *ws, mm_cursor c)
{
    x11 *x = (x11 *)ws;
    if (x->cursor == c) return;
    x->cursor = c;
    if (!x->entering) apply_cursor(x);
}
static unsigned xb_modifiers(mm_ws *ws)
{
    x11 *x = (x11 *)ws;
    return (x->state & XCB_MOD_MASK_SHIFT ? MM_MOD_SHIFT : 0) | (x->state & XCB_MOD_MASK_CONTROL ? MM_MOD_CTRL : 0) | (x->state & XCB_MOD_MASK_1 ? MM_MOD_ALT : 0);
}
static int xb_wheel(mm_ws *ws) { return ((x11 *)ws)->wheel; }
static xwin *win_of(x11 *x, xcb_window_t id)
{
    for (int i = 0; i < MM_WS_MAX_WIN; i++) if (x->win[i].open && x->win[i].id == id) return &x->win[i];
    return NULL;
}
static int pop_of(x11 *x, xcb_window_t id)
{
    for (int i = 0; i < x->npops; i++) if (x->pops[i].id == id) return i;
    return -1;
}
static void ptr_event(x11 *x, xcb_window_t id, mm_ptr_kind k, int ex, int ey, uint32_t serial)
{
    int pi = pop_of(x, id);
    if (pi >= 0) {
        xpop *p = &x->pops[pi];
        if (k == MM_PTR_DOWN || k == MM_PTR_RDOWN) {
            int in = ex >= 0 && ey >= 0 && ex < p->w && ey < p->h;
            for (int j = 0; !in && j < x->npops; j++) {
                int rx = x->pops[pi].x + ex, ry = x->pops[pi].y + ey;
                in = rx >= x->pops[j].x && ry >= x->pops[j].y && rx < x->pops[j].x + x->pops[j].w && ry < x->pops[j].y + x->pops[j].h;
            }
            if (!in) {
                mm_ws_popup_callbacks cb = x->pcb;
                xb_popup_close(&x->base, 0);
                if (cb.dismissed) cb.dismissed(cb.user, &x->base);
                return;
            }
        }
        if (x->pcb.pointer) x->pcb.pointer(x->pcb.user, &x->base, pi, k, ex, ey);
        return;
    }
    xwin *w = win_of(x, id);
    if (w && x->base.cb.pointer) x->base.cb.pointer(x->base.cb.user, &x->base, w->idx, k, ex, ey, serial);
}
static void key_press(x11 *x, xcb_key_press_event_t *e)
{
    if (!x->base.cb.key || x->npops) return;
    xwin *w = win_of(x, e->event);
    if (w && w->sub && w->parent >= 0) w = &x->win[w->parent];
    if (!w) return;
    unsigned mods = xb_modifiers(&x->base);
    uint32_t raw = e->detail >= 8 ? e->detail - 8u : 0, key = raw;
    int ch = 0;
    if (x->xks) {
        xkb_state_update_mask(x->xks, e->state & 0xff, 0, 0, 0, 0, (e->state >> 13) & 3);
        xkb_keysym_t sym = xkb_state_key_get_one_sym(x->xks, e->detail);
        static const struct { xkb_keysym_t s; uint32_t k; } t[] = {
            { XKB_KEY_Escape, KEY_ESC }, { XKB_KEY_Return, KEY_ENTER }, { XKB_KEY_KP_Enter, KEY_KPENTER },
            { XKB_KEY_BackSpace, KEY_BACKSPACE }, { XKB_KEY_Tab, KEY_TAB }, { XKB_KEY_ISO_Left_Tab, KEY_TAB },
            { XKB_KEY_Delete, KEY_DELETE }, { XKB_KEY_Home, KEY_HOME }, { XKB_KEY_End, KEY_END },
            { XKB_KEY_Up, KEY_UP }, { XKB_KEY_Down, KEY_DOWN }, { XKB_KEY_Left, KEY_LEFT }, { XKB_KEY_Right, KEY_RIGHT },
            { XKB_KEY_Page_Up, KEY_PAGEUP }, { XKB_KEY_Page_Down, KEY_PAGEDOWN }, { XKB_KEY_space, KEY_SPACE },
            { XKB_KEY_F1, KEY_F1 }, { XKB_KEY_F2, KEY_F2 }, { XKB_KEY_F5, KEY_F5 },
            { XKB_KEY_Shift_L, KEY_LEFTSHIFT }, { XKB_KEY_Shift_R, KEY_RIGHTSHIFT },
            { XKB_KEY_Control_L, KEY_LEFTCTRL }, { XKB_KEY_Control_R, KEY_RIGHTCTRL } };
        int found = 0;
        for (size_t i = 0; i < sizeof t / sizeof t[0] && !found; i++) if (t[i].s == sym) { key = t[i].k; found = 1; }
        if (!found) {
            xkb_keysym_t s = sym >= XKB_KEY_a && sym <= XKB_KEY_z ? sym - 32 : sym;
            static const uint32_t letter[26] = { KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
                                                 KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z };
            if (s >= XKB_KEY_A && s <= XKB_KEY_Z) key = letter[s - XKB_KEY_A];
            else if (raw == KEY_ESC || raw == KEY_ENTER || raw == KEY_BACKSPACE || raw == KEY_TAB) key = KEY_RESERVED;
        }
        if (!(mods & MM_MOD_CTRL)) {
            uint32_t u = xkb_state_key_get_utf32(x->xks, e->detail);
            ch = u >= 32 && u != 127 && u < 0x110000 ? (int)u : 0;
        }
    }
    x->base.cb.key(x->base.cb.user, &x->base, w->idx, key, mods, ch);
}
static void keymap_load(x11 *x)
{
    if (!x->xkb || x->kbd_dev < 0) return;
    struct xkb_keymap *km = xkb_x11_keymap_new_from_device(x->xkb, x->c, x->kbd_dev, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!km) return;
    struct xkb_state *st = xkb_x11_state_new_from_device(km, x->c, x->kbd_dev);
    if (!st) { xkb_keymap_unref(km); return; }
    if (x->xks) xkb_state_unref(x->xks);
    if (x->xkm) xkb_keymap_unref(x->xkm);
    x->xkm = km; x->xks = st;
}
static void backlog_push(x11 *x, xcb_generic_event_t *e)
{
    if (x->nbacklog == x->capbacklog) {
        x->capbacklog = x->capbacklog ? x->capbacklog * 2 : 16;
        x->backlog = realloc(x->backlog, sizeof *x->backlog * (size_t)x->capbacklog);
    }
    x->backlog[x->nbacklog++] = e;
}
static xcb_generic_event_t *wait_event(x11 *x, uint8_t type, int ms)
{
    long long end = now_us() + (long long)ms * 1000;
    xcb_flush(x->c);
    for (;;) {
        xcb_generic_event_t *e;
        while ((e = xcb_poll_for_event(x->c))) {
            if ((e->response_type & 0x7f) == type) {
                if (type == XCB_SELECTION_NOTIFY && ((xcb_selection_notify_event_t *)e)->requestor == x->hidden) return e;
                if (type == XCB_PROPERTY_NOTIFY && ((xcb_property_notify_event_t *)e)->window == x->hidden &&
                    ((xcb_property_notify_event_t *)e)->state == XCB_PROPERTY_NEW_VALUE) return e;
            }
            backlog_push(x, e);
        }
        long long left = end - now_us();
        if (left <= 0 || xcb_connection_has_error(x->c)) return NULL;
        struct pollfd p = { xcb_get_file_descriptor(x->c), POLLIN, 0 };
        poll(&p, 1, (int)(left / 1000) + 1);
    }
}
static xcb_get_property_reply_t *get_prop(x11 *x, xcb_atom_t prop, int del)
{
    return xcb_get_property_reply(x->c, xcb_get_property(x->c, (uint8_t)del, x->hidden, prop, XCB_GET_PROPERTY_TYPE_ANY, 0, 0x7fffffff), NULL);
}
static char *atom_name(x11 *x, xcb_atom_t a)
{
    xcb_get_atom_name_reply_t *r = xcb_get_atom_name_reply(x->c, xcb_get_atom_name(x->c, a), NULL);
    if (!r) return NULL;
    int n = xcb_get_atom_name_name_length(r);
    char *s = malloc((size_t)n + 1);
    memcpy(s, xcb_get_atom_name_name(r), (size_t)n); s[n] = 0;
    free(r);
    return s;
}
static int xb_clip_set(mm_ws *ws, const char *mime, const void *data, size_t n)
{
    x11 *x = (x11 *)ws;
    free(x->clip);
    x->clip = malloc(n ? n : 1); memcpy(x->clip, data, n); x->clipn = n;
    snprintf(x->clip_mime, sizeof x->clip_mime, "%s", mime);
    xcb_set_selection_owner(x->c, x->hidden, atoms[A_CLIPBOARD], x->last_time);
    x->clip_own = 1;
    xcb_flush(x->c);
    return 0;
}
static int xb_clip_get(mm_ws *ws, const char *const *mimes, unsigned char **data, size_t *n, char *got, size_t gn)
{
    x11 *x = (x11 *)ws;
    *data = NULL; *n = 0;
    if (x->clip_own) {
        for (int i = 0; mimes[i]; i++)
            if (!strcmp(mimes[i], x->clip_mime)) {
                *data = malloc(x->clipn ? x->clipn : 1); memcpy(*data, x->clip, x->clipn); *n = x->clipn;
                snprintf(got, gn, "%s", x->clip_mime);
                return 0;
            }
        return -1;
    }
    xcb_convert_selection(x->c, x->hidden, atoms[A_CLIPBOARD], atoms[A_TARGETS], atoms[A_MMJB_SEL], x->last_time);
    xcb_generic_event_t *e = wait_event(x, XCB_SELECTION_NOTIFY, 1000);
    if (!e) return -1;
    int ok = ((xcb_selection_notify_event_t *)e)->property != XCB_NONE;
    free(e);
    if (!ok) return -1;
    xcb_get_property_reply_t *r = get_prop(x, atoms[A_MMJB_SEL], 1);
    if (!r) return -1;
    xcb_atom_t *t = xcb_get_property_value(r), use = XCB_NONE;
    int nt = r->format == 32 ? xcb_get_property_value_length(r) / 4 : 0;
    const char *usename = NULL;
    for (int i = 0; mimes[i] && use == XCB_NONE; i++)
        for (int k = 0; k < nt; k++) {
            char *nm = atom_name(x, t[k]);
            int m = nm && !strcmp(nm, mimes[i]);
            free(nm);
            if (m) { use = t[k]; usename = mimes[i]; break; }
        }
    free(r);
    if (use == XCB_NONE) return -1;
    xcb_convert_selection(x->c, x->hidden, atoms[A_CLIPBOARD], use, atoms[A_MMJB_SEL], x->last_time);
    if (!(e = wait_event(x, XCB_SELECTION_NOTIFY, 3000))) return -1;
    ok = ((xcb_selection_notify_event_t *)e)->property != XCB_NONE;
    free(e);
    if (!ok || !(r = get_prop(x, atoms[A_MMJB_SEL], 1))) return -1;
    unsigned char *b = NULL; size_t k = 0;
    if (r->type == atoms[A_INCR]) {
        free(r);
        for (;;) {
            if (!(e = wait_event(x, XCB_PROPERTY_NOTIFY, 3000))) { free(b); return -1; }
            free(e);
            if (!(r = get_prop(x, atoms[A_MMJB_SEL], 1))) { free(b); return -1; }
            int len = xcb_get_property_value_length(r);
            if (len <= 0) { free(r); break; }
            b = realloc(b, k + (size_t)len);
            memcpy(b + k, xcb_get_property_value(r), (size_t)len); k += (size_t)len;
            free(r);
        }
    } else {
        int len = xcb_get_property_value_length(r);
        if (len > 0) { b = malloc((size_t)len); memcpy(b, xcb_get_property_value(r), (size_t)len); k = (size_t)len; }
        free(r);
    }
    if (!k) { free(b); return -1; }
    *data = b; *n = k;
    snprintf(got, gn, "%s", usename);
    return 0;
}
static void selection_request(x11 *x, xcb_selection_request_event_t *e)
{
    xcb_selection_notify_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.response_type = XCB_SELECTION_NOTIFY;
    ev.time = e->time; ev.requestor = e->requestor; ev.selection = e->selection; ev.target = e->target; ev.property = XCB_NONE;
    xcb_atom_t prop = e->property != XCB_NONE ? e->property : e->target;
    if (x->clip_own && e->selection == atoms[A_CLIPBOARD]) {
        xcb_atom_t mine = atom(x, x->clip_mime);
        if (e->target == atoms[A_TARGETS]) {
            xcb_atom_t list[2] = { atoms[A_TARGETS], mine };
            xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, e->requestor, prop, XCB_ATOM_ATOM, 32, 2, list);
            ev.property = prop;
        } else if (e->target == mine) {
            size_t max = (size_t)xcb_get_maximum_request_length(x->c) * 4 - 256;
            if (x->clipn > max && !x->incr.on) {
                uint32_t sz = (uint32_t)x->clipn;
                uint32_t m = XCB_EVENT_MASK_PROPERTY_CHANGE;
                xcb_change_window_attributes(x->c, e->requestor, XCB_CW_EVENT_MASK, &m);
                xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, e->requestor, prop, atoms[A_INCR], 32, 1, &sz);
                x->incr.req = e->requestor; x->incr.prop = prop; x->incr.type = mine; x->incr.off = 0; x->incr.on = 1;
                ev.property = prop;
            } else if (x->clipn <= max) {
                xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, e->requestor, prop, mine, 8, (uint32_t)x->clipn, x->clip);
                ev.property = prop;
            }
        }
    }
    xcb_send_event(x->c, 0, e->requestor, XCB_EVENT_MASK_NO_EVENT, (const char *)&ev);
}
static void incr_next(x11 *x)
{
    size_t part = x->clipn - x->incr.off < 65536 ? x->clipn - x->incr.off : 65536;
    xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, x->incr.req, x->incr.prop, x->incr.type, 8, (uint32_t)part, x->clip + x->incr.off);
    x->incr.off += part;
    if (!part) {
        uint32_t m = XCB_EVENT_MASK_NO_EVENT;
        xcb_change_window_attributes(x->c, x->incr.req, XCB_CW_EVENT_MASK, &m);
        x->incr.on = 0;
    }
}
static void drag_start(x11 *x, xwin *w, int px, int py)
{
    int ox = w->w / 2 < 40 ? w->w / 2 : 40, oy = w->h / 2 < 12 ? w->h / 2 : 12;
    x->drag.on = 1; x->drag.win = w->idx; x->drag.px = px; x->drag.py = py;
    x->drag.wx = px - ox; x->drag.wy = py - oy;
    uint32_t pos[2] = { (uint32_t)x->drag.wx, (uint32_t)x->drag.wy };
    xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
    free(xcb_grab_pointer_reply(x->c, xcb_grab_pointer(x->c, 0, w->id, XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION,
                                XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE, XCB_CURRENT_TIME), NULL));
}
static int drag_event(x11 *x, uint8_t type, xcb_generic_event_t *ev)
{
    if (!x->drag.on) return 0;
    xwin *w = &x->win[x->drag.win];
    if (type == XCB_MOTION_NOTIFY) {
        xcb_motion_notify_event_t *e = (void *)ev;
        if (w->open) {
            uint32_t pos[2] = { (uint32_t)(x->drag.wx + e->root_x - x->drag.px), (uint32_t)(x->drag.wy + e->root_y - x->drag.py) };
            xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
        }
        return 1;
    }
    if (type == XCB_BUTTON_RELEASE && ((xcb_button_release_event_t *)ev)->detail == 1) {
        x->drag.on = 0;
        xcb_ungrab_pointer(x->c, XCB_CURRENT_TIME);
        return 1;
    }
    return type == XCB_BUTTON_PRESS;
}
static void configure_cb(xwin *w, int cw, int ch, int act)
{
    x11 *x = w->x;
    if (x->base.cb.configure) x->base.cb.configure(x->base.cb.user, &x->base, w->idx, cw, ch, act);
}
static void xb_vis_close(mm_ws *ws);
static void vis_show(x11 *x);
static void vis_frame_done(x11 *x)
{
    struct xvis *v = x->vis;
    if (!x->win[v->parent].mapped) { v->held = 1; return; }
    v->frame = 0;
    if (v->done) v->done(x->base.cb.user, &x->base);
}
static void render_init(x11 *x)
{
    const xcb_query_extension_reply_t *ext = xcb_get_extension_data(x->c, &xcb_render_id);
    if (!ext || !ext->present) return;
    xcb_render_query_version_reply_t *v = xcb_render_query_version_reply(x->c, xcb_render_query_version(x->c, 0, 11), NULL);
    int ok = v && (v->major_version > 0 || v->minor_version >= 10);
    free(v);
    if (!ok) return;
    xcb_render_query_pict_formats_reply_t *r = xcb_render_query_pict_formats_reply(x->c, xcb_render_query_pict_formats(x->c), NULL);
    if (!r) return;
    for (xcb_render_pictscreen_iterator_t si = xcb_render_query_pict_formats_screens_iterator(r); si.rem && !x->rfmt; xcb_render_pictscreen_next(&si))
        for (xcb_render_pictdepth_iterator_t di = xcb_render_pictscreen_depths_iterator(si.data); di.rem && !x->rfmt; xcb_render_pictdepth_next(&di))
            for (xcb_render_pictvisual_iterator_t vi = xcb_render_pictdepth_visuals_iterator(di.data); vi.rem; xcb_render_pictvisual_next(&vi))
                if (vi.data->visual == x->scr->root_visual) { x->rfmt = vi.data->format; break; }
    free(r);
}
static void handle(x11 *x, xcb_generic_event_t *ev)
{
    uint8_t type = ev->response_type & 0x7f;
    if (x->shm && type == x->shm_event + XCB_SHM_COMPLETION) {
        xcb_shm_completion_event_t *e = (void *)ev;
        if (x->vis) for (int i = 0; i < 2; i++) if (x->vis->b[i].seg && x->vis->b[i].seg == e->shmseg) { x->vis->b[i].busy = 0; return; }
        for (int i = 0; i < MM_WS_MAX_WIN; i++) {
            xwin *w = &x->win[i];
            if (w->open && w->pic.seg == e->shmseg) {
                w->pic.busy = 0;
                if (w->dirty && !w->frame) win_draw(w);
                return;
            }
        }
        for (int i = 0; i < x->npops; i++) if (x->pops[i].pic.seg == e->shmseg) x->pops[i].pic.busy = 0;
        return;
    }
    if ((type == XCB_MOTION_NOTIFY || type == XCB_BUTTON_PRESS || type == XCB_BUTTON_RELEASE) && drag_event(x, type, ev)) return;
    switch (type) {
    case XCB_GE_GENERIC: {
        xcb_ge_generic_event_t *g = (void *)ev;
        if (x->present_op && g->extension == x->present_op && g->event_type == XCB_PRESENT_EVENT_COMPLETE_NOTIFY) {
            xcb_window_t cw = ((xcb_present_complete_notify_event_t *)ev)->window;
            if (x->vis && cw == x->vis->id) { vis_frame_done(x); break; }
            xwin *w = win_of(x, cw);
            if (w) w->frame = 0;
        }
        break;
    }
    case XCB_EXPOSE: {
        xcb_expose_event_t *e = (void *)ev;
        if (x->vis && e->window == x->vis->id) { if (x->vis->shown) vis_show(x); break; }
        xwin *w = win_of(x, e->window);
        if (w) {
            if (w->have_pic && !w->pic.busy && w->pic.w == w->w && w->pic.h == w->h) pic_put(x, &w->pic, w->id, e->x, e->y, e->width, e->height);
            else w->dirty = 1;
        }
        int pi = pop_of(x, e->window);
        if (pi >= 0) pic_put(x, &x->pops[pi].pic, x->pops[pi].id, e->x, e->y, e->width, e->height);
        break;
    }
    case XCB_REPARENT_NOTIFY: {
        xcb_reparent_notify_event_t *e = (void *)ev;
        xwin *w = win_of(x, e->window);
        if (w && !w->sub && e->event == e->window) w->framed = e->parent != x->root;
        break;
    }
    case XCB_MAP_NOTIFY: {
        xwin *w = win_of(x, ((xcb_map_notify_event_t *)ev)->window);
        if (!w) break;
        w->mapped = 1;
        if (w->raise_on_map) {
            w->raise_on_map = 0;
            if (x->can_restack) client_msg(x, w->id, atoms[A_NET_RESTACK_WINDOW], 2, XCB_NONE, XCB_STACK_MODE_ABOVE, 0, 0);
            else { uint32_t v = XCB_STACK_MODE_ABOVE; xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_STACK_MODE, &v); }
        }
        if (x->vis && x->vis->held && x->vis->parent == w->idx) { x->vis->held = 0; vis_frame_done(x); }
        w->dirty = 1;
        if (w->move_pending) {
            w->move_pending = 0;
            xcb_query_pointer_reply_t *q = xcb_query_pointer_reply(x->c, xcb_query_pointer(x->c, x->root), NULL);
            if (q && (q->mask & XCB_BUTTON_MASK_1)) drag_start(x, w, q->root_x, q->root_y);
            free(q);
        }
        break;
    }
    case XCB_UNMAP_NOTIFY: {
        xwin *w = win_of(x, ((xcb_unmap_notify_event_t *)ev)->window);
        if (w) { w->mapped = 0; w->frame = 0; }
        break;
    }
    case XCB_CONFIGURE_NOTIFY: {
        xcb_configure_notify_event_t *e = (void *)ev;
        xwin *w = win_of(x, e->window);
        if (!w || w->sub || e->event != e->window) break;
        int had = 1;
        if (had) {
            int rx = e->x, ry = e->y;
            if ((e->response_type & 0x80) || !w->framed) {
                int k = w->nreq - 1;
                while (k >= 0 && (w->reqx[k] != rx || w->reqy[k] != ry)) k--;
                if (k >= 0) {
                    if (k == w->nreq - 1) w->nreq = 0;
                    else { memmove(w->reqx, w->reqx + k + 1, sizeof w->reqx[0] * (size_t)(w->nreq - k - 1)); memmove(w->reqy, w->reqy + k + 1, sizeof w->reqy[0] * (size_t)(w->nreq - k - 1)); w->nreq -= k + 1; }
                    break;
                }
                w->nreq = 0;
                if (rx != w->rx || ry != w->ry) {
                    w->rx = rx; w->ry = ry;
                    for (int i = 0; i < MM_WS_MAX_WIN; i++)
                        if (x->win[i].open && x->win[i].sub && x->win[i].parent == w->idx) panel_place(x, &x->win[i]);
                    if (w->mapped && x->base.cb.moved) x->base.cb.moved(x->base.cb.user, &x->base, w->idx, rx, ry);
                }
            }
        }
        int cw = e->width, ch = e->height;
        if (w->resizable && (cw != w->w || ch != w->h)) {
            if (cw < w->minw) cw = w->minw;
            if (ch < w->minh) ch = w->minh;
            if (w->maxw > 0 && cw > w->maxw) cw = w->maxw;
            if (w->maxh > 0 && ch > w->maxh) ch = w->maxh;
            configure_cb(w, cw, ch, w->activated);
        }
        break;
    }
    case XCB_FOCUS_IN: case XCB_FOCUS_OUT: {
        xcb_focus_in_event_t *e = (void *)ev;
        xwin *w = win_of(x, e->event);
        if (!w || e->detail == XCB_NOTIFY_DETAIL_POINTER || e->detail == XCB_NOTIFY_DETAIL_INFERIOR) break;
        if (e->mode == XCB_NOTIFY_MODE_GRAB || e->mode == XCB_NOTIFY_MODE_UNGRAB) break;
        int act = type == XCB_FOCUS_IN;
        if (act != w->activated) { w->activated = act; configure_cb(w, 0, 0, act); }
        break;
    }
    case XCB_CLIENT_MESSAGE: {
        xcb_client_message_event_t *e = (void *)ev;
        xwin *w = win_of(x, e->window);
        if (w && e->type == atoms[A_WM_PROTOCOLS] && e->data.data32[0] == atoms[A_WM_DELETE_WINDOW]) {
            if (x->base.cb.close) x->base.cb.close(x->base.cb.user, &x->base, w->idx);
            else if (w->idx == 0) x->base.running = 0;
        }
        break;
    }
    case XCB_ENTER_NOTIFY: {
        xcb_enter_notify_event_t *e = (void *)ev;
        if (e->mode != XCB_NOTIFY_MODE_NORMAL) break;
        x->ptr_win = e->event; x->px = e->event_x; x->py = e->event_y; x->root_x = e->root_x; x->root_y = e->root_y;
        x->state = e->state; x->last_time = e->time;
        x->cursor = MM_CURSOR_ARROW;
        x->entering = 1;
        ptr_event(x, e->event, MM_PTR_MOTION, e->event_x, e->event_y, e->time);
        x->entering = 0;
        apply_cursor(x);
        break;
    }
    case XCB_LEAVE_NOTIFY: {
        xcb_leave_notify_event_t *e = (void *)ev;
        if (e->mode != XCB_NOTIFY_MODE_NORMAL) break;
        ptr_event(x, e->event, MM_PTR_LEAVE, e->event_x, e->event_y, e->time);
        if (x->ptr_win == e->event) x->ptr_win = XCB_NONE;
        break;
    }
    case XCB_MOTION_NOTIFY: {
        xcb_motion_notify_event_t *e = (void *)ev;
        x->px = e->event_x; x->py = e->event_y; x->root_x = e->root_x; x->root_y = e->root_y; x->state = e->state;
        ptr_event(x, e->event, MM_PTR_MOTION, e->event_x, e->event_y, 0);
        break;
    }
    case XCB_BUTTON_PRESS: case XCB_BUTTON_RELEASE: {
        xcb_button_press_event_t *e = (void *)ev;
        int down = type == XCB_BUTTON_PRESS;
        x->px = e->event_x; x->py = e->event_y; x->root_x = e->root_x; x->root_y = e->root_y; x->state = e->state; x->last_time = e->time;
        if (e->detail == 4 || e->detail == 5) {
            if (!down) break;
            x->wheel = e->detail == 5 ? 1 : -1;
            ptr_event(x, e->event, MM_PTR_WHEEL, e->event_x, e->event_y, 0);
            x->wheel = 0;
        } else if (e->detail == 3) { if (down) ptr_event(x, e->event, MM_PTR_RDOWN, e->event_x, e->event_y, e->time); }
        else if (e->detail == 1) ptr_event(x, e->event, down ? MM_PTR_DOWN : MM_PTR_UP, e->event_x, e->event_y, e->time);
        break;
    }
    case XCB_KEY_PRESS: {
        xcb_key_press_event_t *e = (void *)ev;
        x->state = e->state; x->last_time = e->time;
        key_press(x, e);
        break;
    }
    case XCB_MAPPING_NOTIFY: keymap_load(x); break;
    case XCB_SELECTION_REQUEST: selection_request(x, (void *)ev); break;
    case XCB_SELECTION_CLEAR: x->clip_own = 0; break;
    case XCB_PROPERTY_NOTIFY: {
        xcb_property_notify_event_t *e = (void *)ev;
        if (x->incr.on && e->window == x->incr.req && e->atom == x->incr.prop && e->state == XCB_PROPERTY_DELETE) incr_next(x);
        break;
    }
    default: break;
    }
}
static int xb_loop_prepare(mm_ws *ws)
{
    x11 *x = (x11 *)ws;
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (x->win[i].open && x->win[i].map_later) { x->win[i].map_later = 0; xcb_map_window(x->c, x->win[i].id); }
    for (int pass = 0; pass < 3; pass++) {
        xcb_generic_event_t *e;
        while (x->nbacklog) {
            e = x->backlog[0];
            memmove(x->backlog, x->backlog + 1, sizeof *x->backlog * (size_t)--x->nbacklog);
            handle(x, e); free(e);
        }
        while ((e = xcb_poll_for_queued_event(x->c))) { handle(x, e); free(e); }
        for (int i = 0; i < MM_WS_MAX_WIN; i++)
            if (x->win[i].open && x->win[i].dirty) win_draw(&x->win[i]);
        xcb_flush(x->c);
        if (!x->nbacklog) break;
    }
    if (x->nbacklog) x->base.ready_now = 1;
    if (x->frame_at) x->base.wake_us = x->frame_at;
    return xcb_get_file_descriptor(x->c);
}
static int xb_loop_dispatch(mm_ws *ws, int readable)
{
    (void)readable;
    x11 *x = (x11 *)ws;
    if (x->frame_at && now_us() >= x->frame_at) {
        x->frame_at = 0;
        for (int i = 0; i < MM_WS_MAX_WIN; i++) x->win[i].frame = 0;
        if (x->vis && x->vis->frame) vis_frame_done(x);
    }
    xcb_generic_event_t *e;
    while ((e = xcb_poll_for_event(x->c))) { handle(x, e); free(e); }
    return xcb_connection_has_error(x->c) ? -1 : 0;
}
static int xb_positions(mm_ws *ws) { (void)ws; return 1; }
static int xb_win_rect(mm_ws *ws, int idx, mm_rect *r)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN || !x->win[idx].open) return 0;
    xwin *w = &x->win[idx];
    if (w->sub) { xwin *p = &x->win[w->parent]; *r = (mm_rect){ p->rx + w->sx, p->ry + w->sy, w->w, w->h }; }
    else *r = (mm_rect){ w->rx, w->ry, w->w, w->h };
    return 1;
}
static void xb_win_place(mm_ws *ws, int idx, int px, int py)
{
    x11 *x = (x11 *)ws;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return;
    xwin *w = &x->win[idx];
    if (!w->open) { x->pend[idx].on = 1; x->pend[idx].x = px; x->pend[idx].y = py; return; }
    if (w->sub) return;
    if (w->rx == px && w->ry == py && w->placed) return;
    w->rx = px; w->ry = py;
    if (w->nreq == 16) { memmove(w->reqx, w->reqx + 1, sizeof w->reqx[0] * 15); memmove(w->reqy, w->reqy + 1, sizeof w->reqy[0] * 15); w->nreq = 15; }
    w->reqx[w->nreq] = px; w->reqy[w->nreq] = py; w->nreq++;
    if (!w->placed) { w->placed = 1; set_size_hints(w); }
    uint32_t pos[2] = { (uint32_t)px, (uint32_t)py };
    xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (x->win[i].open && x->win[i].sub && x->win[i].parent == idx) panel_place(x, &x->win[i]);
}
static int xb_pointer_root(mm_ws *ws, int *px, int *py) { x11 *x = (x11 *)ws; *px = x->root_x; *py = x->root_y; return 1; }
static int xb_work_area(mm_ws *ws, int px, int py, mm_rect *r)
{
    (void)px; (void)py;
    x11 *x = (x11 *)ws;
    *r = (mm_rect){ 0, 0, x->scr->width_in_pixels, x->scr->height_in_pixels };
    xcb_get_property_reply_t *p = xcb_get_property_reply(x->c, xcb_get_property(x->c, 0, x->root, atoms[A_NET_WORKAREA], XCB_ATOM_CARDINAL, 0, 4), NULL);
    if (p && xcb_get_property_value_length(p) >= 16) {
        uint32_t *v = xcb_get_property_value(p);
        if (v[2] && v[3]) *r = (mm_rect){ (int)v[0], (int)v[1], (int)v[2], (int)v[3] };
    }
    free(p);
    return 1;
}
static void xb_restack(mm_ws *ws, const int *wins, int n)
{
    x11 *x = (x11 *)ws;
    xcb_window_t below = XCB_NONE;
    for (int i = 0; i < n; i++) {
        if (wins[i] < 0 || wins[i] >= MM_WS_MAX_WIN) continue;
        xwin *w = &x->win[wins[i]];
        if (!w->open || !w->mapped || w->sub) continue;
        if (x->can_restack) client_msg(x, w->id, atoms[A_NET_RESTACK_WINDOW], 2, below, below ? XCB_STACK_MODE_ABOVE : XCB_STACK_MODE_ABOVE, 0, 0);
        else if (below) {
            uint32_t v[2] = { below, XCB_STACK_MODE_ABOVE };
            xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, v);
        } else {
            uint32_t v = XCB_STACK_MODE_ABOVE;
            xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_STACK_MODE, &v);
        }
        below = w->id;
    }
    if (!below) return;
    for (int i = 0; i < MM_WS_MAX_WIN; i++) {
        xwin *w = &x->win[i];
        int listed = 0;
        for (int k = 0; k < n && !listed; k++) listed = wins[k] == i;
        if (listed || !w->open || !w->mapped || w->sub || i == 0 || i == MM_WS_SPLASH_WIN) continue;
        if (x->can_restack) client_msg(x, w->id, atoms[A_NET_RESTACK_WINDOW], 2, below, XCB_STACK_MODE_ABOVE, 0, 0);
        else { uint32_t v[2] = { below, XCB_STACK_MODE_ABOVE }; xcb_configure_window(x->c, w->id, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, v); }
        below = w->id;
    }
}
static void xb_set_owned(mm_ws *ws, int idx, int on)
{
    x11 *x = (x11 *)ws;
    if (idx <= 0 || idx >= MM_WS_MAX_WIN || x->owned[idx] == !!on) return;
    x->owned[idx] = !!on;
    xwin *w = &x->win[idx];
    if (!w->open || w->sub) return;
    if (on && x->win[0].open) xcb_change_property(x->c, XCB_PROP_MODE_REPLACE, w->id, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, &x->win[0].id);
    else if (!on) xcb_delete_property(x->c, w->id, XCB_ATOM_WM_TRANSIENT_FOR);
    client_msg(x, w->id, atoms[A_NET_WM_STATE], on ? 1 : 0, atoms[A_NET_WM_STATE_SKIP_TASKBAR], atoms[A_NET_WM_STATE_SKIP_PAGER], 1, 0);
}
static int xb_vis_supported(mm_ws *ws) { x11 *x = (x11 *)ws; return x->rfmt && x->scr->root_depth == 24; }
static int xb_vis_open(mm_ws *ws, int parent, void (*done)(void *user, mm_ws *ws))
{
    x11 *x = (x11 *)ws;
    if (!xb_vis_supported(ws) || parent < 0 || parent >= MM_WS_MAX_WIN || !x->win[parent].open || x->win[parent].sub) return -1;
    if (x->vis && x->vis->parent == parent) { x->vis->done = done; return 0; }
    xb_vis_close(ws);
    struct xvis *v = calloc(1, sizeof *v);
    if (!v) return -1;
    v->parent = parent; v->done = done;
    v->id = xcb_generate_id(x->c);
    uint32_t val[2] = { XCB_BACK_PIXMAP_NONE, XCB_EVENT_MASK_EXPOSURE };
    xcb_create_window(x->c, XCB_COPY_FROM_PARENT, v->id, x->win[parent].id, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      x->scr->root_visual, XCB_CW_BACK_PIXMAP | XCB_CW_EVENT_MASK, val);
    if (x->shape_input) xcb_shape_rectangles(x->c, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, v->id, 0, 0, 0, NULL);
    if (x->present_op) xcb_present_select_input(x->c, xcb_generate_id(x->c), v->id, XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
    v->dst = xcb_generate_id(x->c);
    xcb_render_create_picture(x->c, v->dst, v->id, x->rfmt, 0, NULL);
    x->vis = v;
    return 1;
}
static void xb_vis_close(mm_ws *ws)
{
    x11 *x = (x11 *)ws;
    struct xvis *v = x->vis;
    if (!v) return;
    if (v->src) xcb_render_free_picture(x->c, v->src);
    if (v->pm) xcb_free_pixmap(x->c, v->pm);
    xcb_render_free_picture(x->c, v->dst);
    xcb_destroy_window(x->c, v->id);
    for (int i = 0; i < 2; i++) pic_free(x, &v->b[i]);
    free(v);
    x->vis = NULL;
    xcb_flush(x->c);
}
static void xb_vis_place(mm_ws *ws, int px, int py, int w, int h)
{
    x11 *x = (x11 *)ws;
    struct xvis *v = x->vis;
    if (!v || w <= 0 || h <= 0) return;
    uint32_t g[4] = { (uint32_t)px, (uint32_t)py, (uint32_t)w, (uint32_t)h };
    xcb_configure_window(x->c, v->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, g);
    if (!v->dw) xcb_map_window(x->c, v->id);
    v->dx = px; v->dy = py; v->dw = w; v->dh = h;
}
static int xb_vis_ready(mm_ws *ws) { x11 *x = (x11 *)ws; return x->vis && !x->vis->frame && x->vis->dw > 0; }
static uint32_t *xb_vis_buffer(mm_ws *ws, int w, int h)
{
    x11 *x = (x11 *)ws;
    struct xvis *v = x->vis;
    if (!v || w <= 0 || h <= 0 || w > 32767 || h > 32767) return NULL;
    xpic *f = NULL;
    for (int i = 0; i < 2 && !f; i++) if (!v->b[i].busy && v->b[i].px && v->b[i].w == w && v->b[i].h == h) f = &v->b[i];
    for (int i = 0; i < 2 && !f; i++) if (!v->b[i].busy) { f = &v->b[i]; if (pic_alloc(x, f, w, h)) { f = NULL; break; } }
    v->cur = f;
    return f ? f->px : NULL;
}
static void vis_show(x11 *x)
{
    struct xvis *v = x->vis;
    if (!v->src || v->dw <= 0) return;
    xcb_render_transform_t t = { 0 };
    t.matrix11 = (xcb_render_fixed_t)(((int64_t)v->pmw << 16) / v->dw);
    t.matrix22 = (xcb_render_fixed_t)(((int64_t)v->pmh << 16) / v->dh);
    t.matrix33 = 1 << 16;
    xcb_render_set_picture_transform(x->c, v->src, t);
    int same = v->pmw == v->dw && v->pmh == v->dh;
    const char *flt = same ? "nearest" : "bilinear";
    xcb_render_set_picture_filter(x->c, v->src, (uint16_t)strlen(flt), flt, 0, NULL);
    xcb_render_composite(x->c, XCB_RENDER_PICT_OP_SRC, v->src, XCB_NONE, v->dst, 0, 0, 0, 0, 0, 0, (uint16_t)v->dw, (uint16_t)v->dh);
}
static int xb_vis_commit(mm_ws *ws)
{
    x11 *x = (x11 *)ws;
    struct xvis *v = x->vis;
    if (!v || !v->cur) return -1;
    xpic *f = v->cur;
    v->cur = NULL;
    if (v->pmw != f->w || v->pmh != f->h) {
        if (v->src) xcb_render_free_picture(x->c, v->src);
        if (v->pm) xcb_free_pixmap(x->c, v->pm);
        v->pm = xcb_generate_id(x->c);
        xcb_create_pixmap(x->c, x->scr->root_depth, v->pm, x->root, (uint16_t)f->w, (uint16_t)f->h);
        v->src = xcb_generate_id(x->c);
        uint32_t rep = XCB_RENDER_REPEAT_PAD;
        xcb_render_create_picture(x->c, v->src, v->pm, x->rfmt, XCB_RENDER_CP_REPEAT, &rep);
        v->pmw = f->w; v->pmh = f->h;
    }
    pic_put(x, f, v->pm, 0, 0, f->w, f->h);
    vis_show(x);
    v->shown = 1;
    v->frame = 1;
    if (x->present_op) xcb_present_notify_msc(x->c, v->id, ++x->present_serial, 0, 1, 0);
    else if (!x->frame_at) x->frame_at = now_us() + 16667;
    xcb_flush(x->c);
    return 0;
}
static void xb_destroy(mm_ws *ws)
{
    x11 *x = (x11 *)ws;
    if (!x) return;
    xb_popup_close(ws, 0);
    for (int i = MM_WS_MAX_WIN - 1; i >= 0; i--) xb_win_close(ws, i);
    for (int i = 0; i < x->nbacklog; i++) free(x->backlog[i]);
    free(x->backlog);
    free(x->clip);
    if (x->cctx) xcb_cursor_context_free(x->cctx);
    if (x->xks) xkb_state_unref(x->xks);
    if (x->xkm) xkb_keymap_unref(x->xkm);
    if (x->xkb) xkb_context_unref(x->xkb);
    if (x->c) xcb_disconnect(x->c);
    free(x);
}
static const mm_ws_ops x11_ops;
mm_ws *mm_ws_x11_open(int w, int h, const char *title, const char *app_id, mm_ws_callbacks cb)
{
    int sn = 0;
    xcb_connection_t *c = xcb_connect(NULL, &sn);
    if (!c || xcb_connection_has_error(c)) { if (c) xcb_disconnect(c); return NULL; }
    x11 *x = calloc(1, sizeof *x);
    x->base.ops = &x11_ops;
    x->base.cb = cb; x->app_id = app_id; x->c = c;
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(c));
    for (; it.rem && sn > 0; sn--) xcb_screen_next(&it);
    x->scr = it.data; x->root = x->scr->root;
    xcb_visualtype_t *vis = NULL;
    for (xcb_depth_iterator_t d = xcb_screen_allowed_depths_iterator(x->scr); d.rem; xcb_depth_next(&d))
        for (xcb_visualtype_iterator_t v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v))
            if (v.data->visual_id == x->scr->root_visual) vis = v.data;
    int bpp32 = 0;
    for (xcb_format_iterator_t f = xcb_setup_pixmap_formats_iterator(xcb_get_setup(c)); f.rem; xcb_format_next(&f))
        if (f.data->depth == x->scr->root_depth && f.data->bits_per_pixel == 32) bpp32 = 1;
    uint16_t one = 1;
    int order_ok = (xcb_get_setup(c)->image_byte_order == XCB_IMAGE_ORDER_LSB_FIRST) == (*(uint8_t *)&one == 1);
    if (!vis || x->scr->root_depth != 24 || vis->red_mask != 0xff0000 || vis->green_mask != 0xff00 || vis->blue_mask != 0xff || !bpp32 || !order_ok) {
        fprintf(stderr, "mfmb: X11: the display is not 24-bit TrueColor (0xRRGGBB, 32 bits per pixel); not supported\n");
        xb_destroy(&x->base);
        return NULL;
    }
    xcb_intern_atom_cookie_t ck[A_COUNT];
    for (int i = 0; i < A_COUNT; i++) ck[i] = xcb_intern_atom(c, 0, (uint16_t)strlen(atom_names[i]), atom_names[i]);
    for (int i = 0; i < A_COUNT; i++) {
        xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, ck[i], NULL);
        atoms[i] = r ? r->atom : XCB_ATOM_NONE;
        free(r);
    }
    const xcb_query_extension_reply_t *ext = xcb_get_extension_data(c, &xcb_shm_id);
    if (ext && ext->present) {
        xcb_shm_query_version_reply_t *v = xcb_shm_query_version_reply(c, xcb_shm_query_version(c), NULL);
        if (v && (v->major_version > 1 || (v->major_version == 1 && v->minor_version >= 2))) { x->shm = 1; x->shm_event = ext->first_event; }
        free(v);
    }
    ext = xcb_get_extension_data(c, &xcb_present_id);
    if (ext && ext->present) {
        xcb_present_query_version_reply_t *v = xcb_present_query_version_reply(c, xcb_present_query_version(c, 1, 0), NULL);
        if (v) x->present_op = ext->major_opcode;
        free(v);
    }
    ext = xcb_get_extension_data(c, &xcb_shape_id);
    if (!ext || !ext->present) fprintf(stderr, "mfmb: X11: no SHAPE extension: skins show as rectangles\n");
    else {
        xcb_shape_query_version_reply_t *v = xcb_shape_query_version_reply(c, xcb_shape_query_version(c), NULL);
        if (v && (v->major_version > 1 || v->minor_version >= 1)) x->shape_input = 1;
        free(v);
    }
    render_init(x);
    xcb_get_property_reply_t *sp = xcb_get_property_reply(c, xcb_get_property(c, 0, x->root, atoms[A_NET_SUPPORTED], XCB_ATOM_ATOM, 0, 4096), NULL);
    if (sp) {
        xcb_atom_t *a = xcb_get_property_value(sp);
        for (int i = 0; i < xcb_get_property_value_length(sp) / 4; i++) {
            if (a[i] == atoms[A_NET_WM_MOVERESIZE]) x->can_moveresize = 1;
            if (a[i] == atoms[A_NET_WM_STATE_ABOVE]) x->can_above = 1;
            if (a[i] == atoms[A_NET_RESTACK_WINDOW]) x->can_restack = 1;
        }
        free(sp);
    }
    x->gc = xcb_generate_id(c);
    uint32_t gv = 0;
    xcb_create_gc(c, x->gc, x->root, XCB_GC_GRAPHICS_EXPOSURES, &gv);
    x->hidden = xcb_generate_id(c);
    uint32_t hm = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(c, XCB_COPY_FROM_PARENT, x->hidden, x->root, -10, -10, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &hm);
    x->kbd_dev = -1;
    if (xkb_x11_setup_xkb_extension(c, XKB_X11_MIN_MAJOR_XKB_VERSION, XKB_X11_MIN_MINOR_XKB_VERSION, XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS, NULL, NULL, NULL, NULL)) {
        x->xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        x->kbd_dev = xkb_x11_get_core_keyboard_device_id(c);
        keymap_load(x);
    }
    if (xcb_cursor_context_new(c, x->scr, &x->cctx) < 0) x->cctx = NULL;
    if (xb_win_open(&x->base, 0, w, h, title)) { xb_destroy(&x->base); return NULL; }
    xcb_flush(c);
    return &x->base;
}
static const mm_ws_ops x11_ops = {
    "x11",
#define OP(r,n,p,a) xb_ ##n,
#define OPV(r,n,p,a) xb_ ##n,
#include "ws_ops.def"
#undef OP
#undef OPV
};
