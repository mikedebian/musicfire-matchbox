#define _GNU_SOURCE
#include "print.h"
#include "../gfx/text.h"
#include "../gfx/image.h"
#include "../skin/ini.h"
#include "jewel.h"
#include <langinfo.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <zlib.h>
extern char **environ;
typedef struct { int on; char fmt[96]; double l, t, r, b; char font[64]; int size; uint32_t rgb; int wrap; } tl_text;
typedef struct { double l, t, r, b; char file[512]; } tl_bitmap;
typedef struct { double l, t, r, b; int shape; } tl_shape;
typedef struct {
    char name[128];
    int landscape;
    double off[4];
    double fw, fh; int fth;
    double pic[4]; int pth; int has_pic;
    int has_group; char gfont[64]; int gsize;
    tl_text f[10];
    struct { double x, y; char text[256]; } *texts; int ntexts;
    tl_bitmap *bmps; int nbmps;
    tl_shape *shapes; int nshapes;
} tl_layout;
static const char *tl_keys[10] = { "TrackName", "Artist", "AlbumName", "Genre", "Number", "Length", "Bitrate", "Bios", "Lyrics", "Notes" };
enum { TL_TITLE, TL_ARTIST, TL_ALBUM, TL_GENRE, TL_NUMBER, TL_LENGTH, TL_BITRATE, TL_BIOS, TL_LYRICS, TL_NOTES };
static tl_layout *g_tl; static int g_ntl;
static char g_data[1024];
static int split(char *s, char **tok, int max)
{
    int n = 0;
    while (n < max) {
        while (*s == ' ' || *s == '\t') s++;
        tok[n++] = s;
        char *c = strchr(s, ',');
        if (!c) break;
        *c = 0;
        s = c + 1;
    }
    for (int i = 0; i < n; i++) { size_t l = strlen(tok[i]); while (l && (tok[i][l - 1] == ' ' || tok[i][l - 1] == '\r')) tok[i][--l] = 0; }
    return n;
}
void mm_print_init(const char *data_dir)
{
    snprintf(g_data, sizeof g_data, "%s", data_dir);
    char p[1100];
    snprintf(p, sizeof p, "%s/TrackListConfig.ini", data_dir);
    mm_ini *ini = mm_ini_load(p);
    if (!ini) return;
    int n = mm_ini_int(ini, "Config", "NumEntries", 0);
    g_tl = calloc((size_t)(n > 0 ? n : 1), sizeof *g_tl);
    for (int e = 1; e <= n; e++) {
        char sec[32], buf[1024], *tok[16];
        snprintf(sec, sizeof sec, "Entry %d", e);
        if (!mm_ini_has_section(ini, sec)) continue;
        tl_layout *L = &g_tl[g_ntl++];
        const char *v;
        snprintf(L->name, sizeof L->name, "%s", (v = mm_ini_get(ini, sec, "Name")) ? v : sec);
        L->landscape = (v = mm_ini_get(ini, sec, "Orientation")) && !strncasecmp(v, "Land", 4);
        if ((v = mm_ini_get(ini, sec, "Offsets"))) { snprintf(buf, sizeof buf, "%s", v); int k = split(buf, tok, 4); for (int i = 0; i < k; i++) L->off[i] = atof(tok[i]); }
        if ((v = mm_ini_get(ini, sec, "FrameDim"))) { snprintf(buf, sizeof buf, "%s", v); int k = split(buf, tok, 3); if (k >= 2) { L->fw = atof(tok[0]); L->fh = atof(tok[1]); } if (k >= 3) L->fth = (int)atof(tok[2]); }
        if ((v = mm_ini_get(ini, sec, "PicDim"))) { snprintf(buf, sizeof buf, "%s", v); int k = split(buf, tok, 5); if (k >= 4) { for (int i = 0; i < 4; i++) L->pic[i] = atof(tok[i]); L->has_pic = 1; } if (k >= 5) L->pth = (int)atof(tok[4]); }
        if ((v = mm_ini_get(ini, sec, "Group"))) { snprintf(buf, sizeof buf, "%s", v); int k = split(buf, tok, 2); L->has_group = 1; snprintf(L->gfont, sizeof L->gfont, "%s", tok[0]); L->gsize = k > 1 ? atoi(tok[1]) : 24; }
        for (int f = 0; f < 10; f++) {
            if (!(v = mm_ini_get(ini, sec, tl_keys[f]))) continue;
            snprintf(buf, sizeof buf, "%s", v);
            int k = split(buf, tok, 11);
            if (k < 7) continue;
            tl_text *t = &L->f[f];
            t->on = 1;
            snprintf(t->fmt, sizeof t->fmt, "%s", tok[0]);
            t->l = atof(tok[1]); t->t = atof(tok[2]); t->r = atof(tok[3]); t->b = atof(tok[4]);
            snprintf(t->font, sizeof t->font, "%s", tok[5]);
            t->size = atoi(tok[6]);
            if (k >= 10) t->rgb = (uint32_t)(atoi(tok[7]) & 255) << 16 | (uint32_t)(atoi(tok[8]) & 255) << 8 | (uint32_t)(atoi(tok[9]) & 255);
            t->wrap = f >= TL_BIOS;
        }
        int nt = mm_ini_int(ini, sec, "TextN", 0), nb = mm_ini_int(ini, sec, "BitmapN", 0), ns = mm_ini_int(ini, sec, "ShapeN", 0);
        for (int i = 1; i <= nt; i++) {
            char key[24]; snprintf(key, sizeof key, "Text%d", i);
            if (!(v = mm_ini_get(ini, sec, key))) continue;
            snprintf(buf, sizeof buf, "%s", v);
            if (split(buf, tok, 3) < 3) continue;
            L->texts = realloc(L->texts, (size_t)(L->ntexts + 1) * sizeof *L->texts);
            L->texts[L->ntexts].x = atof(tok[0]); L->texts[L->ntexts].y = atof(tok[1]);
            snprintf(L->texts[L->ntexts].text, sizeof L->texts[L->ntexts].text, "%s", tok[2]);
            L->ntexts++;
        }
        for (int i = 1; i <= nb; i++) {
            char key[24]; snprintf(key, sizeof key, "Bitmap%d", i);
            if (!(v = mm_ini_get(ini, sec, key))) continue;
            snprintf(buf, sizeof buf, "%s", v);
            if (split(buf, tok, 5) < 5) continue;
            L->bmps = realloc(L->bmps, (size_t)(L->nbmps + 1) * sizeof *L->bmps);
            tl_bitmap *b = &L->bmps[L->nbmps++];
            b->l = atof(tok[0]); b->t = atof(tok[1]); b->r = atof(tok[2]); b->b = atof(tok[3]);
            snprintf(b->file, sizeof b->file, "%s", tok[4]);
            for (char *q = b->file; *q; q++) if (*q == '\\') *q = '/';
        }
        for (int i = 1; i <= ns; i++) {
            char key[24]; snprintf(key, sizeof key, "Shape%d", i);
            if (!(v = mm_ini_get(ini, sec, key))) continue;
            snprintf(buf, sizeof buf, "%s", v);
            if (split(buf, tok, 5) < 5) continue;
            L->shapes = realloc(L->shapes, (size_t)(L->nshapes + 1) * sizeof *L->shapes);
            tl_shape *s = &L->shapes[L->nshapes++];
            s->l = atof(tok[0]); s->t = atof(tok[1]); s->r = atof(tok[2]); s->b = atof(tok[3]); s->shape = atoi(tok[4]);
        }
    }
    mm_ini_free(ini);
}
int mm_print_layouts(void) { return g_ntl; }
const char *mm_print_layout_name(int k) { return k >= 1 && k <= g_ntl ? g_tl[k - 1].name : ""; }
typedef struct { int group; const mm_prtrack *t; const char *text; char sum[3][256]; } row;
typedef struct { int page; int group; double x, y; const mm_prtrack *t; const char *text; } place;
struct mm_printdoc {
    mm_printreq r;
    mm_jcdoc *jc;
    double pw, ph;
    int npages;
    row *rows; int nrows;
    int *pstart, *prepeat;
    int ncols, fields[5], grouped, summary;
    double colw[5];
    double lh;
    const tl_layout *L;
    place *pl; int npl;
    double ox, oy, aw, ah;
    char **gnames; int ngnames;
    mm_prtrack *sorted;
};
#define M_LEFT 0.75
#define M_TOP 0.60
#define M_RIGHT 0.60
#define M_BOTTOM 0.60
#define INSET 0.06
#define INDENT 0.13
#define LH (11.5 / 72.0)
static void page_size(double *w, double *h)
{
    *w = 8.5; *h = 11.0;
    const char *old = setlocale(LC_PAPER, NULL);
    char save[128]; snprintf(save, sizeof save, "%s", old ? old : "C");
    if (setlocale(LC_PAPER, "")) {
        union { char *s; unsigned w; } a, b;
        a.s = nl_langinfo(_NL_PAPER_WIDTH); b.s = nl_langinfo(_NL_PAPER_HEIGHT);
        if (a.w > 0 && b.w > 0 && a.w < 2000 && b.w < 2000) { *w = a.w / 25.4; *h = b.w / 25.4; }
    }
    setlocale(LC_PAPER, save);
}
static void field_text(const mm_prtrack *t, int f, char *out, size_t n)
{
    out[0] = 0;
    switch (f) {
    case MM_F_TIME:
        if (t->ms > 0) snprintf(out, n, "%2d:%02d", t->ms / 1000 / 60, t->ms / 1000 % 60);
        break;
    case MM_F_BITRATE: if (t->kbps > 0) snprintf(out, n, "%d", t->kbps); break;
    case MM_F_FILENAME: snprintf(out, n, "%s", t->path ? t->path : ""); break;
    case MM_F_TRACKNO:
        if (t->tag.track > 0) snprintf(out, n, "%s%d", t->tag.track < 10 ? "0" : "", t->tag.track);
        break;
    default: mm_tag_field(&t->tag, f, out, n); break;
    }
}
static int is_num(int f) { return f == MM_F_TIME || f == MM_F_BITRATE || f == MM_F_TRACKNO || f == MM_F_YEAR; }
static int num_of(const mm_prtrack *t, int f)
{
    return f == MM_F_TIME ? t->ms : f == MM_F_BITRATE ? t->kbps : f == MM_F_TRACKNO ? t->tag.track : t->tag.year;
}
static int g_k1, g_k2;
static int cmp_field(const mm_prtrack *a, const mm_prtrack *b, int f)
{
    if (!f) return 0;
    if (is_num(f)) return num_of(a, f) - num_of(b, f);
    char x[512], y[512];
    field_text(a, f, x, sizeof x); field_text(b, f, y, sizeof y);
    return strcasecmp(x, y);
}
static int cmp_tracks(const void *pa, const void *pb)
{
    const mm_prtrack *a = pa, *b = pb;
    int c = cmp_field(a, b, g_k1);
    return c ? c : cmp_field(a, b, g_k2);
}
static void add_row(mm_printdoc *d, row r)
{
    d->rows = realloc(d->rows, (size_t)(d->nrows + 1) * sizeof *d->rows);
    d->rows[d->nrows++] = r;
}
static int col_weight(int f)
{
    switch (f) {
    case MM_F_TITLE: case MM_F_ALBUM: return 60;
    case MM_F_ARTIST: return 40;
    case MM_F_TEMPO: case MM_F_MOOD: case MM_F_SITUATION: case MM_F_PREF: case MM_F_GENRE: return 20;
    case MM_F_FILENAME: return 80;
    default: return 15;
    }
}
static void paginate_rows(mm_printdoc *d, int header)
{
    int per = (int)((d->ph - M_TOP - M_BOTTOM) / d->lh) - header;
    if (per < 2) per = 2;
    d->npages = 0;
    int i = 0, group = -1;
    do {
        d->pstart = realloc(d->pstart, (size_t)(d->npages + 1) * sizeof *d->pstart);
        d->prepeat = realloc(d->prepeat, (size_t)(d->npages + 1) * sizeof *d->prepeat);
        d->pstart[d->npages] = i;
        int rep = d->grouped && i < d->nrows && !d->rows[i].group && group >= 0 ? group : -1;
        d->prepeat[d->npages] = rep;
        int room = per - (rep >= 0);
        for (int k = 0; k < room && i < d->nrows; k++, i++) if (d->rows[i].group) group = i;
        d->npages++;
    } while (i < d->nrows);
}
static void prepare_listing(mm_printdoc *d)
{
    const mm_printreq *r = &d->r;
    d->lh = LH;
    if (r->what == 1) {
        for (int g = 0; g < r->npls; g++) {
            add_row(d, (row){ 1, NULL, r->pls[g].name, { { 0 } } });
            for (int k = 0; k < r->pls[g].n; k++) add_row(d, (row){ 0, &r->pls[g].t[k], NULL, { { 0 } } });
        }
        d->grouped = 1;
        paginate_rows(d, 0);
        return;
    }
    int view = r->cols[0];
    d->summary = view == 1 || view == 2;
    if (d->summary) {
        d->fields[0] = view == 2 ? MM_F_ALBUM : MM_F_ARTIST;
        d->fields[1] = view == 2 ? MM_F_ARTIST : MM_F_ALBUM;
        d->fields[2] = MM_F_GENRE;
        d->ncols = 3;
        g_k1 = d->fields[0]; g_k2 = d->fields[1];
        qsort(d->sorted, (size_t)r->nlib, sizeof *d->sorted, cmp_tracks);
        for (int i = 0; i < r->nlib; i++) {
            row w = { 0, NULL, NULL, { { 0 } } };
            for (int c = 0; c < 3; c++) field_text(&d->sorted[i], d->fields[c], w.sum[c], sizeof w.sum[c]);
            if (d->nrows) {
                row *p = &d->rows[d->nrows - 1];
                if (!strcasecmp(p->sum[0], w.sum[0]) && !strcasecmp(p->sum[1], w.sum[1]) && !strcasecmp(p->sum[2], w.sum[2])) continue;
            }
            add_row(d, w);
        }
    } else {
        for (int c = 0; c < 5; c++) if (r->cols[c] > 2) d->fields[d->ncols++] = r->cols[c];
        if (!d->ncols) d->fields[d->ncols++] = MM_F_TITLE;
        d->grouped = d->fields[0] != MM_F_TITLE;
        g_k1 = d->fields[0]; g_k2 = r->sortby ? r->sortby : MM_F_TITLE;
        qsort(d->sorted, (size_t)r->nlib, sizeof *d->sorted, cmp_tracks);
        char prev[512] = "\x01";
        for (int i = 0; i < r->nlib; i++) {
            if (d->grouped) {
                char g[512];
                field_text(&d->sorted[i], d->fields[0], g, sizeof g);
                if (strcmp(g, prev)) {
                    snprintf(prev, sizeof prev, "%s", g);
                    d->gnames = realloc(d->gnames, (size_t)(d->ngnames + 1) * sizeof *d->gnames);
                    d->gnames[d->ngnames] = strdup(g);
                    add_row(d, (row){ 1, NULL, d->gnames[d->ngnames++], { { 0 } } });
                }
            }
            add_row(d, (row){ 0, &d->sorted[i], NULL, { { 0 } } });
        }
    }
    int sum = 0;
    for (int c = 0; c < d->ncols; c++) sum += col_weight(d->fields[c]);
    for (int c = 0; c < d->ncols; c++) d->colw[c] = (d->pw - M_LEFT - M_RIGHT) * col_weight(d->fields[c]) / sum;
    paginate_rows(d, 1);
}
static void prepare_enhanced(mm_printdoc *d)
{
    const tl_layout *L = d->L;
    if (L->landscape && d->pw < d->ph) { double t = d->pw; d->pw = d->ph; d->ph = t; }
    d->ox = 0.25 + L->off[0]; d->oy = 0.25 + L->off[1];
    d->aw = d->pw - d->ox - 0.25 - L->off[2]; d->ah = d->ph - d->oy - 0.25 - L->off[3];
    double fw = L->fw > 0.1 ? L->fw : 1, fh = L->fh > 0.1 ? L->fh : 1;
    int cols = (int)(d->aw / fw + 1e-6);
    if (cols < 1) cols = 1;
    double gh = L->has_group ? L->gsize * 1.2 / 72.0 : 0;
    int page = 0, x = 0;
    double y = 0;
    const mm_printreq *r = &d->r;
    int ng = r->what == 1 ? r->npls : 0;
    int view = r->cols[0] > 2 ? r->cols[0] : MM_F_ARTIST;
    if (r->what == 0) { g_k1 = view; g_k2 = r->sortby ? r->sortby : MM_F_TITLE; qsort(d->sorted, (size_t)r->nlib, sizeof *d->sorted, cmp_tracks); }
    int li = 0;
    for (int g = 0; r->what == 1 ? g < ng : li < r->nlib; g++) {
        const char *gname;
        const mm_prtrack *gt; int gn;
        if (r->what == 1) { gname = r->pls[g].name; gt = r->pls[g].t; gn = r->pls[g].n; }
        else {
            char a[512], b[512];
            field_text(&d->sorted[li], view, a, sizeof a);
            int e = li + 1;
            for (; e < r->nlib; e++) { field_text(&d->sorted[e], view, b, sizeof b); if (strcmp(a, b)) break; }
            d->gnames = realloc(d->gnames, (size_t)(d->ngnames + 1) * sizeof *d->gnames);
            gname = d->gnames[d->ngnames++] = strdup(a);
            gt = d->sorted + li; gn = e - li; li = e;
        }
        if (x) { x = 0; y += fh; }
        if (L->has_group) {
            if (y + gh + fh > d->ah + 1e-6 && y > 0) { page++; y = 0; }
            d->pl = realloc(d->pl, (size_t)(d->npl + 1) * sizeof *d->pl);
            d->pl[d->npl++] = (place){ page, 1, 0, y, NULL, gname };
            y += gh;
        }
        for (int k = 0; k < gn; k++) {
            if (y + fh > d->ah + 1e-6 && y > 0) { page++; y = 0; x = 0; }
            d->pl = realloc(d->pl, (size_t)(d->npl + 1) * sizeof *d->pl);
            d->pl[d->npl++] = (place){ page, 0, x * fw, y, &gt[k], NULL };
            if (++x >= cols) { x = 0; y += fh; }
        }
    }
    d->npages = page + 1;
}
mm_printdoc *mm_print_prepare(const mm_printreq *r)
{
    mm_printdoc *d = calloc(1, sizeof *d);
    d->r = *r;
    page_size(&d->pw, &d->ph);
    if (r->paper_w > 1 && r->paper_h > 1) { d->pw = r->paper_w; d->ph = r->paper_h; }
    if (r->landscape) { double t = d->pw; d->pw = d->ph; d->ph = t; }
    if (r->nlib > 0) {
        d->sorted = malloc((size_t)r->nlib * sizeof *d->sorted);
        memcpy(d->sorted, r->lib, (size_t)r->nlib * sizeof *d->sorted);
    }
    if (r->layout >= 1 && r->layout <= g_ntl) { d->L = &g_tl[r->layout - 1]; prepare_enhanced(d); }
    else prepare_listing(d);
    if (d->npages < 1) d->npages = 1;
    return d;
}
int mm_print_pages(const mm_printdoc *d) { return d->jc ? mm_jc_pages(d->jc) : d->npages; }
void mm_print_page_size(const mm_printdoc *d, int page, double *w, double *h, int *landscape)
{
    if (d->jc) { mm_jc_page_inches(d->jc, page, w, h, landscape); return; }
    *w = d->pw; *h = d->ph;
    if (landscape) *landscape = 0;
}
mm_printdoc *mm_print_jewel(mm_jcdoc *jc)
{
    if (!jc) return NULL;
    mm_printdoc *d = calloc(1, sizeof *d);
    d->jc = jc;
    return d;
}
void mm_print_free(mm_printdoc *d)
{
    if (!d) return;
    mm_jc_free(d->jc);
    for (int i = 0; i < d->ngnames; i++) free(d->gnames[i]);
    free(d->gnames); free(d->rows); free(d->pstart); free(d->prepeat); free(d->pl); free(d->sorted);
    free(d);
}
static mm_font *font(const char *face, double pt, int bold, double dpi)
{
    char spec[128];
    int p = (int)lround(pt * dpi / 96.0);
    snprintf(spec, sizeof spec, "%s,%d,%s", face && *face ? face : "Arial", p < 1 ? 1 : p, bold ? "FW_BOLD" : "FW_NORMAL");
    return mm_font_get(spec);
}
static int I(double in, double dpi) { return (int)lround(in * dpi); }
static void text_at(mm_canvas *c, mm_font *f, const char *s, double x, double y, double w, double h, double dpi, uint32_t col)
{
    mm_text_draw(c, f, s, (mm_rect){ I(x, dpi), I(y, dpi), I(w, dpi), I(h, dpi) }, MM_ALIGN_LEFT, col);
}
static void line_h(mm_canvas *c, double x0, double x1, double y, int th, double dpi)
{
    mm_fill(c, (mm_rect){ I(x0, dpi), I(y, dpi), I(x1, dpi) - I(x0, dpi), th }, mm_rgb(0, 0, 0));
}
static void line_v(mm_canvas *c, double x, double y0, double y1, int th, double dpi)
{
    mm_fill(c, (mm_rect){ I(x, dpi), I(y0, dpi), th, I(y1, dpi) - I(y0, dpi) }, mm_rgb(0, 0, 0));
}
static void frame(mm_canvas *c, mm_rect r, int th)
{
    if (th <= 0) return;
    uint32_t k = mm_rgb(0, 0, 0);
    mm_fill(c, (mm_rect){ r.x, r.y, r.w, th }, k); mm_fill(c, (mm_rect){ r.x, r.y + r.h - th, r.w, th }, k);
    mm_fill(c, (mm_rect){ r.x, r.y, th, r.h }, k); mm_fill(c, (mm_rect){ r.x + r.w - th, r.y, th, r.h }, k);
}
int mm_print_page_lines(const mm_printdoc *d, int page, int *out, int max)
{
    if (page < 0 || page >= d->npages || !d->pstart) return 0;
    int n = 0, start = d->pstart[page], end = page + 1 < d->npages ? d->pstart[page + 1] : d->nrows;
    if (d->prepeat && d->prepeat[page] >= 0 && n < max) out[n++] = d->prepeat[page];
    for (int i = start; i < end && n < max; i++) out[n++] = i;
    return n;
}
static void render_listing(mm_printdoc *d, int page, mm_canvas *c, double dpi)
{
    mm_font *fn = font("Arial", 10, 0, dpi), *fb = font("Arial", 10, 1, dpi);
    int pen = (int)(dpi / 100) > 0 ? (int)(dpi / 100) : 1;
    double lh = d->lh, y = M_TOP;
    double right = d->pw - M_RIGHT;
    uint32_t black = mm_rgb(0, 0, 0);
    int playlist = d->r.what == 1;
    if (!playlist) {
        double x = M_LEFT;
        for (int k = 0; k < d->ncols; k++) {
            text_at(c, fb, mm_field_name(d->fields[k]), x + INSET, y, d->colw[k] - INSET - 1.0 / dpi, lh, dpi, black);
            x += d->colw[k];
        }
        line_h(c, M_LEFT, x, y + lh - 2.0 / dpi, pen, dpi);
        y += lh;
    }
    int rows[512];
    int n = mm_print_page_lines(d, page, rows, 512);
    for (int j = 0; j < n; j++) {
        const row *w = &d->rows[rows[j]];
        if (w->group) {
            text_at(c, fb, w->text, M_LEFT + INSET, y, right - M_LEFT - INSET, lh, dpi, black);
        } else if (playlist) {
            char s[700];
            snprintf(s, sizeof s, "\"%s\" by %s", w->t->tag.title[0] ? w->t->tag.title : (w->t->path ? w->t->path : ""), w->t->tag.artist);
            text_at(c, fn, s, M_LEFT + INSET + INDENT, y, right - M_LEFT - INSET - INDENT, lh, dpi, black);
        } else {
            double x = M_LEFT;
            for (int k = 0; k < d->ncols; k++) {
                char s[512];
                if (d->summary) snprintf(s, sizeof s, "%s", w->sum[k]);
                else field_text(w->t, k == 0 && d->grouped ? MM_F_TITLE : d->fields[k], s, sizeof s);
                double ind = k == 0 && d->grouped ? INDENT : 0;
                text_at(c, fn, s, x + INSET + ind, y, d->colw[k] - INSET - ind - 1.0 / dpi, lh, dpi, black);
                x += d->colw[k];
            }
        }
        y += lh;
    }
    if (!playlist && d->r.gridlines) {
        double bottom = d->ph - M_BOTTOM, x = M_LEFT;
        line_v(c, x, M_TOP, bottom, pen, dpi);
        for (int k = 0; k < d->ncols; k++) { x += d->colw[k]; line_v(c, x, M_TOP, bottom, pen, dpi); }
        line_h(c, M_LEFT, right, M_TOP, pen, dpi);
        line_h(c, M_LEFT, right, bottom, pen, dpi);
    }
    if (playlist || d->r.pagenums) {
        char s[32];
        snprintf(s, sizeof s, "Page %d", page + 1);
        int tw = mm_text_width(fn, s);
        mm_text_draw(c, fn, s, (mm_rect){ c->w / 2 - tw / 2, c->h - I(lh, dpi) - 5 * (int)(dpi / 300 + 1), tw + 2, I(lh, dpi) }, MM_ALIGN_LEFT, black);
    }
}
static void wrap_text(mm_canvas *c, mm_font *f, const char *s, mm_rect r, int lh, uint32_t col)
{
    char line[1024];
    int y = r.y;
    while (*s && y + lh <= r.y + r.h) {
        size_t n = strcspn(s, "\r\n"), take = n;
        if (n > sizeof line - 1) n = take = sizeof line - 1;
        memcpy(line, s, n); line[n] = 0;
        if (mm_text_width(f, line) > r.w) {
            size_t sp = 0, k;
            for (k = 1; k <= n; k++) { memcpy(line, s, k); line[k] = 0; if (mm_text_width(f, line) > r.w) break; if (s[k] == ' ') sp = k; }
            take = sp ? sp : k > 1 ? k - 1 : 1;
            memcpy(line, s, take); line[take] = 0;
        }
        mm_text_draw(c, f, line, (mm_rect){ r.x, y, r.w, lh }, MM_ALIGN_LEFT, col);
        y += lh;
        s += take;
        while (*s == ' ') s++;
        if (*s == '\r') s++;
        if (*s == '\n') s++;
    }
}
static void blit_scaled(mm_canvas *c, const mm_canvas *img, mm_rect r)
{
    for (int y = 0; y < r.h; y++) {
        int dy = r.y + y;
        if (dy < 0 || dy >= c->h) continue;
        int sy = (int)((long long)y * img->h / r.h);
        for (int x = 0; x < r.w; x++) {
            int dx = r.x + x;
            if (dx < 0 || dx >= c->w) continue;
            c->px[dy * c->stride + dx] = img->px[sy * img->stride + (int)((long long)x * img->w / r.w)];
        }
    }
}
static void render_enhanced(mm_printdoc *d, int page, mm_canvas *c, double dpi)
{
    const tl_layout *L = d->L;
    int scale = (int)lround(dpi / 300.0) > 0 ? (int)lround(dpi / 300.0) : 1;
    for (int i = 0; i < d->npl; i++) {
        const place *p = &d->pl[i];
        if (p->page != page) continue;
        double fx = d->ox + p->x, fy = d->oy + p->y;
        if (p->group) {
            mm_font *f = font(L->gfont, L->gsize, 0, dpi);
            text_at(c, f, p->text, fx, fy, d->aw, L->gsize * 1.2 / 72.0, dpi, mm_rgb(0, 0, 0));
            continue;
        }
        const mm_prtrack *t = p->t;
        frame(c, (mm_rect){ I(fx, dpi), I(fy, dpi), I(L->fw, dpi), I(L->fh, dpi) }, L->fth * scale);
        mm_tagx x = { 0 };
        int need_x = L->has_pic || L->f[TL_BIOS].on || L->f[TL_LYRICS].on || L->f[TL_NOTES].on;
        if (need_x && t->path) mm_tags_read_x(t->path, &x);
        if (L->has_pic) {
            mm_rect pr = { I(fx + L->pic[0], dpi), I(fy + L->pic[1], dpi), I(L->pic[2] - L->pic[0], dpi), I(L->pic[3] - L->pic[1], dpi) };
            mm_canvas img;
            if (x.art && !mm_image_decode(x.art, x.artn, &img)) { blit_scaled(c, &img, pr); mm_canvas_free(&img); }
            frame(c, pr, L->pth * scale);
        }
        for (int f = 0; f < 10; f++) {
            const tl_text *s = &L->f[f];
            if (!s->on) continue;
            char v[600] = "", out[1200];
            switch (f) {
            case TL_TITLE: snprintf(v, sizeof v, "%s", t->tag.title); break;
            case TL_ARTIST: snprintf(v, sizeof v, "%s", t->tag.artist); break;
            case TL_ALBUM: snprintf(v, sizeof v, "%s", t->tag.album); break;
            case TL_GENRE: snprintf(v, sizeof v, "%s", t->tag.genre); break;
            case TL_NUMBER: if (t->tag.track > 0) snprintf(v, sizeof v, "%d", t->tag.track); break;
            case TL_LENGTH: if (t->ms > 0) snprintf(v, sizeof v, "%d:%02d", t->ms / 60000, t->ms / 1000 % 60); break;
            case TL_BITRATE: if (t->kbps > 0) snprintf(v, sizeof v, "%d", t->kbps); break;
            }
            const char *val = f == TL_BIOS ? x.bio : f == TL_LYRICS ? x.lyrics : f == TL_NOTES ? x.notes : v;
            if (!val || !*val) continue;
            const char *ps = strstr(s->fmt, "%s");
            if (ps && f < TL_BIOS) snprintf(out, sizeof out, "%.*s%s%s", (int)(ps - s->fmt), s->fmt, val, ps + 2);
            mm_font *fo = font(s->font, s->size, 0, dpi);
            mm_rect r = { I(fx + s->l, dpi), I(fy + s->t, dpi), I(s->r - s->l, dpi), I(s->b - s->t, dpi) };
            int lh = (int)lround(s->size * 1.15 / 72.0 * dpi);
            if (s->wrap) wrap_text(c, fo, val, r, lh > 0 ? lh : 1, mm_rgb(s->rgb >> 16 & 255, s->rgb >> 8 & 255, s->rgb & 255));
            else mm_text_draw(c, fo, ps ? out : val, (mm_rect){ r.x, r.y, r.w, lh }, MM_ALIGN_LEFT, mm_rgb(s->rgb >> 16 & 255, s->rgb >> 8 & 255, s->rgb & 255));
        }
        for (int k = 0; k < L->ntexts; k++)
            text_at(c, font("Arial", 10, 0, dpi), L->texts[k].text, fx + L->texts[k].x, fy + L->texts[k].y, L->fw - L->texts[k].x, 12 / 72.0, dpi, mm_rgb(0, 0, 0));
        for (int k = 0; k < L->nbmps; k++) {
            char path[1600]; mm_canvas img;
            snprintf(path, sizeof path, "%s/%s", g_data, L->bmps[k].file);
            if (!mm_image_load(path, &img)) {
                blit_scaled(c, &img, (mm_rect){ I(fx + L->bmps[k].l, dpi), I(fy + L->bmps[k].t, dpi), I(L->bmps[k].r - L->bmps[k].l, dpi), I(L->bmps[k].b - L->bmps[k].t, dpi) });
                mm_canvas_free(&img);
            }
        }
        for (int k = 0; k < L->nshapes; k++) {
            mm_rect r = { I(fx + L->shapes[k].l, dpi), I(fy + L->shapes[k].t, dpi), I(L->shapes[k].r - L->shapes[k].l, dpi), I(L->shapes[k].b - L->shapes[k].t, dpi) };
            if (L->shapes[k].shape == 0) frame(c, r, scale);
            else {
                double a = r.w / 2.0, b = r.h / 2.0;
                for (int s = 0; s < 720; s++) {
                    double th = s * M_PI / 360;
                    int px = r.x + (int)lround(a + a * cos(th)), py = r.y + (int)lround(b + b * sin(th));
                    mm_fill(c, (mm_rect){ px, py, scale, scale }, mm_rgb(0, 0, 0));
                }
            }
        }
        mm_tagx_free(&x);
    }
}
void mm_print_render(mm_printdoc *d, int page, mm_canvas *c, double dpi)
{
    if (d->jc) { mm_jc_render(d->jc, page, c, dpi); return; }
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, mm_rgb(255, 255, 255));
    if (page < 0 || page >= d->npages) return;
    int mode = mm_text_get_mode();
    mm_text_set_mode(MM_TEXT_GRAY);
    if (d->L) render_enhanced(d, page, c, dpi);
    else render_listing(d, page, c, dpi);
    mm_text_set_mode(mode);
}
int mm_print_pdf(mm_printdoc *d, const char *path, int from, int to, double dpi)
{
    int np = mm_print_pages(d);
    if (from < 0) from = 0;
    if (to < 0 || to >= np) to = np - 1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int n = to - from + 1, nobj = 2 + 3 * n;
    long *off = calloc((size_t)nobj + 1, sizeof *off);
    fprintf(f, "%%PDF-1.4\n%%\xe2\xe3\xcf\xd3\n");
    off[1] = ftell(f);
    fprintf(f, "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    int ok = 1;
    for (int i = 0; i < n && ok; i++) {
        int po = 3 + 3 * i;
        double lw, lh2; int land = 0;
        mm_print_page_size(d, from + i, &lw, &lh2, &land);
        double pw = land ? lh2 : lw, ph = land ? lw : lh2;
        int W = (int)lround(pw * dpi), H = (int)lround(ph * dpi);
        double wpt = pw * 72, hpt = ph * 72;
        mm_canvas c, lc;
        if (mm_canvas_init(&c, W, H)) { ok = 0; break; }
        if (land) {
            if (mm_canvas_init(&lc, H, W)) { mm_canvas_free(&c); ok = 0; break; }
            mm_print_render(d, from + i, &lc, dpi);
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) c.px[y * c.stride + x] = lc.px[x * lc.stride + (H - 1 - y)];
            mm_canvas_free(&lc);
        } else mm_print_render(d, from + i, &c, dpi);
        unsigned char *rgb = malloc((size_t)W * 3);
        off[po] = ftell(f);
        fprintf(f, "%d 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Resources << /XObject << /Im0 %d 0 R >> >> /Contents %d 0 R >>\nendobj\n",
                po, wpt, hpt, po + 2, po + 1);
        char cs[128];
        int cl = snprintf(cs, sizeof cs, "q %.2f 0 0 %.2f 0 0 cm /Im0 Do Q\n", wpt, hpt);
        off[po + 1] = ftell(f);
        fprintf(f, "%d 0 obj\n<< /Length %d >>\nstream\n%sendstream\nendobj\n", po + 1, cl, cs);
        z_stream z; memset(&z, 0, sizeof z);
        deflateInit(&z, 6);
        size_t cap = (size_t)W * 3 * 64 + 1024, used = 0;
        unsigned char *zb = malloc(cap);
        for (int y = 0; y < H; y++) {
            const uint32_t *s = c.px + y * c.stride;
            for (int x = 0; x < W; x++) { rgb[3 * x] = (unsigned char)(s[x] >> 16); rgb[3 * x + 1] = (unsigned char)(s[x] >> 8); rgb[3 * x + 2] = (unsigned char)s[x]; }
            z.next_in = rgb; z.avail_in = (uInt)(W * 3);
            int flush = y == H - 1 ? Z_FINISH : Z_NO_FLUSH;
            do {
                if (cap - used < 65536) { cap *= 2; zb = realloc(zb, cap); }
                z.next_out = zb + used; z.avail_out = (uInt)(cap - used);
                deflate(&z, flush);
                used = cap - z.avail_out;
            } while (z.avail_in || (flush == Z_FINISH && z.avail_out == 0));
        }
        deflateEnd(&z);
        off[po + 2] = ftell(f);
        fprintf(f, "%d 0 obj\n<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length %zu >>\nstream\n",
                po + 2, W, H, used);
        if (fwrite(zb, 1, used, f) != used) ok = 0;
        fprintf(f, "\nendstream\nendobj\n");
        free(zb); free(rgb);
        mm_canvas_free(&c);
    }
    off[2] = ftell(f);
    fprintf(f, "2 0 obj\n<< /Type /Pages /Count %d /Kids [", n);
    for (int i = 0; i < n; i++) fprintf(f, " %d 0 R", 3 + 3 * i);
    fprintf(f, " ] >>\nendobj\n");
    long xref = ftell(f);
    fprintf(f, "xref\n0 %d\n0000000000 65535 f \n", nobj + 1);
    for (int i = 1; i <= nobj; i++) fprintf(f, "%010ld 00000 n \n", off[i]);
    fprintf(f, "trailer\n<< /Size %d /Root 1 0 R /Info << /Title (MusicFire Matchbox Print Job) /Producer (MusicFire Matchbox) >> >>\nstartxref\n%ld\n%%%%EOF\n", nobj + 1, xref);
    if (fclose(f)) ok = 0;
    free(off);
    return ok ? 0 : -1;
}
