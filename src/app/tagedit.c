#define _GNU_SOURCE
#include "tagedit.h"
#include "../gfx/image.h"
#include "lyrics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
enum { P_HOST = 0, P_GEN = 1, P_LYR = 2, P_NOT = 3, P_BIO = 4, P_MORE = 5 };
static const int sheet_ids[5] = { 295, 292, 290, 293, 294 };
enum { ST_UNREAD = 0, ST_OK = 1, ST_NOTAG = 3, ST_MISSING = 4, ST_SECURE = 5, ST_RO = 6, ST_TOOBIG = 7, ST_FAIL = 8 };
enum { F_TITLE, F_TRACK, F_ARTIST, F_ALBUM, F_GENRE, F_PREF, F_TEMPO, F_MOOD, F_SIT, F_YEAR, F_BUYURL, F_FILEURL, F_ARTURL,
       F_LYRICS, F_NOTES, F_BIOS, F_ART, F_AARTIST, F_N };
static const struct { int page, ctl, chk; } fld[F_N] = {
    { P_GEN, 1003, 0 }, { P_GEN, 1049, 0 }, { P_GEN, 1039, 1270 }, { P_GEN, 1041, 1070 }, { P_GEN, 1079, 1271 }, { P_GEN, 1083, 1571 },
    { P_MORE, 1082, 1272 }, { P_MORE, 1081, 1273 }, { P_MORE, 1080, 1274 }, { P_MORE, 1022, 1013 },
    { P_MORE, 1045, 1073 }, { P_MORE, 1030, 1072 }, { P_MORE, 1032, 1074 },
    { P_LYR, 1051, 1576 }, { P_NOT, 1062, 1577 }, { P_BIO, 1054, 1578 }, { P_GEN, 0, 1275 }, { P_MORE, 1991, 1990 } };
static const unsigned fld_tf[F_N] = { MM_TF_TITLE, MM_TF_TRACK, MM_TF_ARTIST, MM_TF_ALBUM, MM_TF_GENRE, MM_TF_PREF, MM_TF_TEMPO,
    MM_TF_MOOD, MM_TF_SITUATION, MM_TF_YEAR, MM_TF_COMMERCIAL, MM_TF_FILEURL, MM_TF_ARTISTURL, 0, 0, 0, 0, MM_TF_AARTIST };
