#include <math.h>
#include "controls.h"
#include "skinext.h"
#include "../gfx/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
int mm_ctl_rect(mm_theme *t, const char *sec, int W, int H, mm_rect *out)
{
    mm_place pl = { 0, 0 };
    return mm_ctl_rect_ex(t, sec, W, H, pl, out);
}
int mm_ctl_rect_ex(mm_theme *t, const char *sec, int W, int H, mm_place pl, mm_rect *out)
{
    mm_rect d;
    if (!mm_theme_dim(t, sec, &d)) return 0;
    int o = pl.no_origin ? 0 : mm_ini_int(mm_theme_ini(t), sec, "Origin", 0);
    if (o < 0 || o > 3) o = 0;
    int x = d.x, y = d.y;
    if (o == 1 || o == 3) x = pl.mirror_left ? W - d.x : W - (d.x + d.w);
    if (o == 2 || o == 3) y = H - (d.y + d.h);
    int w = d.w, h = d.h;
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return 0;
    *out = (mm_rect){ x, y, w, h };
    return 1;
}
static int row_height(const mm_canvas *bmp, int ctl_h)
{
    (void)bmp;
    return ctl_h + 1;
}
int mm_draw_pushbtn(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, int row)
{
    mm_place pl = { 0, 0 };
    return mm_draw_pushbtn_ex(c, t, sec, win, row, pl);
}
int mm_draw_pushbtn_ex(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, int row, mm_place pl)
{
    mm_rect r;
    if (!mm_ctl_rect_ex(t, sec, win.w, win.h, pl, &r)) return 0;
    const mm_canvas *bmp = mm_theme_bitmap(t, mm_theme_control_bitmap(sec));
    if (!bmp) return 0;
    int loc = mm_ini_int(mm_theme_ini(t), sec, "LocInBitmap", 0);
    mm_rect d;
    int dh = mm_theme_dim(t, sec, &d) ? d.h : r.h;
    int rh = row_height(bmp, dh);
    if (row >= mm_theme_control_rows(sec) || (row + 1) * rh > bmp->h + 1) row = 0;
    mm_blit(c, win.x + r.x, win.y + r.y, bmp, loc, row * rh, r.w, r.h);
    return 1;
}
int mm_draw_textbtn_at(mm_canvas *c, mm_theme *t, const char *sec, mm_rect r, const char *text, int state)
{
    const mm_ini *ini = mm_theme_ini(t);
    const char *bf = mm_ini_get(ini, sec, "Bitmap");
    const mm_canvas *bb = bf ? mm_theme_bitmap(t, bf) : NULL;
    if (bb) {
        int row = state == 1 ? 1 : state == 2 ? 2 : 0, rh = r.h + 1;
        if ((row + 1) * rh > bb->h + 1) row = 0;
        mm_blit(c, r.x, r.y, bb, mm_ini_int(ini, sec, "LocInBitmap", 0), row * rh, r.w, r.h);
        return 1;
    }
    int frames = mm_ini_int(ini, sec, "NoFrame", 0) != 1;
    mm_font *f = mm_font_get(mm_ini_get(ini, sec, "Font"));
    if (frames) {
        uint32_t bk = mm_theme_color(t, sec, "TextBackColor", mm_rgb(255, 255, 255));
        mm_fill(c, (mm_rect){ r.x, r.y, r.w, 1 }, bk);
        mm_fill(c, (mm_rect){ r.x, r.y + r.h - 1, r.w, 1 }, bk);
        mm_fill(c, (mm_rect){ r.x, r.y, 1, r.h }, bk);
        mm_fill(c, (mm_rect){ r.x + r.w - 1, r.y, 1, r.h }, bk);
    }
    if (text && *text && f) {
        char first[8] = { 0 };
        int n = 1;
        while (text[n] && (text[n] & 0xc0) == 0x80 && n < 6) n++;
        memcpy(first, text, (size_t)n);
        int ux = r.x + 4, uw = mm_text_width(f, first), eb = r.y + r.h - 2;
        for (int k = 0; k < uw; k++) {
            if (ux + k < r.x || ux + k >= r.x + r.w) continue;
            if (eb - 2 >= r.y) mm_fill(c, (mm_rect){ ux + k, eb - 2, 1, 1 }, mm_rgb(160, 160, 160));
            if (eb - 1 >= r.y) mm_fill(c, (mm_rect){ ux + k, eb - 1, 1, 1 }, mm_rgb(105, 105, 105));
        }
    }
    uint32_t fg = mm_theme_color(t, sec, "TextColor", mm_rgb(0, 0, 0));
    if (state) fg = mm_theme_color(t, sec, "HighLightTextColor", fg);
    if (state && frames) {
        uint32_t tl = state == 2 ? mm_rgb(64, 64, 64) : mm_rgb(192, 192, 192);
        uint32_t br = state == 2 ? mm_rgb(192, 192, 192) : mm_rgb(64, 64, 64);
        mm_fill(c, (mm_rect){ r.x, r.y, r.w - 1, 1 }, tl);
        mm_fill(c, (mm_rect){ r.x, r.y, 1, r.h - 1 }, tl);
        mm_fill(c, (mm_rect){ r.x + r.w - 1, r.y, 1, r.h }, br);
        mm_fill(c, (mm_rect){ r.x, r.y + r.h - 1, r.w, 1 }, br);
    }
    if (text && *text && f) {
        int asc, desc;
        mm_text_metrics(f, &asc, &desc);
        int tw = mm_text_width(f, text);
        int cx = r.x + (r.w) / 2;
        mm_text_draw_clip(c, f, text, cx - tw / 2, r.y + asc + 1, r, fg);
    }
    return 1;
}
static const unsigned char sys_adv[95] = {
    4,4,6,8,8,11,9,4,4,4,6,8,4,4,4,4, 8,8,8,8,8,8,8,8,8,8,4,4,8,8,8,8,
    14,8,10,9,10,9,8,10,10,4,7,9,8,12,10,10, 9,10,10,9,8,10,8,14,9,10,9,4,4,4,5,8,
    5,8,8,7,8,8,4,8,8,4,4,7,4,12,8,8, 8,8,5,8,4,8,8,10,8,8,8,5,4,5,5 };
