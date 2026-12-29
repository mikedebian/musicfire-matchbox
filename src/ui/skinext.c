#include "skinext.h"
#include "controls.h"
#include "../gfx/text.h"
#include "../app/settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static const char *lkey(mm_theme *t, const char *list, const char *key)
{
    char k[96];
    snprintf(k, sizeof k, "%s%s", list, key);
    const char *v = mm_ini_get(mm_theme_ini(t), "ListStyle", k);
    return v ? v : mm_ini_get(mm_theme_ini(t), "ListStyle", key);
}
static int argb(const char *v, uint32_t *out)
{
    int c[4] = { 0, 0, 0, 255 };
    if (!v || sscanf(v, "%d,%d,%d,%d", &c[0], &c[1], &c[2], &c[3]) < 3) return 0;
    for (int i = 0; i < 4; i++) c[i] = c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i];
    *out = (uint32_t)c[3] << 24 | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | (uint32_t)c[2];
    return 1;
}
void mm_liststyle_get(mm_theme *t, const char *list, mm_liststyle *s)
{
    memset(s, 0, sizeof *s);
    const char *v;
    int any = 0;
    any |= argb(lkey(t, list, "TopColor"), &s->top);
    s->bottom = s->top;
    any |= argb(lkey(t, list, "BottomColor"), &s->bottom);
    if (!lkey(t, list, "TopColor")) s->top = s->bottom;
    argb(lkey(t, list, "RowColor"), &s->row);
    argb(lkey(t, list, "AltRowColor"), &s->alt);
    s->has_sel = argb(lkey(t, list, "SelColor"), &s->sel);
    argb(lkey(t, list, "GridColor"), &s->grid);
    argb(lkey(t, list, "BorderColor"), &s->border);
    s->has_border_top = argb(lkey(t, list, "BorderTopColor"), &s->border_top);
    argb(lkey(t, list, "HeaderDividerColor"), &s->hdiv);
    s->has_htext = argb(lkey(t, list, "HeaderTextColor"), &s->htext);
    for (int i = 0; i < MM_LS_DECORS; i++) {
        char k[32];
        snprintf(k, sizeof k, "Decor%dRepeat", i + 1);
        v = lkey(t, list, k);
        s->rep[i] = !v ? 0 : (strchr(v, 'x') || strchr(v, 'X') ? 1 : 0) | (strchr(v, 'y') || strchr(v, 'Y') ? 2 : 0);
        snprintf(k, sizeof k, "Decor%dStretch", i + 1);
        v = lkey(t, list, k);
        s->str[i] = !v ? 0 : (strchr(v, 'x') || strchr(v, 'X') ? 1 : 0) | (strchr(v, 'y') || strchr(v, 'Y') ? 2 : 0);
        snprintf(k, sizeof k, "Decor%d", i + 1);
        s->decor[i] = (v = lkey(t, list, k)) ? mm_theme_bitmap(t, v) : NULL;
        snprintf(k, sizeof k, "Decor%dAnchor", i + 1);
        v = lkey(t, list, k);
        s->anchor[i] = !v ? 3 : !strcasecmp(v, "left-top") ? 0 : !strcasecmp(v, "right-top") ? 1 : !strcasecmp(v, "left-bottom") ? 2
                     : !strcasecmp(v, "center") ? 4 : 3;
        snprintf(k, sizeof k, "Decor%dOffset", i + 1);
        if ((v = lkey(t, list, k))) sscanf(v, "%d,%d", &s->ox[i], &s->oy[i]);
        snprintf(k, sizeof k, "Decor%dMinHeight", i + 1);
        s->minh[i] = (v = lkey(t, list, k)) ? atoi(v) : 0;
        snprintf(k, sizeof k, "Decor%dMaxHeight", i + 1);
        s->maxh[i] = (v = lkey(t, list, k)) ? atoi(v) : 0;
    }
    if ((v = lkey(t, list, "Header"))) s->header = mm_theme_bitmap(t, v);
    if ((v = lkey(t, list, "HeaderCaps"))) sscanf(v, "%d,%d", &s->hcap[0], &s->hcap[1]);
    if ((v = lkey(t, list, "CheckBox"))) s->check = mm_theme_bitmap(t, v);
    if ((v = lkey(t, list, "GroupIcon"))) s->group = mm_theme_bitmap(t, v);
    if ((v = lkey(t, list, "HeaderIcon"))) s->hicon = mm_theme_bitmap(t, v);
    if ((v = lkey(t, list, "SortArrow"))) s->sort = mm_theme_bitmap(t, v);
    if ((v = lkey(t, list, "HeaderEnds"))) s->hends = mm_theme_bitmap(t, v);
    if ((v = lkey(t, list, "Corners"))) s->corners = mm_theme_bitmap(t, v);
    s->has_shadow = argb(lkey(t, list, "TextShadow"), &s->shadow);
    s->hstretch = (v = lkey(t, list, "HeaderStretch")) && (!strcasecmp(v, "yes") || !strcmp(v, "1"));
    s->rowh = (v = lkey(t, list, "RowHeight")) && atoi(v) >= 8 && atoi(v) <= 64 ? atoi(v) : 16;
    s->headh = (v = lkey(t, list, "HeaderHeight")) && atoi(v) >= 8 && atoi(v) <= 64 ? atoi(v) : 16;
    snprintf(s->font, sizeof s->font, "%s", (v = lkey(t, list, "Font")) ? v : "Arial,9,FW_NORMAL");
    s->has_text = argb(lkey(t, list, "TextColor"), &s->text);
    s->ncolw = (v = lkey(t, list, "ColumnWidths")) ? mm_ini_ints(mm_theme_ini(t), "ListStyle", "ColumnWidths", s->colw, 8) : 0;
    if (s->ncolw > 0 && strcasecmp(list, "Database")) s->ncolw = 0;
    s->has_seltext = argb(lkey(t, list, "SelTextColor"), &s->seltext);
    s->on = any || s->decor[0] || s->row || s->header;
    int pt = mm_text_size();
    if (pt) {
        char face[48] = "Arial", wt[32] = "FW_NORMAL";
        sscanf(s->font, "%47[^,],%*d,%31s", face, wt);
        snprintf(s->font, sizeof s->font, "%s,%d,%s", face, pt, wt);
        int a = 0, d = 0;
        mm_text_metrics(mm_font_get(s->font), &a, &d);
        if (a + d > 0) s->rowh = a + d + 1;
    }
}
int mm_text_size(void)
{
    const char *v = mm_settings_get_str("MainApp", "FontSize");
    int n = v ? atoi(v) : 0;
    return n > 5 && n < 13 ? n : 0;
}
static const mm_canvas *scaled(const mm_canvas *src, int w, int h)
{
    enum { N = 16 };
    static struct { const mm_canvas *src; int w, h; mm_canvas c; } cache[N];
    static int next;
    if (w <= 0 || h <= 0) return NULL;
    if (w == src->w && h == src->h) return src;
    for (int i = 0; i < N; i++) if (cache[i].src == src && cache[i].w == w && cache[i].h == h) return &cache[i].c;
    int k = next; next = (next + 1) % N;
    if (cache[k].c.px) mm_canvas_free(&cache[k].c);
    cache[k].src = NULL;
    if (mm_canvas_init(&cache[k].c, w, h)) return NULL;
    for (int y = 0; y < h; y++) {
        double fy = (y + 0.5) * src->h / h - 0.5;
        if (fy < 0) fy = 0;
        int iy = (int)fy, iy1 = iy + 1 < src->h ? iy + 1 : iy;
        double ay = fy - iy;
        for (int x = 0; x < w; x++) {
            double fx = (x + 0.5) * src->w / w - 0.5;
            if (fx < 0) fx = 0;
            int ix = (int)fx, ix1 = ix + 1 < src->w ? ix + 1 : ix;
            double ax = fx - ix;
            uint32_t p[4] = { src->px[iy * src->stride + ix], src->px[iy * src->stride + ix1],
                              src->px[iy1 * src->stride + ix], src->px[iy1 * src->stride + ix1] };
            double wt[4] = { (1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay }, acc[4] = { 0, 0, 0, 0 };
            for (int q = 0; q < 4; q++) {
                double a = (p[q] >> 24) / 255.0;
                acc[3] += wt[q] * a;
                for (int ch = 0; ch < 3; ch++) acc[ch] += wt[q] * a * (p[q] >> (16 - 8 * ch) & 255);
            }
            uint32_t o = (uint32_t)(acc[3] * 255 + 0.5) << 24;
            if (acc[3] > 0) for (int ch = 0; ch < 3; ch++) o |= (uint32_t)(acc[ch] / acc[3] + 0.5) << (16 - 8 * ch);
            cache[k].c.px[y * cache[k].c.stride + x] = o;
        }
    }
    cache[k].c.alpha = src->alpha;
    cache[k].src = src; cache[k].w = w; cache[k].h = h;
    return &cache[k].c;
}
void mm_liststyle_back(mm_canvas *c, mm_rect r, const mm_liststyle *s)
{
    if (r.w <= 0 || r.h <= 0) return;
    for (int y = 0; y < r.h; y++) {
        int f = r.h > 1 ? y * 256 / (r.h - 1) : 0;
        uint32_t a = s->top, b = s->bottom, col = 0xff000000u;
        for (int k = 0; k < 24; k += 8) {
            int ca = (a >> k) & 255, cb = (b >> k) & 255;
            col |= (uint32_t)((ca * (256 - f) + cb * f) >> 8) << k;
        }
        mm_fill(c, (mm_rect){ r.x, r.y + y, r.w, 1 }, col);
    }
    mm_rect cl = r;
    if (cl.x < 0) { cl.w += cl.x; cl.x = 0; }
    if (cl.y < 0) { cl.h += cl.y; cl.y = 0; }
    if (cl.x + cl.w > c->w) cl.w = c->w - cl.x;
    if (cl.y + cl.h > c->h) cl.h = c->h - cl.y;
    if (cl.w <= 0 || cl.h <= 0) return;
    mm_canvas sub;
    mm_canvas_wrap(&sub, c->px + (size_t)cl.y * c->stride + cl.x, cl.w, cl.h, c->stride);
    for (int i = 0; i < MM_LS_DECORS; i++) {
        const mm_canvas *d = s->decor[i];
        if (!d) continue;
        if ((s->minh[i] && r.h < s->minh[i]) || (s->maxh[i] && r.h >= s->maxh[i])) continue;
        if (s->str[i]) {
            d = scaled(d, s->str[i] & 1 ? r.w : d->w, s->str[i] & 2 ? r.h : d->h);
            if (!d) continue;
        }
        int x = r.x + s->ox[i], y = r.y + s->oy[i];
        switch (s->anchor[i]) {
        case 1: x = r.x + r.w - d->w - s->ox[i]; break;
        case 2: y = r.y + r.h - d->h - s->oy[i]; break;
        case 3: x = r.x + r.w - d->w - s->ox[i]; y = r.y + r.h - d->h - s->oy[i]; break;
        case 4: x = r.x + (r.w - d->w) / 2 + s->ox[i]; y = r.y + (r.h - d->h) / 2 + s->oy[i]; break;
        }
        int x0 = x, y0 = y;
        if (s->rep[i] & 1) while (x0 > r.x) x0 -= d->w;
        if (s->rep[i] & 2) while (y0 > r.y) y0 -= d->h;
        for (int yy = y0; yy < r.y + r.h; yy += d->h) {
            for (int xx = x0; xx < r.x + r.w; xx += d->w) {
                mm_blit(&sub, xx - cl.x, yy - cl.y, d, 0, 0, d->w, d->h);
                if (!(s->rep[i] & 1)) break;
            }
            if (!(s->rep[i] & 2)) break;
        }
    }
}
void mm_liststyle_row(mm_canvas *c, mm_rect r, const mm_liststyle *s, int index, int selected)
{
    if (selected && s->has_sel) { mm_fill_blend(c, r, s->sel); return; }
    if (s->row) mm_fill_blend(c, r, s->row);
    if ((index & 1) && s->alt) mm_fill_blend(c, r, s->alt);
}
static void slice_h(mm_canvas *c, mm_rect r, const mm_canvas *src, int sx, int sy, int sw, int sh, int cl, int cr)
{
    if (cl + cr > r.w) { cl = r.w / 2; cr = r.w - cl; }
    mm_blit(c, r.x, r.y, src, sx, sy, cl, sh < r.h ? sh : r.h);
    int mw = sw - cl - cr;
    for (int x = r.x + cl; mw > 0 && x < r.x + r.w - cr; x += mw) {
        int w = r.x + r.w - cr - x < mw ? r.x + r.w - cr - x : mw;
        mm_blit(c, x, r.y, src, sx + cl, sy, w, sh < r.h ? sh : r.h);
    }
    mm_blit(c, r.x + r.w - cr, r.y, src, sx + sw - cr, sy, cr, sh < r.h ? sh : r.h);
}
static void slice_v(mm_canvas *c, mm_rect r, const mm_canvas *src, int sx, int sy, int sw, int sh, int ct, int cb)
{
    if (ct + cb > r.h) { ct = r.h / 2; cb = r.h - ct; }
    mm_blit(c, r.x, r.y, src, sx, sy, sw, ct);
    int mh = sh - ct - cb;
    for (int y = r.y + ct; mh > 0 && y < r.y + r.h - cb; y += mh) {
        int h = r.y + r.h - cb - y < mh ? r.y + r.h - cb - y : mh;
        mm_blit(c, r.x, y, src, sx, sy + ct, sw, h);
    }
    mm_blit(c, r.x, r.y + r.h - cb, src, sx, sy + sh - cb, sw, cb);
}
void mm_liststyle_text(mm_canvas *c, mm_font *f, const char *s, mm_rect r, int align, uint32_t color, const mm_liststyle *st)
{
    if (st && st->has_shadow) {
        mm_rect a = mm_rect_ltrb(r.x < 0 ? 0 : r.x, r.y < 0 ? 0 : r.y,
                                 r.x + r.w + 1 > c->w ? c->w : r.x + r.w + 1, r.y + r.h + 1 > c->h ? c->h : r.y + r.h + 1);
        mm_canvas sc;
        if (a.w > 0 && a.h > 0 && !mm_canvas_init(&sc, a.w, a.h)) {
            for (int y = 0; y < a.h; y++) memcpy(sc.px + (size_t)y * sc.stride, c->px + (size_t)(a.y + y) * c->stride + a.x, (size_t)a.w * 4);
            uint32_t sh = st->shadow | 0xff000000u;
            mm_rect rr = { r.x - a.x, r.y - a.y, r.w, r.h };
            mm_text_draw(&sc, f, s, (mm_rect){ rr.x + 1, rr.y + 1, rr.w, rr.h }, align, sh);
            int k = (int)(st->shadow >> 24);
            if (k == 0) k = 160;
            for (int y = 0; y < a.h; y++) {
                uint32_t *d = c->px + (size_t)(a.y + y) * c->stride + a.x;
                const uint32_t *q = sc.px + (size_t)y * sc.stride;
                for (int x = 0; x < a.w; x++) {
                    if (d[x] == q[x]) continue;
                    uint32_t o = 0xff000000u;
                    for (int sft = 0; sft < 24; sft += 8) {
                        int dv = (int)(d[x] >> sft & 255), qv = (int)(q[x] >> sft & 255);
                        o |= (uint32_t)((dv * (255 - k) + qv * k) / 255) << sft;
                    }
                    d[x] = o;
                }
            }
            mm_canvas_free(&sc);
        }
    }
    mm_text_draw(c, f, s, r, align, color);
}
int mm_liststyle_header_row(mm_canvas *c, mm_rect r, const mm_liststyle *s)
{
    if (!s->header || !s->hstretch || r.w <= 0) return 0;
    const mm_canvas *d = scaled(s->header, r.w, s->header->h);
    if (d) mm_blit(c, r.x, r.y, d, 0, 0, d->w, d->h < r.h ? d->h : r.h);
    return 1;
}
int mm_liststyle_header(mm_canvas *c, mm_rect cell, const mm_liststyle *s)
{
    if (!s->header || cell.w <= 0) return 0;
    slice_h(c, cell, s->header, 0, 0, s->header->w, s->header->h, s->hcap[0], s->hcap[1]);
    return 1;
}
void mm_liststyle_corners(mm_canvas *c, mm_rect r, const mm_liststyle *s)
{
    const mm_canvas *k = s->corners;
    if (!k) return;
    int w = k->w / 2, h = k->h / 2;
    if (r.w < 2 * w || r.h < 2 * h) return;
    mm_blit(c, r.x, r.y, k, 0, 0, w, h);
    mm_blit(c, r.x + r.w - w, r.y, k, w, 0, w, h);
    mm_blit(c, r.x, r.y + r.h - h, k, 0, h, w, h);
    mm_blit(c, r.x + r.w - w, r.y + r.h - h, k, w, h, w, h);
}
int mm_liststyle_check(mm_canvas *c, int x, int y, const mm_liststyle *s, int on)
{
    if (!s->check) return 0;
    int h = s->check->h / 2;
    mm_blit(c, x, y, s->check, 0, on ? h : 0, s->check->w, h);
    return 1;
}
static const char *sbkey(mm_theme *t, const char *k) { return mm_ini_get(mm_theme_ini(t), "ScrollBar", k); }
static const mm_canvas *sbbmp(mm_theme *t, const char *k) { const char *v = sbkey(t, k); return v ? mm_theme_bitmap(t, v) : NULL; }
int mm_sb_skinned(mm_theme *t) { return t && sbkey(t, "Up") && sbkey(t, "Down") && sbkey(t, "Track") && sbkey(t, "Thumb"); }
int mm_sb_width(mm_theme *t)
{
    const char *v = mm_sb_skinned(t) ? sbkey(t, "Width") : NULL;
    return v && atoi(v) >= 8 && atoi(v) <= 64 ? atoi(v) : 17;
}
static int thumb(mm_rect s, int first, int rows, int vis, int *ty, int *th)
{
    int track = s.h - 2 * s.w;
    if (rows <= vis || track < 8) return 0;
    *th = track * vis / rows; if (*th < 8) *th = 8;
    int maxf = rows - vis;
    *ty = s.y + s.w + (track - *th) * first / (maxf > 0 ? maxf : 1);
    return 1;
}
int mm_sb_part(mm_rect s, int first, int rows, int vis, int x, int y)
{
    if (x < s.x || x >= s.x + s.w || y < s.y || y >= s.y + s.h) return MM_SB_NONE;
    if (y < s.y + s.w) return MM_SB_UP;
    if (y >= s.y + s.h - s.w) return MM_SB_DOWN;
    int ty, th;
    if (!thumb(s, first, rows, vis, &ty, &th)) return MM_SB_NONE;
    return y < ty ? MM_SB_PGUP : y < ty + th ? MM_SB_THUMB : MM_SB_PGDN;
}
void mm_sb_draw(mm_canvas *c, mm_theme *t, mm_rect s, int first, int rows, int vis, int hover, int press)
{
    const mm_canvas *up = sbbmp(t, "Up"), *dn = sbbmp(t, "Down"), *tr = sbbmp(t, "Track"), *th = sbbmp(t, "Thumb"), *gr = sbbmp(t, "Grip");
    if (!up || !dn || !tr || !th) return;
    int tc[2] = { 0, 0 }, hc[2] = { 0, 0 };
    mm_ini_ints(mm_theme_ini(t), "ScrollBar", "TrackCaps", tc, 2);
    mm_ini_ints(mm_theme_ini(t), "ScrollBar", "ThumbCaps", hc, 2);
    int en = rows > vis;
    slice_v(c, s, tr, 0, 0, tr->w, tr->h, tc[0], tc[1]);
    for (int k = 0; k < 2; k++) {
        const mm_canvas *a = k ? dn : up;
        int part = k ? MM_SB_DOWN : MM_SB_UP, rh = a->h / 4;
        int row = !en ? 3 : press == part ? 2 : hover == part && !press ? 1 : 0;
        mm_blit(c, s.x, k ? s.y + s.h - s.w : s.y, a, 0, row * rh, s.w, rh < s.w ? rh : s.w);
    }
    int ty, tht;
    if (!thumb(s, first, rows, vis, &ty, &tht)) return;
    int col = press == MM_SB_THUMB ? 2 : hover == MM_SB_THUMB && !press ? 1 : 0;
    int cw = th->w / 3;
    slice_v(c, (mm_rect){ s.x, ty, s.w, tht }, th, col * cw, 0, cw, th->h, hc[0], hc[1]);
    if (gr) {
        int gw = gr->w / 3;
        if (gr->h + 4 <= tht) mm_blit(c, s.x + (s.w - gw) / 2, ty + (tht - gr->h) / 2, gr, col * gw, 0, gw, gr->h);
    }
}
void mm_slider_fill(mm_canvas *c, mm_theme *t, const char *sec, mm_rect r, int pos)
{
    const mm_ini *ini = mm_theme_ini(t);
    const char *f = mm_ini_get(ini, sec, "FillBitmap");
    const mm_canvas *b = f ? mm_theme_bitmap(t, f) : NULL;
    if (!b) return;
    mm_slider_geom g;
    if (!mm_slider_geom_get(t, sec, &g)) return;
    int vert = g.vert, mn = g.min, mx = g.max;
    int len = vert ? r.h : r.w;
    int a = mn > mx ? pos : 0, e = mn > mx ? len : pos;
    if (a < 0) a = 0;
    if (e > len) e = len;
    if (e <= a) return;
    if (vert) mm_blit(c, r.x, r.y + a, b, 0, a, r.w, e - a);
    else mm_blit(c, r.x + a, r.y, b, a, 0, e - a, r.h);
}
