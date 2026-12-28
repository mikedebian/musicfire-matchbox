#include "welcome.h"
#include "../gfx/text.h"
#include "../gfx/image.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
typedef struct node {
    char tag[12];
    char *attr, *text;
    struct node *kid, *last, *next, *up;
} node;
typedef struct { int kind; int x, y, w, h; uint32_t color; char font[160]; char *text; const mm_canvas *img;
                 int link, asc; } item;
typedef struct { char href[128]; } link_t;
typedef struct { char name[96]; mm_canvas c; int ok; mm_canvas *fr; int *dl, nfr, period; } img_t;
struct mm_gs_doc {
    node *root;
    node *note;
    char title[128];
    char css[1024];
    int fly[4][3], nfly;
    item *it; int nit, cap;
    link_t *ln; int nln, lcap;
    char open[16][32]; int nopen;
    img_t img[32]; int nimg;
    uint32_t bg; int scroll_always;
};
static node *mk(node *up, const char *tag)
{
    node *n = calloc(1, sizeof *n);
    snprintf(n->tag, sizeof n->tag, "%s", tag);
    n->up = up;
    if (up) { if (up->last) up->last->next = n; else up->kid = n; up->last = n; }
    return n;
}
static void free_tree(node *n)
{
    while (n) { node *nx = n->next; free_tree(n->kid); free(n->attr); free(n->text); free(n); n = nx; }
}
static int is(const node *n, const char *t) { return n && !strcmp(n->tag, t); }
static int is_void(const char *t) { return !strcmp(t, "img") || !strcmp(t, "br") || !strcmp(t, "meta") || !strcmp(t, "link") || !strcmp(t, "hr") || !strcmp(t, "base"); }
static int is_block(const char *t)
{
    static const char *b[] = { "p", "h1", "h2", "h3", "div", "center", "table", "ol", "ul", "li", "blockquote", "body", NULL };
    for (int i = 0; b[i]; i++) if (!strcmp(t, b[i])) return 1;
    return 0;
}
static int attr(const node *n, const char *name, char *out, size_t on)
{
    if (!n || !n->attr) return 0;
    size_t nl = strlen(name);
    for (const char *p = n->attr; *p; p++) {
        if (strncasecmp(p, name, nl) || (p > n->attr && (isalnum((unsigned char)p[-1]) || p[-1] == '-'))) continue;
        const char *q = p + nl;
        while (*q == ' ') q++;
        if (*q != '=') continue;
        q++;
        while (*q == ' ') q++;
        char end = (*q == '"' || *q == '\'') ? *q++ : 0;
        size_t k = 0;
        while (*q && (end ? *q != end : (*q != ' ' && *q != '>')) && k + 1 < on) out[k++] = *q++;
        out[k] = 0;
        return 1;
    }
    return 0;
}
static void entity(const char **pp, char *o, size_t *k, size_t cap)
{
    static const struct { const char *e; const char *u; } ent[] = {
        { "nbsp;", "\xc2\xa0" }, { "amp;", "&" }, { "lt;", "<" }, { "gt;", ">" }, { "quot;", "\"" },
        { "copy;", "\xc2\xa9" }, { "reg;", "\xc2\xae" }, { "trade;", "\xe2\x84\xa2" }, { NULL, NULL } };
    const char *p = *pp + 1;
    for (int i = 0; ent[i].e; i++) {
        size_t l = strlen(ent[i].e);
        if (!strncasecmp(p, ent[i].e, l)) {
            for (const char *u = ent[i].u; *u && *k + 1 < cap; u++) o[(*k)++] = *u;
            *pp = p + l; return;
        }
    }
    if (*p == '#') {
        int c = atoi(p + 1);
        const char *e = strchr(p, ';');
        if (c > 0 && e && e - p < 8) {
            if (c < 0x80) o[(*k)++] = (char)c;
            else if (*k + 2 < cap) { o[(*k)++] = (char)(0xc0 | c >> 6); o[(*k)++] = (char)(0x80 | (c & 0x3f)); }
            *pp = e + 1; return;
        }
    }
    o[(*k)++] = '&'; *pp = p;
}
static node *open_up(node *cur, const char *t, const char *const *stop)
{
    for (node *n = cur; n && n->up; n = n->up) {
        if (!strcmp(n->tag, t)) return n;
        for (int i = 0; stop[i]; i++) if (!strcmp(n->tag, stop[i])) return NULL;
    }
    return NULL;
}
static node *parse(const char *s, char *title, size_t tn, char *css, size_t cn)
{
    node *root = mk(NULL, "root"), *cur = root;
    static const char *const scope_p[] = { "td", "li", "body", "div", "blockquote", "center", "table", NULL };
    static const char *const scope_td[] = { "table", NULL };
    static const char *const scope_li[] = { "ol", "ul", NULL };
    const char *p = s;
    while (*p) {
        if (*p == '<') {
            if (!strncmp(p, "<!--", 4)) { const char *e = strstr(p, "-->"); p = e ? e + 3 : p + strlen(p); continue; }
            const char *e = strchr(p, '>');
            if (!e) break;
            int close = p[1] == '/';
            const char *q = p + 1 + close;
            char t[12]; int k = 0;
            while (isalnum((unsigned char)*q) && k < 11) t[k++] = (char)tolower((unsigned char)*q++);
            t[k] = 0;
            if (!k) { p = e + 1; continue; }
            if (!close && (!strcmp(t, "script") || !strcmp(t, "style") || !strcmp(t, "title"))) {
                char endtag[16]; snprintf(endtag, sizeof endtag, "</%s", t);
                const char *x = e + 1, *y = strcasestr(x, endtag);
                if (!y) break;
                if (!strcmp(t, "title")) { size_t l = (size_t)(y - x) < tn - 1 ? (size_t)(y - x) : tn - 1; memcpy(title, x, l); title[l] = 0; }
                if (!strcmp(t, "style")) { size_t o = strlen(css), l = (size_t)(y - x); if (o + l >= cn) l = cn - o - 1; memcpy(css + o, x, l); css[o + l] = 0; }
                const char *z = strchr(y, '>'); p = z ? z + 1 : y + strlen(y);
                continue;
            }
            if (close) {
                for (node *n = cur; n && n != root; n = n->up)
                    if (!strcmp(n->tag, t)) { cur = n->up; break; }
                p = e + 1;
                continue;
            }
            if (!strcmp(t, "p") || !strcmp(t, "h1") || !strcmp(t, "ol") || !strcmp(t, "ul") || !strcmp(t, "blockquote")) {
                node *o = open_up(cur, "p", scope_p);
                if (o) cur = o->up;
            }
            if (!strcmp(t, "p") || !strcmp(t, "ol") || !strcmp(t, "ul") || !strcmp(t, "table") || !strcmp(t, "center")
                || !strcmp(t, "blockquote") || !strcmp(t, "div") || !strcmp(t, "h1")) {
                static const char *const scope_h[] = { "td", "li", "body", NULL };
                node *o = open_up(cur, "h1", scope_h);
                if (o) cur = o->up;
            }
            if (!strcmp(t, "td") || !strcmp(t, "th")) { node *o = open_up(cur, "td", scope_td); if (o) cur = o->up; }
            if (!strcmp(t, "tr")) { node *o = open_up(cur, "tr", scope_td); if (o) cur = o->up; }
            if (!strcmp(t, "li")) { node *o = open_up(cur, "li", scope_li); if (o) cur = o->up; }
            node *n = mk(cur, t);
            if (q < e) n->attr = strndup(q, (size_t)(e - q));
            if (!is_void(t) && e[-1] != '/') cur = n;
            p = e + 1;
            continue;
        }
        const char *e = strchr(p, '<');
        size_t n = e ? (size_t)(e - p) : strlen(p), k = 0;
        char *o = malloc(n * 3 + 1);
        for (const char *x = p; x < p + n;) {
            if (*x == '&') entity(&x, o, &k, n * 3);
            else if (*x == '\r' || *x == '\n' || *x == '\t') { o[k++] = ' '; x++; }
            else o[k++] = *x++;
        }
        o[k] = 0;
        node *tx = mk(cur, ""); tx->text = o;
        p += n;
    }
    return root;
}
typedef struct {
    char face[128]; int px, bold, italic, under;
    uint32_t color; int align;
    int link;
    int has_bg; uint32_t bg;
} sty;
static uint32_t parse_color(const char *v, uint32_t def)
{
    static const struct { const char *n; uint32_t c; } nm[] = {
        { "black", 0x000000 }, { "white", 0xffffff }, { "red", 0xff0000 }, { "green", 0x008000 }, { "blue", 0x0000ff },
        { "navy", 0x000080 }, { "maroon", 0x800000 }, { "purple", 0x800080 }, { "gray", 0x808080 }, { "silver", 0xc0c0c0 },
        { "yellow", 0xffff00 }, { "olive", 0x808000 }, { "teal", 0x008080 }, { "aqua", 0x00ffff }, { "lime", 0x00ff00 },
        { "fuchsia", 0xff00ff }, { NULL, 0 } };
    while (*v == ' ') v++;
    if (*v == '#') return (uint32_t)strtoul(v + 1, NULL, 16) & 0xffffff;
    for (int i = 0; nm[i].n; i++) if (!strncasecmp(v, nm[i].n, strlen(nm[i].n))) return nm[i].c;
    return def;
}
static int font_size_px(int n) { static const int px[] = { 11, 11, 13, 16, 18, 24, 32, 48 }; return px[n < 1 ? 1 : n > 7 ? 7 : n]; }
static int pt_px(double pt) { return (int)(pt * 96 / 72 + 0.5); }
static void family_list(char *out, size_t on, const char *v)
{
    size_t n = 0;
    for (const char *q = v; *q && n < on - 1; q++) {
        if (*q == '"' || *q == '\'') continue;
        if (*q == ',') { while (n && out[n - 1] == ' ') n--; out[n++] = '|'; while (q[1] == ' ') q++; continue; }
        out[n++] = *q;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}
static void apply_css(sty *s, const char *css, int *mt, int *mb, int *hidden)
{
    char buf[512];
    snprintf(buf, sizeof buf, "%s", css);
    char *save = NULL;
    for (char *d = strtok_r(buf, ";", &save); d; d = strtok_r(NULL, ";", &save)) {
        char *c = strchr(d, ':');
        if (!c) continue;
        *c = 0;
        char *k = d, *v = c + 1;
        while (*k == ' ') k++;
        while (*v == ' ') v++;
        char *ke = k + strlen(k); while (ke > k && ke[-1] == ' ') *--ke = 0;
        if (!strcasecmp(k, "font-family")) family_list(s->face, sizeof s->face, v);
        else if (!strcasecmp(k, "font")) {
            char b2[200]; snprintf(b2, sizeof b2, "%s", v);
            char *q = b2;
            while (*q) {
                while (*q == ' ') q++;
                char *e = q; while (*e && *e != ' ') e++;
                char sv = *e; *e = 0;
                if (!strcasecmp(q, "italic") || !strcasecmp(q, "oblique")) s->italic = 1;
                else if (!strcasecmp(q, "bold") || !strcasecmp(q, "bolder")) s->bold = 1;
                else if (!strcasecmp(q, "normal")) ;
                else if (isdigit((unsigned char)*q)) { double x = atof(q); if (x > 0) s->px = strstr(q, "px") ? (int)x : pt_px(x); }
                else { *e = sv; family_list(s->face, sizeof s->face, q); break; }
                *e = sv; q = e;
            }
        }
        else if (!strcasecmp(k, "font-weight")) s->bold = !strncasecmp(v, "bold", 4);
        else if (!strcasecmp(k, "font-style")) s->italic = !strncasecmp(v, "italic", 6);
        else if (!strcasecmp(k, "font-size")) { double x = atof(v); if (x > 0) s->px = strstr(v, "px") ? (int)x : pt_px(x); }
        else if (!strcasecmp(k, "text-decoration")) s->under = strstr(v, "underline") != NULL;
        else if (!strcasecmp(k, "color")) s->color = parse_color(v, s->color);
        else if (!strcasecmp(k, "background-color")) { s->bg = parse_color(v, 0xffffff); s->has_bg = 1; }
        else if (!strcasecmp(k, "text-align")) s->align = !strncasecmp(v, "center", 6) ? 1 : !strncasecmp(v, "right", 5) ? 2 : 0;
        else if (!strcasecmp(k, "margin-top") && mt) *mt = pt_px(atof(v));
        else if (!strcasecmp(k, "margin-bottom") && mb) *mb = pt_px(atof(v));
        else if (!strcasecmp(k, "display") && hidden) *hidden = strstr(v, "none") != NULL;
    }
}
typedef struct {
    int kind; int w, h, asc; uint32_t color; char font[160]; char *text; const mm_canvas *img; int hs, vs, sp; int link, under;
} run;
typedef struct {
    mm_welcome *g; mm_gs_doc *d;
    run ln[256];
    int n, lw, x0, x1, align;
    int y;
    int pend;
    int cell_top;
    int meas;
    int strut_a, strut_d;
    int space;
} lay;
static void add_item(mm_gs_doc *d, item it)
{
    if (d->nit == d->cap) { d->cap = d->cap ? d->cap * 2 : 256; d->it = realloc(d->it, sizeof *d->it * (size_t)d->cap); }
    d->it[d->nit++] = it;
}
static void spec(const sty *s, char *b, size_t n)
{
    snprintf(b, n, "%s,%dpx,%s%s", s->face, s->px, s->bold ? "FW_BOLD" : "FW_NORMAL", s->italic ? ",ITALIC" : "");
}
static void line_box(const char *f, int *h, int *asc)
{
    int a = 0, de = 0;
    mm_text_metrics(mm_font_get(f), &a, &de);
    *asc = a; *h = a + de;
}
static int text_w(const char *f, const char *t) { mm_font *ft = mm_font_get(f); return ft ? mm_text_width(ft, t) : (int)strlen(t) * 7; }
static void flush_line(lay *L)
{
    if (!L->n) return;
    int asc = L->strut_a, desc = L->strut_d;
    L->strut_a = L->strut_d = 0;
    for (int i = 0; i < L->n; i++) {
        int a = L->ln[i].asc, de = L->ln[i].h - L->ln[i].asc;
        if (a > asc) asc = a;
        if (de > desc) desc = de;
    }
    if (L->cell_top) { L->pend = 0; L->cell_top = 0; }
    if (L->pend) { L->y += L->pend; L->pend = 0; }
    int x = L->align == 1 ? L->x0 + (L->x1 - L->x0 - L->lw) / 2 : L->align == 2 ? L->x1 - L->lw : L->x0;
    for (int i = 0; i < L->n; i++) {
        run *r = &L->ln[i];
        x += r->sp;
        item it = { 0 };
        it.link = r->link;
        if (r->kind == 2) {
            it.kind = 2; it.img = r->img;
            it.x = x + r->hs; it.w = r->w - 2 * r->hs; it.h = r->h - 2 * r->vs;
            it.y = L->y + asc - r->h + r->vs;
        } else {
            it.kind = 0; it.text = r->text; r->text = NULL; it.color = r->color;
            snprintf(it.font, sizeof it.font, "%s", r->font);
            it.x = x; it.y = L->y + asc - r->asc; it.w = r->w; it.h = r->h; it.asc = r->asc;
        }
        add_item(L->d, it);
        if (r->under && r->kind == 0) {
            item u = { 0 }; u.kind = 1; u.color = r->color; u.link = -1;
            int uw = r->w + (i + 1 < L->n && L->ln[i + 1].under && L->ln[i + 1].kind == 0 ? L->ln[i + 1].sp : 0);
            u.x = x; u.y = L->y + asc + 1; u.w = uw; u.h = 1;
            add_item(L->d, u);
        }
        x += r->w;
    }
    L->y += asc + desc;
    L->n = 0; L->lw = 0; L->space = 0;
}
static void put(lay *L, int kind, const char *text, const sty *s, const mm_canvas *img, int iw, int ih, int hs, int vs)
{
    char f[160];
    spec(s, f, sizeof f);
    int w, h, asc;
    if (kind == 2) { w = iw + 2 * hs; h = ih + 2 * vs; asc = h; }
    else { w = text_w(f, text); line_box(f, &h, &asc); }
    int sp = L->space && L->n ? text_w(f, " ") : 0;
    if (L->n && sp && L->lw + sp + w > L->x1 - L->x0) { flush_line(L); sp = 0; }
    if (L->n == 256) flush_line(L);
    run *r = &L->ln[L->n++];
    memset(r, 0, sizeof *r);
    r->kind = kind; r->w = w; r->h = h; r->asc = asc; r->sp = sp;
    r->color = s->color; snprintf(r->font, sizeof r->font, "%s", f);
    r->text = text ? strdup(text) : NULL; r->img = img; r->hs = hs; r->vs = vs;
    r->link = s->link; r->under = s->under;
    L->lw += sp + w;
    L->space = 0;
}
static const mm_canvas *image(mm_welcome *g, mm_gs_doc *d, const char *src)
{
    for (int i = 0; i < d->nimg; i++) if (!strcmp(d->img[i].name, src)) return d->img[i].ok ? &d->img[i].c : NULL;
    if (d->nimg == 32) return NULL;
    img_t *m = &d->img[d->nimg++];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%.95s", src);
    char p[800];
    snprintf(p, sizeof p, "%.511s/%.255s", g->dir, src);
    if (access(p, R_OK)) {
        DIR *dd = opendir(g->dir);
        struct dirent *e;
        while (dd && (e = readdir(dd))) if (!strcasecmp(e->d_name, src)) { snprintf(p, sizeof p, "%.511s/%.255s", g->dir, e->d_name); break; }
        if (dd) closedir(dd);
    }
    if (mm_image_load_anim(p, &m->fr, &m->dl, &m->nfr) == 0) {
        m->c = m->fr[0]; m->ok = 1;
        for (int k = 0; k < m->nfr; k++) { if (m->dl[k] < 10) m->dl[k] = 100; m->period += m->dl[k]; }
    } else m->ok = mm_image_load(p, &m->c) == 0;
    return m->ok ? &m->c : NULL;
}
static int new_link(mm_gs_doc *d, const char *href)
{
    if (d->nln == d->lcap) { d->lcap = d->lcap ? d->lcap * 2 : 32; d->ln = realloc(d->ln, sizeof *d->ln * (size_t)d->lcap); }
    snprintf(d->ln[d->nln].href, sizeof d->ln[d->nln].href, "%s", href);
    return d->nln++;
}
static int visited(const mm_welcome *g, const char *h)
{
    for (int i = 0; i < g->nvisited; i++) if (!strcasecmp(g->visited[i], h)) return 1;
    return 0;
}
static int is_open(const mm_gs_doc *d, const char *id)
{
    for (int i = 0; i < d->nopen; i++) if (!strcmp(d->open[i], id)) return 1;
    return 0;
}
static void block(lay *L, const node *n, sty s);
static void page_rules(const mm_gs_doc *d, const node *n, sty *s, int *mt, int *mb);
static void text_run(lay *L, const char *t, const sty *s)
{
    char w[256]; int k = 0;
    for (const char *p = t;; p++) {
        if (*p == ' ' || !*p) {
            if (k) { w[k] = 0; put(L, 0, w, s, NULL, 0, 0, 0, 0); k = 0; }
            if (!*p) break;
            L->space = 1;
            if (L->n) {
                char f[160]; int h, a;
                spec(s, f, sizeof f); line_box(f, &h, &a);
                if (a > L->strut_a) L->strut_a = a;
                if (h - a > L->strut_d) L->strut_d = h - a;
            }
        } else if (k < 255) w[k++] = *p;
    }
}
static void children(lay *L, const node *n, sty s)
{
    for (const node *c = n->kid; c; c = c->next) {
        if (!c->tag[0]) { text_run(L, c->text, &s); continue; }
        if (is_block(c->tag) || is(c, "table")) { block(L, c, s); continue; }
        sty t = s;
        char v[256];
        if (is(c, "br")) { if (!L->n) L->y += s.px * 115 / 100 + 1; flush_line(L); continue; }
        if (is(c, "img")) {
            if (!attr(c, "src", v, sizeof v)) continue;
            const mm_canvas *im = image(L->g, L->d, v);
            char a[32];
            int iw = attr(c, "width", a, sizeof a) ? atoi(a) : im ? im->w : 0;
            int ih = attr(c, "height", a, sizeof a) ? atoi(a) : im ? im->h : 0;
            int hs = attr(c, "hspace", a, sizeof a) ? atoi(a) : 0, vs = attr(c, "vspace", a, sizeof a) ? atoi(a) : 0;
            put(L, 2, NULL, &s, im, iw, ih, hs, vs);
            continue;
        }
        if (is(c, "b") || is(c, "strong")) t.bold = 1;
        else if (is(c, "i") || is(c, "em") || is(c, "cite") || is(c, "dfn")) t.italic = 1;
        else if (is(c, "u")) t.under = 1;
        else if (is(c, "font")) {
            if (attr(c, "face", v, sizeof v)) family_list(t.face, sizeof t.face, v);
            if (attr(c, "color", v, sizeof v)) t.color = parse_color(v, t.color);
            if (attr(c, "size", v, sizeof v)) t.px = font_size_px(v[0] == '+' ? 3 + atoi(v + 1) : v[0] == '-' ? 3 - atoi(v + 1) : atoi(v));
        } else if (is(c, "a") && attr(c, "href", v, sizeof v)) {
            char *hs = strchr(v, '#'); if (hs) *hs = 0;
            t.link = new_link(L->d, v); t.under = 1;
            t.color = visited(L->g, v) ? 0x800080 : 0x0000ff;
        }
        if (attr(c, "class", v, sizeof v) && (!strcasecmp(v, "dropspot") || !strcasecmp(v, "expandspot"))) t.color = 0x008000;
        if (attr(c, "onclick", v, sizeof v)) {
            char *a = strchr(v, '\''), *b = a ? strchr(a + 1, '\'') : NULL;
            if (a && b) { *b = 0; char h[40]; snprintf(h, sizeof h, "#%.30s", a + 1); t.link = new_link(L->d, h); }
        }
        page_rules(L->d, c, &t, NULL, NULL);
        if (attr(c, "style", v, sizeof v)) apply_css(&t, v, NULL, NULL, NULL);
        children(L, c, t);
    }
}
static void css_rule(const char *css, const char *sel, sty *s, int *mt, int *mb)
{
    size_t n = strlen(sel);
    for (const char *b = strcasestr(css, sel); b; b = strcasestr(b + 1, sel)) {
        int lb = b == css || !(isalnum((unsigned char)b[-1]) || b[-1] == '-' || b[-1] == '.' || b[-1] == '_');
        const char *q = b + n; while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
        if (!lb || *q != '{') continue;
        const char *e = strchr(q, '}');
        if (!e) return;
        char r[512]; size_t l = (size_t)(e - q - 1) < sizeof r - 1 ? (size_t)(e - q - 1) : sizeof r - 1;
        memcpy(r, q + 1, l); r[l] = 0;
        for (char *c = r; *c; c++) if (*c == '\n' || *c == '\r' || *c == '\t') *c = ' ';
        apply_css(s, r, mt, mb, NULL);
        return;
    }
}
static void page_rules(const mm_gs_doc *d, const node *n, sty *s, int *mt, int *mb)
{
    char sel[40], v[32];
    snprintf(sel, sizeof sel, "%s", n->tag);
    for (char *c = sel; *c; c++) *c = (char)toupper((unsigned char)*c);
    css_rule(d->css, sel, s, mt, mb);
    if (attr(n, "class", v, sizeof v)) { snprintf(sel, sizeof sel, ".%s", v); css_rule(d->css, sel, s, mt, mb); }
}
#define IE_PM 19
static void margin(lay *L, int m) { if (m > L->pend) L->pend = m; }
static void children(lay *L, const node *n, sty s);
static void measure(lay *L, const node *cell, sty cs, int *minw, int *maxw)
{
    mm_gs_doc *d = L->d;
    int nit = d->nit, nln = d->nln, nfly = d->nfly;
    for (int pass = 0; pass < 2; pass++) {
        lay *C = calloc(1, sizeof *C);
        C->g = L->g; C->d = d; C->meas = 1; C->cell_top = 1; C->align = 0;
        C->x0 = 0; C->x1 = pass ? 100000 : 1;
        children(C, cell, cs);
        flush_line(C);
        free(C);
        int w = 0;
        for (int k = nit; k < d->nit; k++) { int r = d->it[k].x + d->it[k].w; if (r > w) w = r; free(d->it[k].text); }
        d->nit = nit; d->nln = nln; d->nfly = nfly;
        if (pass) *maxw = w; else *minw = w;
    }
    if (*maxw < *minw) *maxw = *minw;
}
static int row_widths(const node *const *cells, int nc, int inner, const int *mn, const int *mx, int *cw)
{
    char v[64];
    int used = 0, smin = 0, smax = 0, nauto = 0;
    for (int i = 0; i < nc; i++) {
        cw[i] = -1;
        if (attr(cells[i], "width", v, sizeof v)) {
            cw[i] = strchr(v, '%') ? inner * atoi(v) / 100 : atoi(v);
            if (cw[i] < mn[i]) cw[i] = mn[i];
            used += cw[i];
        } else { nauto++; smin += mn[i]; smax += mx[i]; }
    }
    int R = inner - used;
    if (!nauto) {
        if (used > 0 && used != inner && used < inner) { int acc = 0; for (int i = 0; i < nc; i++) { cw[i] = i + 1 < nc ? cw[i] * inner / used : inner - acc; acc += cw[i]; } }
        return used > inner ? used : inner;
    }
    int acc = 0, k = 0;
    for (int i = 0; i < nc; i++) {
        if (cw[i] >= 0) continue;
        k++;
        if (smax <= R) cw[i] = mx[i] + (smax ? (R - smax) * mx[i] / smax : (R - smax) / nauto);
        else if (smin <= R) cw[i] = mn[i] + (smax > smin ? (R - smin) * (mx[i] - mn[i]) / (smax - smin) : 0);
        else cw[i] = mn[i];
        if (k == nauto && smin <= R) cw[i] = R - acc;
        acc += cw[i];
    }
    return smin <= R ? inner : used + smin;
}
static void table(lay *L, const node *n, sty s)
{
    char v[64];
    int avail = L->x1 - L->x0, tw = avail;
    if (attr(n, "width", v, sizeof v)) {
        if (!strchr(v, '%')) tw = atoi(v);
        else { tw = L->meas && avail > 20000 ? 0 : avail * atoi(v) / 100; if (tw > avail) tw = avail; }
    } else if (L->meas && avail > 20000) tw = 0;
    int pad = attr(n, "cellpadding", v, sizeof v) ? atoi(v) : 1, spc = attr(n, "cellspacing", v, sizeof v) ? atoi(v) : 2;
    int tbg = attr(n, "bgcolor", v, sizeof v) ? (int)parse_color(v, 0xffffff) : -1;
    flush_line(L);
    if (L->cell_top) { L->pend = 0; L->cell_top = 0; }
    if (L->pend) { L->y += L->pend; L->pend = 0; }
    const node *rows[64]; int nr = 0;
    for (const node *r = n->kid; r && nr < 64; r = r->next) {
        if (is(r, "tr")) rows[nr++] = r;
        else if (is(r, "tbody")) for (const node *q = r->kid; q && nr < 64; q = q->next) if (is(q, "tr")) rows[nr++] = q;
    }
    static int mn[64][16], mx[64][16];
    const node *cells[64][16]; int ncs[64];
    int depth_ok = 1;
    for (int ri = 0; ri < nr; ri++) {
        int nc = 0;
        for (const node *c = rows[ri]->kid; c && nc < 16; c = c->next) if (is(c, "td") || is(c, "th")) cells[ri][nc++] = c;
        ncs[ri] = nc;
    }
    int mnl[64][16], mxl[64][16];
    for (int ri = 0; ri < nr; ri++) {
        int nc = ncs[ri];
        for (int i = 0; i < nc; i++) {
            mnl[ri][i] = mxl[ri][i] = 0;
            if ((nc > 1 || tw == 0) && !attr(cells[ri][i], "width", v, sizeof v) && depth_ok) {
                int a, b; measure(L, cells[ri][i], s, &a, &b);
                mnl[ri][i] = a + 2 * pad; mxl[ri][i] = b + 2 * pad;
            }
        }
        if (!nc) continue;
        int cw[16];
        int need = row_widths(cells[ri], nc, tw - spc * (nc + 1), mnl[ri], mxl[ri], cw) + spc * (nc + 1);
        if (tw == 0 && nc) { int sm = 0; for (int i = 0; i < nc; i++) sm += mxl[ri][i]; need = sm + spc * (nc + 1); }
        if (need > tw) tw = need;
    }
    (void)mn; (void)mx;
    int tx = s.align == 1 ? L->x0 + (avail - tw) / 2 : s.align == 2 ? L->x1 - tw : L->x0;
    if (tx < L->x0) tx = L->x0;
    int ty = L->y, tbgi = -1;
    if (tbg >= 0) { item it = { 0 }; it.kind = 1; it.color = (uint32_t)tbg; it.link = -1; it.x = tx; it.y = ty; it.w = tw; tbgi = L->d->nit; add_item(L->d, it); }
    int y = L->y + spc;
    for (int ri = 0; ri < nr; ri++) {
        int nc = ncs[ri];
        const node *const *cl = cells[ri];
        if (!nc) continue;
        int cw[16];
        int inner = tw - spc * (nc + 1);
        row_widths(cl, nc, inner, mnl[ri], mxl[ri], cw);
        int rh = attr(rows[ri], "height", v, sizeof v) ? atoi(v) : 0, first[16], last[16], ch[16], bgi[16];
        int cx = tx + spc;
        for (int i = 0; i < nc; i++) {
            sty cs = s; cs.align = 0;
            if (attr(cl[i], "align", v, sizeof v)) cs.align = !strcasecmp(v, "center") ? 1 : !strcasecmp(v, "right") ? 2 : 0;
            bgi[i] = -1;
            int has = 0; uint32_t bgc = 0;
            sty cb = s; cb.has_bg = 0;
            if (attr(cl[i], "bgcolor", v, sizeof v)) { has = 1; bgc = parse_color(v, 0xffffff); }
            else if (page_rules(L->d, cl[i], &cb, NULL, NULL), cb.has_bg) { has = 1; bgc = cb.bg; }
            else if (attr(rows[ri], "bgcolor", v, sizeof v)) { has = 1; bgc = parse_color(v, 0xffffff); }
            else { cb.has_bg = 0; page_rules(L->d, rows[ri], &cb, NULL, NULL); if (cb.has_bg) { has = 1; bgc = cb.bg; } }
            if (has) {
                item it = { 0 }; it.kind = 1; it.color = bgc; it.link = -1; it.x = cx; it.y = y; it.w = cw[i];
                bgi[i] = L->d->nit; add_item(L->d, it);
            }
            if (attr(cl[i], "background", v, sizeof v)) {
                const mm_canvas *im = L->meas ? NULL : image(L->g, L->d, v);
                if (im) {
                    item it = { 0 }; it.kind = 3; it.img = im; it.link = -1; it.x = cx; it.y = y; it.w = cw[i];
                    if (bgi[i] < 0) bgi[i] = L->d->nit;
                    add_item(L->d, it);
                }
            }
            first[i] = L->d->nit;
            lay *C = calloc(1, sizeof *C);
            C->g = L->g; C->d = L->d; C->meas = L->meas; C->x0 = cx + pad; C->x1 = cx + cw[i] - pad;
            C->y = y + pad; C->align = cs.align; C->cell_top = 1;
            children(C, cl[i], cs);
            flush_line(C);
            ch[i] = C->y - y + pad;
            free(C);
            last[i] = L->d->nit;
            if (attr(cl[i], "height", v, sizeof v) && atoi(v) > ch[i] && !strchr(v, '%')) ch[i] = atoi(v);
            if (ch[i] > rh) rh = ch[i];
            cx += cw[i] + spc;
        }
        for (int i = 0; i < nc; i++) {
            int dy = (rh - ch[i]) / 2;
            if (attr(cl[i], "valign", v, sizeof v)) dy = !strcasecmp(v, "bottom") ? rh - ch[i] : !strcasecmp(v, "top") ? 0 : (rh - ch[i]) / 2;
            for (int k = first[i]; k < last[i]; k++) L->d->it[k].y += dy;
            if (bgi[i] >= 0) for (int k = bgi[i]; k < first[i]; k++) L->d->it[k].h = rh;
        }
        y += rh + spc;
    }
    if (tbgi >= 0) L->d->it[tbgi].h = y - ty;
    L->y = y;
    if (L->meas && tx + tw > L->x0) {
        item it = { 0 }; it.kind = 1; it.link = -1; it.x = tx; it.y = ty; it.w = tw; it.h = 0; add_item(L->d, it);
    }
}
static void block(lay *L, const node *n, sty s)
{
    char v[256];
    int mt = 0, mb = 0, hidden = 0, indent = 0;
    sty t = s;
    if (is(n, "p")) mt = mb = IE_PM;
    else if (is(n, "h1")) { t.px = s.px * 2; t.bold = 1; mt = mb = t.px * 67 / 100; }
    else if (is(n, "ol") || is(n, "ul")) { indent = 40; if (!is(n->up, "li")) mt = mb = IE_PM; }
    else if (is(n, "blockquote")) { indent = 40; mt = mb = IE_PM; }
    else if (is(n, "center")) t.align = 1;
    if (attr(n, "align", v, sizeof v) && !is(n, "table")) t.align = !strcasecmp(v, "center") ? 1 : !strcasecmp(v, "right") ? 2 : 0;
    page_rules(L->d, n, &t, &mt, &mb);
    if (attr(n, "style", v, sizeof v)) apply_css(&t, v, &mt, &mb, &hidden);
    if (is(n, "div") && attr(n, "id", v, sizeof v)) {
        char cls[32];
        if (attr(n, "class", cls, sizeof cls) && !strcasecmp(cls, "droptext")) hidden = !is_open(L->d, v);
    }
    if (hidden) return;
    flush_line(L);
    margin(L, mt);
    int fly = -1;
    if (is(n, "div") && attr(n, "bsscanimationtype", v, sizeof v) && !strcasecmp(v, "FlyInFromRight") && L->d->nfly < 4) {
        fly = L->d->nfly++;
        L->d->fly[fly][0] = L->d->nit;
        L->d->fly[fly][2] = attr(n, "bsscduration", v, sizeof v) && atoi(v) > 0 ? atoi(v) : 1000;
    }
    if (is(n, "table")) { table(L, n, s); return; }
    int x0 = L->x0, x1 = L->x1, al = L->align;
    L->x0 += indent; if (is(n, "blockquote")) L->x1 -= 40;
    L->align = t.align;
    if (is(n, "ol") || is(n, "ul")) {
        char type[8] = "1";
        int num = attr(n, "start", v, sizeof v) ? atoi(v) : 1;
        if (attr(n, "type", v, sizeof v)) snprintf(type, sizeof type, "%.7s", v);
        for (const node *c = n->kid; c; c = c->next) {
            if (!is(c, "li")) { if (c->tag[0]) block(L, c, t); continue; }
            flush_line(L);
            int first_item = L->d->nit;
            static const char disc_f[] = "Times New Roman,16px,FW_NORMAL";
            int da = 0, dh = 0;
            if (is(n, "ul")) { line_box(disc_f, &dh, &da); L->strut_a = da; L->strut_d = dh - da; }
            block(L, c, t);
            char mk_[16];
            if (is(n, "ul")) snprintf(mk_, sizeof mk_, "\xe2\x80\xa2");
            else if (type[0] == 'I' || type[0] == 'i') {
                static const char *ro[] = { "", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X" };
                snprintf(mk_, sizeof mk_, "%s.", num >= 1 && num <= 10 ? ro[num] : "X");
                if (type[0] == 'i') for (char *q = mk_; *q; q++) *q = (char)tolower((unsigned char)*q);
            } else if (type[0] == 'a' || type[0] == 'A') snprintf(mk_, sizeof mk_, "%c.", (type[0] == 'a' ? 'a' : 'A') + (num - 1) % 26);
            else snprintf(mk_, sizeof mk_, "%d.", num);
            num++;
            item it = { 0 }; it.kind = 0; it.link = -1; it.color = t.color;
            spec(&t, it.font, sizeof it.font);
            { int a_; spec(&t, it.font, sizeof it.font); line_box(it.font, &it.h, &a_); it.asc = a_; } it.y = L->y;
            for (int k = first_item; k < L->d->nit; k++)
                if (L->d->it[k].kind == 0) { it.y = L->d->it[k].y; it.h = L->d->it[k].h; it.asc = L->d->it[k].asc; it.color = L->d->it[k].color; snprintf(it.font, sizeof it.font, "%s", L->d->it[k].font); break; }
            if (is(n, "ul")) { int base = it.y + it.asc; it.asc = da; it.h = dh; it.y = base - da; it.color = t.color; snprintf(it.font, sizeof it.font, "%s", disc_f); }
            int w = text_w(it.font, mk_);
            it.text = strdup(mk_); it.x = L->x0 - 8 - w; it.w = w;
            add_item(L->d, it);
        }
    } else children(L, n, t);
    flush_line(L);
    if (fly >= 0) L->d->fly[fly][1] = L->d->nit;
    L->x0 = x0; L->x1 = x1; L->align = al;
    margin(L, mb);
}
static void layout(mm_welcome *g, int width)
{
    mm_gs_doc *d = g->doc;
    for (int i = 0; i < d->nit; i++) free(d->it[i].text);
    d->nit = 0; d->nln = 0; d->nfly = 0;
    lay *L = calloc(1, sizeof *L);
    L->g = g; L->d = d;
    sty s = { "Times New Roman", 16, 0, 0, 0, 0x000000, 0, -1, 0, 0 };
    node *body = NULL;
    for (node *n = d->root->kid; n && !body; n = n->next) {
        if (is(n, "body")) body = n;
        else if (is(n, "html")) for (node *m = n->kid; m; m = m->next) if (is(m, "body")) { body = m; break; }
    }
    if (body) page_rules(d, body, &s, NULL, NULL);
    else css_rule(d->css, "BODY", &s, NULL, NULL);
    char v[32];
    int mx = 10, my = 15;
    if (body && (attr(body, "marginwidth", v, sizeof v) || attr(body, "leftmargin", v, sizeof v))) mx = atoi(v);
    if (body && (attr(body, "marginheight", v, sizeof v) || attr(body, "topmargin", v, sizeof v))) my = atoi(v);
    d->bg = s.has_bg ? s.bg : 0xffffff;
    if (body && attr(body, "bgcolor", v, sizeof v)) d->bg = parse_color(v, 0xffffff);
    d->scroll_always = !(body && attr(body, "scroll", v, sizeof v) && (!strcasecmp(v, "auto") || !strcasecmp(v, "no")));
    s.has_bg = 0;
    L->x0 = mx; L->x1 = width - mx; L->y = my;
    L->cell_top = 1;
    children(L, body ? body : d->root, s);
    flush_line(L);
    if (d->note) {
        margin(L, 13);
        node *nb = NULL;
        for (node *n = d->note->kid; n && !nb; n = n->next) {
            if (is(n, "body")) nb = n;
            else if (is(n, "html")) for (node *m = n->kid; m; m = m->next) if (is(m, "body")) { nb = m; break; }
        }
        sty ns = { "Verdana", 11, 0, 0, 0, 0x000000, 0, -1, 0, 0 };
        children(L, nb ? nb : d->note, ns);
        flush_line(L);
    }
    g->content_h = L->y + my;
    free(L);
    g->lay_w = width;
}
static void doc_free(mm_gs_doc *d)
{
    if (!d) return;
    free_tree(d->root);
    free_tree(d->note);
    for (int i = 0; i < d->nit; i++) free(d->it[i].text);
    free(d->it); free(d->ln);
    for (int i = 0; i < d->nimg; i++) {
        if (d->img[i].fr) { for (int k = 0; k < d->img[i].nfr; k++) mm_canvas_free(&d->img[i].fr[k]); free(d->img[i].fr); free(d->img[i].dl); }
        else if (d->img[i].ok) mm_canvas_free(&d->img[i].c);
    }
    free(d);
}
static char *slurp(const char *dir, const char *file)
{
    char p[700];
    snprintf(p, sizeof p, "%s/%s", dir, file);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *s = malloc((size_t)n + 1);
    if (n < 0 || fread(s, 1, (size_t)n, f) != (size_t)n) { free(s); fclose(f); return NULL; }
    s[n] = 0; fclose(f);
    size_t k = 0; char *o = malloc((size_t)n * 3 + 1);
    for (long i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) o[k++] = (char)c;
        else if (c == 0x91 || c == 0x92) { memcpy(o + k, c == 0x91 ? "\xe2\x80\x98" : "\xe2\x80\x99", 3); k += 3; }
        else if (c == 0x93 || c == 0x94) { memcpy(o + k, c == 0x93 ? "\xe2\x80\x9c" : "\xe2\x80\x9d", 3); k += 3; }
        else if (c == 0x96 || c == 0x97) { memcpy(o + k, c == 0x96 ? "\xe2\x80\x93" : "\xe2\x80\x94", 3); k += 3; }
        else if (c >= 0xa0) { o[k++] = (char)(0xc0 | c >> 6); o[k++] = (char)(0x80 | (c & 0x3f)); }
    }
    o[k] = 0; free(s);
    return o;
}
void mm_welcome_init(mm_welcome *g, const char *dir)
{
    memset(g, 0, sizeof *g);
    snprintf(g->dir, sizeof g->dir, "%s", dir);
    g->hover = g->press = -1;
}
static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static int fly_dx(const mm_welcome *g, int i, long long now)
{
    const mm_gs_doc *d = g->doc;
    for (int k = 0; k < d->nfly; k++)
        if (i >= d->fly[k][0] && i < d->fly[k][1]) {
            double p = (double)(now - g->t0) / d->fly[k][2];
            return p >= 1 ? 0 : (int)(g->lay_w * (1 - (p < 0 ? 0 : p)));
        }
    return 0;
}
int mm_welcome_animating(const mm_welcome *g)
{
    if (!g->doc) return 0;
    long long now = now_ms();
    for (int k = 0; k < g->doc->nfly; k++) if (now - g->t0 < g->doc->fly[k][2]) return 1;
    return 0;
}
static int open_src(mm_welcome *g, const char *file, char *s)
{
    mm_gs_doc *d = calloc(1, sizeof *d);
    d->root = parse(s, d->title, sizeof d->title, d->css, sizeof d->css);
    free(s);
    char nf[160], nt[8], ncss[8];
    snprintf(nf, sizeof nf, "%.120s", file);
    char *dot = strrchr(nf, '.');
    if (dot) *dot = 0;
    strcat(nf, ".native.htm");
    char *ns = slurp(g->dir, nf);
    if (ns) { d->note = parse(ns, nt, sizeof nt, ncss, sizeof ncss); free(ns); }
    doc_free(g->doc);
    g->doc = d;
    snprintf(g->page, sizeof g->page, "%s", file);
    if (g->nvisited < 32 && !visited(g, file)) snprintf(g->visited[g->nvisited++], sizeof g->visited[0], "%s", file);
    g->scroll = 0; g->lay_w = 0; g->hover = g->press = -1;
    g->t0 = now_ms();
    return 1;
}
int mm_welcome_open(mm_welcome *g, const char *file)
{
    char *s = slurp(g->dir, file);
    return s ? open_src(g, file, s) : 0;
}
int mm_welcome_open_raw(mm_welcome *g, const char *file, const char *marker, const char *html)
{
    char *s = slurp(g->dir, file);
    if (!s) return 0;
    char mk[80];
    snprintf(mk, sizeof mk, "<!--%s-->", marker);
    char *at = strstr(s, mk);
    if (!at) return open_src(g, file, s);
    size_t a = (size_t)(at - s), hl = html ? strlen(html) : 0, ml = strlen(mk), rest = strlen(at + ml);
    char *o = malloc(a + hl + rest + 1);
    if (!o) { free(s); return 0; }
    memcpy(o, s, a); if (hl) memcpy(o + a, html, hl); memcpy(o + a + hl, at + ml, rest + 1);
    free(s);
    return open_src(g, file, o);
}
int mm_welcome_open_fill(mm_welcome *g, const char *file, const char *const *keys, const char *const *vals, int n)
{
    char *s = slurp(g->dir, file);
    if (!s) return 0;
    size_t cap = strlen(s) + 1;
    for (int i = 0; i < n; i++) cap += (vals[i] ? strlen(vals[i]) : 0) * 6;
    char *o = malloc(cap + 64), *w = o;
    for (const char *p = s; *p;) {
        int hit = -1;
        if (p[0] == '<' && p[1] == '!' && p[2] == '-' && p[3] == '-')
            for (int i = 0; i < n && hit < 0; i++) {
                size_t kl = strlen(keys[i]);
                if (!strncmp(p + 4, keys[i], kl) && !strncmp(p + 4 + kl, "-->", 3)) hit = i;
            }
        if (hit < 0) { *w++ = *p++; continue; }
        for (const char *v = vals[hit] ? vals[hit] : ""; *v; v++) {
            const char *e = *v == '&' ? "&amp;" : *v == '<' ? "&lt;" : *v == '>' ? "&gt;" : *v == '"' ? "&quot;" : *v == '\n' ? "<BR>" : NULL;
            if (*v == '\r') continue;
            if (e) { size_t l = strlen(e); memcpy(w, e, l); w += l; } else *w++ = *v;
        }
        p += 4 + strlen(keys[hit]) + 3;
    }
    *w = 0;
    free(s);
    return open_src(g, file, o);
}
int mm_welcome_next_ms(const mm_welcome *g)
{
    if (!g->doc || !g->next_due) return -1;
    long long d = g->next_due - now_ms();
    return d < 0 ? 0 : (int)d;
}
void mm_welcome_reset(mm_welcome *g)
{
    g->nhist = 0;
    mm_welcome_open(g, MM_GS_HOME);
}
#define SBW 16
static int has_bar(const mm_welcome *g) { return g->content_h > g->view_h; }
static void clamp(mm_welcome *g)
{
    int m = g->content_h - g->view_h;
    if (g->scroll > m) g->scroll = m;
    if (g->scroll < 0) g->scroll = 0;
}
static mm_rect thumb(const mm_welcome *g)
{
    mm_rect v = g->view;
    int track = v.h - 2 * SBW;
    int th = g->content_h > 0 ? track * g->view_h / g->content_h : track;
    if (th < 12) th = 12;
    int m = g->content_h - g->view_h, ty = v.y + SBW + (m > 0 ? (track - th) * g->scroll / m : 0);
    return (mm_rect){ v.x + v.w - SBW, ty, SBW, th };
}
static void bevel(mm_canvas *c, mm_rect r)
{
    mm_fill(c, r, 0xffd4d0c8u);
    mm_fill(c, (mm_rect){ r.x, r.y, r.w, 1 }, 0xffffffffu);
    mm_fill(c, (mm_rect){ r.x, r.y, 1, r.h }, 0xffffffffu);
    mm_fill(c, (mm_rect){ r.x, r.y + r.h - 1, r.w, 1 }, 0xff404040u);
    mm_fill(c, (mm_rect){ r.x + r.w - 1, r.y, 1, r.h }, 0xff404040u);
}
static void arrow(mm_canvas *c, mm_rect r, int up, int off)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    for (int k = off ? 1 : 0; k >= 0; k--)
        for (int i = 0; i < 4; i++)
            mm_fill(c, (mm_rect){ cx - i + k, (up ? cy - 2 + i : cy + 1 - i) + k, 2 * i + 1, 1 }, !off ? 0xff000000u : k ? 0xffffffffu : 0xff808080u);
}
static const mm_canvas *frame_of(mm_welcome *g, const mm_canvas *im, long long now)
{
    if (!im || !g->doc) return im;
    for (int i = 0; i < g->doc->nimg; i++) {
        img_t *m = &g->doc->img[i];
        if (&m->c != im) continue;
        if (m->nfr < 2 || m->period <= 0) return im;
        long long e = now - g->t0; if (e < 0) e = 0;
        int t = (int)(e % m->period), k = 0, acc = 0;
        while (k < m->nfr - 1 && t >= acc + m->dl[k]) acc += m->dl[k++];
        long long due = now + (acc + m->dl[k] - t);
        if (!g->next_due || due < g->next_due) g->next_due = due;
        return &m->fr[k];
    }
    return im;
}
static void draw_img_part(mm_canvas *c, const mm_canvas *im, int x, int y, int w, int h)
{
    for (int yy = 0; yy < h; yy++) {
        int dy = y + yy; if (dy < 0 || dy >= c->h) continue;
        for (int xx = 0; xx < w; xx++) {
            int dx = x + xx; if (dx < 0 || dx >= c->w) continue;
            uint32_t p = im->px[(size_t)yy * im->stride + xx];
            unsigned a = p >> 24;
            if (a == 0xff) c->px[(size_t)dy * c->stride + dx] = p;
            else if (a) {
                uint32_t q = c->px[(size_t)dy * c->stride + dx];
                c->px[(size_t)dy * c->stride + dx] = 0xff000000u
                    | (((p >> 16 & 0xff) * a + (q >> 16 & 0xff) * (255 - a)) / 255) << 16
                    | (((p >> 8 & 0xff) * a + (q >> 8 & 0xff) * (255 - a)) / 255) << 8
                    | (((p & 0xff) * a + (q & 0xff) * (255 - a)) / 255);
            }
        }
    }
}
static void draw_img(mm_canvas *c, const mm_canvas *im, int x, int y, int w, int h)
{
    if (!im || w <= 0 || h <= 0) return;
    for (int yy = 0; yy < h; yy++) {
        int dy = y + yy; if (dy < 0 || dy >= c->h) continue;
        int sy = yy * im->h / h;
        for (int xx = 0; xx < w; xx++) {
            int dx = x + xx; if (dx < 0 || dx >= c->w) continue;
            uint32_t p = im->px[(size_t)sy * im->stride + xx * im->w / w];
            unsigned a = p >> 24;
            if (a == 0xff) c->px[(size_t)dy * c->stride + dx] = p;
            else if (a) {
                uint32_t q = c->px[(size_t)dy * c->stride + dx];
                uint32_t r = (((p >> 16 & 0xff) * a + (q >> 16 & 0xff) * (255 - a)) / 255) << 16
                           | (((p >> 8 & 0xff) * a + (q >> 8 & 0xff) * (255 - a)) / 255) << 8
                           | (((p & 0xff) * a + (q & 0xff) * (255 - a)) / 255);
                c->px[(size_t)dy * c->stride + dx] = 0xff000000u | r;
            }
        }
    }
}
void mm_welcome_render(mm_welcome *g, mm_canvas *c, mm_rect r)
{
    mm_fill(c, r, 0xffffffffu);
    mm_fill(c, (mm_rect){ r.x, r.y, r.w, 1 }, 0xff808080u);
    mm_fill(c, (mm_rect){ r.x, r.y, 1, r.h }, 0xff808080u);
    mm_fill(c, (mm_rect){ r.x + 1, r.y + 1, r.w - 2, 1 }, 0xff404040u);
    mm_fill(c, (mm_rect){ r.x + 1, r.y + 1, 1, r.h - 2 }, 0xff404040u);
    mm_fill(c, (mm_rect){ r.x + 1, r.y + r.h - 2, r.w - 2, 1 }, 0xffd4d0c8u);
    mm_fill(c, (mm_rect){ r.x + r.w - 2, r.y + 1, 1, r.h - 2 }, 0xffd4d0c8u);
    mm_rect v = { r.x + 2, r.y + 2, r.w - 4, r.h - 4 };
    if (v.w < 60 || v.h < 30 || !g->doc) return;
    g->view = v; g->view_h = v.h;
    if (g->lay_w != v.w - SBW) layout(g, v.w - SBW);
    clamp(g);
    mm_gs_doc *d = g->doc;
    int bar = has_bar(g) || d->scroll_always;
    int pw = bar ? g->lay_w : v.w;
    mm_canvas pg;
    if (mm_canvas_init(&pg, pw, v.h)) return;
    mm_fill(&pg, (mm_rect){ 0, 0, pw, v.h }, 0xff000000u | d->bg);
    long long now = now_ms();
    g->next_due = 0;
    for (int i = 0; i < d->nit; i++) {
        item it_ = d->it[i], *it = &it_;
        int y = it->y - g->scroll;
        if (y + it->h < 0 || y > v.h) continue;
        if (d->nfly) { it->x += fly_dx(g, i, now); if (it->x >= pw) continue; }
        if (it->kind == 1) mm_fill(&pg, (mm_rect){ it->x, y, it->w, it->h }, 0xff000000u | it->color);
        else if (it->kind == 2) draw_img(&pg, frame_of(g, it->img, now), it->x, y, it->w, it->h);
        else if (it->kind == 3) {
            const mm_canvas *im = frame_of(g, it->img, now);
            if (im && im->w > 0 && im->h > 0)
                for (int ty = 0; ty < it->h; ty += im->h)
                    for (int tx = 0; tx < it->w; tx += im->w) {
                        int w = it->w - tx < im->w ? it->w - tx : im->w, h = it->h - ty < im->h ? it->h - ty : im->h;
                        draw_img_part(&pg, im, it->x + tx, y + ty, w, h);
                    }
        }
        else if (it->text && *it->text) {
            mm_font *f = mm_font_get(it->font);
            if (f) mm_text_draw_base(&pg, f, it->text, it->x, y + it->asc, 0xff000000u | it->color);
        }
    }
    mm_blit(c, v.x, v.y, &pg, 0, 0, pw, v.h);
    mm_canvas_free(&pg);
    if (bar) {
        int bx = v.x + v.w - SBW, on = has_bar(g);
        for (int yy = 0; yy < v.h; yy++)
            for (int xx = 0; xx < SBW; xx++)
                if (v.y + yy >= 0 && v.y + yy < c->h && bx + xx >= 0 && bx + xx < c->w)
                    c->px[(size_t)(v.y + yy) * c->stride + bx + xx] = (xx + yy) & 1 ? 0xffffffffu : 0xffd4d0c8u;
        mm_rect up = { bx, v.y, SBW, SBW }, dn = { bx, v.y + v.h - SBW, SBW, SBW };
        bevel(c, up); arrow(c, up, 1, !on);
        bevel(c, dn); arrow(c, dn, 0, !on);
        if (on) bevel(c, thumb(g));
    }
}
static int hit(mm_welcome *g, int x, int y)
{
    if (!g->doc) return -1;
    mm_rect v = g->view;
    if (x < v.x || y < v.y || x >= v.x + g->lay_w || y >= v.y + v.h) return -1;
    int px = x - v.x, py = y - v.y + g->scroll;
    for (int i = g->doc->nit - 1; i >= 0; i--) {
        item *it = &g->doc->it[i];
        if (it->link < 0 || it->kind == 1) continue;
        if (px >= it->x && py >= it->y && px < it->x + it->w && py < it->y + it->h) return it->link;
    }
    return -1;
}
static int follow(mm_welcome *g, int link)
{
    char h[128];
    snprintf(h, sizeof h, "%s", g->doc->ln[link].href);
    if (h[0] == '#') {
        mm_gs_doc *d = g->doc;
        for (int i = 0; i < d->nopen; i++)
            if (!strcmp(d->open[i], h + 1)) { memmove(d->open[i], d->open[i + 1], sizeof d->open[0] * (size_t)(d->nopen - i - 1)); d->nopen--; g->lay_w = 0; return 1; }
        if (d->nopen < 16) { snprintf(d->open[d->nopen++], sizeof d->open[0], "%.31s", h + 1); g->lay_w = 0; }
        return 1;
    }
    if (!h[0]) return 0;
    if (!strncmp(h, "mfmb:", 5) || !strncasecmp(h, "http://", 7) || !strncasecmp(h, "https://", 8)) {
        snprintf(g->pending, sizeof g->pending, "%s", g->doc->ln[link].href);
        return 1;
    }
    char cur[128];
    snprintf(cur, sizeof cur, "%s", g->page);
    if (!mm_welcome_open(g, h)) return 0;
    if (g->nhist == 16) { memmove(g->hist, g->hist + 1, sizeof g->hist[0] * 15); g->nhist--; }
    snprintf(g->hist[g->nhist++], sizeof g->hist[0], "%s", cur);
    return 1;
}
int mm_welcome_pointer(mm_welcome *g, int kind, int x, int y, int wheel, int *hand, int *inside)
{
    mm_rect v = g->view;
    int in = x >= v.x && y >= v.y && x < v.x + v.w && y < v.y + v.h;
    *hand = 0;
    *inside = in || g->drag || g->press >= 0;
    int old = g->scroll;
    if (kind == 5) {
        if (!in) { *inside = 0; return 0; }
        g->scroll += wheel * 3 * 16; clamp(g);
        return g->scroll != old;
    }
    if (g->drag) {
        if (kind == 0) {
            int track = v.h - 2 * SBW, th = thumb(g).h, m = g->content_h - g->view_h;
            if (track > th) g->scroll = g->drag_scroll + (y - g->drag_y) * m / (track - th);
            clamp(g);
            return g->scroll != old;
        }
        if (kind == 2 || kind == 3) { g->drag = 0; return 0; }
    }
    int h = in ? hit(g, x, y) : -1;
    if (h >= 0) *hand = 1;
    switch (kind) {
    case 1:
        if (!in) return 0;
        if (has_bar(g) && x >= v.x + v.w - SBW) {
            mm_rect t = thumb(g);
            if (y < v.y + SBW) g->scroll -= 3 * 16;
            else if (y >= v.y + v.h - SBW) g->scroll += 3 * 16;
            else if (y < t.y) g->scroll -= g->view_h - 16;
            else if (y >= t.y + t.h) g->scroll += g->view_h - 16;
            else { g->drag = 1; g->drag_y = y; g->drag_scroll = g->scroll; }
            clamp(g);
            return g->scroll != old;
        }
        g->press = h;
        return 0;
    case 2: {
        int p = g->press;
        g->press = -1;
        if (p < 0 || p != h) return 0;
        return follow(g, p);
    }
    case 3: g->press = -1; return 0;
    }
    return 0;
}