static int cx_size(const char *s)
{
    int w = 0;
    for (; s && *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if ((ch & 0xc0) == 0x80) continue;
        w += ch >= 32 && ch < 127 ? sys_adv[ch - 32] : 8;
    }
    return w - 7;
}
int mm_menubar_layout(mm_theme *t, int ww, int wh, const char *const *secs, const char *const *texts, int n, mm_rect *out)
{
    int x = 0, top = 0, got = 0;
    for (int i = 0; i < n; i++) {
        mm_rect r;
        if (!mm_ctl_rect(t, secs[i], ww, wh, &r)) { out[i] = (mm_rect){ 0, 0, 0, 0 }; continue; }
        int cx = cx_size(texts[i]);
        if (cx > r.w) r.w = cx;
        if (!got) { x = r.x; top = r.y; got = 1; }
        else { r.x = x; r.y = top; }
        x = r.x + r.w;
        out[i] = r;
    }
    return got;
}
static int profile_int(const mm_ini *ini, const char *sec, const char *key, int def)
{
    const char *v = mm_ini_get(ini, sec, key);
    if (!v) v = mm_ini_get(ini, "MMJB_WideDefaults", key);
    if (!v) return def;
    return atoi(v);
}
typedef struct { char sec[48]; char text[512]; int idx, scrolling; } marquee;
static marquee g_mq[8];
static marquee *mq_for(const char *sec, const char *text)
{
    marquee *free_slot = NULL;
    for (int i = 0; i < 8; i++) {
        if (!strcmp(g_mq[i].sec, sec)) {
            if (strcmp(g_mq[i].text, text)) { snprintf(g_mq[i].text, sizeof g_mq[i].text, "%s", text); g_mq[i].idx = 0; }
            return &g_mq[i];
        }
        if (!g_mq[i].sec[0] && !free_slot) free_slot = &g_mq[i];
    }
    if (!free_slot) return NULL;
    snprintf(free_slot->sec, sizeof free_slot->sec, "%s", sec);
    snprintf(free_slot->text, sizeof free_slot->text, "%s", text);
    free_slot->idx = 0; free_slot->scrolling = 0;
    return free_slot;
}
static int u8_len(const char *s) { int n = 0; for (; *s; s++) if ((*s & 0xc0) != 0x80) n++; return n; }
static const char *u8_skip(const char *s, int n) { while (*s && n > 0) { s++; while ((*s & 0xc0) == 0x80) s++; n--; } return s; }
int mm_marquee_active(void)
{
    for (int i = 0; i < 8; i++) if (g_mq[i].sec[0] && g_mq[i].scrolling) return 1;
    return 0;
}
int mm_marquee_tick(void)
{
    int any = 0;
    for (int i = 0; i < 8; i++) {
        marquee *q = &g_mq[i];
        if (!q->sec[0] || !q->scrolling) continue;
        if (++q->idx >= u8_len(q->text)) q->idx = 0;
        q->scrolling = 0;
        any = 1;
    }
    return any;
}
int mm_draw_label(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, const char *text)
{
    mm_rect r;
    if (!mm_ctl_rect(t, sec, win.w, win.h, &r)) return 0;
    r.x += win.x; r.y += win.y;
    const mm_ini *ini = mm_theme_ini(t);
    if (profile_int(ini, sec, "BackTransparent", -999) != 1)
        mm_fill(c, r, mm_theme_color(t, sec, "TextBackColor", mm_rgb(255, 255, 255)));
    if (text) {
        mm_font *f = mm_font_get(mm_ini_get(ini, sec, "Font"));
        uint32_t col = mm_theme_color(t, sec, "TextColor", mm_rgb(0, 0, 0));
        const char *st = mm_ini_get(ini, sec, "ScrollText");
        marquee *q = st && !strcasecmp(st, "yes") ? mq_for(sec, text) : NULL;
        if (q && mm_text_width(f, text) >= r.w) {
            char b[1100];
            const char *at = u8_skip(q->text, q->idx);
            snprintf(b, sizeof b, "%s      %.*s", at, (int)(at - q->text), q->text);
            mm_text_draw(c, f, b, r, 0, col);
            q->scrolling = 1;
        } else {
            if (q) { q->idx = 0; q->scrolling = 0; }
            int al = mm_ini_int(ini, sec, "Align", 0);
            al = al == 0 ? MM_ALIGN_LEFT : al == 2 ? MM_ALIGN_RIGHT : MM_ALIGN_CENTER;
            if (mm_text_width(f, text) >= r.w) al = MM_ALIGN_LEFT;
            mm_text_draw(c, f, text, r, al, col);
        }
    }
    return 1;
}
#define MBS_NONE MM_THEME_NOINT
int mm_slider_geom_get(mm_theme *t, const char *sec, mm_slider_geom *g)
{
    const mm_ini *ini = mm_theme_ini(t);
    mm_rect d;
    if (!mm_theme_dim(t, sec, &d)) return 0;
    int w = d.w, h = d.h;
    int mn = mm_theme_ui_int(t, sec, "MinPosition"), mx = mm_theme_ui_int(t, sec, "MaxPosition");
    if (mx == MBS_NONE) { if (w > h) { mn = 0; mx = w; } else { mn = h; mx = 0; } }
    int o = mm_theme_ui_int(t, sec, "Orientation");
    if (o == MBS_NONE) o = w <= h;
    g->vert = (short)o == 1;
    g->min = mn; g->max = mx;
    g->nl = (short)mm_theme_ui_int(t, sec, "NumLevels");
    int kd[4];
    const char *kv = mm_ini_get(ini, sec, "DimensionKnob");
    if (kv && *kv && mm_ini_ints(ini, sec, "DimensionKnob", kd, 4) == 4) { g->kw = kd[2] - kd[0]; g->kh = kd[3] - kd[1]; }
    else { g->kw = w; g->kh = h; }
    return 1;
}
int mm_draw_slider(mm_canvas *c, mm_theme *t, const char *sec, mm_rect win, int level, int nl, int row, mm_rect *knob_out)
{
    mm_rect r;
    if (knob_out) *knob_out = (mm_rect){ 0, 0, 0, 0 };
    if (!mm_ctl_rect(t, sec, win.w, win.h, &r)) return 0;
    r.x += win.x; r.y += win.y;
    const mm_canvas *trk = mm_theme_bitmap(t, mm_theme_control_bitmap(sec));
    if (trk) mm_blit(c, r.x, r.y, trk, 0, 0, r.w, r.h);
    if (row < 0) return 1;
    char kname[96];
    snprintf(kname, sizeof kname, "%sKnob", sec);
    const mm_canvas *knob = mm_theme_bitmap(t, mm_theme_control_bitmap(kname));
    mm_rect k;
    if (!mm_slider_knob_rect(t, sec, win, level, nl, &k)) return 1;
    mm_slider_geom g;
    int vert = mm_slider_geom_get(t, sec, &g) && g.vert;
    mm_slider_fill(c, t, sec, r, vert ? k.y + k.h / 2 - r.y : k.x + k.w / 2 - r.x);
    int kh = k.h;
    if (knob && knob->h < 3 * kh) row = 0;
    if (knob) mm_blit(c, k.x, k.y, knob, 0, row * (kh + 1), k.w, k.h);
    if (knob_out) *knob_out = k;
    return 1;
}
int mm_slider_drag_level(int p, int mn, int mx, int nl)
{
    double q = mx == mn ? NAN : ceil((double)(p - mn) * nl / (double)(mx - mn));
    int v = (q == q && q >= -2147483648.0 && q < 2147483648.0) ? (int)q : (int)0x80000000u;
    return (short)v;
}
int mm_slider_knob_rect(mm_theme *t, const char *sec, mm_rect win, int level, int nl, mm_rect *k)
{
    mm_rect r, d;
    mm_slider_geom g;
    if (!mm_ctl_rect(t, sec, win.w, win.h, &r) || !mm_theme_dim(t, sec, &d) || !mm_slider_geom_get(t, sec, &g)) return 0;
    r.x += win.x; r.y += win.y;
    int kw = g.kw, kh = g.kh, mn = g.min, mx = g.max;
    if (nl == MM_SLIDER_SKIN_LEVELS) nl = g.nl;
    level = (short)level;
    if (level > nl) level = nl;
    if (level < 0) level = 0;
    int pos = nl ? (mx - mn) * level / nl + mn : (mx - mn) * level + mn;
    if (g.vert) *k = (mm_rect){ r.x + (d.w - kw) / 2, r.y + pos - kh / 2, kw, kh };
    else *k = (mm_rect){ r.x + pos - kw / 2, r.y + (d.h - kh) / 2, kw, kh };
    return 1;
}