static const int fld_tx[F_N] = { [F_LYRICS] = MM_TX_LYRICS, [F_NOTES] = MM_TX_NOTES, [F_BIOS] = MM_TX_BIO, [F_ART] = MM_TX_ART };
typedef struct {
    char *path;
    int state, dirty;
    mm_tag tag, orig;
    mm_tagx x, xorig;
    mm_tagfmt fmt;
    int ms;
    int lyr_asked;
} track;
struct mm_tagedit {
    mm_dlg *d;
    track *t; int n;
    int *sel; int nsel;
    int multi;
    mm_tag mtag; mm_tagx mx;
    int wv1, wv2;
    mm_tagedit_cb cb;
    char **rl, **rp; int nr;
    int lastpg;
    unsigned lyr_tok; int lyr_track;
    char *lyr_before;
};
static void cpy(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }
static char *sdup(const char *s) { return s && *s ? strdup(s) : NULL; }
static int same(const char *a, const char *b) { return !strcmp(a ? a : "", b ? b : ""); }
static int taggable(const char *p)
{
    return mm_tag_format(p) != MM_FMT_UNKNOWN;
}
static void copy_x(mm_tagx *d, const mm_tagx *s)
{
    memset(d, 0, sizeof *d);
    d->lyrics = s->lyrics ? strdup(s->lyrics) : NULL;
    d->notes = s->notes ? strdup(s->notes) : NULL;
    d->bio = s->bio ? strdup(s->bio) : NULL;
    if (s->art && s->artn) { d->art = malloc(s->artn); if (d->art) { memcpy(d->art, s->art, s->artn); d->artn = s->artn; } }
    snprintf(d->art_mime, sizeof d->art_mime, "%s", s->art_mime);
}
static void load(track *t)
{
    if (t->state != ST_UNREAD) return;
    if (access(t->path, F_OK)) { t->state = ST_MISSING; return; }
    if (!taggable(t->path)) { t->state = ST_NOTAG; return; }
    mm_fileinfo fi;
    if (mm_tags_read(t->path, &fi)) { t->state = ST_MISSING; return; }
    t->tag = t->orig = fi.t;
    t->ms = fi.ms;
    t->fmt = mm_tag_format(t->path);
    mm_tags_read_x(t->path, &t->x);
    copy_x(&t->xorig, &t->x);
    t->state = access(t->path, W_OK) ? ST_RO : ST_OK;
}
static char **g_xgenre; static int g_nxgenre;
void mm_tagedit_set_genres(const char *const *g, int n)
{
    for (int i = 0; i < g_nxgenre; i++) free(g_xgenre[i]);
    free(g_xgenre); g_xgenre = NULL; g_nxgenre = 0;
    if (n <= 0 || !(g_xgenre = calloc((size_t)n, sizeof *g_xgenre))) return;
    for (int i = 0; i < n; i++) if (g[i] && *g[i] && (g_xgenre[g_nxgenre] = strdup(g[i]))) g_nxgenre++;
}
static void fill_combo(mm_dlg *d, int page, int id, const char *list, int sort)
{
    const char **it = NULL; int n = 0, cap = 0;
    for (int i = 0; ; i++) {
        const char *s = mm_param_item(list, i);
        if (!s) break;
        if (n == cap) { cap = cap ? cap * 2 : 64; const char **t = realloc(it, (size_t)cap * sizeof *it); if (!t) break; it = t; }
        it[n++] = s;
    }
    for (int k = 0; !strcmp(list, "Genre") && k < g_nxgenre; k++) {
        int dup = 0;
        for (int i = 0; i < n && !dup; i++) dup = !strcasecmp(it[i], g_xgenre[k]);
        if (dup) continue;
        if (n == cap) { cap = cap ? cap * 2 : 64; const char **t = realloc(it, (size_t)cap * sizeof *it); if (!t) break; it = t; }
        it[n++] = g_xgenre[k];
    }
    if (sort)
        for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (strcasecmp(it[j], it[i]) < 0) { const char *x = it[i]; it[i] = it[j]; it[j] = x; }
    mm_dlg_combo_clear(d, page, id);
    for (int i = 0; i < n; i++) mm_dlg_combo_add(d, page, id, it[i]);
    free(it);
}
static void set_combo(mm_dlg *d, int page, int id, const char *list, const char *value)
{
    int n = 0, none = -1, found = -1;
    for (const char *s; (s = mm_param_item(list, n)); n++) {
        if (none < 0 && !strncasecmp(s, "None", 4)) none = n;
        if (found < 0 && value && *value && !strncasecmp(s, value, strlen(value))) found = n;
    }
    fill_combo(d, page, id, list, 0);
    if (value && *value && found < 0) { mm_dlg_combo_add(d, page, id, value); found = n; }
    int sel = value && *value ? found : none;
    if (sel >= 0) mm_dlg_combo_set_sel(d, page, id, sel);
    else mm_dlg_set_text(d, page, id, value ? value : "");
}
static void get_combo(mm_dlg *d, int page, int id, char *dst, size_t n)
{
    const char *v = mm_dlg_text(d, page, id);
    if (!dst[0] && !strcmp(v, "None")) return;
    cpy(dst, n, v);
}
static void show_art(mm_tagedit *e, const mm_tagx *x)
{
    mm_canvas img;
    if (x && x->art && !mm_image_decode(x->art, x->artn, &img)) { mm_dlg_set_image(e->d, P_GEN, 1238, &img); mm_canvas_free(&img); }
    else mm_dlg_set_image(e->d, P_GEN, 1238, NULL);
}
static void put(mm_tagedit *e, const mm_tag *g, const mm_tagx *x)
{
    mm_dlg *d = e->d;
    char n[16] = "", y[16] = "";
    if (g->track > 0) snprintf(n, sizeof n, "%d", g->track);
    if (g->year > 0) snprintf(y, sizeof y, "%d", g->year);
    mm_dlg_set_text(d, P_GEN, 1003, g->title); mm_dlg_set_text(d, P_GEN, 1049, n);
    mm_dlg_set_text(d, P_GEN, 1039, g->artist); mm_dlg_set_text(d, P_GEN, 1041, g->album);
    mm_dlg_set_text(d, P_GEN, 1079, g->genre);
    set_combo(d, P_GEN, 1083, "Preference", g->pref);
    set_combo(d, P_MORE, 1082, "Tempo", g->tempo); set_combo(d, P_MORE, 1081, "mood", g->mood);
    set_combo(d, P_MORE, 1080, "Situation", g->situation); mm_dlg_set_text(d, P_MORE, 1022, y);
    mm_dlg_set_text(d, P_MORE, 1045, g->commercial); mm_dlg_set_text(d, P_MORE, 1030, g->file_url);
    mm_dlg_set_text(d, P_MORE, 1032, g->artist_url);
    mm_dlg_set_text(d, P_MORE, 1991, g->album_artist);
    mm_dlg_set_text(d, P_LYR, 1051, x->lyrics ? x->lyrics : "");
    mm_dlg_set_text(d, P_NOT, 1062, x->notes ? x->notes : "");
    mm_dlg_set_text(d, P_BIO, 1054, x->bio ? x->bio : "");
    show_art(e, x);
}
static const char *combo_text(mm_dlg *d, int page, int id)
{
    int s = mm_dlg_combo_sel(d, page, id);
    (void)s;
    return mm_dlg_text(d, page, id);
}
static void get(mm_tagedit *e, mm_tag *g, mm_tagx *x)
{
    mm_dlg *d = e->d;
    cpy(g->title, sizeof g->title, mm_dlg_text(d, P_GEN, 1003));
    g->track = atoi(mm_dlg_text(d, P_GEN, 1049));
    cpy(g->artist, sizeof g->artist, mm_dlg_text(d, P_GEN, 1039));
    cpy(g->album, sizeof g->album, mm_dlg_text(d, P_GEN, 1041));
    cpy(g->genre, sizeof g->genre, combo_text(d, P_GEN, 1079));
    get_combo(d, P_GEN, 1083, g->pref, sizeof g->pref);
    get_combo(d, P_MORE, 1082, g->tempo, sizeof g->tempo);
    get_combo(d, P_MORE, 1081, g->mood, sizeof g->mood);
    get_combo(d, P_MORE, 1080, g->situation, sizeof g->situation);
    g->year = atoi(mm_dlg_text(d, P_MORE, 1022));
    cpy(g->commercial, sizeof g->commercial, mm_dlg_text(d, P_MORE, 1045));
    cpy(g->file_url, sizeof g->file_url, mm_dlg_text(d, P_MORE, 1030));
    cpy(g->artist_url, sizeof g->artist_url, mm_dlg_text(d, P_MORE, 1032));
    cpy(g->album_artist, sizeof g->album_artist, mm_dlg_text(d, P_MORE, 1991));
    free(x->lyrics); free(x->notes); free(x->bio);
    x->lyrics = sdup(mm_dlg_text(d, P_LYR, 1051));
    x->notes = sdup(mm_dlg_text(d, P_NOT, 1062));
    x->bio = sdup(mm_dlg_text(d, P_BIO, 1054));
}
static int tag_differs(const mm_tag *a, const mm_tag *b) { return mm_tag_changes(a, b) != 0; }
static void set_art(mm_tagx *x, const unsigned char *a, size_t n, const char *mime)
{
    free(x->art); x->art = NULL; x->artn = 0; x->art_mime[0] = 0;
    if (!a || !n) return;
    x->art = malloc(n); memcpy(x->art, a, n); x->artn = n;
    snprintf(x->art_mime, sizeof x->art_mime, "%s", mime ? mime : "image/jpeg");
}
static void store(mm_tagedit *e)
{
    if (e->nsel == 1) {
        track *t = &e->t[e->sel[0]];
        if (t->state != ST_OK && t->state != ST_RO) return;
        mm_tag g = t->tag; mm_tagx x = { 0 };
        get(e, &g, &x);
        if (tag_differs(&g, &t->tag) || !same(x.lyrics, t->x.lyrics) || !same(x.notes, t->x.notes) || !same(x.bio, t->x.bio)) {
            t->tag = g;
            free(t->x.lyrics); free(t->x.notes); free(t->x.bio);
            t->x.lyrics = x.lyrics; t->x.notes = x.notes; t->x.bio = x.bio;
            t->dirty = 1;
        } else { free(x.lyrics); free(x.notes); free(x.bio); }
        return;
    }
    if (e->nsel < 2) return;
    mm_tagx x = { 0 };
    get(e, &e->mtag, &x);
    for (int k = 0; k < e->nsel; k++) {
        track *t = &e->t[e->sel[k]];
        load(t);
        if (t->state != ST_OK && t->state != ST_RO) continue;
        int ch = 0;
        mm_tag *g = &t->tag;
#define APPLY(F,stmt) if (mm_dlg_check(e->d, fld[F].page, fld[F].chk)) { stmt; ch = 1; }
        APPLY(F_ARTIST, cpy(g->artist, sizeof g->artist, e->mtag.artist))
        APPLY(F_ALBUM, cpy(g->album, sizeof g->album, e->mtag.album))
        APPLY(F_AARTIST, cpy(g->album_artist, sizeof g->album_artist, e->mtag.album_artist))
        APPLY(F_GENRE, cpy(g->genre, sizeof g->genre, e->mtag.genre))
        APPLY(F_PREF, cpy(g->pref, sizeof g->pref, e->mtag.pref))
        APPLY(F_TEMPO, cpy(g->tempo, sizeof g->tempo, e->mtag.tempo))
        APPLY(F_MOOD, cpy(g->mood, sizeof g->mood, e->mtag.mood))
        APPLY(F_SIT, cpy(g->situation, sizeof g->situation, e->mtag.situation))
        APPLY(F_YEAR, g->year = e->mtag.year)
        APPLY(F_BUYURL, cpy(g->commercial, sizeof g->commercial, e->mtag.commercial))
        APPLY(F_FILEURL, cpy(g->file_url, sizeof g->file_url, e->mtag.file_url))
        APPLY(F_ARTURL, cpy(g->artist_url, sizeof g->artist_url, e->mtag.artist_url))
        APPLY(F_LYRICS, free(t->x.lyrics); t->x.lyrics = sdup(x.lyrics))
        APPLY(F_NOTES, free(t->x.notes); t->x.notes = sdup(x.notes))
        APPLY(F_BIOS, free(t->x.bio); t->x.bio = sdup(x.bio))
        APPLY(F_ART, set_art(&t->x, e->mx.art, e->mx.artn, e->mx.art_mime))
#undef APPLY
        if (ch) t->dirty = 1;
    }
    free(x.lyrics); free(x.notes); free(x.bio);
}
static void mode(mm_tagedit *e, int multi, mm_tagfmt fmt)
{
    unsigned sup = multi ? MM_TF_ALL : mm_tag_fields_supported(fmt);
    int xs = multi ? ~0 : mm_tag_extras_supported(fmt);
    e->multi = multi;
    for (int f = 0; f < F_N; f++) {
        if (fld[f].chk) { mm_dlg_set_visible(e->d, fld[f].page, fld[f].chk, multi); mm_dlg_set_check(e->d, fld[f].page, fld[f].chk, 0); }
        int can = fld_tf[f] ? (sup & fld_tf[f]) != 0 : fld_tx[f] ? (xs & fld_tx[f]) != 0 : 1;
        if (fld[f].ctl) mm_dlg_enable(e->d, fld[f].page, fld[f].ctl, !multi && can);
    }
    int art = !multi && (xs & MM_TX_ART);
    mm_dlg_enable(e->d, P_GEN, 1568, art); mm_dlg_enable(e->d, P_GEN, 1572, !multi);
    mm_dlg_enable(e->d, P_GEN, 1569, art); mm_dlg_enable(e->d, P_GEN, 1570, art);
}
static const char *str(int id)
{
    switch (id) {
    case 8652: return "No tracks are selected.  Select one or more tracks to tag.";
    case 8653: return "No tracks are selected.";
    case 8654: return "You can only tag MP2, MP3, WMA, WAV, FLAC, Ogg Vorbis or Opus files. The selected track is not one of these types";
    case 8655: return "The file cannot be found.";
    case 8656: return "The selected file is a secure track and cannot be tagged.";
    case 8657: return "Path: ";
    case 8658: return "Read Only File: ";
    case 8659: return "Multiple tracks are selected. Select checkboxes to apply changes to ALL selected tracks.";
    }
    return "";
}
static void selection(mm_tagedit *e)
{
    store(e);
    e->nsel = 0;
    for (int i = 0; i < e->n; i++) if (mm_dlg_list_selected(e->d, P_HOST, 1373, i)) e->sel[e->nsel++] = i;
    mm_dlg *d = e->d;
    if (e->nsel == 0) {
        mm_dlg_set_visible(d, P_HOST, 1580, 1);
        mm_dlg_set_text(d, P_HOST, 1580, str(8652));
        mm_dlg_sheet_show(d, 0);
        mm_dlg_enable(d, P_HOST, 1010, 0);
        mm_dlg_set_text(d, P_HOST, 1579, str(8653));
        return;
    }
    if (e->nsel > 1) {
        mm_dlg_set_visible(d, P_HOST, 1580, 0);
        mm_dlg_sheet_show(d, 1);
        mm_dlg_enable(d, P_HOST, 1010, 0);
        memset(&e->mtag, 0, sizeof e->mtag);
        mm_tagx_free(&e->mx);
        mode(e, 1, MM_FMT_UNKNOWN);
        put(e, &e->mtag, &e->mx);
        mm_dlg_set_text(d, P_HOST, 1579, str(8659));
        return;
    }
    track *t = &e->t[e->sel[0]];
    load(t);
    mm_dlg_enable(d, P_HOST, 1010, 1);
    char s[1200];
    snprintf(s, sizeof s, "%s%s", str(t->state == ST_RO ? 8658 : 8657), t->path);
    mm_dlg_set_text(d, P_HOST, 1579, s);
    if (t->state == ST_OK || t->state == ST_RO) {
        mm_dlg_set_visible(d, P_HOST, 1580, 0);
        mm_dlg_sheet_show(d, 1);
        mode(e, 0, t->fmt);
        put(e, &t->tag, &t->x);
    } else {
        mm_dlg_sheet_show(d, 0);
        mm_dlg_set_visible(d, P_HOST, 1580, 1);
        mm_dlg_set_text(d, P_HOST, 1580, str(t->state == ST_NOTAG ? 8654 : t->state == ST_SECURE ? 8656 : 8655));
    }
}
static void fill_list(mm_tagedit *e)
{
    mm_dlg_list_clear(e->d, P_HOST, 1373);
    for (int i = 0; i < e->n; i++) {
        const char *b = strrchr(e->t[i].path, '/');
        mm_dlg_list_add(e->d, P_HOST, 1373, b ? b + 1 : e->t[i].path);
    }
    e->sel = realloc(e->sel, (size_t)(e->n + 1) * sizeof *e->sel);
    e->nsel = 0;
    mm_dlg_list_select_all(e->d, P_HOST, 1373, 0);
    if (e->n) mm_dlg_list_set_selected(e->d, P_HOST, 1373, 0, 1);
}
static void set_tracks(mm_tagedit *e, char **paths, int n)
{
    for (int i = 0; i < e->n; i++) { free(e->t[i].path); mm_tagx_free(&e->t[i].x); mm_tagx_free(&e->t[i].xorig); }
    free(e->t);
    e->t = calloc((size_t)(n + 1), sizeof *e->t);
    e->n = n;
    for (int i = 0; i < n; i++) e->t[i].path = strdup(paths[i]);
    fill_list(e);
    selection(e);
}
mm_tagedit *mm_tagedit_new(char **paths, int n, int write_v1, int write_v2, mm_tagedit_cb cb)
{
    static int extended;
    if (!extended) {
        extended = 1;
        mm_dlg_tpl_add(294, "ctl \"Static\" -1 7 163 37 17 50020002 \"A&lbum Artist:\"");
        mm_dlg_tpl_add(294, "ctl \"Button\" 1990 47 166 10 11 50010003 \"\"");
        mm_dlg_tpl_add(294, "ctl \"Edit\" 1991 61 164 145 14 50810080 \"\"");
        mm_dlg_tpl_move(292, 1051, 4, 13, 204, 140);
        mm_dlg_tpl_add(292, "ctl \"Static\" 1595 4 156 204 16 50020000 \"\"");
        mm_dlg_tpl_add(292, "ctl \"Button\" 1596 4 175 58 14 50010000 \"&Find Lyrics\"");
        mm_dlg_tpl_add(292, "ctl \"Button\" 1597 66 175 142 14 50010000 \"Add your own lyrics provider...\"");
    }
    mm_dlg *d = mm_dlg_hosted(289, sheet_ids, 5, 231, 0);
    if (!d) return NULL;
    mm_tagedit *e = calloc(1, sizeof *e);
    e->d = d; e->cb = cb; e->wv1 = write_v1; e->wv2 = write_v2;
    mm_dlg_set_visible(d, P_HOST, 1028, 0);
    mm_dlg_enable(d, P_HOST, 1404, 0);
    fill_combo(d, P_GEN, 1079, "Genre", 1);
    fill_combo(d, P_GEN, 1083, "Preference", 0);
    fill_combo(d, P_MORE, 1082, "Tempo", 0);
    fill_combo(d, P_MORE, 1081, "mood", 0);
    fill_combo(d, P_MORE, 1080, "Situation", 0);
    set_tracks(e, paths, n);
    return e;
}
void mm_tagedit_free(mm_tagedit *e)
{
    if (!e) return;
    for (int i = 0; i < e->n; i++) { free(e->t[i].path); mm_tagx_free(&e->t[i].x); mm_tagx_free(&e->t[i].xorig); }
    for (int i = 0; i < e->nr; i++) { free(e->rl[i]); free(e->rp[i]); }
    free(e->rl); free(e->rp);
    free(e->t); free(e->sel);
    mm_tagx_free(&e->mx);
    free(e->lyr_before);
    mm_dlg_free(e->d);
    free(e);
}
static void lyr_status(mm_tagedit *e, const char *s) { mm_dlg_set_text(e->d, P_LYR, 1595, s); }
static void lyr_ask(mm_tagedit *e, int explicit_)
{
    mm_dlg *d = e->d;
    if (e->multi || e->nsel != 1) { if (explicit_) lyr_status(e, "Select one track to look up its lyrics."); return; }
    track *t = &e->t[e->sel[0]];
    if (t->state != ST_OK && t->state != ST_RO) return;
    if (mm_lyr_fd() < 0) { lyr_status(e, "Online lyrics are not available."); return; }
    int on = 0;
    for (int i = 0; i < mm_lyr_count(); i++) on += mm_lyr_get(i)->enabled;
    if (!on) { lyr_status(e, "No lyrics provider is enabled."); return; }
    mm_lyr_query q;
    memset(&q, 0, sizeof q);
    cpy(q.title, sizeof q.title, mm_dlg_text(d, P_GEN, 1003));
    cpy(q.artist, sizeof q.artist, mm_dlg_text(d, P_GEN, 1039));
    cpy(q.album, sizeof q.album, mm_dlg_text(d, P_GEN, 1041));
    cpy(q.album_artist, sizeof q.album_artist, mm_dlg_text(d, P_MORE, 1991));
    q.track = atoi(mm_dlg_text(d, P_GEN, 1049) ? mm_dlg_text(d, P_GEN, 1049) : "");
    q.duration_s = (t->ms + 500) / 1000;
    if (!q.title[0] || !q.artist[0]) { lyr_status(e, "Lyrics are looked up by title and artist; this track lacks one."); return; }
    e->lyr_tok = mm_lyr_request(&q, explicit_, -1);
    e->lyr_track = e->sel[0];
    free(e->lyr_before);
    e->lyr_before = strdup(mm_dlg_text(d, P_LYR, 1051) ? mm_dlg_text(d, P_LYR, 1051) : "");
    t->lyr_asked = 1;
    lyr_status(e, "Looking up lyrics...");
}
static void lyr_auto(mm_tagedit *e)
{
    if (e->multi || e->nsel != 1) { lyr_status(e, ""); return; }
    track *t = &e->t[e->sel[0]];
    const char *cur = mm_dlg_text(e->d, P_LYR, 1051);
    if (cur && *cur) { if (!e->lyr_tok) lyr_status(e, ""); return; }
    if (t->lyr_asked) return;
    lyr_ask(e, 0);
}
int mm_tagedit_lyrics_result(mm_tagedit *e, const mm_lyr_result *r)
{
    if (!e || !r->token || r->token != e->lyr_tok) return 0;
    e->lyr_tok = 0;
    if (e->multi || e->nsel != 1 || e->sel[0] != e->lyr_track) return 0;
    const char *cur = mm_dlg_text(e->d, P_LYR, 1051);
    char s[600];
    switch (r->status) {
    case MM_LYR_FOUND:
        if (!same(cur, e->lyr_before)) { lyr_status(e, "Lyrics were found, but the Lyrics box was edited meanwhile; nothing was changed."); break; }
        mm_dlg_set_text(e->d, P_LYR, 1051, r->text);
        mm_dlg_enable(e->d, P_HOST, 1404, 1);
        snprintf(s, sizeof s, "Lyrics from %s. Apply or OK saves them in the file.", r->provider[0] ? r->provider : "the provider");
        lyr_status(e, s);
        break;
    case MM_LYR_UNVERIFIED:
        snprintf(s, sizeof s, "%s answered without saying which recording it is; not inserted.", r->provider);
        lyr_status(e, s);
        break;
    case MM_LYR_INSTRUMENTAL: lyr_status(e, "The lyrics database lists this recording as an instrumental."); break;
    case MM_LYR_NONE: lyr_status(e, r->message[0] ? r->message : "No lyrics were found for this recording."); break;
    case MM_LYR_UNCERTAIN:
        snprintf(s, sizeof s, "No certain match, so nothing was inserted%s%s", r->message[0] ? ": " : ".", r->message);
        lyr_status(e, s);
        break;
    default:
        snprintf(s, sizeof s, "The lookup failed%s%s", r->message[0] ? ": " : ".", r->message);
        lyr_status(e, s);
        break;
    }
    return MM_TE_REDRAW;
}
void mm_tagedit_lyrics_query(mm_tagedit *e, mm_lyr_query *q)
{
    memset(q, 0, sizeof *q);
    if (!e || e->multi || e->nsel != 1) return;
    mm_dlg *d = e->d;
    cpy(q->title, sizeof q->title, mm_dlg_text(d, P_GEN, 1003));
    cpy(q->artist, sizeof q->artist, mm_dlg_text(d, P_GEN, 1039));
    cpy(q->album, sizeof q->album, mm_dlg_text(d, P_GEN, 1041));
    cpy(q->album_artist, sizeof q->album_artist, mm_dlg_text(d, P_MORE, 1991));
    q->track = atoi(mm_dlg_text(d, P_GEN, 1049) ? mm_dlg_text(d, P_GEN, 1049) : "");
    q->duration_s = (e->t[e->sel[0]].ms + 500) / 1000;
}
mm_dlg *mm_tagedit_dialog(mm_tagedit *e) { return e->d; }
static int any_dirty(mm_tagedit *e) { for (int i = 0; i < e->n; i++) if (e->t[i].dirty) return 1; return 0; }
static int apply(mm_tagedit *e)
{
    store(e);
    for (int i = 0; i < e->nr; i++) { free(e->rl[i]); free(e->rp[i]); }
    e->nr = 0;
    int cnt = 0;
    for (int i = 0; i < e->n; i++) cnt += e->t[i].dirty;
    if (!cnt) return 0;
    char msg[128];
    snprintf(msg, sizeof msg, "Updating %d track tags. Please wait...", cnt);
    mm_dlg_set_text(e->d, P_HOST, 1579, msg);
    for (int i = 0; i < e->n; i++) {
        track *t = &e->t[i];
        if (!t->dirty) continue;
        char err[512];
        int st = 0;
        unsigned ch = mm_tag_changes(&t->orig, &t->tag);
        int xw = 0;
        if (!same(t->x.lyrics, t->xorig.lyrics)) xw |= MM_TX_LYRICS;
        if (!same(t->x.notes, t->xorig.notes)) xw |= MM_TX_NOTES;
        if (!same(t->x.bio, t->xorig.bio)) xw |= MM_TX_BIO;
        if (t->x.artn != t->xorig.artn || (t->x.artn && memcmp(t->x.art, t->xorig.art, t->x.artn))) xw |= MM_TX_ART;
        int v1 = e->wv1 || !e->wv2, v2 = e->wv2;
        if (t->fmt == MM_FMT_MP3 && !v2) xw = 0;
        unsigned sup = mm_tag_fields_supported(t->fmt);
        int xsup = mm_tag_extras_supported(t->fmt), left_out = (ch & ~sup) || (xw & ~xsup);
        ch &= sup; xw &= xsup;
        if (access(t->path, F_OK)) st = ST_MISSING;
        else if (access(t->path, W_OK)) st = ST_RO;
        else if (mm_tags_update(t->path, &t->tag, ch, &t->x, xw, v1, v2, err, sizeof err)) st = ST_FAIL;
        if (!st && left_out) {
            const char *b = strrchr(t->path, '/');
            char line[1200];
            snprintf(line, sizeof line, "Not Supported by %s: %s", mm_tagfmt_name(t->fmt), b ? b + 1 : t->path);
            e->rl = realloc(e->rl, (size_t)(e->nr + 1) * sizeof *e->rl);
            e->rp = realloc(e->rp, (size_t)(e->nr + 1) * sizeof *e->rp);
            e->rl[e->nr] = strdup(line); e->rp[e->nr++] = strdup(t->path);
        }
        if (st) {
            const char *pre = st == ST_MISSING ? "Not Found: " : st == ST_RO ? "Read Only: " : "Could Not Update: ";
            const char *b = strrchr(t->path, '/');
            char line[1200];
            snprintf(line, sizeof line, "%s%s", pre, b ? b + 1 : t->path);
            e->rl = realloc(e->rl, (size_t)(e->nr + 1) * sizeof *e->rl);
            e->rp = realloc(e->rp, (size_t)(e->nr + 1) * sizeof *e->rp);
            e->rl[e->nr] = strdup(line); e->rp[e->nr++] = strdup(t->path);
            continue;
        }
        t->dirty = 0;
        mm_fileinfo fi;
        if (!mm_tags_read(t->path, &fi)) t->tag = t->orig = fi.t;
        mm_tagx_free(&t->xorig);
        copy_x(&t->xorig, &t->x);
        if (e->cb.written) e->cb.written(e->cb.user, t->path);
    }
    mm_dlg_enable(e->d, P_HOST, 1404, 0);
    if (e->nsel == 1) {
        char s[1200];
        snprintf(s, sizeof s, "%s%s", str(e->t[e->sel[0]].state == ST_RO ? 8658 : 8657), e->t[e->sel[0]].path);
        mm_dlg_set_text(e->d, P_HOST, 1579, s);
    } else mm_dlg_set_text(e->d, P_HOST, 1579, e->nsel ? str(8659) : str(8653));
    return e->nr ? MM_TE_RESULTS : 0;
}
int mm_tagedit_load_album(mm_tagedit *e, int answer)
{
    if (answer < 0) return MM_TE_REDRAW;
    int r = 0;
    if (answer == 1) r |= apply(e);
    if (e->nsel != 1 || !e->cb.album) return r | MM_TE_REDRAW;
    track *t = &e->t[e->sel[0]];
    char artist[256], album[256];
    cpy(artist, sizeof artist, t->tag.artist); cpy(album, sizeof album, t->tag.album);
    char **paths = NULL;
    int n = e->cb.album(e->cb.user, artist, album, &paths);
    if (n > 0) {
        e->nsel = 0;
        set_tracks(e, paths, n);
    }
    for (int i = 0; i < n; i++) free(paths[i]);
    free(paths);
    return r | MM_TE_REDRAW;
}
int mm_tagedit_event(mm_tagedit *e, int res)
{
    mm_dlg *d = e->d;
    int r = (res & MM_DLGR_REDRAW) ? MM_TE_REDRAW : 0;
    if (res & MM_DLGR_OK) {
        r |= apply(e);
        if (!(r & MM_TE_RESULTS)) r |= MM_TE_CLOSE;
        return r | MM_TE_REDRAW;
    }
    if (res & MM_DLGR_CANCEL) return MM_TE_CLOSE;
    int pg, id;
    mm_dlg_last_command(d, &pg, &id);
    if (mm_dlg_page(d) != e->lastpg) {
        e->lastpg = mm_dlg_page(d);
        if (e->lastpg == P_LYR) { lyr_auto(e); r |= MM_TE_REDRAW; }
    }
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) {
        if (pg == P_HOST && id == 1373) { selection(e); if (mm_dlg_page(d) == P_LYR) lyr_auto(e); return MM_TE_REDRAW; }
        if (pg == P_LYR && id == 1596 && (res & MM_DLGR_COMMAND)) { lyr_ask(e, 1); return MM_TE_REDRAW; }
        if (pg == P_LYR && id == 1597 && (res & MM_DLGR_COMMAND)) return MM_TE_LYRICS_PROVIDERS | MM_TE_REDRAW;
        if (pg == P_HOST && id == 1564) {
            mm_dlg_list_select_all(d, P_HOST, 1373, 1);
            selection(e);
            return MM_TE_REDRAW;
        }
        if (pg == P_HOST && id == 1404 && (res & MM_DLGR_COMMAND)) return r | apply(e) | MM_TE_REDRAW;
        if (pg == P_HOST && id == 1010 && (res & MM_DLGR_COMMAND)) {
            store(e);
            if (any_dirty(e)) return MM_TE_ASK_LOAD;
            return mm_tagedit_load_album(e, 0);
        }
        for (int f = 0; f < F_N; f++)
            if (fld[f].chk && pg == fld[f].page && id == fld[f].chk) {
                int on = mm_dlg_check(d, pg, id);
                if (fld[f].ctl) mm_dlg_enable(d, fld[f].page, fld[f].ctl, on);
                if (f == F_ART) { mm_dlg_enable(d, P_GEN, 1568, on); mm_dlg_enable(d, P_GEN, 1572, on); mm_dlg_enable(d, P_GEN, 1569, on); mm_dlg_enable(d, P_GEN, 1570, on); }
                mm_dlg_enable(d, P_HOST, 1404, 1);
                return MM_TE_REDRAW;
            }
        if (pg == P_GEN && (res & MM_DLGR_COMMAND)) {
            if (id == 1568) return MM_TE_FIND_ART;
            if (id == 1572) return MM_TE_COPY_ART;
            if (id == 1569) return MM_TE_PASTE_ART;
            if (id == 1570) {
                mm_tagx *x = e->multi ? &e->mx : e->nsel == 1 ? &e->t[e->sel[0]].x : NULL;
                if (x) { set_art(x, NULL, 0, NULL); if (!e->multi) e->t[e->sel[0]].dirty = 1; show_art(e, x); mm_dlg_enable(d, P_HOST, 1404, 1); }
                return MM_TE_REDRAW;
            }
        }
        if (res & MM_DLGR_CHANGED) mm_dlg_enable(d, P_HOST, 1404, 1);
    }
    return r;
}
int mm_tagedit_set_art(mm_tagedit *e, const unsigned char *data, size_t n)
{
    const char *mime = mm_image_mime(data, n);
    mm_canvas img;
    if (!mime || mm_image_decode(data, n, &img)) return -1;
    unsigned char *png = NULL;
    size_t pn = 0;
    if (strcmp(mime, "image/jpeg") && strcmp(mime, "image/png")) {
        png = mm_image_png(&img, &pn);
        if (png) { data = png; n = pn; mime = "image/png"; }
    }
    mm_canvas_free(&img);
    mm_tagx *x = e->multi ? &e->mx : e->nsel == 1 ? &e->t[e->sel[0]].x : NULL;
    if (x) {
        set_art(x, data, n, mime);
        if (!e->multi) e->t[e->sel[0]].dirty = 1;
        show_art(e, x);
        mm_dlg_enable(e->d, P_HOST, 1404, 1);
    }
    free(png);
    return x ? 0 : -1;
}
const unsigned char *mm_tagedit_art(mm_tagedit *e, size_t *n, const char **mime)
{
    const mm_tagx *x = e->multi ? &e->mx : e->nsel == 1 ? &e->t[e->sel[0]].x : NULL;
    if (!x || !x->art) { *n = 0; return NULL; }
    *n = x->artn; *mime = x->art_mime[0] ? x->art_mime : "image/jpeg";
    return x->art;
}
int mm_tagedit_results(mm_tagedit *e, const char ***lines, const char ***paths)
{
    *lines = (const char **)e->rl; *paths = (const char **)e->rp;
    return e->nr;
}
