#define _GNU_SOURCE
#include "stag.h"
#include "mbz.h"
#include "http.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static const char *const k_names[MM_STF_N] = { "Title", "Artist", "Album", "Track #", "Year", "Genre" };
const char *mm_st_field_name(int f) { return f >= 0 && f < MM_STF_N ? k_names[f] : ""; }
static void trim(char *s)
{
    char *b = s;
    while (*b && (isspace((unsigned char)*b) || *b == '-' || *b == '_' || *b == '.')) b++;
    if (b != s) memmove(s, b, strlen(b) + 1);
    size_t n = strlen(s);
    while (n && (isspace((unsigned char)s[n - 1]) || s[n - 1] == '-' || s[n - 1] == '_')) s[--n] = 0;
}
static void strip_year(char *s)
{
    size_t n = strlen(s);
    if (n >= 6 && (s[n - 1] == ')' || s[n - 1] == ']')) {
        char *o = strrchr(s, s[n - 1] == ')' ? '(' : '[');
        if (o && s + n - o == 6 && isdigit((unsigned char)o[1]) && isdigit((unsigned char)o[4])) { *o = 0; trim(s); }
    }
}
void mm_st_guess_names(const char *path, mm_st_guess *g)
{
    memset(g, 0, sizeof *g);
    char p[1024];
    snprintf(p, sizeof p, "%s", path);
    char *base = strrchr(p, '/');
    char *file = base ? base + 1 : p;
    char name[512];
    snprintf(name, sizeof name, "%.511s", file);
    char *dot = strrchr(name, '.');
    if (dot && dot != name) *dot = 0;
    for (char *c = name; *c; c++) if (*c == '_') *c = ' ';
    trim(name);
    char *s = name;
    if (isdigit((unsigned char)s[0])) {
        char *e;
        long a = strtol(s, &e, 10);
        int disc = 0;
        if (*e == '-' && isdigit((unsigned char)e[1]) && e - s <= 2) { long b = strtol(e + 1, &e, 10); a = b; disc = 1; }
        if (e - s <= (disc ? 6 : 3) && a > 0 && a < 200 && (*e == ' ' || *e == '.' || *e == '-' || *e == '_' || *e == ')')) {
            g->track = (int)a;
            s = e;
            trim(s);
        }
    }
    char *dash = strstr(s, " - ");
    if (dash) {
        snprintf(g->artist, sizeof g->artist, "%.*s", (int)(dash - s), s);
        snprintf(g->title, sizeof g->title, "%.255s", dash + 3);
        trim(g->artist); trim(g->title);
    } else snprintf(g->title, sizeof g->title, "%.255s", s);
    static const char *const generic[] = { "music", "mp3", "mp3s", "audio", "media", "home", "tmp", "songs", "albums", "my music", "downloads", NULL };
    if (base) {
        *base = 0;
        char *d1 = strrchr(p, '/');
        char album[256];
        snprintf(album, sizeof album, "%.255s", d1 ? d1 + 1 : p);
        for (int i = 0; generic[i]; i++) if (!strcasecmp(album, generic[i])) { trim(g->artist); return; }
        char *ad = strstr(album, " - ");
        if (ad) {
            if (!g->artist[0]) snprintf(g->artist, sizeof g->artist, "%.*s", (int)(ad - album), album);
            memmove(album, ad + 3, strlen(ad + 3) + 1);
        } else if (d1) {
            *d1 = 0;
            char *d2 = strrchr(p, '/');
            const char *art = d2 ? d2 + 1 : p;
            int gen = !*art;
            for (int i = 0; generic[i] && !gen; i++) gen = !strcasecmp(art, generic[i]);
            if (!gen && !g->artist[0]) snprintf(g->artist, sizeof g->artist, "%.255s", art);
        }
        strip_year(album);
        snprintf(g->album, sizeof g->album, "%s", album);
        trim(g->artist); trim(g->album);
    }
}
double mm_st_similar(const char *a, const char *b)
{
    char x[600], y[600];
    mm_mb_norm(a ? a : "", x, sizeof x);
    mm_mb_norm(b ? b : "", y, sizeof y);
    const char *px = !strncmp(x, "the ", 4) ? x + 4 : x, *py = !strncmp(y, "the ", 4) ? y + 4 : y;
    if (!*px || !*py) return 0;
    if (!strcmp(px, py)) return 1;
    char cx[600], cy[600];
    size_t nx = 0, ny = 0;
    for (const char *s = px; *s; s++) if (*s != ' ') cx[nx++] = *s;
    for (const char *s = py; *s; s++) if (*s != ' ') cy[ny++] = *s;
    if (nx < 2 || ny < 2) return 0;
    unsigned char *used = calloc(ny, 1);
    if (!used) return 0;
    int common = 0;
    for (size_t i = 0; i + 1 < nx; i++)
        for (size_t j = 0; j + 1 < ny; j++)
            if (!used[j] && cx[i] == cy[j] && cx[i + 1] == cy[j + 1]) { used[j] = 1; common++; break; }
    free(used);
    return 2.0 * common / (double)((nx - 1) + (ny - 1));
}
int mm_st_group_files(const mm_st_file *f, int n, mm_st_group **out)
{
    *out = NULL;
    mm_st_group *g = calloc((size_t)n + 1, sizeof *g);
    if (!g) return 0;
    int ng = 0;
    for (int i = 0; i < n; i++) {
        const char *sl = strrchr(f[i].path, '/');
        size_t dl = sl ? (size_t)(sl - f[i].path) : 0;
        int k;
        for (k = 0; k < ng; k++) {
            const mm_st_file *h = &f[g[k].files[0]];
            const char *hs = strrchr(h->path, '/');
            size_t hl = hs ? (size_t)(hs - h->path) : 0;
            if (hl == dl && !strncmp(h->path, f[i].path, dl) && !strcasecmp(h->album, f[i].album)) break;
        }
        if (k == ng) {
            g[ng].files = calloc((size_t)n, sizeof *g[ng].files);
            if (!g[ng].files) break;
            ng++;
        }
        g[k].files[g[k].nf++] = i;
    }
    for (int k = 0; k < ng; k++) {
        const mm_st_file *h = &f[g[k].files[0]];
        mm_st_guess gs;
        mm_st_guess_names(h->path, &gs);
        snprintf(g[k].album, sizeof g[k].album, "%s", h->album[0] ? h->album : gs.album);
        const char *artist = "";
        for (int j = 0; j < g[k].nf && !artist[0]; j++) artist = f[g[k].files[j]].artist;
        snprintf(g[k].artist, sizeof g[k].artist, "%s", artist[0] ? artist : gs.artist);
        snprintf(g[k].label, sizeof g[k].label, "%.150s%s%.200s (%d track%s)", g[k].artist, g[k].artist[0] && g[k].album[0] ? " - " : "",
                 g[k].album[0] ? g[k].album : g[k].artist[0] ? "" : "Unknown album", g[k].nf, g[k].nf == 1 ? "" : "s");
    }
    *out = g;
    return ng;
}
void mm_st_groups_free(mm_st_group *g, int n)
{
    for (int k = 0; g && k < n; k++) free(g[k].files);
    free(g);
}
static void credit(const mm_json *ac, char *out, size_t n)
{
    out[0] = 0;
    for (int i = 0; ac && i < mm_json_len(ac); i++) {
        const mm_json *c = mm_json_at(ac, i);
        const char *nm = mm_json_str(c, "name"), *jp = mm_json_str(c, "joinphrase");
        size_t l = strlen(out);
        snprintf(out + l, n - l, "%s%s", nm ? nm : "", jp ? jp : "");
    }
}
static int mbid_ok(const char *s) { return s && mm_mb_is_id(s); }
int mm_st_parse_release(const mm_json *j, mm_st_release *r)
{
    memset(r, 0, sizeof *r);
    if (!j || j->type != MM_JOBJ || !mbid_ok(mm_json_str(j, "id"))) return -1;
    snprintf(r->id, sizeof r->id, "%s", mm_json_str(j, "id"));
    const char *s;
    if ((s = mm_json_str(j, "title"))) snprintf(r->title, sizeof r->title, "%s", s);
    if ((s = mm_json_str(j, "date"))) snprintf(r->date, sizeof r->date, "%s", s);
    if ((s = mm_json_str(j, "status"))) snprintf(r->status, sizeof r->status, "%s", s);
    if ((s = mm_json_str(j, "country"))) snprintf(r->country, sizeof r->country, "%s", s);
    credit(mm_json_get(j, "artist-credit"), r->artist, sizeof r->artist);
    const mm_json *rg = mm_json_get(j, "release-group");
    if (rg && mbid_ok(mm_json_str(rg, "id"))) snprintf(r->group, sizeof r->group, "%s", mm_json_str(rg, "id"));
    const char *d = r->date[0] ? r->date : rg ? mm_json_str(rg, "first-release-date") : NULL;
    r->year = d && strlen(d) >= 4 ? atoi(d) : 0;
    for (int pass = 0; pass < 2 && !r->genre[0]; pass++) {
        const mm_json *gs = mm_json_get(pass ? rg : j, "genres");
        double best = -1;
        for (int i = 0; gs && i < mm_json_len(gs); i++) {
            const mm_json *g = mm_json_at(gs, i);
            const char *nm = mm_json_str(g, "name");
            double c = mm_json_num(g, "count", 0);
            if (nm && *nm && c > best) { best = c; snprintf(r->genre, sizeof r->genre, "%s", nm); }
        }
    }
    const mm_json *media = mm_json_get(j, "media");
    int total = 0;
    for (int m = 0; media && m < mm_json_len(media); m++) total += mm_json_len(mm_json_get(mm_json_at(media, m), "tracks")) > 0 ? mm_json_len(mm_json_get(mm_json_at(media, m), "tracks")) : 0;
    r->t = calloc((size_t)total + 1, sizeof *r->t);
    if (!r->t) return -1;
    for (int m = 0; media && m < mm_json_len(media); m++) {
        const mm_json *md = mm_json_at(media, m), *tr = mm_json_get(md, "tracks");
        int mpos = (int)mm_json_num(md, "position", m + 1);
        for (int i = 0; tr && i < mm_json_len(tr); i++) {
            const mm_json *t = mm_json_at(tr, i);
            mm_st_rtrack *o = &r->t[r->nt++];
            const mm_json *rec = mm_json_get(t, "recording");
            const char *tt = mm_json_str(t, "title");
            if (!tt && rec) tt = mm_json_str(rec, "title");
            snprintf(o->title, sizeof o->title, "%s", tt ? tt : "");
            credit(mm_json_get(t, "artist-credit"), o->artist, sizeof o->artist);
            if (!o->artist[0] && rec) credit(mm_json_get(rec, "artist-credit"), o->artist, sizeof o->artist);
            if (!o->artist[0]) snprintf(o->artist, sizeof o->artist, "%s", r->artist);
            if (rec && mbid_ok(mm_json_str(rec, "id"))) snprintf(o->recording, sizeof o->recording, "%s", mm_json_str(rec, "id"));
            o->pos = (int)mm_json_num(t, "position", i + 1);
            o->medium = mpos;
            o->ms = (int)mm_json_num(t, "length", rec ? mm_json_num(rec, "length", 0) : 0);
        }
    }
    return 0;
}
void mm_st_release_free(mm_st_release *r) { free(r->t); r->t = NULL; r->nt = 0; }
int mm_st_search_releases(const mm_json *j, char (*ids)[40], int *scores, int max)
{
    const mm_json *a = mm_json_get(j, "releases");
    int k = 0;
    for (int i = 0; a && i < mm_json_len(a) && k < max; i++) {
        const mm_json *r = mm_json_at(a, i);
        const char *id = mm_json_str(r, "id");
        if (!mbid_ok(id)) continue;
        snprintf(ids[k], 40, "%s", id);
        if (scores) scores[k] = (int)mm_json_num(r, "score", 0);
        k++;
    }
    return k;
}
int mm_st_recording_releases(const mm_json *j, char (*ids)[40], int max)
{
    const mm_json *recs = mm_json_get(j, "recordings");
    int k = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; recs && i < mm_json_len(recs) && k < max; i++) {
            const mm_json *rels = mm_json_get(mm_json_at(recs, i), "releases");
            for (int r = 0; rels && r < mm_json_len(rels) && k < max; r++) {
                const mm_json *rel = mm_json_at(rels, r);
                const char *id = mm_json_str(rel, "id"), *st = mm_json_str(rel, "status");
                const mm_json *rg = mm_json_get(rel, "release-group");
                const char *pt = rg ? mm_json_str(rg, "primary-type") : NULL;
                int album = st && !strcasecmp(st, "Official") && pt && !strcasecmp(pt, "Album") && !mm_json_get(rg, "secondary-types");
                if (!mbid_ok(id) || (pass == 0) != album) continue;
                int dup = 0;
                for (int q = 0; q < k && !dup; q++) dup = !strcmp(ids[q], id);
                if (!dup) snprintf(ids[k++], 40, "%s", id);
            }
        }
    return k;
}
int mm_st_release_query(const char *base, const char *album, const char *artist, char *out, size_t n)
{
    if (!album || !*album) return -1;
    char qa[600], qb[600], q[1400], e[4200];
    mm_mb_quote(album, qb, sizeof qb);
    mm_mb_quote(artist ? artist : "", qa, sizeof qa);
    if (qa[0]) snprintf(q, sizeof q, "release:\"%s\" AND artist:\"%s\"", qb, qa);
    else snprintf(q, sizeof q, "release:\"%s\"", qb);
    mm_url_escape(q, e, sizeof e);
    snprintf(out, n, "%s/release?query=%s&limit=10&fmt=json", base, e);
    return 0;
}
int mm_st_recording_query(const char *base, const char *title, const char *artist, char *out, size_t n)
{
    if (!title || !*title) return -1;
    char qa[600], qt[600], q[1400], e[4200];
    mm_mb_quote(title, qt, sizeof qt);
    mm_mb_quote(artist ? artist : "", qa, sizeof qa);
    if (qa[0]) snprintf(q, sizeof q, "recording:\"%s\" AND artist:\"%s\"", qt, qa);
    else snprintf(q, sizeof q, "recording:\"%s\"", qt);
    mm_url_escape(q, e, sizeof e);
    snprintf(out, n, "%s/recording?query=%s&limit=10&fmt=json", base, e);
    return 0;
}
void mm_st_release_url(const char *base, const char *id, char *out, size_t n)
{
    snprintf(out, n, "%s/release/%s?inc=recordings+artist-credits+release-groups+genres&fmt=json", base, id);
}
int mm_st_find_releases(const char *base, const mm_st_group *G, const mm_st_file *f,
                        mm_st_fetch_fn fetch, void *u, char (*ids)[40], int max)
{
    char url[4400];
    char *b; size_t bn;
    int nid = 0, r = 0;
    if (max > 8) max = 8;
    if (G->album[0] && !mm_st_release_query(base, G->album, G->artist, url, sizeof url)) {
        r = fetch(u, url, &b, &bn);
        if (r < 0) return r;
        if (r == 0) {
            char all[8][40];
            int sc[8];
            mm_json *j = mm_json_parse(b, bn);
            int n = mm_st_search_releases(j, all, sc, 8);
            mm_json_free(j);
            for (int i = 0; i < n && nid < max; i++) if (sc[i] >= 50 || i == 0) memcpy(ids[nid++], all[i], 40);
        }
    }
    if (nid) return nid;
    const char *title = "";
    mm_st_guess gs;
    for (int k = 0; k < G->nf && !title[0]; k++) {
        const mm_st_file *x = &f[G->files[k]];
        mm_st_guess_names(x->path, &gs);
        title = x->title[0] ? x->title : gs.title;
    }
    if (!title[0] || mm_st_recording_query(base, title, G->artist, url, sizeof url)) return 0;
    r = fetch(u, url, &b, &bn);
    if (r < 0) return r;
    if (r == 0) {
        mm_json *j = mm_json_parse(b, bn);
        nid = mm_st_recording_releases(j, ids, max);
        mm_json_free(j);
    }
    return nid;
}
static double fit(const mm_st_file *f, const mm_st_guess *g, const mm_st_rtrack *t, int one_medium)
{
    double w = 0, s = 0;
    const char *title = f->title[0] ? f->title : g->title;
    if (title[0]) { w += 0.55; s += 0.55 * mm_st_similar(title, t->title); }
    int num = f->track > 0 ? f->track : g->track;
    if (num > 0 && one_medium) { w += 0.2; s += num == t->pos ? 0.2 : 0; }
    if (f->ms > 0 && t->ms > 0) {
        int d = abs(f->ms - t->ms);
        w += 0.25; s += 0.25 * (d <= 3000 ? 1 : d <= 10000 ? 0.6 : d <= 30000 ? 0.2 : 0);
    }
    if (w <= 0) return 0;
    double v = s / w;
    if (title[0] && mm_st_similar(title, t->title) < 0.3) v *= 0.4;
    return v;
}
double mm_st_match(const mm_st_file *f, const mm_st_group *g, const mm_st_release *r, int *assign)
{
    for (int k = 0; k < g->nf; k++) assign[k] = -1;
    if (!r->nt || !g->nf) return 0;
    int media = 1;
    for (int i = 0; i < r->nt; i++) if (r->t[i].medium != r->t[0].medium) media = 0;
    int np = g->nf * r->nt;
    double *sc = calloc((size_t)np, sizeof *sc);
    unsigned char *tused = calloc((size_t)r->nt, 1);
    if (!sc || !tused) { free(sc); free(tused); return 0; }
    for (int k = 0; k < g->nf; k++) {
        mm_st_guess gs;
        mm_st_guess_names(f[g->files[k]].path, &gs);
        for (int i = 0; i < r->nt; i++) sc[k * r->nt + i] = fit(&f[g->files[k]], &gs, &r->t[i], media);
    }
    double sum = 0;
    for (;;) {
        int bk = -1, bi = -1;
        double best = 0.45;
        for (int k = 0; k < g->nf; k++) {
            if (assign[k] >= 0) continue;
            for (int i = 0; i < r->nt; i++)
                if (!tused[i] && sc[k * r->nt + i] > best) { best = sc[k * r->nt + i]; bk = k; bi = i; }
        }
        if (bk < 0) break;
        assign[bk] = bi; tused[bi] = 1; sum += best;
    }
    free(sc); free(tused);
    double files = sum / g->nf;
    double name = 0, nw = 0;
    if (g->album[0]) { name += mm_st_similar(g->album, r->title); nw++; }
    if (g->artist[0]) { name += mm_st_similar(g->artist, r->artist); nw++; }
    double score = nw ? 0.7 * files + 0.3 * (name / nw) : files;
    if (r->nt > g->nf * 2 && g->nf > 2) score *= 0.9;
    return score;
}
static void add(mm_st_change **v, int *n, int file, int field, const char *cur, const char *val, int sure)
{
    mm_st_change *nv = realloc(*v, (size_t)(*n + 1) * sizeof *nv);
    if (!nv) return;
    *v = nv;
    mm_st_change *c = &nv[(*n)++];
    memset(c, 0, sizeof *c);
    c->file = file; c->field = field;
    snprintf(c->cur, sizeof c->cur, "%s", cur);
    snprintf(c->val, sizeof c->val, "%s", val);
    c->missing = !cur[0] || !strcmp(cur, "0");
    c->check = c->missing && sure;
}
static void genre_case(const char *in, char *out, size_t n)
{
    snprintf(out, n, "%s", in);
    int start = 1;
    for (char *c = out; *c; c++) {
        if (start && islower((unsigned char)*c)) *c = (char)toupper((unsigned char)*c);
        start = *c == ' ' || *c == '-' || *c == '/';
    }
}
int mm_st_changes(const mm_st_file *f, const mm_st_group *g, const mm_st_release *r, const int *assign,
                  double score, mm_st_change **out)
{
    *out = NULL;
    int n = 0, sure = score >= MM_ST_SURE;
    char genre[64];
    genre_case(r->genre, genre, sizeof genre);
    for (int k = 0; k < g->nf; k++) {
        if (assign[k] < 0) continue;
        const mm_st_file *x = &f[g->files[k]];
        const mm_st_rtrack *t = &r->t[assign[k]];
        int fi = g->files[k];
        char cur[32], val[32];
        if (t->title[0] && strcmp(x->title, t->title)) add(out, &n, fi, MM_STF_TITLE, x->title, t->title, sure);
        if (t->artist[0] && strcmp(x->artist, t->artist)) add(out, &n, fi, MM_STF_ARTIST, x->artist, t->artist, sure);
        if (r->title[0] && strcmp(x->album, r->title)) add(out, &n, fi, MM_STF_ALBUM, x->album, r->title, sure);
        if (t->pos > 0 && x->track != t->pos) {
            snprintf(cur, sizeof cur, "%d", x->track > 0 ? x->track : 0);
            snprintf(val, sizeof val, "%d", t->pos);
            add(out, &n, fi, MM_STF_TRACK, x->track > 0 ? cur : "", val, sure);
        }
        if (r->year > 0 && x->year != r->year) {
            snprintf(cur, sizeof cur, "%d", x->year);
            snprintf(val, sizeof val, "%d", r->year);
            add(out, &n, fi, MM_STF_YEAR, x->year > 0 ? cur : "", val, sure);
        }
        if (genre[0] && strcasecmp(x->genre, genre)) add(out, &n, fi, MM_STF_GENRE, x->genre, genre, sure);
    }
    return n;
}
