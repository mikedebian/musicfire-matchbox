#define _GNU_SOURCE
#include "ws_impl.h"
#include <wayland-client.h>
#include <wayland-cursor.h>
#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "cursor-shape-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#ifdef MMJB_LAYER_SHELL
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#endif
#include "relative-pointer-unstable-v1-client-protocol.h"
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>
#include <sys/mman.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct mm_win mm_win;
typedef struct mm_wl mm_wl;
typedef struct {
    mm_win *win;
    struct wl_buffer *buf;
    struct wl_shm_pool *pool;
    uint32_t *px;
    size_t size;
    int w, h, cw, ch, busy;
} mm_buf;
struct mm_win {
    mm_wl *wl;
    int idx, open;
    struct wl_surface *surf;
    struct xdg_surface *xsurf;
    struct xdg_toplevel *top;
    struct zxdg_toplevel_decoration_v1 *deco;
    mm_buf *bufs[2];
    mm_buf *last;
    int w, h, configured, dirty, again;
    struct wl_callback *frame;
    int resizable, minw, minh, maxw, maxh;
    int activated;
    uint32_t move_serial;
    struct wl_subsurface *sub;
    int parent;
    int want_ssd, csd;
    char title[160];
    struct zwlr_layer_surface_v1 *layer;
    int drag, drag_x, drag_y;
    struct wl_callback *drag_cb;
};
#define CSD_H 18
#define OP(r,n,p,a) static r wlb_ ##n p;
#define OPV(r,n,p,a) static r wlb_ ##n p;
#include "ws_ops.def"
#undef OP
#undef OPV
struct mm_wl_popup {
    struct wl_surface *surf;
    struct xdg_surface *xs;
    struct xdg_popup *pop;
    struct pbuf { struct wl_buffer *buf; uint32_t *px; size_t size; int busy; } b[2];
    int w, h, conf, dirty;
};
struct mm_wl {
    mm_ws base;
    struct zwlr_layer_shell_v1 *layer_shell;
    uint32_t layer_ver;
    struct wl_output *out;
    int out_w, out_h, out_scale;
    int above[MM_WS_MAX_WIN];
    int above_x[MM_WS_MAX_WIN], above_y[MM_WS_MAX_WIN], above_pos[MM_WS_MAX_WIN];
    int above_low;
    struct zwp_relative_pointer_manager_v1 *relman;
    struct zwp_relative_pointer_v1 *relp;
    double rel_fx, rel_fy;
    struct wl_display *dpy;
    struct wl_registry *reg;
    struct wl_compositor *comp;
    struct wl_subcompositor *subcomp;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_pointer *ptr;
    struct wl_keyboard *kbd;
    struct wl_surface *kfocus;
    uint32_t mods;
    int32_t rep_rate, rep_delay;
    uint32_t rep_key; int rep_on; long long rep_next;
    struct xkb_context *xkb; struct xkb_keymap *xkm; struct xkb_state *xks;
    struct xdg_wm_base *wm;
    struct zxdg_decoration_manager_v1 *decoman;
    int decoman_off;
    struct wp_cursor_shape_manager_v1 *cshape_mgr;
    struct wp_cursor_shape_device_v1 *cshape_dev;
    unsigned char shape_ok[6];
    int entering;
    struct wl_cursor_theme *ctheme;
    struct wl_surface *csurf;
    const char *app_id;
    mm_win win[MM_WS_MAX_WIN];
    struct mm_wl_popup pops[4];
    int npops;
    mm_ws_popup_callbacks pcb;
    struct wl_surface *focus;
    uint32_t enter_serial, last_serial;
    mm_cursor cursor;
    int px_x, px_y;
    struct wp_viewporter *viewporter;
    struct mm_wl_vis *vis;
    double ax_acc; int ax_disc, ax_has_disc, ax_any, wheel;
    struct wl_data_device_manager *ddm;
    struct wl_data_device *ddev;
    struct wl_data_offer *sel_offer;
    struct wl_data_source *src;
    unsigned char *clip; size_t clipn; char clip_mime[64];
};
struct offer_mimes { char m[16][64]; int n; };
static void offer_mime(void *d, struct wl_data_offer *o, const char *mime)
{
    (void)d;
    struct offer_mimes *om = wl_data_offer_get_user_data(o);
    if (om && om->n < 16) snprintf(om->m[om->n++], 64, "%s", mime);
}
static void offer_src_actions(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static void offer_action(void *d, struct wl_data_offer *o, uint32_t a) { (void)d; (void)o; (void)a; }
static const struct wl_data_offer_listener offer_listener = { offer_mime, offer_src_actions, offer_action };
static void dd_offer(void *d, struct wl_data_device *dd, struct wl_data_offer *o)
{
    (void)d; (void)dd;
    wl_data_offer_set_user_data(o, calloc(1, sizeof(struct offer_mimes)));
    wl_data_offer_add_listener(o, &offer_listener, NULL);
}
static void offer_drop(struct wl_data_offer *o) { if (o) { free(wl_data_offer_get_user_data(o)); wl_data_offer_destroy(o); } }
static void dd_enter(void *d, struct wl_data_device *dd, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o)
{ (void)d; (void)dd; (void)s; (void)sf; (void)x; (void)y; offer_drop(o); }
static void dd_leave(void *d, struct wl_data_device *dd) { (void)d; (void)dd; }
static void dd_motion(void *d, struct wl_data_device *dd, uint32_t t, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)dd; (void)t; (void)x; (void)y; }
static void dd_drop(void *d, struct wl_data_device *dd) { (void)d; (void)dd; }
static void dd_selection(void *d, struct wl_data_device *dd, struct wl_data_offer *o)
{
    (void)dd;
    mm_wl *wl = d;
    if (wl->sel_offer && wl->sel_offer != o) offer_drop(wl->sel_offer);
    wl->sel_offer = o;
}
static const struct wl_data_device_listener dd_listener = { dd_offer, dd_enter, dd_leave, dd_motion, dd_drop, dd_selection };
static void src_target(void *d, struct wl_data_source *s, const char *m) { (void)d; (void)s; (void)m; }
static void src_send(void *d, struct wl_data_source *s, const char *mime, int32_t fd)
{
    (void)s; (void)mime;
    mm_wl *wl = d;
    size_t off = 0;
    while (off < wl->clipn) {
        ssize_t w = write(fd, wl->clip + off, wl->clipn - off);
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; break; }
        off += (size_t)w;
    }
    close(fd);
}
static void src_cancelled(void *d, struct wl_data_source *s)
{
    mm_wl *wl = d;
    wl_data_source_destroy(s);
    if (wl->src == s) wl->src = NULL;
}
static void src_dnd_drop(void *d, struct wl_data_source *s) { (void)d; (void)s; }
static void src_dnd_finished(void *d, struct wl_data_source *s) { (void)d; (void)s; }
static void src_action(void *d, struct wl_data_source *s, uint32_t a) { (void)d; (void)s; (void)a; }
static const struct wl_data_source_listener src_listener = { src_target, src_send, src_cancelled, src_dnd_drop, src_dnd_finished, src_action };
static void clip_device(mm_wl *wl)
{
    if (!wl->ddev && wl->ddm && wl->seat) {
        wl->ddev = wl_data_device_manager_get_data_device(wl->ddm, wl->seat);
        wl_data_device_add_listener(wl->ddev, &dd_listener, wl);
        wl_display_roundtrip(wl->dpy);
    }
}
static int wlb_clip_set(mm_ws *ws_, const char *mime, const void *data, size_t n)
{
    mm_wl *wl = (mm_wl *)ws_;
    clip_device(wl);
    if (!wl->ddev) return -1;
    free(wl->clip);
    wl->clip = malloc(n ? n : 1); memcpy(wl->clip, data, n); wl->clipn = n;
    snprintf(wl->clip_mime, sizeof wl->clip_mime, "%s", mime);
    if (wl->src) wl_data_source_destroy(wl->src);
    wl->src = wl_data_device_manager_create_data_source(wl->ddm);
    wl_data_source_add_listener(wl->src, &src_listener, wl);
    wl_data_source_offer(wl->src, mime);
    wl_data_device_set_selection(wl->ddev, wl->src, wl->last_serial);
    wl_display_flush(wl->dpy);
    return 0;
}
static int wlb_clip_get(mm_ws *ws_, const char *const *mimes, unsigned char **data, size_t *n, char *got, size_t gn)
{
    mm_wl *wl = (mm_wl *)ws_;
    *data = NULL; *n = 0;
    clip_device(wl);
    if (wl->src) {
        for (int i = 0; mimes[i]; i++)
            if (!strcmp(mimes[i], wl->clip_mime)) {
                *data = malloc(wl->clipn ? wl->clipn : 1); memcpy(*data, wl->clip, wl->clipn); *n = wl->clipn;
                snprintf(got, gn, "%s", wl->clip_mime);
                return 0;
            }
        return -1;
    }
    if (!wl->sel_offer) return -1;
    struct offer_mimes *om = wl_data_offer_get_user_data(wl->sel_offer);
    const char *use = NULL;
    for (int i = 0; mimes[i] && !use; i++) for (int k = 0; om && k < om->n; k++) if (!strcmp(om->m[k], mimes[i])) { use = mimes[i]; break; }
    if (!use) return -1;
    int fd[2];
    if (pipe(fd)) return -1;
    wl_data_offer_receive(wl->sel_offer, use, fd[1]);
    close(fd[1]);
    wl_display_flush(wl->dpy);
    size_t cap = 65536, k = 0;
    unsigned char *b = malloc(cap);
    struct pollfd p = { fd[0], POLLIN, 0 };
    while (poll(&p, 1, 3000) > 0) {
        if (k == cap) { cap *= 2; b = realloc(b, cap); }
        ssize_t r = read(fd[0], b + k, cap - k);
        if (r <= 0) break;
        k += (size_t)r;
    }
    close(fd[0]);
    if (!k) { free(b); return -1; }
    *data = b; *n = k;
    snprintf(got, gn, "%s", use);
    return 0;
}
static int shm_buffer(mm_wl *wl, int w, int h, uint32_t **px, size_t *size, struct wl_buffer **buf)
{
    int stride = w * 4;
    *size = (size_t)stride * h;
    int fd = memfd_create("mfmb-shm", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)*size) < 0) { if (fd >= 0) close(fd); perror("mfmb: shm"); return -1; }
    *px = mmap(NULL, *size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (*px == MAP_FAILED) { close(fd); *px = NULL; return -1; }
    struct wl_shm_pool *pool = wl_shm_create_pool(wl->shm, fd, (int32_t)*size);
    *buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return 0;
}
static int shm_pool(mm_wl *wl, mm_buf *b)
{
    b->size = (size_t)b->cw * b->ch * 4;
    int fd = memfd_create("mfmb-shm", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)b->size) < 0) { if (fd >= 0) close(fd); perror("mfmb: shm"); return -1; }
    b->px = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (b->px == MAP_FAILED) { close(fd); b->px = NULL; return -1; }
    b->pool = wl_shm_create_pool(wl->shm, fd, (int32_t)b->size);
    close(fd);
    b->buf = wl_shm_pool_create_buffer(b->pool, 0, b->w, b->h, b->cw * 4, WL_SHM_FORMAT_ARGB8888);
    return 0;
}
static void buf_free(mm_buf *b)
{
    if (b->win && b->win->last == b) b->win->last = NULL;
    if (b->buf) wl_buffer_destroy(b->buf);
    if (b->pool) wl_shm_pool_destroy(b->pool);
    if (b->px) munmap(b->px, b->size);
    free(b);
}
static void win_draw(mm_win *w);
static void buf_release(void *d, struct wl_buffer *wb)
{
    (void)wb;
    mm_buf *b = d;
    b->busy = 0;
    if (!b->win) { buf_free(b); return; }
    if (b->win->dirty && !b->win->frame) win_draw(b->win);
}
static const struct wl_buffer_listener buf_listener = { buf_release };
#define FH(w) ((w)->h + (w)->csd)
static mm_buf *win_buffer(mm_win *w)
{
    for (int i = 0; i < 2; i++) {
        mm_buf *b = w->bufs[i];
        if (b && !b->busy && b->w == w->w && b->h == FH(w)) return b;
    }
    for (int i = 0; i < 2; i++) {
        mm_buf *b = w->bufs[i];
        if (b && b->busy) continue;
        if (b && b->pool && w->w <= b->cw && FH(w) <= b->ch && (long)b->cw * b->ch <= 2L * w->w * FH(w) + 65536) {
            wl_buffer_destroy(b->buf);
            if (w->last == b) w->last = NULL;
            b->w = w->w; b->h = FH(w);
            b->buf = wl_shm_pool_create_buffer(b->pool, 0, b->w, b->h, b->cw * 4, WL_SHM_FORMAT_ARGB8888);
            wl_buffer_add_listener(b->buf, &buf_listener, b);
            return b;
        }
        int grow = b != NULL;
        if (b) buf_free(b);
        b = calloc(1, sizeof *b);
        b->win = w; b->w = w->w; b->h = FH(w);
        b->cw = grow ? (w->w + 127) / 128 * 128 : w->w;
        b->ch = grow ? (FH(w) + 63) / 64 * 64 : FH(w);
        if (shm_pool(w->wl, b)) { free(b); w->bufs[i] = NULL; return NULL; }
        wl_buffer_add_listener(b->buf, &buf_listener, b);
        w->bufs[i] = b;
        return b;
    }
    return NULL;
}
static void win_drop_buffers(mm_win *w)
{
    for (int i = 0; i < 2; i++) {
        mm_buf *b = w->bufs[i];
        if (!b) continue;
        if (b->busy) b->win = NULL;
        else buf_free(b);
        w->bufs[i] = NULL;
    }
    if (w->frame) { wl_callback_destroy(w->frame); w->frame = NULL; }
}
static void set_shape(mm_win *w, const uint32_t *px, int stride)
{
    mm_wl *wl = w->wl;
    struct wl_region *rg = wl_compositor_create_region(wl->comp);
    int start = 0;
    for (int y = 1; y <= w->h; y++) {
        int same = y < w->h;
        for (int x = 0; same && x < w->w; x++)
            if ((px[y * stride + x] >> 31) != (px[start * stride + x] >> 31)) same = 0;
        if (same) continue;
        const uint32_t *row = px + start * stride;
        for (int x = 0; x < w->w;) {
            while (x < w->w && !(row[x] >> 31)) x++;
            int x0 = x;
            while (x < w->w && (row[x] >> 31)) x++;
            if (x > x0) wl_region_add(rg, x0, start, x - x0, y - start);
        }
        start = y;
    }
    wl_surface_set_input_region(w->surf, rg);
    wl_surface_set_opaque_region(w->surf, NULL);
    wl_region_destroy(rg);
}
static void frame_done(void *d, struct wl_callback *cb, uint32_t t)
{
    (void)t;
    mm_win *w = d;
    wl_callback_destroy(cb);
    w->frame = NULL;
}
static const struct wl_callback_listener frame_listener = { frame_done };
static void win_draw(mm_win *w)
{
    if (!w->open) return;
    if (w->frame) { w->dirty = 1; return; }
    mm_buf *b = w->configured ? win_buffer(w) : NULL;
    if (!b) { w->dirty = 1; return; }
    mm_canvas c;
    if (w->csd) {
        mm_canvas cap;
        mm_canvas_wrap(&cap, b->px, b->w, w->csd, b->cw);
        if (mm_ws_caption) mm_ws_caption(&cap, w->title, w->activated);
        else for (int i = 0; i < b->w * w->csd; i++) b->px[(i / b->w) * b->cw + i % b->w] = 0xff0a246a;
    }
    mm_canvas_wrap(&c, b->px + (size_t)w->csd * b->cw, b->w, b->h - w->csd, b->cw);
    if (w->wl->base.cb.paint) w->wl->base.cb.paint(w->wl->base.cb.user, w->idx, &c);
    for (int y = 0; y < b->h; y++) {
        uint32_t *p = b->px + (size_t)y * b->cw;
        for (int x = 0; x < b->w; x++) {
            uint32_t v = p[x], a = v >> 24;
            if (a == 255 || !a) continue;
            p[x] = a << 24 | (((v >> 16) & 255) * a / 255) << 16 | (((v >> 8) & 255) * a / 255) << 8 | (v & 255) * a / 255;
        }
    }
    set_shape(w, b->px, b->cw);
    if (w->xsurf) xdg_surface_set_window_geometry(w->xsurf, 0, 0, b->w, b->h);
    wl_surface_attach(w->surf, b->buf, 0, 0);
    wl_surface_damage_buffer(w->surf, 0, 0, b->w, b->h);
    w->frame = wl_surface_frame(w->surf);
    wl_callback_add_listener(w->frame, &frame_listener, w);
    wl_surface_commit(w->surf);
    b->busy = 1;
    w->last = b;
    w->dirty = w->again;
    w->again = 0;
}
static int wlb_can_update(mm_ws *ws_, int win)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (win < 0 || win >= MM_WS_MAX_WIN) return 0;
    mm_win *w = &wl->win[win];
    return w->open && w->configured && !w->frame && !w->dirty && w->last && w->last->w == w->w && w->last->h == FH(w);
}
static int wlb_update_rect(mm_ws *ws_, int win, mm_rect r, void (*paint)(void *u, mm_canvas *c, mm_rect r), void *u)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (!wlb_can_update(&wl->base, win)) return 0;
    mm_win *w = &wl->win[win];
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > w->w) r.w = w->w - r.x;
    if (r.y + r.h > FH(w) - w->csd) r.h = FH(w) - w->csd - r.y;
    if (r.w <= 0 || r.h <= 0) return 0;
    mm_buf *last = w->last, *b = win_buffer(w);
    if (!b) return 0;
    if (b != last)
        for (int y = 0; y < b->h; y++) memcpy(b->px + (size_t)y * b->cw, last->px + (size_t)y * last->cw, (size_t)b->w * 4);
    mm_canvas c;
    mm_canvas_wrap(&c, b->px + (size_t)w->csd * b->cw, b->w, b->h - w->csd, b->cw);
    paint(u, &c, r);
    wl_surface_attach(w->surf, b->buf, 0, 0);
    wl_surface_damage_buffer(w->surf, r.x, r.y + w->csd, r.w, r.h);
    w->frame = wl_surface_frame(w->surf);
    wl_callback_add_listener(w->frame, &frame_listener, w);
    wl_surface_commit(w->surf);
    b->busy = 1;
    w->last = b;
    return 1;
}
static void wm_ping(void *d, struct xdg_wm_base *wm, uint32_t s) { (void)d; xdg_wm_base_pong(wm, s); }
static const struct xdg_wm_base_listener wm_listener = { wm_ping };
static void xsurf_configure(void *d, struct xdg_surface *xs, uint32_t serial)
{
    mm_win *w = d;
    xdg_surface_ack_configure(xs, serial);
    w->configured = 1;
    win_draw(w);
    if (w->move_serial && w->top && w->wl->seat) { xdg_toplevel_move(w->top, w->wl->seat, w->move_serial); w->move_serial = 0; }
}
static const struct xdg_surface_listener xsurf_listener = { xsurf_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t cw, int32_t ch, struct wl_array *st)
{
    (void)t;
    mm_win *w = d;
    int act = 0;
    uint32_t *v;
    wl_array_for_each(v, st) if (*v == XDG_TOPLEVEL_STATE_ACTIVATED) act = 1;
    int was = w->activated;
    w->activated = act;
    if (w->csd && ch > 0) ch -= w->csd;
    if (w->resizable && cw > 0 && ch > 0) {
        if (cw < w->minw) cw = w->minw;
        if (ch < w->minh) ch = w->minh;
        if (w->maxw > 0 && cw > w->maxw) cw = w->maxw;
        if (w->maxh > 0 && ch > w->maxh) ch = w->maxh;
    } else { cw = 0; ch = 0; }
    if (w->wl->base.cb.configure && (cw || act != was))
        w->wl->base.cb.configure(w->wl->base.cb.user, &w->wl->base, w->idx, cw, ch, act);
    if (w->csd && act != was) win_draw(w);
}
static void top_close(void *d, struct xdg_toplevel *t)
{
    (void)t;
    mm_win *w = d;
    if (w->wl->base.cb.close) w->wl->base.cb.close(w->wl->base.cb.user, &w->wl->base, w->idx);
    else if (w->idx == 0) w->wl->base.running = 0;
}
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) { (void)d; (void)t; (void)w; (void)h; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *a) { (void)d; (void)t; (void)a; }
static const struct xdg_toplevel_listener top_listener = { top_configure, top_close, top_bounds, top_caps };
static void win_draw(mm_win *w);
static void set_csd(mm_win *w, int on)
{
    int h = on ? CSD_H : 0;
    if (w->csd == h) return;
    w->csd = h;
    if (w->top) xdg_toplevel_set_min_size(w->top, w->resizable ? w->minw : w->w, (w->resizable ? w->minh : w->h) + h);
    if (w->top && !w->resizable) xdg_toplevel_set_max_size(w->top, w->w, w->h + h);
    win_draw(w);
}
static void deco_configure(void *d, struct zxdg_toplevel_decoration_v1 *z, uint32_t mode)
{
    (void)z;
    mm_win *w = d;
    if (w->want_ssd) set_csd(w, mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
}
static const struct zxdg_toplevel_decoration_v1_listener deco_listener = { deco_configure };
#ifdef MMJB_LAYER_SHELL
static void layer_configure(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w0, uint32_t h0)
{
    (void)w0; (void)h0;
    mm_win *w = d;
    zwlr_layer_surface_v1_ack_configure(l, serial);
    w->configured = 1; w->activated = 1;
    win_draw(w);
}
static void layer_closed(void *d, struct zwlr_layer_surface_v1 *l)
{
    (void)l;
    mm_win *w = d;
    if (w->wl->base.cb.close) w->wl->base.cb.close(w->wl->base.cb.user, &w->wl->base, w->idx);
}
static const struct zwlr_layer_surface_v1_listener layer_listener = { layer_configure, layer_closed };
#endif
static void drag_done(void *d, struct wl_callback *cb, uint32_t t)
{
    (void)t;
    mm_win *w = d;
    wl_callback_destroy(cb);
    if (w->drag_cb == cb) w->drag_cb = NULL;
}
static const struct wl_callback_listener drag_listener = { drag_done };
static void layer_place(mm_wl *wl, mm_win *w)
{
    int i = w->idx;
    if (!wl->above_pos[i]) {
        int ow = wl->out_w > 0 ? wl->out_w : 1280, oh = wl->out_h > 0 ? wl->out_h : 800;
        wl->above_x[i] = (ow - w->w) / 2; wl->above_y[i] = (oh - w->h) / 3;
        wl->above_pos[i] = 1;
    }
    if (wl->out_w > 0) {
        if (wl->above_x[i] > wl->out_w - 40) wl->above_x[i] = wl->out_w - 40;
        if (wl->above_y[i] > wl->out_h - 20) wl->above_y[i] = wl->out_h - 20;
    }
    if (wl->above_x[i] < -(w->w - 40)) wl->above_x[i] = -(w->w - 40);
    if (wl->above_y[i] < 0) wl->above_y[i] = 0;
#ifdef MMJB_LAYER_SHELL
    zwlr_layer_surface_v1_set_margin(w->layer, wl->above_y[i], 0, 0, wl->above_x[i]);
#endif
}
static void above_restack(mm_wl *wl)
{
    int low = 0;
    for (int i = 1; i < MM_WS_MAX_WIN; i++) if (wl->win[i].open && wl->win[i].top && wl->win[i].want_ssd) low = 1;
    if (low == wl->above_low) return;
    wl->above_low = low;
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (wl->win[i].open && wl->win[i].layer && wl->layer_ver >= 2) {
#ifdef MMJB_LAYER_SHELL
            zwlr_layer_surface_v1_set_layer(wl->win[i].layer, low ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_TOP);
#endif
            wl_surface_commit(wl->win[i].surf);
        }
}
static int win_open_layer(mm_wl *wl, mm_win *w)
{
#ifndef MMJB_LAYER_SHELL
    (void)wl; (void)w;
    return -1;
#else
    w->layer = zwlr_layer_shell_v1_get_layer_surface(wl->layer_shell, w->surf, NULL,
                   wl->above_low ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_TOP, "mfmb");
    if (!w->layer) return -1;
    zwlr_layer_surface_v1_add_listener(w->layer, &layer_listener, w);
    zwlr_layer_surface_v1_set_size(w->layer, (uint32_t)w->w, (uint32_t)w->h);
    zwlr_layer_surface_v1_set_anchor(w->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_exclusive_zone(w->layer, 0);
    if (wl->layer_ver >= 4) zwlr_layer_surface_v1_set_keyboard_interactivity(w->layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    layer_place(wl, w);
    w->open = 1;
    wl_surface_commit(w->surf);
    return 0;
#endif
}
static int wlb_win_open(mm_ws *ws_, int idx, int width, int height, const char *title)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return -1;
    mm_win *w = &wl->win[idx];
    if (w->open) { wlb_resize(&wl->base, idx, width, height); return 0; }
    int rs = w->resizable, a = w->minw, b = w->minh, c = w->maxw, e = w->maxh;
    memset(w, 0, sizeof *w);
    w->resizable = rs; w->minw = a; w->minh = b; w->maxw = c; w->maxh = e;
    w->wl = wl; w->idx = idx; w->w = width; w->h = height;
    w->surf = wl_compositor_create_surface(wl->comp);
    snprintf(w->title, sizeof w->title, "%s", title ? title : "");
    if (wl->above[idx] && wl->layer_shell) return win_open_layer(wl, w);
    w->xsurf = xdg_wm_base_get_xdg_surface(wl->wm, w->surf);
    xdg_surface_add_listener(w->xsurf, &xsurf_listener, w);
    w->top = xdg_surface_get_toplevel(w->xsurf);
    xdg_toplevel_add_listener(w->top, &top_listener, w);
    xdg_toplevel_set_title(w->top, title);
    xdg_toplevel_set_app_id(w->top, wl->app_id);
    if (idx == 1 || idx == 2 || idx == MM_WS_RECORDER_WIN) ;
    else if (idx == MM_WS_MODAL2_WIN && wl->win[MM_WS_MODAL_WIN].open) xdg_toplevel_set_parent(w->top, wl->win[MM_WS_MODAL_WIN].top);
    else if (idx == MM_WS_PREVIEW_WIN) ;
    else if (idx == MM_WS_MODAL_WIN && wl->win[MM_WS_VIS_WIN].open) xdg_toplevel_set_parent(w->top, wl->win[MM_WS_VIS_WIN].top);
    else if (idx == MM_WS_MODAL_WIN && wl->win[MM_WS_DIALOG_WIN].open) xdg_toplevel_set_parent(w->top, wl->win[MM_WS_DIALOG_WIN].top);
    else if (idx > 0 && wl->win[0].open) xdg_toplevel_set_parent(w->top, wl->win[0].top);
    xdg_toplevel_set_min_size(w->top, rs ? a : width, rs ? b : height);
    xdg_toplevel_set_max_size(w->top, rs ? c : width, rs ? e : height);
    w->want_ssd = idx == MM_WS_DIALOG_WIN || (idx >= MM_WS_MODAL_WIN && idx != MM_WS_MEDIA_WIN && idx != MM_WS_SPLASH_WIN && idx != MM_WS_WELCOME_WIN) || (idx == 0 && mm_ws_main_dialog);
    snprintf(w->title, sizeof w->title, "%s", title ? title : "");
    if (wl->decoman && !wl->decoman_off) {
        w->deco = zxdg_decoration_manager_v1_get_toplevel_decoration(wl->decoman, w->top);
        zxdg_toplevel_decoration_v1_add_listener(w->deco, &deco_listener, w);
        zxdg_toplevel_decoration_v1_set_mode(w->deco, w->want_ssd ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE
                                                                  : ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    } else if (w->want_ssd) {
        w->csd = CSD_H;
        xdg_toplevel_set_min_size(w->top, rs ? a : width, (rs ? b : height) + CSD_H);
        xdg_toplevel_set_max_size(w->top, rs ? c : width, (rs ? e : height) + CSD_H);
    }
    w->open = 1;
    wl_surface_commit(w->surf);
    above_restack(wl);
    return 0;
}
static int wlb_set_above(mm_ws *ws_, int idx, int on)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return -1;
    if (on && !wl->layer_shell) { wl->above[idx] = 0; return -1; }
    if (wl->above[idx] == !!on) return 0;
    wl->above[idx] = !!on;
    mm_win *w = &wl->win[idx];
    if (!w->open || w->sub) return 0;
    char title[160];
    int width = w->w, height = w->h;
    snprintf(title, sizeof title, "%s", w->title);
    wlb_win_close(&wl->base, idx);
    return wlb_win_open(&wl->base, idx, width, height, title);
}
static int wlb_above_supported(mm_ws *ws_) { mm_wl *wl = (mm_wl *)ws_; return wl->layer_shell != NULL; }
static int wlb_above_pos(mm_ws *ws_, int idx, int *x, int *y)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (idx < 0 || idx >= MM_WS_MAX_WIN || !wl->above_pos[idx]) return 0;
    *x = wl->above_x[idx]; *y = wl->above_y[idx];
    return 1;
}
static void wlb_set_above_pos(mm_ws *ws_, int idx, int x, int y)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return;
    wl->above_x[idx] = x; wl->above_y[idx] = y; wl->above_pos[idx] = 1;
}
static int wlb_child_open(mm_ws *ws_, int idx, int parent, int width, int height, int x, int y)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (idx < 0 || idx >= MM_WS_MAX_WIN || !wl->subcomp || !wl->win[parent].open) return -1;
    mm_win *w = &wl->win[idx];
    if (w->open && (!w->sub || w->parent != parent)) wlb_win_close(&wl->base, idx);
    if (w->open) { wlb_resize(&wl->base, idx, width, height); wlb_child_move(&wl->base, idx, x, y); return 0; }
    memset(w, 0, sizeof *w);
    w->wl = wl; w->idx = idx; w->w = width; w->h = height; w->parent = parent;
    w->surf = wl_compositor_create_surface(wl->comp);
    w->sub = wl_subcompositor_get_subsurface(wl->subcomp, w->surf, wl->win[parent].surf);
    wl_subsurface_set_desync(w->sub);
    wl_subsurface_set_position(w->sub, x, y);
    w->open = 1; w->configured = 1;
    win_draw(w);
    wl_surface_commit(wl->win[parent].surf);
    return 0;
}
static void wlb_child_move(mm_ws *ws_, int idx, int x, int y)
{
    mm_wl *wl = (mm_wl *)ws_;
    mm_win *w = &wl->win[idx];
    if (!w->open || !w->sub) return;
    wl_subsurface_set_position(w->sub, x, y);
    wl_surface_commit(wl->win[w->parent].surf);
}
static int vis_parent(mm_wl *wl);
static void wlb_win_close(mm_ws *ws_, int idx)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (idx < 0 || idx >= MM_WS_MAX_WIN) return;
    mm_win *w = &wl->win[idx];
    if (!w->open) return;
    if (vis_parent(wl) == idx) wlb_vis_close(&wl->base);
    if (wl->focus == w->surf) wl->focus = NULL;
    if (w->deco) zxdg_toplevel_decoration_v1_destroy(w->deco);
    if (w->drag_cb) wl_callback_destroy(w->drag_cb);
