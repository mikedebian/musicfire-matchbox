#define _GNU_SOURCE
#include "ddf.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
static const uint16_t cp_hi[32] = {
    0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017d, 0,
    0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178 };
void mm_ddf_cp_to_utf8(const unsigned char *s, size_t n, char *out, size_t on)
{
    size_t o = 0;
    for (size_t i = 0; i < n && s[i]; i++) {
        unsigned c = s[i];
        if (c >= 0x80 && c < 0xa0) c = cp_hi[c - 0x80] ? cp_hi[c - 0x80] : '?';
        char b[4]; int k;
        if (c < 0x80) { b[0] = (char)c; k = 1; }
        else if (c < 0x800) { b[0] = (char)(0xc0 | c >> 6); b[1] = (char)(0x80 | (c & 0x3f)); k = 2; }
        else { b[0] = (char)(0xe0 | c >> 12); b[1] = (char)(0x80 | ((c >> 6) & 0x3f)); b[2] = (char)(0x80 | (c & 0x3f)); k = 3; }
        if (o + (size_t)k + 1 > on) break;
        memcpy(out + o, b, (size_t)k); o += (size_t)k;
    }
    if (on) out[o] = 0;
}
void mm_ddf_utf8_to_cp(const char *s, char *out, size_t on)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t o = 0;
    while (*p && o + 1 < on) {
        unsigned c = *p++;
        if (c >= 0x80) {
            int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
            c &= more == 3 ? 0x07 : more == 2 ? 0x0f : 0x1f;
            for (int i = 0; i < more && (*p & 0xc0) == 0x80; i++) c = c << 6 | (*p++ & 0x3f);
            if (!more) c = '?';
        }
        unsigned char b = '?';
        if (c < 0x80 || (c >= 0xa0 && c < 0x100)) b = (unsigned char)c;
        else for (int i = 0; i < 32; i++) if (cp_hi[i] == c) { b = (unsigned char)(0x80 + i); break; }
        out[o++] = (char)b;
    }
    if (on) out[o] = 0;
}
void mm_ddfx_free(mm_ddfx *x)
{
    if (!x) return;
    free(x->f88); free(x->f34c); free(x->track_s); free(x->year_s);
    free(x);
}
typedef struct { const unsigned char *b; size_t n, pos; } rd;
static uint32_t le32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd32(rd *r)
{
    unsigned char t[4] = { 0 };
    size_t k = r->n - r->pos < 4 ? r->n - r->pos : 4;
    memcpy(t, r->b + r->pos, k);
    r->pos += k;
    return le32(t);
}
static char *rdstr(rd *r, int *had)
{
    *had = 0;
    if (r->pos >= r->n) return NULL;
    uint32_t cnt = 0;
    if (r->n - r->pos >= 4) cnt = le32(r->b + r->pos);
    else { unsigned char t[4] = { 0 }; memcpy(t, r->b + r->pos, r->n - r->pos); cnt = le32(t); }
    r->pos += 4;
    if (!cnt) return NULL;
    size_t sz = cnt;
    if (r->pos > r->n) r->pos = r->n;
    if (r->pos + sz > r->n) sz = r->n - r->pos;
    size_t units = sz / 2;
    unsigned char *lo = malloc(units + 1);
    if (!lo) { r->pos += units * 2; return NULL; }
    for (size_t i = 0; i < units; i++) lo[i] = r->b[r->pos + 2 * i];
    lo[units] = 0;
    r->pos += units * 2;
    *had = 1;
    size_t on = units * 3 + 1;
    char *out = malloc(on);
    if (out) mm_ddf_cp_to_utf8(lo, units, out, on);
    free(lo);
    return out;
}
static void cpy(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }
static const int v1_fields[] = {
    0x5c0, 0x1c, 0x38, 0x54, 0x70, 0x8c, 0xa8, 0xc4, 0xe0, 0xec, 0xf8, 0x104, 0x110, 0x11c, 0x128, 0x134, 0x140,
    0x14c, 0x158, 0x164, 0x170, 0x17c, 0x188, 0x194, 0x1a0, 0x1ac, 0x1b8, 0x1c4, 0x1d0, 0x1dc, 0x1e8, 0x1f4, 0x200,
    0x20c, 0x218, 0x224, 0x230, 0x23c, 0x248, 0x250, 0x25c, 0x264, 0x26c, 0x278, 0x280, 0x288, 0x294, 0x2a0, 0x2ac,
    0x2b8, 0x2c4, 0x2d0, 0x2dc, 0x2e8, 0x2f4, 0x2fc, 0x308 };
