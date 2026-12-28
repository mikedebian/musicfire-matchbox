#define _GNU_SOURCE
#include "libgrid.h"
#include "../gfx/text.h"
#include "../platform/window.h"
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
static int g_rowh = 16, g_sbw = 17;
static char g_font[64] = "Arial,9,FW_NORMAL";
#define ROWH g_rowh
#define SBW g_sbw
static mm_libgrid *g_sort;
void mm_libgrid_init(mm_libgrid *g, mm_library *lib)
{
    memset(g, 0, sizeof *g);
    g->lib = lib;
    g->view = MM_F_ALBUM;
    g->built_gen = -1;
    g->anchor = g->cursor = g->click_row = -1;
}
static void key_of(const mm_libtrack *t, int field, char *out, size_t n)
{
    mm_lib_field(t, field, out, n);
}
static int col_field(const mm_libgrid *g, int col)
{
    if (col == 0) return g->view == MM_F_TITLE ? MM_F_TITLE : MM_F_TITLE;
    return col - 1 < g->ncols ? g->cols[col - 1] : MM_F_TITLE;
}
static int numeric(int f) { return f == MM_F_TRACKNO || f == MM_F_YEAR || f == MM_F_BITRATE || f == MM_F_TIME; }
static long long numval(const mm_libtrack *t, int f)
{
    switch (f) { case MM_F_TRACKNO: return t->tag.track; case MM_F_YEAR: return t->tag.year;
                 case MM_F_BITRATE: return t->kbps; case MM_F_TIME: return t->ms; default: return 0; }
}
static int cmp_tracks(const void *a, const void *b)
{
    const mm_libgrid *g = g_sort;
    const mm_libtrack *x = &g->lib->t[*(const int *)a], *y = &g->lib->t[*(const int *)b];
    int f = col_field(g, g->sort_col);
    int r;
    if (numeric(f)) { long long p = numval(x, f), q = numval(y, f); r = p < q ? -1 : p > q; }
    else {
        char s1[300], s2[300];
        key_of(x, f, s1, sizeof s1); key_of(y, f, s2, sizeof s2);
        r = strcasecmp(s1, s2);
    }
    if (!r) {
        r = x->tag.track - y->tag.track;
        if (!r) r = strcasecmp(x->tag.title, y->tag.title);
    }
    return g->sort_desc ? -r : r;
}
static int cmp_album(const void *a, const void *b)
{
    int p = *(const int *)a, q = *(const int *)b;
    const mm_libtrack *x = &g_sort->lib->t[p], *y = &g_sort->lib->t[q];
    int r = x->tag.track - y->tag.track;
    if (!r) r = strcasecmp(x->tag.title, y->tag.title);
    return r ? r : p - q;
}
static int cmp_gk(const void *a, const void *b)
{
    const struct { char *k; int i; } *x = a, *y = b;
    int r = strcasecmp(x->k, y->k);
    if (!r) r = strcmp(x->k, y->k);
    return r ? r : x->i - y->i;
}
static int is_expanded(const mm_libgrid *g, const char *name)
{
    for (int i = 0; i < g->nexp; i++) if (!strcmp(g->expanded[i], name)) return 1;
    return 0;
}
static void set_expanded(mm_libgrid *g, const char *name, int on)
{
    for (int i = 0; i < g->nexp; i++)
        if (!strcmp(g->expanded[i], name)) {
            if (!on) { free(g->expanded[i]); g->expanded[i] = g->expanded[--g->nexp]; }
            return;
        }
    if (!on) return;
    g->expanded = realloc(g->expanded, (size_t)(g->nexp + 1) * sizeof *g->expanded);
    g->expanded[g->nexp++] = strdup(name);
}
static void build_rows(mm_libgrid *g)
{
    free(g->rows); free(g->sel);
    int max = g->ngroups + g->lib->n + 1;
    g->rows = calloc((size_t)max, sizeof *g->rows);
    g->nrows = 0;
    if (g->view == MM_F_TITLE) {
        for (int i = 0; i < g->lib->n; i++) g->rows[g->nrows++] = (mm_lgrow){ -1, g->order[i] };
    } else {
        for (int k = 0; k < g->ngroups; k++) {
            g->rows[g->nrows++] = (mm_lgrow){ k, -1 };
            if (is_expanded(g, g->gname[k]))
                for (int j = 0; j < g->gcount[k]; j++) g->rows[g->nrows++] = (mm_lgrow){ k, g->order[g->gstart[k] + j] };
        }
    }
    g->sel = calloc((size_t)(g->nrows + 1), 1);
    if (g->cursor >= g->nrows) g->cursor = g->nrows - 1;
}
void mm_libgrid_update(mm_libgrid *g)
{
    if (g->built_gen == g->lib->gen && g->built_view == g->view && g->built_sort == g->sort_col && g->built_desc == g->sort_desc)
        return;
    g->built_gen = g->lib->gen; g->built_view = g->view; g->built_sort = g->sort_col; g->built_desc = g->sort_desc;
    for (int i = 0; i < g->ngroups; i++) free(g->gname[i]);
    free(g->gname); free(g->gstart); free(g->gcount); free(g->order);
    g->gstart = g->gcount = NULL;
    int n = g->lib->n;
    g->order = malloc((size_t)(n + 1) * sizeof *g->order);
    g->gname = NULL; g->ngroups = 0;
    if (g->view != MM_F_TITLE) {
        struct gk { char *k; int i; } *v = malloc((size_t)(n + 1) * sizeof *v);
        for (int i = 0; i < n; i++) {
            char k[300];
            key_of(&g->lib->t[i], g->view, k, sizeof k);
            if (!k[0]) snprintf(k, sizeof k, "%s", g->view == MM_F_ALBUM ? "Unknown Album" : g->view == MM_F_ARTIST ? "Unknown Artist" : "Unknown");
            v[i].k = strdup(k); v[i].i = i;
        }
        qsort(v, (size_t)n, sizeof *v, cmp_gk);
        int desc = g->sort_col == 0 && g->sort_desc;
        char **names = malloc((size_t)(n + 1) * sizeof *names);
        int *start = calloc((size_t)(n + 1), sizeof *start), *count = calloc((size_t)(n + 1), sizeof *count);
        int nn = 0;
        for (int a = 0; a < n;) {
            int b = a + 1;
            while (b < n && !strcmp(v[a].k, v[b].k)) b++;
            names[nn] = v[a].k; start[nn] = a; count[nn] = b - a;
            for (int x = a + 1; x < b; x++) free(v[x].k);
            nn++; a = b;
        }
        g->gname = names; g->ngroups = nn;
        g->gstart = calloc((size_t)(nn + 1), sizeof *g->gstart);
        g->gcount = calloc((size_t)(nn + 1), sizeof *g->gcount);
        int k = 0;
        for (int o = 0; o < nn; o++) {
            int gi = desc ? nn - 1 - o : o;
            g->gstart[o] = k;
            for (int x = 0; x < count[gi]; x++) g->order[k++] = v[start[gi] + x].i;
            g->gcount[o] = count[gi];
        }
        if (desc) for (int a = 0; a < nn / 2; a++) { char *t = names[a]; names[a] = names[nn - 1 - a]; names[nn - 1 - a] = t; }
        free(v); free(start); free(count);
        for (int gi = 0; gi < nn; gi++) {
            k = g->gstart[gi] + g->gcount[gi];
            g_sort = g;
            int save = g->sort_col, sd = g->sort_desc;
            if (g->sort_col == 0) { g->sort_col = -1; g->sort_desc = 0; }
            if (g->sort_col < 0) {
                (void)k;
                qsort(g->order + g->gstart[gi], (size_t)g->gcount[gi], sizeof *g->order, cmp_album);
            } else qsort(g->order + g->gstart[gi], (size_t)g->gcount[gi], sizeof *g->order, cmp_tracks);
            g->sort_col = save; g->sort_desc = sd;
        }
    } else {
        for (int i = 0; i < n; i++) g->order[i] = i;
        g_sort = g;
        qsort(g->order, (size_t)n, sizeof *g->order, cmp_tracks);
    }
    build_rows(g);
}
static void hline(mm_canvas *c, int x, int y, int w, uint32_t col) { if (w > 0) mm_fill(c, (mm_rect){ x, y, w, 1 }, col); }
static void vline(mm_canvas *c, int x, int y, int h, uint32_t col) { if (h > 0) mm_fill(c, (mm_rect){ x, y, 1, h }, col); }
static void raised(mm_canvas *c, mm_rect r)
{
    hline(c, r.x, r.y, r.w - 1, 0xffe3e3e3u); vline(c, r.x, r.y, r.h - 1, 0xffe3e3e3u);
    hline(c, r.x + 1, r.y + 1, r.w - 3, 0xffffffffu); vline(c, r.x + 1, r.y + 1, r.h - 3, 0xffffffffu);
    hline(c, r.x, r.y + r.h - 1, r.w, 0xff696969u); vline(c, r.x + r.w - 1, r.y, r.h, 0xff696969u);
    hline(c, r.x + 1, r.y + r.h - 2, r.w - 2, 0xffa0a0a0u); vline(c, r.x + r.w - 2, r.y + 1, r.h - 2, 0xffa0a0a0u);
}
void mm_draw_vscroll(mm_canvas *c, mm_rect s, int first, int rows, int vis)
{
    mm_fill(c, s, 0xfff4f4f4u);
    mm_rect up = { s.x, s.y, s.w, SBW }, dn = { s.x, s.y + s.h - SBW, s.w, SBW };
    mm_fill(c, up, 0xfff0f0f0u); mm_fill(c, dn, 0xfff0f0f0u);
    raised(c, up); raised(c, dn);
    for (int i = 0; i < 4; i++) {
        hline(c, up.x + up.w / 2 - i, up.y + up.h / 2 - 2 + i, 2 * i + 1, 0xff000000u);
        hline(c, dn.x + dn.w / 2 - i, dn.y + dn.h / 2 + 1 - i, 2 * i + 1, 0xff000000u);
    }
    int track = s.h - 2 * SBW;
    if (track < 8) return;
    int th = track * vis / rows; if (th < 8) th = 8;
    int maxf = rows - vis;
    int ty = s.y + SBW + (track - th) * first / (maxf > 0 ? maxf : 1);
    mm_rect tr = { s.x, ty, s.w, th };
    mm_fill(c, tr, 0xfff0f0f0u);
    raised(c, tr);
}
void mm_libgrid_render(mm_libgrid *g, mm_canvas *c, mm_rect body, const int *colx, int ncolx,
                       uint32_t fg, uint32_t bg, uint32_t hfg, uint32_t hbg)
{
    mm_libgrid_update(g);
    g->body = body;
    const mm_liststyle *st = g->style && g->style->on ? g->style : NULL;
    if (st) mm_liststyle_back(c, body, st);
    else mm_fill(c, body, bg);
    int vis = body.h / ROWH;
    if (g->first > g->nrows - vis) g->first = g->nrows - vis;
    if (g->first < 0) g->first = 0;
    int sb = g->nrows > vis;
    int right = body.x + body.w - (sb ? SBW : 0);
    mm_font *f = mm_font_get(g_font);
    mm_canvas clip;
    int cw = right - body.x;
    if (cw <= 0 || mm_canvas_init(&clip, cw, body.h)) return;
    if (st) {
        for (int y = 0; y < body.h && body.y + y < c->h; y++)
            memcpy(clip.px + (size_t)y * cw, c->px + (size_t)(body.y + y) * c->stride + body.x, (size_t)cw * 4);
    } else mm_fill(&clip, (mm_rect){ 0, 0, cw, body.h }, bg);
    for (int r = g->first, k = 0; r < g->nrows && k <= vis; r++, k++) {
        int y = k * ROWH;
        mm_lgrow row = g->rows[r];
        int sel = g->sel[r];
        uint32_t tfg = sel ? (st && st->has_seltext ? st->seltext : hfg) : (st && st->has_text ? st->text : fg);
        if (st) {
            mm_liststyle_row(&clip, (mm_rect){ 0, y, cw, ROWH }, st, r, sel);
            if (sel && !st->has_sel) mm_fill(&clip, (mm_rect){ 0, y, cw, ROWH }, hbg);
        } else if (sel) mm_fill(&clip, (mm_rect){ 0, y, cw, ROWH }, hbg);
        if (row.track < 0) {
            int ex = is_expanded(g, g->gname[row.group]);
            if (st && st->group) {
                int gh = st->group->h / 2;
                mm_blit(&clip, 0, y + (ROWH - gh) / 2, st->group, 0, ex ? gh : 0, st->group->w, gh);
                int tx = st->group->w + 4;
                mm_text_draw(&clip, f, g->gname[row.group], (mm_rect){ tx, y, colx[1] - colx[0] - tx - 2, ROWH }, MM_ALIGN_LEFT, tfg);
                continue;
            }
            if (g->grp_img[ex]) {
                mm_draw_masked(&clip, 0, y + (ROWH - g->grp_img[ex]->h) / 2, g->grp_img[ex], g->grp_mask[ex]);
                char s[400];
                snprintf(s, sizeof s, "%s", g->gname[row.group]);
                int tx = g->grp_img[ex]->w + 3;
                mm_text_draw(&clip, f, s, (mm_rect){ tx, y, colx[1] - colx[0] - tx - 2, ROWH }, MM_ALIGN_LEFT, tfg);
                continue;
            }
            mm_rect b = { 5, y + 3, 9, 9 };
            mm_fill(&clip, b, 0xffffffffu);
            hline(&clip, b.x, b.y, 9, 0xff808080u); hline(&clip, b.x, b.y + 8, 9, 0xff808080u);
            vline(&clip, b.x, b.y, 9, 0xff808080u); vline(&clip, b.x + 8, b.y, 9, 0xff808080u);
            hline(&clip, b.x + 2, b.y + 4, 5, 0xff000000u);
            if (!ex) vline(&clip, b.x + 4, b.y + 2, 5, 0xff000000u);
            char s[400];
            snprintf(s, sizeof s, "%s", g->gname[row.group]);
            mm_text_draw(&clip, f, s, (mm_rect){ 20, y, colx[1] - colx[0] - 22, ROWH }, MM_ALIGN_LEFT, tfg);
            continue;
        }
        const mm_libtrack *t = &g->lib->t[row.track];
        int indent = g->view == MM_F_TITLE ? 20 : 22;
        if (g->view != MM_F_TITLE) {
            int last = r + 1 >= g->nrows || g->rows[r + 1].track < 0;
            const mm_canvas *ti = g->tree_img[last];
            if (ti) {
                mm_draw_masked(&clip, 0, y + (ROWH - ti->h) / 2, ti, g->tree_mask[last]);
                indent = ti->w + 3;
            }
        }
        if (g->view == MM_F_TITLE && g->track_icon) {
            const mm_canvas *ic = g->track_icon, *mk = g->track_mask;
            for (int yy = 0; yy < ic->h; yy++)
                for (int xx = 0; xx < ic->w; xx++) {
                    int dx = xx, dy = y + 1 + yy;
                    if (dx >= cw || dy >= body.h) continue;
                    if (mk && xx < mk->w && yy < mk->h && (mk->px[yy * mk->w + xx] & 0xffffff) == 0) continue;
                    clip.px[dy * cw + dx] = ic->px[yy * ic->w + xx] | 0xff000000u;
                }
        }
        for (int ci = 0; ci + 1 < ncolx && ci <= g->ncols; ci++) {
            int x0 = colx[ci] - body.x, x1 = colx[ci + 1] - body.x;
            if (x0 >= cw) break;
            if (x1 > cw) x1 = cw;
            char v[400];
            mm_lib_field(t, col_field(g, ci), v, sizeof v);
            int f2 = col_field(g, ci);
            int align = f2 == MM_F_TIME || f2 == MM_F_BITRATE || f2 == MM_F_TRACKNO ? MM_ALIGN_RIGHT : MM_ALIGN_LEFT;
            mm_rect cr = { x0 + (ci == 0 ? indent : 3), y, x1 - x0 - (ci == 0 ? indent : 3) - 3, ROWH };
            if (cr.w > 0) mm_text_draw(&clip, f, v, cr, align, tfg);
        }
    }
    if (g->cursor >= g->first && g->cursor <= g->first + vis && g->cursor < g->nrows) {
        int y0 = (g->cursor - g->first) * ROWH, y1 = y0 + ROWH - 2;
        for (int yy = y0; yy <= y1; yy++) {
            if (yy < 0 || yy >= body.h) continue;
            for (int x = 0; x < cw; x++) {
                if (yy != y0 && yy != y1 && x != 0 && x != cw - 1) continue;
                if (((x + yy) & 1) == 1) clip.px[yy * cw + x] ^= 0x00ffffffu;
            }
        }
    }
    for (int ci = 1; ci + 1 < ncolx && ci <= g->ncols; ci++) {
        int x = colx[ci] - body.x - 1;
        if (x >= 0 && x < cw) {
            if (st && st->grid) mm_fill_blend(&clip, (mm_rect){ x, 0, 1, body.h }, st->grid);
            else for (int yy = 0; yy < body.h; yy++) clip.px[yy * cw + x] = 0xffc0c0c0u;
        }
    }
    mm_blit(c, body.x, body.y, &clip, 0, 0, cw, body.h);
    mm_canvas_free(&clip);
    if (g->cursor >= g->first && g->cursor < g->first + vis && g->cursor < g->nrows) {
        static const char *pat[10] = {
            "WWWWWWD", "LLLLLSD", "KKFFFSD", "FKKFFSD", "FFKKFSD",
            "FFFKKSD", "FFKKFSD", "FKKFFSD", "SSSSSSD", "DDDDDDD" };
        int bx = body.x - 9, by = body.y + (g->cursor - g->first) * ROWH + 2;
        for (int yy = 0; yy < 10; yy++)
            for (int xx = 0; xx < 7; xx++) {
                int px = bx + xx, py = by + yy;
                if (px < 0 || py < 0 || px >= c->w || py >= c->h) continue;
                uint32_t col;
                switch (pat[yy][xx]) {
                case 'W': col = 0xffffffffu; break;
                case 'L': col = 0xffe3e3e3u; break;
                case 'S': col = 0xffa0a0a0u; break;
                case 'D': col = 0xff696969u; break;
                case 'K': col = 0xff000000u; break;
                default: col = 0xfff0f0f0u;
                }
                c->px[py * c->w + px] = col;
            }
    }
    if (sb) {
        mm_rect sr = { right, body.y, SBW, body.h };
        if (mm_sb_skinned(g->theme)) mm_sb_draw(c, g->theme, sr, g->first, g->nrows, vis, g->sb_hover, g->sb_drag ? MM_SB_THUMB : g->sb_press);
        else mm_draw_vscroll(c, sr, g->first, g->nrows, vis);
    }
}
void mm_libgrid_metrics(int rowh, int sbw, const char *font)
{
    g_rowh = rowh > 0 ? rowh : 16;
    g_sbw = sbw > 0 ? sbw : 17;
    snprintf(g_font, sizeof g_font, "%s", font && *font ? font : "Arial,9,FW_NORMAL");
}
int mm_libgrid_sb_part(const mm_libgrid *g, int x, int y)
{
    int vis = g->body.h / ROWH;
    if (g->body.w <= SBW || g->nrows <= vis) return MM_SB_NONE;
    return mm_sb_part((mm_rect){ g->body.x + g->body.w - SBW, g->body.y, SBW, g->body.h }, g->first, g->nrows, vis, x, y);
}
static long long now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000; }
static void toggle_group(mm_libgrid *g, int r)
{
    const char *name = g->gname[g->rows[r].group];
    set_expanded(g, name, !is_expanded(g, name));
    int keep = g->first;
    build_rows(g);
    g->first = keep;
    if (r < g->nrows) { g->sel[r] = 1; g->cursor = g->anchor = r; }
}
static void scroll_to(mm_libgrid *g, int r)
{
    int vis = g->body.h / ROWH;
    if (r < g->first) g->first = r;
    if (vis > 0 && r >= g->first + vis) g->first = r - vis + 1;
}
int mm_libgrid_wheel(mm_libgrid *g, int notches)
{
    int vis = g->body.h / ROWH, f = g->first + 3 * notches;
    if (f > g->nrows - vis) f = g->nrows - vis;
    if (f < 0) f = 0;
    if (f == g->first) return 0;
    g->first = f;
    return 1;
}
int mm_libgrid_rclick(mm_libgrid *g, int x, int y)
{
    mm_rect b = g->body;
    int vis = b.h / ROWH, sb = g->nrows > vis;
    if (x < b.x || y < b.y || y >= b.y + b.h || (sb && x >= b.x + b.w - SBW)) return 0;
    int r = g->first + (y - b.y) / ROWH;
    if (r < 0 || r >= g->nrows) return 0;
    if (!g->sel[r]) { memset(g->sel, 0, (size_t)g->nrows); g->sel[r] = 1; g->anchor = r; }
    g->cursor = r;
    return 1;
}
int mm_libgrid_pointer(mm_libgrid *g, int kind, int x, int y, int mods)
{
    mm_rect b = g->body;
    int vis = b.h / ROWH, sb = g->nrows > vis;
    if (g->sb_drag) {
        if (kind == MM_PTR_MOTION) {
            int track = b.h - 2 * SBW, th = track * vis / (g->nrows ? g->nrows : 1);
            if (th < 8) th = 8;
            if (track - th > 0) { g->first = g->sb_first0 + (y - g->sb_y0) * (g->nrows - vis) / (track - th); scroll_to(g, g->first); }
            if (g->first > g->nrows - vis) g->first = g->nrows - vis;
            if (g->first < 0) g->first = 0;
            return MM_LG_REDRAW;
        }
        if (kind == MM_PTR_UP) g->sb_drag = 0;
        return MM_LG_NONE;
    }
    if (kind != MM_PTR_DOWN) return MM_LG_NONE;
    if (sb && x >= b.x + b.w - SBW) {
        int ly = y - b.y;
        if (ly < SBW) g->first--;
        else if (ly >= b.h - SBW) g->first++;
        else {
            int track = b.h - 2 * SBW, th = track * vis / g->nrows; if (th < 8) th = 8;
            int ty = SBW + (track - th) * g->first / (g->nrows - vis > 0 ? g->nrows - vis : 1);
            if (ly < ty) g->first -= vis;
            else if (ly >= ty + th) g->first += vis;
            else { g->sb_drag = 1; g->sb_y0 = y; g->sb_first0 = g->first; }
        }
        if (g->first > g->nrows - vis) g->first = g->nrows - vis;
        if (g->first < 0) g->first = 0;
        return MM_LG_REDRAW;
    }
    int r = g->first + (y - b.y) / ROWH;
    if (r < 0 || r >= g->nrows) {
        memset(g->sel, 0, (size_t)g->nrows);
        return MM_LG_REDRAW;
    }
    long long t = now_ms();
    int dbl = r == g->click_row && t - g->click_ms < 500;
    g->click_row = dbl ? -1 : r; g->click_ms = t;
    int group = g->rows[r].track < 0;
    if (group && !dbl && x - b.x < 0x21) { toggle_group(g, r); return MM_LG_REDRAW; }
    if (dbl) {
        if (group) { toggle_group(g, r); return MM_LG_REDRAW; }
        if (!g->sel[r]) { memset(g->sel, 0, (size_t)g->nrows); g->sel[r] = 1; }
        return MM_LG_PLAY;
    }
    if (mods & MM_MOD_SHIFT && g->anchor >= 0) {
        memset(g->sel, 0, (size_t)g->nrows);
        int a = g->anchor < r ? g->anchor : r, z = g->anchor < r ? r : g->anchor;
        for (int i = a; i <= z; i++) g->sel[i] = 1;
    } else if (mods & MM_MOD_CTRL) {
        g->sel[r] = !g->sel[r];
        g->anchor = r;
    } else {
        memset(g->sel, 0, (size_t)g->nrows);
        g->sel[r] = 1;
        g->anchor = r;
    }
    g->cursor = r;
    return MM_LG_REDRAW;
}
int mm_libgrid_key(mm_libgrid *g, unsigned code, int mods)
{
    if (!g->nrows) return MM_LG_NONE;
    int vis = g->body.h / ROWH;
    int r = g->cursor < 0 ? 0 : g->cursor;
    switch (code) {
    case KEY_UP: r--; break;
    case KEY_DOWN: r++; break;
    case KEY_PAGEUP: r -= vis; break;
    case KEY_PAGEDOWN: r += vis; break;
    case KEY_HOME: r = 0; break;
    case KEY_END: r = g->nrows - 1; break;
    case KEY_ENTER: case KEY_KPENTER:
        if (g->cursor >= 0 && g->rows[g->cursor].track < 0) { toggle_group(g, g->cursor); return MM_LG_REDRAW; }
        return g->cursor >= 0 ? MM_LG_PLAY : MM_LG_NONE;
    case KEY_RIGHT: case KEY_LEFT:
        if (g->cursor >= 0 && g->rows[g->cursor].track < 0 &&
            is_expanded(g, g->gname[g->rows[g->cursor].group]) != (code == KEY_RIGHT)) toggle_group(g, g->cursor);
        return MM_LG_REDRAW;
    default: return MM_LG_NONE;
    }
    if (r < 0) r = 0;
    if (r >= g->nrows) r = g->nrows - 1;
    if (!(mods & MM_MOD_SHIFT)) { memset(g->sel, 0, (size_t)g->nrows); g->anchor = r; g->sel[r] = 1; }
    else { memset(g->sel, 0, (size_t)g->nrows); int a = g->anchor < r ? g->anchor : r, z = g->anchor < r ? r : g->anchor; for (int i = a; i <= z; i++) g->sel[i] = 1; }
    g->cursor = r;
    scroll_to(g, r);
    return MM_LG_REDRAW;
}
int mm_libgrid_selected(mm_libgrid *g, int *out, int max)
{
    int n = 0;
    for (int r = 0; r < g->nrows && n < max; r++) {
        if (!g->sel[r]) continue;
        mm_lgrow row = g->rows[r];
        if (row.track >= 0) {
            int dup = 0;
            for (int i = 0; i < n && !dup; i++) dup = out[i] == row.track;
            if (!dup) out[n++] = row.track;
        } else {
            for (int j = 0; j < g->gcount[row.group] && n < max; j++) out[n++] = g->order[g->gstart[row.group] + j];
        }
    }
    return n;
}
void mm_libgrid_expand_all(mm_libgrid *g, int on)
{
    for (int k = 0; k < g->ngroups; k++) set_expanded(g, g->gname[k], on);
    build_rows(g);
}
void mm_libgrid_select_all(mm_libgrid *g)
{
    memset(g->sel, 1, (size_t)g->nrows);
}
static int cell_match(const char *cell, const char *what, int flags)
{
    if (flags & 1) return (flags & 2) ? strcasestr(cell, what) != NULL : strstr(cell, what) != NULL;
    return (flags & 2) ? !strcasecmp(cell, what) : !strcmp(cell, what);
}
void mm_libgrid_reveal(mm_libgrid *g, int track)
{
    mm_libgrid_update(g);
    for (int k = 0; k < g->ngroups && g->view != MM_F_TITLE; k++)
        for (int j = 0; j < g->gcount[k]; j++)
            if (g->order[g->gstart[k] + j] == track && !is_expanded(g, g->gname[k])) { set_expanded(g, g->gname[k], 1); build_rows(g); }
    for (int r = 0; r < g->nrows; r++) {
        if (g->rows[r].track != track) continue;
        memset(g->sel, 0, (size_t)g->nrows);
        g->sel[r] = 1;
        g->cursor = g->anchor = r;
        int vis = g->body.h / ROWH;
        if (vis < 1) vis = 1;
        if (r < g->first) g->first = r;
        else if (r >= g->first + vis) g->first = r - vis + 1;
        return;
    }
}
int mm_libgrid_find(mm_libgrid *g, const char *what, int flags, int *pos, int *col)
{
    mm_libgrid_update(g);
    int n = g->lib->n, nc = 1 + g->ncols;
    if (!n || !what[0]) return 1;
    int dir = (flags & 4) ? -1 : 1;
    int p = *pos, c = *col;
    if (flags & 8) { p = dir > 0 ? 0 : n - 1; c = dir > 0 ? 0 : nc - 1; }
    else {
        c += dir;
        if (c >= nc) { c = 0; p++; }
        if (c < 0) { c = nc - 1; p--; }
    }
    for (; p >= 0 && p < n; p += dir, c = dir > 0 ? 0 : nc - 1) {
        const mm_libtrack *t = &g->lib->t[g->order[p]];
        for (; c >= 0 && c < nc; c += dir) {
            char cell[512];
            mm_lib_field(t, col_field(g, c), cell, sizeof cell);
            if (cell[0] && cell_match(cell, what, flags)) {
                *pos = p; *col = c;
                mm_libgrid_reveal(g, g->order[p]);
                return 0;
            }
        }
    }
    return 1;
}
