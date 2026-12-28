#include "recwnd.h"
#include "skinext.h"
#include "dialog.h"
#include "controls.h"
#include "mainwnd.h"
#include "../gfx/region.h"
#include "../gfx/text.h"
#include "../platform/window.h"
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
static int g_rowh = 16, g_sbw = 17;
#define ROWH g_rowh
#define SBW g_sbw
static const int colw[5] = { 20, 15, 150, 75, 40 };
#define FACE 0xfff0f0f0u
#define HILITE 0xffffffffu
#define LIGHT 0xffe3e3e3u
#define SHADOW 0xffa0a0a0u
#define DKSHAD 0xff696969u
#define TEXTC 0xff000000u
static const mm_canvas *wide_tile(mm_theme *t, const char *key)
{
    const char *own = mm_ini_get(mm_theme_ini(t), "MMJBRecorder", key);
    return mm_theme_bitmap(t, own ? own : mm_ini_get(mm_theme_ini(t), "MMJB_WideDefaults", key));
}
static const mm_canvas *bkg(mm_theme *t)
{
    const char *f = mm_ini_get(mm_theme_ini(t), "MMJBRecorder", "BkgBmpFile");
    return mm_theme_bitmap(t, f && *f ? f : "mmrecbk.bmp");
}
void mm_recwnd_set_theme(mm_recwnd *r, mm_theme *t)
{
    r->theme = t;
    const mm_canvas *b = bkg(t);
    r->h = b ? b->h : 156;
    mm_recwnd_set_rack(r, r->rack_pw, r->rack_plw);
}
void mm_recwnd_set_rack(mm_recwnd *r, int player_w, int playlist_w)
{
    r->rack_pw = player_w; r->rack_plw = playlist_w;
    mm_rect cb = { 0 };
    if (!mm_theme_dim(r->theme, "GL_Close2Button", &cb)) mm_theme_dim(r->theme, "GL_CloseButton", &cb);
    int calc = player_w - playlist_w + cb.w;
    int mx = mm_ini_int(mm_theme_ini(r->theme), "MMJBRecorder", "MinX", 0);
    r->min_w = mx > calc ? mx : calc;
    if (r->min_w < 1) r->min_w = 1;
    if (r->w < r->min_w) r->w = r->min_w;
}
void mm_recwnd_init(mm_recwnd *r, mm_theme *t, int saved_w)
{
    memset(r, 0, sizeof *r);
    r->edit_row = -1; r->click_row = -1; r->wave_pct = -1;
    mm_rect pd;
    r->w = saved_w > 0 ? saved_w : mm_theme_dim(t, "MMJBPlayer", &pd) ? pd.w : 633;
    mm_recwnd_set_theme(r, t);
}
int mm_recwnd_rows(const mm_recwnd *r) { return r->disc ? r->disc->ntracks : 0; }
static void add_el(mm_recwnd *r, mm_rect rc, const char *id, int act, int arg)
{
    if (r->nels >= (int)(sizeof r->els / sizeof r->els[0])) return;
    r->els[r->nels].r = rc;
    snprintf(r->els[r->nels].id, sizeof r->els[0].id, "%s", id);
    r->els[r->nels].act = act; r->els[r->nels].arg = arg;
    r->nels++;
}
static int rec_margin(mm_theme *t, const char *key, int def)
{
    int v = mm_theme_ui_int(t, "MMJBRecorder", key);
    return v == MM_THEME_NOINT ? def : v;
}
static void grid_rect(mm_recwnd *r)
{
    const mm_ini *ini = mm_theme_ini(r->theme);
    const mm_canvas *b = bkg(r->theme);
    int bw = b ? b->w : 258;
    (void)ini;
    int ml = rec_margin(r->theme, "MarginLeft", 10), mt = rec_margin(r->theme, "MarginTop", 30);
    int mr = rec_margin(r->theme, "MarginRight", 10), mb = rec_margin(r->theme, "MarginBottom", 10);
    r->grid = mm_rect_ltrb(ml + bw, mt, r->w - mr, r->h - mb);
}
static void hline(mm_canvas *c, int x, int y, int w, uint32_t col) { if (w > 0) mm_fill(c, (mm_rect){ x, y, w, 1 }, col); }
static void vline(mm_canvas *c, int x, int y, int h, uint32_t col) { if (h > 0) mm_fill(c, (mm_rect){ x, y, 1, h }, col); }
static void raised(mm_canvas *c, mm_rect r)
{
    hline(c, r.x, r.y, r.w - 1, LIGHT); vline(c, r.x, r.y, r.h - 1, LIGHT);
    hline(c, r.x + 1, r.y + 1, r.w - 3, HILITE); vline(c, r.x + 1, r.y + 1, r.h - 3, HILITE);
    hline(c, r.x, r.y + r.h - 1, r.w, DKSHAD); vline(c, r.x + r.w - 1, r.y, r.h, DKSHAD);
    hline(c, r.x + 1, r.y + r.h - 2, r.w - 2, SHADOW); vline(c, r.x + r.w - 2, r.y + 1, r.h - 2, SHADOW);
}
static void arrow(mm_canvas *c, int cx, int cy, int up, uint32_t col)
{
    for (int i = 0; i < 4; i++) hline(c, cx - i, up ? cy - 2 + i : cy + 1 - i, 2 * i + 1, col);
}
static int sb_id_part(const char *id)
{
    return !strcmp(id, "#sb_up") ? MM_SB_UP : !strcmp(id, "#sb_dn") ? MM_SB_DOWN : !strcmp(id, "#sb_thumb") ? MM_SB_THUMB
         : !strcmp(id, "#sb_pgup") ? MM_SB_PGUP : !strcmp(id, "#sb_pgdn") ? MM_SB_PGDN : MM_SB_NONE;
}
static void scrollbar(mm_recwnd *r, mm_canvas *c, mm_rect s, int rows, int vis)
{
    if (mm_sb_skinned(r->theme)) {
        mm_sb_draw(c, r->theme, s, r->first, rows, vis, r->press[0] ? MM_SB_NONE : sb_id_part(r->hover),
                   r->press_in ? sb_id_part(r->press) : MM_SB_NONE);
        add_el(r, (mm_rect){ s.x, s.y, s.w, SBW }, "#sb_up", MM_RA_NONE, -1);
        add_el(r, (mm_rect){ s.x, s.y + s.h - SBW, s.w, SBW }, "#sb_dn", MM_RA_NONE, 1);
        int track = s.h - 2 * SBW;
        if (rows <= vis || track < 8) return;
        int th = track * vis / rows; if (th < 8) th = 8;
        int maxf = rows - vis;
        int ty = s.y + SBW + (track - th) * r->first / (maxf > 0 ? maxf : 1);
        add_el(r, (mm_rect){ s.x, ty, s.w, th }, "#sb_thumb", MM_RA_NONE, 0);
        add_el(r, (mm_rect){ s.x, s.y + SBW, s.w, ty - s.y - SBW }, "#sb_pgup", MM_RA_NONE, 0);
        add_el(r, (mm_rect){ s.x, ty + th, s.w, s.y + s.h - SBW - ty - th }, "#sb_pgdn", MM_RA_NONE, 0);
        return;
    }
    mm_fill(c, s, 0xfff4f4f4u);
    mm_rect up = { s.x, s.y, s.w, SBW }, dn = { s.x, s.y + s.h - SBW, s.w, SBW };
    int pu = !strcmp(r->press, "#sb_up") && r->press_in, pd = !strcmp(r->press, "#sb_dn") && r->press_in;
    mm_fill(c, up, FACE); mm_fill(c, dn, FACE);
    if (pu) { hline(c, up.x, up.y, up.w, SHADOW); vline(c, up.x, up.y, up.h, SHADOW); } else raised(c, up);
    if (pd) { hline(c, dn.x, dn.y, dn.w, SHADOW); vline(c, dn.x, dn.y, dn.h, SHADOW); } else raised(c, dn);
    int en = rows > vis;
    arrow(c, up.x + up.w / 2 + pu, up.y + up.h / 2 + pu, 1, en ? TEXTC : SHADOW);
    arrow(c, dn.x + dn.w / 2 + pd, dn.y + dn.h / 2 + pd, 0, en ? TEXTC : SHADOW);
    add_el(r, up, "#sb_up", MM_RA_NONE, -1);
    add_el(r, dn, "#sb_dn", MM_RA_NONE, 1);
    int track = s.h - 2 * SBW;
    if (!en || track < 8) return;
    int th = track * vis / rows; if (th < 8) th = 8;
    int maxf = rows - vis;
    int ty = s.y + SBW + (track - th) * r->first / (maxf > 0 ? maxf : 1);
    mm_rect tr = { s.x, ty, s.w, th };
    mm_fill(c, tr, FACE);
    raised(c, tr);
    add_el(r, tr, "#sb_thumb", MM_RA_NONE, 0);
    add_el(r, (mm_rect){ s.x, s.y + SBW, s.w, ty - s.y - SBW }, "#sb_pgup", MM_RA_NONE, 0);
    add_el(r, (mm_rect){ s.x, ty + th, s.w, s.y + s.h - SBW - ty - th }, "#sb_pgdn", MM_RA_NONE, 0);
}
static void checkbox(mm_canvas *c, int x, int y, int on)
{
    mm_rect b = { x, y, 13, 13 };
    hline(c, b.x, b.y, 12, SHADOW); vline(c, b.x, b.y, 12, SHADOW);
    hline(c, b.x + 1, b.y + 1, 10, DKSHAD); vline(c, b.x + 1, b.y + 1, 10, DKSHAD);
    hline(c, b.x, b.y + 12, 13, HILITE); vline(c, b.x + 12, b.y, 13, HILITE);
    hline(c, b.x + 1, b.y + 11, 11, LIGHT); vline(c, b.x + 11, b.y + 1, 11, LIGHT);
    mm_fill(c, (mm_rect){ b.x + 2, b.y + 2, 9, 9 }, HILITE);
    if (on) {
        static const int ys[7] = { 2, 3, 4, 3, 2, 1, 0 };
        for (int i = 0; i < 7; i++) vline(c, b.x + 3 + i, b.y + 3 + ys[i] + 1, 3, TEXTC);
    }
}
static void grid(mm_recwnd *r, mm_canvas *c)
{
    mm_theme *t = r->theme;
    const char *sec = "MMJB_WideDefaults";
    uint32_t fg = mm_theme_color(t, sec, "TextColor", mm_rgb(0, 0, 0));
    uint32_t bg = mm_theme_color(t, sec, "TextBackColor", mm_rgb(251, 251, 251));
    uint32_t hfg = mm_theme_color(t, sec, "HighLightTextColor", mm_rgb(255, 255, 255));
    uint32_t hbg = mm_theme_color(t, sec, "HighLightTextBackColor", mm_rgb(0, 0, 128));
    uint32_t c_prog = mm_theme_color(t, "MMJBRecorder", "RecProgressColor", mm_rgb(0, 0, 255));
    uint32_t c_ok = mm_theme_color(t, "MMJBRecorder", "RecSuccessColor", mm_rgb(0, 128, 0));
    uint32_t c_bad = mm_theme_color(t, "MMJBRecorder", "RecFailureColor", mm_rgb(255, 0, 0));
    uint32_t c_warn = mm_theme_color(t, "MMJBRecorder", "RecWarningColor", mm_rgb(255, 255, 0));
    mm_rect g = r->grid;
    mm_liststyle ls;
    mm_liststyle_get(t, "Recorder", &ls);
    g_rowh = ls.rowh; g_sbw = mm_sb_width(t);
    if (ls.has_text) fg = ls.text;
    if (ls.has_seltext) hfg = ls.seltext;
    if (ls.on) mm_liststyle_back(c, g, &ls);
    else mm_fill(c, g, bg);
    int rows = mm_recwnd_rows(r), vis = g.h / ROWH;
    if (r->first > rows - vis) r->first = rows - vis;
    if (r->first < 0) r->first = 0;
    int sb = rows > vis;
    int namew = g.w - (sb ? SBW : 0) - (colw[0] + colw[1] + colw[3] + colw[4]);
    if (namew < 20) namew = 20;
    int cx[6] = { g.x };
    int w[5] = { colw[0], colw[1], namew, colw[3], colw[4] };
    for (int i = 0; i < 5; i++) cx[i + 1] = cx[i] + w[i];
    mm_font *f = mm_font_get(ls.font);
    mm_canvas clip;
    int gw = g.w - (sb ? SBW : 0);
    if (gw <= 0 || mm_canvas_init(&clip, gw, g.h)) return;
    if (ls.on) {
        for (int y = 0; y < g.h && g.y + y < c->h; y++)
            memcpy(clip.px + (size_t)y * gw, c->px + (size_t)(g.y + y) * c->stride + g.x, (size_t)gw * 4);
    } else mm_fill(&clip, (mm_rect){ 0, 0, gw, g.h }, bg);
    for (int i = r->first, k = 0; r->disc && i < rows && k <= vis; i++, k++) {
        const mm_cd_track *tr = &r->disc->t[i];
        int y = k * ROWH;
        int cur = r->tstate[i] == MM_RT_RECORDING;
        uint32_t tfg = tr->audio ? fg : mm_rgb(128, 128, 128);
        if (ls.on) mm_liststyle_row(&clip, (mm_rect){ 0, y, gw, ROWH }, &ls, i, cur);
        if (cur) { if (!ls.on || !ls.has_sel) mm_fill(&clip, (mm_rect){ 0, y, gw, ROWH }, hbg); tfg = hfg; }
        if (tr->audio && !(ls.check && mm_liststyle_check(&clip, (colw[0] - ls.check->w) / 2, y + (ROWH - ls.check->h / 2) / 2, &ls, r->sel[i])))
            checkbox(&clip, (colw[0] - 13) / 2, y + (ROWH - 13) / 2, r->sel[i]);
        const char *st = r->tstate[i] == MM_RT_RECORDING ? ">" : r->tstate[i] == MM_RT_DONE ? "+" :
                         r->tstate[i] == MM_RT_FAILED ? "!" : "";
        mm_text_draw(&clip, f, st, (mm_rect){ cx[1] - g.x, y, w[1], ROWH }, MM_ALIGN_CENTER,
                     r->tstate[i] == MM_RT_FAILED ? c_bad : tfg);
        mm_rect nr = { cx[2] - g.x + 2, y, w[2] - 4, ROWH };
        if (r->edit_row == i) {
            mm_fill(&clip, (mm_rect){ nr.x - 1, y + 1, nr.w + 2, ROWH - 2 }, HILITE);
            mm_rect b = { nr.x - 1, y + 1, nr.w + 2, ROWH - 2 };
            hline(&clip, b.x, b.y, b.w, TEXTC); hline(&clip, b.x, b.y + b.h - 1, b.w, TEXTC);
            vline(&clip, b.x, b.y, b.h, TEXTC); vline(&clip, b.x + b.w - 1, b.y, b.h, TEXTC);
            mm_text_draw(&clip, f, r->edit_text, (mm_rect){ nr.x + 1, y, nr.w - 2, ROWH }, MM_ALIGN_LEFT, TEXTC);
            vline(&clip, nr.x + 2 + mm_text_width(f, r->edit_text), y + 3, ROWH - 6, TEXTC);
        } else {
            mm_text_draw(&clip, f, tr->title, nr, MM_ALIGN_LEFT, tfg);
        }
        if (r->tstate[i] != MM_RT_IDLE && r->tstate[i] != MM_RT_QUEUED) {
            mm_rect pb = { cx[3] - g.x + 2, y + 3, w[3] - 4, ROWH - 6 };
            hline(&clip, pb.x, pb.y, pb.w, SHADOW); hline(&clip, pb.x, pb.y + pb.h - 1, pb.w, SHADOW);
            vline(&clip, pb.x, pb.y, pb.h, SHADOW); vline(&clip, pb.x + pb.w - 1, pb.y, pb.h, SHADOW);
            int pct = r->tstate[i] == MM_RT_DONE || r->tstate[i] == MM_RT_FAILED ? 100 : r->tpct[i];
            uint32_t col = r->tstate[i] == MM_RT_DONE ? c_ok : r->tstate[i] == MM_RT_FAILED ? c_bad : c_prog;
            mm_fill(&clip, (mm_rect){ pb.x + 1, pb.y + 1, (pb.w - 2) * pct / 100, pb.h - 2 }, col);
        } else if (r->tstate[i] == MM_RT_QUEUED) {
            mm_fill(&clip, (mm_rect){ cx[3] - g.x + 3, y + 7, w[3] - 6, 2 }, c_warn);
        }
        char len[16];
        mm_cd_len_text(tr->sectors, len, sizeof len);
        mm_text_draw(&clip, f, len, (mm_rect){ cx[4] - g.x, y, w[4] - 4, ROWH }, MM_ALIGN_RIGHT, tfg);
        if (k < vis) {
            add_el(r, (mm_rect){ cx[0], g.y + y, w[0], ROWH }, "#check", MM_RA_TOGGLE, i);
            add_el(r, (mm_rect){ cx[1], g.y + y, cx[5] - cx[1], ROWH }, "#row", MM_RA_RENAME, i);
        }
    }
    mm_blit(c, g.x, g.y, &clip, 0, 0, gw, g.h);
    mm_canvas_free(&clip);
    if (sb) scrollbar(r, c, (mm_rect){ g.x + g.w - SBW, g.y, SBW, g.h }, rows, vis);
    mm_liststyle_corners(c, g, &ls);
}
static int btn_row(mm_recwnd *r, const char *id, int checked)
{
    int rows = mm_theme_control_rows(id);
    int pressed = !strcmp(r->press, id) && r->press_in;
    int hover = !r->press[0] && !strcmp(r->hover, id);
    if (rows >= 4) return pressed ? 2 : hover ? 3 : checked ? 1 : 0;
    return pressed ? 1 : hover ? 2 : 0;
}
static void button(mm_recwnd *r, mm_canvas *c, const char *id, int checked, int act)
{
    mm_rect rc, win = { 0, 0, r->w, r->h };
    if (!mm_ctl_rect(r->theme, id, r->w, r->h, &rc)) return;
    if (rc.x + rc.w > r->w - rec_margin(r->theme, "MarginRight", 10) + 1 &&
        (act == MM_RA_ALL || act == MM_RA_NONE_SEL || act == MM_RA_REFRESH)) return;
    mm_draw_pushbtn(c, r->theme, id, win, btn_row(r, id, checked));
    add_el(r, rc, id, act, 0);
}
static void close_button(mm_recwnd *r, mm_canvas *c)
{
    enum { CTL_W = 32767 };
    const char *id = "GL_Close2Button";
    mm_rect rc, ru;
    if (!mm_ctl_rect(r->theme, id, r->w, r->h, &rc)) {
        id = "GL_CloseButton";
        if (!mm_ctl_rect(r->theme, id, r->w, r->h, &rc)) return;
    }
    int ww = r->w;
    if (mm_ctl_rect(r->theme, id, CTL_W, r->h, &ru) && ru.w != rc.w) { rc = ru; ww = CTL_W; }
    int dx = r->w - mm_ini_int(mm_theme_ini(r->theme), "MMJB_WideDefaults", "CloseX", 11) - (rc.x + rc.w);
    mm_draw_pushbtn(c, r->theme, id, (mm_rect){ dx, 0, ww, r->h }, btn_row(r, id, 0));
    rc.x += dx;
    add_el(r, rc, id, MM_RA_CLOSE, 0);
}
static void render_body(mm_recwnd *r, mm_canvas *c)
{
    mm_theme *t = r->theme;
    const mm_ini *ini = mm_theme_ini(t);
    const mm_canvas *b = bkg(t);
    int bw = b ? b->w : 0, bh = b ? b->h : r->h;
    const mm_canvas *te = wide_tile(t, "TopBorderTile"), *be = wide_tile(t, "BottomBorderTile"),
                    *re = wide_tile(t, "RightBorderTile"), *ur = wide_tile(t, "RightTopCornerTile"),
                    *lr = wide_tile(t, "RightBottomCornerTile");
    int see_through = (b && b->alpha) || (te && te->alpha) || (be && be->alpha) || (re && re->alpha) ||
                      (ur && ur->alpha) || (lr && lr->alpha);
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h },
            see_through ? 0 : mm_theme_color(t, "MMJB_WideDefaults", "BackColor", mm_rgb(181, 181, 181)));
    if (b) mm_blit(c, 0, 0, b, 0, 0, b->w, b->h);
    int ov = mm_ini_int(ini, "MMJB_WideDefaults", "CornerOverlap", 0);
    int xe_t = r->w - (see_through && ur ? ur->w - (ov < ur->w ? ov : ur->w) : 0),
        xe_b = r->w - (see_through && lr ? lr->w - (ov < lr->w ? ov : lr->w) : 0);
    if (te) for (int x = bw; x < xe_t; x += te->w) mm_blit(c, x, 0, te, 0, 0, x + te->w <= xe_t || !see_through ? te->w : xe_t - x, te->h);
    if (be) for (int x = bw; x < xe_b; x += be->w) mm_blit(c, x, bh - be->h, be, 0, 0, x + be->w <= xe_b || !see_through ? be->w : xe_b - x, be->h);
    if (re && see_through) {
        int y0 = ur ? ur->h : 0, y1 = bh - (lr ? lr->h : 0);
        for (int y = y0; y < y1; y += re->h) mm_blit(c, r->w - re->w, y, re, 0, 0, re->w, y + re->h <= y1 ? re->h : y1 - y);
    } else if (re) for (int y = 0; y < bh; y += re->h) mm_blit(c, r->w - re->w, y, re, 0, 0, re->w, re->h);
    if (ur) mm_blit(c, r->w - ur->w, 0, ur, 0, 0, ur->w, ur->h);
    if (lr) mm_blit(c, r->w - lr->w, bh - lr->h, lr, 0, 0, lr->w, lr->h);
    (void)ini;
    mm_rect win = { 0, 0, r->w, r->h };
    mm_draw_label(c, t, "REC_Artist", win, r->artist);
    mm_draw_label(c, t, "REC_Album", win, r->album);
    mm_draw_label(c, t, "REC_RecStatus", win, r->status);
    mm_rect wv;
    if (r->wave_pct >= 0 && mm_ctl_rect(t, "REC_Waveform", r->w, r->h, &wv)) {
        uint32_t pc = mm_theme_color(t, "REC_Waveform", "ProgColor", mm_rgb(0, 0, 0));
        uint32_t bc = mm_theme_color(t, "REC_Waveform", "BotColor", mm_rgb(0, 0, 0));
        uint32_t mc = mm_theme_color(t, "REC_Waveform", "MidColor", mm_rgb(255, 255, 255));
        uint32_t tc = mm_theme_color(t, "REC_Waveform", "TopColor", mm_rgb(255, 255, 255));
        uint32_t bg = mm_theme_color(t, "REC_Album", "TextBackColor", mm_theme_color(t, "MMJB_WideDefaults", "TextBackColor", mm_rgb(0, 0, 0)));
        mm_fill(c, wv, bg);
        int half = wv.h / 2;
        int high = (int)(half * 0.7f), low = (int)(half * 0.3f);
        for (int i = 0; i < r->nwave; i++) {
            int x0 = wv.w * r->wave_sl[i].p0 / 100, x1 = wv.w * r->wave_sl[i].p1 / 100, w = x1 - x0;
            int pct = (r->wave_sl[i].peak / 2) * 100 / 0x7fff;
            int lv = (int)((float)pct * ((float)(100 - pct) * (1.0f / 150.0f) + 1.0f)) * half / 100;
            if (lv < 1) lv = 1;
            if (lv > 100) lv = 100;
            #define WF(Y_, H_, C_) do { if ((H_) > 0) mm_fill(c, (mm_rect){ wv.x + x0, wv.y + (Y_), w, (H_) }, C_); } while (0)
            WF(0, wv.h, pc);
            int m = lv < low ? lv : low;
            WF(half - m, m, bc); WF(half - 1, m, bc);
            if (low < lv) { int m2 = lv < high ? lv : high; WF(half - m2, m2 - low, mc); WF(half + low - 1, m2 - low, mc); }
            if (high < lv) { WF(half - lv + 1, lv - high - 1, tc); WF(half + high - 1, lv - high - 1, tc); }
            #undef WF
        }
    } else {
        mm_draw_label(c, t, "REC_WaveStatus", win, r->wave);
    }
    button(r, c, "REC_StartButton", r->recording, MM_RA_START);
    button(r, c, "REC_StopButton", 0, MM_RA_STOP);
    button(r, c, "REC_CancelButton", 0, MM_RA_CANCEL);
    button(r, c, "REC_EjectButton", 0, MM_RA_EJECT);
    button(r, c, "REC_AllButton", 0, MM_RA_ALL);
    button(r, c, "REC_NoneButton", 0, MM_RA_NONE_SEL);
    button(r, c, "REC_RefreshButton", 0, MM_RA_REFRESH);
    close_button(r, c);
    grid(r, c);
    if (lr) add_el(r, mm_rect_ltrb(r->w - lr->w, bh - lr->h, r->w, bh), "#grip", MM_RA_NONE, 0);
}
void mm_recwnd_render(mm_recwnd *r, mm_canvas *c)
{
    r->nels = 0;
    grid_rect(r);
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, 0);
    mm_canvas tmp;
    if (mm_canvas_init(&tmp, r->w, r->h)) return;
    render_body(r, &tmp);
    int xy[2];
    if (mm_ini_ints(mm_theme_ini(r->theme), "MMJBRecorder", "LabelXY", xy, 2) == 2) {
        const mm_canvas *lab = mm_theme_bitmap(r->theme, "recLabel.bmp");
        if (lab) mm_blit(&tmp, xy[0], xy[1], lab, 0, 0, lab->w, lab->h);
    }
    mm_poly p = { 0 };
    mm_build_region(r->theme, "MMJBRecorder", r->w, r->h, wide_tile(r->theme, "RightTopCornerTile"),
                    wide_tile(r->theme, "RightBottomCornerTile"), 0, &p);
    mm_blit_poly(c, 0, 0, &tmp, &p);
    mm_poly_free(&p);
    mm_canvas_free(&tmp);
}
static int hit(mm_recwnd *r, int x, int y)
{
    for (int i = r->nels - 1; i >= 0; i--) {
        mm_rect e = r->els[i].r;
        if (x >= e.x && y >= e.y && x < e.x + e.w && y < e.y + e.h) return i;
    }
    return -1;
}
static long long now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000; }
static void scroll(mm_recwnd *r, int d)
{
    int vis = r->grid.h / ROWH, rows = mm_recwnd_rows(r);
    r->first += d;
    if (r->first > rows - vis) r->first = rows - vis;
    if (r->first < 0) r->first = 0;
}
static void commit_edit(mm_recwnd *r, mm_recreq *q)
{
    if (r->edit_row < 0) return;
    q->act = MM_RA_RENAME; q->arg = r->edit_row;
    q->redraw = 1;
}
mm_recreq mm_recwnd_pointer(mm_recwnd *r, int kind, int x, int y)
{
    mm_recreq q = { 0 };
    q.cursor = -1;
    int i = hit(r, x, y);
    const char *id = i >= 0 ? r->els[i].id : "";
    if (r->resizing) {
        if (kind == MM_PTR_MOTION) {
            int w = r->rs_w + x - r->rs_x;
            if (w < r->min_w) w = r->min_w;
            if (w > 4000) w = 4000;
            if (w != r->w) { r->w = w; q.resize = 1; }
        } else if (kind == MM_PTR_UP) { r->resizing = 0; q.cursor = MM_CURSOR_ARROW; }
        return q;
    }
    if (r->sb_drag) {
        if (kind == MM_PTR_MOTION) {
            int vis = r->grid.h / ROWH, rows = mm_recwnd_rows(r), track = r->grid.h - 2 * SBW;
            int th = track * vis / (rows ? rows : 1); if (th < 8) th = 8;
            int span = track - th;
            if (span > 0) {
                int nf = r->sb_first0 + (y - r->sb_y0) * (rows - vis) / span;
                int of = r->first;
                r->first = nf; scroll(r, 0);
                if (of != r->first) q.redraw = 1;
            }
        } else if (kind == MM_PTR_UP) r->sb_drag = 0;
        return q;
    }
    switch (kind) {
    case MM_PTR_MOTION:
    case MM_PTR_LEAVE: {
        const char *h = kind == MM_PTR_LEAVE ? "" : id;
        if (h[0] != '#' || !strcmp(h, "#grip")) {
            if (strcmp(r->hover, h)) { snprintf(r->hover, sizeof r->hover, "%s", h[0] == '#' ? "" : h); q.redraw = 1; }
        }
        q.cursor = !strcmp(id, "#grip") ? MM_CURSOR_SIZE_WE : MM_CURSOR_ARROW;
        if (r->press[0]) {
            int in = !strcmp(r->press, id);
            if (in != r->press_in) { r->press_in = in; q.redraw = 1; }
        }
        break;
    }
    case MM_PTR_DOWN:
        if (r->edit_row >= 0 && strcmp(id, "#row")) { commit_edit(r, &q); return q; }
        if (i < 0) { q.move = 1; break; }
        if (!strcmp(id, "#grip")) { r->resizing = 1; r->rs_x = x; r->rs_w = r->w; break; }
        if (!strcmp(id, "#sb_thumb")) { r->sb_drag = 1; r->sb_y0 = y; r->sb_first0 = r->first; break; }
        if (!strcmp(id, "#sb_pgup") || !strcmp(id, "#sb_pgdn")) {
            scroll(r, (id[5] == 'u' ? -1 : 1) * (r->grid.h / ROWH)); q.redraw = 1; break;
        }
        if (!strcmp(id, "#check")) { q.act = MM_RA_TOGGLE; q.arg = r->els[i].arg; q.redraw = 1; break; }
        if (!strcmp(id, "#row")) {
            int row = r->els[i].arg;
            long long t = now_ms();
            if (row == r->click_row && t - r->click_ms < 500 && !r->recording && r->disc) {
                if (r->edit_row >= 0 && r->edit_row != row) commit_edit(r, &q);
                r->edit_row = row;
                snprintf(r->edit_text, sizeof r->edit_text, "%s", r->disc->t[row].title);
                q.redraw = 1;
                if (q.act) return q;
            }
            r->click_row = row; r->click_ms = t;
            break;
        }
        snprintf(r->press, sizeof r->press, "%s", id);
        r->press_in = 1;
        q.redraw = 1;
        break;
    case MM_PTR_UP:
        if (r->press[0]) {
            if (r->press_in && i >= 0 && !strcmp(r->press, id)) {
                if (!strcmp(id, "#sb_up") || !strcmp(id, "#sb_dn")) scroll(r, r->els[i].arg);
                else q.act = r->els[i].act;
            }
            r->press[0] = 0; r->press_in = 0;
            q.redraw = 1;
        }
        break;
    default: break;
    }
    return q;
}
int mm_recwnd_key(mm_recwnd *r, unsigned code, int ch, mm_recreq *out)
{
    memset(out, 0, sizeof *out);
    out->cursor = -1;
    if (r->edit_row < 0) {
        int rows = mm_recwnd_rows(r);
        if (code == KEY_DOWN) { scroll(r, 1); return 1; }
        if (code == KEY_UP) { scroll(r, -1); return 1; }
        if (code == KEY_PAGEDOWN) { scroll(r, r->grid.h / ROWH); return 1; }
        if (code == KEY_PAGEUP) { scroll(r, -(r->grid.h / ROWH)); return 1; }
        (void)rows;
        return 0;
    }
    size_t n = strlen(r->edit_text);
    if (code == KEY_ESC) { r->edit_row = -1; return 1; }
    if (code == KEY_ENTER || code == KEY_KPENTER) { commit_edit(r, out); return 1; }
    if (code == KEY_BACKSPACE) {
        while (n > 0 && ((unsigned char)r->edit_text[n - 1] & 0xc0) == 0x80) n--;
        if (n > 0) r->edit_text[n - 1] = 0;
        return 1;
    }
    if (ch >= 32 && mm_utf8_append(r->edit_text, sizeof r->edit_text, ch)) return 1;
    return 0;
}