#define NV1 (int)(sizeof v1_fields / sizeof v1_fields[0])
static const char *v1_get(char *const *v, int off)
{
    for (int i = 0; i < NV1; i++) if (v1_fields[i] == off) return v[i];
    return NULL;
}
static int add_track(mm_library *l)
{
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 256;
        mm_libtrack *x = realloc(l->t, (size_t)nc * sizeof *x);
        if (!x) return -1;
        l->t = x; l->cap = nc;
    }
    memset(&l->t[l->n], 0, sizeof l->t[0]);
    return l->n++;
}
static int v1_song(const char *file, mm_library *l)
{
    FILE *f = fopen(file, "rb");
    if (!f) return -1;
    struct stat st;
    if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode)) { fclose(f); return -1; }
    size_t n = (size_t)st.st_size;
    unsigned char *b = malloc(n ? n : 1);
    if (!b) { fclose(f); return -1; }
    n = fread(b, 1, n, f);
    fclose(f);
    rd r = { b, n, 0 };
    r.pos = n < 8 ? n : 8;
    char *v[NV1]; int had;
    for (int i = 0; i < NV1; i++) v[i] = rdstr(&r, &had);
    for (int i = 0; i < 3; i++) free(rdstr(&r, &had));
    rd32(&r);
    uint32_t artn = rd32(&r);
    r.pos = artn > r.n - r.pos ? r.n : r.pos + artn;
    for (int i = 0; i < 7; i++) free(rdstr(&r, &had));
    uint32_t plays = rd32(&r), ms = rd32(&r);
    rd32(&r);
    uint32_t kbps = rd32(&r);
    free(rdstr(&r, &had));
    free(b);
    int k = add_track(l);
    if (k < 0) { for (int i = 0; i < NV1; i++) free(v[i]); return -1; }
    mm_libtrack *t = &l->t[k];
    const char *path = v1_get(v, 0x5c0), *title = v1_get(v, 0x1b8);
    t->path = strdup(path ? path : "");
    mm_tag g;
    memset(&g, 0, sizeof g);
    cpy(g.title, sizeof g.title, title);
    cpy(g.album, sizeof g.album, v1_get(v, 0x200)); cpy(g.artist, sizeof g.artist, v1_get(v, 0x1d0));
    cpy(g.genre, sizeof g.genre, v1_get(v, 0x230)); cpy(g.tempo, sizeof g.tempo, v1_get(v, 0x1c));
    cpy(g.mood, sizeof g.mood, v1_get(v, 0x38)); cpy(g.situation, sizeof g.situation, v1_get(v, 0x54));
    cpy(g.pref, sizeof g.pref, v1_get(v, 0x70));
    cpy(g.artist_url, sizeof g.artist_url, v1_get(v, 0x2a0)); cpy(g.commercial, sizeof g.commercial, v1_get(v, 0x2b8));
    cpy(g.file_url, sizeof g.file_url, v1_get(v, 0x294));
    const char *tr = v1_get(v, 0x23c), *yr = v1_get(v, 0x20c), *f88 = v1_get(v, 0x8c);
    g.track = tr ? atoi(tr) : 0;
    g.year = yr ? atoi(yr) : 0;
    mm_lib_set_tag(t, &g);
    t->ms = (int)ms; t->kbps = (int)kbps;
    mm_ddfx *x = calloc(1, sizeof *x);
    if (x) {
        x->plays = (int)plays;
        if (f88) { x->f88 = strdup(f88); x->f88_set = 1; }
        if (tr) x->track_s = strdup(tr);
        if (yr) x->year_s = strdup(yr);
    }
    t->ddf = x;
    for (int i = 0; i < NV1; i++) free(v[i]);
    return 0;
}
static int read_all(const char *path, unsigned char **out, size_t *on)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    unsigned char *buf = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (n == cap) { cap = cap ? cap * 2 : 1 << 16; unsigned char *x = realloc(buf, cap); if (!x) { free(buf); fclose(f); return -1; } buf = x; }
        size_t k = fread(buf + n, 1, cap - n, f);
        if (!k) break;
        n += k;
    }
    fclose(f);
    *out = buf; *on = n;
    return 0;
}
static int is_v1(const unsigned char *buf, size_t n)
{
    if (n < MM_DDF_HDR) return 0;
    char head[MM_DDF_HDR + 1];
    memcpy(head, buf, MM_DDF_HDR); head[MM_DDF_HDR] = 0;
    return atoi(head) >= 4 && le32(buf + 0xc) == 1;
}
int mm_ddf_v1_check(const char *path)
{
    unsigned char *buf; size_t n;
    if (read_all(path, &buf, &n)) return 0;
    int r = is_v1(buf, n);
    free(buf);
    return r;
}
struct mm_ddf_v1 {
    char path[1100], dir[1100];
    unsigned char *buf;
    size_t n;
    rd r;
    int count, i;
    mm_library *l;
};
mm_ddf_v1 *mm_ddf_v1_begin(const char *path, mm_library *l)
{
    mm_ddf_v1 *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    if (read_all(path, &c->buf, &c->n) || !is_v1(c->buf, c->n)) { free(c->buf); free(c); return NULL; }
    snprintf(c->path, sizeof c->path, "%s", path);
    char sav[1200];
    snprintf(sav, sizeof sav, "%s.sav", path);
    FILE *o = fopen(sav, "wb");
    if (o) { if (fwrite(c->buf, 1, c->n, o) != c->n) {} fclose(o); }
    snprintf(c->dir, sizeof c->dir, "%s", path);
    char *sl = strrchr(c->dir, '/');
    if (sl) sl[1] = 0; else c->dir[0] = 0;
    memcpy(l->ddf_hdr, c->buf, MM_DDF_HDR);
    c->r = (rd){ c->buf, c->n, MM_DDF_HDR };
    c->count = (int)le32(c->buf + 0x14);
    c->l = l;
    return c;
}
int mm_ddf_v1_count(const mm_ddf_v1 *c) { return c->count; }
int mm_ddf_v1_percent(const mm_ddf_v1 *c) { return c->count > 0 ? (int)((long long)c->i * 100 / c->count) : 0; }
int mm_ddf_v1_step(mm_ddf_v1 *c)
{
    rd *r = &c->r;
    if (c->i >= c->count || r->pos >= r->n) return 0;
    uint32_t a = rd32(r);
    rd32(r);
    if (a == 0) {
        r->pos = r->n - r->pos < 8 ? r->n : r->pos + 8;
        int had;
        char *name = rdstr(r, &had);
        free(rdstr(r, &had));
        r->pos = r->n - r->pos < 0x40 ? r->n : r->pos + 0x40;
        char file[2200];
        snprintf(file, sizeof file, "%s%s", c->dir, name ? name : "");
        for (char *p = file + strlen(c->dir); *p; p++) if (*p == '\\') *p = '/';
        free(name);
        if (v1_song(file, c->l)) return MM_DDF_EV1;
    } else r->pos = a > r->n - r->pos ? r->n : r->pos + a;
    c->i++;
    return c->i < c->count && r->pos < r->n ? 1 : 0;
}
int mm_ddf_v1_end(mm_ddf_v1 *c, int ok)
{
    int rr = 0;
    if (ok && mm_ddf_save(c->path, c->l)) rr = MM_DDF_EOPEN;
    free(c->buf);
    free(c);
    return rr;
}
int mm_ddf_load(const char *path, mm_library *l)
{
    unsigned char *buf = NULL;
    size_t n = 0;
    if (read_all(path, &buf, &n)) {
        if (mm_ddf_create(path) || read_all(path, &buf, &n)) return MM_DDF_EOPEN;
    }
    memset(l->ddf_hdr, 0, sizeof l->ddf_hdr);
    if (n < MM_DDF_HDR) {
        free(buf);
        memcpy(l->ddf_hdr, "6.00.4044", 9);
        l->ddf_hdr[0xc] = 2;
        return mm_ddf_save(path, l) ? MM_DDF_EOPEN : MM_DDF_OK;
    }
    memcpy(l->ddf_hdr, buf, MM_DDF_HDR);
    char head[MM_DDF_HDR + 1];
    memcpy(head, buf, MM_DDF_HDR); head[MM_DDF_HDR] = 0;
    if (atoi(head) < 4) { free(buf); return MM_DDF_EPRE4X; }
    if (le32(buf + 0xc) == 1) {
        free(buf);
        mm_library *x = calloc(1, sizeof *x);
        if (!x) return MM_DDF_EOPEN;
        mm_ddf_v1 *c = mm_ddf_v1_begin(path, x);
        if (!c) { free(x); return MM_DDF_EOPEN; }
        int st;
        while ((st = mm_ddf_v1_step(c)) == 1) {}
        int rr = mm_ddf_v1_end(c, st == 0);
        mm_lib_free(x);
        if (st < 0) return st;
        if (rr) return rr;
        return mm_ddf_load(path, l);
    }
    rd r = { buf, n, MM_DDF_HDR };
    while (r.pos < r.n) {
        rd32(&r);
        char *s[16] = { 0 }; int had[16];
        for (int i = 0; i < 12; i++) s[i] = rdstr(&r, &had[i]);
        uint32_t ms = rd32(&r), plays = rd32(&r), kbps = rd32(&r);
        for (int i = 12; i < 16; i++) s[i] = rdstr(&r, &had[i]);
        for (int i = 0; i < 44; i++) { int h; free(rdstr(&r, &h)); }
        if (l->n == l->cap) {
            int nc = l->cap ? l->cap * 2 : 256;
            mm_libtrack *x = realloc(l->t, (size_t)nc * sizeof *x);
            if (!x) { for (int i = 0; i < 16; i++) free(s[i]); break; }
            l->t = x; l->cap = nc;
        }
        mm_libtrack *t = &l->t[l->n++];
        memset(t, 0, sizeof *t);
        t->path = strdup(s[9] ? s[9] : "");
        mm_tag g;
        memset(&g, 0, sizeof g);
        cpy(g.title, sizeof g.title, s[0] ? s[0] : s[9]); cpy(g.album, sizeof g.album, s[1]); cpy(g.artist, sizeof g.artist, s[2]);
        cpy(g.genre, sizeof g.genre, s[3]); cpy(g.tempo, sizeof g.tempo, s[4]); cpy(g.mood, sizeof g.mood, s[5]);
        cpy(g.situation, sizeof g.situation, s[6]); cpy(g.pref, sizeof g.pref, s[7]);
        g.track = s[11] ? atoi(s[11]) : 0;
        cpy(g.artist_url, sizeof g.artist_url, s[12]); cpy(g.commercial, sizeof g.commercial, s[13]);
        cpy(g.file_url, sizeof g.file_url, s[14]);
        g.year = s[15] ? atoi(s[15]) : 0;
        mm_lib_set_tag(t, &g);
        t->ms = (int)ms; t->kbps = (int)kbps;
        mm_ddfx *x = calloc(1, sizeof *x);
        if (x) {
            x->f88 = s[8]; x->f88_set = had[8]; s[8] = NULL;
            x->f34c = s[10]; x->f34c_set = had[10]; s[10] = NULL;
            x->track_s = s[11]; s[11] = NULL;
            x->year_s = s[15]; s[15] = NULL;
            x->plays = (int)plays;
        }
        t->ddf = x;
        for (int i = 0; i < 16; i++) free(s[i]);
    }
    free(buf);
    l->gen++;
    return MM_DDF_OK;
}
typedef struct { unsigned char *b; size_t n, cap; int bad; } wr;
static void wbytes(wr *w, const void *p, size_t k)
{
    if (w->bad) return;
    if (w->n + k > w->cap) {
        size_t nc = w->cap ? w->cap * 2 : 1 << 16;
        while (nc < w->n + k) nc *= 2;
        unsigned char *x = realloc(w->b, nc);
        if (!x) { w->bad = 1; return; }
        w->b = x; w->cap = nc;
    }
    memcpy(w->b + w->n, p, k);
    w->n += k;
}
static void w32(wr *w, uint32_t v)
{
    unsigned char t[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
    wbytes(w, t, 4);
}
static void wstr(wr *w, const char *utf8)
{
    if (!utf8) { w32(w, 0); return; }
    size_t on = strlen(utf8) + 1;
    char *cp = malloc(on);
    if (!cp) { w->bad = 1; return; }
    mm_ddf_utf8_to_cp(utf8, cp, on);
    size_t len = strlen(cp) + 1;
    w32(w, (uint32_t)(len * 2));
    for (size_t i = 0; i < len; i++) { unsigned char u[2] = { (unsigned char)cp[i], 0 }; wbytes(w, u, 2); }
    free(cp);
}
static const char *nz(const char *s) { return s && *s ? s : NULL; }
static const char *track_str(const mm_libtrack *t, char tr[16])
{
    if (t->ddf && t->ddf->track_s && atoi(t->ddf->track_s) == t->tag.track) return t->ddf->track_s;
    if (t->tag.track <= 0) return NULL;
    snprintf(tr, 16, "%d", t->tag.track);
    return tr;
}
int mm_ddf_save(const char *path, const mm_library *l)
{
    wr w = { 0 };
    unsigned char hdr[MM_DDF_HDR];
    memcpy(hdr, l->ddf_hdr, sizeof hdr);
    int count = 0;
    wbytes(&w, hdr, sizeof hdr);
    for (int i = l->n - 1; i >= 0; i--) {
        const mm_libtrack *t = &l->t[i];
        if (t->cd) continue;
        const mm_ltag *g = &t->tag;
        const mm_ddfx *x = t->ddf;
        char tr[16], yr[16] = "";
        const char *track = track_str(t, tr), *year = NULL;
        if (x && x->year_s && atoi(x->year_s) == g->year) year = x->year_s;
        else if (g->year > 0) { snprintf(yr, sizeof yr, "%d", g->year); year = yr; }
        w32(&w, 0x40);
        wstr(&w, nz(g->title)); wstr(&w, nz(g->album)); wstr(&w, nz(g->artist)); wstr(&w, nz(g->genre));
        wstr(&w, nz(g->tempo)); wstr(&w, nz(g->mood)); wstr(&w, nz(g->situation)); wstr(&w, nz(g->pref));
        wstr(&w, x && x->f88_set ? (x->f88 ? x->f88 : "") : NULL);
        wstr(&w, nz(t->path));
        wstr(&w, x && x->f34c_set ? (x->f34c ? x->f34c : "") : NULL);
        wstr(&w, track);
        w32(&w, (uint32_t)(t->ms > 0 ? t->ms : 0)); w32(&w, (uint32_t)(x ? x->plays : 0)); w32(&w, (uint32_t)(t->kbps > 0 ? t->kbps : 0));
        wstr(&w, nz(g->artist_url)); wstr(&w, nz(g->commercial)); wstr(&w, nz(g->file_url)); wstr(&w, year);
        for (int k = 0; k < 44; k++) w32(&w, 0);
        count++;
    }
    if (w.bad) { free(w.b); return -1; }
    w.b[0xc] = 2; w.b[0xd] = w.b[0xe] = w.b[0xf] = 0;
    w.b[0x10] = (unsigned char)count; w.b[0x11] = (unsigned char)(count >> 8);
    w.b[0x12] = (unsigned char)(count >> 16); w.b[0x13] = (unsigned char)(count >> 24);
    memset(w.b + 0x14, 0, 0xc);
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) { free(w.b); return -1; }
    int ok = fwrite(w.b, 1, w.n, f) == w.n;
    if (fclose(f)) ok = 0;
    free(w.b);
    if (!ok) { unlink(tmp); return -1; }
    return rename(tmp, path);
}
int mm_ddf_create(const char *path)
{
    mm_library l;
    memset(&l, 0, sizeof l);
    memcpy(l.ddf_hdr, "6.00.4044", 9);
    l.ddf_hdr[0xc] = 2;
    return mm_ddf_save(path, &l);
}
static void xfield(FILE *f, const char *s)
{
    fputc('\t', f);
    if (!s || !*s) return;
    size_t n = strlen(s) + 1;
    char *cp = malloc(n);
    if (!cp) return;
    mm_ddf_utf8_to_cp(s, cp, n);
    for (char *p = cp; *p; p++) fputc(*p == '\r' || *p == '\n' || *p == '\t' ? ' ' : *p, f);
    free(cp);
}
int mm_ddf_export(const char *path, const mm_library *l)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    for (int i = 0; i < l->n; i++) {
        const mm_libtrack *t = &l->t[i];
        if (t->cd) continue;
        const mm_ltag *g = &t->tag;
        char tr[16], ms[16];
        snprintf(ms, sizeof ms, "%d", t->ms);
        fputc('0', f);
        xfield(f, t->path); xfield(f, g->tempo); xfield(f, g->mood); xfield(f, g->situation); xfield(f, g->pref);
        xfield(f, NULL); xfield(f, NULL);
        xfield(f, g->title); xfield(f, g->artist); xfield(f, g->album); xfield(f, g->genre); xfield(f, track_str(t, tr));
        xfield(f, NULL); xfield(f, NULL);
        xfield(f, g->file_url); xfield(f, g->artist_url); xfield(f, g->commercial); xfield(f, ms);
        fputs("\t \r\n", f);
    }
    return fclose(f) ? -1 : 0;
}
typedef struct { char *f[19]; } xline;
static int probe_ext(const char *p)
{
    const char *e = strrchr(p, '.');
    return e && (!strcasecmp(e, ".mp3") || !strcasecmp(e, ".mp2") || !strcasecmp(e, ".wma") || !strcasecmp(e, ".asf"));
}
static void xu(const char *s, char *o, size_t n) { mm_ddf_cp_to_utf8((const unsigned char *)(s ? s : ""), s ? strlen(s) : 0, o, n); }
static void xput(mm_library *l, xline *x)
{
    char path[1024], num[32];
    mm_fileinfo fi;
    memset(&fi, 0, sizeof fi);
    mm_tag *g = &fi.t;
    xu(x->f[1], path, sizeof path);
    xu(x->f[2], g->tempo, sizeof g->tempo); xu(x->f[3], g->mood, sizeof g->mood);
    xu(x->f[4], g->situation, sizeof g->situation); xu(x->f[5], g->pref, sizeof g->pref);
    xu(x->f[8], g->title, sizeof g->title); xu(x->f[9], g->artist, sizeof g->artist);
    xu(x->f[10], g->album, sizeof g->album); xu(x->f[11], g->genre, sizeof g->genre);
    xu(x->f[12], num, sizeof num); g->track = atoi(num);
    xu(x->f[15], g->file_url, sizeof g->file_url); xu(x->f[16], g->artist_url, sizeof g->artist_url);
    xu(x->f[17], g->commercial, sizeof g->commercial);
    xu(x->f[18], num, sizeof num); fi.ms = atoi(num);
    struct stat st;
    if (probe_ext(path) && !stat(path, &st)) {
        mm_fileinfo r;
        if (mm_tags_read(path, &r)) r.ms = r.kbps = 0;
        fi.ms = r.ms; fi.kbps = r.kbps;
    }
    int i = mm_lib_find(l, path);
    if (i >= 0) mm_lib_remove(l, i);
    mm_lib_put(l, path, &fi, NULL);
}
int mm_ddf_import(const char *path, mm_library *l)
{
    unsigned char *b; size_t n;
    if (read_all(path, &b, &n)) return MM_DDF_EOPEN;
    xline *ln = NULL; int nl = 0, r = 0;
    size_t i = 0;
    while (i < n) {
        size_t s = i; int tabs = 0;
        while (i < n && tabs < 19) if (b[i++] == '\t') tabs++;
        if (tabs < 19) { if (i > s) r = MM_DDF_EFORMAT; break; }
        size_t e = i;
        i = n - i < 3 ? n : i + 3;
        xline *y = realloc(ln, (size_t)(nl + 1) * sizeof *ln);
        if (!y) { r = MM_DDF_EOPEN; break; }
        ln = y;
        xline *x = &ln[nl++];
        for (int k = 0; k < 19; k++) {
            size_t q = s;
            while (q < e && b[q] != '\t') q++;
            x->f[k] = q > s ? strndup((const char *)b + s, q - s) : NULL;
            s = q + 1;
        }
        if (!x->f[1]) { r = MM_DDF_EOPEN; break; }
    }
    free(b);
    if (r != MM_DDF_EOPEN) for (int k = 0; k < nl; k++) xput(l, &ln[k]);
    for (int k = 0; k < nl; k++) for (int j = 0; j < 19; j++) free(ln[k].f[j]);
    free(ln);
    return r;
}