#ifdef MMJB_LAYER_SHELL
    if (w->layer) zwlr_layer_surface_v1_destroy(w->layer);
#endif
    if (w->top) xdg_toplevel_destroy(w->top);
    if (w->xsurf) xdg_surface_destroy(w->xsurf);
    if (w->sub) {
        wl_subsurface_destroy(w->sub);
        if (wl->win[w->parent].open) wl_surface_commit(wl->win[w->parent].surf);
    }
    if (w->surf) wl_surface_destroy(w->surf);
    win_drop_buffers(w);
    int rs = w->resizable, a = w->minw, b = w->minh, c = w->maxw, e = w->maxh;
    memset(w, 0, sizeof *w);
    w->resizable = rs; w->minw = a; w->minh = b; w->maxw = c; w->maxh = e;
    above_restack(wl);
}
static int wlb_win_is_open(mm_ws *ws_, int idx) { mm_wl *wl = (mm_wl *)ws_; return idx >= 0 && idx < MM_WS_MAX_WIN && wl->win[idx].open; }
static void wlb_resize(mm_ws *ws_, int idx, int width, int height)
{
    mm_wl *wl = (mm_wl *)ws_;
    mm_win *w = &wl->win[idx];
    if (!w->open) return;
    if (width == w->w && height == w->h) { win_draw(w); return; }
    w->w = width; w->h = height;
#ifdef MMJB_LAYER_SHELL
    if (w->layer) zwlr_layer_surface_v1_set_size(w->layer, (uint32_t)width, (uint32_t)height);
#endif
    if (!w->resizable && w->top) {
        xdg_toplevel_set_min_size(w->top, width, height + w->csd);
        xdg_toplevel_set_max_size(w->top, width, height + w->csd);
    }
    win_draw(w);
}
static void wlb_redraw(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    for (int i = 0; i < MM_WS_MAX_WIN; i++) win_draw(&wl->win[i]);
}
static void wlb_redraw_win(mm_ws *ws_, int idx) { mm_wl *wl = (mm_wl *)ws_; if (idx >= 0 && idx < MM_WS_MAX_WIN) win_draw(&wl->win[idx]); }
static void wlb_animate(mm_ws *ws_, int idx) { mm_wl *wl = (mm_wl *)ws_; if (idx >= 0 && idx < MM_WS_MAX_WIN) wl->win[idx].again = 1; }
static const struct zwp_relative_pointer_v1_listener rel_listener;
static void wlb_move(mm_ws *ws_, int idx, uint32_t serial)
{
    mm_wl *wl = (mm_wl *)ws_;
    mm_win *w = &wl->win[idx];
    if (w->open && w->layer) {
        if (!wl->relp && wl->relman && wl->ptr) {
            wl->relp = zwp_relative_pointer_manager_v1_get_relative_pointer(wl->relman, wl->ptr);
            zwp_relative_pointer_v1_add_listener(wl->relp, &rel_listener, wl);
        }
        wl->rel_fx = wl->rel_fy = 0;
        w->drag = 1; w->drag_x = wl->px_x; w->drag_y = wl->px_y;
        return;
    }
    if (wl->seat && wl->win[idx].open && wl->win[idx].top) xdg_toplevel_move(wl->win[idx].top, wl->seat, serial);
}
static void wlb_move_on_map(mm_ws *ws_, int idx, uint32_t serial)
{
    mm_wl *wl = (mm_wl *)ws_;
    mm_win *w = &wl->win[idx];
    if (w->open && w->configured) wlb_move(&wl->base, idx, serial);
    else w->move_serial = serial;
}
static void wlb_set_resizable(mm_ws *ws_, int idx, int on, int minw, int minh, int maxw, int maxh)
{
    mm_wl *wl = (mm_wl *)ws_;
    mm_win *w = &wl->win[idx];
    if (w->resizable == on && w->minw == minw && w->minh == minh && w->maxw == maxw && w->maxh == maxh) return;
    w->resizable = on; w->minw = minw; w->minh = minh; w->maxw = maxw; w->maxh = maxh;
    if (!w->open) return;
    if (!w->top) return;
    xdg_toplevel_set_min_size(w->top, on ? minw : w->w, on ? minh : w->h);
    xdg_toplevel_set_max_size(w->top, on ? maxw : w->w, on ? maxh : w->h);
}
static void wlb_begin_resize(mm_ws *ws_, int idx, uint32_t serial, unsigned edges)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (wl->seat && wl->win[idx].open && wl->win[idx].top) xdg_toplevel_resize(wl->win[idx].top, wl->seat, serial ? serial : wl->last_serial, edges);
}
static void wlb_minimize(mm_ws *ws_, int idx) { mm_wl *wl = (mm_wl *)ws_; if (wl->win[idx].open && wl->win[idx].top) xdg_toplevel_set_minimized(wl->win[idx].top); }
static void wlb_maximize(mm_ws *ws_, int idx) { mm_wl *wl = (mm_wl *)ws_; if (wl->win[idx].open && wl->win[idx].top) xdg_toplevel_set_maximized(wl->win[idx].top); }
static void popup_draw(mm_wl *wl, int i);
static void pbuf_release(void *d, struct wl_buffer *wb)
{
    mm_wl *wl = d;
    for (int i = 0; i < wl->npops; i++)
        for (int k = 0; k < 2; k++)
            if (wl->pops[i].b[k].buf == wb) {
                wl->pops[i].b[k].busy = 0;
                if (wl->pops[i].dirty) popup_draw(wl, i);
                return;
            }
}
static const struct wl_buffer_listener pbuf_listener = { pbuf_release };
static int pop_index(mm_wl *wl, const void *o)
{
    for (int i = 0; i < wl->npops; i++) if ((const void *)wl->pops[i].xs == o || (const void *)wl->pops[i].pop == o) return i;
    return -1;
}
static void popup_draw(mm_wl *wl, int i)
{
    struct mm_wl_popup *p = &wl->pops[i];
    if (!p->pop || !p->conf) return;
    struct pbuf *b = !p->b[0].busy ? &p->b[0] : !p->b[1].busy ? &p->b[1] : NULL;
    if (!b) { p->dirty = 1; return; }
    if (!b->buf) {
        if (shm_buffer(wl, p->w, p->h, &b->px, &b->size, &b->buf)) return;
        wl_buffer_add_listener(b->buf, &pbuf_listener, wl);
    }
    mm_canvas c;
    mm_canvas_wrap(&c, b->px, p->w, p->h, p->w);
    if (wl->pcb.paint) wl->pcb.paint(wl->pcb.user, i, &c);
    wl_surface_attach(p->surf, b->buf, 0, 0);
    wl_surface_damage_buffer(p->surf, 0, 0, p->w, p->h);
    wl_surface_commit(p->surf);
    b->busy = 1;
    p->dirty = 0;
}
static void pxs_configure(void *d, struct xdg_surface *xs, uint32_t serial)
{
    mm_wl *wl = d;
    xdg_surface_ack_configure(xs, serial);
    int i = pop_index(wl, xs);
    if (i < 0) return;
    wl->pops[i].conf = 1;
    popup_draw(wl, i);
}
static const struct xdg_surface_listener pxs_listener = { pxs_configure };
static void pop_configure(void *d, struct xdg_popup *p, int32_t x, int32_t y, int32_t w, int32_t h)
{ (void)d; (void)p; (void)x; (void)y; (void)w; (void)h; }
static void pop_done(void *d, struct xdg_popup *p)
{
    mm_wl *wl = d;
    int i = pop_index(wl, p);
    if (i < 0) return;
    mm_ws_popup_callbacks cb = wl->pcb;
    wlb_popup_close(&wl->base, i);
    if (i == 0 && cb.dismissed) cb.dismissed(cb.user, &wl->base);
}
static void pop_repositioned(void *d, struct xdg_popup *p, uint32_t t) { (void)d; (void)p; (void)t; }
static const struct xdg_popup_listener pop_listener = { pop_configure, pop_done, pop_repositioned };
static int wlb_popup_open(mm_ws *ws_, int win, int ax, int ay, int aw, int ah, int w, int h,
                     uint32_t serial, mm_ws_popup_callbacks cb)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (wl->npops >= 4 || (wl->npops == 0 && !wl->win[win].open)) return -1;
    if (wl->npops == 0 && wl->win[win].sub) win = wl->win[win].parent;
    int i = wl->npops;
    struct mm_wl_popup *p = &wl->pops[i];
    memset(p, 0, sizeof *p);
    if (i == 0) wl->pcb = cb;
    p->w = w; p->h = h;
    p->surf = wl_compositor_create_surface(wl->comp);
    p->xs = xdg_wm_base_get_xdg_surface(wl->wm, p->surf);
    xdg_surface_add_listener(p->xs, &pxs_listener, wl);
    struct xdg_positioner *pos = xdg_wm_base_create_positioner(wl->wm);
    xdg_positioner_set_size(pos, w, h);
    if (i == 0) ay += wl->win[win].csd;
    xdg_positioner_set_anchor_rect(pos, ax, ay, aw > 0 ? aw : 1, ah > 0 ? ah : 1);
    xdg_positioner_set_anchor(pos, XDG_POSITIONER_ANCHOR_TOP_LEFT);
    xdg_positioner_set_gravity(pos, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    xdg_positioner_set_constraint_adjustment(pos,
        XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y |
        XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
    if (i == 0 && wl->win[win].layer) {
        p->pop = xdg_surface_get_popup(p->xs, NULL, pos);
#ifdef MMJB_LAYER_SHELL
        zwlr_layer_surface_v1_get_popup(wl->win[win].layer, p->pop);
#endif
    } else p->pop = xdg_surface_get_popup(p->xs, i == 0 ? wl->win[win].xsurf : wl->pops[i - 1].xs, pos);
    xdg_positioner_destroy(pos);
    xdg_popup_add_listener(p->pop, &pop_listener, wl);
    if (!serial) serial = wl->last_serial;
    if (wl->seat && serial) xdg_popup_grab(p->pop, wl->seat, serial);
    wl->npops = i + 1;
    wl_surface_commit(p->surf);
    return i;
}
static void wlb_popup_redraw(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    for (int i = 0; i < wl->npops; i++) popup_draw(wl, i);
}
static void wlb_popup_close(mm_ws *ws_, int from)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (from < 0) from = 0;
    while (wl->npops > from) {
        struct mm_wl_popup *p = &wl->pops[--wl->npops];
        if (wl->focus == p->surf) wl->focus = NULL;
        if (p->pop) xdg_popup_destroy(p->pop);
        if (p->xs) xdg_surface_destroy(p->xs);
        if (p->surf) wl_surface_destroy(p->surf);
        for (int k = 0; k < 2; k++) {
            if (p->b[k].buf) wl_buffer_destroy(p->b[k].buf);
            if (p->b[k].px) munmap(p->b[k].px, p->b[k].size);
        }
        memset(p, 0, sizeof *p);
    }
    if (!wl->npops) memset(&wl->pcb, 0, sizeof wl->pcb);
}
static void cursor_probe(mm_wl *wl)
{
    static const char *css[6] = { "default", "ns-resize", "nwse-resize", "ew-resize", "nesw-resize", "pointer" };
    for (int i = 0; i < 6; i++) {
        wl->shape_ok[i] = wl->ctheme && wl_cursor_theme_get_cursor(wl->ctheme, css[i]);
    }
}
static void apply_cursor(mm_wl *wl)
{
    if (!wl->ptr) return;
    if (wl->cshape_mgr && wl->shape_ok[wl->cursor]) {
        static const uint32_t shapes[] = { WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE,
                                           WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE,
                                           WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER };
        if (!wl->cshape_dev) wl->cshape_dev = wp_cursor_shape_manager_v1_get_pointer(wl->cshape_mgr, wl->ptr);
        wp_cursor_shape_device_v1_set_shape(wl->cshape_dev, wl->enter_serial, shapes[wl->cursor]);
        return;
    }
    if (!wl->ctheme) return;
    static const char *names[][8] = {
        { "left_ptr", "default", "arrow", "top_left_arrow", NULL },
        { "ns-resize", "sb_v_double_arrow", "size_ver", "row-resize", "v_double_arrow", "00008160000006810000408080010102", "top_side", NULL },
        { "nwse-resize", "bottom_right_corner", "size_fdiag", "se-resize", "c7088f0f3e6c8088236ef8e1e3e70000", NULL },
        { "ew-resize", "sb_h_double_arrow", "size_hor", "col-resize", "h_double_arrow", "028006030e0e7ebffc7f7070c0600140", "right_side", NULL },
        { "nesw-resize", "bottom_left_corner", "size_bdiag", "sw-resize", "fcf1c3c7cd4491d801f1e1c78f100000", NULL },
        { "pointer", "hand2", "hand1", "pointing_hand", "hand", "left_ptr", NULL } };
    struct wl_cursor *cur = NULL;
    for (int i = 0; i < 8 && !cur && names[wl->cursor][i]; i++)
        cur = wl_cursor_theme_get_cursor(wl->ctheme, names[wl->cursor][i]);
    if (!cur || !cur->image_count) return;
    struct wl_cursor_image *img = cur->images[0];
    struct wl_buffer *b = wl_cursor_image_get_buffer(img);
    if (!b) return;
    wl_pointer_set_cursor(wl->ptr, wl->enter_serial, wl->csurf, (int)img->hotspot_x, (int)img->hotspot_y);
    wl_surface_attach(wl->csurf, b, 0, 0);
    wl_surface_damage_buffer(wl->csurf, 0, 0, (int)img->width, (int)img->height);
    wl_surface_commit(wl->csurf);
}
static void wlb_set_cursor(mm_ws *ws_, mm_cursor c)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (wl->cursor == c) return;
    wl->cursor = c;
    if (!wl->entering) apply_cursor(wl);
}
static void ptr_event(mm_wl *wl, mm_ptr_kind k, uint32_t serial)
{
    if (!wl->focus) return;
    for (int i = 0; i < wl->npops; i++)
        if (wl->focus == wl->pops[i].surf) {
            if (wl->pcb.pointer) wl->pcb.pointer(wl->pcb.user, &wl->base, i, k, wl->px_x, wl->px_y);
            return;
        }
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (wl->win[i].open && wl->focus == wl->win[i].surf) {
            mm_win *w = &wl->win[i];
            if (w->drag) {
                if (k == MM_PTR_MOTION && wl->relp) return;
                if (k == MM_PTR_MOTION) {
                    if (w->drag_cb) return;
                    int dx = wl->px_x - w->drag_x, dy = wl->px_y - w->drag_y;
                    if (!dx && !dy) return;
                    wl->above_x[i] += dx; wl->above_y[i] += dy;
                    layer_place(wl, w);
                    w->drag_cb = wl_surface_frame(w->surf);
                    wl_callback_add_listener(w->drag_cb, &drag_listener, w);
                    wl_surface_commit(w->surf);
                    return;
                }
                if (k == MM_PTR_UP || k == MM_PTR_LEAVE) w->drag = 0;
            }
            if (w->csd && wl->px_y < w->csd && k != MM_PTR_LEAVE) {
                if (k == MM_PTR_DOWN) {
                    if (wl->px_x >= w->w - 20) { if (wl->base.cb.close) wl->base.cb.close(wl->base.cb.user, &wl->base, i); }
                    else if (w->top && wl->seat) xdg_toplevel_move(w->top, wl->seat, serial);
                }
                if (wl->base.cb.pointer && k == MM_PTR_MOTION) wl->base.cb.pointer(wl->base.cb.user, &wl->base, i, MM_PTR_LEAVE, -1, -1, serial);
                wlb_set_cursor(&wl->base, MM_CURSOR_ARROW);
                return;
            }
            if (wl->base.cb.pointer) wl->base.cb.pointer(wl->base.cb.user, &wl->base, i, k, wl->px_x, wl->px_y - w->csd, serial);
            return;
        }
}
static void p_enter(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y)
{
    (void)p;
    mm_wl *wl = d;
    wl->focus = sf;
    wl->enter_serial = s;
    wl->last_serial = s;
    wl->px_x = wl_fixed_to_int(x); wl->px_y = wl_fixed_to_int(y);
    wl->cursor = MM_CURSOR_ARROW;
    wl->entering = 1;
    ptr_event(wl, MM_PTR_MOTION, s);
    wl->entering = 0;
    apply_cursor(wl);
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf)
{
    (void)p;
    mm_wl *wl = d;
    wl->focus = sf;
    ptr_event(wl, MM_PTR_LEAVE, s);
    wl->focus = NULL;
}
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y)
{
    (void)p; (void)t;
    mm_wl *wl = d;
    wl->px_x = wl_fixed_to_int(x); wl->px_y = wl_fixed_to_int(y);
    ptr_event(wl, MM_PTR_MOTION, 0);
}
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t b, uint32_t st)
{
    (void)p; (void)t;
    mm_wl *wl = d;
    wl->last_serial = serial;
    if (b == BTN_RIGHT && st == WL_POINTER_BUTTON_STATE_PRESSED) { ptr_event(wl, MM_PTR_RDOWN, serial); return; }
    if (b != BTN_LEFT) return;
    ptr_event(wl, st == WL_POINTER_BUTTON_STATE_PRESSED ? MM_PTR_DOWN : MM_PTR_UP, serial);
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v)
{
    (void)p; (void)t;
    mm_wl *wl = d;
    if (a == WL_POINTER_AXIS_VERTICAL_SCROLL) { wl->ax_acc += wl_fixed_to_double(v); wl->ax_any = 1; }
}
static void p_axis_disc(void *d, struct wl_pointer *p, uint32_t a, int32_t v)
{
    (void)p;
    mm_wl *wl = d;
    if (a == WL_POINTER_AXIS_VERTICAL_SCROLL) { wl->ax_disc += v; wl->ax_has_disc = 1; }
}
static void p_frame(void *d, struct wl_pointer *p)
{
    (void)p;
    mm_wl *wl = d;
    if (!wl->ax_any && !wl->ax_has_disc) return;
    int steps;
    if (wl->ax_has_disc) { steps = wl->ax_disc; wl->ax_acc = 0; }
    else { steps = (int)(wl->ax_acc / 10.0); wl->ax_acc -= steps * 10.0; }
    wl->ax_disc = 0; wl->ax_has_disc = 0; wl->ax_any = 0;
    if (!steps) return;
    wl->wheel = steps;
    ptr_event(wl, MM_PTR_WHEEL, 0);
    wl->wheel = 0;
}
static int wlb_wheel(mm_ws *ws_) { mm_wl *wl = (mm_wl *)ws_; return wl->wheel; }
static void p_axis_src(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void p_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a)
{
    (void)p; (void)t;
    mm_wl *wl = d;
    if (a == WL_POINTER_AXIS_VERTICAL_SCROLL) wl->ax_acc = 0;
}
static const struct wl_pointer_listener ptr_listener = {
    .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button,
    .axis = p_axis, .frame = p_frame, .axis_source = p_axis_src,
    .axis_stop = p_axis_stop, .axis_discrete = p_axis_disc,
};
static unsigned wlb_modifiers(mm_ws *ws_);
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int fd, uint32_t size)
{
    (void)k;
    mm_wl *wl = d;
    if (fmt != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) { close(fd); return; }
    char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    if (!wl->xkb) wl->xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *km = wl->xkb ? xkb_keymap_new_from_buffer(wl->xkb, map, strnlen(map, size), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
    munmap(map, size);
    if (!km) return;
    struct xkb_state *st = xkb_state_new(km);
    if (!st) { xkb_keymap_unref(km); return; }
    if (wl->xks) xkb_state_unref(wl->xks);
    if (wl->xkm) xkb_keymap_unref(wl->xkm);
    wl->xkm = km; wl->xks = st;
}
static void k_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *keys)
{ (void)k; (void)s; (void)keys; ((mm_wl *)d)->kfocus = sf; }
static void k_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf)
{ (void)k; (void)s; (void)sf; ((mm_wl *)d)->mods = 0; ((mm_wl *)d)->rep_on = 0; }
static int key_char(unsigned code, int shift)
{
    static const char *row[][2] = {
        [KEY_1] = { "1", "!" }, [KEY_2] = { "2", "@" }, [KEY_3] = { "3", "#" }, [KEY_4] = { "4", "$" },
        [KEY_5] = { "5", "%" }, [KEY_6] = { "6", "^" }, [KEY_7] = { "7", "&" }, [KEY_8] = { "8", "*" },
        [KEY_9] = { "9", "(" }, [KEY_0] = { "0", ")" }, [KEY_MINUS] = { "-", "_" }, [KEY_EQUAL] = { "=", "+" },
        [KEY_Q] = { "q", "Q" }, [KEY_W] = { "w", "W" }, [KEY_E] = { "e", "E" }, [KEY_R] = { "r", "R" },
        [KEY_T] = { "t", "T" }, [KEY_Y] = { "y", "Y" }, [KEY_U] = { "u", "U" }, [KEY_I] = { "i", "I" },
        [KEY_O] = { "o", "O" }, [KEY_P] = { "p", "P" }, [KEY_LEFTBRACE] = { "[", "{" }, [KEY_RIGHTBRACE] = { "]", "}" },
        [KEY_A] = { "a", "A" }, [KEY_S] = { "s", "S" }, [KEY_D] = { "d", "D" }, [KEY_F] = { "f", "F" },
        [KEY_G] = { "g", "G" }, [KEY_H] = { "h", "H" }, [KEY_J] = { "j", "J" }, [KEY_K] = { "k", "K" },
        [KEY_L] = { "l", "L" }, [KEY_SEMICOLON] = { ";", ":" }, [KEY_APOSTROPHE] = { "'", "\"" },
        [KEY_GRAVE] = { "`", "~" }, [KEY_BACKSLASH] = { "\\", "|" }, [KEY_Z] = { "z", "Z" }, [KEY_X] = { "x", "X" },
        [KEY_C] = { "c", "C" }, [KEY_V] = { "v", "V" }, [KEY_B] = { "b", "B" }, [KEY_N] = { "n", "N" },
        [KEY_M] = { "m", "M" }, [KEY_COMMA] = { ",", "<" }, [KEY_DOT] = { ".", ">" }, [KEY_SLASH] = { "/", "?" },
        [KEY_SPACE] = { " ", " " } };
    if (code >= sizeof row / sizeof row[0] || !row[code][0]) return 0;
    return (unsigned char)row[code][shift ? 1 : 0][0];
}
static uint32_t special_key(xkb_keysym_t sym, uint32_t key)
{
    static const struct { xkb_keysym_t s; uint32_t k; } t[] = {
        { XKB_KEY_Escape, KEY_ESC }, { XKB_KEY_Return, KEY_ENTER }, { XKB_KEY_KP_Enter, KEY_KPENTER },
        { XKB_KEY_BackSpace, KEY_BACKSPACE }, { XKB_KEY_Tab, KEY_TAB }, { XKB_KEY_ISO_Left_Tab, KEY_TAB },
        { XKB_KEY_Delete, KEY_DELETE }, { XKB_KEY_Home, KEY_HOME }, { XKB_KEY_End, KEY_END },
        { XKB_KEY_Up, KEY_UP }, { XKB_KEY_Down, KEY_DOWN }, { XKB_KEY_Left, KEY_LEFT }, { XKB_KEY_Right, KEY_RIGHT },
        { XKB_KEY_Page_Up, KEY_PAGEUP }, { XKB_KEY_Page_Down, KEY_PAGEDOWN }, { XKB_KEY_space, KEY_SPACE },
        { XKB_KEY_F1, KEY_F1 }, { XKB_KEY_F2, KEY_F2 }, { XKB_KEY_F5, KEY_F5 },
        { XKB_KEY_Shift_L, KEY_LEFTSHIFT }, { XKB_KEY_Shift_R, KEY_RIGHTSHIFT },
        { XKB_KEY_Control_L, KEY_LEFTCTRL }, { XKB_KEY_Control_R, KEY_RIGHTCTRL },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (t[i].s == sym) return t[i].k;
    if (sym >= XKB_KEY_a && sym <= XKB_KEY_z) sym -= 32;
    if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) {
        static const uint32_t letter[26] = { KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
                                             KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z };
        return letter[sym - XKB_KEY_A];
    }
    return key == KEY_ESC || key == KEY_ENTER || key == KEY_BACKSPACE || key == KEY_TAB ? KEY_RESERVED : key;
}
static long long mono_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
static void key_deliver(mm_wl *wl, uint32_t key)
{
    if (!wl->base.cb.key) return;
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (wl->win[i].open && wl->win[i].surf == wl->kfocus) {
            unsigned mods = wlb_modifiers(&wl->base);
            int ch = 0;
            uint32_t raw = key;
            if (wl->xks) key = special_key(xkb_state_key_get_one_sym(wl->xks, raw + 8), raw);
            if (!(mods & MM_MOD_CTRL)) {
                if (wl->xks) { uint32_t u = xkb_state_key_get_utf32(wl->xks, raw + 8); ch = u >= 32 && u != 127 && u < 0x110000 ? (int)u : 0; }
                else ch = key_char(key, mods & MM_MOD_SHIFT);
            }
            wl->base.cb.key(wl->base.cb.user, &wl->base, i, key, mods, ch);
            return;
        }
}
static void k_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t, uint32_t key, uint32_t st)
{
    (void)k; (void)s; (void)t;
    mm_wl *wl = d;
    if (st != WL_KEYBOARD_KEY_STATE_PRESSED) {
        if (wl->rep_on && wl->rep_key == key) wl->rep_on = 0;
        return;
    }
    wl->rep_on = 0;
    key_deliver(wl, key);
    if (wl->rep_rate > 0 && wl->xkm && xkb_keymap_key_repeats(wl->xkm, key + 8)) {
        wl->rep_on = 1; wl->rep_key = key;
        wl->rep_next = mono_us() + (long long)wl->rep_delay * 1000;
    }
}
static void key_repeat_tick(mm_wl *wl)
{
    if (!wl->rep_on) return;
    long long now = mono_us();
    if (now < wl->rep_next) return;
    long long step = 1000000 / wl->rep_rate;
    wl->rep_next = wl->rep_next + step > now ? wl->rep_next + step : now + step;
    key_deliver(wl, wl->rep_key);
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t dep, uint32_t lat, uint32_t lck, uint32_t grp)
{
    (void)k; (void)s;
    mm_wl *wl = d;
    wl->mods = dep | lat;
    if (wl->xks) xkb_state_update_mask(wl->xks, dep, lat, lck, 0, 0, grp);
}
static void k_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay)
{
    (void)k;
    mm_wl *wl = d;
    wl->rep_rate = rate; wl->rep_delay = delay;
    if (rate <= 0) wl->rep_on = 0;
}
static const struct wl_keyboard_listener kbd_listener = { k_keymap, k_enter, k_leave, k_key, k_mods, k_repeat };
static unsigned wlb_modifiers(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    return (wl->mods & 1 ? MM_MOD_SHIFT : 0) | (wl->mods & 4 ? MM_MOD_CTRL : 0) | (wl->mods & 8 ? MM_MOD_ALT : 0);
}
static void seat_caps(void *d, struct wl_seat *s, uint32_t caps)
{
    mm_wl *wl = d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !wl->ptr) {
        wl->ptr = wl_seat_get_pointer(s);
        wl_pointer_add_listener(wl->ptr, &ptr_listener, wl);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !wl->kbd) {
        wl->kbd = wl_seat_get_keyboard(s);
        wl_keyboard_add_listener(wl->kbd, &kbd_listener, wl);
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }
static const struct wl_seat_listener seat_listener = { seat_caps, seat_name };
static void rel_motion(void *d, struct zwp_relative_pointer_v1 *rp, uint32_t hi, uint32_t lo,
                       wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t ux, wl_fixed_t uy)
{
    (void)rp; (void)hi; (void)lo; (void)ux; (void)uy;
    mm_wl *wl = d;
    for (int i = 0; i < MM_WS_MAX_WIN; i++) {
        mm_win *w = &wl->win[i];
        if (!w->open || !w->layer || !w->drag) continue;
        wl->rel_fx += wl_fixed_to_double(dx); wl->rel_fy += wl_fixed_to_double(dy);
        int mx = (int)wl->rel_fx, my = (int)wl->rel_fy;
        if (!mx && !my) return;
        wl->rel_fx -= mx; wl->rel_fy -= my;
        wl->above_x[i] += mx; wl->above_y[i] += my;
        layer_place(wl, w);
        wl_surface_commit(w->surf);
        return;
    }
    wl->rel_fx = wl->rel_fy = 0;
}
static const struct zwp_relative_pointer_v1_listener rel_listener = { rel_motion };
static void out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sp, const char *mk, const char *md, int32_t tr)
{ (void)d; (void)o; (void)x; (void)y; (void)pw; (void)ph; (void)sp; (void)mk; (void)md; (void)tr; }
static void out_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t r)
{
    (void)o; (void)r;
    mm_wl *wl = d;
    if (flags & WL_OUTPUT_MODE_CURRENT) { wl->out_w = w; wl->out_h = h; }
}
static void out_done(void *d, struct wl_output *o)
{
    (void)o;
    mm_wl *wl = d;
    if (wl->out_scale > 1 && wl->out_w > 0) { wl->out_w /= wl->out_scale; wl->out_h /= wl->out_scale; wl->out_scale = 1; }
}
static void out_scale(void *d, struct wl_output *o, int32_t f) { (void)o; ((mm_wl *)d)->out_scale = f; }
static const struct wl_output_listener out_listener = { .geometry = out_geometry, .mode = out_mode, .done = out_done, .scale = out_scale };
static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
    mm_wl *wl = d;
