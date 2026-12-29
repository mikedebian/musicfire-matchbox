#define _GNU_SOURCE
#include "dialog.h"
#include "../gfx/bmp.h"
#include "../gfx/text.h"
#include "../platform/window.h"
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define FACE mm_rgb(240, 240, 240)
#define HILITE mm_rgb(255, 255, 255)
#define LIGHT mm_rgb(227, 227, 227)
#define SHADOW mm_rgb(160, 160, 160)
#define DKSHAD mm_rgb(105, 105, 105)
#define WINDOW mm_rgb(255, 255, 255)
#define TEXT mm_rgb(0, 0, 0)
#define GRAYTXT mm_rgb(109, 109, 109)
#define SELBG mm_rgb(51, 153, 255)
typedef struct { char cls[32]; int id, x, y, w, h; unsigned style; char *text; unsigned exstyle; } tctl;
typedef struct { int id, w, h; unsigned style; char *title; tctl *c; int n; } ttpl;
static ttpl *g_tpl;
static int g_ntpl;
static char *unq(const char *s, const char **end)
{
    char *o = malloc(strlen(s) + 1), *q = o;
    if (*s == '"') s++;
    while (*s && *s != '"') {
        if (*s == '\\' && s[1]) {
            s++;
            *q++ = *s == 'n' ? '\n' : *s == 't' ? '\t' : *s == 'r' ? '\r' : *s;
            s++;
        } else *q++ = *s++;
    }
    *q = 0;
    if (*s == '"') s++;
    if (end) *end = s;
    return o;
}
static char g_res_dir[1024];
static void tpl_head(ttpl *cur, const char *line)
{
    int x, y, fs, k = 0;
    sscanf(line + 7, "%d %d %d %d %d %x %d %n", &cur->id, &x, &y, &cur->w, &cur->h, &cur->style, &fs, &k);
    const char *p = line + 7 + k, *e;
    free(unq(p, &e));
    while (*e == ' ') e++;
    cur->title = unq(e, NULL);
}
static void tpl_ctl(ttpl *cur, const char *line)
{
    cur->c = realloc(cur->c, (size_t)(cur->n + 1) * sizeof *cur->c);
    tctl *c = &cur->c[cur->n++];
    const char *e;
    char *cls = unq(line + 4, &e);
    snprintf(c->cls, sizeof c->cls, "%s", cls);
    free(cls);
    int k = 0;
    sscanf(e, " %d %d %d %d %d %x %n", &c->id, &c->x, &c->y, &c->w, &c->h, &c->style, &k);
    const char *after = NULL;
    c->text = unq(e + k, &after);
    c->exstyle = 0;
    if (after) sscanf(after, " ex %x", &c->exstyle);
}
int mm_dlg_load(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    if (!g_res_dir[0]) {
        const char *sl = strrchr(path, '/');
        snprintf(g_res_dir, sizeof g_res_dir, "%.*s/Resources", sl ? (int)(sl - path) : 1, sl ? path : ".");
    }
    char line[4096];
    ttpl *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "dialog ", 7)) {
            g_tpl = realloc(g_tpl, (size_t)(g_ntpl + 1) * sizeof *g_tpl);
            cur = &g_tpl[g_ntpl++];
            memset(cur, 0, sizeof *cur);
            tpl_head(cur, line);
        } else if (!strncmp(line, "ctl ", 4) && cur) tpl_ctl(cur, line);
        else if (!strncmp(line, "end", 3)) cur = NULL;
    }
    fclose(f);
    return 0;
}
int mm_dlg_tpl_size(int id, int w, int h)
{
    for (int i = 0; i < g_ntpl; i++) if (g_tpl[i].id == id) { g_tpl[i].w = w; g_tpl[i].h = h; return 0; }
    return -1;
}
int mm_dlg_tpl_replace(int id, const char *text)
{
    ttpl *t = NULL;
    for (int i = 0; i < g_ntpl; i++) if (g_tpl[i].id == id) { t = &g_tpl[i]; break; }
    if (!t || strncmp(text, "dialog ", 7)) return -1;
    for (int i = 0; i < t->n; i++) free(t->c[i].text);
    free(t->c); free(t->title);
    memset(t, 0, sizeof *t);
    const char *p = text;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        char *line = strndup(p, l);
        if (!strncmp(line, "dialog ", 7)) tpl_head(t, line);
        else if (!strncmp(line, "ctl ", 4)) tpl_ctl(t, line);
        free(line);
        p += l + (e ? 1 : 0);
    }
    t->id = id;
    return 0;
}
int mm_dlg_tpl_add(int id, const char *ctl_line)
{
    ttpl *cur = NULL;
    for (int i = g_ntpl - 1; i >= 0; i--) if (g_tpl[i].id == id) { cur = &g_tpl[i]; break; }
    if (!cur || strncmp(ctl_line, "ctl ", 4)) return -1;
    tctl *nc = realloc(cur->c, (size_t)(cur->n + 1) * sizeof *cur->c);
    if (!nc) return -1;
    cur->c = nc;
    tctl *c = &cur->c[cur->n++];
    memset(c, 0, sizeof *c);
    const char *e;
    char *cls = unq(ctl_line + 4, &e);
    snprintf(c->cls, sizeof c->cls, "%s", cls);
    free(cls);
    int k = 0;
    sscanf(e, " %d %d %d %d %d %x %n", &c->id, &c->x, &c->y, &c->w, &c->h, &c->style, &k);
    const char *after = NULL;
    c->text = unq(e + k, &after);
    if (after) sscanf(after, " ex %x", &c->exstyle);
    return 0;
}
int mm_dlg_tpl_move(int id, int ctl_id, int x, int y, int w, int h)
{
    for (int i = g_ntpl - 1; i >= 0; i--)
        if (g_tpl[i].id == id) {
            for (int k = 0; k < g_tpl[i].n; k++)
                if (g_tpl[i].c[k].id == ctl_id) { tctl *c = &g_tpl[i].c[k]; c->x = x; c->y = y; c->w = w; c->h = h; return 0; }
            return -1;
        }
    return -1;
}
int mm_dlg_tpl_set(int id, int ctl_id, const char *match, int x, int y, int w, int h, const char *text)
{
    for (int i = g_ntpl - 1; i >= 0; i--)
        if (g_tpl[i].id == id) {
            for (int k = 0; k < g_tpl[i].n; k++) {
                tctl *c = &g_tpl[i].c[k];
                if (c->id != ctl_id) continue;
                if (ctl_id == -1 && (!match || !c->text || strncmp(c->text, match, strlen(match)))) continue;
                if (w > 0) { c->x = x; c->y = y; c->w = w; c->h = h; }
                if (text) { char *t = strdup(text); if (!t) return -1; free(c->text); c->text = t; }
                return 0;
            }
            return -1;
        }
    return -1;
}
static const ttpl *g_tpl_tmp;
static const ttpl *tpl(int id)
{
    if (id == -1 && g_tpl_tmp) return g_tpl_tmp;
    for (int i = g_ntpl - 1; i >= 0; i--) if (g_tpl[i].id == id) return &g_tpl[i];
    return NULL;
}
enum { K_PUSH, K_CHECK, K_RADIO, K_GROUP, K_STATIC, K_EDIT, K_COMBO, K_TRACK, K_OTHER, K_SCROLL, K_TREE, K_LIST, K_PROGRESS, K_DTP, K_SPIN };
typedef struct {
    const tctl *t;
    int kind;
    int x, y, w, h;
    int check, enabled, visible, deflt;
    char text[8192];
    mm_canvas *img;
    int natural;
    tctl *own_t;
    const mm_canvas *istrip;
    int isz; unsigned char *iicon;
    int lv;
    int clickable;
    int etop;
    int cpos;
    int escr;
    char **items; int nitems, sel;
    int tpos, tmin, tmax;
    struct tnode { char *label; int parent, depth, expanded, has_children; } *nodes;
    int nnodes;
    unsigned char *lsel; int top, anchor, lcur;
    int prog;
    int dy, dmo, dd, dh, dmi; char dfmt[40]; int dfield;
    int cal_y, cal_mo;
    int in_edge;
    int ncols, colw[4], checks; char coltitle[4][32]; unsigned char *ichk;
    int grid;
    int buddy;
    uint32_t pcolor;
} ctl;
typedef struct { const ttpl *t; ctl *c; int n; } page;
static size_t caret(const ctl *c);
static mm_font *dfont(void);
static int edit_scroll(ctl *k, const char *shown, size_t sp, int w)
{
    char pre[8192];
    size_t l = sp < sizeof pre - 1 ? sp : sizeof pre - 1;
    memcpy(pre, shown, l); pre[l] = 0;
    int cx = mm_text_width(dfont(), pre), tw = mm_text_width(dfont(), shown);
    if (cx - k->escr > w) k->escr = cx - w;
    if (cx < k->escr) k->escr = cx;
    if (k->escr > 0 && tw - k->escr < w) k->escr = tw - w > 0 ? tw - w : 0;
    if (k->escr < 0) k->escr = 0;
    return cx;
}
static int row_h(const ctl *k);
static mm_font *lfont(const ctl *k);
#define HDR_H 17
struct mm_dlg {
    char title[128];
    page *p; int np, cur;
    int w, h, px, py, pw, ph;
    int tab_y, tab_h;
    int btn_y, btn_w, btn_h, btn_x[3];
    int hot_page, hot_id, down_page, down_id, down_in;
    int focus_page, focus_id;
    int dirty;
    int cmd_page, cmd_id;
    int pop_page, pop_id, pop_hover, pop_rows;
    int sheet;
    int scroll_dir;
    ctl *edrag;
    int edrag_off, edrag_oy;
    ttpl *own;
    int tree_ev, tree_node;
    long long click_ms; int click_id, click_row;
    int list_dbl;
    int list_check;
    int click_x, click_y;
    int mods;
    int tab_x;
    int sheet_hidden;
    int notabs;
    int pop_top;
    int pop_drag, pop_drag_off;
};
static int pox(const mm_dlg *d, int pg) { return d->sheet == 2 && pg == 0 ? 0 : d->px; }
static int poy(const mm_dlg *d, int pg) { return d->sheet == 2 && pg == 0 ? 0 : d->py; }
static int px_x(int x) { return (x * 6 + 2) / 4; }
static int px_y(int y) { return (y * 13 + 4) / 8; }
static mm_font *dfont(void) { return mm_font_get("MS Sans Serif,8,FW_NORMAL"); }
static int kind_of(const tctl *t)
{
    unsigned bs = t->style & 0xf;
    if (!strcasecmp(t->cls, "Button")) {
        if (bs == 7) return K_GROUP;
        if (bs == 2 || bs == 3 || bs == 5 || bs == 6) return K_CHECK;
        if (bs == 4 || bs == 9) return K_RADIO;
        return K_PUSH;
    }
    if (!strcasecmp(t->cls, "Static")) return K_STATIC;
    if (!strcasecmp(t->cls, "Edit")) return K_EDIT;
    if (!strcasecmp(t->cls, "ComboBox")) return K_COMBO;
    if (!strcasecmp(t->cls, "msctls_trackbar32")) return K_TRACK;
    if (!strcasecmp(t->cls, "ScrollBar")) return K_SCROLL;
    if (!strcasecmp(t->cls, "SysTreeView32")) return K_TREE;
    if (!strcasecmp(t->cls, "ListBox")) return K_LIST;
    if (!strcasecmp(t->cls, "SysListView32")) return K_LIST;
    if (!strcasecmp(t->cls, "msctls_progress32")) return K_PROGRESS;
    if (!strcasecmp(t->cls, "SysDateTimePick32")) return K_DTP;
    if (!strcasecmp(t->cls, "msctls_updown32")) return K_SPIN;
    return K_OTHER;
}
static void strip_amp(char *dst, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 1 < n; s++) {
        if (*s == '&') { if (s[1] == '&') dst[k++] = *++s; continue; }
        dst[k++] = *s;
    }
    dst[k] = 0;
}
static void res_picture(ctl *c)
{
    unsigned ss = c->t->style & 0x1f;
    if (c->kind != K_STATIC || (ss != 0xe && ss != 3) || c->t->text[0] != '#' || !g_res_dir[0]) return;
    int id = atoi(c->t->text + 1);
    char p[1200];
    mm_canvas img;
    int ok;
    if (ss == 3) { snprintf(p, sizeof p, "%s/mmjb_%d.ico", g_res_dir, id); ok = !mm_ico_load(p, 32, &img); }
    else { snprintf(p, sizeof p, "%s/mmjb_%d.bmp", g_res_dir, id); ok = !mm_bmp_load(p, &img); }
    if (!ok) return;
    c->img = calloc(1, sizeof *c->img);
    *c->img = img;
    c->natural = 1;
    c->w = img.w; c->h = img.h;
    c->text[0] = 0;
}
static int add_page(mm_dlg *d, int id, int *mw, int *mh)
{
    const ttpl *t = tpl(id);
    if (!t) return -1;
    page *pg = &d->p[d->np++];
    pg->t = t;
    pg->c = calloc((size_t)t->n, sizeof *pg->c);
    pg->n = t->n;
    for (int k = 0; k < t->n; k++) {
        ctl *c = &pg->c[k];
        c->t = &t->c[k];
        c->kind = kind_of(c->t);
        c->lv = !strcasecmp(c->t->cls, "SysListView32") && !(c->t->style & 4);
        c->x = px_x(c->t->x); c->y = px_y(c->t->y);
        c->w = px_x(c->t->x + c->t->w) - c->x; c->h = px_y(c->t->y + c->t->h) - c->y;
        if (c->kind == K_COMBO) c->h = px_y(12) + 1;
        c->enabled = !(c->t->style & 0x08000000);
        c->visible = (c->t->style & 0x10000000) != 0;
        c->deflt = c->kind == K_PUSH && (c->t->style & 0xf) == 1;
        c->sel = -1; c->tmax = 100;
        strip_amp(c->text, sizeof c->text, c->t->text);
        if (c->kind == K_PROGRESS) c->text[0] = 0;
        res_picture(c);
    }
    for (int k = 1; k < t->n; k++) {
        ctl *c = &pg->c[k], *b = &pg->c[k - 1];
        if (c->kind != K_SPIN || !(c->t->style & 0x10)) continue;
        c->buddy = k;
        c->tmin = 0; c->tmax = 100;
        if ((c->t->style & 4) && b->kind == K_EDIT) {
            c->y = b->y; c->h = b->h;
            c->x = b->x + b->w - c->w;
            b->w -= c->w;
        }
    }
    if (px_x(t->w) > *mw) *mw = px_x(t->w);
    if (px_y(t->h) > *mh) *mh = px_y(t->h);
    return 0;
}
mm_dlg *mm_sheet_new(const char *title, const int *ids, int n)
{
    mm_dlg *d = calloc(1, sizeof *d);
    snprintf(d->title, sizeof d->title, "%s", title);
    d->p = calloc((size_t)n, sizeof *d->p);
    d->sheet = 1;
    int mw = 0, mh = 0;
    for (int i = 0; i < n; i++) add_page(d, ids[i], &mw, &mh);
    int m = px_x(7);
    d->tab_y = px_y(7); d->tab_h = 20; d->tab_x = m;
    d->px = m + 4; d->py = d->tab_y + d->tab_h + 4;
    d->pw = mw; d->ph = mh;
    d->w = d->px + mw + 4 + m;
    d->btn_w = px_x(50); d->btn_h = px_y(14);
    d->btn_y = d->py + mh + 4 + px_y(7);
    d->h = d->btn_y + d->btn_h + px_y(7);
    for (int b = 0; b < 3; b++) d->btn_x[b] = d->w - m - (3 - b) * d->btn_w - (2 - b) * px_x(4);
    d->hot_id = d->down_id = d->focus_id = -2;
    d->pop_id = -2;
    return d;
}
mm_dlg *mm_dlg_new(int id)
{
    mm_dlg *d = calloc(1, sizeof *d);
    d->p = calloc(1, sizeof *d->p);
    int mw = 0, mh = 0;
    if (add_page(d, id, &mw, &mh)) { free(d->p); free(d); return NULL; }
    snprintf(d->title, sizeof d->title, "%s", d->p[0].t->title ? d->p[0].t->title : "");
    d->pw = d->w = mw; d->ph = d->h = mh;
    d->hot_id = d->down_id = d->focus_id = -2;
    d->pop_id = -2;
    return d;
}
mm_dlg *mm_dlg_hosted(int host, const int *ids, int n, int sx, int sy)
{
    mm_dlg *d = calloc(1, sizeof *d);
    d->p = calloc((size_t)n + 1, sizeof *d->p);
    int hw = 0, hh = 0, mw = 0, mh = 0;
    if (add_page(d, host, &hw, &hh)) { free(d->p); free(d); return NULL; }
    for (int i = 0; i < n; i++) add_page(d, ids[i], &mw, &mh);
    snprintf(d->title, sizeof d->title, "%s", d->p[0].t->title ? d->p[0].t->title : "");
    d->sheet = 2; d->cur = 1;
    int m = px_x(7);
    d->tab_x = sx + m; d->tab_y = sy + px_y(7); d->tab_h = 20;
    d->px = d->tab_x + 4; d->py = d->tab_y + d->tab_h + 4;
    d->pw = mw; d->ph = mh;
    d->w = hw; d->h = hh;
    d->hot_id = d->down_id = d->focus_id = -2;
    d->pop_id = -2;
    return d;
}
void mm_dlg_sheet_show(mm_dlg *d, int on) { d->sheet_hidden = !on; }
static ctl *find(const mm_dlg *d, int page, int id);
mm_dlg *mm_dlg_embedded(int host, const int *ids, int n, int place_id)
{
    mm_dlg *d = mm_dlg_hosted(host, ids, n, 0, 0);
    if (!d) return NULL;
    ctl *c = find(d, 0, place_id);
    d->notabs = 1; d->tab_h = 0;
    d->px = c ? c->x : 0; d->py = c ? c->y : 0;
    if (c) c->visible = 0;
    return d;
}
mm_dlg *mm_dlg_msgbox(const char *title, const char *text) { return mm_dlg_msgbox2(title, text, NULL, NULL); }
mm_dlg *mm_dlg_msgbox2(const char *title, const char *text, const char *b1, const char *b2)
{
    const char *l[2] = { b1 ? b1 : "OK", b2 };
    static const int ids[2] = { 1, 2 };
    return mm_dlg_msgboxn(title, text, l, ids, b2 ? 2 : 1);
}
static void warning_icon(mm_canvas *c)
{
    const double ax = 16, ay = 2.5, bx = 30.5, by = 29.5, cx = 1.5, cy = 29.5;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int fill = 0, edge = 0, ink = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    double px = x + (sx + 0.5) / 4, py = y + (sy + 0.5) / 4;
                    double d1 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
                    double d2 = (cx - bx) * (py - by) - (cy - by) * (px - bx);
                    double d3 = (ax - cx) * (py - cy) - (ay - cy) * (px - cx);
                    if (d1 < 0 || d2 < 0 || d3 < 0) continue;
                    double l1 = d1 / hypot(bx - ax, by - ay), l2 = d2 / hypot(cx - bx, cy - by), l3 = d3 / hypot(ax - cx, ay - cy);
                    double dm = l1 < l2 ? l1 : l2; if (l3 < dm) dm = l3;
                    int bar = fabs(px - 16) <= 1.9 - (py - 11) * 0.03 && py >= 11 && py <= 22.5;
                    int dot = hypot(px - 16, py - 25.6) <= 2.0;
                    if (bar || dot) ink++;
                    else if (dm < 1.3) edge++;
                    else fill++;
                }
            int cov = fill + edge + ink;
            if (!cov) { c->px[y * c->stride + x] = 0; continue; }
            double t = y / 31.0;
            double fr = 255, fg = 226 - 40 * t, fb = 80 - 70 * t;
            double r = (fill * fr + edge * 150 + ink * 0) / 16.0 + (16 - cov) * 240 / 16.0;
            double g = (fill * fg + edge * 106 + ink * 0) / 16.0 + (16 - cov) * 240 / 16.0;
            double b = (fill * fb + edge * 0 + ink * 0) / 16.0 + (16 - cov) * 240 / 16.0;
            c->px[y * c->stride + x] = 0xff000000u | ((uint32_t)(r + 0.5) << 16) | ((uint32_t)(g + 0.5) << 8) | (uint32_t)(b + 0.5);
        }
}
static ctl *find(const mm_dlg *d, int page, int id);
static mm_dlg *msgbox_build(const char *title, const char *text, int icon, const char *const *labels, const int *ids, int nb, const char *check, int check_on);
mm_dlg *mm_dlg_msgboxn(const char *title, const char *text, const char *const *labels, const int *ids, int nb)
{
    return msgbox_build(title, text, 0, labels, ids, nb, NULL, 0);
}
mm_dlg *mm_dlg_msgboxc(const char *title, const char *text, const char *const *labels, const int *ids, int nb, const char *check, int on)
{
    return msgbox_build(title, text, 0, labels, ids, nb, check, on);
}
mm_dlg *mm_dlg_msgboxi(const char *title, const char *text, int icon, const char *const *labels, const int *ids, int nb)
{
    return msgbox_build(title, text, icon, labels, ids, nb, NULL, 0);
}
static mm_dlg *msgbox_build(const char *title, const char *text, int icon, const char *const *labels, const int *ids, int nb, const char *check, int check_on)
{
    ttpl *t = calloc(1, sizeof *t);
    t->id = -1;
    t->title = strdup(title ? title : "");
    t->n = 1 + nb + (check ? 1 : 0);
    t->c = calloc((size_t)t->n, sizeof *t->c);
    int lines = 0, maxw = 0;
    const char *p = text;
    while (*p || lines == 0) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        char buf[1024];
        if (l >= sizeof buf) l = sizeof buf - 1;
        memcpy(buf, p, l); buf[l] = 0;
        int w = mm_text_width(dfont(), buf);
        int wraps = w / 330 + 1;
        lines += wraps;
        if (w > maxw) maxw = w > 330 ? 330 : w;
        if (!e) break;
        p = e + 1;
    }
    int bdu = 50;
    for (int i = 0; i < nb; i++) {
        char lb[128]; size_t k = 0;
        for (const char *q = labels[i] ? labels[i] : "OK"; *q && k + 1 < sizeof lb; q++) if (*q != '&') lb[k++] = *q;
        lb[k] = 0;
        int need = ((mm_text_width(dfont(), lb) + 16) * 4 + 5) / 6;
        if (need > bdu) bdu = need;
    }
    int minw = (bdu + 6) * nb * 6 / 4 + 24;
    int ipx = icon ? 32 + 12 + 6 : 0;
    int th = lines * 13 < (icon ? 32 : 0) ? 32 : lines * 13;
    int wpx = maxw + 32 + ipx < 150 ? 150 : maxw + 32 + ipx, hpx = 12 + th + 12 + 23 + 10 + (check ? 20 : 0);
    if (wpx < minw) wpx = minw;
    int wdu = (wpx * 4 + 5) / 6, hdu = (hpx * 8 + 12) / 13;
    int idu = (ipx * 4 + 5) / 6;
    t->w = wdu; t->h = hdu;
    snprintf(t->c[0].cls, sizeof t->c[0].cls, "Static");
    t->c[0].id = 0xffff; t->c[0].x = 8 + idu; t->c[0].w = wdu - 16 - idu; t->c[0].h = (lines * 13 * 8 + 12) / 13 + 1;
    t->c[0].y = icon && lines * 13 < 32 ? 8 + ((32 - lines * 13) / 2 * 8 + 6) / 13 : 8;
    t->c[0].style = 0x50020000; t->c[0].text = strdup(text);
    int x0 = (wdu - (nb * (bdu + 6) - 6)) / 2;
    for (int i = 0; i < nb; i++) {
        tctl *c = &t->c[1 + i];
        snprintf(c->cls, sizeof c->cls, "Button");
        c->id = ids[i]; c->w = bdu; c->h = 14; c->x = x0 + (bdu + 6) * i; c->y = hdu - 14 - 6;
        c->style = i == 0 ? 0x50010001 : 0x50010000;
        c->text = strdup(labels[i] ? labels[i] : "OK");
    }
    if (check) {
        tctl *c = &t->c[1 + nb];
        snprintf(c->cls, sizeof c->cls, "Button");
        c->id = MM_DLG_MSGBOX_CHECK; c->x = 8; c->y = hdu - 14 - 6 - 14; c->w = wdu - 16; c->h = 10;
        c->style = 0x50010003;
        c->text = strdup(check);
    }
    if (icon) {
        t->c = realloc(t->c, (size_t)(t->n + 1) * sizeof *t->c);
        tctl *ic = &t->c[t->n++];
        memset(ic, 0, sizeof *ic);
        snprintf(ic->cls, sizeof ic->cls, "Static");
        ic->id = 0xfffe; ic->x = 7; ic->y = 7; ic->w = 22; ic->h = 20;
        ic->style = 0x50000003;
        ic->text = strdup("");
    }
    mm_dlg *d = calloc(1, sizeof *d);
    d->p = calloc(1, sizeof *d->p);
    d->own = t;
    g_tpl_tmp = t;
    int mw = 0, mh = 0;
    add_page(d, -1, &mw, &mh);
    g_tpl_tmp = NULL;
    snprintf(d->title, sizeof d->title, "%s", t->title);
    d->pw = d->w = mw; d->ph = d->h = mh;
    d->hot_id = d->down_id = -2;
    d->focus_page = 0; d->focus_id = ids[0];
    d->pop_id = -2;
    if (check && check_on) mm_dlg_set_check(d, 0, MM_DLG_MSGBOX_CHECK, 1);
    if (icon) {
        ctl *k = find(d, 0, 0xfffe);
        if (k) {
            k->img = calloc(1, sizeof *k->img);
            if (k->img && !mm_canvas_init(k->img, 32, 32)) { warning_icon(k->img); k->natural = 1; }
            else { free(k->img); k->img = NULL; }
        }
    }
    return d;
}
void mm_dlg_free(mm_dlg *d)
{
    if (!d) return;
    if (d->own) {
        for (int i = 0; i < d->own->n; i++) free(d->own->c[i].text);
        free(d->own->c); free(d->own->title); free(d->own);
    }
    for (int i = 0; i < d->np; i++) {
        for (int k = 0; k < d->p[i].n; k++) {
            for (int j = 0; j < d->p[i].c[k].nitems; j++) free(d->p[i].c[k].items[j]);
            if (d->p[i].c[k].img) { mm_canvas_free(d->p[i].c[k].img); free(d->p[i].c[k].img); }
            if (d->p[i].c[k].own_t) { free(d->p[i].c[k].own_t->text); free(d->p[i].c[k].own_t); }
            free(d->p[i].c[k].items);
            free(d->p[i].c[k].iicon); free(d->p[i].c[k].ichk);
        }
        free(d->p[i].c);
    }
    free(d->p);
    free(d);
}
void mm_dlg_size(const mm_dlg *d, int *w, int *h) { *w = d->w; *h = d->h; }
const char *mm_dlg_title(const mm_dlg *d) { return d->title; }
int mm_dlg_page(const mm_dlg *d) { return d->cur; }
static ctl *find(const mm_dlg *d, int page, int id)
{
    if (page < 0 || page >= d->np) return NULL;
    for (int k = 0; k < d->p[page].n; k++) if (d->p[page].c[k].t->id == id) return &d->p[page].c[k];
    return NULL;
}
static void hline(mm_canvas *c, int x, int y, int w, uint32_t col) { if (w > 0) mm_fill(c, (mm_rect){ x, y, w, 1 }, col); }
static void vline(mm_canvas *c, int x, int y, int h, uint32_t col) { if (h > 0) mm_fill(c, (mm_rect){ x, y, 1, h }, col); }
static void edge(mm_canvas *c, mm_rect r, uint32_t otl, uint32_t obr, uint32_t itl, uint32_t ibr)
{
    hline(c, r.x, r.y, r.w - 1, otl); vline(c, r.x, r.y, r.h - 1, otl);
    hline(c, r.x, r.y + r.h - 1, r.w, obr); vline(c, r.x + r.w - 1, r.y, r.h, obr);
    hline(c, r.x + 1, r.y + 1, r.w - 3, itl); vline(c, r.x + 1, r.y + 1, r.h - 3, itl);
    hline(c, r.x + 1, r.y + r.h - 2, r.w - 2, ibr); vline(c, r.x + r.w - 2, r.y + 1, r.h - 2, ibr);
}
static void sunken(mm_canvas *c, mm_rect r) { edge(c, r, SHADOW, HILITE, DKSHAD, LIGHT); }
static void raised(mm_canvas *c, mm_rect r) { edge(c, r, HILITE, DKSHAD, LIGHT, SHADOW); }
static void text_lines(mm_canvas *c, const char *s, mm_rect r, int align, uint32_t col, int wrap)
{
    mm_font *f = dfont();
    int lh = 13, y = r.y;
    char line[512];
    while (*s && y < r.y + r.h) {
        size_t n = strcspn(s, "\n"), take;
        if (n > sizeof line - 1) n = sizeof line - 1;
        take = n;
        if (wrap) {
            size_t last_sp = 0;
            for (size_t k = 1; k <= n; k++) {
                memcpy(line, s, k); line[k] = 0;
                if (mm_text_width(f, line) > r.w) { take = last_sp ? last_sp : k - 1; break; }
                if (s[k] == ' ' || k == n) last_sp = k;
            }
            if (!take) take = n ? 1 : 0;
        }
        memcpy(line, s, take); line[take] = 0;
        mm_text_draw(c, f, line, (mm_rect){ r.x, y, r.w, lh }, align, col);
        s += take;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
        y += lh;
    }
}
static int wrap_lines(const char *s, int w, const char **starts, int max)
{
    mm_font *f = dfont();
    int n = 0;
    char line[1024];
    for (;;) {
        if (n < max) starts[n] = s;
        n++;
        size_t len = strcspn(s, "\n"), take = len;
        if (len > sizeof line - 1) len = take = sizeof line - 1;
        memcpy(line, s, len); line[len] = 0;
        if (mm_text_width(f, line) > w) {
            size_t sp = 0, k;
            for (k = 1; k <= len; k++) {
                memcpy(line, s, k); line[k] = 0;
                if (mm_text_width(f, line) > w) break;
                if (s[k] == ' ') sp = k + 1;
            }
            take = sp ? sp : k > 1 ? k - 1 : 1;
            s += take;
            continue;
        }
        s += take;
        if (*s == '\n') { s++; continue; }
        break;
    }
    return n;
}
static void draw_multiline(mm_canvas *c, ctl *k, mm_rect r, int focus)
{
    sunken(c, r);
    mm_rect in = { r.x + 2, r.y + 2, r.w - 4, r.h - 4 };
    mm_fill(c, in, k->enabled ? WINDOW : FACE);
    int sb = (k->t->style & 0x00200000) != 0, tw = in.w - (sb ? 17 : 0) - 4, lh = 13, vis = in.h / lh;
    static const char *st[4096];
    int n = wrap_lines(k->text, tw, st, 4096);
    if (n > 4096) n = 4096;
    if (k->etop > n - vis) k->etop = n - vis;
    if (k->etop < 0) k->etop = 0;
    for (int i = 0; i < vis && k->etop + i < n; i++) {
        const char *a = st[k->etop + i], *e = k->etop + i + 1 < n ? st[k->etop + i + 1] : a + strlen(a);
        char line[1024];
        size_t l = (size_t)(e - a);
        if (l > sizeof line - 1) l = sizeof line - 1;
        memcpy(line, a, l); line[l] = 0;
        if (l && line[l - 1] == '\n') line[l - 1] = 0;
        mm_text_draw(c, dfont(), line, (mm_rect){ in.x + 2, in.y + i * lh, tw, lh }, MM_ALIGN_LEFT, k->enabled ? TEXT : SHADOW);
        if (focus && k->etop + i == n - 1) vline(c, in.x + 2 + mm_text_width(dfont(), line), in.y + i * lh + 1, lh - 2, TEXT);
    }
    if (sb) {
        mm_rect bar = { in.x + in.w - 17, in.y, 17, in.h };
        mm_fill(c, bar, LIGHT);
        for (int b = 0; b < 2; b++) {
            mm_rect br = { bar.x, b ? bar.y + bar.h - 17 : bar.y, 17, 17 };
            mm_fill(c, br, FACE); raised(c, br);
            int cx = br.x + 8, cy = br.y + 8;
            for (int j = 0; j < 4; j++) hline(c, cx - j, b ? cy + 1 - j : cy - 2 + j, 2 * j + 1, n > vis ? TEXT : SHADOW);
        }
        if (n > vis) {
            int track = bar.h - 34, th = track * vis / n < 8 ? 8 : track * vis / n;
            int ty = bar.y + 17 + (track - th) * k->etop / (n - vis);
            mm_rect tb = { bar.x, ty, 17, th };
            mm_fill(c, tb, FACE); raised(c, tb);
        }
    }
}
typedef struct { int n, vis, track_y, track, th, ty; } ml_geom;
static int ml_geometry(ctl *k, ml_geom *g)
{
    int inw = k->w - 4, inh = k->h - 4;
    int tw = inw - 17 - 4, lh = 13;
    static const char *st[4096];
    g->vis = inh / lh;
    g->n = wrap_lines(k->text, tw, st, 4096);
    if (g->n > 4096) g->n = 4096;
    g->track_y = 2 + 17;
    g->track = inh - 34;
    if (g->n <= g->vis || g->vis <= 0) { g->th = g->track; g->ty = g->track_y; return 0; }
    g->th = g->track * g->vis / g->n < 8 ? 8 : g->track * g->vis / g->n;
    g->ty = g->track_y + (g->track - g->th) * k->etop / (g->n - g->vis);
    return 1;
}
static void draw_picture(mm_canvas *c, const mm_canvas *img, mm_rect r)
{
    if (img->w <= 0 || img->h <= 0) return;
    for (int y = 0; y < r.h; y++) {
        int sy = y * img->h / r.h, dy = r.y + y;
        if (dy < 0 || dy >= c->h) continue;
        for (int x = 0; x < r.w; x++) {
            int sx = x * img->w / r.w, dx = r.x + x;
            if (dx < 0 || dx >= c->w) continue;
            c->px[dy * c->stride + dx] = img->px[sy * img->stride + sx];
        }
    }
}
void mm_dlg_set_image(mm_dlg *d, int page, int id, const mm_canvas *img)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    if (c->img) { mm_canvas_free(c->img); free(c->img); c->img = NULL; }
    c->natural = 0;
    if (!img) return;
    c->img = calloc(1, sizeof *c->img);
    if (mm_canvas_init(c->img, img->w, img->h)) { free(c->img); c->img = NULL; return; }
    mm_blit(c->img, 0, 0, img, 0, 0, img->w, img->h);
}
static void pushbtn(mm_canvas *c, mm_rect r, const char *label, int pressed, int deflt, int enabled)
{
    mm_fill(c, r, FACE);
    mm_rect b = r;
    if (deflt) {
        hline(c, r.x, r.y, r.w, TEXT); hline(c, r.x, r.y + r.h - 1, r.w, TEXT);
        vline(c, r.x, r.y, r.h, TEXT); vline(c, r.x + r.w - 1, r.y, r.h, TEXT);
        b = (mm_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 };
    }
    if (pressed) {
        hline(c, b.x, b.y, b.w, SHADOW); hline(c, b.x, b.y + b.h - 1, b.w, SHADOW);
        vline(c, b.x, b.y, b.h, SHADOW); vline(c, b.x + b.w - 1, b.y, b.h, SHADOW);
    } else raised(c, b);
    mm_rect t = { r.x + pressed, r.y + pressed, r.w, r.h };
    if (enabled) mm_text_draw(c, dfont(), label, t, MM_ALIGN_CENTER, TEXT);
    else {
        mm_text_draw(c, dfont(), label, (mm_rect){ t.x + 1, t.y + 1, t.w, t.h }, MM_ALIGN_CENTER, HILITE);
        mm_text_draw(c, dfont(), label, t, MM_ALIGN_CENTER, SHADOW);
    }
}
static void checkbox(mm_canvas *c, int x, int y, int on, int radio, int enabled)
{
    if (!radio) {
        mm_rect b = { x, y, 13, 13 };
        sunken(c, b);
        mm_fill(c, (mm_rect){ x + 2, y + 2, 9, 9 }, enabled ? WINDOW : FACE);
        if (on) {
            static const unsigned char m[7] = { 0x40, 0x60, 0x71, 0x3b, 0x1f, 0x0e, 0x04 };
            for (int r = 0; r < 7; r++)
                for (int k = 0; k < 7; k++)
                    if (m[r] >> (6 - k) & 1) mm_fill(c, (mm_rect){ x + 3 + k, y + 3 + r, 1, 1 }, enabled ? TEXT : SHADOW);
        }
    } else {
        static const char *pat[12] = {
            "....SSSS....", "..SSDDDDSS..", ".SDDWWWWDDL.", ".SDWWWWWWLH.", "SDWWWWWWWWLH", "SDWWWWWWWWLH",
            "SDWWWWWWWWLH", "SDWWWWWWWWLH", ".SDWWWWWWLH.", ".SLLWWWWLLH.", "..HHLLLLHH..", "....HHHH...." };
        for (int r = 0; r < 12; r++)
            for (int k = 0; k < 12; k++) {
                char p = pat[r][k];
                uint32_t col = p == 'S' ? SHADOW : p == 'D' ? DKSHAD : p == 'W' ? (enabled ? WINDOW : FACE)
                             : p == 'L' ? LIGHT : p == 'H' ? HILITE : 0;
                if (p != '.') mm_fill(c, (mm_rect){ x + k, y + r, 1, 1 }, col);
            }
        if (on)
            for (int r = 0; r < 4; r++) {
                static const unsigned char dot[4] = { 0x6, 0xf, 0xf, 0x6 };
                for (int k = 0; k < 4; k++)
                    if (dot[r] >> (3 - k) & 1) mm_fill(c, (mm_rect){ x + 4 + k, y + 4 + r, 1, 1 }, enabled ? TEXT : SHADOW);
            }
    }
}
static void arrow_down(mm_canvas *c, int cx, int cy, uint32_t col)
{
    for (int r = 0; r < 4; r++) hline(c, cx - 3 + r, cy + r, 7 - 2 * r, col);
}
static const char *mon_names[12] = { "January", "February", "March", "April", "May", "June", "July",
                                     "August", "September", "October", "November", "December" };
