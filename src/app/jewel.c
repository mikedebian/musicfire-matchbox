#define _GNU_SOURCE
#include "jewel.h"
#include "../skin/ini.h"
#include "../gfx/image.h"
#include "../gfx/text.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
enum { EL_FRONT, EL_BACK, EL_LABEL };
typedef struct {
    int landscape, nel, el[3];
    double fd[4], fold;
    double bd[4], bl, br;
    double cx, cy, ir, or_;
} jpage;
typedef struct {
    char name[160];
    int npages; jpage pg[3];
    int grid, mmlogo, instr, edge, foldhere, created;
} jentry;
static jentry *g_e;
static int g_n, g_def = 1, g_tl;
static double g_margin = 0.015;
static char g_face[64] = "Arial", g_dir[1024];
static void nums(const char *s, double *v, int n)
{
    for (int i = 0; i < n; i++) v[i] = 0;
    if (!s) return;
    char t[256];
    snprintf(t, sizeof t, "%s", s);
    char *p = strtok(t, ",");
    for (int i = 0; i < n && p; i++, p = strtok(NULL, ",")) v[i] = atof(p);
}
static int flag(const mm_ini *ini, const char *sec, const char *key)
{
    const char *v = mm_ini_get(ini, sec, key);
    return v ? atoi(v) != 0 : 1;
}
int mm_jc_init(const char *data_dir)
{
    snprintf(g_dir, sizeof g_dir, "%s", data_dir ? data_dir : ".");
    char path[1200];
    snprintf(path, sizeof path, "%s/JewelCase/JewelCaseConfig.ini", g_dir);
    mm_ini *ini = mm_ini_load(path);
    if (!ini) return -1;
    free(g_e); g_e = NULL; g_n = 0;
    int n = mm_ini_int(ini, "Config", "NumEntries", 0);
    g_def = mm_ini_int(ini, "Config", "DefaultEntry", 1);
    const char *v = mm_ini_get(ini, "Config", "TrackInfoLayout");
    g_tl = v && !strcasecmp(v, "left") ? 1 : v && !strcasecmp(v, "fill") ? 2 : 0;
    v = mm_ini_get(ini, "Config", "MosaicMargin");
    if (v && atof(v) >= 0) g_margin = atof(v);
    v = mm_ini_get(ini, "Config", "Typeface");
    if (v && *v) snprintf(g_face, sizeof g_face, "%s", v);
    g_e = calloc(n > 0 ? (size_t)n : 1, sizeof *g_e);
    for (int k = 1; k <= n; k++) {
        jentry *e = &g_e[g_n];
        char sec[64];
        snprintf(sec, sizeof sec, "Entry %d", k);
        v = mm_ini_get(ini, sec, "Name");
        snprintf(e->name, sizeof e->name, "%s", v ? v : "<n/a>");
        e->npages = mm_ini_int(ini, sec, "NumPages", 0);
        if (e->npages > 3) e->npages = 3;
        e->grid = flag(ini, sec, "ShowGridLines");
        e->mmlogo = flag(ini, sec, "ShowMusicMatchLogo");
        e->instr = flag(ini, sec, "ShowInstructions");
        e->edge = flag(ini, sec, "ShowEdgeLogos");
        e->foldhere = flag(ini, sec, "ShowFoldHere");
        e->created = flag(ini, sec, "ShowCreatedBy");
        for (int p = 0; p < e->npages; p++) {
            jpage *pg = &e->pg[p];
            snprintf(sec, sizeof sec, "Entry %d, Page %d", k, p + 1);
            v = mm_ini_get(ini, sec, "Orientation");
            pg->landscape = v && !strcasecmp(v, "landscape");
            char lay[256];
            v = mm_ini_get(ini, sec, "Layout");
            snprintf(lay, sizeof lay, "%s", v ? v : "");
            for (char *t = strtok(lay, ","); t && pg->nel < 3; t = strtok(NULL, ",")) {
                while (*t == ' ') t++;
                if (!strncasecmp(t, "FrontCover", 10)) pg->el[pg->nel++] = EL_FRONT;
                else if (!strncasecmp(t, "BackCover", 9)) pg->el[pg->nel++] = EL_BACK;
                else if (!strncasecmp(t, "CdLabel", 7)) pg->el[pg->nel++] = EL_LABEL;
            }
            double t2[2];
            nums(mm_ini_get(ini, sec, "FrontCoverDim"), pg->fd, 4);
            nums(mm_ini_get(ini, sec, "FrontCoverFoldW"), &pg->fold, 1);
            nums(mm_ini_get(ini, sec, "BackCoverDim"), pg->bd, 4);
            nums(mm_ini_get(ini, sec, "BackCoverLeftW"), &pg->bl, 1);
            nums(mm_ini_get(ini, sec, "BackCoverRightW"), &pg->br, 1);
            nums(mm_ini_get(ini, sec, "CenterPos"), t2, 2); pg->cx = t2[0]; pg->cy = t2[1];
            nums(mm_ini_get(ini, sec, "Radii"), t2, 2); pg->ir = t2[0]; pg->or_ = t2[1];
        }
        g_n++;
    }
    mm_ini_free(ini);
    return g_n > 0 ? 0 : -1;
}
const char *mm_jc_data_dir(void) { return g_dir; }
int mm_jc_layouts(void) { return g_n; }
const char *mm_jc_layout_name(int k) { return k >= 1 && k <= g_n ? g_e[k - 1].name : ""; }
int mm_jc_default_layout(void) { return g_def >= 1 && g_def <= g_n ? g_def : 1; }
struct mm_jcdoc {
    mm_jc_req r;
    const jentry *e;
    mm_canvas front, inside, back, label, mmart, logo_l, logo_r;
    int has_front, has_inside, has_back, has_label, has_mmart, has_logos;
    int inside_lighten;
    char side[256], btitle[256], msg[1024], date[64];
    mm_jc_track *t; int n;
    const mm_canvas **art; int nart;
};
static int load(const char *path, mm_canvas *c) { return path && *path && !mm_image_load(path, c); }
mm_jcdoc *mm_jc_prepare(const mm_jc_req *r)
{
    if (!g_n || r->layout < 1 || r->layout > g_n) return NULL;
    mm_jcdoc *d = calloc(1, sizeof *d);
    d->r = *r;
    d->e = &g_e[r->layout - 1];
    d->has_front = r->front == MM_JC_PICTURE && load(r->front_pic, &d->front);
    d->has_back = r->back == MM_JC_PICTURE && load(r->back_pic, &d->back);
    if (r->inside == MM_JC_PICTURE) d->has_inside = load(r->inside_pic, &d->inside), d->inside_lighten = r->inside_lighten;
    else if (r->inside == MM_JC_SAME_AS_BACK) d->has_inside = r->back == MM_JC_PICTURE && load(r->back_pic, &d->inside), d->inside_lighten = r->back_lighten;
    d->has_label = r->label == MM_JC_PICTURE && load(r->label_pic, &d->label);
    d->has_mmart = load(r->mmart, &d->mmart);
    char p[1200], q[1200];
    snprintf(p, sizeof p, "%s/Images/logo_l.bmp", g_dir);
    snprintf(q, sizeof q, "%s/Images/logo_r.bmp", g_dir);
    d->has_logos = load(p, &d->logo_l);
    if (d->has_logos && !load(q, &d->logo_r)) { mm_canvas_free(&d->logo_l); d->has_logos = 0; }
    snprintf(d->side, sizeof d->side, "%s", r->side_title ? r->side_title : "");
    snprintf(d->btitle, sizeof d->btitle, "%s", r->back_title ? r->back_title : "");
    snprintf(d->msg, sizeof d->msg, "%s", r->message && r->message_text ? r->message_text : "");
    d->n = r->ntracks > 256 ? 256 : r->ntracks;
    if (d->n > 0) { d->t = malloc((size_t)d->n * sizeof *d->t); memcpy(d->t, r->tracks, (size_t)d->n * sizeof *d->t); }
    if (r->front == MM_JC_COLLAGE && r->nart > 0) {
        d->art = malloc((size_t)r->nart * sizeof *d->art);
        memcpy(d->art, r->art, (size_t)r->nart * sizeof *d->art);
        d->nart = r->nart;
    }
    struct tm tm;
    time_t now = r->now ? r->now : time(NULL);
    localtime_r(&now, &tm);
    strftime(d->date, sizeof d->date, "%b %d, %Y", &tm);
    d->r.art = NULL; d->r.tracks = NULL;
    return d;
}
void mm_jc_free(mm_jcdoc *d)
{
    if (!d) return;
    mm_canvas *cs[] = { &d->front, &d->inside, &d->back, &d->label, &d->mmart, &d->logo_l, &d->logo_r };
    for (unsigned i = 0; i < sizeof cs / sizeof *cs; i++) if (cs[i]->px) mm_canvas_free(cs[i]);
    free(d->t); free(d->art);
    free(d);
}
int mm_jc_pages(const mm_jcdoc *d) { return d ? d->e->npages : 0; }
void mm_jc_page_inches(const mm_jcdoc *d, int page, double *w, double *h, int *landscape)
{
    double pw = d->r.paper_w > 0 ? d->r.paper_w : 8.5, ph = d->r.paper_h > 0 ? d->r.paper_h : 11.0;
    int l = page >= 0 && page < d->e->npages && d->e->pg[page].landscape;
    *w = l ? ph : pw; *h = l ? pw : ph;
    if (landscape) *landscape = l;
}
typedef struct { mm_canvas *c; double dpi; uint32_t ink; } dc;
static int D(const dc *g, double in) { return (int)floor(in * g->dpi + 1e-6); }
static void put(mm_canvas *c, int x, int y, uint32_t v)
{
    if (x >= 0 && y >= 0 && x < c->w && y < c->h) c->px[y * c->stride + x] = v;
}
static void frame(dc *g, double x, double y, double w, double h)
{
    int l = D(g, x), t = D(g, y), r = D(g, x + w), b = D(g, y + h);
    for (int i = l; i < r; i++) { put(g->c, i, t, g->ink); put(g->c, i, b - 1, g->ink); }
    for (int j = t; j < b; j++) { put(g->c, l, j, g->ink); put(g->c, r - 1, j, g->ink); }
}
static void lighten_lut(unsigned char lut[256], double gamma)
{
    for (int i = 0; i < 256; i++) {
        double v = gamma > 0 ? 200.0 + 55.0 * pow(i / 255.0, gamma) + 0.5 : i;
        lut[i] = (unsigned char)(v > 255 ? 255 : v);
    }
}
#define LIGHTEN_GAMMA 0.45
static uint32_t lutpx(uint32_t s, const unsigned char *lut)
{
    if (!lut) return s | 0xff000000u;
    return 0xff000000u | (uint32_t)lut[(s >> 16) & 255] << 16 | (uint32_t)lut[(s >> 8) & 255] << 8 | lut[s & 255];
}
static void stretch(mm_canvas *c, const mm_canvas *img, int l, int t, int r, int b, const unsigned char *lut, const mm_rect *clip)
{
    int w = r - l, h = b - t;
    if (w <= 0 || h <= 0 || !img->w || !img->h) return;
    int x0 = l < 0 ? 0 : l, y0 = t < 0 ? 0 : t, x1 = r > c->w ? c->w : r, y1 = b > c->h ? c->h : b;
    if (clip) {
        if (x0 < clip->x) x0 = clip->x;
        if (y0 < clip->y) y0 = clip->y;
        if (x1 > clip->x + clip->w) x1 = clip->x + clip->w;
        if (y1 > clip->y + clip->h) y1 = clip->y + clip->h;
    }
    for (int y = y0; y < y1; y++) {
        int sy = (int)((long long)(y - t) * img->h / h);
        const uint32_t *s = img->px + sy * img->stride;
        uint32_t *o = c->px + y * c->stride;
        for (int x = x0; x < x1; x++) o[x] = lutpx(s[(long long)(x - l) * img->w / w], lut);
    }
}
static void picture(dc *g, const mm_canvas *img, double l, double t, double r, double b, int lighten)
{
    unsigned char lut[256];
    if (lighten) lighten_lut(lut, LIGHTEN_GAMMA);
    stretch(g->c, img, D(g, l), D(g, t), D(g, r), D(g, b), lighten ? lut : NULL, NULL);
}
static mm_font *jfont(const dc *g, int pt, int bold, int italic)
{
    char spec[160];
    int px = (int)lround(pt * g->dpi / 72.0);
    snprintf(spec, sizeof spec, "%s,%dpx,%s%s", g_face, px < 1 ? 1 : px, bold ? "FW_BOLD" : "FW_NORMAL", italic ? ",ITALIC" : "");
    return mm_font_get(spec);
}
static int line_h(mm_font *f) { int a, d; mm_text_metrics(f, &a, &d); return a + d; }
static void text1(dc *g, mm_font *f, const char *s, int l, int t, int r, int b, int align, int vc)
{
    if (r <= l || b <= t || !*s) return;
    int cl = l < 0 ? 0 : l, ct = t < 0 ? 0 : t, cr = r > g->c->w ? g->c->w : r, cb = b > g->c->h ? g->c->h : b;
    if (cr <= cl || cb <= ct) return;
    mm_canvas sub;
    mm_canvas_wrap(&sub, g->c->px + ct * g->c->stride + cl, cr - cl, cb - ct, g->c->stride);
    int a, de; mm_text_metrics(f, &a, &de);
    int tw = mm_text_width(f, s);
    int x = align == 1 ? l + (r - l - tw) / 2 : align == 2 ? r - tw : l;
    int y = vc ? t + (b - t - (a + de)) / 2 : t;
    mm_text_draw_base(&sub, f, s, x - cl, y + a - ct, g->ink);
}
static int wrap(mm_font *f, const char *s, int w, char lines[][512], int max)
{
    int n = 0;
    char cur[512] = "";
    const char *p = s;
    while (*p && n < max) {
        if (*p == '\n') { snprintf(lines[n++], 512, "%s", cur); cur[0] = 0; p++; continue; }
        const char *e = p;
        while (*e && *e != ' ' && *e != '\n') e++;
        char word[512];
        snprintf(word, sizeof word, "%.*s", (int)(e - p), p);
        char tryl[1024];
        snprintf(tryl, sizeof tryl, "%s%s", cur, word);
        if (cur[0] && mm_text_width(f, tryl) > w) {
            size_t k = strlen(cur);
            while (k && cur[k - 1] == ' ') cur[--k] = 0;
            snprintf(lines[n++], 512, "%s", cur);
            snprintf(cur, sizeof cur, "%s", word);
        } else snprintf(cur, sizeof cur, "%.511s", tryl);
        p = e;
        while (*p == ' ') { size_t k = strlen(cur); if (k < sizeof cur - 1) { cur[k] = ' '; cur[k + 1] = 0; } p++; }
    }
    if (cur[0] && n < max) snprintf(lines[n++], 512, "%s", cur);
    return n;
}
static int text_wrap(dc *g, mm_font *f, const char *s, int l, int t, int r, int b, int align, int draw)
{
    static char lines[96][512];
    int n = wrap(f, s, r - l, lines, 96), lh = line_h(f);
    if (draw) for (int i = 0; i < n; i++) text1(g, f, lines[i], l, t + i * lh, r, b, align, 0);
    return n * lh;
}
static void text_rot(dc *g, mm_font *f, const char *s, int l, int t, int r, int b, int deg)
{
    int tw = mm_text_width(f, s), a, de;
    mm_text_metrics(f, &a, &de);
    int th = a + de;
    if (tw <= 0 || th <= 0) return;
    mm_canvas tmp;
    if (mm_canvas_init(&tmp, tw, th)) return;
    mm_fill(&tmp, (mm_rect){ 0, 0, tw, th }, mm_rgb(255, 255, 255));
    mm_text_draw_base(&tmp, f, s, 0, a, mm_rgb(0, 0, 0));
    int x0 = l + (r - l - th) / 2, y0 = t + (b - t - tw) / 2;
    uint32_t ink = g->ink;
    for (int v = 0; v < th; v++)
        for (int u = 0; u < tw; u++) {
            int cov = 255 - (int)(tmp.px[v * tmp.stride + u] & 255);
            if (cov <= 0) continue;
            int x = deg == 90 ? x0 + v : x0 + (th - 1 - v);
            int y = deg == 90 ? y0 + (tw - 1 - u) : y0 + u;
            if (x < 0 || y < 0 || x >= g->c->w || y >= g->c->h) continue;
            uint32_t *o = &g->c->px[y * g->c->stride + x];
            int rr = (int)((*o >> 16) & 255), gg = (int)((*o >> 8) & 255), bb = (int)(*o & 255);
            rr += (((int)(ink >> 16) & 255) - rr) * cov / 255;
            gg += (((int)(ink >> 8) & 255) - gg) * cov / 255;
            bb += (((int)ink & 255) - bb) * cov / 255;
            *o = mm_rgb(rr, gg, bb);
        }
    mm_canvas_free(&tmp);
}
static void tracks(dc *g, const mm_jcdoc *d, double x, double y, double w, double h)
{
    int n = d->n;
    if (n <= 0) return;
    char s[700];
    if (n > 50) {
        int pt = 12, rows = 1, cols = 1, lh = 1;
        int avail = D(g, h - 1.08);
        for (;;) {
            mm_font *f = jfont(g, pt, 0, 1);
            lh = (int)(line_h(f) * 1.1);
            if (lh < 1) lh = 1;
            rows = (avail + lh - 1) / lh;
            if (rows < 1) rows = 1;
            cols = (n + rows - 1) / rows;
            if (pt <= 4 || cols <= 4) break;
            pt--;
        }
        mm_font *f = jfont(g, pt, 0, 1);
        double cw = w * 0.96 / cols;
        for (int i = 0; i < n; i++) {
            int col = i / rows, row = i % rows;
            snprintf(s, sizeof s, "%d) %s  (%s)", i + 1, d->t[i].title, d->t[i].time);
            int l = D(g, x + 0.02 + col * cw), t = D(g, y + 0.6) + row * lh;
            text1(g, f, s, l, t, D(g, x + 0.02 + (col + 1) * cw), t + lh, 0, 0);
        }
        return;
    }
    mm_font *f = jfont(g, 10, 0, 1);
    if (g_tl == 0 && n <= 20) {
        for (int i = 0; i < n; i++) {
            snprintf(s, sizeof s, "%d) %s    (%s)", i + 1, d->t[i].title, d->t[i].time);
            text1(g, f, s, D(g, x), D(g, y + 0.6 + i * 0.175), D(g, x + w), D(g, y + 0.6 + (i + 1) * 0.175), 1, 1);
        }
        return;
    }
    if (g_tl == 1 && n <= 20) {
        for (int i = 0; i < n; i++) {
            int t = D(g, y + 0.6 + i * 0.175), b = D(g, y + 0.6 + (i + 1) * 0.175);
            snprintf(s, sizeof s, "%d)", i + 1);
            text1(g, f, s, D(g, x + 0.25), t, D(g, x + 0.5), b, 2, 1);
            text1(g, f, d->t[i].title, D(g, x + 0.65), t, D(g, x + 4.25), b, 0, 1);
            snprintf(s, sizeof s, "(%s)", d->t[i].time);
            text1(g, f, s, D(g, x + 4.5), t, D(g, x + 5.0), b, 0, 1);
        }
        return;
    }
    int l = D(g, x + 0.25), t = D(g, y + 0.65), r = D(g, x + w - 0.25), b = D(g, y + h - 0.5);
    size_t cap = (size_t)n * 600 + 16;
    char *para = malloc(cap);
    for (int k = n; k > 0; k--) {
        para[0] = 0;
        size_t len = 0;
        for (int i = 0; i < k; i++)
            len += (size_t)snprintf(para + len, cap - len, "%d) %s (%s)%s", i + 1, d->t[i].title, d->t[i].time, i < k - 1 ? "  **  " : "");
        if (k < n) snprintf(para + len, cap - len, ".....");
        if (text_wrap(g, f, para, l, t, r, b, 0, 0) < b - t || k == 1) { text_wrap(g, f, para, l, t, r, b, 0, 1); break; }
    }
    free(para);
}
static const char *STR_INSTR[6] = {
    "Instructions",
    "1.  Cut out your front and back inserts shown here.\n\n"
    "2.  Slide the front insert into the jewel case cover.\n\n"
    "3.  Fold the left and right edges of the back insert at the lines under the CD title.  Fold so that the print side is facing outward.\n\n"
    "4.  With the jewel case open, gently snap out the plastic CD holder.\n\n"
    "5.  Place the printed back insert in the jewel case and replace the CD holder."
};
static void collage(dc *g, const mm_jcdoc *d, const double *fd)
{
    int N = d->r.collage_n;
    if (N < 1 || d->nart < 1) return;
    if (d->r.fill_collage) {
        int have = d->nart < N * N ? d->nart : N * N, k = 1;
        while (k <= N && k * k <= have) k++;
        N = k - 1;
        if (N < 1) return;
    }
    double m = g_margin, cw = (fd[2] - (N + 1) * m) / N, ch = (fd[3] - (N + 1) * m) / N;
    for (int row = 0; row < N; row++)
        for (int col = 0; col < N; col++) {
            int idx = row * N + col;
            if (idx >= d->nart) continue;
            double l = fd[0] + (col + 1) * m + col * cw, t = fd[1] + (row + 1) * m + row * ch;
            picture(g, d->art[idx], l, t, l + cw, t + ch, 0);
        }
}
static void front(dc *g, const mm_jcdoc *d, const jpage *p)
{
    const double *f = p->fd;
    double x = f[0], y = f[1], w = f[2], h = f[3], m = g_margin, fold = p->fold;
    if (d->e->grid) { frame(g, x, y, w, h); if (fold > 0) frame(g, x + w, y, fold, h); }
    if (d->r.front == MM_JC_COLLAGE) collage(g, d, f);
    if (d->has_front) picture(g, &d->front, x + m, y + m, x + w - m, y + h - m, 0);
    if (d->has_inside) picture(g, &d->inside, x + w + m, y + m, x + w + fold - m, y + h - m, d->inside_lighten);
    int inside_tracks = d->r.inside == MM_JC_SAME_AS_BACK ? d->r.back_tracks : d->r.inside_tracks;
    if (inside_tracks) tracks(g, d, x + w, y, fold, h);
    else if (d->e->instr) {
        text1(g, jfont(g, 14, 1, 1), STR_INSTR[0], D(g, x + w), D(g, y + 0.31), D(g, x + w + fold), D(g, y + 0.62), 1, 0);
        text_wrap(g, jfont(g, 9, 0, 1), STR_INSTR[1], D(g, x + w + 0.25), D(g, y + 0.62), D(g, x + w + fold - 0.25), D(g, y + h), 0, 1);
    }
    if (d->e->foldhere)
        text_rot(g, jfont(g, 4, 0, 0), "-- fold here --", D(g, x + w), D(g, y), D(g, x + w + 0.07), D(g, y + h), 270);
    text_rot(g, jfont(g, 12, 0, 0), "F R O N T    I N S E R T", D(g, x - 0.25), D(g, y), D(g, x), D(g, y + h), 90);
}
static void back(dc *g, const mm_jcdoc *d, const jpage *p)
{
    const double *b = p->bd;
    double x = b[0], y = b[1], w = b[2], h = b[3], L = p->bl, R = p->br;
    if (d->e->grid) { frame(g, x - L, y, L, h); frame(g, x, y, w, h); frame(g, x + w, y, R, h); }
    if (d->has_back) picture(g, &d->back, x + 0.015, y + 0.015, x + w - 0.015, y + h - 0.015, d->r.back_lighten);
    if (d->e->edge && d->has_logos) {
        picture(g, &d->logo_l, x - L + 0.05, y + 0.06, x - 0.05, y + 1.06, 0);
        picture(g, &d->logo_r, x + w + 0.05, y + h - 0.06 - 1.0, x + w + R - 0.05, y + h - 0.06, 0);
    }
    if (d->side[0]) {
        mm_font *f = jfont(g, 9, 0, 0);
        if (L > 0) text_rot(g, f, d->side, D(g, x - L), D(g, y), D(g, x), D(g, y + h), 90);
        if (R > 0) text_rot(g, f, d->side, D(g, x + w), D(g, y), D(g, x + w + R), D(g, y + h), 270);
    }
    if (d->btitle[0]) text1(g, jfont(g, 16, 0, 0), d->btitle, D(g, x), D(g, y + 0.25), D(g, x + w), D(g, y + h), 1, 0);
    if (d->e->mmlogo && d->has_mmart) picture(g, &d->mmart, x + w - 0.05 - 0.32, y + h - 0.05 - 0.32, x + w - 0.05, y + h - 0.05, 0);
    text_rot(g, jfont(g, 12, 0, 0), "B A C K    I N S E R T", D(g, x - L - 0.25), D(g, y), D(g, x - L), D(g, y + h), 90);
    mm_font *f8 = jfont(g, 8, 0, 0);
    if (d->msg[0]) text_wrap(g, f8, d->msg, D(g, x + 0.0625), D(g, y + h - 0.025 - 0.36), D(g, x + 1.663), D(g, y + h - 0.025), 0, 1);
    if (d->r.back_tracks) tracks(g, d, x, y, w, h);
    static const char *cr[3] = { "Freedom For Music Lovers", "Created Using MusicFire Matchbox", "http://www.musicmatch.com" };
    static const double off[3] = { 0.36, 0.24, 0.12 };
    for (int i = 0; i < 3; i++) text1(g, f8, cr[i], D(g, x), D(g, y + h - 0.06 - off[i]), D(g, x + w), D(g, y + h), 1, 0);
}
static void disc(dc *g, double cx, double cy, double rad, int fill_white, int outline)
{
    double R = rad * g->dpi, X = cx * g->dpi, Y = cy * g->dpi;
    int y0 = (int)floor(Y - R) - 1, y1 = (int)ceil(Y + R) + 1;
    for (int y = y0; y <= y1; y++) {
        double dy = y + 0.5 - Y;
        if (fabs(dy) > R) continue;
        double hw = sqrt(R * R - dy * dy);
        int xl = (int)floor(X - hw + 0.5), xr = (int)floor(X + hw - 0.5);
        if (fill_white) for (int x = xl; x <= xr; x++) put(g->c, x, y, mm_rgb(255, 255, 255));
    }
    if (!outline) return;
    int steps = (int)(2 * M_PI * R * 2) + 8;
    for (int i = 0; i < steps; i++) {
        double a = 2 * M_PI * i / steps;
        put(g->c, (int)floor(X + (R - 0.5) * cos(a)), (int)floor(Y + (R - 0.5) * sin(a)), g->ink);
    }
}
static void label(dc *g, const mm_jcdoc *d, const jpage *p)
{
    double cx = p->cx, cy = p->cy, ir = p->ir, or_ = p->or_;
    int l = D(g, cx - or_), t = D(g, cy - or_), r = D(g, cx + or_), b = D(g, cy + or_);
    if (d->has_label) {
        unsigned char lut[256];
        if (d->r.label_lighten) lighten_lut(lut, LIGHTEN_GAMMA);
        const unsigned char *lp = d->r.label_lighten ? lut : NULL;
        if (d->r.label_tile) {
            int tw = (int)lround(d->label.w * g->dpi / MM_JC_DEVICE_DPI), th = (int)lround(d->label.h * g->dpi / MM_JC_DEVICE_DPI);
            if (tw < 1) tw = 1;
            if (th < 1) th = 1;
            mm_rect clip = { l, t, r - l, b - t };
            for (int y = t; y < b; y += th)
                for (int x = l; x < r; x += tw) stretch(g->c, &d->label, x, y, x + tw, y + th, lp, &clip);
        } else stretch(g->c, &d->label, l, t, r, b, lp, NULL);
        double R = or_ * g->dpi, X = cx * g->dpi, Y = cy * g->dpi;
        for (int y = t; y < b; y++)
            for (int x = l; x < r; x++) {
                double dx = x + 0.5 - X, dy = y + 0.5 - Y;
                if (dx * dx + dy * dy > R * R) put(g->c, x, y, mm_rgb(255, 255, 255));
            }
    }
    disc(g, cx, cy, or_, 0, d->e->grid);
    disc(g, cx, cy, ir, 1, d->e->grid);
    if (d->e->mmlogo && d->has_mmart) {
        double mx = cx + (ir + or_) / 2;
        picture(g, &d->mmart, mx - 0.25, cy - 0.25, mx + 0.25, cy + 0.25, 0);
    }
    char co[128];
    snprintf(co, sizeof co, "Created On\n%s", d->date);
    mm_font *f8 = jfont(g, 8, 0, 0);
    int L = D(g, cx - or_ + 0.1), R2 = D(g, cx - ir - 0.1), T = D(g, cy - 0.25), B = D(g, cy + 0.25);
    int hgt = text_wrap(g, f8, co, L, T, R2, B, 1, 0);
    int off = (B - T - hgt) / 2;
    text_wrap(g, f8, co, L, T + off, R2, B + off, 1, 1);
    if (d->btitle[0]) {
        int tl = D(g, cx - 1.25), tr = D(g, cx + 1.25), tt = D(g, cy - ir - 1.1), tb = D(g, cy - ir);
        for (int pt = 36; pt >= 1; pt--) {
            mm_font *f = jfont(g, pt, 1, 0);
            if ((mm_text_width(f, d->btitle) <= tr - tl && line_h(f) <= tb - tt) || pt == 1) { text1(g, f, d->btitle, tl, tt, tr, tb, 1, 1); break; }
        }
    }
}
void mm_jc_render(mm_jcdoc *d, int page, mm_canvas *c, double dpi)
{
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, mm_rgb(255, 255, 255));
    if (!d || page < 0 || page >= d->e->npages) return;
    int mode = mm_text_get_mode();
    mm_text_set_mode(MM_TEXT_GRAY);
    dc g = { c, dpi, mm_rgb(0, 0, 0) };
    const jpage *p = &d->e->pg[page];
    for (int i = 0; i < p->nel; i++) {
        if (p->el[i] == EL_FRONT) front(&g, d, p);
        else if (p->el[i] == EL_BACK) back(&g, d, p);
        else label(&g, d, p);
    }
    if (d->e->created) {
        mm_font *f = jfont(&g, 18, 1, 1);
        const char *s = "CD Jewel Case Insert Created Using MusicFire Matchbox";
        if (p->landscape) text1(&g, f, s, D(&g, 0.5), D(&g, 7.75), D(&g, 10.5), D(&g, 8.25), 1, 0);
        else text1(&g, f, s, D(&g, 0.5), D(&g, 10.15), D(&g, 8.0), D(&g, 10.5), 1, 0);
    }
    mm_text_set_mode(mode);
}
