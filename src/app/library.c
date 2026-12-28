#define _GNU_SOURCE
#include "library.h"
#include "ddf.h"
#include "settings.h"
#include "../cd/cdtoc.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static void lib_path(char *out, size_t n, int mk)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    char dir[1024];
    if (x && *x) snprintf(dir, sizeof dir, "%.1000s/mfmb", x);
    else snprintf(dir, sizeof dir, "%.900s/.local/share/mfmb", h ? h : ".");
    for (char *s = dir + 1; mk && *s; s++)
        if (*s == '/') { *s = 0; mkdir(dir, 0755); *s = '/'; }
    if (mk) mkdir(dir, 0755);
    snprintf(out, n, "%.1000s/library.tsv", dir);
}
static void esc(FILE *f, const char *s)
{
    for (; *s; s++) {
        if (*s == '\t') fputs("\\t", f);
        else if (*s == '\n') fputs("\\n", f);
        else if (*s == '\\') fputs("\\\\", f);
        else fputc(*s, f);
    }
}
static void unesc(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) { s++; *o++ = *s == 't' ? '\t' : *s == 'n' ? '\n' : *s; }
        else *o++ = *s;
    }
    *o = 0;
}
static void cp(char *d, size_t n, const char *s)
{
    size_t l = s ? strnlen(s, n - 1) : 0;
    if (l) memcpy(d, s, l);
    d[l] = 0;
}
static mm_libtrack *grow(mm_library *l)
{
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 256;
        mm_libtrack *x = realloc(l->t, (size_t)nc * sizeof *x);
        if (!x) return NULL;
        l->t = x; l->cap = nc;
    }
    mm_libtrack *t = &l->t[l->n++];
    memset(t, 0, sizeof *t);
    return t;
}
#define NTS 12
void mm_lib_set_tag(mm_libtrack *t, const mm_tag *g)
{
    const char *src[NTS] = { g->title, g->artist, g->album, g->genre, g->mood, g->pref, g->situation, g->tempo,
                             g->commercial, g->artist_url, g->file_url, g->mode };
    size_t len[NTS], n = 0;
    for (int i = 0; i < NTS; i++) { len[i] = strlen(src[i]); n += len[i] + 1; }
    char *b = malloc(n), *p = b;
    if (!b) return;
    const char **dst[NTS] = { &t->tag.title, &t->tag.artist, &t->tag.album, &t->tag.genre, &t->tag.mood, &t->tag.pref,
                              &t->tag.situation, &t->tag.tempo, &t->tag.commercial, &t->tag.artist_url, &t->tag.file_url, &t->tag.mode };
    for (int i = 0; i < NTS; i++) { memcpy(p, src[i], len[i] + 1); *dst[i] = p; p += len[i] + 1; }
    free(t->blk);
    t->blk = b;
    t->tag.track = g->track; t->tag.year = g->year;
}
void mm_lib_get_tag(const mm_libtrack *t, mm_tag *g)
{
    memset(g, 0, sizeof *g);
    if (!t->blk) return;
    const mm_ltag *x = &t->tag;
    cp(g->title, sizeof g->title, x->title); cp(g->artist, sizeof g->artist, x->artist); cp(g->album, sizeof g->album, x->album);
    cp(g->genre, sizeof g->genre, x->genre); cp(g->mood, sizeof g->mood, x->mood); cp(g->pref, sizeof g->pref, x->pref);
    cp(g->situation, sizeof g->situation, x->situation); cp(g->tempo, sizeof g->tempo, x->tempo);
    cp(g->commercial, sizeof g->commercial, x->commercial); cp(g->artist_url, sizeof g->artist_url, x->artist_url);
    cp(g->file_url, sizeof g->file_url, x->file_url); cp(g->mode, sizeof g->mode, x->mode);
    g->track = x->track; g->year = x->year;
}
static void free_tracks(mm_library *l)
{
    for (int i = 0; i < l->n; i++) { free(l->t[i].path); free(l->t[i].blk); mm_ddfx_free(l->t[i].ddf); }
    free(l->t);
    l->t = NULL; l->n = l->cap = 0;
}
int mm_lib_use_ddf(mm_library *l, const char *path)
{
    mm_library *x = calloc(1, sizeof *x);
    if (!x) return MM_DDF_EOPEN;
    int r = mm_ddf_load(path, x);
    if (r != MM_DDF_OK) { free_tracks(x); free(x); return r; }
    for (int i = 0; i < l->n; i++) {
        if (!l->t[i].cd) continue;
        if (x->n == x->cap) {
            int nc = x->cap ? x->cap * 2 : 256;
            mm_libtrack *y = realloc(x->t, (size_t)nc * sizeof *y);
            if (!y) break;
            x->t = y; x->cap = nc;
        }
        x->t[x->n++] = l->t[i];
        memset(&l->t[i], 0, sizeof l->t[i]);
    }
    free_tracks(l);
    l->t = x->t; l->n = x->n; l->cap = x->cap;
    memcpy(l->ddf_hdr, x->ddf_hdr, sizeof l->ddf_hdr);
    l->ddf = 1;
    snprintf(l->file, sizeof l->file, "%s", path);
    l->gen++;
    free(x);
    mm_settings_set_str("MusicLibrary", "DatabaseFile", path);
    return MM_DDF_OK;
}
#define NCOL 20
mm_library *mm_lib_open(void)
{
    mm_library *l = calloc(1, sizeof *l);
    const char *db = mm_settings_get_str("MusicLibrary", "DatabaseFile");
    if (db && *db) {
        char p[1024];
        snprintf(p, sizeof p, "%s", db);
        if (mm_lib_use_ddf(l, p) == MM_DDF_OK) return l;
        fprintf(stderr, "mfmb: the music library %s could not be read; using %s's own\n", p, "MusicFire Matchbox");
    }
    lib_path(l->file, sizeof l->file, 0);
    FILE *f = fopen(l->file, "r");
    if (!f) return l;
    char *line = NULL; size_t cap = 0;
    ssize_t r;
    int first = 1;
    while ((r = getline(&line, &cap, f)) > 0) {
        if (line[r - 1] == '\n') line[--r] = 0;
        if (first) { first = 0; if (!strncmp(line, "MMJB-LIBRARY", 12)) continue; }
        char *col[NCOL] = { 0 };
        int nc = 0;
        char *p = line;
        while (nc < NCOL) {
            col[nc++] = p;
            char *tab = strchr(p, '\t');
            if (!tab) break;
            *tab = 0; p = tab + 1;
        }
        for (int i = 0; i < nc; i++) unesc(col[i]);
        if (nc < 2 || !col[0][0]) continue;
        mm_libtrack *t = grow(l);
        if (!t) break;
        t->path = strdup(col[0]);
        mm_tag tg = { 0 }, *g = &tg;
#define C(i) (i < nc ? col[i] : "")
        cp(g->title, sizeof g->title, C(1)); cp(g->artist, sizeof g->artist, C(2)); cp(g->album, sizeof g->album, C(3));
        g->track = atoi(C(4)); cp(g->mode, sizeof g->mode, C(5)); cp(g->genre, sizeof g->genre, C(6));
        cp(g->mood, sizeof g->mood, C(7)); cp(g->pref, sizeof g->pref, C(8)); cp(g->situation, sizeof g->situation, C(9));
        cp(g->tempo, sizeof g->tempo, C(10)); g->year = atoi(C(11)); cp(g->commercial, sizeof g->commercial, C(12));
        cp(g->artist_url, sizeof g->artist_url, C(13)); cp(g->file_url, sizeof g->file_url, C(14));
        t->ms = atoi(C(15)); t->kbps = atoi(C(16)); t->added = atoll(C(17));
        mm_lib_set_tag(t, g);
#undef C
    }
    free(line);
    fclose(f);
    return l;
}
int mm_lib_save(mm_library *l)
{
    if (l->ddf) return mm_ddf_save(l->file, l);
    char tmp[1100];
    lib_path(l->file, sizeof l->file, 1);
    snprintf(tmp, sizeof tmp, "%s.tmp", l->file);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fputs("MMJB-LIBRARY 1\tpath\ttitle\tartist\talbum\ttrack\tmode\tgenre\tmood\tpreference\tsituation\ttempo\tyear\tcommercial\tartist_url\tfile_url\tms\tkbps\tadded\n", f);
    for (int i = 0; i < l->n; i++) {
        const mm_libtrack *t = &l->t[i];
        if (t->cd) continue;
        const mm_ltag *g = &t->tag;
        esc(f, t->path); fputc('\t', f);
        esc(f, g->title); fputc('\t', f); esc(f, g->artist); fputc('\t', f); esc(f, g->album); fputc('\t', f);
        fprintf(f, "%d\t", g->track); esc(f, g->mode); fputc('\t', f); esc(f, g->genre); fputc('\t', f);
        esc(f, g->mood); fputc('\t', f); esc(f, g->pref); fputc('\t', f); esc(f, g->situation); fputc('\t', f);
        esc(f, g->tempo); fprintf(f, "\t%d\t", g->year); esc(f, g->commercial); fputc('\t', f);
        esc(f, g->artist_url); fputc('\t', f); esc(f, g->file_url);
        fprintf(f, "\t%d\t%d\t%lld\n", t->ms, t->kbps, t->added);
    }
    if (fclose(f)) { unlink(tmp); return -1; }
    return rename(tmp, l->file);
}
void mm_lib_free(mm_library *l)
{
    if (!l) return;
    free_tracks(l);
    free(l);
}
int mm_lib_find(const mm_library *l, const char *path)
{
    for (int i = 0; i < l->n; i++) if (!strcmp(l->t[i].path, path)) return i;
    return -1;
}
int mm_lib_is_audio_file(const char *path)
{
    static const char *ext[] = { ".mp3", ".mp2", ".wav", ".wma", ".ogg", ".flac", ".opus", ".m4a", NULL };
    const char *e = strrchr(path, '.');
    if (!e) return 0;
    for (int i = 0; ext[i]; i++) if (!strcasecmp(e, ext[i])) return 1;
    return 0;
}
int mm_lib_put(mm_library *l, const char *path, const mm_fileinfo *fi, const mm_tag *use)
{
    int i = mm_lib_find(l, path);
    mm_libtrack *t;
    if (i < 0) {
        t = grow(l);
        if (!t) return -1;
        t->path = strdup(path);
        t->added = (long long)time(NULL);
        i = l->n - 1;
    } else t = &l->t[i];
    mm_tag g = use ? *use : fi->t;
    if (!g.mode[0]) cp(g.mode, sizeof g.mode, fi->t.mode);
    if (!g.title[0]) {
        const char *b = strrchr(path, '/');
        cp(g.title, sizeof g.title, b ? b + 1 : path);
        char *dot = strrchr(g.title, '.');
        if (dot) *dot = 0;
    }
    mm_lib_set_tag(t, &g);
    t->ms = fi->ms; t->kbps = fi->kbps;
    l->gen++;
    return i;
}
void mm_lib_remove(mm_library *l, int idx)
{
    if (idx < 0 || idx >= l->n) return;
    free(l->t[idx].path); free(l->t[idx].blk); mm_ddfx_free(l->t[idx].ddf);
    memmove(&l->t[idx], &l->t[idx + 1], (size_t)(l->n - idx - 1) * sizeof *l->t);
    l->n--;
    l->gen++;
}
void mm_lib_set_cd(mm_library *l, const char *dev, const struct mm_cd_disc *d)
{
    for (int i = l->n - 1; i >= 0; i--) if (l->t[i].cd) mm_lib_remove(l, i);
    for (int i = 0; d && i < d->ntracks; i++) {
        if (!d->t[i].audio) continue;
        mm_libtrack *t = grow(l);
        if (!t) break;
        char p[600];
        snprintf(p, sizeof p, "cdda://%s#%d", dev, d->t[i].num);
        t->path = strdup(p);
        t->cd = 1;
        mm_tag g = { 0 };
        cp(g.title, sizeof g.title, d->t[i].title);
        cp(g.artist, sizeof g.artist, d->t[i].artist[0] ? d->t[i].artist : d->artist);
        cp(g.album, sizeof g.album, d->album[0] ? d->album : "Audio CD");
        cp(g.genre, sizeof g.genre, d->genre);
        cp(g.mode, sizeof g.mode, "Stereo");
        g.year = d->year; g.track = d->t[i].num;
        mm_lib_set_tag(t, &g);
        t->ms = d->t[i].sectors * 1000 / 75; t->kbps = 1411;
    }
    l->gen++;
}
void mm_lib_field(const mm_libtrack *t, int field, char *out, size_t n)
{
    switch (field) {
    case MM_F_TIME: { unsigned s = (unsigned)t->ms / 1000; if (t->ms > 0) snprintf(out, n, "%2u:%02u", s / 60, s % 60); else out[0] = 0; break; }
    case MM_F_BITRATE: if (t->kbps > 0) snprintf(out, n, "%d", t->kbps); else out[0] = 0; break;
    case MM_F_FILENAME: cp(out, n, t->path); break;
    default: {
        const mm_ltag *g = &t->tag;
        out[0] = 0;
        switch (field) {
        case MM_F_TITLE: cp(out, n, g->title); break;
        case MM_F_ALBUM: cp(out, n, g->album); break;
        case MM_F_ARTIST: cp(out, n, g->artist); break;
        case MM_F_TRACKNO: if (g->track <= 0) snprintf(out, n, "0"); else snprintf(out, n, g->track < 10 ? "0%d" : "%d", g->track); break;
        case MM_F_MODE: cp(out, n, g->mode); break;
        case MM_F_GENRE: cp(out, n, g->genre); break;
        case MM_F_MOOD: cp(out, n, g->mood); break;
        case MM_F_PREF: cp(out, n, g->pref); break;
        case MM_F_SITUATION: cp(out, n, g->situation); break;
        case MM_F_TEMPO: cp(out, n, g->tempo); break;
        case MM_F_YEAR: if (g->year > 0) snprintf(out, n, "%d", g->year); break;
        case MM_F_COMMERCIAL: cp(out, n, g->commercial); break;
        case MM_F_ARTISTURL: cp(out, n, g->artist_url); break;
        case MM_F_FILEURL: cp(out, n, g->file_url); break;
        default: break;
        }
    }
    }
}
int mm_libui_get(int *view, int *cols, int max)
{
    *view = mm_settings_get_int("MusicLibraryUI", "View", MM_F_ALBUM);
    const char *v = mm_settings_get_str("MusicLibraryUI", "Columns");
    int n = 0;
    if (!v) {
        static const int def[] = { MM_F_ARTIST, MM_F_GENRE, MM_F_TIME };
        for (int i = 0; i < 3 && n < max; i++) cols[n++] = def[i];
        return n;
    }
    while (*v && n < max) {
        char *e;
        long f = strtol(v, &e, 10);
        if (e == v) break;
        if (*mm_field_name((int)f)) cols[n++] = (int)f;
        v = *e == ',' ? e + 1 : e;
    }
    return n;
}
void mm_libui_set(int view, const int *cols, int ncols)
{
    char b[256] = "";
    for (int i = 0; i < ncols; i++) {
        size_t l = strlen(b);
        snprintf(b + l, sizeof b - l, i ? ",%d" : "%d", cols[i]);
    }
    mm_settings_set_int("MusicLibraryUI", "View", view);
    mm_settings_set_str("MusicLibraryUI", "Columns", b);
}