static int mdays(int y, int m) { static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 29 : d[m - 1]; }
typedef struct { int kind; char s[32]; } dseg;
enum { DF_LIT, DF_HOUR, DF_MIN, DF_AMPM, DF_DAY, DF_MONTH, DF_YEAR };
static int dtp_segs(const ctl *k, dseg *out, int max)
{
    int n = 0;
    const char *f = k->dfmt;
    while (*f && n < max) {
        dseg *g = &out[n];
        g->kind = DF_LIT; g->s[0] = 0;
        if (*f == '\'') {
            const char *e = strchr(f + 1, '\'');
            size_t l = e ? (size_t)(e - f - 1) : strlen(f + 1);
            snprintf(g->s, sizeof g->s, "%.*s", (int)l, f + 1);
            f = e ? e + 1 : f + 1 + l;
            n++;
            continue;
        }
        char ch = *f; int rep = 0;
        while (f[rep] == ch) rep++;
        int h12 = k->dh % 12 == 0 ? 12 : k->dh % 12;
        switch (ch) {
        case 'h': g->kind = DF_HOUR; snprintf(g->s, sizeof g->s, rep >= 2 ? "%02d" : "%d", h12); break;
        case 'H': g->kind = DF_HOUR; snprintf(g->s, sizeof g->s, rep >= 2 ? "%02d" : "%d", k->dh); break;
        case 'm': g->kind = DF_MIN; snprintf(g->s, sizeof g->s, rep >= 2 ? "%02d" : "%d", k->dmi); break;
        case 't': g->kind = DF_AMPM; snprintf(g->s, sizeof g->s, "%s", rep >= 2 ? (k->dh < 12 ? "AM" : "PM") : (k->dh < 12 ? "A" : "P")); break;
        case 'd': g->kind = DF_DAY; snprintf(g->s, sizeof g->s, rep >= 2 ? "%02d" : "%d", k->dd); break;
        case 'M': g->kind = DF_MONTH;
            if (rep >= 4) snprintf(g->s, sizeof g->s, "%s", mon_names[k->dmo - 1]);
            else if (rep == 3) snprintf(g->s, sizeof g->s, "%.3s", mon_names[k->dmo - 1]);
            else snprintf(g->s, sizeof g->s, rep == 2 ? "%02d" : "%d", k->dmo);
            break;
        case 'y': g->kind = DF_YEAR; snprintf(g->s, sizeof g->s, rep >= 3 ? "%d" : "%02d", rep >= 3 ? k->dy : k->dy % 100); break;
        default: snprintf(g->s, sizeof g->s, "%.*s", rep, f); break;
        }
        f += rep;
        n++;
    }
    return n;
}
static void dtp_step(ctl *k, int field, int dir)
{
    switch (field) {
    case DF_HOUR: k->dh = (k->dh + dir + 24) % 24; break;
    case DF_MIN: k->dmi = (k->dmi + dir + 60) % 60; break;
    case DF_AMPM: k->dh = (k->dh + 12) % 24; break;
    case DF_DAY: k->dd = (k->dd - 1 + dir + mdays(k->dy, k->dmo)) % mdays(k->dy, k->dmo) + 1; break;
    case DF_MONTH: k->dmo = (k->dmo - 1 + dir + 12) % 12 + 1; if (k->dd > mdays(k->dy, k->dmo)) k->dd = mdays(k->dy, k->dmo); break;
    case DF_YEAR: k->dy += dir; if (k->dy < 1601) k->dy = 1601; if (k->dd > mdays(k->dy, k->dmo)) k->dd = mdays(k->dy, k->dmo); break;
    }
}
static int dtp_updown(const ctl *k) { return (k->t->style & 1) != 0; }
static void draw_dtp(mm_dlg *d, mm_canvas *c, int pi, ctl *k, mm_rect r, int focus)
{
    sunken(c, r);
    mm_fill(c, (mm_rect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, k->enabled ? WINDOW : FACE);
    int bw = 16;
    if (dtp_updown(k)) {
        int hh = (r.h - 4) / 2;
        for (int b = 0; b < 2; b++) {
            mm_rect br = { r.x + r.w - 2 - bw, r.y + 2 + b * hh, bw, b ? r.h - 4 - hh : hh };
            int pr = d->down_page == pi && d->down_id == k->t->id && d->down_in && d->scroll_dir == (b ? 1 : -1);
            mm_fill(c, br, FACE);
            if (pr) { hline(c, br.x, br.y, br.w, SHADOW); vline(c, br.x, br.y, br.h, SHADOW); }
            else raised(c, br);
            int cx = br.x + br.w / 2 + pr, cy = br.y + br.h / 2 + pr;
            for (int i = 0; i < 3; i++) {
                if (!b) hline(c, cx - i, cy - 1 + i, 2 * i + 1, k->enabled ? TEXT : SHADOW);
                else hline(c, cx - i, cy + 1 - i, 2 * i + 1, k->enabled ? TEXT : SHADOW);
            }
        }
    } else {
        mm_rect b = { r.x + r.w - 2 - bw, r.y + 2, bw, r.h - 4 };
        int pressed = d->pop_page == pi && d->pop_id == k->t->id;
        mm_fill(c, b, FACE);
        if (pressed) { hline(c, b.x, b.y, b.w, SHADOW); vline(c, b.x, b.y, b.h, SHADOW); }
        else raised(c, b);
        arrow_down(c, b.x + b.w / 2 + pressed, b.y + b.h / 2 - 1 + pressed, k->enabled ? TEXT : SHADOW);
    }
    dseg g[16];
    int n = dtp_segs(k, g, 16), x = r.x + 4;
    for (int i = 0; i < n; i++) {
        int w = mm_text_width(dfont(), g[i].s);
        int sel = focus && g[i].kind == k->dfield && g[i].kind != DF_LIT;
        if (sel) mm_fill(c, (mm_rect){ x, r.y + 3, w, r.h - 6 }, SELBG);
        mm_text_draw(c, dfont(), g[i].s, (mm_rect){ x, r.y + 2, w + 2, r.h - 4 }, MM_ALIGN_LEFT,
                     sel ? HILITE : k->enabled ? TEXT : SHADOW);
        x += w;
    }
}
static int dtp_field_at(const ctl *k, int x)
{
    dseg g[16];
    int n = dtp_segs(k, g, 16), px = 4, last = DF_LIT;
    for (int i = 0; i < n; i++) {
        int w = mm_text_width(dfont(), g[i].s);
        if (g[i].kind != DF_LIT) last = g[i].kind;
        if (x < px + w) return g[i].kind != DF_LIT ? g[i].kind : last;
        px += w;
    }
    return last;
}
static int dtp_first_field(const ctl *k)
{
    dseg g[16];
    int n = dtp_segs(k, g, 16);
    for (int i = 0; i < n; i++) if (g[i].kind != DF_LIT) return g[i].kind;
    return DF_LIT;
}
static void dtp_move_field(ctl *k, int dir)
{
    dseg g[16];
    int n = dtp_segs(k, g, 16), cur = -1, f[16], nf = 0;
    for (int i = 0; i < n; i++) if (g[i].kind != DF_LIT) { if (g[i].kind == k->dfield) cur = nf; f[nf++] = g[i].kind; }
    if (!nf) return;
    cur = cur < 0 ? 0 : cur + dir;
    if (cur < 0) cur = 0;
    if (cur >= nf) cur = nf - 1;
    k->dfield = f[cur];
}
void mm_dlg_dtp_set(mm_dlg *d, int page, int id, const char *fmt, int y, int mo, int day, int h, int mi)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    if (fmt) snprintf(c->dfmt, sizeof c->dfmt, "%s", fmt);
    c->dy = y; c->dmo = mo < 1 ? 1 : mo > 12 ? 12 : mo; c->dd = day < 1 ? 1 : day;
    if (c->dd > mdays(c->dy, c->dmo)) c->dd = mdays(c->dy, c->dmo);
    c->dh = h; c->dmi = mi;
    if (!c->dfield) c->dfield = dtp_first_field(c);
}
void mm_dlg_dtp_get(const mm_dlg *d, int page, int id, int *y, int *mo, int *day, int *h, int *mi)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    if (y) *y = c->dy;
    if (mo) *mo = c->dmo;
    if (day) *day = c->dd;
    if (h) *h = c->dh;
    if (mi) *mi = c->dmi;
}
#define CAL_W 168
#define CAL_H 150
static void cal_today(int *y, int *m, int *d)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    *y = tm.tm_year + 1900; *m = tm.tm_mon + 1; *d = tm.tm_mday;
}
static int wday_of(int y, int m, int d)
{
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}
static void cal_render(ctl *k, mm_canvas *c)
{
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, WINDOW);
    hline(c, 0, 0, c->w, TEXT); hline(c, 0, c->h - 1, c->w, TEXT);
    vline(c, 0, 0, c->h, TEXT); vline(c, c->w - 1, 0, c->h, TEXT);
    mm_fill(c, (mm_rect){ 1, 1, c->w - 2, 20 }, FACE);
    for (int b = 0; b < 2; b++) {
        mm_rect br = { b ? c->w - 23 : 5, 3, 18, 16 };
        mm_fill(c, br, FACE);
        raised(c, br);
        int cx = br.x + 9, cy = br.y + 8;
        for (int i = 0; i < 4; i++) vline(c, b ? cx + 1 - i : cx - 2 + i, cy - i, 2 * i + 1, TEXT);
    }
    char t[48];
    snprintf(t, sizeof t, "%s %d", mon_names[k->cal_mo - 1], k->cal_y);
    mm_text_draw(c, mm_font_get("MS Sans Serif,8,FW_BOLD"), t, (mm_rect){ 0, 4, c->w, 14 }, MM_ALIGN_CENTER, TEXT);
    static const char *wd = "SMTWTFS";
    int cw = (c->w - 12) / 7, x0 = 6, y0 = 24;
    for (int i = 0; i < 7; i++) { char s[2] = { wd[i], 0 }; mm_text_draw(c, dfont(), s, (mm_rect){ x0 + i * cw, y0, cw, 13 }, MM_ALIGN_CENTER, SELBG); }
    hline(c, x0, y0 + 14, 7 * cw, SHADOW);
    int first = wday_of(k->cal_y, k->cal_mo, 1), n = mdays(k->cal_y, k->cal_mo);
    int pm = k->cal_mo == 1 ? 12 : k->cal_mo - 1, py = k->cal_mo == 1 ? k->cal_y - 1 : k->cal_y;
    int ty, tm, td;
    cal_today(&ty, &tm, &td);
    for (int cell = 0; cell < 42; cell++) {
        int day = cell - first + 1, other = 0;
        if (day < 1) { day += mdays(py, pm); other = 1; }
        else if (day > n) { day -= n; other = 1; }
        mm_rect r = { x0 + (cell % 7) * cw, y0 + 16 + (cell / 7) * 13, cw, 13 };
        char s[4];
        snprintf(s, sizeof s, "%d", day);
        int sel = !other && day == k->dd && k->cal_mo == k->dmo && k->cal_y == k->dy;
        if (sel) mm_fill(c, r, SELBG);
        mm_text_draw(c, dfont(), s, r, MM_ALIGN_CENTER, sel ? HILITE : other ? SHADOW : TEXT);
        if (!other && day == td && k->cal_mo == tm && k->cal_y == ty) {
            uint32_t red = 0xff800000u;
            hline(c, r.x, r.y, r.w, red); hline(c, r.x, r.y + r.h - 1, r.w, red);
            vline(c, r.x, r.y, r.h, red); vline(c, r.x + r.w - 1, r.y, r.h, red);
        }
    }
    snprintf(t, sizeof t, "Today: %d/%d/%d", tm, td, ty);
    mm_text_draw(c, mm_font_get("MS Sans Serif,8,FW_BOLD"), t, (mm_rect){ 0, c->h - 16, c->w, 14 }, MM_ALIGN_CENTER, TEXT);
}
static int cal_pointer(mm_dlg *d, ctl *k, int kind, int x, int y, int w, int h)
{
    if (kind != MM_PTR_DOWN) return MM_DLGR_NONE;
    if (y >= 3 && y < 19 && (x < 23 || x >= w - 23)) {
        int dir = x < 23 ? -1 : 1;
        k->cal_mo += dir;
        if (k->cal_mo < 1) { k->cal_mo = 12; k->cal_y--; }
        if (k->cal_mo > 12) { k->cal_mo = 1; k->cal_y++; }
        return MM_DLGR_REDRAW;
    }
    int cw = (w - 12) / 7, x0 = 6, y0 = 24 + 16;
    if (y >= h - 16) {
        cal_today(&k->dy, &k->dmo, &k->dd);
    } else {
        if (x < x0 || x >= x0 + 7 * cw || y < y0 || y >= y0 + 6 * 13) return MM_DLGR_NONE;
        int cell = (y - y0) / 13 * 7 + (x - x0) / cw;
        int first = wday_of(k->cal_y, k->cal_mo, 1), n = mdays(k->cal_y, k->cal_mo), day = cell - first + 1;
        int m = k->cal_mo, yy = k->cal_y;
        if (day < 1) { m--; if (m < 1) { m = 12; yy--; } day += mdays(yy, m); }
        else if (day > n) { day -= n; m++; if (m > 12) { m = 1; yy++; } }
        k->dy = yy; k->dmo = m; k->dd = day;
    }
    d->pop_id = -2;
    d->dirty = 1; d->cmd_page = d->pop_page; d->cmd_id = k->t->id;
    return MM_DLGR_REDRAW | MM_DLGR_POPUP_CLOSE | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
}
static void draw_ctl(mm_dlg *d, mm_canvas *c, int pi, ctl *k, int ox, int oy)
{
    mm_rect r = { ox + k->x, oy + k->y, k->w, k->h };
    if ((k->t->exstyle & 0x200) && !k->in_edge && k->w > 4 && k->h > 4) {
        sunken(c, r);
        k->x += 2; k->y += 2; k->w -= 4; k->h -= 4; k->in_edge = 1;
        draw_ctl(d, c, pi, k, ox, oy);
        k->x -= 2; k->y -= 2; k->w += 4; k->h += 4; k->in_edge = 0;
        return;
    }
    uint32_t tc = k->enabled ? TEXT : SHADOW;
    int focus = d->focus_page == pi && d->focus_id == k->t->id;
    switch (k->kind) {
    case K_GROUP: {
        int ty = r.y + 6;
        hline(c, r.x, ty, r.w - 1, SHADOW); vline(c, r.x, ty, r.h - 6 - 1, SHADOW);
        hline(c, r.x, r.y + r.h - 2, r.w - 1, SHADOW); vline(c, r.x + r.w - 2, ty, r.h - 6 - 1, SHADOW);
        hline(c, r.x + 1, ty + 1, r.w - 3, HILITE); vline(c, r.x + 1, ty + 1, r.h - 6 - 3, HILITE);
        hline(c, r.x, r.y + r.h - 1, r.w, HILITE); vline(c, r.x + r.w - 1, ty, r.h - 6, HILITE);
        if (k->text[0]) {
            int tw = mm_text_width(dfont(), k->text);
            mm_fill(c, (mm_rect){ r.x + 8 - 1, r.y, tw + 2, 13 }, FACE);
            mm_text_draw(c, dfont(), k->text, (mm_rect){ r.x + 8, r.y, tw + 1, 13 }, MM_ALIGN_LEFT, tc);
        }
        break;
    }
    case K_PUSH:
        pushbtn(c, r, k->text, d->down_page == pi && d->down_id == k->t->id && d->down_in, k->deflt, k->enabled);
        break;
    case K_CHECK: case K_RADIO: {
        if ((k->t->style & 0x1000) && k->img) {
            mm_fill(c, r, FACE);
            int o = k->check ? 1 : 0, iw = r.w - 4, ih = r.h - 4;
            int sx = (k->img->w - iw) / 2 - o, sy = (k->img->h - ih) / 2 - o, dx = r.x + 2, dy = r.y + 2, bw = iw, bh = ih;
            if (sx < 0) { dx -= sx; bw += sx; sx = 0; }
            if (sy < 0) { dy -= sy; bh += sy; sy = 0; }
            if (bw > k->img->w - sx) bw = k->img->w - sx;
            if (bh > k->img->h - sy) bh = k->img->h - sy;
            if (bw > 0 && bh > 0) mm_blit(c, dx, dy, k->img, sx, sy, bw, bh);
            if (k->check) sunken(c, r);
            else raised(c, r);
            break;
        }
        int bx = r.x, by = r.y + (r.h - 13) / 2;
        checkbox(c, bx, by, k->check, k->kind == K_RADIO, k->enabled);
        text_lines(c, k->text, (mm_rect){ r.x + 16 + (k->kind == K_RADIO ? 0 : 0), r.y + (r.h - 13) / 2, r.w - 16, r.h }, MM_ALIGN_LEFT, tc, 0);
        if (focus) {
            int tw = mm_text_width(dfont(), k->text);
            for (int i = 0; i < tw + 2; i += 2) {
                mm_fill(c, (mm_rect){ r.x + 15 + i, by - 1, 1, 1 }, TEXT);
                mm_fill(c, (mm_rect){ r.x + 15 + i, by + 13, 1, 1 }, TEXT);
            }
        }
        break;
    }
    case K_STATIC: {
        if (k->img && k->natural) { mm_draw_masked(c, r.x, r.y, k->img, NULL); break; }
        if (k->img) { draw_picture(c, k->img, r); break; }
        unsigned ss = k->t->style & 0x1f;
        if (ss == 7) {
            hline(c, r.x, r.y, r.w, TEXT); hline(c, r.x, r.y + r.h - 1, r.w, TEXT);
            vline(c, r.x, r.y, r.h, TEXT); vline(c, r.x + r.w - 1, r.y, r.h, TEXT);
            break;
        }
        if (ss == 8 || ss == 0xe) break;
        int align = ss == 1 ? MM_ALIGN_CENTER : ss == 2 ? MM_ALIGN_RIGHT : MM_ALIGN_LEFT;
        int wrap = ss <= 2 && !(k->t->style & 0x0c);
        text_lines(c, k->text, r, align, tc, wrap);
        break;
    }
    case K_EDIT:
        if (k->t->style & 4) { draw_multiline(c, k, r, focus); break; }
        sunken(c, r);
        mm_fill(c, (mm_rect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, k->enabled ? WINDOW : FACE);
        {
            const char *shown = k->text;
            char mask[256];
            if (k->t->style & 0x20) {
                size_t m = 0;
                for (const unsigned char *q = (const unsigned char *)k->text; *q && m + 1 < sizeof mask; q++)
                    if ((*q & 0xc0) != 0x80) mask[m++] = '*';
                mask[m] = 0;
                shown = mask;
            }
            size_t cp = caret(k), sp = cp;
            if (shown != k->text) { size_t ch = 0; for (size_t q = 0; q < cp; q++) ch += (k->text[q] & 0xc0) != 0x80; sp = ch; }
            mm_rect tr = { r.x + 4, r.y + 2, r.w - 6, r.h - 4 };
            int cx = edit_scroll(k, shown, sp, tr.w - 1);
            mm_text_draw_scrolled(c, dfont(), shown, tr, k->escr, tc);
            if (focus) vline(c, tr.x + cx - k->escr, r.y + 4, r.h - 8, TEXT);
        }
        break;
    case K_PROGRESS: {
        sunken(c, r);
        mm_fill(c, (mm_rect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, FACE);
        int ih = r.h - 6, bw = ih * 2 / 3 > 2 ? ih * 2 / 3 : 3, full = (r.w - 6) * k->prog / 1000;
        uint32_t bar = k->pcolor ? k->pcolor : SELBG;
        if (k->t->style & 1) mm_fill(c, (mm_rect){ r.x + 3, r.y + 3, full, ih }, bar);
        else for (int x = 0; x + 1 < full; x += bw + 2) {
            int w = full - x < bw ? full - x : bw;
            mm_fill(c, (mm_rect){ r.x + 3 + x, r.y + 3, w, ih }, bar);
        }
        if (k->text[0])
            mm_text_draw(c, mm_font_get("MS Sans Serif,8,FW_BOLD"), k->text, (mm_rect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, MM_ALIGN_CENTER, TEXT);
        break;
    }
    case K_TREE: case K_LIST: {
        sunken(c, r);
        mm_rect in = { r.x + 2, r.y + 2, r.w - 4, r.h - 4 };
        mm_fill(c, in, WINDOW);
        if (k->kind == K_LIST && k->ncols && !k->grid) {
            int hx = in.x;
            for (int ci = 0; ci < k->ncols; ci++) {
                int w = ci + 1 < k->ncols ? k->colw[ci] : in.x + in.w - hx;
                mm_rect h = { hx, in.y, w, HDR_H };
                mm_fill(c, h, FACE); raised(c, h);
                mm_text_draw(c, dfont(), k->coltitle[ci], (mm_rect){ h.x + 5, h.y, h.w - 8, h.h }, MM_ALIGN_LEFT, TEXT);
                hx += w;
            }
            in.y += HDR_H; in.h -= HDR_H;
        }
        int n = k->kind == K_TREE ? k->nnodes : k->nitems;
        int rh = row_h(k);
        int vis = in.h / rh;
        int sb = n > vis;
        if (k->top > n - vis) k->top = n - vis;
        if (k->top < 0) k->top = 0;
        int tw = in.w - (sb ? 17 : 0);
        mm_canvas cl;
        if (tw > 0 && !mm_canvas_init(&cl, tw, in.h)) {
            mm_fill(&cl, (mm_rect){ 0, 0, tw, in.h }, WINDOW);
            for (int i = k->top, row = 0; i < n && row <= vis; i++, row++) {
                int y = row * rh;
                int sel = k->lsel && k->lsel[i];
                if (k->kind == K_LIST) {
                    int tx = 2;
                    if (k->istrip) {
                        int ic = k->iicon ? k->iicon[i] : 255;
                        if (ic != 255 && (ic + 1) * k->isz <= k->istrip->w)
                            for (int yy = 0; yy < k->isz && yy < k->istrip->h; yy++)
                                for (int xx = 0; xx < k->isz; xx++) {
                                    uint32_t p = k->istrip->px[yy * k->istrip->stride + ic * k->isz + xx];
                                    if ((p & 0xffffff) == 0xffffff) continue;
                                    int dx = 2 + xx, dy = y + yy;
                                    if (dx < tw && dy < in.h) cl.px[dy * cl.stride + dx] = p | 0xff000000u;
                                }
                        tx = 2 + k->isz + 2;
                        if (sel) mm_fill(&cl, (mm_rect){ tx - 1, y, mm_text_width(lfont(k), k->items[i]) + 3, rh }, d->focus_id == k->t->id ? SELBG : FACE);
                    } else if (sel) mm_fill(&cl, (mm_rect){ 0, y, tw, rh }, d->focus_id == k->t->id ? SELBG : FACE);
                    if (k->ncols) {
                        uint32_t fg = sel && d->focus_id == k->t->id ? HILITE : TEXT;
                        int cx = 0, ci = 0;
                        if (k->checks) {
                            mm_rect b = { cx + (k->colw[0] - 13) / 2, y + (rh - 13) / 2, 13, 13 };
                            mm_fill(&cl, b, WINDOW);
                            hline(&cl, b.x, b.y, 13, TEXT); hline(&cl, b.x, b.y + 12, 13, TEXT);
                            vline(&cl, b.x, b.y, 13, TEXT); vline(&cl, b.x + 12, b.y, 13, TEXT);
                            if (k->ichk && k->ichk[i])
                                for (int q = 3; q < 10; q++) {
                                    mm_fill(&cl, (mm_rect){ b.x + q, b.y + q, 2, 1 }, TEXT);
                                    mm_fill(&cl, (mm_rect){ b.x + 12 - q - 1, b.y + q, 2, 1 }, TEXT);
                                }
                            cx += k->colw[0]; ci = 1;
                        }
                        const char *cell = k->items[i];
                        for (; ci < k->ncols && cell; ci++) {
                            const char *tab = strchr(cell, '\t');
                            char t[512];
                            snprintf(t, sizeof t, "%.*s", tab ? (int)(tab - cell) : (int)strlen(cell), cell);
                            int w = ci + 1 < k->ncols ? k->colw[ci] : tw - cx;
                            mm_text_draw(&cl, lfont(k), t, (mm_rect){ cx + 4, y, w - 6, rh }, MM_ALIGN_LEFT, fg);
                            cx += w;
                            cell = tab ? tab + 1 : NULL;
                        }
                        if (k->grid && k->checks)
                            mm_fill(&cl, (mm_rect){ k->colw[0] - 1, y, 1, rh }, SHADOW);
                    } else
                    mm_text_draw(&cl, lfont(k), k->items[i], (mm_rect){ tx, y, tw - tx - 2, rh }, MM_ALIGN_LEFT,
                                 sel && d->focus_id == k->t->id ? HILITE : TEXT);
                    if (d->focus_id == k->t->id && i == k->lcur)
                        for (int x = 0; x < tw; x += 2) { mm_fill(&cl, (mm_rect){ x, y, 1, 1 }, TEXT); mm_fill(&cl, (mm_rect){ x, y + rh - 1, 1, 1 }, TEXT); }
                    continue;
                }
                struct tnode *nd = &k->nodes[i];
                int x = 4 + nd->depth * 19;
                for (int xx = x + 4; xx < x + 14; xx += 2) mm_fill(&cl, (mm_rect){ xx, y + 8, 1, 1 }, SHADOW);
                for (int yy = (i == 0 ? 8 : 0); yy < 16; yy += 2) {
                    int more = 0;
                    for (int j = i + 1; j < k->nnodes; j++) { if (k->nodes[j].depth < nd->depth) break; if (k->nodes[j].depth == nd->depth) { more = 1; break; } }
                    if (yy <= 8 || more) mm_fill(&cl, (mm_rect){ x + 4, y + yy, 1, 1 }, SHADOW);
                }
                if (nd->has_children) {
                    mm_rect b = { x, y + 4, 9, 9 };
                    mm_fill(&cl, b, WINDOW);
                    hline(&cl, b.x, b.y, 9, SHADOW); hline(&cl, b.x, b.y + 8, 9, SHADOW);
                    vline(&cl, b.x, b.y, 9, SHADOW); vline(&cl, b.x + 8, b.y, 9, SHADOW);
                    hline(&cl, b.x + 2, b.y + 4, 5, TEXT);
                    if (!nd->expanded) vline(&cl, b.x + 4, b.y + 2, 5, TEXT);
                }
                int lw = mm_text_width(dfont(), nd->label);
                mm_rect lr = { x + 16, y + 1, lw + 4, 14 };
                if (sel) mm_fill(&cl, lr, d->focus_id == k->t->id ? SELBG : FACE);
                mm_text_draw(&cl, dfont(), nd->label, (mm_rect){ lr.x + 2, y + 1, lw + 2, 14 }, MM_ALIGN_LEFT,
                             sel && d->focus_id == k->t->id ? HILITE : TEXT);
            }
            mm_blit(c, in.x, in.y, &cl, 0, 0, tw, in.h);
            mm_canvas_free(&cl);
        }
        if (sb) {
            mm_rect s = { in.x + in.w - 17, in.y, 17, in.h };
            mm_fill(c, s, 0xfff4f4f4u);
            mm_rect up = { s.x, s.y, 17, 17 }, dn = { s.x, s.y + s.h - 17, 17, 17 };
            mm_fill(c, up, FACE); mm_fill(c, dn, FACE); raised(c, up); raised(c, dn);
            for (int i = 0; i < 4; i++) {
                hline(c, up.x + 8 - i, up.y + 6 + i, 2 * i + 1, TEXT);
                hline(c, dn.x + 8 - i, dn.y + 10 - i, 2 * i + 1, TEXT);
            }
            int track = s.h - 34;
            if (track > 8) {
                int th = track * vis / n; if (th < 8) th = 8;
                int ty = s.y + 17 + (track - th) * k->top / (n - vis > 0 ? n - vis : 1);
                mm_rect t2 = { s.x, ty, 17, th };
                mm_fill(c, t2, FACE); raised(c, t2);
            }
        }
        break;
    }
    case K_DTP: draw_dtp(d, c, pi, k, r, focus); break;
    case K_COMBO: {
        sunken(c, r);
        mm_fill(c, (mm_rect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, k->enabled ? WINDOW : FACE);
        int bw = 16;
        mm_rect b = { r.x + r.w - 2 - bw, r.y + 2, bw, r.h - 4 };
        int pressed = d->pop_page == pi && d->pop_id == k->t->id;
        mm_fill(c, b, FACE);
        if (pressed) { hline(c, b.x, b.y, b.w, SHADOW); vline(c, b.x, b.y, b.h, SHADOW); }
        else raised(c, b);
        arrow_down(c, b.x + b.w / 2 + pressed, b.y + b.h / 2 - 1 + pressed, k->enabled ? TEXT : SHADOW);
        const char *s = k->sel >= 0 && k->sel < k->nitems ? k->items[k->sel] : (k->t->style & 3) == 2 ? k->text : "";
        mm_rect tr = { r.x + 3, r.y + 3, r.w - bw - 7, r.h - 6 };
        if ((k->t->style & 3) == 2 && focus) {
            if (k->sel >= 0 && k->sel < k->nitems && strcmp(k->text, s)) { snprintf(k->text, sizeof k->text, "%s", s); k->cpos = 0; }
            mm_rect er = { tr.x + 1, tr.y, tr.w - 1, tr.h };
            size_t cp = caret(k);
            int cx = edit_scroll(k, k->text, cp, er.w - 1);
            mm_text_draw_scrolled(c, dfont(), k->text, er, k->escr, tc);
            vline(c, er.x + cx - k->escr, tr.y + 1, tr.h - 2, TEXT);
        } else if (focus) { mm_fill(c, tr, SELBG); mm_text_draw(c, dfont(), s, (mm_rect){ tr.x + 1, tr.y, tr.w - 1, tr.h }, MM_ALIGN_LEFT, HILITE); }
        else { k->escr = 0; mm_text_draw(c, dfont(), s, (mm_rect){ tr.x + 1, tr.y, tr.w - 1, tr.h }, MM_ALIGN_LEFT, tc); }
        break;
    }
    case K_SCROLL: {
        int hh = r.h / 2;
        for (int b = 0; b < 2; b++) {
            mm_rect br = { r.x, r.y + b * hh, r.w, b ? r.h - hh : hh };
            int pr = d->down_page == pi && d->down_id == k->t->id && d->down_in && d->scroll_dir == (b ? 1 : -1);
            mm_fill(c, br, FACE);
            if (pr) { hline(c, br.x, br.y, br.w, SHADOW); vline(c, br.x, br.y, br.h, SHADOW); }
            else raised(c, br);
            int cx = br.x + br.w / 2 + pr, cy = br.y + br.h / 2 + pr;
            for (int i = 0; i < 3 && i < br.w / 2; i++)
                hline(c, cx - i, b ? cy - 1 + i : cy + 1 - i, 2 * i + 1, k->enabled ? TEXT : SHADOW);
        }
        break;
    }
    case K_SPIN: {
        for (int b = 0; b < 2; b++) {
            mm_rect br = { r.x, r.y + (b ? r.h / 2 : 0), r.w, b ? r.h - r.h / 2 : r.h / 2 };
            mm_fill(c, br, FACE);
            raised(c, br);
            int cx = br.x + br.w / 2, cy = br.y + br.h / 2;
            for (int i = 0; i < 3 && i < br.w / 2; i++)
                hline(c, cx - i, b ? cy - 1 + i : cy + 1 - i, 2 * i + 1, k->enabled ? TEXT : SHADOW);
        }
        break;
    }
    case K_TRACK: {
        int cy = r.y + r.h / 2 - 2;
        sunken(c, (mm_rect){ r.x + 4, cy, r.w - 8, 4 });
        int span = r.w - 8 - 10, rng = k->tmax - k->tmin;
        int tx = r.x + 4 + (rng > 0 ? (k->tpos - k->tmin) * span / rng : 0);
        mm_rect th = { tx, r.y, 10, r.h };
        mm_fill(c, th, FACE);
        raised(c, th);
        break;
    }
    default: break;
    }
}
static int under(const ctl *k)
{
    return (k->visible && k->kind == K_GROUP) || (k->kind == K_STATIC && k->img && !k->natural);
}
static int g_grid_pt;
void mm_dlg_set_grid_pt(int pt) { g_grid_pt = pt; }
static mm_font *lfont(const ctl *k)
{
    char f[48];
    int pt = k->grid ? g_grid_pt : 0;
    if (!pt) return dfont();
    snprintf(f, sizeof f, "MS Sans Serif,%d,FW_NORMAL", pt);
    return mm_font_get(f);
}
static int row_h(const ctl *k)
{
    if (k->grid && g_grid_pt) { int a = 0, d = 0; mm_text_metrics(lfont(k), &a, &d); if (a + d > 0) return a + d + 1; }
    return k->kind == K_TREE ? 16 : k->istrip ? k->isz + 1 : k->ncols ? 16 : 13;
}
void mm_dlg_render(mm_dlg *d, mm_canvas *c)
{
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, FACE);
    if (!d->sheet) {
        page *pg = &d->p[0];
        for (int k = 0; k < pg->n; k++) if (under(&pg->c[k])) draw_ctl(d, c, 0, &pg->c[k], 0, 0);
        for (int k = 0; k < pg->n; k++) if ((pg->c[k].visible || pg->c[k].img) && !under(&pg->c[k])) draw_ctl(d, c, 0, &pg->c[k], 0, 0);
        return;
    }
    if (d->sheet == 2) {
        page *hp = &d->p[0];
        for (int k = 0; k < hp->n; k++) if (under(&hp->c[k])) draw_ctl(d, c, 0, &hp->c[k], 0, 0);
        for (int k = 0; k < hp->n; k++) if ((hp->c[k].visible || hp->c[k].img) && !under(&hp->c[k])) draw_ctl(d, c, 0, &hp->c[k], 0, 0);
        if (d->sheet_hidden) return;
    }
    if (d->notabs) goto page_ctls;
    int m = px_x(7);
    mm_rect body = { d->tab_x, d->tab_y + d->tab_h, d->sheet == 2 ? d->pw + 8 : d->w - 2 * m, d->ph + 8 };
    raised(c, body);
    int x = d->tab_x;
    for (int i = d->sheet == 2 ? 1 : 0; i < d->np; i++) {
        char t[128];
        strip_amp(t, sizeof t, d->p[i].t->title);
        int tw = mm_text_width(dfont(), t) + 12, sel = i == d->cur;
        mm_rect tb = { x - (sel ? 2 : 0), d->tab_y + (sel ? 0 : 2), tw + (sel ? 4 : 0), d->tab_h - (sel ? 0 : 2) + (sel ? 1 : 0) };
        mm_fill(c, tb, FACE);
        hline(c, tb.x + 2, tb.y, tb.w - 4, HILITE);
        vline(c, tb.x, tb.y + 2, tb.h - 2, HILITE); mm_fill(c, (mm_rect){ tb.x + 1, tb.y + 1, 1, 1 }, HILITE);
        vline(c, tb.x + tb.w - 2, tb.y + 1, tb.h - 1, SHADOW);
        vline(c, tb.x + tb.w - 1, tb.y + 2, tb.h - 2, DKSHAD); mm_fill(c, (mm_rect){ tb.x + tb.w - 2, tb.y + 1, 1, 1 }, DKSHAD);
        if (sel) hline(c, tb.x + 1, body.y, tb.w - 3, FACE);
        mm_text_draw(c, dfont(), t, (mm_rect){ tb.x, tb.y + 1, tb.w, tb.h - 2 }, MM_ALIGN_CENTER, TEXT);
        x += tw;
    }
page_ctls:;
    page *pg = &d->p[d->cur];
    for (int k = 0; k < pg->n; k++) if (under(&pg->c[k])) draw_ctl(d, c, d->cur, &pg->c[k], d->px, d->py);
    for (int k = 0; k < pg->n; k++) if ((pg->c[k].visible || pg->c[k].img) && !under(&pg->c[k])) draw_ctl(d, c, d->cur, &pg->c[k], d->px, d->py);
    if (d->sheet == 2) return;
    static const char *bl[3] = { "OK", "Cancel", "Help" };
    for (int b = 0; b < 3; b++) {
        mm_rect r = { d->btn_x[b], d->btn_y, d->btn_w, d->btn_h };
        int en = 1;
        pushbtn(c, r, bl[b], d->down_page == -1 && d->down_id == b && d->down_in, b == 0, en);
    }
}
static ctl *hit_page(mm_dlg *d, int pi, int x, int y)
{
    page *pg = &d->p[pi];
    for (int k = pg->n - 1; k >= 0; k--) {
        ctl *c = &pg->c[k];
        if (c->kind == K_STATIC && c->clickable && (c->visible || c->img)) {
            int cx = pox(d, pi) + c->x, cy = poy(d, pi) + c->y;
            if (x >= cx && y >= cy && x < cx + c->w && y < cy + c->h) return c;
            continue;
        }
        if (!c->visible || c->kind == K_GROUP || c->kind == K_STATIC || c->kind == K_OTHER || c->kind == K_PROGRESS) continue;
        int cx = pox(d, pi) + c->x, cy = poy(d, pi) + c->y;
        if (x >= cx && y >= cy && x < cx + c->w && y < cy + c->h) return c;
    }
    return NULL;
}
static ctl *hit_ctl(mm_dlg *d, int x, int y)
{
    if (d->sheet == 2) {
        ctl *c = d->sheet_hidden ? NULL : hit_page(d, d->cur, x, y);
        return c ? c : hit_page(d, 0, x, y);
    }
    return hit_page(d, d->cur, x, y);
}
static int page_of(const mm_dlg *d, const ctl *c)
{
    for (int i = 0; i < d->np; i++) if (c >= d->p[i].c && c < d->p[i].c + d->p[i].n) return i;
    return d->cur;
}
static int hit_btn(mm_dlg *d, int x, int y)
{
    if (d->sheet != 1) return -1;
    for (int b = 0; b < 3; b++)
        if (x >= d->btn_x[b] && y >= d->btn_y && x < d->btn_x[b] + d->btn_w && y < d->btn_y + d->btn_h) return b;
    return -1;
}
static int hit_tab(mm_dlg *d, int x, int y)
{
    if (!d->sheet || d->sheet_hidden) return -1;
    if (y < d->tab_y || y >= d->tab_y + d->tab_h) return -1;
    int tx = d->tab_x;
    for (int i = d->sheet == 2 ? 1 : 0; i < d->np; i++) {
        char t[128];
        strip_amp(t, sizeof t, d->p[i].t->title);
        int tw = mm_text_width(dfont(), t) + 12;
        if (x >= tx && x < tx + tw) return i;
        tx += tw;
    }
    return -1;
}
static void radio_set(page *pg, ctl *on)
{
    int i = (int)(on - pg->c), a = i, b = i;
    while (a > 0 && !(pg->c[a].t->style & 0x00020000)) a--;
    while (b + 1 < pg->n && !(pg->c[b + 1].t->style & 0x00020000)) b++;
    for (int k = a; k <= b; k++) if (pg->c[k].kind == K_RADIO) pg->c[k].check = 0;
    on->check = 1;
}
static int activate(mm_dlg *d, ctl *c)
{
    int cpi = page_of(d, c);
    page *pg = &d->p[cpi];
    unsigned bs = c->t->style & 0xf;
    switch (c->kind) {
    case K_CHECK:
        if (bs == 3 || bs == 6) c->check = !c->check;
        d->dirty = 1;
        d->cmd_page = cpi; d->cmd_id = c->t->id;
        return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
    case K_RADIO:
        if (bs == 9) radio_set(pg, c);
        d->dirty = 1;
        d->cmd_page = cpi; d->cmd_id = c->t->id;
        return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
    case K_SCROLL:
        d->cmd_page = cpi; d->cmd_id = c->t->id;
        return MM_DLGR_COMMAND | MM_DLGR_REDRAW;
    case K_PUSH:
        d->cmd_page = cpi; d->cmd_id = c->t->id;
        if (c->t->id == 1) return MM_DLGR_OK;
        if (c->t->id == 2) return MM_DLGR_CANCEL;
        return MM_DLGR_COMMAND | MM_DLGR_REDRAW;
    default: return MM_DLGR_NONE;
    }
}
static long long ms_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000; }
static int list_click(mm_dlg *d, ctl *c, int x, int y)
{
    int n = c->kind == K_TREE ? c->nnodes : c->nitems;
    int rh = row_h(c), ih = c->h - 4, iw = c->w - 4;
    if (c->kind == K_LIST && c->ncols && !c->grid) { if (y < HDR_H) return 0; y -= HDR_H; ih -= HDR_H; }
    int vis = ih / rh;
    d->cmd_page = page_of(d, c); d->cmd_id = c->t->id;
    if (n > vis && x >= iw - 17) {
        if (y < 17) c->top--;
        else if (y >= ih - 17) c->top++;
        else c->top += y < ih / 2 ? -vis : vis;
        if (c->top > n - vis) c->top = n - vis;
        if (c->top < 0) c->top = 0;
        return MM_DLGR_REDRAW;
    }
    int i = c->top + y / rh;
    if (i < 0 || i >= n) return MM_DLGR_REDRAW;
    long long t = ms_now();
    int dbl = d->click_id == c->t->id && d->click_row == i && t - d->click_ms < 500;
    d->click_id = c->t->id; d->click_row = dbl ? -1 : i; d->click_ms = t;
    d->list_dbl = dbl;
    if (!c->lsel) c->lsel = calloc((size_t)(n + 1), 1);
    if (c->kind == K_TREE) {
        struct tnode *nd = &c->nodes[i];
        int bx = 4 + nd->depth * 19;
        if ((nd->has_children && x >= bx - 2 && x < bx + 11) || dbl) {
            d->tree_ev = 1; d->tree_node = i;
            return MM_DLGR_REDRAW | MM_DLGR_COMMAND;
        }
        memset(c->lsel, 0, (size_t)n);
        c->lsel[i] = 1; c->lcur = i;
        d->tree_ev = 0;
        return MM_DLGR_REDRAW | MM_DLGR_COMMAND | MM_DLGR_CHANGED;
    }
    if (c->checks && c->ichk && (x < c->colw[0] || c->grid)) {
        if (c->grid) c->lcur = i;
        c->ichk[i] = !c->ichk[i];
        d->list_check = i;
        return MM_DLGR_REDRAW | MM_DLGR_COMMAND | MM_DLGR_CHANGED;
    }
    d->list_check = -1;
    unsigned st = c->lv ? 0x800 : c->t->style;
    if ((st & 0x800) && (d->mods & 1) && c->anchor >= 0) {
        memset(c->lsel, 0, (size_t)n);
        int a = c->anchor < i ? c->anchor : i, z = c->anchor < i ? i : c->anchor;
        for (int k = a; k <= z; k++) c->lsel[k] = 1;
    } else if (((st & 0x800) && (d->mods & 2)) || (st & 8)) { c->lsel[i] = !c->lsel[i]; c->anchor = i; }
    else { memset(c->lsel, 0, (size_t)n); c->lsel[i] = 1; c->anchor = i; }
    c->lcur = i;
    return MM_DLGR_REDRAW | MM_DLGR_COMMAND | MM_DLGR_CHANGED;
}
static void edit_click(ctl *c, int x)
{
    if (c->t->style & 0x20) { c->cpos = 0; return; }
    char pre[8192];
    size_t n = strlen(c->text), best = 0;
    int bestd = x < 0 ? -x : x;
    for (size_t p = 0; p < n; ) {
        do p++; while (p < n && (c->text[p] & 0xc0) == 0x80);
        memcpy(pre, c->text, p); pre[p] = 0;
        int w = mm_text_width(dfont(), pre), dd = w > x ? w - x : x - w;
        if (dd < bestd) { bestd = dd; best = p; }
        if (w > x) break;
    }
    c->cpos = (int)best + 1;
}
int mm_dlg_pointer(mm_dlg *d, int kind, int x, int y)
{
    int r = MM_DLGR_NONE;
    if (kind == MM_PTR_DOWN) {
        int t = hit_tab(d, x, y);
        if (t >= 0 && t != d->cur) { d->cur = t; d->focus_id = -2; return MM_DLGR_REDRAW; }
        int b = hit_btn(d, x, y);
        if (b >= 0) { d->down_page = -1; d->down_id = b; d->down_in = 1; return MM_DLGR_REDRAW; }
        ctl *c = hit_ctl(d, x, y);
        if (!c || !c->enabled) return MM_DLGR_NONE;
        int cpi = page_of(d, c), ox = pox(d, cpi), oy = poy(d, cpi);
        if (c->kind != K_SCROLL) { d->focus_page = cpi; d->focus_id = c->t->id; }
        if (c->kind == K_DTP) {
            int lx = x - (ox + c->x), ly = y - (oy + c->y);
            if (lx >= c->w - 18) {
                if (dtp_updown(c)) {
                    d->scroll_dir = ly < c->h / 2 ? -1 : 1;
                    d->down_page = cpi; d->down_id = c->t->id; d->down_in = 1;
                    if (c->dfield == DF_LIT) c->dfield = dtp_first_field(c);
                    dtp_step(c, c->dfield, d->scroll_dir < 0 ? 1 : -1);
                    d->dirty = 1; d->cmd_page = cpi; d->cmd_id = c->t->id;
                    return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
                }
                if (d->pop_id == c->t->id) { d->pop_id = -2; return MM_DLGR_REDRAW | MM_DLGR_POPUP_CLOSE; }
                d->pop_page = cpi; d->pop_id = c->t->id;
                c->cal_y = c->dy; c->cal_mo = c->dmo;
                return MM_DLGR_REDRAW | MM_DLGR_POPUP;
            }
            c->dfield = dtp_field_at(c, lx);
            return MM_DLGR_REDRAW;
        }
        if (c->kind == K_EDIT && (c->t->style & 4)) {
            int lx = x - (ox + c->x), ly = y - (oy + c->y);
            if ((c->t->style & 0x00200000) && lx >= c->w - 19) {
                ml_geom g;
                int can = ml_geometry(c, &g);
                if (ly < g.track_y) c->etop -= 1;
                else if (ly >= g.track_y + g.track) c->etop += 1;
                else if (can && ly >= g.ty && ly < g.ty + g.th) { d->edrag = c; d->edrag_off = ly - g.ty; d->edrag_oy = oy + c->y; }
                else if (can) c->etop += ly < g.ty ? -(g.vis - 1) : g.vis - 1;
                if (c->etop < 0) c->etop = 0;
                if (can && c->etop > g.n - g.vis) c->etop = g.n - g.vis;
                return MM_DLGR_REDRAW;
            }
            return MM_DLGR_REDRAW;
        }
        if ((c->kind == K_EDIT && !(c->t->style & 4)) ||
            (c->kind == K_COMBO && (c->t->style & 3) == 2 && x - (ox + c->x) < c->w - 18)) {
            if (c->kind == K_COMBO && c->sel >= 0 && c->sel < c->nitems) snprintf(c->text, sizeof c->text, "%s", c->items[c->sel]);
            int tx = x - (ox + c->x) - 4 + c->escr;
            if (c->kind == K_COMBO && d->pop_id == c->t->id) { d->pop_id = -2; edit_click(c, tx); return MM_DLGR_REDRAW | MM_DLGR_POPUP_CLOSE; }
            edit_click(c, tx);
            return MM_DLGR_REDRAW;
        }
        if (c->kind == K_STATIC) {
            d->click_x = x - (ox + c->x); d->click_y = y - (oy + c->y);
            d->cmd_page = cpi; d->cmd_id = c->t->id;
            return MM_DLGR_REDRAW | MM_DLGR_COMMAND;
        }
        if (c->kind == K_COMBO) {
            if (d->pop_id == c->t->id) { d->pop_id = -2; return MM_DLGR_REDRAW | MM_DLGR_POPUP_CLOSE; }
            d->pop_page = cpi; d->pop_id = c->t->id; d->pop_drag = 0;
            d->pop_hover = c->sel;
            int lh = px_y(c->t->h) - c->h;
            d->pop_rows = c->nitems < 1 ? 1 : c->nitems;
            if (d->pop_rows * 13 + 2 > lh && lh > 13 * 3) d->pop_rows = (lh - 2) / 13;
            d->pop_top = c->sel > d->pop_rows - 1 ? c->sel - d->pop_rows / 2 : 0;
            if (d->pop_top > c->nitems - d->pop_rows) d->pop_top = c->nitems - d->pop_rows;
            if (d->pop_top < 0) d->pop_top = 0;
            return MM_DLGR_REDRAW | MM_DLGR_POPUP;
        }
        if (c->kind == K_TRACK) {
            int span = c->w - 18, rng = c->tmax - c->tmin;
            if (span > 0) {
                int pos = c->tmin + (x - (ox + c->x) - 9) * rng / span;
                c->tpos = pos < c->tmin ? c->tmin : pos > c->tmax ? c->tmax : pos;
            }
            d->dirty = 1;
            d->cmd_page = cpi; d->cmd_id = c->t->id;
            d->down_page = cpi; d->down_id = c->t->id; d->down_in = 1;
            return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
        }
        if (c->kind == K_SPIN) {
            int up = y - (oy + c->y) < c->h / 2, v = c->tpos;
            if (c->buddy) {
                ctl *b = &d->p[cpi].c[c->buddy - 1];
                char *e;
                long n = strtol(b->text, &e, 10);
                if (e != b->text) v = (int)n;
                v += up ? 1 : -1;
                if (v < c->tmin) v = c->tmin;
                if (v > c->tmax) v = c->tmax;
                snprintf(b->text, sizeof b->text, "%d", v);
            }
            c->tpos = v;
            d->cmd_page = cpi; d->cmd_id = c->t->id;
            return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
        }
        if (c->kind == K_SCROLL) d->scroll_dir = y - (oy + c->y) < c->h / 2 ? -1 : 1;
        if (c->kind == K_TREE || c->kind == K_LIST) return list_click(d, c, x - (ox + c->x) - 2, y - (oy + c->y) - 2);
        d->down_page = cpi; d->down_id = c->t->id; d->down_in = 1;
        return MM_DLGR_REDRAW;
    }
    if (d->edrag && (kind == MM_PTR_MOTION || kind == MM_PTR_UP)) {
        ctl *c = d->edrag;
        ml_geom g;
        if (ml_geometry(c, &g) && g.track > g.th) {
            int top = y - d->edrag_oy - d->edrag_off - g.track_y;
            int e = (int)(((long)top * (g.n - g.vis) + (g.track - g.th) / 2) / (g.track - g.th));
            if (e < 0) e = 0;
            if (e > g.n - g.vis) e = g.n - g.vis;
            if (e != c->etop) { c->etop = e; r = MM_DLGR_REDRAW; }
        }
        if (kind == MM_PTR_UP) d->edrag = NULL;
        return r;
    }
    if (kind == MM_PTR_MOTION && d->down_id != -2) {
        if (d->down_page == -1) {
            int in = hit_btn(d, x, y) == d->down_id;
            if (in != d->down_in) { d->down_in = in; r = MM_DLGR_REDRAW; }
        } else {
            ctl *c = find(d, d->down_page, d->down_id);
            if (c && c->kind == K_TRACK) {
                int span = c->w - 18, rng = c->tmax - c->tmin;
                if (span > 0) {
                    int pos = c->tmin + (x - (pox(d, d->down_page) + c->x) - 9) * rng / span;
                    c->tpos = pos < c->tmin ? c->tmin : pos > c->tmax ? c->tmax : pos;
                }
                d->cmd_page = d->down_page; d->cmd_id = c->t->id;
                return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
            }
            int in = hit_ctl(d, x, y) == c;
            if (in != d->down_in) { d->down_in = in; r = MM_DLGR_REDRAW; }
        }
        return r;
    }
    if (kind == MM_PTR_UP && d->down_id != -2) {
        int pg = d->down_page, id = d->down_id, in = d->down_in;
        d->down_id = -2;
        r = MM_DLGR_REDRAW;
        if (!in) return r;
        if (pg == -1) return r | (id == 0 ? MM_DLGR_OK : id == 1 ? MM_DLGR_CANCEL : MM_DLGR_HELP);
        ctl *c = find(d, pg, id);
        if (c && c->kind != K_TRACK) r |= activate(d, c);
        return r;
    }
    return r;
}
int mm_utf8_append(char *t, size_t cap, int ch)
{
    size_t n = strlen(t);
    char b[4]; int k;
    if (ch < 0x80) { b[0] = (char)ch; k = 1; }
    else if (ch < 0x800) { b[0] = (char)(0xc0 | ch >> 6); b[1] = (char)(0x80 | (ch & 63)); k = 2; }
    else if (ch < 0x10000) { b[0] = (char)(0xe0 | ch >> 12); b[1] = (char)(0x80 | (ch >> 6 & 63)); b[2] = (char)(0x80 | (ch & 63)); k = 3; }
    else { b[0] = (char)(0xf0 | ch >> 18); b[1] = (char)(0x80 | (ch >> 12 & 63)); b[2] = (char)(0x80 | (ch >> 6 & 63)); b[3] = (char)(0x80 | (ch & 63)); k = 4; }
    if (n + (size_t)k + 1 > cap) return 0;
    memcpy(t + n, b, (size_t)k); t[n + k] = 0;
    return 1;
}
static int list_key(mm_dlg *d, ctl *c, unsigned code, unsigned mods)
{
    (void)d;
    int n = c->nitems, vis = (c->h - 4) / row_h(c);
    if (vis < 1) vis = 1;
    unsigned st = c->lv ? 0x800 : c->t->style;
    int ext = (st & 0x800) != 0, multi = (st & 8) != 0;
    int shift = mods & 1, ctrl = (mods & 2) != 0;
    int cur = c->lcur < 0 ? 0 : c->lcur >= n ? n - 1 : c->lcur;
    if (ctrl && code == KEY_A) {
        if (!ext && !multi) return 0;
        memset(c->lsel, 1, (size_t)n);
        return MM_DLGR_REDRAW | MM_DLGR_COMMAND | MM_DLGR_CHANGED;
    }
    if (code == KEY_SPACE) {
        if (multi || (ext && ctrl)) c->lsel[cur] = !c->lsel[cur];
        else { memset(c->lsel, 0, (size_t)n); c->lsel[cur] = 1; }
        c->anchor = cur;
        return MM_DLGR_REDRAW | MM_DLGR_COMMAND | MM_DLGR_CHANGED;
    }
    int any = 0;
    for (int i = 0; i < n && !any; i++) any = c->lsel[i];
    int to;
    switch (code) {
    case KEY_UP: to = any ? cur - 1 : cur; break;
    case KEY_DOWN: to = any ? cur + 1 : cur; break;
    case KEY_HOME: to = 0; break;
    case KEY_END: to = n - 1; break;
    case KEY_PAGEUP: to = cur - (vis - 1 > 0 ? vis - 1 : 1); break;
    case KEY_PAGEDOWN: to = cur + (vis - 1 > 0 ? vis - 1 : 1); break;
    default: return 0;
    }
    if (to < 0) to = 0;
    if (to > n - 1) to = n - 1;
    c->lcur = to;
    if (to < c->top) c->top = to;
    if (to >= c->top + vis) c->top = to - vis + 1;
    if ((ext || multi) && ctrl) return MM_DLGR_REDRAW;
    if (ext && shift) {
        if (c->anchor < 0 || c->anchor >= n) c->anchor = cur;
        memset(c->lsel, 0, (size_t)n);
        int a = c->anchor < to ? c->anchor : to, z = c->anchor < to ? to : c->anchor;
        for (int k = a; k <= z; k++) c->lsel[k] = 1;
    } else {
        memset(c->lsel, 0, (size_t)n);
        c->lsel[to] = 1; c->anchor = to;
    }
    return MM_DLGR_REDRAW | MM_DLGR_COMMAND | MM_DLGR_CHANGED;
}
static size_t caret(const ctl *c)
{
    size_t n = strlen(c->text);
    if (c->cpos <= 0 || (size_t)c->cpos - 1 > n) return n;
    size_t p = (size_t)c->cpos - 1;
    while (p > 0 && (c->text[p] & 0xc0) == 0x80) p--;
    return p;
}
static size_t utf8_prev(const char *s, size_t p) { if (p) do p--; while (p && (s[p] & 0xc0) == 0x80); return p; }
static size_t utf8_next(const char *s, size_t p) { if (s[p]) do p++; while (s[p] && (s[p] & 0xc0) == 0x80); return p; }
static int edit_line_key(ctl *c, unsigned code, int ch, int numeric)
{
    size_t n = strlen(c->text), p = caret(c);
    switch (code) {
    case KEY_LEFT: c->cpos = (int)utf8_prev(c->text, p) + 1; return 1;
    case KEY_RIGHT: c->cpos = (int)utf8_next(c->text, p) + 1; return 1;
    case KEY_HOME: c->cpos = 1; return 1;
    case KEY_END: c->cpos = 0; return 1;
    case KEY_BACKSPACE:
        if (!p) return 1;
        { size_t q = utf8_prev(c->text, p); memmove(c->text + q, c->text + p, n - p + 1); c->cpos = (int)q + 1; }
        return 2;
    case KEY_DELETE:
        if (p >= n) return 1;
        { size_t q = utf8_next(c->text, p); memmove(c->text + p, c->text + q, n - q + 1); c->cpos = (int)p + 1; }
        return 2;
    default: break;
    }
    if (ch < 32 || (numeric && (ch < '0' || ch > '9'))) return 0;
    char u[8] = "";
    if (!mm_utf8_append(u, sizeof u, ch)) return 0;
    size_t k = strlen(u);
    if (n + k + 1 > sizeof c->text) return 1;
    memmove(c->text + p + k, c->text + p, n - p + 1);
    memcpy(c->text + p, u, k);
    c->cpos = (int)(p + k) + 1;
    return 2;
}
int mm_dlg_key(mm_dlg *d, unsigned code, unsigned mods, int ch)
{
    if (code == KEY_ESC) return MM_DLGR_CANCEL;
    ctl *c = find(d, d->focus_page, d->focus_id);
    if ((code == KEY_ENTER || code == KEY_KPENTER) && !(c && c->kind == K_EDIT && (c->t->style & 0x1004) == 0x1004 && c->enabled)) return MM_DLGR_OK;
    if (!c || (d->focus_page != d->cur && !(d->sheet == 2 && d->focus_page == 0)) || !c->enabled) return MM_DLGR_NONE;
    int fpi = d->focus_page;
    if (c->kind == K_LIST && c->nitems > 0) {
        int r = list_key(d, c, code, mods);
        if (r) { d->cmd_page = fpi; d->cmd_id = c->t->id; return r; }
    }
    if (c->kind == K_COMBO && (c->t->style & 3) == 2 && code != KEY_DOWN && code != KEY_UP) {
        size_t n = strlen(c->text);
        if (c->sel >= 0 && c->sel < c->nitems) snprintf(c->text, sizeof c->text, "%s", c->items[c->sel]), n = strlen(c->text);
        (void)n;
        int k = edit_line_key(c, code, ch, 0);
        if (!k) return MM_DLGR_NONE;
        if (k == 1) return MM_DLGR_REDRAW;
        c->sel = -1;
        for (int i = 0; i < c->nitems; i++) if (!strcmp(c->items[i], c->text)) { c->sel = i; break; }
        d->dirty = 1; d->cmd_page = fpi; d->cmd_id = c->t->id;
        return MM_DLGR_REDRAW | MM_DLGR_CHANGED;
    }
    if (c->kind == K_EDIT && !(c->t->style & 4)) {
        int k = edit_line_key(c, code, ch, (c->t->style & 0x2000) != 0);
        if (!k) return MM_DLGR_NONE;
        if (k == 1) return MM_DLGR_REDRAW;
        d->dirty = 1;
        d->cmd_page = fpi; d->cmd_id = c->t->id;
        return MM_DLGR_REDRAW | MM_DLGR_CHANGED;
    }
    if (c->kind == K_EDIT) {
        size_t n = strlen(c->text);
        int numeric = (c->t->style & 0x2000) != 0;
        if (code == KEY_BACKSPACE) { if (n) { do n--; while (n && (c->text[n] & 0xc0) == 0x80); c->text[n] = 0; } }
        else if (ch >= 32 && (!numeric || (ch >= '0' && ch <= '9')) && mm_utf8_append(c->text, sizeof c->text, ch)) {}
        else return MM_DLGR_NONE;
        d->dirty = 1;
        d->cmd_page = fpi; d->cmd_id = c->t->id;
        return MM_DLGR_REDRAW | MM_DLGR_CHANGED;
    }
    if (code == KEY_SPACE && (c->kind == K_CHECK || c->kind == K_RADIO || c->kind == K_PUSH)) return activate(d, c) | MM_DLGR_REDRAW;
    if (c->kind == K_DTP) {
        if (c->dfield == DF_LIT) c->dfield = dtp_first_field(c);
        if (code == KEY_LEFT || code == KEY_RIGHT) { dtp_move_field(c, code == KEY_LEFT ? -1 : 1); return MM_DLGR_REDRAW; }
        if (code == KEY_UP || code == KEY_DOWN) dtp_step(c, c->dfield, code == KEY_UP ? 1 : -1);
        else if (ch == 'a' || ch == 'A' || ch == 'p' || ch == 'P') { if (c->dfield == DF_AMPM && ((ch | 32) == 'a') != (c->dh < 12)) dtp_step(c, DF_AMPM, 1); }
        else if (ch >= '0' && ch <= '9') {
            int v = ch - '0';
            switch (c->dfield) {
            case DF_HOUR: { int h12 = c->dh % 12 == 0 ? 12 : c->dh % 12; int nv = h12 * 10 + v; if (nv > 12 || nv == 0) nv = v ? v : 12; c->dh = (nv % 12) + (c->dh >= 12 ? 12 : 0); break; }
            case DF_MIN: { int nv = c->dmi * 10 + v; c->dmi = nv < 60 ? nv : v; break; }
            case DF_DAY: { int nv = c->dd * 10 + v; c->dd = nv >= 1 && nv <= mdays(c->dy, c->dmo) ? nv : v ? v : 1; break; }
            case DF_MONTH: { int nv = c->dmo * 10 + v; c->dmo = nv >= 1 && nv <= 12 ? nv : v ? v : 1; break; }
            case DF_YEAR: { int nv = (c->dy % 1000) * 10 + v; c->dy = nv >= 1601 ? nv : c->dy; break; }
            default: return MM_DLGR_NONE;
            }
        } else return MM_DLGR_NONE;
        d->dirty = 1; d->cmd_page = fpi; d->cmd_id = c->t->id;
        return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND;
    }
    if (c->kind == K_COMBO && (code == KEY_DOWN || code == KEY_UP) && c->nitems) {
        int s = c->sel + (code == KEY_DOWN ? 1 : -1);
        if (s >= 0 && s < c->nitems) { c->sel = s; d->dirty = 1; d->cmd_page = fpi; d->cmd_id = c->t->id; return MM_DLGR_REDRAW | MM_DLGR_CHANGED | MM_DLGR_COMMAND; }
    }
    return MM_DLGR_NONE;
}
void mm_dlg_last_command(const mm_dlg *d, int *page, int *id) { *page = d->cmd_page; *id = d->cmd_id; }
int mm_dlg_last_scroll(const mm_dlg *d) { return d->scroll_dir; }
void mm_dlg_set_visible(mm_dlg *d, int page, int id, int on) { ctl *c = find(d, page, id); if (c) c->visible = on; }
void mm_dlg_ctl_size(const mm_dlg *d, int page, int id, int *w, int *h) { ctl *c = find(d, page, id); *w = c ? c->w : 0; *h = c ? c->h : 0; }
void mm_dlg_ctl_pos(const mm_dlg *d, int page, int id, int *x, int *y) { ctl *c = find(d, page, id); *x = c ? c->x : 0; *y = c ? c->y : 0; }
int mm_dlg_focus(const mm_dlg *d) { return d->focus_id; }
void mm_dlg_set_focus(mm_dlg *d, int page, int id) { d->focus_page = page; d->focus_id = id; }
void mm_dlg_grow(mm_dlg *d, int page, int id, int dh) { ctl *c = find(d, page, id); if (c) c->h += dh; }
void mm_dlg_set_mods(mm_dlg *d, int mods) { d->mods = mods; }
void mm_dlg_list_clear(mm_dlg *d, int page, int id)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    for (int i = 0; i < c->nitems; i++) free(c->items[i]);
    free(c->items); c->items = NULL; c->nitems = 0;
    free(c->lsel); c->lsel = NULL; c->top = 0; c->anchor = -1; c->lcur = 0;
    free(c->iicon); c->iicon = NULL;
    free(c->ichk); c->ichk = NULL;
}
void mm_dlg_list_add(mm_dlg *d, int page, int id, const char *text)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    c->items = realloc(c->items, (size_t)(c->nitems + 1) * sizeof *c->items);
    c->items[c->nitems++] = strdup(text);
    c->lsel = realloc(c->lsel, (size_t)c->nitems + 1);
    c->lsel[c->nitems - 1] = 0;
    c->iicon = realloc(c->iicon, (size_t)c->nitems + 1);
    c->iicon[c->nitems - 1] = 255;
    c->ichk = realloc(c->ichk, (size_t)c->nitems + 1);
    c->ichk[c->nitems - 1] = 0;
}
void mm_dlg_list_set_columns(mm_dlg *d, int page, int id, const char *const *titles, const int *widths, int n, int checks)
{
    ctl *c = find(d, page, id);
    if (!c || n < 1 || n > 4) return;
    c->ncols = n; c->checks = checks;
    for (int i = 0; i < n; i++) { snprintf(c->coltitle[i], sizeof c->coltitle[i], "%s", titles[i]); c->colw[i] = widths[i]; }
}
int mm_dlg_list_checked(mm_dlg *d, int page, int id, int i) { ctl *c = find(d, page, id); return c && c->ichk && i >= 0 && i < c->nitems ? c->ichk[i] : 0; }
void mm_dlg_list_set_checked(mm_dlg *d, int page, int id, int i, int on) { ctl *c = find(d, page, id); if (c && c->ichk && i >= 0 && i < c->nitems) c->ichk[i] = on ? 1 : 0; }
void mm_dlg_list_set_grid(mm_dlg *d, int page, int id, int on) { ctl *c = find(d, page, id); if (c) c->grid = on; }
void mm_dlg_edit_set_top(mm_dlg *d, int page, int id, int top) { ctl *c = find(d, page, id); if (c) c->etop = top; }
void mm_dlg_set_spin_range(mm_dlg *d, int page, int id, int min, int max)
{
    ctl *c = find(d, page, id);
    if (c && c->kind == K_SPIN) { c->tmin = min; c->tmax = max; if (c->tpos < min) c->tpos = min; if (c->tpos > max) c->tpos = max; }
}
void mm_dlg_list_set_icons(mm_dlg *d, int page, int id, const mm_canvas *strip, int size)
{
    ctl *c = find(d, page, id);
    if (c) { c->istrip = strip; c->isz = size; }
}
void mm_dlg_list_set_icon(mm_dlg *d, int page, int id, int i, int icon)
{
    ctl *c = find(d, page, id);
    if (c && i >= 0 && i < c->nitems && c->iicon) c->iicon[i] = icon < 0 || icon > 254 ? 255 : (unsigned char)icon;
}
void mm_dlg_list_remove(mm_dlg *d, int page, int id, int i)
{
    ctl *c = find(d, page, id);
    if (!c || i < 0 || i >= c->nitems) return;
    free(c->items[i]);
    memmove(c->items + i, c->items + i + 1, (size_t)(c->nitems - i - 1) * sizeof *c->items);
    memmove(c->lsel + i, c->lsel + i + 1, (size_t)(c->nitems - i - 1));
    if (c->iicon) memmove(c->iicon + i, c->iicon + i + 1, (size_t)(c->nitems - i - 1));
    if (c->ichk) memmove(c->ichk + i, c->ichk + i + 1, (size_t)(c->nitems - i - 1));
    c->nitems--;
    if (c->lcur >= c->nitems) c->lcur = c->nitems - 1;
    if (c->top > 0 && c->top >= c->nitems) c->top = c->nitems - 1;
}
int mm_dlg_list_count(mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->nitems : 0; }
const char *mm_dlg_list_text(mm_dlg *d, int page, int id, int i) { ctl *c = find(d, page, id); return c && i >= 0 && i < c->nitems ? c->items[i] : ""; }
int mm_dlg_list_selected(mm_dlg *d, int page, int id, int i) { ctl *c = find(d, page, id); return c && c->lsel && i >= 0 && i < c->nitems ? c->lsel[i] : 0; }
int mm_dlg_list_current(mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->lcur : -1; }
void mm_dlg_list_set_selected(mm_dlg *d, int page, int id, int i, int on)
{
    ctl *c = find(d, page, id);
    if (!c || i < 0 || i >= c->nitems) return;
    if (!c->lsel) c->lsel = calloc((size_t)c->nitems + 1, 1);
    c->lsel[i] = (unsigned char)on;
    if (on) { c->lcur = i; c->anchor = i; }
}
void mm_dlg_list_select_all(mm_dlg *d, int page, int id, int on) { ctl *c = find(d, page, id); if (c && c->lsel) memset(c->lsel, on ? 1 : 0, (size_t)c->nitems); }
int mm_dlg_tree_add(mm_dlg *d, int page, int id, int parent, const char *label, int has_children)
{
    ctl *c = find(d, page, id);
    if (!c) return -1;
    int at = c->nnodes, depth = 0;
    if (parent >= 0 && parent < c->nnodes) {
        depth = c->nodes[parent].depth + 1;
        at = parent + 1;
        while (at < c->nnodes && c->nodes[at].depth >= depth) at++;
    }
    c->nodes = realloc(c->nodes, (size_t)(c->nnodes + 1) * sizeof *c->nodes);
    memmove(&c->nodes[at + 1], &c->nodes[at], (size_t)(c->nnodes - at) * sizeof *c->nodes);
    for (int i = at + 1; i <= c->nnodes; i++) if (c->nodes[i].parent >= at) c->nodes[i].parent++;
    c->nodes[at] = (struct tnode){ strdup(label), parent, depth, 0, has_children };
    c->nnodes++;
    c->lsel = realloc(c->lsel, (size_t)c->nnodes + 1);
    memmove(c->lsel + at + 1, c->lsel + at, (size_t)(c->nnodes - 1 - at));
    c->lsel[at] = 0;
    return at;
}
void mm_dlg_tree_clear(mm_dlg *d, int page, int id)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    for (int i = 0; i < c->nnodes; i++) free(c->nodes[i].label);
    free(c->nodes); c->nodes = NULL; c->nnodes = 0;
    free(c->lsel); c->lsel = NULL; c->top = 0;
}
void mm_dlg_tree_collapse(mm_dlg *d, int page, int id, int node)
{
    ctl *c = find(d, page, id);
    if (!c || node < 0 || node >= c->nnodes) return;
    int end = node + 1;
    while (end < c->nnodes && c->nodes[end].depth > c->nodes[node].depth) { free(c->nodes[end].label); end++; }
    int cnt = end - node - 1;
    memmove(&c->nodes[node + 1], &c->nodes[end], (size_t)(c->nnodes - end) * sizeof *c->nodes);
    memmove(c->lsel + node + 1, c->lsel + end, (size_t)(c->nnodes - end));
    c->nnodes -= cnt;
    for (int i = node + 1; i < c->nnodes; i++) if (c->nodes[i].parent > node) c->nodes[i].parent -= cnt;
    c->nodes[node].expanded = 0;
}
void mm_dlg_tree_set_expanded(mm_dlg *d, int page, int id, int node, int on) { ctl *c = find(d, page, id); if (c && node >= 0 && node < c->nnodes) c->nodes[node].expanded = on; }
int mm_dlg_tree_expanded(mm_dlg *d, int page, int id, int node) { ctl *c = find(d, page, id); return c && node >= 0 && node < c->nnodes ? c->nodes[node].expanded : 0; }
int mm_dlg_tree_parent(mm_dlg *d, int page, int id, int node) { ctl *c = find(d, page, id); return c && node >= 0 && node < c->nnodes ? c->nodes[node].parent : -1; }
const char *mm_dlg_tree_label(mm_dlg *d, int page, int id, int node) { ctl *c = find(d, page, id); return c && node >= 0 && node < c->nnodes ? c->nodes[node].label : ""; }
int mm_dlg_tree_selected(mm_dlg *d, int page, int id)
{
    ctl *c = find(d, page, id);
    if (!c || !c->lsel) return -1;
    for (int i = 0; i < c->nnodes; i++) if (c->lsel[i]) return i;
    return -1;
}
void mm_dlg_tree_select(mm_dlg *d, int page, int id, int node)
{
    ctl *c = find(d, page, id);
    if (!c || node < 0 || node >= c->nnodes) return;
    memset(c->lsel, 0, (size_t)c->nnodes);
    c->lsel[node] = 1;
    int vis = (c->h - 4) / 16;
    if (node < c->top) c->top = node;
    if (vis > 0 && node >= c->top + vis) c->top = node - vis + 1;
}
int mm_dlg_tree_event(mm_dlg *d, int *node) { int e = d->tree_ev; *node = d->tree_node; d->tree_ev = 0; return e; }
void mm_dlg_set_progress(mm_dlg *d, int page, int id, int permille) { ctl *c = find(d, page, id); if (c) c->prog = permille < 0 ? 0 : permille > 1000 ? 1000 : permille; }
void mm_dlg_set_progress_color(mm_dlg *d, int page, int id, uint32_t argb) { ctl *c = find(d, page, id); if (c) c->pcolor = argb; }
void mm_dlg_set_width_du(mm_dlg *d, int du) { d->w = d->pw = px_x(du); }
void mm_dlg_popup_geom(const mm_dlg *d, int *x, int *y, int *aw, int *ah, int *w, int *h)
{
    ctl *c = find(d, d->pop_page, d->pop_id);
    if (!c) { *x = *y = *aw = *ah = *w = *h = 1; return; }
    *x = pox(d, d->pop_page) + c->x; *y = poy(d, d->pop_page) + c->y; *aw = c->w; *ah = c->h;
    *w = c->w; *h = d->pop_rows * 13 + 2;
    if (c->kind == K_DTP) { *w = CAL_W; *h = CAL_H; }
}
void mm_dlg_popup_render(mm_dlg *d, mm_canvas *c)
{
    ctl *k = find(d, d->pop_page, d->pop_id);
    if (k && k->kind == K_DTP) { cal_render(k, c); return; }
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, WINDOW);
    hline(c, 0, 0, c->w, TEXT); hline(c, 0, c->h - 1, c->w, TEXT);
    vline(c, 0, 0, c->h, TEXT); vline(c, c->w - 1, 0, c->h, TEXT);
    if (!k) return;
    int sb = k->nitems > d->pop_rows;
    for (int i = 0; d->pop_top + i < k->nitems && i < d->pop_rows; i++) {
        mm_rect r = { 1, 1 + i * 13, c->w - 2 - (sb ? 17 : 0), 13 };
        int hot = d->pop_top + i == d->pop_hover;
        if (hot) mm_fill(c, r, SELBG);
        mm_text_draw(c, dfont(), k->items[d->pop_top + i], (mm_rect){ r.x + 2, r.y, r.w - 3, r.h }, MM_ALIGN_LEFT, hot ? HILITE : TEXT);
    }
    if (sb) {
        mm_rect bar = { c->w - 18, 1, 17, c->h - 2 };
        mm_fill(c, bar, LIGHT);
        for (int b = 0; b < 2; b++) {
            mm_rect br = { bar.x, b ? bar.y + bar.h - 17 : bar.y, 17, 17 };
            mm_fill(c, br, FACE); raised(c, br);
            int cx = br.x + 8, cy = br.y + 8;
            for (int j = 0; j < 4; j++) hline(c, cx - j, b ? cy + 1 - j : cy - 2 + j, 2 * j + 1, TEXT);
        }
        int track = bar.h - 34, th = track * d->pop_rows / k->nitems < 8 ? 8 : track * d->pop_rows / k->nitems;
        int ty = bar.y + 17 + (track - th) * d->pop_top / (k->nitems - d->pop_rows);
        mm_rect tb = { bar.x, ty, 17, th };
        mm_fill(c, tb, FACE); raised(c, tb);
    }
}
int mm_dlg_list_dblclick(const mm_dlg *d) { return d->list_dbl; }
void mm_dlg_set_clickable(mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); if (c) c->clickable = 1; }
void mm_dlg_last_click(const mm_dlg *d, int *x, int *y) { *x = d->click_x; *y = d->click_y; }
int mm_dlg_wheel(mm_dlg *d, int x, int y, int notches)
{
    ctl *c = hit_ctl(d, x, y);
    if (!c || !c->enabled) return MM_DLGR_NONE;
    if (c->kind == K_LIST || c->kind == K_TREE) {
        int n = c->kind == K_TREE ? c->nnodes : c->nitems, t = c->top;
        c->top += 3 * notches;
        if (c->top > n - 1) c->top = n - 1;
        if (c->top < 0) c->top = 0;
        return c->top != t ? MM_DLGR_REDRAW : MM_DLGR_NONE;
    }
    if (c->kind == K_EDIT && (c->t->style & 4)) {
        c->etop += 3 * notches;
        if (c->etop < 0) c->etop = 0;
        return MM_DLGR_REDRAW;
    }
    return MM_DLGR_NONE;
}
int mm_dlg_popup_wheel(mm_dlg *d, int notches)
{
    ctl *k = find(d, d->pop_page, d->pop_id);
    if (!k || k->kind == K_DTP) return MM_DLGR_NONE;
    int t = d->pop_top;
    d->pop_top += 3 * notches;
    if (d->pop_top > k->nitems - d->pop_rows) d->pop_top = k->nitems - d->pop_rows;
    if (d->pop_top < 0) d->pop_top = 0;
    return d->pop_top != t ? MM_DLGR_REDRAW : MM_DLGR_NONE;
}
int mm_dlg_popup_pointer(mm_dlg *d, int kind, int x, int y)
{
    (void)x;
    ctl *k = find(d, d->pop_page, d->pop_id);
    if (!k) return MM_DLGR_POPUP_CLOSE;
    if (k->kind == K_DTP) return cal_pointer(d, k, kind, x, y, CAL_W, CAL_H);
    int sb = k->nitems > d->pop_rows, bw = 18;
    int track = d->pop_rows * 13 - 34, th = sb ? (track * d->pop_rows / k->nitems < 8 ? 8 : track * d->pop_rows / k->nitems) : 0;
    int range = k->nitems - d->pop_rows, ty = sb ? 18 + (track - th) * d->pop_top / range : 0;
    if (d->pop_drag) {
        if (kind == MM_PTR_UP || kind == MM_PTR_LEAVE) { d->pop_drag = 0; return MM_DLGR_REDRAW; }
        if (kind == MM_PTR_MOTION && track > th) {
            int top = ((y - d->pop_drag_off - 18) * range * 2 + (track - th)) / (2 * (track - th));
            if (top > range) top = range;
            if (top < 0) top = 0;
            if (top != d->pop_top) { d->pop_top = top; return MM_DLGR_REDRAW; }
        }
        return MM_DLGR_NONE;
    }
    if (sb && x >= k->w - bw) {
        if (kind == MM_PTR_DOWN && y >= ty && y < ty + th) { d->pop_drag = 1; d->pop_drag_off = y - ty; return MM_DLGR_REDRAW; }
        if (kind == MM_PTR_DOWN) {
            int h = d->pop_rows * 13 + 2, step = y < 18 ? -1 : y >= h - 18 ? 1 : y < h / 2 ? -d->pop_rows : d->pop_rows;
            d->pop_top += step;
            if (d->pop_top > k->nitems - d->pop_rows) d->pop_top = k->nitems - d->pop_rows;
            if (d->pop_top < 0) d->pop_top = 0;
            return MM_DLGR_REDRAW;
        }
        return MM_DLGR_NONE;
    }
    int i = (y - 1) / 13 + d->pop_top;
    if (kind == MM_PTR_MOTION) {
        if (i >= 0 && i < k->nitems && i != d->pop_hover) { d->pop_hover = i; return MM_DLGR_REDRAW; }
        return MM_DLGR_NONE;
    }
    if (kind == MM_PTR_UP && i >= 0 && i < k->nitems) {
        int changed = k->sel != i;
        k->sel = i;
        if ((k->t->style & 3) == 2) { snprintf(k->text, sizeof k->text, "%s", k->items[i]); k->cpos = 0; k->escr = 0; }
        d->pop_id = -2;
        if (changed) { d->dirty = 1; d->cmd_page = d->pop_page; d->cmd_id = k->t->id; }
        return MM_DLGR_REDRAW | MM_DLGR_POPUP_CLOSE | (changed ? MM_DLGR_CHANGED | MM_DLGR_COMMAND : 0);
    }
    return MM_DLGR_NONE;
}
void mm_dlg_popup_dismissed(mm_dlg *d) { d->pop_id = -2; d->pop_drag = 0; }
int mm_dlg_has(const mm_dlg *d, int page, int id) { return find(d, page, id) != NULL; }
int mm_dlg_check(const mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->check : 0; }
void mm_dlg_set_check(mm_dlg *d, int page, int id, int on)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    if (c->kind == K_RADIO && on) radio_set(&d->p[page], c); else c->check = on;
}
const char *mm_dlg_text(const mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->text : ""; }
void mm_dlg_set_text(mm_dlg *d, int page, int id, const char *s)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    snprintf(c->text, sizeof c->text, "%s", s);
    c->etop = 0; c->cpos = 0; c->escr = 0;
    if (c->kind == K_COMBO && (c->t->style & 3) == 2) {
        c->sel = -1;
        for (int i = 0; i < c->nitems; i++) if (!strcasecmp(c->items[i], s)) { c->sel = i; break; }
    }
}
void mm_dlg_combo_clear(mm_dlg *d, int page, int id)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    for (int i = 0; i < c->nitems; i++) free(c->items[i]);
    free(c->items); c->items = NULL; c->nitems = 0; c->sel = -1;
}
void mm_dlg_combo_add(mm_dlg *d, int page, int id, const char *s)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    c->items = realloc(c->items, (size_t)(c->nitems + 1) * sizeof *c->items);
    c->items[c->nitems++] = strdup(s);
}
int mm_dlg_combo_sel(const mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->sel : -1; }
void mm_dlg_combo_set_sel(mm_dlg *d, int page, int id, int sel)
{
    ctl *c = find(d, page, id);
    if (!c) return;
    c->sel = sel < c->nitems ? sel : -1;
    if ((c->t->style & 3) == 2) { snprintf(c->text, sizeof c->text, "%s", c->sel >= 0 ? c->items[c->sel] : ""); c->cpos = 0; c->escr = 0; }
}
int mm_dlg_track(const mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->tpos : 0; }
void mm_dlg_set_track(mm_dlg *d, int page, int id, int pos, int min, int max)
{
    ctl *c = find(d, page, id);
    if (c) { c->tmin = min; c->tmax = max; c->tpos = pos; }
}
void mm_dlg_enable(mm_dlg *d, int page, int id, int on) { ctl *c = find(d, page, id); if (c) c->enabled = on; }
int mm_dlg_is_enabled(const mm_dlg *d, int page, int id) { ctl *c = find((mm_dlg *)d, page, id); return c ? c->enabled : -1; }
void mm_dlg_set_dirty(mm_dlg *d, int dirty) { d->dirty = dirty; }
int mm_dlg_kind(const mm_dlg *d, int page, int id) { ctl *c = find(d, page, id); return c ? c->kind : -1; }
void mm_dlg_set_page(mm_dlg *d, int page) { if (page >= 0 && page < d->np) d->cur = page; }
int mm_dlg_add_tool_button(mm_dlg *d, int pi, int id, int x, int y, int w, int h, const mm_canvas *bmp)
{
    if (!d || pi < 0 || pi >= d->np || !bmp) return -1;
    page *pg = &d->p[pi];
    ctl *nc = realloc(pg->c, (size_t)(pg->n + 1) * sizeof *nc);
    if (!nc) return -1;
    pg->c = nc;
    ctl *c = &pg->c[pg->n];
    memset(c, 0, sizeof *c);
    tctl *t = calloc(1, sizeof *t);
    snprintf(t->cls, sizeof t->cls, "Static");
    t->id = id; t->style = 0x5000000e; t->text = strdup("");
    c->t = t; c->own_t = t; c->kind = K_STATIC;
    c->x = x; c->y = y; c->w = w; c->h = h;
    c->enabled = c->visible = 1; c->sel = -1; c->clickable = 1; c->natural = 1;
    c->img = calloc(1, sizeof *c->img);
    if (mm_canvas_init(c->img, w, h)) { free(c->img); c->img = NULL; free(t->text); free(t); return -1; }
    mm_fill(c->img, (mm_rect){ 0, 0, w, h }, FACE);
    int ox = (w - bmp->w) / 2, oy = (h - bmp->h) / 2;
    for (int yy = 0; yy < bmp->h; yy++)
        for (int xx = 0; xx < bmp->w; xx++) {
            uint32_t p = bmp->px[yy * bmp->stride + xx];
            if ((p & 0xffffff) == 0xc0c0c0) continue;
            int dx = ox + xx, dy = oy + yy;
            if (dx >= 0 && dy >= 0 && dx < w && dy < h) c->img->px[dy * c->img->stride + dx] = p | 0xff000000u;
        }
    pg->n++;
    return 0;
}
void mm_dlg_list_set_current(mm_dlg *d, int page, int id, int i)
{
    ctl *c = find(d, page, id);
    if (!c || i < 0 || i >= c->nitems) return;
    c->lcur = i; c->anchor = i;
    int vis = (c->h - 4) / row_h(c);
    if (vis < 1) vis = 1;
    if (i < c->top) c->top = i;
    if (i >= c->top + vis) c->top = i - vis + 1;
}
void mm_dlg_set_title(mm_dlg *d, const char *title) { snprintf(d->title, sizeof d->title, "%s", title ? title : ""); }
void mm_dlg_draw_caption(mm_canvas *c, const char *title, int active)
{
    int r0 = active ? 10 : 128, g0 = active ? 36 : 128, b0 = active ? 106 : 128;
    int r1 = active ? 166 : 192, g1 = active ? 202 : 192, b1 = active ? 240 : 192;
    for (int x = 0; x < c->w; x++) {
        int d = c->w > 1 ? c->w - 1 : 1;
        uint32_t col = mm_rgb(r0 + (r1 - r0) * x / d, g0 + (g1 - g0) * x / d, b0 + (b1 - b0) * x / d);
        for (int y = 0; y < c->h; y++) c->px[y * c->stride + x] = col;
    }
    mm_text_draw(c, dfont(), title ? title : "", (mm_rect){ 4, (c->h - 13) / 2, c->w - 28, 13 }, MM_ALIGN_LEFT,
                 active ? mm_rgb(255, 255, 255) : mm_rgb(212, 208, 200));
    mm_rect b = { c->w - 18, (c->h - 14) / 2, 16, 14 };
    mm_fill(c, b, FACE);
    hline(c, b.x, b.y, b.w, mm_rgb(255, 255, 255)); vline(c, b.x, b.y, b.h, mm_rgb(255, 255, 255));
    hline(c, b.x, b.y + b.h - 1, b.w, mm_rgb(64, 64, 64)); vline(c, b.x + b.w - 1, b.y, b.h, mm_rgb(64, 64, 64));
    for (int i = 0; i < 6; i++) {
        int x0 = b.x + 4 + i, y0 = b.y + 3 + i;
        for (int t = 0; t < 2; t++) {
            c->px[(y0) * c->stride + x0 + t] = 0xff000000u;
            c->px[(y0) * c->stride + (b.x + 11 - i) + t - 1] = 0xff000000u;
        }
    }
}
