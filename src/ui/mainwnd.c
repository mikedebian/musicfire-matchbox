#include "mainwnd.h"
#include <linux/input-event-codes.h>
#include "libgrid.h"
#include "dialog.h"
#include <math.h>
#include <time.h>
#include <stdlib.h>
#include "../app/settings.h"
#include "controls.h"
#include "../gfx/region.h"
#include "../gfx/text.h"
#include "../platform/window.h"
#include "../app/portdev.h"
#include "../app/dsp.h"
#include <stdio.h>
#include <string.h>
typedef struct {
    const mm_canvas *bg, *L, *R, *T, *B, *UL, *UR, *LL, *LR;
    int ov;
} frame_tiles;
static int g_ox, g_oy, g_win;
static void add_el(mm_mainwnd *m, mm_rect r, const char *id, mm_el_kind k, mm_action a, int arg)
{
    if (m->nels >= (int)(sizeof m->els / sizeof m->els[0])) return;
    mm_el *e = &m->els[m->nels++];
    e->r = (mm_rect){ r.x + g_ox, r.y + g_oy, r.w, r.h };
    snprintf(e->id, sizeof e->id, "%s", id);
    e->kind = k; e->act = a; e->arg = arg; e->win = g_win;
}
static int btn_row(mm_mainwnd *m, const char *id, int checked)
{
    int rows = mm_theme_control_rows(id);
    int pressed = m->press[0] && !strcmp(m->press, id) && m->press_inside;
    int hover = !m->press[0] && !strcmp(m->hover, id);
    if (rows >= 4) return pressed ? 2 : hover ? 3 : checked ? 1 : 0;
    if (rows == 3) return pressed ? 1 : hover ? 2 : 0;
    return 0;
}
static int tab_row(mm_mainwnd *m, const char *group, const char *id, int selected)
{
    int rows = mm_theme_control_rows(id);
    if (selected)
        return mm_ini_int(mm_theme_ini(m->theme), group, "ResetAll", 0) == 1 || rows < 2 ? 0 : 1;
    int under = m->press[0] ? (!strcmp(m->press, id) && m->press_inside) : !strcmp(m->hover, id);
    return under && rows >= 4 ? 3 : 0;
}
static void draw_and_register(mm_mainwnd *m, mm_canvas *c, const char *id, mm_rect win,
                              mm_place pl, int row, mm_action act, int arg)
{
    mm_rect r;
    if (!mm_ctl_rect_ex(m->theme, id, win.w, win.h, pl, &r)) return;
    if (!mm_draw_pushbtn_ex(c, m->theme, id, win, row, pl)) return;
    r.x += win.x; r.y += win.y;
    add_el(m, r, id, MM_EL_BUTTON, act, arg);
}
static void button(mm_mainwnd *m, mm_canvas *c, const char *id, mm_rect win, mm_place pl,
                   int checked, mm_action act, int arg)
{
    draw_and_register(m, c, id, win, pl, btn_row(m, id, checked), act, arg);
}
static void draw_tab(mm_mainwnd *m, mm_canvas *c, const char *group, const char *id, mm_rect win,
                mm_place pl, int selected, mm_action act, int arg)
{
    draw_and_register(m, c, id, win, pl, tab_row(m, group, id, selected), act, arg);
}
static void textbutton(mm_mainwnd *m, mm_canvas *c, const char *id, mm_rect win, const char *text, mm_rect r)
{
    if (r.w <= 0 || r.h <= 0) return;
    int pressed = (!strcmp(m->press, id) && m->press_inside) ||
                  (m->nmenus > 0 && !strcmp(m->menu_heading, id));
    int hover = !m->press[0] && !m->nmenus && !strcmp(m->hover, id);
    r.x += win.x; r.y += win.y;
    mm_draw_textbtn_at(c, m->theme, id, r, text, pressed ? 2 : hover ? 1 : 0);
    static const struct { const char *id; int res; } bar[] = {
        { "PL_FileButton", 299 }, { "PL_EditButton", 300 }, { "PL_ViewButton", 301 },
        { "PL_OptionsButton", 105 }, { "PL_HelpButton", 121 } };
    int res = 0;
    for (size_t k = 0; k < sizeof bar / sizeof bar[0]; k++) if (!strcmp(bar[k].id, id)) res = bar[k].res;
    add_el(m, r, id, MM_EL_TEXT, res ? MM_ACT_MENU : MM_ACT_NONE, res);
}
static const mm_el *find_el_sl(const mm_mainwnd *m, int i);
static const char *sl_sec[MM_SL_COUNT] = { "PL_Volume", "PL_Progress", "PLSML_Volume", "PLSML_Progress" };
static int sl_levels(mm_mainwnd *m, int i);
static void slider(mm_mainwnd *m, mm_canvas *c, int i, mm_rect win)
{
    mm_slider *s = &m->sl[i];
    mm_rect k, bar;
    if (!mm_ctl_rect(m->theme, sl_sec[i], win.w, win.h, &bar)) return;
    mm_draw_slider(c, m->theme, sl_sec[i], win, s->level, sl_levels(m, i), s->valid ? s->state : -1, &k);
    s->knob = s->valid ? (mm_rect){ k.x + g_ox, k.y + g_oy, k.w, k.h } : (mm_rect){ 0, 0, 0, 0 };
    s->win = g_win;
    bar.x += win.x; bar.y += win.y;
    add_el(m, bar, sl_sec[i], MM_EL_SLIDER, MM_ACT_NONE, i);
}
static int sl_levels(mm_mainwnd *m, int i) { (void)m; return i == MM_SL_PROGRESS || i == MM_SL_SMALL_PROGRESS ? 1000 : 100; }
static void sl_set(mm_mainwnd *m, int i, int level)
{
    int nl = sl_levels(m, i);
    if (level > nl) level = nl;
    if (level < 0) level = 0;
    m->sl[i].level = level;
    m->sl[i].valid = 1;
    if (i == MM_SL_VOLUME || i == MM_SL_SMALL_VOLUME) {
        m->volume = nl > 0 ? (double)level / nl : 0;
        int o = i == MM_SL_VOLUME ? MM_SL_SMALL_VOLUME : MM_SL_VOLUME;
        m->sl[o].level = level;
        m->vol_changed = 1;
    } else {
        int o = i == MM_SL_PROGRESS ? MM_SL_SMALL_PROGRESS : MM_SL_PROGRESS;
        m->sl[o].level = level; m->sl[o].valid = 1;
    }
}
static int in_rect(mm_rect r, int x, int y) { return r.w > 0 && x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
static void sl_down(mm_mainwnd *m, int i, int x, int y)
{
    mm_slider *s = &m->sl[i];
    mm_rect k = s->knob;
    if (!s->valid) {
        const mm_el *e = find_el_sl(m, i);
        k = (mm_rect){ e ? e->r.x : 0, e ? e->r.y : 0, 0, 0 };
    }
    if (in_rect(s->knob, x, y)) { s->armed = 1; s->state = 1; m->sl_active = i; return; }
    mm_slider_geom g;
    int vert = mm_slider_geom_get(m->theme, sl_sec[i], &g) && g.vert;
    if (vert) {
        if (y > k.y + k.h) sl_set(m, i, s->level - 1);
        else if (y < k.y) sl_set(m, i, s->level + 1);
    } else {
        if (x > k.x + k.w) sl_set(m, i, s->level + 1);
        else if (x < k.x) sl_set(m, i, s->level - 1);
    }
}
static void sl_move(mm_mainwnd *m, int i, int x, int y, int button)
{
    mm_slider *s = &m->sl[i];
    const mm_el *e = find_el_sl(m, i);
    if (!button) s->state = in_rect(s->knob, x, y) ? 2 : 0;
    if (s->armed && e) {
        mm_slider_geom g;
        if (mm_slider_geom_get(m->theme, sl_sec[i], &g)) {
            int p = g.vert ? y - e->r.y : x - e->r.x;
            sl_set(m, i, mm_slider_drag_level(p, g.min, g.max, sl_levels(m, i)));
        }
    }
}
static void sl_up(mm_mainwnd *m, int i, int x, int y)
{
    m->sl[i].armed = 0;
    m->sl_active = -1;
    sl_move(m, i, x, y, 0);
}
static void draw_frame(mm_canvas *c, mm_rect r, const frame_tiles *f);
void mm_frame_draw_ov(mm_canvas *c, mm_rect r, const mm_canvas *const tiles[9], int ov)
{
    frame_tiles f = { tiles[0], tiles[1], tiles[2], tiles[3], tiles[4], tiles[5], tiles[6], tiles[7], tiles[8], ov };
    draw_frame(c, r, &f);
}
static void draw_frame(mm_canvas *c, mm_rect r, const frame_tiles *f)
{
    int x1 = r.x + r.w, y1 = r.y + r.h;
    const mm_canvas *all[9] = { f->bg, f->L, f->R, f->T, f->B, f->UL, f->UR, f->LL, f->LR };
    int see_through = 0;
    for (int i = 1; i < 9; i++) if (all[i] && all[i]->alpha) see_through = 1;
    if (see_through) {
        int lw = f->L ? f->L->w : 0, rw = f->R ? f->R->w : 0, th = f->T ? f->T->h : 0, bh = f->B ? f->B->h : 0;
        int ulw = f->UL ? f->UL->w : 0, ulh = f->UL ? f->UL->h : 0, urw = f->UR ? f->UR->w : 0, urh = f->UR ? f->UR->h : 0;
        int llw = f->LL ? f->LL->w : 0, llh = f->LL ? f->LL->h : 0, lrw = f->LR ? f->LR->w : 0, lrh = f->LR ? f->LR->h : 0;
        if (f->bg) mm_tile(c, mm_rect_ltrb(r.x + lw, r.y + th, x1 - rw, y1 - bh), f->bg);
        int ovt = f->ov < urw ? f->ov : urw, ovb = f->ov < lrw ? f->ov : lrw;
        if (f->T) mm_tile(c, mm_rect_ltrb(r.x + ulw, r.y, x1 - urw + ovt, r.y + th), f->T);
        if (f->B) mm_tile(c, mm_rect_ltrb(r.x + llw, y1 - bh, x1 - lrw + ovb, y1), f->B);
        if (f->R) mm_tile(c, mm_rect_ltrb(x1 - rw, r.y + urh, x1, y1 - lrh), f->R);
        if (f->L) mm_tile(c, mm_rect_ltrb(r.x, r.y + ulh, r.x + lw, y1 - llh), f->L);
        if (f->UR) mm_blit(c, x1 - urw, r.y, f->UR, 0, 0, urw, urh);
        if (f->LR) mm_blit(c, x1 - lrw, y1 - lrh, f->LR, 0, 0, lrw, lrh);
        if (f->UL) mm_blit(c, r.x, r.y, f->UL, 0, 0, ulw, ulh);
        if (f->LL) mm_blit(c, r.x, y1 - llh, f->LL, 0, 0, llw, llh);
        return;
    }
    if (f->bg) mm_tile(c, r, f->bg);
    if (f->T) mm_tile(c, mm_rect_ltrb(r.x, r.y, x1, r.y + f->T->h), f->T);
    if (f->B) mm_tile(c, mm_rect_ltrb(r.x, y1 - f->B->h, x1, y1), f->B);
    if (f->R) mm_tile(c, mm_rect_ltrb(x1 - f->R->w, r.y, x1, y1), f->R);
    if (f->L) mm_tile(c, mm_rect_ltrb(r.x, r.y, r.x + f->L->w, y1), f->L);
    if (f->UR) mm_blit(c, x1 - f->UR->w, r.y, f->UR, 0, 0, f->UR->w, f->UR->h);
    if (f->LR) mm_blit(c, x1 - f->LR->w, y1 - f->LR->h, f->LR, 0, 0, f->LR->w, f->LR->h);
    if (f->UL) mm_blit(c, r.x, r.y, f->UL, 0, 0, f->UL->w, f->UL->h);
    if (f->LL) mm_blit(c, r.x, y1 - f->LL->h, f->LL, 0, 0, f->LL->w, f->LL->h);
}
static const mm_canvas *key_tile(mm_theme *t, const char *key)
{
    return mm_theme_bitmap(t, mm_ini_get(mm_theme_ini(t), "MMJB_WideDefaults", key));
}
enum { SQ_LT = 1, SQ_RT = 2, SQ_RB = 4, SQ_LB = 8 };
void mm_build_region(mm_theme *t, const char *sec, int w, int h,
                         const mm_canvas *ur, const mm_canvas *lr, int square, mm_poly *p)
{
    static const char *keys[4] = { "LeftTopCornerRegion", "RightTopCornerRegion",
                                   "RightBottomCornerRegion", "LeftBottomCornerRegion" };
    static const int sq[4] = { SQ_LT, SQ_RT, SQ_RB, SQ_LB };
    int urw = ur ? ur->w : 0, lrw = lr ? lr->w : 0, lrh = lr ? lr->h : 0;
    int ox[4] = { 0, w - urw, w - lrw, 0 }, oy[4] = { 0, 0, h - lrh, h - lrh };
    int cx[4] = { 0, w, w, 0 }, cy[4] = { 0, 0, h, h };
    for (int k = 0; k < 4; k++) {
        int pts[128], n = 0;
        if (!(square & sq[k])) n = mm_theme_corner(t, sec, keys[k], pts, 64);
        if (n <= 0 || (n == 1 && pts[0] == -1 && pts[1] == -1)) {
            mm_poly_add(p, cx[k], cy[k]);
            continue;
        }
        for (int i = 0; i < n; i++) mm_poly_add(p, pts[2 * i] + ox[k], pts[2 * i + 1] + oy[k]);
    }
}
static void layout(mm_mainwnd *m)
{
    mm_theme *t = m->theme;
    const mm_ini *ini = mm_theme_ini(t);
    if (m->mode == MM_MODE_SMALL) {
        mm_rect sd;
        if (!mm_theme_dim(t, "MMJBPlayerSmall", &sd)) sd = (mm_rect){ 0, 0, 197, 109 };
        m->w = sd.w;
        m->h = sd.h;
        m->win_w[MM_WIN_MAIN] = m->w; m->win_h[MM_WIN_MAIN] = m->h; m->win_vis[MM_WIN_MAIN] = 1;
        m->win_vis[MM_WIN_PLAYLIST] = m->win_vis[MM_WIN_EXPANSION] = 0;
        return;
    }
    const mm_canvas *pbk = mm_theme_bitmap(t, mm_ini_get(ini, "MMJBPlayer", "BkgBmpFile"));
    mm_rect pd;
    if (!mm_theme_dim(t, "MMJBPlayer", &pd)) pd = (mm_rect){ 0, 0, 633, 165 };
    int pw = pbk ? pbk->w : 330, ph = pbk ? pbk->h : pd.h;
    m->player = (mm_rect){ 0, 0, pw, ph };
    int top = mm_ini_int(ini, "MMJBPlaylist", "TopOffset", 0);
    int bot = mm_ini_int(ini, "MMJBPlaylist", "BottomOffset", 0);
    int ovl = mm_ini_int(ini, "MMJBPlaylist", "PlayerOverlap", 0);
    if (top < 0) top = 0;
    if (bot < 0) bot = 0;
    int plx = pw - ovl;
    if (m->pl_w <= 0) m->pl_w = m->pl_size > 0 ? m->pl_size : pd.x + pd.w - plx;
    if (!m->pl_anim && m->pl_w > m->pl_min_w && m->pl_w < m->pl_drag_min_w) m->pl_w = m->pl_drag_min_w;
    int top_w = pw;
    m->pl_dock_x = plx; m->pl_dock_y = top;
    m->pl_fmin_w = pd.w - pw + ovl; m->pl_fmin_h = ph;
    if (m->pl_fmin_w < m->pl_min_w) m->pl_fmin_w = m->pl_min_w;
    int fms[2];
    if (!m->pl_fsized && mm_ini_ints(ini, "MMJBPlaylist", "FloatSize", fms, 2) == 2 && fms[0] > 0 && fms[1] > 0) {
        m->pl_fw = fms[0]; m->pl_fh = fms[1];
    } else if (!m->pl_fsized) { m->pl_fw = 400; m->pl_fh = 300; }
    if (mm_ini_ints(ini, "MMJBPlaylist", "FloatMinSize", fms, 2) == 2) {
        if (m->pl_fw < fms[0]) m->pl_fw = fms[0];
        if (m->pl_fh < fms[1]) m->pl_fh = fms[1];
    }
    if (m->split) {
        m->playlist = m->pl_docked ? (mm_rect){ 0, 0, m->pl_w, ph - top - bot } : (mm_rect){ 0, 0, m->pl_fw, m->pl_fh };
        m->expansion = (mm_rect){ 0, 0, m->exp_w, m->exp_h };
        m->w = pw; m->h = ph;
        m->win_w[MM_WIN_MAIN] = pw; m->win_h[MM_WIN_MAIN] = ph; m->win_vis[MM_WIN_MAIN] = 1;
        m->win_w[MM_WIN_PLAYLIST] = m->playlist.w; m->win_h[MM_WIN_PLAYLIST] = m->playlist.h; m->win_vis[MM_WIN_PLAYLIST] = 1;
        m->win_w[MM_WIN_EXPANSION] = m->exp_w; m->win_h[MM_WIN_EXPANSION] = m->exp_h; m->win_vis[MM_WIN_EXPANSION] = m->exp_visible;
        int closex = mm_ini_int(ini, "MMJBPlayer", "CloseX", mm_ini_int(ini, "MMJB_WideDefaults", "CloseX", 11));
        mm_rect c;
        m->gl_dx = mm_ctl_rect(t, "GL_CloseButton", pw, ph, &c) ? (pw - closex) - (c.x + c.w) : 0;
        return;
    }
    if (m->pl_docked) {
        m->playlist = (mm_rect){ plx, top, m->pl_w, ph - top - bot };
        top_w = m->playlist.x + m->playlist.w;
    } else {
        m->playlist = (mm_rect){ 0, 0, m->pl_fw, m->pl_fh };
    }
    int exp_in_main = m->exp_docked && m->exp_visible;
    m->expansion = (mm_rect){ 0, m->exp_docked ? ph : 0, m->exp_w, m->exp_h };
    m->w = exp_in_main && m->exp_w > top_w ? m->exp_w : top_w;
    m->h = exp_in_main ? ph + m->exp_h : ph;
    m->win_w[MM_WIN_MAIN] = m->w; m->win_h[MM_WIN_MAIN] = m->h; m->win_vis[MM_WIN_MAIN] = 1;
    m->win_w[MM_WIN_PLAYLIST] = m->pl_fw; m->win_h[MM_WIN_PLAYLIST] = m->pl_fh;
    m->win_vis[MM_WIN_PLAYLIST] = !m->pl_docked;
    m->win_w[MM_WIN_EXPANSION] = m->exp_w; m->win_h[MM_WIN_EXPANSION] = m->exp_h;
    m->win_vis[MM_WIN_EXPANSION] = !m->exp_docked && m->exp_visible;
    int closex = mm_ini_int(ini, "MMJBPlayer", "CloseX", mm_ini_int(ini, "MMJB_WideDefaults", "CloseX", 11));
    mm_rect c;
    m->gl_dx = mm_ctl_rect(t, "GL_CloseButton", pw, ph, &c) ? (pw - closex) - (c.x + c.w) : 0;
}
void mm_mainwnd_restyle(mm_mainwnd *m)
{
    mm_liststyle_get(m->theme, "Database", &m->ls_db);
    mm_liststyle_get(m->theme, "Playlist", &m->ls_pl);
    mm_libgrid_metrics(m->ls_db.rowh, mm_sb_width(m->theme), m->ls_db.font);
    mm_dlg_set_grid_pt(mm_text_size());
}
int mm_mainwnd_init(mm_mainwnd *m, mm_theme *t, int show_expansion)
{
    const mm_ini *ini = mm_theme_ini(t);
    const mm_canvas *fi = m->folder_icon, *fm = m->folder_mask,
                    *fh = m->folder_hot, *fhm = m->folder_hot_mask,
                    *ni = m->note_icon, *nm = m->note_mask, *ci = m->cd_icon, *cm = m->cd_mask;
    memset(m, 0, sizeof *m);
    m->folder_icon = fi; m->folder_mask = fm; m->folder_hot = fh; m->folder_hot_mask = fhm;
    m->note_icon = ni; m->note_mask = nm; m->cd_icon = ci; m->cd_mask = cm;
    m->theme = t;
    mm_mainwnd_restyle(m);
    m->sbw = mm_sb_width(t);
    m->mode = MM_MODE_FULL;
    for (int i = 0; i < MM_SL_COUNT; i++) m->sl[i] = (mm_slider){ 0 };
    m->sl_active = -1;
    m->volume = 0.5;
    m->sl[MM_SL_VOLUME].level = m->sl[MM_SL_SMALL_VOLUME].level = 50;
    m->sl[MM_SL_VOLUME].valid = m->sl[MM_SL_SMALL_VOLUME].valid = 1;
    m->cur_track = -1; m->click_row = -1; m->alt.cur = -1; m->pl_anchor = -1; m->pl_seen_cur = -2; m->pl_cursor = -1; m->radio_sel = -1; m->radio_follow = 1;
    m->exp_target_h = mm_ini_int(ini, "Expansion", "ExpHeight", 450);
    m->exp_min_h = mm_ini_int(ini, "Expansion", "MinHeight", 150);
    m->exp_min_w = mm_ini_int(ini, "Expansion", "MinX", 0);
    m->exp_step = 40;
    m->pl_step = 40;
    m->pl_timer = 30;
    m->pl_full_w = mm_ini_int(ini, "MMJBPlaylist", "PLWidth", 250);
    m->pl_min_w = mm_ini_int(ini, "MMJBPlaylist", "MinX", 0);
    m->pl_drag_min_w = mm_ini_int(ini, "MMJBPlaylist", "DragMinX", 0);
    if (m->pl_drag_min_w < m->pl_min_w) m->pl_drag_min_w = m->pl_min_w;
    m->db_view = 0x1fc;
    m->pl_docked = m->exp_docked = 1;
    m->pl_fw = 400; m->pl_fh = 300;
    m->exp_timer = 30;
    mm_rect pd;
    if (!mm_theme_dim(t, "MMJBPlayer", &pd)) pd = (mm_rect){ 0, 0, 633, 165 };
    m->exp_w = pd.w;
    if (m->exp_w < m->exp_min_w) m->exp_w = m->exp_min_w;
    m->page = MM_PAGE_LIBRARY;
    m->exp_visible = show_expansion;
    m->exp_h = m->exp_target_h;
    layout(m);
    return 0;
}
void mm_mainwnd_change_theme(mm_mainwnd *m, mm_theme *t)
{
    static mm_mainwnd old;
    old = *m;
    mm_mainwnd_init(m, t, old.exp_visible);
    m->mode = old.mode; m->page = old.page; m->db_view = old.db_view;
    m->pl_docked = old.pl_docked; m->exp_docked = old.exp_docked;
    m->pl_fw = old.pl_fw; m->pl_fh = old.pl_fh; m->pl_fsized = old.pl_fsized;
    m->exp_h = old.exp_h; m->exp_target_h = old.exp_target_h;
    m->sort_col = old.sort_col; m->sort_desc = old.sort_desc;
    m->on_top = old.on_top; m->repeat = old.repeat;
    m->tracks = old.tracks; m->ntracks = old.ntracks; m->cap_tracks = old.cap_tracks;
    m->alt = old.alt; m->pl_tab = old.pl_tab; m->play_list = old.play_list; m->repeat_cd = old.repeat_cd;
    m->recorder_visible = old.recorder_visible;
    memcpy(m->cd_status, old.cd_status, sizeof m->cd_status);
    m->cur_track = old.cur_track; m->playing = old.playing; m->paused = old.paused; m->pl_first = old.pl_first;
    memcpy(m->lcd_title, old.lcd_title, sizeof m->lcd_title); memcpy(m->lcd_artist, old.lcd_artist, sizeof m->lcd_artist);
    memcpy(m->colw, old.colw, sizeof m->colw);
    memcpy(m->lcd_time, old.lcd_time, sizeof m->lcd_time); memcpy(m->lcd_rate, old.lcd_rate, sizeof m->lcd_rate);
    for (int i = 0; i < MM_SL_COUNT; i++) {
        m->sl[i].level = old.sl[i].level;
        m->sl[i].valid = 1;
    }
    m->volume = old.volume;
    m->draw_media = old.draw_media; m->media_user = old.media_user; m->media_visible = old.media_visible;
    m->lg = old.lg; m->compositor_resize = old.compositor_resize; m->mods = old.mods;
    m->grid_focus = old.grid_focus; m->pl_focus = old.pl_focus;
    m->pl_cursor = old.pl_cursor; m->pl_anchor = old.pl_anchor;
    memcpy(m->skins, old.skins, sizeof m->skins); m->nskins = old.nskins; m->cur_skin = old.cur_skin;
    m->draw_page = old.draw_page; m->page_pointer = old.page_pointer; m->page_user = old.page_user;
    m->np_online = old.np_online; m->vis_running = old.vis_running;
    m->split = old.split;
    layout(m);
}
void mm_mainwnd_set_mode(mm_mainwnd *m, mm_mode mode)
{
    m->mode = mode;
    m->hover[0] = m->press[0] = 0;
    layout(m);
}
void mm_mainwnd_set_page(mm_mainwnd *m, int page, int animate)
{
    m->page = page;
    if (!m->exp_visible) {
        m->exp_visible = 1;
        m->exp_anim = animate ? 1 : 0;
        m->exp_h = animate ? (m->exp_min_h < m->exp_target_h ? m->exp_min_h : m->exp_target_h)
                           : m->exp_target_h;
    }
    layout(m);
}
static void render_player(mm_mainwnd *m, mm_canvas *c)
{
    mm_theme *t = m->theme;
    const mm_ini *ini = mm_theme_ini(t);
    mm_rect win = { 0, 0, c->w, c->h };
    mm_place pl0 = { 0, 0 };
    const mm_canvas *bk = mm_theme_bitmap(t, mm_ini_get(ini, "MMJBPlayer", "BkgBmpFile"));
    const mm_canvas *bku = m->pl_docked ? NULL : mm_theme_bitmap(t, mm_ini_get(ini, "MMJBPlayer", "PlaylistUndockedBkgBmpFile"));
    if (bku && bk && bku->w == bk->w && bku->h == bk->h) bk = bku;
    if (bk) mm_blit(c, 0, 0, bk, 0, 0, bk->w, bk->h);
    int ad[4];
    const mm_canvas *art = mm_theme_bitmap(t, mm_ini_get(ini, "MMJB_WideDefaults", "ArtBitmap"));
    if (mm_ini_ints(ini, "MMJBPlayer", "ArtDim", ad, 4) == 4) {
        mm_rect ar = mm_rect_ltrb(ad[0], ad[1], ad[2], ad[3]);
        if (m->draw_media) m->draw_media(m->media_user, c, ar, art);
        else if (art) mm_blit(c, ad[0], ad[1], art, 0, 0, ad[2] - ad[0], ad[3] - ad[1]);
    }
    mm_rect gw = { m->gl_dx, 0, c->w, c->h };
    button(m, c, "GL_IconizeButton", gw, pl0, 0, MM_ACT_MINIMIZE, 0);
    button(m, c, "GL_MinButton", gw, pl0, 0, MM_ACT_SMALL, 0);
    button(m, c, "GL_CloseButton", gw, pl0, 0, MM_ACT_CLOSE, 0);
    button(m, c, "PL_RecordButton", win, pl0, 0, MM_ACT_APP_CMD, 32789);
    button(m, c, "PL_DetachButton", win, pl0, 0, MM_ACT_APP_CMD, 32918);
    button(m, c, "PL_OEMButton", win, pl0, 0, MM_ACT_APP_CMD, 39901);
    button(m, c, "PL_InfoButton", win, pl0, 0, MM_ACT_APP_CMD, 39902);
    static const char *btns[] = {
        "PL_MMLogoButton", "PL_TunerButton", NULL };
    for (int i = 0; btns[i]; i++) button(m, c, btns[i], win, pl0, 0, MM_ACT_NONE, 0);
    button(m, c, "PL_PrevButton", win, pl0, 0, MM_ACT_PREV, 0);
    button(m, c, "PL_PlayButton", win, pl0, 0, MM_ACT_PLAY, 0);
    button(m, c, "PL_PauseButton", win, pl0, m->paused, MM_ACT_PAUSE, 0);
    button(m, c, "PL_StopButton", win, pl0, 0, MM_ACT_STOP, 0);
    button(m, c, "PL_NextButton", win, pl0, 0, MM_ACT_NEXT, 0);
    button(m, c, "PL_MediaLeftButton", win, pl0, 0, MM_ACT_MEDIA_LEFT, 0);
    button(m, c, "PL_MediaMiddleButton", win, pl0, 0, MM_ACT_APP_CMD, 33229);
    button(m, c, "PL_MediaRightButton", win, pl0, 0, MM_ACT_MEDIA_RIGHT, 0);
    {
        static const char *const ids[5] = { "PL_FileButton", "PL_EditButton", "PL_ViewButton", "PL_OptionsButton", "PL_HelpButton" };
        static const char *const caps[5] = { "File", "Edit", "View", "Options", "Help" };
        mm_rect mr[5];
        mm_menubar_layout(m->theme, win.w, win.h, ids, caps, 5, mr);
        for (int i = 0; i < 5; i++) textbutton(m, c, ids[i], win, caps[i], mr[i]);
    }
    slider(m, c, MM_SL_VOLUME, win);
    slider(m, c, MM_SL_PROGRESS, win);
    mm_draw_label(c, t, "PL_TrackName", win, m->lcd_title[0] ? m->lcd_title : "Ready.");
    mm_draw_label(c, t, "PL_Artist", win, m->lcd_artist[0] ? m->lcd_artist : NULL);
    mm_draw_label(c, t, "PL_TrackTime", win, m->lcd_time[0] ? m->lcd_time : NULL);
    mm_draw_label(c, t, "PL_EncodeRate", win, m->lcd_rate[0] ? m->lcd_rate : NULL);
    static const char *tabs[] = { "PL_MusicLibraryButton", "PL_RadioButton",
                                  "PL_GuideButton", "PL_TrackInfoButton", NULL };
    if (!(m->exp_visible && !m->exp_docked))
        for (int i = 0; tabs[i]; i++)
            draw_tab(m, c, "PL_Tabs", tabs[i], win, pl0, m->exp_visible && m->exp_anim >= 0 && m->page == i,
                MM_ACT_PAGE, i);
}
static void radio_rows(mm_mainwnd *m, mm_canvas *c, mm_rect list, mm_font *f, uint32_t fg, uint32_t hfg, uint32_t hbg)
{
    int rh = m->ls_pl.rowh, rows = rh > 0 ? list.h / rh : 0, n = m->nradio_rows;
    int sb = rows > 0 && n > rows;
    mm_rect body = list;
    if (sb) body.w -= m->sbw;
    m->pl_list = (mm_rect){ list.x + g_ox, list.y + g_oy, list.w, list.h }; m->pl_win = g_win; m->pl_vis = rows; m->pl_sb = sb;
    add_el(m, list, "#pl_list", MM_EL_PLIST, MM_ACT_NONE, 0);
    if (!n) {
        mm_liststyle_text(c, f, "Stations played on the Radio tab list their songs here.", (mm_rect){ list.x + 18, list.y, list.w - 18, rh },
                          MM_ALIGN_LEFT, fg, m->ls_pl.on ? &m->ls_pl : NULL);
        return;
    }
    if (m->radio_follow) m->radio_first = n - rows;
    if (m->radio_first > n - rows) m->radio_first = n - rows;
    if (m->radio_first < 0) m->radio_first = 0;
    for (int i = m->radio_first, k = 0; i < n && k < rows; i++, k++) {
        const mm_radio_row *rw = &m->radio_rows[i];
        mm_rect r = { body.x, body.y + k * rh, body.w, rh };
        int cur = i == m->radio_sel;
        if (m->ls_pl.on) {
            mm_liststyle_row(c, r, &m->ls_pl, i, cur);
            if (cur && !m->ls_pl.has_sel) mm_fill(c, r, hbg);
        } else if (cur) mm_fill(c, r, hbg);
        char txt[900];
        if (rw->artist[0]) snprintf(txt, sizeof txt, "%d  \"%s\" by %s  (%s, %s)", i + 1, rw->title, rw->artist, rw->station, rw->when);
        else snprintf(txt, sizeof txt, "%d  \"%s\"  (%s, %s)", i + 1, rw->title, rw->station, rw->when);
        mm_liststyle_text(c, f, txt, (mm_rect){ r.x + 18, r.y, r.w - 18, rh }, MM_ALIGN_LEFT, cur ? hfg : fg, m->ls_pl.on && !cur ? &m->ls_pl : NULL);
    }
    if (sb) {
        mm_rect sr = { list.x + list.w - m->sbw, list.y, m->sbw, list.h };
        if (mm_sb_skinned(m->theme)) mm_sb_draw(c, m->theme, sr, m->radio_first, n, rows, m->pl_sbhover, m->pl_sbdrag ? MM_SB_THUMB : m->pl_sbpress);
        else mm_draw_vscroll(c, sr, m->radio_first, n, rows);
    }
}
static void playlist_rows(mm_mainwnd *m, mm_canvas *c, mm_rect list)
{
    mm_theme *t = m->theme;
    const char *sec = "MMJB_WideDefaults";
    uint32_t fg = mm_theme_color(t, sec, "TextColor", mm_rgb(0, 0, 0));
    uint32_t hfg = mm_theme_color(t, sec, "HighLightTextColor", mm_rgb(255, 255, 255));
    uint32_t hbg = mm_theme_color(t, sec, "HighLightTextBackColor", mm_rgb(0, 0, 128));
    mm_font *f = mm_font_get(m->ls_pl.font);
    int rh = m->ls_pl.rowh, rows = list.h / rh;
    if (m->ls_pl.has_text) fg = m->ls_pl.text;
    if (m->ls_pl.has_seltext) hfg = m->ls_pl.seltext;
    if (m->pl_tab == MM_PL_RADIO) { radio_rows(m, c, list, f, fg, hfg, hbg); return; }
    int shown_active = m->pl_tab == m->play_list;
    const mm_track *tl = shown_active ? m->tracks : m->alt.t;
    int n = shown_active ? m->ntracks : m->alt.n;
    int curi = shown_active ? m->cur_track : m->alt.cur;
    int *first = shown_active ? &m->pl_first : &m->alt.first;
    int sb = rows > 0 && n > rows;
    mm_rect body = list;
    if (sb) body.w -= m->sbw;
    if (curi >= 0 && curi != m->pl_seen_cur) {
        if (curi < *first) *first = curi;
        if (rows > 0 && curi >= *first + rows) *first = curi - rows + 1;
    }
    m->pl_seen_cur = curi;
    if (*first > n - rows) *first = n - rows;
    if (*first < 0) *first = 0;
    m->pl_list = (mm_rect){ list.x + g_ox, list.y + g_oy, list.w, list.h }; m->pl_win = g_win; m->pl_vis = rows; m->pl_sb = sb;
    add_el(m, list, "#pl_list", MM_EL_PLIST, MM_ACT_NONE, 0);
    if (n == 0 && m->pl_tab == MM_PL_CD && m->cd_status[0])
        mm_text_draw(c, f, m->cd_status, (mm_rect){ list.x + 18, list.y, list.w - 18, rh }, MM_ALIGN_LEFT, fg);
    int anysel = 0;
    for (int i = 0; i < n && !anysel; i++) anysel = tl[i].sel;
    for (int i = *first, k = 0; i < n && k < rows; i++, k++) {
        mm_rect r = { body.x, body.y + k * rh, body.w, rh };
        int cur = anysel ? tl[i].sel : i == curi;
        if (m->ls_pl.on) {
            mm_liststyle_row(c, r, &m->ls_pl, i, cur);
            if (cur && !m->ls_pl.has_sel) mm_fill(c, r, hbg);
        } else if (cur) mm_fill(c, r, hbg);
        int cdrow = m->pl_tab == MM_PL_CD && m->cd_icon;
        if (m->note_icon || cdrow) {
            const mm_canvas *ic = cdrow ? m->cd_icon : m->note_icon, *mk = cdrow ? m->cd_mask : m->note_mask;
            for (int y = 0; y < ic->h && y < rh; y++)
                for (int x = 0; x < ic->w; x++) {
                    int dx = r.x + 4 + x, dy = r.y + (rh - ic->h) / 2 + y;
                    if (dx < 0 || dy < 0 || dx >= c->w || dy >= c->h) continue;
                    if (mk && (mk->px[y * mk->w + x] & 0xffffff) == 0) continue;
                    c->px[dy * c->w + dx] = ic->px[y * ic->w + x] | 0xff000000u;
                }
        }
        char txt[700];
        const mm_track *tr = &tl[i];
        if (tr->artist[0]) snprintf(txt, sizeof txt, "%d  \"%s\" by %s", i + 1, tr->title, tr->artist);
        else snprintf(txt, sizeof txt, "%d  \"%s\"", i + 1, tr->title);
        mm_liststyle_text(c, f, txt, (mm_rect){ r.x + 18, r.y, r.w - 18, rh }, MM_ALIGN_LEFT, cur ? hfg : fg,
                          m->ls_pl.on && !cur ? &m->ls_pl : NULL);
    }
    if (sb) {
        mm_rect sr = { list.x + list.w - m->sbw, list.y, m->sbw, list.h };
        if (mm_sb_skinned(t)) mm_sb_draw(c, t, sr, *first, n, rows, m->pl_sbhover, m->pl_sbdrag ? MM_SB_THUMB : m->pl_sbpress);
        else mm_draw_vscroll(c, sr, *first, n, rows);
    }
}
static int pl_margin(mm_theme *t, const char *sec, const char *key, int def)
{
    int v = mm_theme_ui_int(t, sec, key);
    if (v == MM_THEME_NOINT) v = mm_theme_ui_int(t, "MMJB_WideDefaults", "MarginLeft");
    return v == MM_THEME_NOINT ? def : v;
}
static mm_rect pl_list_rect(mm_theme *t, int floating, int w, int h)
{
    const mm_ini *ini = mm_theme_ini(t);
    int tbh = mm_ini_int(ini, "MMJBPlaylist", "TitleBarHeight", 16), mw = mm_ini_int(ini, "MMJBPlaylist", "MarginWidth", 12);
    const char *sec = floating ? "MMJBPlaylist" : "MMJBPlayer";
#define PL_MARGIN(key,def) pl_margin(t, sec, key, def)
    int ml = floating ? PL_MARGIN("MarginLeft", mw) : 0;
    int mt = PL_MARGIN("MarginTop", floating ? mw + tbh : tbh);
    int mr = PL_MARGIN("MarginRight", mw);
    int mb = PL_MARGIN("MarginBottom", mw);
#undef PL_MARGIN
    static const char *const tabs[3] = { "PLS_TabFilesButton", "PLS_TabRadioButton", "PLS_TabCDButton" };
    int top = 0, bot = 0, any = 0;
    for (int i = 0; i < 3; i++) {
        mm_rect r;
        if (!mm_theme_dim(t, tabs[i], &r)) continue;
        if (!any || r.y < top) top = r.y;
        if (!any || r.y + r.h > bot) bot = r.y + r.h;
        any = 1;
    }
    int tg = any ? bot - top : 0;
    return (mm_rect){ ml, tg + mt, w - ml - mr, h - tg - mt - mb };
}
static void render_playlist(mm_mainwnd *m, mm_canvas *c)
{
    mm_theme *t = m->theme;
    const mm_ini *ini = mm_theme_ini(t);
    mm_place pl0 = { 0, 0 };
    int floating = !m->pl_docked;
    int ml = floating ? pl_list_rect(t, 1, c->w, c->h).x : 0;
    mm_rect win = { ml, 0, c->w - ml, c->h };
    frame_tiles f = {
        key_tile(t, "PlaylistBackgroundTile"), floating ? key_tile(t, "PlaylistLeftBorderTile") : NULL,
        key_tile(t, "PlaylistRightBorderTile"), key_tile(t, "PlaylistTopBorderTile"),
        key_tile(t, "PlaylistBottomBorderTile"),
        floating ? key_tile(t, "PlaylistLeftTopCornerTile") : key_tile(t, "PlaylistDockedLeftTopCornerTile"),
        key_tile(t, "PlaylistRightTopCornerTile"),
        floating ? key_tile(t, "PlaylistLeftBottomCornerTile") : key_tile(t, "PlaylistDockedLeftBottomCornerTile"),
        key_tile(t, "PlaylistRightBottomCornerTile"), 0 };
    draw_frame(c, (mm_rect){ 0, 0, c->w, c->h }, &f);
    mm_rect lst = pl_list_rect(t, floating, c->w, c->h);
    if (m->ls_pl.on) mm_liststyle_back(c, lst, &m->ls_pl);
    else mm_fill(c, lst, mm_theme_color(t, "MMJB_WideDefaults", "TextBackColor", mm_rgb(251, 251, 251)));
    playlist_rows(m, c, lst);
    int xy[2];
    const char *lxy = mm_ini_get(ini, "MMJBPlaylist", "LabelXY");
    const mm_canvas *lbl = lxy && *lxy ? mm_theme_bitmap(t, "pl_playlist.bmp") : NULL;
    if (lbl && mm_ini_ints(ini, "MMJBPlaylist", "LabelXY", xy, 2) == 2) {
        int lo = mm_ini_int(ini, "MMJBPlaylist", "LabelOrigin", 0);
        if (lo < 0 || lo > 3) lo = 0;
        int lx = (lo == 1 || lo == 3) ? c->w - (xy[0] + lbl->w) : xy[0] + (floating ? ml : 0);
        int ly = (lo == 2 || lo == 3) ? c->h - (xy[1] + lbl->h) : xy[1];
        mm_blit(c, lx, ly, lbl, 0, 0, lbl->w, lbl->h);
    }
    mm_place tabs = { 1, 0 };
    draw_tab(m, c, "PLS_TabGroup", "PLS_TabFilesButton", win, tabs, m->pl_tab == MM_PL_FILES, MM_ACT_PL_TAB, MM_PL_FILES);
    draw_tab(m, c, "PLS_TabGroup", "PLS_TabRadioButton", win, tabs, m->pl_tab == MM_PL_RADIO, MM_ACT_PL_TAB, MM_PL_RADIO);
    draw_tab(m, c, "PLS_TabGroup", "PLS_TabCDButton", win, tabs, m->pl_tab == MM_PL_CD, MM_ACT_PL_TAB, MM_PL_CD);
    if (floating) {
        button(m, c, "PLS_DockButton", win, pl0, 0, MM_ACT_PL_DOCK, 0);
    } else {
        button(m, c, "PLS_UndockButton", win, pl0, 0, MM_ACT_PL_UNDOCK, 0);
        if (m->pl_w >= m->pl_full_w) button(m, c, "PLS_CollapseButton", win, pl0, 0, MM_ACT_PL_COLLAPSE, 0);
        else button(m, c, "PLS_ExpandButton", win, pl0, 0, MM_ACT_PL_EXPAND, 0);
    }
    const mm_canvas *lr = key_tile(t, "PlaylistRightBottomCornerTile");
    if (lr) add_el(m, mm_rect_ltrb(c->w - lr->w, c->h - lr->h, c->w, c->h), "#pl_grip",
                   floating ? MM_EL_GRIP_VH : MM_EL_GRIP_H, MM_ACT_NONE, 0);
    if (m->pl_tab == MM_PL_CD) {
        button(m, c, "PLS_CDDriveButton", win, pl0, 0, MM_ACT_MENU, MM_MENU_DRIVES);
        button(m, c, "PLS_ShuffleButtonCD", win, pl0, 0, MM_ACT_SHUFFLE, MM_PL_CD);
        button(m, c, "PLS_RepeatButtonCD", win, pl0, m->repeat, MM_ACT_REPEAT, 0);
        return;
    }
    if (m->pl_tab == MM_PL_RADIO) return;
    button(m, c, "PLS_RepeatButton", win, pl0, m->repeat, MM_ACT_REPEAT, 0);
    button(m, c, "PLS_ShuffleButton", win, pl0, 0, MM_ACT_SHUFFLE, MM_PL_FILES);
    button(m, c, "PLS_CDRButton", win, pl0, 0, MM_ACT_APP_CMD, 33211);
    button(m, c, "PLS_ClearButton", win, pl0, 0, MM_ACT_CMD, 32904);
    button(m, c, "PLS_SaveButton", win, pl0, 0, MM_ACT_APP_CMD, 32903);
    button(m, c, "PLS_OpenButton", win, pl0, 0, MM_ACT_APP_CMD, 32937);
}
static const int col_edges[] = { 1, 253, 428, 530 };
typedef struct { mm_canvas *c; int x, y; uint32_t pen; } gdi_dc;
static void gdi_px(gdi_dc *d, int x, int y)
{
    mm_fill(d->c, (mm_rect){ x, y, 1, 1 }, d->pen);
}
static void gdi_lineto(gdi_dc *d, int x1, int y1)
{
    int x0 = d->x, y0 = d->y, dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    if (adx >= ady) {
        int sx = dx < 0 ? -1 : 1;
        for (int t = 0; t < adx; t++) {
            int num = 2 * (t * dy) - adx;
            int y = y0 + (num >= 0 ? (num + 2 * adx - 1) / (2 * adx) : -((-num) / (2 * adx)));
            gdi_px(d, x0 + sx * t, adx ? y : y0);
        }
    } else {
        int sy = dy < 0 ? -1 : 1;
        for (int t = 0; t < ady; t++) {
            int num = 2 * (t * dx) - ady;
            int x = x0 + (num >= 0 ? (num + 2 * ady - 1) / (2 * ady) : -((-num) / (2 * ady)));
            gdi_px(d, x, y0 + sy * t);
        }
    }
    d->x = x1; d->y = y1;
}
static void draw_sort_arrow(mm_canvas *c, mm_rect cell, int desc)
{
    const int w = 17;
    int l = cell.x, t = cell.y, r = cell.x + cell.w, b = cell.y + cell.h;
    (void)l;
    int L = r - w, e = w / 4;
    if (e >= b - t) e = b - t - 1;
    int y = t + (b - t) / 2 - e;
    uint32_t white = mm_rgb(255, 255, 255), black = mm_rgb(0, 0, 0);
    gdi_dc d = { c, 0, 0, 0 };
    if (!desc) {
        d.pen = white; d.x = L + e; d.y = y + 2 * e;
        gdi_lineto(&d, r - e, y + 2 * e);
        gdi_lineto(&d, L + 2 * e, y);
        d.pen = black;
        gdi_lineto(&d, L + e, y + 2 * e);
    } else {
        d.pen = black; d.x = r - e; d.y = y;
        gdi_lineto(&d, L + e, y);
        gdi_lineto(&d, L + 2 * e, y + 2 * e);
        d.pen = white;
        gdi_lineto(&d, r - e, y);
    }
}
static void blit_masked(mm_canvas *c, int x, int y, const mm_canvas *img, const mm_canvas *mask)
{
    for (int yy = 0; yy < img->h; yy++)
        for (int xx = 0; xx < img->w; xx++) {
            int on = mask && xx < mask->w && yy < mask->h
                     ? (mask->px[yy * mask->stride + xx] & 0xffffff) != 0
                     : (img->px[yy * img->stride + xx] & 0xffffff) != 0xffffff;
            if (on) mm_fill(c, (mm_rect){ x + xx, y + yy, 1, 1 }, img->px[yy * img->stride + xx]);
        }
}
static void draw_library_grid(mm_mainwnd *m, mm_canvas *c, mm_rect g)
{
    mm_theme *t = m->theme;
    uint32_t border = mm_rgb(100, 100, 100), white = mm_rgb(255, 255, 255);
    uint32_t face = mm_theme_color(t, "MMJB_WideDefaults", "BackColor", mm_rgb(181, 181, 181));
    uint32_t ink = mm_theme_color(t, "MMJB_WideDefaults", "TextColor", mm_rgb(0, 0, 0));
    mm_fill(c, g, mm_theme_color(t, "MMJB_WideDefaults", "TextBackColor", mm_rgb(251, 251, 251)));
    if (m->ls_db.on && m->ls_db.border) border = m->ls_db.border;
    mm_fill_blend(c, (mm_rect){ g.x, g.y, g.w, 1 }, m->ls_db.on && m->ls_db.has_border_top ? m->ls_db.border_top : border);
    mm_fill_blend(c, (mm_rect){ g.x, g.y + g.h - 1, g.w, 1 }, border);
    mm_fill_blend(c, (mm_rect){ g.x, g.y + 1, 1, g.h - 2 }, border);
    mm_fill_blend(c, (mm_rect){ g.x + g.w - 1, g.y + 1, 1, g.h - 2 }, border);
    int hx = g.x + 1, hy = g.y + 1, hw = g.w - 2, hh = m->ls_db.headh;
    if (g.h < hh + 2 || g.w < 4) return;
    uint32_t shadow = mm_rgb(160, 160, 160);
    mm_fill(c, (mm_rect){ hx, hy, hw, hh }, face);
    char view_cap[64];
    snprintf(view_cap, sizeof view_cap, "View by %s", mm_field_name(m->db_view ? m->db_view : MM_F_ALBUM));
    const char *caps[1 + MM_LG_MAXCOLS];
    int ncap = 1;
    caps[0] = view_cap;
    mm_libgrid *lg = m->lg;
    if (lg) for (int i = 0; i < lg->ncols; i++) caps[ncap++] = mm_field_name(lg->cols[i]);
    else { caps[1] = "Artist"; caps[2] = "Genre"; caps[3] = "Time"; ncap = 4; }
    int colx[2 + MM_LG_MAXCOLS];
    static const int widths[] = { 252, 175, 102, 100, 100, 100, 100, 100 };
    int slot[1 + MM_LG_MAXCOLS];
    slot[0] = MM_NFIELDS;
    for (int i = 1; i < ncap; i++) {
        slot[i] = -1;
        for (int k = 0; lg && k < MM_NFIELDS; k++) if (mm_field_ids[k] == lg->cols[i - 1]) slot[i] = k;
    }
    colx[0] = g.x + col_edges[0];
    for (int i = 0; i < ncap; i++) {
        int dw = i < m->ls_db.ncolw && m->ls_db.colw[i] > 0 ? m->ls_db.colw[i] : widths[i];
        int wdt = slot[i] >= 0 && m->colw[slot[i]] > 0 ? m->colw[slot[i]] : dw;
        int x1 = i < ncap - 1 ? colx[i] + wdt : g.x + g.w - 1;
        if (x1 > g.x + g.w - 1) x1 = g.x + g.w - 1;
        if (x1 < colx[i]) x1 = colx[i];
        colx[i + 1] = x1;
    }
    const mm_liststyle *ls = &m->ls_db;
    const uint32_t head_ink = ls->header && ls->has_htext ? ls->htext
                            : mm_theme_color(t, "MMJB_WideDefaults", "ForeColor", mm_rgb(0, 0, 0));
    mm_font *f = mm_font_get(ls->header && mm_ini_get(mm_theme_ini(t), "ListStyle", "HeaderFont")
                             ? mm_ini_get(mm_theme_ini(t), "ListStyle", "HeaderFont") : "Arial,9,FW_NORMAL");
    int hrow = mm_liststyle_header_row(c, (mm_rect){ hx, hy, hw, hh }, ls);
    for (int i = 0; i < ncap; i++) {
        int x0 = colx[i], x1 = colx[i + 1];
        if (x0 >= g.x + g.w - 1) break;
        if (hrow || mm_liststyle_header(c, (mm_rect){ x0, hy, x1 - x0, hh }, ls)) {
            if (i < ncap - 1 && ls->hdiv) mm_fill_blend(c, (mm_rect){ x1 - 1, hy + 2, 1, hh - 4 }, ls->hdiv);
        } else {
            mm_fill(c, (mm_rect){ x0, hy, x1 - x0, 1 }, white);
            mm_fill(c, (mm_rect){ x0, hy + hh - 1, x1 - x0, 1 }, shadow);
            mm_fill(c, (mm_rect){ x0, hy, 1, hh }, white);
            if (i < ncap - 1) mm_fill(c, (mm_rect){ x1 - 1, hy, 1, hh }, shadow);
        }
        mm_text_draw(c, f, caps[i], (mm_rect){ x0, hy + 1, x1 - x0, hh - 1 }, MM_ALIGN_CENTER, head_ink);
        add_el(m, (mm_rect){ x0, hy, x1 - x0, hh }, caps[i], MM_EL_HEADER, MM_ACT_SORT, i);
        if (i < ncap - 1 && i < MM_LG_MAXCOLS + 1) { m->col_div[i] = g_ox + x1; m->col_slot[i] = slot[i]; m->col_x0[i] = g_ox + x0; }
        if (i == m->sort_col && m->ls_db.sort) {
            const mm_canvas *a = m->ls_db.sort;
            int rh = a->h / 2;
            mm_blit(c, x1 - a->w - a->w / 4, hy + (hh - rh) / 2, a, 0, m->sort_desc ? rh : 0, a->w, rh);
        } else if (i == m->sort_col)
            draw_sort_arrow(c, mm_rect_ltrb(x0 + 1, hy + 1, x1 - 1, hy + hh - 1), m->sort_desc);
    }
    if (ls->hends) {
        const mm_canvas *e = ls->hends;
        int ew = e->w / 2;
        mm_blit(c, g.x, g.y, e, 0, 0, ew, e->h);
        mm_blit(c, g.x + g.w - ew, g.y, e, ew, 0, ew, e->h);
    }
    if (lg) {
        lg->view = m->db_view ? m->db_view : MM_F_ALBUM;
        lg->sort_col = m->sort_col; lg->sort_desc = m->sort_desc;
        mm_rect body = mm_rect_ltrb(g.x + 1, hy + hh, g.x + g.w - 1, g.y + g.h - 1);
        if (body.h > 0) {
            lg->style = &m->ls_db; lg->theme = t;
            mm_libgrid_render(lg, c, body, colx, ncap + 1, ink,
                              mm_theme_color(t, "MMJB_WideDefaults", "TextBackColor", mm_rgb(251, 251, 251)),
                              mm_theme_color(t, "MMJB_WideDefaults", "HighLightTextColor", mm_rgb(255, 255, 255)),
                              mm_theme_color(t, "MMJB_WideDefaults", "HighLightTextBackColor", mm_rgb(0, 0, 128)));
            add_el(m, body, "#grid", MM_EL_GRID, MM_ACT_NONE, 0);
            lg->body = (mm_rect){ body.x + g_ox, body.y + g_oy, body.w, body.h };
        }
    }
    m->col_div_n = ncap - 1;
    m->col_hdr = (mm_rect){ g_ox + hx, g_oy + hy, hw, hh };
    m->folder_zone = (mm_rect){ g_ox + hx, g_oy + hy, 20, hh };
    m->folder_win = g_win;
    const mm_canvas *fi = m->folder_hot_on && m->folder_hot ? m->folder_hot : m->folder_icon;
    const mm_canvas *fm = m->folder_hot_on && m->folder_hot ? m->folder_hot_mask : m->folder_mask;
    if (m->ls_db.hicon) {
        const mm_canvas *h = m->ls_db.hicon;
        int rh = h->h / 2;
        m->folder_zone.w = h->w + 4;
        mm_blit(c, hx + h->w * 3 / 10, hy + (hh - rh) / 2, h, 0, m->folder_hot_on ? rh : 0, h->w, rh);
    } else if (fi) blit_masked(c, hx + 1, hy + 1, fi, fm);
    mm_liststyle_corners(c, g, ls);
}
static void render_expansion(mm_mainwnd *m, mm_canvas *c)
{
    mm_theme *t = m->theme;
    const mm_ini *ini = mm_theme_ini(t);
    mm_rect win = { 0, 0, c->w, c->h };
    mm_place pl0 = { 0, 0 };
    int docked = m->exp_docked;
    const mm_canvas *te = mm_theme_bitmap(t, "exp_te.bmp"), *ted = mm_theme_bitmap(t, "exp_ted.bmp");
    frame_tiles f = {
        key_tile(t, "BackgroundTile"),
        mm_theme_bitmap(t, "exp_le.bmp"), mm_theme_bitmap(t, "exp_re.bmp"),
        NULL, mm_theme_bitmap(t, "exp_be.bmp"),
        mm_theme_bitmap(t, docked ? "exp_uld.bmp" : "exp_ul.bmp"), mm_theme_bitmap(t, "exp_ur.bmp"),
        mm_theme_bitmap(t, "exp_ll.bmp"), mm_theme_bitmap(t, "exp_lr.bmp"), 0 };
    int see_through = (te && te->alpha) || (f.L && f.L->alpha) || (f.R && f.R->alpha) || (f.B && f.B->alpha) ||
                      (f.LL && f.LL->alpha) || (f.LR && f.LR->alpha) || (f.UL && f.UL->alpha) || (f.UR && f.UR->alpha);
    if (!see_through) {
        if (f.bg) mm_tile(c, win, f.bg);
        f.bg = NULL;
    } else if (f.bg && te) {
        int th = te->h, lw = f.L ? f.L->w : 0, rw = f.R ? f.R->w : 0, bh = f.B ? f.B->h : 0;
        mm_tile(c, mm_rect_ltrb(win.x + lw, win.y + th, win.x + win.w - rw, win.y + win.h - bh), f.bg);
        f.bg = NULL;
    }
    int split = docked && ted ? m->player.w : 0;
    int tx0 = see_through && f.UL ? f.UL->w : 0, tx1 = see_through && f.UR ? c->w - f.UR->w : c->w;
    if (ted && split > 0)
        for (int x = 0; x < split; x += ted->w)
            if (x + ted->w > tx0 && x < tx1) {
                int s0 = x < tx0 ? tx0 - x : 0, e = x + ted->w > tx1 ? tx1 - x : ted->w;
                mm_blit(c, x + s0, 0, ted, s0, 0, e - s0, ted->h);
            }
    if (te)
        for (int x = split; x < c->w; x += te->w)
            if (x + te->w > tx0 && x < tx1) {
                int s0 = x < tx0 ? tx0 - x : 0, e = x + te->w > tx1 ? tx1 - x : te->w;
                mm_blit(c, x + s0, 0, te, s0, 0, e - s0, te->h);
            }
    draw_frame(c, win, &f);
    int ml = mm_ini_int(ini, "Expansion", "MarginLeft", 8);
    int mt = mm_ini_int(ini, "Expansion", "MarginTop", 24);
    int mr = mm_ini_int(ini, "Expansion", "MarginRight", 9);
    int mb = mm_ini_int(ini, "Expansion", "MarginBottom", 18);
    mm_rect page = mm_rect_ltrb(ml, mt, c->w - mr, c->h - mb);
    if (m->page == MM_PAGE_LIBRARY) {
        draw_library_grid(m, c, page);
        static const char *db[] = { "DB_AddButton", "DB_DeleteButton", "DB_TagButton",
                                    "DB_FindButton", "DB_AutoDJButton", NULL };
        static const int dbc[] = { 32884, 32885, 32886, 32928, 32902 };
        for (int i = 0; db[i]; i++) button(m, c, db[i], win, pl0, 0, MM_ACT_APP_CMD, dbc[i]);
    } else if (m->page == MM_PAGE_NOWPLAYING && m->draw_page) {
        m->page_rect = (mm_rect){ page.x + g_ox, page.y + g_oy, page.w, page.h };
        m->page_win = g_win; m->page_ox = g_ox; m->page_oy = g_oy;
        add_el(m, page, "#page", MM_EL_PAGE, MM_ACT_NONE, 0);
        m->draw_page(m->page_user, c, page);
        button(m, c, "TI_OnlineButton", win, pl0, m->np_online, MM_ACT_APP_CMD, MM_CMD_NP_ONLINE);
        button(m, c, "TI_BuyCDButton", win, pl0, 0, MM_ACT_APP_CMD, MM_CMD_NP_BUYCD);
    } else if (m->page == MM_PAGE_RADIO && m->draw_page) {
        m->page_rect = (mm_rect){ page.x + g_ox, page.y + g_oy, page.w, page.h };
        m->page_win = g_win; m->page_ox = g_ox; m->page_oy = g_oy;
        add_el(m, page, "#page", MM_EL_PAGE, MM_ACT_NONE, 0);
        m->draw_page(m->page_user, c, page);
        static const char *br[] = { "BR_BackButton", "BR_NextButton", "BR_StopButton", "BR_RefreshButton", "BR_HomeButton", "BR_BuyCDButton" };
        static const int brc[] = { MM_CMD_RADIO_BACK, MM_CMD_RADIO_NEXT, MM_CMD_RADIO_STOP, MM_CMD_RADIO_REFRESH, MM_CMD_RADIO_HOME, MM_CMD_RADIO_BUYCD };
        for (int i = 0; i < 6; i++) button(m, c, br[i], win, pl0, 0, MM_ACT_APP_CMD, brc[i]);
    } else {
        if (m->ls_db.on) mm_liststyle_back(c, page, &m->ls_db);
        else mm_fill(c, page, mm_theme_color(t, "MMJB_WideDefaults", "TextBackColor", mm_rgb(251, 251, 251)));
        static const char *guide[] = { "BR_BackButton", "BR_NextButton", "BR_StopButton",
                                       "BR_RefreshButton", "BR_HomeButton", "BR_SearchButton",
                                       "BR_BuyCDButton", NULL };
        static const char *np[] = { "TI_OnlineButton", "TI_BuyCDButton", NULL };
        const char **set = m->page == MM_PAGE_GUIDE ? guide : np;
        for (int i = 0; set[i]; i++) button(m, c, set[i], win, pl0, 0, MM_ACT_NONE, 0);
    }
    const mm_canvas *grip = mm_theme_bitmap(t, "exphandle.bmp");
    if (grip) mm_blit(c, (c->w - grip->w) / 2, c->h - grip->h, grip, 0, 0, grip->w, grip->h);
    const mm_canvas *lr = mm_theme_bitmap(t, "exp_lr.bmp");
    int lrw = lr ? lr->w : 18, lrh = lr ? lr->h : 21;
    add_el(m, mm_rect_ltrb(c->w - lrw, c->h - lrh, c->w, c->h), "#grip_corner", MM_EL_GRIP_VH, MM_ACT_NONE, 0);
    add_el(m, mm_rect_ltrb(0, c->h - mb, c->w - lrw, c->h), "#grip_bottom", MM_EL_GRIP_V, MM_ACT_NONE, 0);
    mm_place right = { 0, 1 };
    button(m, c, "EXP_CollapseButton", win, right, 0, MM_ACT_COLLAPSE, 0);
    button(m, c, "EXP_ExpandButton", win, right, 0, MM_ACT_NONE, 0);
    button(m, c, "EXP_UndockButton", win, right, 0, MM_ACT_EXP_DOCKTOGGLE, 0);
    if (!m->exp_docked) {
        static const char *et[] = { "EXP_MusicLibraryButton", "EXP_RadioButton",
                                    "EXP_GuideButton", "EXP_TrackInfoButton" };
        mm_place tp = { 1, 0 };
        for (int i = 0; i < 4; i++)
            draw_tab(m, c, "EXP_Tabs", et[i], win, tp, m->page == i, MM_ACT_PAGE, i);
    }
}
static void render_small(mm_mainwnd *m, mm_canvas *c)
{
    mm_theme *t = m->theme;
    const mm_ini *ini = mm_theme_ini(t);
    mm_rect win = { 0, 0, c->w, c->h };
    mm_place pl0 = { 0, 0 };
    const mm_canvas *bk = mm_theme_bitmap(t, mm_ini_get(ini, "MMJBPlayerSmall", "BkgBmpFile"));
    if (bk) mm_blit(c, 0, 0, bk, 0, 0, bk->w, bk->h);
    button(m, c, "PLSML_NormalModeButton", win, pl0, 0, MM_ACT_FULL, 0);
    button(m, c, "PLSML_CloseButton", win, pl0, 0, MM_ACT_CLOSE, 0);
    button(m, c, "PLSML_PrevButton", win, pl0, 0, MM_ACT_PREV, 0);
    button(m, c, "PLSML_RecordButton", win, pl0, 0, MM_ACT_NONE, 0);
    button(m, c, "PLSML_PlayButton", win, pl0, 0, MM_ACT_PLAY, 0);
    button(m, c, "PLSML_PauseButton", win, pl0, m->paused, MM_ACT_PAUSE, 0);
    button(m, c, "PLSML_StopButton", win, pl0, 0, MM_ACT_STOP, 0);
    button(m, c, "PLSML_NextButton", win, pl0, 0, MM_ACT_NEXT, 0);
    slider(m, c, MM_SL_SMALL_VOLUME, win);
    slider(m, c, MM_SL_SMALL_PROGRESS, win);
    mm_draw_label(c, t, "PLSML_TrackName", win, m->lcd_title[0] ? m->lcd_title : "Ready.");
    mm_draw_label(c, t, "PLSML_Artist", win, m->lcd_artist[0] ? m->lcd_artist : NULL);
    mm_draw_label(c, t, "PLSML_TrackTime", win, m->lcd_time[0] ? m->lcd_time : NULL);
}
static void compose(mm_canvas *dst, mm_rect r, mm_poly *p,
                    void (*fn)(mm_mainwnd *, mm_canvas *), mm_mainwnd *m)
{
    mm_canvas tmp;
    if (r.w <= 0 || r.h <= 0 || mm_canvas_init(&tmp, r.w, r.h)) return;
    g_ox = r.x; g_oy = r.y;
    fn(m, &tmp);
    mm_blit_poly(dst, r.x, r.y, &tmp, p);
    mm_canvas_free(&tmp);
}
static void drop_elements(mm_mainwnd *m, int win)
{
    int k = 0;
    for (int i = 0; i < m->nels; i++) if (m->els[i].win != win) m->els[k++] = m->els[i];
    m->nels = k;
}
void mm_mainwnd_render_win(mm_mainwnd *m, int win, mm_canvas *c)
{
    mm_theme *t = m->theme;
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, 0x00000000);
    drop_elements(m, win);
    if (m->folder_win == win) m->folder_zone = (mm_rect){ 0, 0, 0, 0 };
    g_win = win;
    mm_poly p = { 0 };
    if (m->mode == MM_MODE_SMALL) {
        if (win != MM_WIN_MAIN) return;
        mm_canvas tmp;
        if (mm_canvas_init(&tmp, m->w, m->h)) return;
        g_ox = g_oy = 0;
        render_small(m, &tmp);
        mm_rects rs = { 0 };
        const mm_canvas *bk = mm_theme_bitmap(t, mm_ini_get(mm_theme_ini(t), "MMJBPlayerSmall", "BkgBmpFile"));
        if (bk && bk->alpha) mm_blit(c, 0, 0, &tmp, 0, 0, tmp.w, tmp.h);
        else if (mm_theme_small_region(t, bk, &rs) > 0) mm_blit_rects(c, 0, 0, &tmp, &rs);
        else mm_blit(c, 0, 0, &tmp, 0, 0, tmp.w, tmp.h);
        mm_rects_free(&rs);
        mm_canvas_free(&tmp);
        return;
    }
    if (win == MM_WIN_MAIN) {
        mm_build_region(t, "MMJBPlayer", m->player.w, m->player.h,
                     key_tile(t, "RightTopCornerTile"), key_tile(t, "RightBottomCornerTile"),
                     (m->pl_docked ? SQ_RT | SQ_RB : 0) |
                     (m->exp_docked && m->exp_visible ? SQ_LB : 0), &p);
        compose(c, m->player, &p, render_player, m);
        mm_poly_free(&p);
    }
    int pl_win = m->pl_docked && !m->split ? MM_WIN_MAIN : MM_WIN_PLAYLIST;
    int exp_win = m->exp_docked && !m->split ? MM_WIN_MAIN : MM_WIN_EXPANSION;
    if (win == pl_win) {
        mm_build_region(t, "MMJBPlaylist", m->playlist.w, m->playlist.h,
                     key_tile(t, "PlaylistRightTopCornerTile"), key_tile(t, "PlaylistRightBottomCornerTile"),
                     m->pl_docked ? SQ_LT | SQ_LB : 0, &p);
        compose(c, m->playlist, &p, render_playlist, m);
        mm_poly_free(&p);
    }
    if (m->exp_visible && win == exp_win) {
        mm_build_region(t, "Expansion", m->expansion.w, m->expansion.h,
                     mm_theme_bitmap(t, "exp_ur.bmp"), mm_theme_bitmap(t, "exp_lr.bmp"),
                     m->exp_docked ? SQ_LT : 0, &p);
        compose(c, m->expansion, &p, render_expansion, m);
        mm_poly_free(&p);
    }
}
static const mm_el *hit(const mm_mainwnd *m, int win, int x, int y)
{
    for (int i = m->nels - 1; i >= 0; i--) {
        const mm_rect *r = &m->els[i].r;
        if (m->els[i].win != win) continue;
        if (x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h) return &m->els[i];
    }
    return NULL;
}
static const mm_el *find_el_sl(const mm_mainwnd *m, int i)
{
    for (int k = 0; k < m->nels; k++) if (m->els[k].kind == MM_EL_SLIDER && m->els[k].arg == i) return &m->els[k];
    return NULL;
}
static const mm_el *find_el(const mm_mainwnd *m, const char *id)
{
    for (int i = 0; i < m->nels; i++) if (!strcmp(m->els[i].id, id)) return &m->els[i];
    return NULL;
}
static void open_menu(mm_mainwnd *m, mm_req *r, int res, int x, int y, int aw, int ah);
static int col_divider_at(const mm_mainwnd *m, int win, int x, int y)
{
    if (win != m->folder_win || m->col_div_n <= 0) return -1;
    int tol;
    if (y >= m->col_hdr.y && y < m->col_hdr.y + m->col_hdr.h) tol = 3;
    else if (m->lg && m->lg->body.h > 0 && y >= m->lg->body.y && y < m->lg->body.y + m->lg->body.h &&
             x >= m->lg->body.x && x < m->lg->body.x + m->lg->body.w - 16) tol = 2;
    else return -1;
    for (int i = m->col_div_n - 1; i >= 0; i--)
        if (m->col_slot[i] >= 0 && abs(x - (m->col_div[i] - 1)) <= tol) return i;
    return -1;
}
static mm_req req0(void) { mm_req r = { 0 }; r.timer_ms = -1; r.cursor = -1; return r; }
static void start_close(mm_mainwnd *m, mm_req *r)
{
    if (!m->exp_visible) return;
    m->exp_anim = -1;
    r->timer_ms = m->exp_timer;
    r->redraw = 1;
}
static void swap_lists(mm_mainwnd *m)
{
    mm_track *t = m->tracks; int n = m->ntracks, cap = m->cap_tracks, cur = m->cur_track, first = m->pl_first;
    m->tracks = m->alt.t; m->ntracks = m->alt.n; m->cap_tracks = m->alt.cap; m->cur_track = m->alt.cur; m->pl_first = m->alt.first;
    m->alt.t = t; m->alt.n = n; m->alt.cap = cap; m->alt.cur = cur; m->alt.first = first;
    m->play_list = m->pl_tab;
}
static void do_action(mm_mainwnd *m, const mm_el *e, mm_req *r);
static void exec_command(mm_mainwnd *m, int id, mm_req *r);
mm_req mm_mainwnd_button(mm_mainwnd *m, int act)
{
    mm_req r;
    memset(&r, 0, sizeof r);
    r.cursor = -1; r.timer_ms = -1;
    mm_el e;
    memset(&e, 0, sizeof e);
    e.act = act;
    do_action(m, &e, &r);
    return r;
}
void mm_mainwnd_min_size(const mm_mainwnd *m, int win, int *w, int *h)
{
    if (win == MM_WIN_PLAYLIST && !m->pl_docked && m->pl_fmin_w > 0) { *w = m->pl_fmin_w; *h = m->pl_fmin_h; }
    else if (win == MM_WIN_PLAYLIST) { *w = m->pl_min_w; *h = 60; }
    else { *w = m->exp_min_w; *h = m->exp_min_h; }
}
int mm_mainwnd_set_part_size(mm_mainwnd *m, int win, int w, int h)
{
    if (!m->split) return mm_mainwnd_set_win_size(m, win, w, h);
    int mw, mh;
    mm_mainwnd_min_size(m, win, &mw, &mh);
    if (w < mw) w = mw;
    if (h < mh) h = mh;
    if (win == MM_WIN_PLAYLIST && m->pl_docked) {
        if (w == m->pl_w) return 0;
        m->pl_w = w;
    } else if (win == MM_WIN_PLAYLIST) {
        if (w == m->pl_fw && h == m->pl_fh) return 0;
        m->pl_fw = w; m->pl_fh = h; m->pl_fsized = 1;
    } else if (win == MM_WIN_EXPANSION) {
        if (w == m->exp_w && h == m->exp_h) return 0;
        m->exp_w = w; m->exp_h = m->exp_target_h = h; m->exp_anim = 0;
    } else return 0;
    layout(m);
    return 1;
}
void mm_mainwnd_set_split(mm_mainwnd *m, int on)
{
    m->split = !!on;
    if (on) m->compositor_resize = 0;
    layout(m);
}
void mm_mainwnd_set_exp_docked(mm_mainwnd *m, int docked)
{
    if (m->exp_docked == !!docked) return;
    m->exp_docked = !!docked;
    layout(m);
}
int mm_mainwnd_set_win_size(mm_mainwnd *m, int win, int w, int h)
{
    int mw, mh;
    mm_mainwnd_min_size(m, win, &mw, &mh);
    if (w < mw) w = mw;
    if (h < mh) h = mh;
    if (win == MM_WIN_PLAYLIST && !m->pl_docked) {
        if (w == m->pl_fw && h == m->pl_fh) return 0;
        m->pl_fw = w; m->pl_fh = h; m->pl_fsized = 1;
    } else if (win == MM_WIN_EXPANSION && !m->exp_docked) {
        if (w == m->exp_w && h == m->exp_h) return 0;
        m->exp_w = w; m->exp_h = m->exp_target_h = h; m->exp_anim = 0;
    } else return 0;
    layout(m);
    return m->win_w[win] != 0;
}
void mm_mainwnd_show_files(mm_mainwnd *m)
{
    m->pl_tab = MM_PL_FILES;
    if (m->play_list != MM_PL_FILES) swap_lists(m);
}
static void shuffle_list(mm_mainwnd *m, int which)
{
    int active = which == m->play_list;
    mm_track *t = active ? m->tracks : m->alt.t;
    int n = active ? m->ntracks : m->alt.n, *cur = active ? &m->cur_track : &m->alt.cur;
    if (n < 2) return;
    char keep[1024] = "";
    if (*cur >= 0 && *cur < n) snprintf(keep, sizeof keep, "%s", t[*cur].path);
    for (int i = n - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        mm_track x = t[i]; t[i] = t[j]; t[j] = x;
    }
    for (int i = 0; i < n && keep[0]; i++) if (!strcmp(t[i].path, keep)) { *cur = i; break; }
}
static void do_action(mm_mainwnd *m, const mm_el *e, mm_req *r)
{
    switch (e->act) {
    case MM_ACT_CLOSE: r->close = 1; break;
    case MM_ACT_MINIMIZE: r->minimize = 1; break;
    case MM_ACT_SMALL: mm_mainwnd_set_mode(m, MM_MODE_SMALL); r->resize = 1; break;
    case MM_ACT_FULL: mm_mainwnd_set_mode(m, MM_MODE_FULL); r->resize = 1; break;
    case MM_ACT_COLLAPSE: start_close(m, r); break;
    case MM_ACT_MENU:
        m->menu_win = e->win;
        open_menu(m, r, e->arg, e->r.x, e->r.y + e->r.h, 1, 1);
        snprintf(m->menu_heading, sizeof m->menu_heading, "%s", e->id);
        break;
    case MM_ACT_PL_UNDOCK:
        if (!m->pl_docked) break;
        m->pl_size = m->pl_w; m->pl_docked = 0; m->pl_anim = 0;
        layout(m); r->resize = 1; r->redraw = 1;
        break;
    case MM_ACT_PL_DOCK:
        if (m->pl_docked) break;
        m->pl_docked = 1; m->pl_w = 0;
        layout(m); r->resize = 1; r->redraw = 1;
        break;
    case MM_ACT_REPEAT: m->repeat = !m->repeat; r->redraw = 1; break;
    case MM_ACT_APP_CMD: r->app_cmd = e->arg; break;
    case MM_ACT_PL_TAB: m->pl_tab = e->arg; r->redraw = 1; break;
    case MM_ACT_SHUFFLE: shuffle_list(m, e->arg); r->redraw = 1; break;
    case MM_ACT_PLAY:
        if (m->playing && m->paused) { r->audio = MM_AUD_RESUME; }
        else if (m->ntracks > 0) {
            r->audio = MM_AUD_PLAY; r->first_play = 1;
            r->audio_arg = m->cur_track >= 0 ? m->cur_track : 0;
        }
        r->redraw = 1;
        break;
    case MM_ACT_PAUSE:
        if (m->playing) r->audio = m->paused ? MM_AUD_RESUME : MM_AUD_PAUSE;
        r->redraw = 1;
        break;
    case MM_ACT_STOP:
        if (m->playing) r->audio = MM_AUD_STOP;
        break;
    case MM_ACT_PREV:
    case MM_ACT_NEXT: {
        int i = mm_mainwnd_next_index(m, e->act == MM_ACT_NEXT ? 1 : -1);
        if (i < 0) break;
        if (m->playing) { r->audio = MM_AUD_PLAY; r->audio_arg = i; }
        else m->cur_track = i;
        r->redraw = 1;
        break;
    }
    case MM_ACT_CMD:
        exec_command(m, e->arg, r);
        break;
    case MM_ACT_MEDIA_LEFT:
    case MM_ACT_MEDIA_RIGHT:
        if (m->mods & 2) break;
        if (m->mods & 1) r->skin_step = e->act == MM_ACT_MEDIA_RIGHT ? 1 : -1;
        else r->media_step = e->act == MM_ACT_MEDIA_RIGHT ? 1 : -1;
        break;
    case MM_ACT_EXP_DOCKTOGGLE:
        m->exp_docked = !m->exp_docked;
        layout(m); r->resize = 1; r->redraw = 1;
        break;
    case MM_ACT_PL_COLLAPSE:
        if (m->pl_w >= m->pl_full_w && m->pl_anim >= 0) { m->pl_anim = -1; r->timer_ms = m->pl_timer; }
        break;
    case MM_ACT_PL_EXPAND:
        if (m->pl_w < m->pl_full_w && m->pl_anim <= 0) { m->pl_anim = 1; r->timer_ms = m->pl_timer; }
        break;
    case MM_ACT_PAGE:
        if (m->exp_visible && m->exp_anim >= 0 && m->page == e->arg) { start_close(m, r); break; }
        m->page = e->arg;
        if (!m->exp_visible || m->exp_anim < 0) {
            if (!m->exp_visible) mm_mainwnd_set_page(m, e->arg, 1);
            m->exp_anim = 1;
            r->timer_ms = m->exp_timer;
            r->resize = 1;
        }
        r->redraw = 1;
        break;
    case MM_ACT_SORT:
        if (m->sort_col == e->arg) m->sort_desc = !m->sort_desc;
        else { m->sort_col = e->arg; m->sort_desc = 0; }
        r->redraw = 1;
        break;
    default: break;
    }
}
static const mm_menu_res *menu_res(int id)
{
    for (const mm_menu_res *r = mm_menu_resources; r->items; r++)
        if (r->id == id) return r;
    return NULL;
}
static mm_menu_item *menu_find(mm_menu *mn, int id)
{
    for (int i = 0; i < mn->n; i++) if (mn->items[i].id == id && id) return &mn->items[i];
    return NULL;
}
static void menu_check(mm_menu *mn, int id, int on)
{
    mm_menu_item *it = menu_find(mn, id);
    if (it) it->flags = on ? it->flags | MM_MI_CHECKED : it->flags & ~MM_MI_CHECKED;
}
static int page_shown(const mm_mainwnd *m, int page)
{
    return m->mode == MM_MODE_FULL && m->exp_visible && m->exp_anim >= 0 && m->page == page;
}
static void menu_radio(mm_menu *mn, int id, int on)
{
    mm_menu_item *it = menu_find(mn, id);
    if (it) it->flags = (it->flags & ~MM_MI_CHECKED) | MM_MI_RADIO | (on ? MM_MI_CHECKED : 0);
}
static void menu_gray(mm_menu *mn, int id, int gray)
{
    mm_menu_item *it = menu_find(mn, id);
    if (it) it->flags = gray ? it->flags | MM_MI_GRAYED : it->flags & ~MM_MI_GRAYED;
}
static void menu_checks(mm_mainwnd *m, int res, mm_menu *mn)
{
    menu_gray(mn, 33228, 1);
    menu_gray(mn, 32930, 1);
    if (res == 301 || res == 310) {
        int none = mm_dsp_current() == NULL;
        menu_gray(mn, 33250, none); menu_gray(mn, 33251, none);
        menu_check(mn, 33250, !none && mm_dsp_ui_shown());
        menu_check(mn, 33251, !none && mm_dsp_enabled());
    }
    if (res == 105 || res == 299 || res == 301) {
        menu_check(mn, 32796, m->on_top);
        menu_check(mn, 32791, m->mode != MM_MODE_SMALL);
        menu_check(mn, 32792, m->mode == MM_MODE_SMALL);
        menu_radio(mn, 32870, !m->repeat);
        menu_radio(mn, 32871, m->repeat);
    }
    mm_menu_item *vi = menu_find(mn, 33243);
    if (vi && res == 301) snprintf(vi->text, sizeof vi->text, "%s Visualization", m->vis_running ? "Stop" : "Start");
}
static void menu_remove_pos(mm_menu *mn, int i)
{
    if (i < 0 || i >= mn->n) return;
    memmove(&mn->items[i], &mn->items[i + 1], (size_t)(mn->n - i - 1) * sizeof mn->items[0]);
    mn->n--;
}
static void menu_remove_id(mm_menu *mn, int id)
{
    for (int i = 0; i < mn->n; i++) if (mn->items[i].id == id) { menu_remove_pos(mn, i); return; }
}
static void menu_prepare(mm_mainwnd *m, int res, mm_menu *mn)
{
    if (res == 201) {
        memmove(&mn->items[0], &mn->items[1], (size_t)(mn->n - 1) * sizeof mn->items[0]);
        mn->n--;
        static const struct { int id, view; } v[] = {
            { 33209, 0x1b4 }, { 33202, 0x1fc }, { 33203, 0x1cc }, { 33205, 0x22c }, { 33204, 0x34 },
            { 33207, 0x6c }, { 33206, 0x18 }, { 33208, 0x208 } };
        for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) menu_check(mn, v[i].id, m->db_view == v[i].view);
        if (m->db_view == 0x1b4)
            for (int i = 0; i < 2; i++) mn->items[i].flags |= MM_MI_GRAYED;
    } else if (res == 157) {
        int add = 0;
        for (int i = 0; i < mn->n && i < 3; i++) if (mn->items[i].id == 0x7f04) add = 1;
        menu_remove_id(mn, 32963); menu_remove_id(mn, 32962); menu_remove_pos(mn, 14 + add);
        if (!mm_settings_get_int("MainApp", "EnableArtLib", 0)) { menu_remove_id(mn, 32924); menu_remove_pos(mn, 6 + add); }
    } else if (res == 301) {
        menu_check(mn, 32787, page_shown(m, MM_PAGE_NOWPLAYING));
        menu_check(mn, 32788, page_shown(m, MM_PAGE_LIBRARY));
        menu_check(mn, 32789, m->recorder_visible);
        menu_check(mn, 32918, m->media_visible);
        menu_check(mn, 33268, page_shown(m, MM_PAGE_GUIDE));
        menu_check(mn, 33236, page_shown(m, MM_PAGE_RADIO));
    }
    if (res == 121) {
        for (int i = 0; i < mn->n; i++) {
            mm_menu_item *it = &mn->items[i];
            int id0 = it->sub && it->nsub ? it->sub[0].id : 0;
            if (id0 == 32813 || id0 == 33233 || it->id == 32876 || it->id == 32906) it->flags |= MM_MI_GRAYED;
        }
    }
    if (res == 299) {
        menu_check(mn, 33247, mm_settings_get_int("MainApp", "Trackmarking", 0) != 0);
        if (mm_pd_count() == 0)
            for (int i = 0; i < mn->n; i++)
                if (mn->items[i].sub && mn->items[i].nsub && mn->items[i].sub[0].id == 32873) { menu_remove_pos(mn, i); break; }
    }
    menu_checks(m, res, mn);
}
static void menu_drives(mm_mainwnd *m, mm_menu *mn);
static void open_menu(mm_mainwnd *m, mm_req *r, int res, int x, int y, int aw, int ah)
{
    const mm_menu_res *mr = menu_res(res);
    if (!mr) return;
    m->menu_res = res;
    m->nmenus = 1;
    mm_menu_from_def(&m->menus[0], mr->items, mr->n);
    menu_prepare(m, res, &m->menus[0]);
    menu_drives(m, &m->menus[0]);
    mm_menu_layout(&m->menus[0]);
    m->menu_pend_level = -1;
    r->popup_close = 1;
    r->popup = 1; r->popup_x = x; r->popup_y = y; r->popup_w = aw; r->popup_h = ah;
    r->redraw = 1;
}
static void open_folder_menu(mm_mainwnd *m, mm_req *r, int x, int y)
{
    m->folder_hot_on = 0;
    open_menu(m, r, 201, x, y, 1, 1);
}
static void menu_skins(mm_mainwnd *m, mm_menu *mn)
{
    if (m->menu_res != 310 || mn->n < 1 || mn->items[0].id != 33266) return;
    mn->n = 0;
    for (int i = 0; i < m->nskins && mn->n < (int)(sizeof mn->items / sizeof mn->items[0]); i++) {
        mm_menu_item *it = &mn->items[mn->n++];
        memset(it, 0, sizeof *it);
        snprintf(it->text, sizeof it->text, "%s", m->skins[i]);
        it->id = 100 + i;
        it->flags = MM_MI_RADIO | (i == m->cur_skin ? MM_MI_CHECKED : 0);
    }
}
static void menu_drives(mm_mainwnd *m, mm_menu *mn)
{
    if (m->menu_res != MM_MENU_DRIVES) return;
    mn->n = 0;
    for (int i = 0; i < m->ndrives && i < MM_MENU_DRIVE_MAX; i++) {
        mm_menu_item *it = &mn->items[mn->n++];
        memset(it, 0, sizeof *it);
        snprintf(it->text, sizeof it->text, "%s", m->drives[i]);
        it->id = MM_MENU_DRIVE_FIRST + i;
        it->flags = MM_MI_RADIO | (i == m->cur_drive ? MM_MI_CHECKED : 0);
    }
    if (!mn->n) {
        mm_menu_item *it = &mn->items[mn->n++];
        memset(it, 0, sizeof *it);
        snprintf(it->text, sizeof it->text, "(no CD drive found)");
        it->flags = MM_MI_GRAYED;
    }
}
static void menu_devices(mm_mainwnd *m, mm_menu *mn)
{
    (void)m;
    if (mn->n < 1 || mn->items[0].id != 32873) return;
    mn->n = 0;
    for (int i = 0; i < mm_pd_count() && i < 200 && mn->n < (int)(sizeof mn->items / sizeof mn->items[0]); i++) {
        mm_menu_item *it = &mn->items[mn->n++];
        memset(it, 0, sizeof *it);
        snprintf(it->text, sizeof it->text, "Download Playlist to %s...", mm_pd_get(i)->name);
        it->id = 33000 + i;
    }
}
static void open_submenu(mm_mainwnd *m, mm_req *r, int level, int item)
{
    mm_menu *p = &m->menus[level];
    mm_menu_item *it = &p->items[item];
    if (!it->sub || (it->flags & MM_MI_GRAYED) || level + 1 >= (int)(sizeof m->menus / sizeof m->menus[0])) return;
    if (m->nmenus > level + 1) r->popup_close = level + 2;
    m->nmenus = level + 2;
    p->child = item;
    mm_menu_from_def(&m->menus[level + 1], it->sub, it->nsub);
    menu_skins(m, &m->menus[level + 1]);
    menu_devices(m, &m->menus[level + 1]);
    menu_checks(m, m->menu_res, &m->menus[level + 1]);
    mm_menu_layout(&m->menus[level + 1]);
    r->popup = 1;
    r->popup_x = p->w - 4 - 3; r->popup_y = mm_menu_item_y(p, item) - 3;
    r->popup_w = 1; r->popup_h = 1;
}
static void exec_command(mm_mainwnd *m, int id, mm_req *r)
{
    static const struct { int id, view; } views[] = {
        { 33209, 0x1b4 }, { 33202, 0x1fc }, { 33203, 0x1cc }, { 33205, 0x22c }, { 33204, 0x34 },
        { 33207, 0x6c }, { 33206, 0x18 }, { 33208, 0x208 } };
    for (size_t i = 0; i < sizeof views / sizeof views[0]; i++)
        if (views[i].id == id) { m->db_view = views[i].view; r->redraw = 1; return; }
    if (m->menu_res == 310 && id >= 100 && id < 100 + m->nskins) { r->skin_pick = id - 100 + 1; return; }
    mm_el e = { 0 };
    switch (id) {
    case 32792: e.act = MM_ACT_SMALL; break;
    case 32791: e.act = MM_ACT_FULL; break;
    case 32788: e.act = MM_ACT_PAGE; e.arg = MM_PAGE_LIBRARY; break;
    case 33236: e.act = MM_ACT_PAGE; e.arg = MM_PAGE_RADIO; break;
    case 33268: e.act = MM_ACT_PAGE; e.arg = MM_PAGE_GUIDE; break;
    case 32787: e.act = MM_ACT_PAGE; e.arg = MM_PAGE_NOWPLAYING; break;
    case 32799: e.act = MM_ACT_CLOSE; break;
    case 32803: r->dialog = 135; return;
    case 32936: r->dialog = 103; return;
    case 32816: r->dialog = 148; return;
    case 32889: r->dialog = 130; return;
    case 32854: e.act = MM_ACT_PREV; break;
    case 32856: e.act = MM_ACT_PLAY; break;
    case 32857: e.act = MM_ACT_PAUSE; break;
    case 32858: e.act = MM_ACT_STOP; break;
    case 32859: e.act = MM_ACT_NEXT; break;
    case 32855: r->app_cmd = 32789; return;
    case 32864: case 32865: {
        int v = (int)lround(m->volume * 100) + (id == 32864 ? 10 : -10);
        if (v > 100) v = 100;
        if (v < 0) v = 0;
        sl_set(m, MM_SL_VOLUME, v);
        r->redraw = 1;
        return;
    }
    case 32866: r->app_cmd = 32866; return;
    case 32869: e.act = MM_ACT_SHUFFLE; e.arg = m->pl_tab; break;
    case 32868: r->app_cmd = 32868; return;
    case 32870: m->repeat = 0; r->redraw = 1; return;
    case 32871: m->repeat = 1; r->redraw = 1; return;
    case 32796:
        m->on_top = !m->on_top; r->app_cmd = 32796; r->redraw = 1; return;
    case 32904: case 33241: case 33259: case 33262: {
        mm_req q = mm_mainwnd_pl_command(m, id);
        if (q.audio) { r->audio = q.audio; r->audio_arg = q.audio_arg; }
        if (q.idle) r->idle = 1;
        r->redraw = 1;
        return;
    }
    case 32801:
        if (!m->pl_docked || !m->exp_docked) {
            if (!m->pl_docked) { m->pl_docked = 1; m->pl_w = 0; m->pl_anim = 0; }
            m->exp_docked = 1;
            layout(m); r->resize = 1; r->redraw = 1;
        }
        r->app_cmd = 32801;
        return;
    default:
        r->app_cmd = id;
        return;
    }
    do_action(m, &e, r);
}
mm_req mm_mainwnd_bar_menu(mm_mainwnd *m, int res)
{
    mm_req r = { 0 };
    for (int i = 0; i < m->nels; i++)
        if (m->els[i].act == MM_ACT_MENU && m->els[i].arg == res) { do_action(m, &m->els[i], &r); break; }
    return r;
}
void mm_mainwnd_focus_list(mm_mainwnd *m, int which)
{
    m->pl_focus = which == 0;
    m->grid_focus = which == 2;
}
mm_req mm_mainwnd_exec(mm_mainwnd *m, int id)
{
    mm_req r = { 0 };
    exec_command(m, id, &r);
    return r;
}
void mm_mainwnd_menu_render(mm_mainwnd *m, int level, mm_canvas *c)
{
    if (level >= 0 && level < m->nmenus) mm_menu_render(&m->menus[level], c);
}
void mm_mainwnd_menu_dismissed(mm_mainwnd *m)
{
    m->nmenus = 0; m->menu_pend_level = -1;
    m->menu_heading[0] = 0; m->hover[0] = 0;
}
#define MENU_SHOW_DELAY 400
mm_req mm_mainwnd_menu_timer(mm_mainwnd *m)
{
    mm_req r = req0();
    int L = m->menu_pend_level, i = m->menu_pend_item;
    m->menu_pend_level = -1;
    if (L >= 0 && L < m->nmenus && m->menus[L].hover == i && m->menus[L].child != i) {
        if (m->menus[L].items[i].sub) open_submenu(m, &r, L, i);
        else if (m->nmenus > L + 1) { r.popup_close = L + 2; m->nmenus = L + 1; m->menus[L].child = -1; }
        r.redraw = 1;
    }
    return r;
}
mm_req mm_mainwnd_menu_pointer(mm_mainwnd *m, int level, int kind, int x, int y)
{
    mm_req r = req0();
    if (level < 0 || level >= m->nmenus) return r;
    mm_menu *mn = &m->menus[level];
    int i = mm_menu_hit(mn, x, y);
    if (kind == MM_PTR_MOTION || kind == MM_PTR_LEAVE) {
        int h = kind == MM_PTR_LEAVE ? -1 : i;
        if (h != mn->hover) {
            mn->hover = h;
            r.redraw = 1;
            if (h >= 0 && h != mn->child) {
                m->menu_pend_level = level; m->menu_pend_item = h;
                r.oneshot_ms = MENU_SHOW_DELAY;
            }
        }
    } else if (kind == MM_PTR_UP && i >= 0 && !(mn->items[i].flags & MM_MI_GRAYED)) {
        if (mn->items[i].sub) {
            if (mn->child != i) open_submenu(m, &r, level, i);
            r.redraw = 1;
        } else {
            int id = mn->items[i].id;
            r.popup_close = 1;
            m->nmenus = 0;
            exec_command(m, id, &r);
            r.redraw = 1;
        }
    }
    return r;
}
static void sl_after_up(mm_mainwnd *m, int i, mm_req *r)
{
    if (i != MM_SL_PROGRESS && i != MM_SL_SMALL_PROGRESS) return;
    m->prog_drag = 0;
    if (m->playing) { r->audio = MM_AUD_SEEK; r->audio_arg = m->sl[i].level; }
}
static void sl_volume_req(mm_mainwnd *m, mm_req *r)
{
    if (!m->vol_changed) return;
    m->vol_changed = 0;
    r->audio = MM_AUD_VOLUME;
    r->audio_arg = m->sl[MM_SL_VOLUME].level;
}
static void list_append(mm_track **tl, int *n, int *cap, const mm_track *src)
{
    if (*n >= *cap) {
        int nc = *cap ? *cap * 2 : 64;
        mm_track *x = realloc(*tl, (size_t)nc * sizeof *x);
        if (!x) return;
        *tl = x; *cap = nc;
    }
    (*tl)[(*n)++] = *src;
}
void mm_mainwnd_set_cd(mm_mainwnd *m, const mm_track *tracks, int n, const char *status)
{
    snprintf(m->cd_status, sizeof m->cd_status, "%s", status ? status : "");
    int active = m->play_list == MM_PL_CD;
    mm_track **tl = active ? &m->tracks : &m->alt.t;
    int *pn = active ? &m->ntracks : &m->alt.n, *cap = active ? &m->cap_tracks : &m->alt.cap;
    int *cur = active ? &m->cur_track : &m->alt.cur;
    *pn = 0;
    for (int i = 0; i < n; i++) list_append(tl, pn, cap, &tracks[i]);
    if (*cur >= n) *cur = n ? 0 : -1;
    if (*cur < 0 && n) *cur = 0;
}
int mm_mainwnd_add_track(mm_mainwnd *m, const char *path, const char *title, const char *artist, int ms, int kbps)
{
    if (m->play_list != MM_PL_FILES) {
        mm_track t;
        memset(&t, 0, sizeof t);
        snprintf(t.path, sizeof t.path, "%s", path);
        snprintf(t.title, sizeof t.title, "%s", title && *title ? title : path);
        if (artist) snprintf(t.artist, sizeof t.artist, "%s", artist);
        t.ms = ms; t.kbps = kbps;
        list_append(&m->alt.t, &m->alt.n, &m->alt.cap, &t);
        if (m->alt.cur < 0) m->alt.cur = 0;
        return m->alt.n - 1;
    }
    if (m->ntracks >= m->cap_tracks) {
        int nc = m->cap_tracks ? m->cap_tracks * 2 : 64;
        mm_track *n = realloc(m->tracks, (size_t)nc * sizeof *n);
        if (!n) return -1;
        m->tracks = n; m->cap_tracks = nc;
    }
    mm_track *t = &m->tracks[m->ntracks];
    memset(t, 0, sizeof *t);
    snprintf(t->path, sizeof t->path, "%s", path);
    if (title && *title) snprintf(t->title, sizeof t->title, "%s", title);
    else {
        const char *b = strrchr(path, '/');
        snprintf(t->title, sizeof t->title, "%s", b ? b + 1 : path);
        char *dot = strrchr(t->title, '.');
        if (dot && dot != t->title) *dot = 0;
    }
    if (artist) snprintf(t->artist, sizeof t->artist, "%s", artist);
    t->ms = ms; t->kbps = kbps;
    if (m->cur_track < 0) m->cur_track = 0;
    return m->ntracks++;
}
int mm_mainwnd_next_index(const mm_mainwnd *m, int dir)
{
    if (m->ntracks <= 0) return -1;
    int i = (m->cur_track < 0 ? 0 : m->cur_track) + dir;
    if (i >= m->ntracks) return m->repeat ? 0 : -1;
    if (i < 0) return m->repeat ? m->ntracks - 1 : -1;
    return i;
}
void mm_mainwnd_track_started(mm_mainwnd *m, int idx)
{
    m->cur_track = idx;
    for (int i = 0; i < m->ntracks; i++) m->tracks[i].sel = i == idx;
    m->pl_anchor = m->pl_cursor = idx;
    m->playing = 1; m->paused = 0;
    const mm_track *t = &m->tracks[idx];
    snprintf(m->lcd_title, sizeof m->lcd_title, "%s", t->title);
    snprintf(m->lcd_artist, sizeof m->lcd_artist, "%s", t->artist);
    m->lcd_time[0] = 0;
    if (t->kbps > 0) snprintf(m->lcd_rate, sizeof m->lcd_rate, "%d", t->kbps);
    else m->lcd_rate[0] = 0;
}
void mm_mainwnd_preview_started(mm_mainwnd *m, const char *title, const char *artist, int kbps)
{
    m->playing = 1; m->paused = 0;
    snprintf(m->lcd_title, sizeof m->lcd_title, "%s", title);
    snprintf(m->lcd_artist, sizeof m->lcd_artist, "%s", artist);
    m->lcd_time[0] = 0;
    if (kbps > 0) snprintf(m->lcd_rate, sizeof m->lcd_rate, "%d", kbps);
    else m->lcd_rate[0] = 0;
}
void mm_mainwnd_track_stopped(mm_mainwnd *m)
{
    m->playing = 0; m->paused = 0;
    m->lcd_time[0] = 0;
    for (int i = MM_SL_PROGRESS; i < MM_SL_COUNT; i += 2) { m->sl[i].level = 0; m->sl[i].valid = 1; }
    m->sl[MM_SL_PROGRESS].level = m->sl[MM_SL_SMALL_PROGRESS].level = 0;
    m->sl[MM_SL_PROGRESS].valid = m->sl[MM_SL_SMALL_PROGRESS].valid = 1;
}
void mm_mainwnd_track_paused(mm_mainwnd *m, int paused) { m->paused = paused; }
void mm_mainwnd_track_position(mm_mainwnd *m, int elapsed_ms, int total_ms, double frac, int kbps)
{
    char a[16], b[16];
    unsigned e = (unsigned)(elapsed_ms > 0 ? elapsed_ms : 0) / 1000, t = (unsigned)(total_ms > 0 ? total_ms : 0) / 1000;
    snprintf(a, sizeof a, "%u:%02u", e / 60, e % 60);
    snprintf(b, sizeof b, "%u:%02u", t / 60, t % 60);
    if (!strcmp(b, "0:00")) snprintf(m->lcd_time, sizeof m->lcd_time, "%s", a);
    else snprintf(m->lcd_time, sizeof m->lcd_time, "%s / %s", a, b);
    if (kbps > 0) snprintf(m->lcd_rate, sizeof m->lcd_rate, "%d", kbps);
    if (!m->prog_drag) {
        int lv = (int)(frac * 1000);
        if (lv < 0) lv = 0;
        if (lv > 1000) lv = 1000;
        m->sl[MM_SL_PROGRESS].level = m->sl[MM_SL_SMALL_PROGRESS].level = lv;
        m->sl[MM_SL_PROGRESS].valid = m->sl[MM_SL_SMALL_PROGRESS].valid = 1;
    }
}
static mm_track *pl_shown(mm_mainwnd *m, int **n, int **cur, int **first)
{
    if (m->pl_tab == MM_PL_RADIO) { *n = &m->nradio_rows; *cur = &m->radio_sel; *first = &m->radio_first; return NULL; }
    int act = m->pl_tab == m->play_list;
    *n = act ? &m->ntracks : &m->alt.n;
    *cur = act ? &m->cur_track : &m->alt.cur;
    *first = act ? &m->pl_first : &m->alt.first;
    return act ? m->tracks : m->alt.t;
}
static long long pl_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}
static void pl_clamp(mm_mainwnd *m)
{
    int *n, *cur, *first;
    pl_shown(m, &n, &cur, &first);
    if (*first > *n - m->pl_vis) *first = *n - m->pl_vis;
    if (*first < 0) *first = 0;
    if (m->pl_tab == MM_PL_RADIO) m->radio_follow = *first >= *n - m->pl_vis;
}
static int pl_scrollbar(mm_mainwnd *m, int kind, int x, int y)
{
    int *n, *cur, *first;
    pl_shown(m, &n, &cur, &first);
    mm_rect b = m->pl_list;
    int vis = m->pl_vis, track = b.h - 2 * m->sbw, th = vis > 0 && *n > 0 ? track * vis / *n : track;
    if (th < 8) th = 8;
    if (m->pl_sbdrag) {
        if (kind == MM_PTR_MOTION && track - th > 0)
            *first = m->pl_sbf0 + (y - m->pl_sby0) * (*n - vis) / (track - th);
        if (kind == MM_PTR_UP) m->pl_sbdrag = 0;
        pl_clamp(m);
        return 1;
    }
    if (kind != MM_PTR_DOWN || !m->pl_sb || x < b.x + b.w - m->sbw) return 0;
    int ly = y - b.y, ty = m->sbw + (track - th) * *first / (*n - vis > 0 ? *n - vis : 1);
    if (ly < m->sbw) (*first)--;
    else if (ly >= b.h - m->sbw) (*first)++;
    else if (ly < ty) *first -= vis;
    else if (ly >= ty + th) *first += vis;
    else { m->pl_sbdrag = 1; m->pl_sby0 = y; m->pl_sbf0 = *first; }
    pl_clamp(m);
    return 1;
}
static void pl_press(mm_mainwnd *m, int y, int rclick, mm_req *r)
{
    if (m->pl_tab == MM_PL_RADIO) {
        int i = m->radio_first + (y - m->pl_list.y) / m->ls_pl.rowh;
        m->pl_focus = 1; r->redraw = 1;
        if (i < 0 || i >= m->nradio_rows) { m->radio_sel = -1; return; }
        m->radio_sel = i;
        long long now = pl_now();
        int dbl = !rclick && m->click_row == i && now - m->click_ms < 500;
        m->click_row = dbl ? -1 : i; m->click_ms = now;
        if (dbl) r->radio_play = i + 1;
        return;
    }
    int *n, *cur, *first;
    mm_track *t = pl_shown(m, &n, &cur, &first);
    int i = *first + (y - m->pl_list.y) / m->ls_pl.rowh;
    m->pl_focus = 1;
    if (i >= 0 && i < *n) m->pl_cursor = i;
    r->redraw = 1;
    if (i < 0 || i >= *n) {
        if (!rclick) for (int k = 0; k < *n; k++) t[k].sel = 0;
        return;
    }
    if (rclick) {
        if (!t[i].sel) { for (int k = 0; k < *n; k++) t[k].sel = 0; t[i].sel = 1; m->pl_anchor = i; }
        return;
    }
    if (m->mods & 1) {
        int a = m->pl_anchor >= 0 && m->pl_anchor < *n ? m->pl_anchor : i;
        if (!(m->mods & 2)) for (int k = 0; k < *n; k++) t[k].sel = 0;
        for (int k = a < i ? a : i; k <= (a < i ? i : a); k++) t[k].sel = 1;
    } else if (m->mods & 2) {
        t[i].sel = !t[i].sel; m->pl_anchor = i;
    } else {
        for (int k = 0; k < *n; k++) t[k].sel = 0;
        t[i].sel = 1; m->pl_anchor = i;
    }
    long long now = pl_now();
    int dbl = !(m->mods & 3) && m->click_row == i && now - m->click_ms < 500;
    m->click_row = dbl ? -1 : i; m->click_ms = now;
    if (dbl) {
        if (m->pl_tab != m->play_list) swap_lists(m);
        r->audio = MM_AUD_PLAY; r->audio_arg = i; r->first_play = 1;
    } else if (!m->playing || m->pl_tab != m->play_list) *cur = i;
}
mm_req mm_mainwnd_pl_key(mm_mainwnd *m, unsigned code, unsigned mods)
{
    mm_req r = req0();
    int *n, *cur, *first;
    mm_track *t = pl_shown(m, &n, &cur, &first);
    if (!*n) return r;
    int vis = m->pl_vis > 0 ? m->pl_vis : 1;
    if (!t) {
        int c = *cur >= 0 && *cur < *n ? *cur : *n - 1, to;
        switch (code) {
        case KEY_UP: to = *cur < 0 ? c : c - 1; break;
        case KEY_DOWN: to = *cur < 0 ? c : c + 1; break;
        case KEY_PAGEUP: to = c - vis; break;
        case KEY_PAGEDOWN: to = c + vis; break;
        case KEY_HOME: to = 0; break;
        case KEY_END: to = *n - 1; break;
        case KEY_ENTER: case KEY_KPENTER:
            if (*cur >= 0) { r.radio_play = *cur + 1; r.redraw = 1; }
            return r;
        default: return r;
        }
        if (to < 0) to = 0;
        if (to > *n - 1) to = *n - 1;
        *cur = to;
        if (to < *first) *first = to;
        if (to >= *first + vis) *first = to - vis + 1;
        pl_clamp(m);
        r.redraw = 1;
        return r;
    }
    int c = m->pl_cursor >= 0 && m->pl_cursor < *n ? m->pl_cursor : *cur >= 0 && *cur < *n ? *cur : 0;
    int to;
    switch (code) {
    case KEY_UP: to = m->pl_cursor < 0 ? c : c - 1; break;
    case KEY_DOWN: to = m->pl_cursor < 0 ? c : c + 1; break;
    case KEY_PAGEUP: to = c - vis; break;
    case KEY_PAGEDOWN: to = c + vis; break;
    case KEY_HOME: to = 0; break;
    case KEY_END: to = *n - 1; break;
    case KEY_ENTER: case KEY_KPENTER:
        if (m->pl_cursor < 0) return r;
        if (m->pl_tab != m->play_list) swap_lists(m);
        r.audio = MM_AUD_PLAY; r.audio_arg = m->pl_cursor; r.first_play = 1; r.redraw = 1;
        return r;
    default: return r;
    }
    if (to < 0) to = 0;
    if (to > *n - 1) to = *n - 1;
    if ((mods & MM_MOD_SHIFT)) {
        int a = m->pl_anchor >= 0 && m->pl_anchor < *n ? m->pl_anchor : c;
        m->pl_anchor = a;
        for (int k = 0; k < *n; k++) t[k].sel = 0;
        for (int k = a < to ? a : to; k <= (a < to ? to : a); k++) t[k].sel = 1;
    } else {
        for (int k = 0; k < *n; k++) t[k].sel = 0;
        t[to].sel = 1; m->pl_anchor = to;
    }
    m->pl_cursor = to;
    if (!m->playing || m->pl_tab != m->play_list) *cur = to;
    if (to < *first) *first = to;
    if (to >= *first + vis) *first = to - vis + 1;
    pl_clamp(m);
    r.redraw = 1;
    return r;
}
mm_req mm_mainwnd_pl_command(mm_mainwnd *m, int id)
{
    mm_req r = req0();
    int *n, *cur, *first;
    mm_track *t = pl_shown(m, &n, &cur, &first);
    if (!t) return r;
    int act = m->pl_tab == m->play_list;
    r.redraw = 1;
    switch (id) {
    case 33259:
        for (int k = 0; k < *n; k++) t[k].sel = 1;
        break;
    case 33262: {
        int k = 0;
        while (k < *n && !t[k].sel) k++;
        if (k == *n) k = *cur;
        if (k < 0 || k >= *n) break;
        if (!act) swap_lists(m);
        r.audio = MM_AUD_PLAY; r.audio_arg = k; r.first_play = 1;
        break;
    }
    case 32904:
        if (act && m->playing) r.audio = MM_AUD_STOP;
        *n = 0; *cur = -1; *first = 0;
        m->pl_anchor = -1; m->click_row = -1;
        break;
    case 33241: {
        if (act && m->playing && *cur >= 0 && *cur < *n && t[*cur].sel) r.audio = MM_AUD_STOP;
        int w = 0, c = *cur, removed_cur = 0;
        for (int k = 0; k < *n; k++) {
            if (t[k].sel) { if (k < *cur) c--; else if (k == *cur) removed_cur = 1; continue; }
            if (w != k) t[w] = t[k];
            w++;
        }
        *n = w;
        if (removed_cur && c >= w) c = w - 1;
        *cur = w ? c : -1;
        m->pl_anchor = -1; m->click_row = -1;
        pl_clamp(m);
        break;
    }
    }
    if (act && *n == 0 && (id == 32904 || id == 33241) && !(m->playing && !r.audio)) {
        m->lcd_title[0] = m->lcd_artist[0] = m->lcd_time[0] = m->lcd_rate[0] = 0;
        r.idle = 1;
    }
    return r;
}
mm_req mm_mainwnd_wheel(mm_mainwnd *m, int win, int x, int y, int notches)
{
    mm_req r = req0();
    r.win = win;
    if (m->nmenus) return r;
    const mm_el *e = hit(m, win, x, y);
    if (!e) return r;
    if (e->kind == MM_EL_GRID && m->lg) { r.redraw = mm_libgrid_wheel(m->lg, notches); return r; }
    if (e->kind == MM_EL_PAGE && m->page_pointer) { r.redraw = m->page_pointer(m->page_user, MM_PTR_WHEEL, x - m->page_ox, y - m->page_oy, notches); return r; }
    if (e->kind == MM_EL_PLIST) {
        int *n, *cur, *first;
        pl_shown(m, &n, &cur, &first);
        int f = *first;
        *first += 3 * notches;
        pl_clamp(m);
        r.redraw = *first != f;
    }
    return r;
}
mm_req mm_mainwnd_pointer(mm_mainwnd *m, int win, int kind, int x, int y)
{
    mm_req r = req0();
    r.win = win;
    if (m->resizing) {
        if (win != m->rs_win) return r;
        if (kind == MM_PTR_MOTION) {
            int dx = x - m->rs_x, dy = y - m->rs_y;
            if (m->resizing == 2) {
                int w = m->rs_w + dx;
                if (w < m->pl_drag_min_w) w = m->pl_drag_min_w;
                if (w != m->pl_w) { m->pl_w = w; m->pl_anim = 0; layout(m); r.resize = 1; }
            } else if (m->resizing == 3) {
                int w = m->rs_w + dx, h = m->rs_h + dy;
                int mw, mh;
                mm_mainwnd_min_size(m, MM_WIN_PLAYLIST, &mw, &mh);
                if (w < mw) w = mw;
                if (h < mh) h = mh;
                if (w != m->pl_fw || h != m->pl_fh) { m->pl_fw = w; m->pl_fh = h; m->pl_fsized = 1; layout(m); r.resize = 1; }
            } else {
                int w = m->rs_w + (m->rs_kind == MM_EL_GRIP_VH ? dx : 0);
                int h = m->rs_h + dy;
                if (w < m->exp_min_w) w = m->exp_min_w;
                if (h < m->exp_min_h) h = m->exp_min_h;
                if (w != m->exp_w || h != m->exp_h) {
                    m->exp_w = w; m->exp_h = m->exp_target_h = h;
                    layout(m);
                    r.resize = 1;
                }
            }
        } else if (kind == MM_PTR_UP) {
            if (m->resizing == 2) m->pl_size = m->pl_w;
            m->resizing = 0;
        }
        return r;
    }
    const mm_el *e = hit(m, win, x, y);
    if (mm_sb_skinned(m->theme)) {
        int lh = MM_SB_NONE, ph = MM_SB_NONE, ch = 0;
        if (m->lg && e && e->kind == MM_EL_GRID) lh = mm_libgrid_sb_part(m->lg, x, y);
        if (e && e->kind == MM_EL_PLIST && m->pl_sb) {
            int *n, *cur, *first;
            pl_shown(m, &n, &cur, &first);
            ph = mm_sb_part((mm_rect){ m->pl_list.x + m->pl_list.w - m->sbw, m->pl_list.y, m->sbw, m->pl_list.h }, *first, *n, m->pl_vis, x, y);
        }
        if (kind == MM_PTR_LEAVE) lh = ph = MM_SB_NONE;
        if (m->lg) {
            int pr = kind == MM_PTR_DOWN ? lh : kind == MM_PTR_UP ? MM_SB_NONE : m->lg->sb_press;
            if (lh != m->lg->sb_hover || pr != m->lg->sb_press) { m->lg->sb_hover = lh; m->lg->sb_press = pr; ch = 1; }
        }
        int pr = kind == MM_PTR_DOWN ? ph : kind == MM_PTR_UP ? MM_SB_NONE : m->pl_sbpress;
        if (ph != m->pl_sbhover || pr != m->pl_sbpress) { m->pl_sbhover = ph; m->pl_sbpress = pr; ch = 1; }
        if (ch) r.redraw = 1;
    }
    if (m->lg && (m->lg->sb_drag || (e && e->kind == MM_EL_GRID && kind == MM_PTR_DOWN && !m->nmenus &&
                                     col_divider_at(m, win, x, y) < 0))) {
        int res = mm_libgrid_pointer(m->lg, (int)kind, x, y, m->mods);
        m->grid_focus = 1;
        if (res == MM_LG_PLAY) r.app_cmd = 39010;
        if (res) r.redraw = 1;
        return r;
    }
    if (kind == MM_PTR_DOWN && !(e && e->kind == MM_EL_GRID)) m->grid_focus = 0;
    if (m->page_pointer && (m->page_drag || (e && e->kind == MM_EL_PAGE && !m->nmenus))) {
        if (kind == MM_PTR_DOWN) m->page_drag = 1;
        if (kind == MM_PTR_UP) m->page_drag = 0;
        r.redraw = m->page_pointer(m->page_user, (int)kind, x - m->page_ox, y - m->page_oy, 0);
        if (kind != MM_PTR_LEAVE) return r;
    }
    if (m->pl_sbdrag || (e && e->kind == MM_EL_PLIST && kind == MM_PTR_DOWN && !m->nmenus)) {
        if (pl_scrollbar(m, kind, x, y)) { r.redraw = 1; return r; }
        pl_press(m, y, 0, &r);
        return r;
    }
    if (kind == MM_PTR_DOWN) m->pl_focus = 0;
    if (m->sl_active >= 0) {
        int i = m->sl_active;
        if (kind == MM_PTR_MOTION) { sl_move(m, i, x, y, 1); r.redraw = 1; }
        else if (kind == MM_PTR_UP) { sl_up(m, i, x, y); r.redraw = 1; sl_after_up(m, i, &r); }
        sl_volume_req(m, &r);
        return r;
    }
    if (kind == MM_PTR_MOTION || kind == MM_PTR_LEAVE) {
        for (int i = 0; i < MM_SL_COUNT; i++) {
            mm_slider *sl = &m->sl[i];
            int st = kind == MM_PTR_MOTION && sl->win == win && !m->press[0] && in_rect(sl->knob, x, y) ? 2 : 0;
            if (sl->state != st) { sl->state = st; r.redraw = 1; }
        }
    }
    if (kind == MM_PTR_DOWN && m->nmenus > 0) {
        r.popup_close = 1; mm_mainwnd_menu_dismissed(m); r.redraw = 1;
    }
    if (kind == MM_PTR_DOWN && e && e->kind == MM_EL_SLIDER) {
        sl_down(m, e->arg, x, y);
        if (e->arg == MM_SL_PROGRESS || e->arg == MM_SL_SMALL_PROGRESS) m->prog_drag = 1;
        if (m->sl_active < 0) m->sl_pending_up = e->arg + 1;
        sl_volume_req(m, &r);
        r.redraw = 1;
        return r;
    }
    if (kind == MM_PTR_UP && m->sl_pending_up) {
        int i = m->sl_pending_up - 1;
        m->sl_pending_up = 0;
        sl_after_up(m, i, &r);
        return r;
    }
    if (kind == MM_PTR_MOTION || kind == MM_PTR_LEAVE) {
        const mm_rect *z = &m->folder_zone;
        int on = 0;
        if (kind == MM_PTR_MOTION && z->w > 0 && !m->press[0] && win == m->folder_win) {
            int inx = x >= z->x && x < z->x + z->w;
            on = m->folder_hot_on ? inx && y >= z->y : inx && y >= z->y && y < z->y + z->h;
        }
        if (on != m->folder_hot_on) { m->folder_hot_on = on; r.redraw = 1; }
    }
    if (m->det_arm) {
        if (kind == MM_PTR_UP || kind == MM_PTR_LEAVE) { m->det_arm = 0; return r; }
        if (kind == MM_PTR_MOTION && (abs(x - m->det_x) >= 14 || abs(y - m->det_y) >= 14)) {
            m->det_arm = 0;
            m->exp_docked = 0;
            layout(m);
            r.resize = 1; r.redraw = 1; r.detach = 1;
        }
        if (kind == MM_PTR_MOTION) return r;
    }
    switch (kind) {
    case MM_PTR_MOTION:
        if (m->col_drag) {
            int i = m->col_drag - 1, w = x + 1 - m->col_x0[i];
            if (w < 16) w = 16;
            if (m->col_slot[i] >= 0 && m->colw[m->col_slot[i]] != w) { m->colw[m->col_slot[i]] = w; r.redraw = 1; }
            r.cursor = MM_CURSOR_SIZE_WE;
            break;
        }
        if (col_divider_at(m, win, x, y) >= 0 && !m->press[0]) { r.cursor = MM_CURSOR_SIZE_WE; break; }
        if (m->press[0]) {
            int in = e && !strcmp(e->id, m->press);
            if (in != m->press_inside) { m->press_inside = in; r.redraw = 1; }
        } else {
            const char *id = e && e->kind != MM_EL_GRIP_V && e->kind != MM_EL_GRIP_VH && e->kind != MM_EL_GRIP_H &&
                             e->kind != MM_EL_HEADER ? e->id : "";
            if (strcmp(id, m->hover)) { snprintf(m->hover, sizeof m->hover, "%s", id); r.redraw = 1; }
        }
        r.cursor = e && e->kind == MM_EL_GRIP_V ? MM_CURSOR_SIZE_NS
                 : e && e->kind == MM_EL_GRIP_VH ? MM_CURSOR_SIZE_NWSE
                 : e && e->kind == MM_EL_GRIP_H ? MM_CURSOR_SIZE_WE : MM_CURSOR_ARROW;
        break;
    case MM_PTR_DOWN:
        if (m->nmenus > 0) { r.popup_close = 1; mm_mainwnd_menu_dismissed(m); r.redraw = 1; }
        if (m->menu_win != win && !m->nmenus) m->menu_win = win;
        {
            int dv = col_divider_at(m, win, x, y);
            if (dv >= 0 && m->col_slot[dv] >= 0) { m->col_drag = dv + 1; r.cursor = MM_CURSOR_SIZE_WE; break; }
        }
        if (e && m->compositor_resize && (win == MM_WIN_PLAYLIST || win == MM_WIN_EXPANSION) &&
            (e->kind == MM_EL_GRIP_V || e->kind == MM_EL_GRIP_VH || e->kind == MM_EL_GRIP_H || !strcmp(e->id, "#pl_grip"))) {
            r.begin_resize = e->kind == MM_EL_GRIP_V ? 2 : e->kind == MM_EL_GRIP_H ? 8 : 10;
            r.win = win;
            return r;
        }
        if (e && !strcmp(e->id, "#pl_grip")) {
            m->resizing = m->pl_docked ? 2 : 3; m->rs_kind = e->kind; m->rs_win = win;
            m->rs_x = x; m->rs_y = y;
            m->rs_w = m->pl_docked ? m->pl_w : m->pl_fw; m->rs_h = m->pl_fh;
        } else if (e && (e->kind == MM_EL_GRIP_V || e->kind == MM_EL_GRIP_VH)) {
            m->resizing = 1; m->rs_kind = e->kind; m->rs_win = win;
            m->rs_x = x; m->rs_y = y; m->rs_w = m->exp_w; m->rs_h = m->exp_h;
            m->exp_anim = 0;
        } else if (e) {
            snprintf(m->press, sizeof m->press, "%s", e->id);
            m->press_inside = 1;
            m->hover[0] = 0;
            r.redraw = 1;
        } else if (!m->split && win == MM_WIN_MAIN && m->mode == MM_MODE_FULL && m->exp_docked && m->exp_visible &&
                   y >= m->expansion.y && x < m->expansion.x + m->expansion.w) {
            m->det_arm = 1; m->det_x = x; m->det_y = y;
        } else {
            int ad[4];
            if (win == MM_WIN_MAIN && m->mode == MM_MODE_FULL && mm_ini_ints(mm_theme_ini(m->theme), "MMJBPlayer", "ArtDim", ad, 4) == 4 &&
                x >= ad[0] && y >= ad[1] && x < ad[2] && y < ad[3]) {
                long long now = pl_now();
                int dbl = now - m->art_click_ms < 500 && abs(x - m->art_click_x) < 5 && abs(y - m->art_click_y) < 5;
                m->art_click_ms = dbl ? 0 : now; m->art_click_x = x; m->art_click_y = y;
                if (dbl) {
                    if (!m->media_visible) r.app_cmd = 32918;
                    break;
                }
            }
            r.move = 1;
        }
        break;
    case MM_PTR_UP:
        if (m->col_drag) { m->col_drag = 0; r.cols_changed = 1; r.redraw = 1; break; }
        if (m->press[0]) {
            const mm_el *pe = find_el(m, m->press);
            int fire = pe && m->press_inside;
            mm_el copy = pe ? *pe : (mm_el){ 0 };
            m->press[0] = 0;
            if (e) snprintf(m->hover, sizeof m->hover, "%s", e->id);
            r.redraw = 1;
            const mm_rect *z = &m->folder_zone;
            if (fire && copy.act == MM_ACT_SORT && copy.arg == 0 && z->w > 0 && win == m->folder_win &&
                x >= z->x && x < z->x + z->w && y >= z->y && y < z->y + z->h) {
                m->menu_win = win;
                open_folder_menu(m, &r, x, y);
            } else if (fire) do_action(m, &copy, &r);
        }
        break;
    case MM_PTR_RDOWN: {
        if (m->nmenus > 0) { r.popup_close = 1; mm_mainwnd_menu_dismissed(m); }
        if (e && e->kind == MM_EL_PLIST && !(m->pl_sb && x >= m->pl_list.x + m->pl_list.w - m->sbw)) {
            pl_press(m, y, 1, &r);
            if (m->pl_tab == MM_PL_RADIO) break;
            m->menu_win = win;
            open_menu(m, &r, 212, x, y, 1, 1);
            break;
        }
        if (e && e->kind == MM_EL_GRID && m->lg) {
            mm_libgrid_rclick(m->lg, x, y);
            m->grid_focus = 1;
            m->menu_win = win;
            open_menu(m, &r, 157, x, y, 1, 1);
            r.redraw = 1;
            break;
        }
        if (e && e->kind != MM_EL_GRIP_V && e->kind != MM_EL_GRIP_VH && e->kind != MM_EL_GRIP_H) break;
        if (m->mode == MM_MODE_SMALL && win != MM_WIN_MAIN) break;
        int ad[4];
        const mm_ini *ini = mm_theme_ini(m->theme);
        int art = m->mode == MM_MODE_FULL && mm_ini_ints(ini, "MMJBPlayer", "ArtDim", ad, 4) == 4 &&
                  x >= ad[0] && y >= ad[1] && x < ad[2] && y < ad[3];
        m->menu_win = win;
        open_menu(&*m, &r, art ? 310 : 105, x, y, 1, 1);
        r.redraw = 1;
        break;
    }
    case MM_PTR_LEAVE:
        if (m->hover[0]) { m->hover[0] = 0; r.redraw = 1; }
        if (m->press[0]) { m->press_inside = 0; r.redraw = 1; }
        break;
    }
    return r;
}
mm_req mm_mainwnd_tick(mm_mainwnd *m)
{
    mm_req r = req0();
    if (m->pl_anim > 0) {
        m->pl_w += m->pl_step;
        if (m->pl_w >= m->pl_full_w) { m->pl_w = m->pl_full_w; m->pl_anim = 0; }
    } else if (m->pl_anim < 0) {
        m->pl_w -= m->pl_step;
        if (m->pl_w <= m->pl_min_w) { m->pl_w = m->pl_min_w; m->pl_anim = 0; }
    }
    if (m->exp_anim > 0) {
        m->exp_h += m->exp_step;
        if (m->exp_h >= m->exp_target_h) { m->exp_h = m->exp_target_h; m->exp_anim = 0; }
    } else if (m->exp_anim < 0) {
        m->exp_h -= m->exp_step;
        if (m->exp_h <= m->exp_min_h) {
            m->exp_h = m->exp_target_h;
            m->exp_visible = 0; m->exp_anim = 0;
        }
    }
    if (!m->exp_anim && !m->pl_anim) r.timer_ms = 0;
    layout(m);
    r.resize = 1;
    return r;
}
void mm_mainwnd_load_state(mm_mainwnd *m)
{
    const mm_ini *ini = mm_theme_ini(m->theme);
    int r[4];
    if (mm_settings_load_rect("Expansion Window", r)) {
        int w = r[2] - r[0], h = r[3] - r[1];
        int margins = mm_ini_int(ini, "Expansion", "MarginTop", 0) + mm_ini_int(ini, "Expansion", "MarginBottom", 0);
        if (h <= margins) h = m->exp_min_h;
        if (w >= m->exp_min_w && w > 0) m->exp_w = w;
        m->exp_h = m->exp_target_h = h;
    }
    m->pl_size = mm_settings_get_int("MainApp", "PLSize", -1);
    if (m->pl_size < m->pl_min_w) m->pl_size = 0;
    m->pl_w = 0;
    m->pl_docked = mm_settings_get_int("MainApp", "PLDocked", 1) != 0;
    m->on_top = mm_settings_get_int("MainApp", "OnTop", 0) != 0;
    if (mm_settings_load_rect("PLWndRect", r) && r[2] - r[0] > 0 && r[3] - r[1] > 0) {
        m->pl_fw = r[2] - r[0]; m->pl_fh = r[3] - r[1]; m->pl_fsized = 1;
    }
    m->exp_docked = mm_settings_get_int("MainApp", "ExpDocked", 1) != 0;
    layout(m);
}
void mm_mainwnd_save_state(mm_mainwnd *m)
{
    if (m->mode == MM_MODE_FULL && m->exp_visible && !m->exp_anim) {
        int r[4] = { 0, 0, m->exp_w, m->exp_h };
        if (m->exp_docked) { r[1] = m->player.h; r[3] = m->player.h + m->exp_h; }
        mm_settings_set_rect("Expansion Window", r);
    }
    mm_settings_set_int("MainApp", "PLSize", m->pl_docked ? m->pl_w : m->pl_size);
    mm_settings_set_int("MainApp", "PLDocked", m->pl_docked);
    mm_settings_set_int("MainApp", "OnTop", m->on_top);
    int pr[4] = { 0, 0, m->pl_fw, m->pl_fh };
    mm_settings_set_rect("PLWndRect", pr);
    mm_settings_set_int("MainApp", "ExpDocked", m->exp_docked);
}
const mm_track *mm_mainwnd_files(const mm_mainwnd *m, int *n)
{
    if (m->play_list == MM_PL_FILES) { *n = m->ntracks; return m->tracks; }
    *n = m->alt.n; return m->alt.t;
}
int mm_mainwnd_art_rect(mm_mainwnd *m, mm_rect *r)
{
    int ad[4];
    if (m->mode != MM_MODE_FULL || mm_ini_ints(mm_theme_ini(m->theme), "MMJBPlayer", "ArtDim", ad, 4) != 4) return 0;
    *r = mm_rect_ltrb(ad[0], ad[1], ad[2], ad[3]);
    return r->w > 0 && r->h > 0;
}
