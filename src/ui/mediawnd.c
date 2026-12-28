#include "mediawnd.h"
#include "controls.h"
#include "mainwnd.h"
#include "../gfx/region.h"
#include "../skin/ini.h"
#include <stdlib.h>
#include <string.h>
#define SEC(v) ((v)->section ? (v)->section : "MMJBArt")
static const mm_canvas *wide(mm_theme *t, const char *key)
{
    return mm_theme_bitmap(t, mm_ini_get(mm_theme_ini(t), "MMJB_WideDefaults", key));
}
void mm_mediawnd_min_size(mm_theme *t, int *w, int *h)
{
    (void)t;
    *w = 200;
    *h = 200;
}
static int art_margin(mm_theme *t, const char *key, int def)
{
    int r = mm_theme_ui_int(t, "MMJBArt", key);
    return r == MM_THEME_NOINT ? def : r;
}
mm_rect mm_mediawnd_content(const mm_mediawnd *v)
{
    const mm_ini *ini = mm_theme_ini(v->theme);
    int l, t, r, b;
    if (v->section && !strcmp(v->section, "MMJBWelcome")) {
        l = mm_ini_int(ini, "MMJBWelcome", "MarginLeft", 15); t = mm_ini_int(ini, "MMJBWelcome", "MarginTop", 15);
        r = mm_ini_int(ini, "MMJBWelcome", "MarginRight", 15); b = mm_ini_int(ini, "MMJBWelcome", "MarginBottom", 15);
    } else {
        l = art_margin(v->theme, "MarginLeft", 10); t = art_margin(v->theme, "MarginTop", 30);
        r = art_margin(v->theme, "MarginRight", 10); b = art_margin(v->theme, "MarginBottom", 10);
    }
    return mm_rect_ltrb(l, t, v->w - r, v->h - b);
}
#define CTL_W 32767
static int close_rect(mm_mediawnd *v, const char **id, mm_rect *rc, int *dx)
{
    *id = "GL_Close2Button";
    if (!mm_ctl_rect(v->theme, *id, CTL_W, v->h, rc)) {
        *id = "GL_CloseButton";
        if (!mm_ctl_rect(v->theme, *id, CTL_W, v->h, rc)) return 0;
    }
    *dx = v->w - mm_ini_int(mm_theme_ini(v->theme), "MMJB_WideDefaults", "CloseX", 11) - (rc->x + rc->w);
    rc->x += *dx;
    return 1;
}
static void frame(mm_mediawnd *v, mm_canvas *c)
{
    mm_theme *t = v->theme;
    int W = v->w, H = v->h;
    const mm_canvas *bg = wide(t, "BackgroundTile"), *T = wide(t, "TopBorderTile"), *B = wide(t, "BottomBorderTile"),
                    *L = wide(t, "LeftBorderTile"), *R = wide(t, "RightBorderTile"), *UL = wide(t, "LeftTopCornerTile"),
                    *UR = wide(t, "RightTopCornerTile"), *LL = wide(t, "LeftBottomCornerTile"), *LR = wide(t, "RightBottomCornerTile");
    const mm_canvas *const tiles[9] = { bg, L, R, T, B, UL, UR, LL, LR };
    int see_through = 0;
    for (int i = 0; i < 9; i++) if (tiles[i] && tiles[i]->alpha) see_through = 1;
    if (!see_through)
        mm_fill(c, (mm_rect){ 0, 0, W, H }, mm_theme_color(t, "MMJB_WideDefaults", "BackColor", mm_rgb(181, 181, 181)));
    mm_frame_draw_ov(c, (mm_rect){ 0, 0, W, H }, tiles, mm_ini_int(mm_theme_ini(t), "MMJB_WideDefaults", "CornerOverlap", 0));
    int xy[2];
    const char *lxy = mm_ini_get(mm_theme_ini(t), SEC(v), "LabelXY");
    const mm_canvas *lab = lxy && *lxy ? mm_theme_bitmap(t, v->label ? v->label : "artlabel.bmp") : NULL;
    if (lab && mm_ini_ints(mm_theme_ini(t), SEC(v), "LabelXY", xy, 2) == 2) mm_blit(c, xy[0], xy[1], lab, 0, 0, lab->w, lab->h);
    const char *id;
    mm_rect rc;
    int dx;
    if (close_rect(v, &id, &rc, &dx)) {
        int rows = mm_theme_control_rows(id);
        int row = v->press_close ? 1 : v->hover_close ? (rows >= 4 ? 3 : 2) : 0;
        if (rows >= 4 && v->press_close) row = 2;
        mm_draw_pushbtn(c, t, id, (mm_rect){ dx, 0, CTL_W, H }, row);
    }
}
struct media_arg { mm_mediawnd *v; mm_media *media; };
static void media_content(void *u, mm_canvas *c, mm_rect cr)
{
    struct media_arg *a = u;
    const char *hi = mm_ini_get(mm_theme_ini(a->v->theme), "MMJB_WideDefaults", "ArtBitmapHiRes");
    const mm_canvas *idle = hi && *hi ? mm_theme_bitmap(a->v->theme, hi) : NULL;
    if (!idle) idle = mm_theme_bitmap(a->v->theme, mm_ini_get(mm_theme_ini(a->v->theme), "MMJB_WideDefaults", "ArtBitmap"));
    mm_media_render(a->media, c, cr, idle);
}
void mm_mediawnd_render(mm_mediawnd *v, mm_canvas *c, mm_media *media)
{
    struct media_arg a = { v, media };
    mm_mediawnd_render_with(v, c, media_content, &a);
}
void mm_mediawnd_render_with(mm_mediawnd *v, mm_canvas *c, void (*fn)(void *u, mm_canvas *c, mm_rect r), void *u)
{
    mm_canvas tmp;
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, 0);
    if (mm_canvas_init(&tmp, v->w, v->h)) return;
    frame(v, &tmp);
    mm_rect cr = mm_mediawnd_content(v);
    if (cr.w > 0 && cr.h > 0) fn(u, &tmp, cr);
    mm_poly p = { 0 };
    mm_build_region(v->theme, "MMJB_WideDefaults", v->w, v->h, wide(v->theme, "RightTopCornerTile"),
                    wide(v->theme, "RightBottomCornerTile"), 0, &p);
    mm_blit_poly(c, 0, 0, &tmp, &p);
    mm_poly_free(&p);
    mm_canvas_free(&tmp);
}
unsigned mm_mediawnd_edges(const mm_mediawnd *v, int x, int y)
{
    const char *id;
    mm_rect rc;
    int dx;
    if (close_rect((mm_mediawnd *)v, &id, &rc, &dx) && x >= rc.x && y >= rc.y && x < rc.x + rc.w && y < rc.y + rc.h) return 0;
    if (x < 0 || y < 0 || x >= v->w || y >= v->h) return 0;
    const mm_canvas *g = wide(v->theme, "RightBottomCornerTile");
    int gw = g ? g->w : 16, gh = g ? g->h : 16;
    unsigned e = 0;
    if (x >= v->w - gw && y >= v->h - gh) return 2 | 8;
    if (y < 4) e |= 1;
    if (y >= v->h - 4) e |= 2;
    if (x < 4) e |= 4;
    if (x >= v->w - 4) e |= 8;
    return e;
}
int mm_mediawnd_pointer(mm_mediawnd *v, int kind, int x, int y)
{
    const char *id;
    mm_rect rc;
    int dx;
    int in = close_rect(v, &id, &rc, &dx) && x >= rc.x && y >= rc.y && x < rc.x + rc.w && y < rc.y + rc.h;
    switch (kind) {
    case 0:
        if (in != v->hover_close) { v->hover_close = in; return MM_MW_REDRAW; }
        return MM_MW_NONE;
    case 1:
        if (in) { v->press_close = 1; return MM_MW_REDRAW; }
        {
            unsigned e = mm_mediawnd_edges(v, x, y);
            if (e) { v->resize_edges = e; return MM_MW_RESIZE; }
        }
        return MM_MW_MOVE;
    case 2:
        if (v->press_close) { v->press_close = 0; return in ? MM_MW_CLOSE : MM_MW_REDRAW; }
        return MM_MW_NONE;
    case 3:
        if (v->hover_close || v->press_close) { v->hover_close = v->press_close = 0; return MM_MW_REDRAW; }
        return MM_MW_NONE;
    }
    return MM_MW_NONE;
}