#ifdef MMJB_LAYER_SHELL
    if (!strcmp(iface, zwlr_layer_shell_v1_interface.name) && !wl->layer_shell) {
        wl->layer_ver = ver < 4 ? ver : 4;
        wl->layer_shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, wl->layer_ver);
        return;
    }
#endif
    if (!strcmp(iface, zwp_relative_pointer_manager_v1_interface.name) && !wl->relman) {
        wl->relman = wl_registry_bind(r, name, &zwp_relative_pointer_manager_v1_interface, 1);
        return;
    }
    if (!strcmp(iface, wl_output_interface.name) && !wl->out) {
        wl->out = wl_registry_bind(r, name, &wl_output_interface, ver < 2 ? ver : 2);
        wl_output_add_listener(wl->out, &out_listener, wl);
        return;
    }
    if (!strcmp(iface, wp_viewporter_interface.name))
        wl->viewporter = wl_registry_bind(r, name, &wp_viewporter_interface, 1);
    else if (!strcmp(iface, wl_subcompositor_interface.name))
        wl->subcomp = wl_registry_bind(r, name, &wl_subcompositor_interface, 1);
    else if (!strcmp(iface, wl_compositor_interface.name))
        wl->comp = wl_registry_bind(r, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, wl_shm_interface.name))
        wl->shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        wl->wm = wl_registry_bind(r, name, &xdg_wm_base_interface, ver < 4 ? ver : 4);
        xdg_wm_base_add_listener(wl->wm, &wm_listener, wl);
    } else if (!strcmp(iface, wl_seat_interface.name) && !wl->seat) {
        wl->seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
        wl_seat_add_listener(wl->seat, &seat_listener, wl);
    } else if (!strcmp(iface, wl_data_device_manager_interface.name) && !wl->ddm) {
        wl->ddm = wl_registry_bind(r, name, &wl_data_device_manager_interface, ver < 3 ? ver : 3);
    } else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name))
        wl->decoman = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
    else if (!strcmp(iface, wp_cursor_shape_manager_v1_interface.name) && !wl->cshape_mgr)
        wl->cshape_mgr = wl_registry_bind(r, name, &wp_cursor_shape_manager_v1_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };
static const mm_ws_ops wl_ops;
mm_ws *mm_ws_wayland_open(int w, int h, const char *title, const char *app_id, mm_ws_callbacks cb)
{
    mm_wl *wl = calloc(1, sizeof *wl);
    if (wl) { wl->rep_rate = 25; wl->rep_delay = 600; }
    wl->base.ops = &wl_ops;
    wl->base.cb = cb; wl->app_id = app_id;
    wl->dpy = wl_display_connect(NULL);
    if (!wl->dpy) { free(wl); return NULL; }
    wl->reg = wl_display_get_registry(wl->dpy);
    wl_registry_add_listener(wl->reg, &reg_listener, wl);
    wl_display_roundtrip(wl->dpy);
    if (!wl->comp || !wl->shm || !wl->wm) {
        fprintf(stderr, "mfmb: compositor lacks wl_compositor/wl_shm/xdg_wm_base\n");
        wlb_destroy(&wl->base);
        return NULL;
    }
    clip_device(wl);
    const char *csize = getenv("XCURSOR_SIZE");
    wl->ctheme = wl_cursor_theme_load(getenv("XCURSOR_THEME"), csize ? atoi(csize) : 24, wl->shm);
    wl->csurf = wl_compositor_create_surface(wl->comp);
    cursor_probe(wl);
    if (wlb_win_open(&wl->base, 0, w, h, title)) { wlb_destroy(&wl->base); return NULL; }
    return &wl->base;
}
static int wlb_loop_prepare(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    for (int i = 0; i < MM_WS_MAX_WIN; i++)
        if (wl->win[i].open && wl->win[i].dirty) win_draw(&wl->win[i]);
    while (wl_display_prepare_read(wl->dpy) != 0)
        wl_display_dispatch_pending(wl->dpy);
    wl_display_flush(wl->dpy);
    if (wl->rep_on && (!wl->base.wake_us || wl->rep_next < wl->base.wake_us)) wl->base.wake_us = wl->rep_next;
    return wl_display_get_fd(wl->dpy);
}
static int wlb_loop_dispatch(mm_ws *ws_, int readable)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (readable) {
        if (wl_display_read_events(wl->dpy) < 0) return -1;
    } else wl_display_cancel_read(wl->dpy);
    if (wl_display_dispatch_pending(wl->dpy) < 0) return -1;
    key_repeat_tick(wl);
    return 0;
}
static void wlb_vis_close(mm_ws *ws_);
static void wlb_destroy(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    if (!wl) return;
    wlb_popup_close(&wl->base, 0);
    for (int i = MM_WS_MAX_WIN - 1; i >= 0; i--) wlb_win_close(&wl->base, i);
    if (wl->csurf) wl_surface_destroy(wl->csurf);
    if (wl->ctheme) wl_cursor_theme_destroy(wl->ctheme);
    if (wl->xks) xkb_state_unref(wl->xks);
    if (wl->xkm) xkb_keymap_unref(wl->xkm);
    if (wl->xkb) xkb_context_unref(wl->xkb);
    if (wl->cshape_dev) wp_cursor_shape_device_v1_destroy(wl->cshape_dev);
    if (wl->cshape_mgr) wp_cursor_shape_manager_v1_destroy(wl->cshape_mgr);
    if (wl->ptr) wl_pointer_destroy(wl->ptr);
    if (wl->dpy) wl_display_disconnect(wl->dpy);
    free(wl);
}
typedef struct { struct wl_buffer *buf; uint32_t *px; size_t size; int w, h, busy; } vis_buf;
struct mm_wl_vis {
    struct wl_surface *surf;
    struct wl_subsurface *sub;
    struct wp_viewport *vp;
    vis_buf b[3];
    vis_buf *cur;
    struct wl_callback *frame;
    int parent, dw, dh;
    void (*done)(void *user, mm_ws *ws);
    mm_wl *wl;
};
static void vbuf_release(void *d, struct wl_buffer *b) { (void)b; ((vis_buf *)d)->busy = 0; }
static const struct wl_buffer_listener vbuf_listener = { vbuf_release };
static void vbuf_free(vis_buf *b)
{
    if (b->buf) wl_buffer_destroy(b->buf);
    if (b->px) munmap(b->px, b->size);
    memset(b, 0, sizeof *b);
}
static void vis_frame_done(void *d, struct wl_callback *cb, uint32_t t)
{
    (void)t;
    struct mm_wl_vis *v = d;
    wl_callback_destroy(cb);
    v->frame = NULL;
    if (v->done) v->done(v->wl->base.cb.user, &v->wl->base);
}
static const struct wl_callback_listener vis_frame_listener = { vis_frame_done };
static int vis_parent(mm_wl *wl) { return wl->vis ? wl->vis->parent : -1; }
static int wlb_vis_supported(mm_ws *ws_) { mm_wl *wl = (mm_wl *)ws_; return wl->viewporter && wl->subcomp; }
static int wlb_vis_open(mm_ws *ws_, int parent, void (*done)(void *user, mm_ws *ws))
{
    mm_wl *wl = (mm_wl *)ws_;
    if (!wlb_vis_supported(&wl->base) || parent < 0 || parent >= MM_WS_MAX_WIN || !wl->win[parent].open) return -1;
    if (wl->vis && wl->vis->parent == parent) { wl->vis->done = done; return 0; }
    wlb_vis_close(&wl->base);
    struct mm_wl_vis *v = calloc(1, sizeof *v);
    if (!v) return -1;
    v->wl = wl; v->parent = parent; v->done = done;
    v->surf = wl_compositor_create_surface(wl->comp);
    v->sub = wl_subcompositor_get_subsurface(wl->subcomp, v->surf, wl->win[parent].surf);
    wl_subsurface_set_desync(v->sub);
    wl_subsurface_place_above(v->sub, wl->win[parent].surf);
    v->vp = wp_viewporter_get_viewport(wl->viewporter, v->surf);
    struct wl_region *none = wl_compositor_create_region(wl->comp);
    wl_surface_set_input_region(v->surf, none);
    wl_region_destroy(none);
    wl->vis = v;
    return 1;
}
static void wlb_vis_close(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    struct mm_wl_vis *v = wl->vis;
    if (!v) return;
    if (v->frame) wl_callback_destroy(v->frame);
    for (int i = 0; i < 3; i++) vbuf_free(&v->b[i]);
    wp_viewport_destroy(v->vp);
    wl_subsurface_destroy(v->sub);
    wl_surface_destroy(v->surf);
    if (wl->win[v->parent].open) wl_surface_commit(wl->win[v->parent].surf);
    free(v);
    wl->vis = NULL;
    wl_display_flush(wl->dpy);
}
static void wlb_vis_place(mm_ws *ws_, int x, int y, int w, int h)
{
    mm_wl *wl = (mm_wl *)ws_;
    struct mm_wl_vis *v = wl->vis;
    if (!v || w <= 0 || h <= 0) return;
    mm_win *pw = &wl->win[v->parent];
    wl_subsurface_set_position(v->sub, x, y + pw->csd);
    v->dw = w; v->dh = h;
    wl_surface_commit(pw->surf);
}
static int wlb_vis_ready(mm_ws *ws_) { mm_wl *wl = (mm_wl *)ws_; return wl->vis && !wl->vis->frame && wl->vis->dw > 0; }
static uint32_t *wlb_vis_buffer(mm_ws *ws_, int w, int h)
{
    mm_wl *wl = (mm_wl *)ws_;
    struct mm_wl_vis *v = wl->vis;
    if (!v || w <= 0 || h <= 0) return NULL;
    vis_buf *f = NULL;
    for (int i = 0; i < 3 && !f; i++) if (!v->b[i].busy && v->b[i].w == w && v->b[i].h == h) f = &v->b[i];
    for (int i = 0; i < 3 && !f; i++) if (!v->b[i].busy) {
        f = &v->b[i];
        vbuf_free(f);
        size_t size = (size_t)w * h * 4;
        int fd = memfd_create("mfmb-vis", MFD_CLOEXEC);
        if (fd < 0 || ftruncate(fd, (off_t)size)) { if (fd >= 0) close(fd); return NULL; }
        f->px = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (f->px == MAP_FAILED) { f->px = NULL; close(fd); return NULL; }
        struct wl_shm_pool *pool = wl_shm_create_pool(wl->shm, fd, (int32_t)size);
        f->buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
        close(fd);
        wl_buffer_add_listener(f->buf, &vbuf_listener, f);
        f->size = size; f->w = w; f->h = h;
    }
    v->cur = f;
    return f ? f->px : NULL;
}
static int wlb_vis_commit(mm_ws *ws_)
{
    mm_wl *wl = (mm_wl *)ws_;
    struct mm_wl_vis *v = wl->vis;
    if (!v || !v->cur) return -1;
    vis_buf *f = v->cur;
    v->cur = NULL;
    wl_surface_attach(v->surf, f->buf, 0, 0);
    wp_viewport_set_destination(v->vp, v->dw, v->dh);
    wl_surface_damage_buffer(v->surf, 0, 0, f->w, f->h);
    v->frame = wl_surface_frame(v->surf);
    wl_callback_add_listener(v->frame, &vis_frame_listener, v);
    wl_surface_commit(v->surf);
    f->busy = 1;
    wl_display_flush(wl->dpy);
    return 0;
}
static int wlb_positions(mm_ws *ws) { (void)ws; return 0; }
static int wlb_win_rect(mm_ws *ws, int win, mm_rect *r) { (void)ws; (void)win; (void)r; return 0; }
static void wlb_win_place(mm_ws *ws, int win, int x, int y) { (void)ws; (void)win; (void)x; (void)y; }
static int wlb_pointer_root(mm_ws *ws, int *x, int *y) { (void)ws; (void)x; (void)y; return 0; }
static int wlb_work_area(mm_ws *ws, int x, int y, mm_rect *r) { (void)ws; (void)x; (void)y; (void)r; return 0; }
static void wlb_restack(mm_ws *ws, const int *wins, int n) { (void)ws; (void)wins; (void)n; }
static void wlb_set_owned(mm_ws *ws, int win, int on) { (void)ws; (void)win; (void)on; }
static const mm_ws_ops wl_ops = {
    "wayland",
#define OP(r,n,p,a) wlb_ ##n,
#define OPV(r,n,p,a) wlb_ ##n,
#include "ws_ops.def"
#undef OP
#undef OPV
};
