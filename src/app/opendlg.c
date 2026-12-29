#define _GNU_SOURCE
#include "../audio/decoder.h"
#include "opendlg.h"
#include "instance.h"
#include "../gfx/bmp.h"
#include "../gfx/text.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
enum { SRC_LIB, SRC_PL, SRC_CD, SRC_PC, NSRC };
static const char *src_name[NSRC] = { "Library Tracks", "Playlists", "CD Player", "My Computer" };
enum { IT_TRACK, IT_DIR, IT_UP, IT_PLAYLIST, IT_MSG, IT_VALUE };
static const char *cat_name[] = { "All Tracks", "Albums", "Artists", "Genres", "Tempos", "Moods", "Situations", "Preferences" };
#define NCAT 8
static const char *type_name[] = { "All Song Files", "MP3 files (*.mp3)", "WAV files (*.wav)", "Windows Media files (*.wma)",
                                   "Ogg Vorbis files (*.ogg)", "FLAC files (*.flac)", "Opus files (*.opus)", "Playlists (*.m3u, *.pls)",
                                   "MP4 files (*.mp4, *.m4v)", "Matroska files (*.mkv)", "WebM files (*.webm)", "Windows Media Video files (*.wmv, *.asf)",
                                   "AVI files (*.avi)", "MPEG files (*.mpg, *.mpeg)", "QuickTime files (*.mov, *.qt)" };
static const char *type_ext[][3] = { { NULL }, { ".mp3", ".mp2" }, { ".wav" }, { ".wma" }, { ".ogg", ".oga" }, { ".flac" }, { ".opus" }, { ".m3u", ".m3u8", ".pls" },
                                     { ".mp4", ".m4v" }, { ".mkv" }, { ".webm" }, { ".wmv", ".asf" }, { ".avi" }, { ".mpg", ".mpeg" }, { ".mov", ".qt" } };
#define NTYPE 15
typedef struct { char *text, *path, *title, *artist; int ms, kind; } item;
struct mm_opendlg {
    mm_dlg *d;
    const mm_library *lib;
    int src, cat, type;
    char dir[1024];
    mm_canvas icons; int icons_ok;
    mm_canvas licons; int licons_ok;
    const char *notice;
    item *it; int nit;
    mm_open_item *res; int nres;
};
#define BAR 1372
#define LIST 1373
#define UPBTN 32942
#define COMBO 1374
static void items_free(mm_opendlg *o)
{
    for (int i = 0; i < o->nit; i++) { free(o->it[i].text); free(o->it[i].path); free(o->it[i].title); free(o->it[i].artist); }
    free(o->it); o->it = NULL; o->nit = 0;
    mm_dlg_list_clear(o->d, 0, LIST);
}
static void add_item(mm_opendlg *o, int kind, const char *text, const char *path, const char *title, const char *artist, int ms)
{
    item *x = realloc(o->it, (size_t)(o->nit + 1) * sizeof *x);
    if (!x) return;
    o->it = x;
    item *t = &o->it[o->nit++];
    t->kind = kind; t->ms = ms;
    t->text = strdup(text); t->path = path ? strdup(path) : NULL;
    t->title = title ? strdup(title) : NULL; t->artist = artist ? strdup(artist) : NULL;
    mm_dlg_list_add(o->d, 0, LIST, text);
    int ic = kind == IT_TRACK ? 1 : kind == IT_DIR ? 7 : kind == IT_PLAYLIST || kind == IT_VALUE ? 4 : -1;
    mm_dlg_list_set_icon(o->d, 0, LIST, o->nit - 1, ic);
}
#define HEAD 20
static int item_y(int i) { return HEAD + 10 + i * 62; }
static void draw_bar(mm_opendlg *o)
{
    int w, h;
    mm_dlg_ctl_size(o->d, 0, BAR, &w, &h);
    mm_canvas c;
    if (w <= 0 || h <= 0 || mm_canvas_init(&c, w, h)) return;
    mm_fill(&c, (mm_rect){ 0, 0, w, h }, 0xff808080u);
    mm_fill(&c, (mm_rect){ 0, 0, w, HEAD }, 0xffc0c0c0u);
    mm_fill(&c, (mm_rect){ 0, 0, w, 1 }, 0xffffffffu); mm_fill(&c, (mm_rect){ 0, 0, 1, HEAD }, 0xffffffffu);
    mm_fill(&c, (mm_rect){ 0, HEAD - 1, w, 1 }, 0xff000000u); mm_fill(&c, (mm_rect){ w - 1, 0, 1, HEAD }, 0xff000000u);
    mm_font *f = mm_font_get("MS Sans Serif,8,FW_NORMAL");
    mm_text_draw(&c, f, "Music Sources", (mm_rect){ 0, 0, w, HEAD }, MM_ALIGN_CENTER, 0xff000000u);
    for (int i = 0; i < NSRC; i++) {
        int x = (w - 32) / 2, y = item_y(i);
        if (o->icons_ok) mm_blit(&c, x, y, &o->icons, i * 32, 0, 32, 32);
        if (i == o->src) {
            mm_fill(&c, (mm_rect){ x - 2, y - 2, 36, 1 }, 0xff000000u); mm_fill(&c, (mm_rect){ x - 2, y - 2, 1, 36 }, 0xff000000u);
            mm_fill(&c, (mm_rect){ x - 2, y + 33, 36, 1 }, 0xffffffffu); mm_fill(&c, (mm_rect){ x + 33, y - 2, 1, 36 }, 0xffffffffu);
        }
        mm_text_draw(&c, f, src_name[i], (mm_rect){ 0, y + 36, w, 14 }, MM_ALIGN_CENTER, 0xffffffffu);
    }
    mm_dlg_set_image(o->d, 0, BAR, &c);
    mm_canvas_free(&c);
}
static int cmp_str(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static const char *cat_field(const mm_libtrack *t, int cat)
{
    switch (cat) {
    case 1: return t->tag.album; case 2: return t->tag.artist; case 3: return t->tag.genre; case 4: return t->tag.tempo;
    case 5: return t->tag.mood; case 6: return t->tag.situation; default: return t->tag.pref;
    }
}
static void fill_library(mm_opendlg *o)
{
    const mm_library *l = o->lib;
    if (o->cat == 0) {
        for (int i = 0; l && i < l->n; i++) {
            if (l->t[i].cd) continue;
            char b[600];
            if (l->t[i].tag.artist[0]) snprintf(b, sizeof b, "%s - %s", l->t[i].tag.artist, l->t[i].tag.title);
            else snprintf(b, sizeof b, "%s", l->t[i].tag.title);
            add_item(o, IT_TRACK, b, l->t[i].path, l->t[i].tag.title, l->t[i].tag.artist, l->t[i].ms);
        }
    } else {
        const char **v = malloc((size_t)(l ? l->n + 1 : 1) * sizeof *v);
        int n = 0;
        for (int i = 0; l && i < l->n; i++) if (!l->t[i].cd && cat_field(&l->t[i], o->cat)[0]) v[n++] = cat_field(&l->t[i], o->cat);
        qsort(v, (size_t)n, sizeof *v, cmp_str);
        for (int i = 0; i < n; i++) if (!i || strcmp(v[i], v[i - 1])) add_item(o, IT_VALUE, v[i], NULL, NULL, NULL, 0);
        free(v);
    }
    if (!o->nit) add_item(o, IT_MSG, "There are no songs in that category in your Music Library", NULL, NULL, NULL, 0);
}
static int has_ext(const char *name, const char *const *ext)
{
    const char *e = strrchr(name, '.');
    for (int k = 0; k < 3 && ext[k]; k++) if (e && !strcasecmp(e, ext[k])) return 1;
    return 0;
}
static int cmp_name(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void list_playlists(mm_opendlg *o, const char *dir, int own)
{
    DIR *dd = opendir(dir);
    if (!dd) return;
    struct dirent *e;
    char **nm = NULL; int n = 0;
    while ((e = readdir(dd))) {
        if (e->d_name[0] == '.' || !has_ext(e->d_name, type_ext[7])) continue;
        if (own && !strcasecmp(e->d_name, "DefaultPlayList.m3u")) continue;
        nm = realloc(nm, (size_t)(n + 1) * sizeof *nm);
        nm[n++] = strdup(e->d_name);
    }
    closedir(dd);
    if (n) qsort(nm, (size_t)n, sizeof *nm, cmp_name);
    for (int i = 0; i < n; i++) {
        char p[1400], shown[300];
        snprintf(p, sizeof p, "%s/%s", dir, nm[i]);
        size_t l = strlen(nm[i]);
        if (own && l > 4 && !strcasecmp(nm[i] + l - 4, ".m3u")) snprintf(shown, sizeof shown, "%.*s", (int)(l - 4), nm[i]);
        else snprintf(shown, sizeof shown, "%s", nm[i]);
        add_item(o, IT_PLAYLIST, shown, p, NULL, NULL, 0);
        free(nm[i]);
    }
    free(nm);
}
static void fill_playlists(mm_opendlg *o)
{
    char p[1100];
    const char *h = getenv("HOME");
    mm_playlists_dir(p, sizeof p);
    list_playlists(o, p, 1);
    const char *m = getenv("XDG_MUSIC_DIR");
    if (m && *m) list_playlists(o, m, 0);
    else { snprintf(p, sizeof p, "%.1000s/Music", h ? h : "."); list_playlists(o, p, 0); }
    if (!o->nit) o->notice = "No playlists exist yet. See \"Getting Started\" in the Help index.";
}
static const mm_library *g_cdlib;
static int cmp_cdtrack(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return g_cdlib->t[x].tag.track - g_cdlib->t[y].tag.track;
}
static void fill_cd(mm_opendlg *o)
{
    const mm_library *l = o->lib;
    int *ix = malloc((size_t)(l ? l->n + 1 : 1) * sizeof *ix), n = 0;
    for (int i = 0; l && i < l->n; i++) if (l->t[i].cd) ix[n++] = i;
    g_cdlib = l;
    qsort(ix, (size_t)n, sizeof *ix, cmp_cdtrack);
    for (int k = 0; k < n; k++) {
        const mm_libtrack *t = &l->t[ix[k]];
        char b[300];
        snprintf(b, sizeof b, "%02d  %s", t->tag.track, t->tag.title);
        add_item(o, IT_TRACK, b, t->path, t->tag.title, t->tag.artist, t->ms);
    }
    free(ix);
    if (!o->nit) add_item(o, IT_MSG, "There is no audio CD in the drive", NULL, NULL, NULL, 0);
}
static void fill_computer(mm_opendlg *o)
{
    DIR *dd = opendir(o->dir);
    if (!dd) return;
    char **dirs = NULL, **files = NULL;
    int nd = 0, nf = 0;
    struct dirent *e;
    while ((e = readdir(dd))) {
        if (e->d_name[0] == '.') continue;
        char p[1400]; struct stat st;
        snprintf(p, sizeof p, "%s/%s", strcmp(o->dir, "/") ? o->dir : "", e->d_name);
        if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { dirs = realloc(dirs, (size_t)(nd + 1) * sizeof *dirs); dirs[nd++] = strdup(e->d_name); }
        else if (S_ISREG(st.st_mode)) {
            int ok = o->type == 0 ? mm_lib_is_audio_file(e->d_name) || mm_decoder_is_video(e->d_name) || has_ext(e->d_name, type_ext[7])
                   : has_ext(e->d_name, type_ext[o->type]);
            if (ok) { files = realloc(files, (size_t)(nf + 1) * sizeof *files); files[nf++] = strdup(e->d_name); }
        }
    }
    closedir(dd);
    qsort(dirs, (size_t)nd, sizeof *dirs, cmp_str);
    qsort(files, (size_t)nf, sizeof *files, cmp_str);
    for (int i = 0; i < nd; i++) {
        char t[300], p[1400];
        snprintf(t, sizeof t, "%s/", dirs[i]);
        snprintf(p, sizeof p, "%s/%s", strcmp(o->dir, "/") ? o->dir : "", dirs[i]);
        add_item(o, IT_DIR, t, p, NULL, NULL, 0);
        free(dirs[i]);
    }
    for (int i = 0; i < nf; i++) {
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", strcmp(o->dir, "/") ? o->dir : "", files[i]);
        add_item(o, has_ext(files[i], type_ext[7]) ? IT_PLAYLIST : IT_TRACK, files[i], p, NULL, NULL, 0);
        free(files[i]);
    }
    free(dirs); free(files);
}
static void fill_combo(mm_opendlg *o)
{
    mm_dlg_combo_clear(o->d, 0, COMBO);
    if (o->src == SRC_LIB) {
        for (int i = 0; i < NCAT; i++) mm_dlg_combo_add(o->d, 0, COMBO, cat_name[i]);
        mm_dlg_combo_set_sel(o->d, 0, COMBO, o->cat);
    } else if (o->src == SRC_PC) {
        int n = 0;
        mm_dlg_combo_add(o->d, 0, COMBO, "/"); n++;
        for (const char *s = o->dir + 1; *s; s++)
            if (*s == '/' || !s[1]) {
                char b[1024];
                snprintf(b, sizeof b, "%.*s", (int)(s - o->dir + (*s == '/' ? 0 : 1)), o->dir);
                mm_dlg_combo_add(o->d, 0, COMBO, b); n++;
            }
        mm_dlg_combo_set_sel(o->d, 0, COMBO, n - 1);
    } else {
        mm_dlg_combo_add(o->d, 0, COMBO, src_name[o->src]);
        mm_dlg_combo_set_sel(o->d, 0, COMBO, 0);
    }
}
static void refill(mm_opendlg *o)
{
    items_free(o);
    switch (o->src) {
    case SRC_LIB: fill_library(o); break;
    case SRC_PL: fill_playlists(o); break;
    case SRC_CD: fill_cd(o); break;
    default: fill_computer(o); break;
    }
    mm_dlg_enable(o->d, 0, 1575, o->src == SRC_PC);
}
static void choose(mm_opendlg *o, int src)
{
    o->src = src;
    fill_combo(o);
    refill(o);
    draw_bar(o);
}
mm_opendlg *mm_open_new(mm_dlg *d, const mm_library *lib, const char *data_dir, int my_computer)
{
    mm_opendlg *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    o->d = d; o->lib = lib;
    char p[1300];
    snprintf(p, sizeof p, "%s/Resources/mmjb_184.bmp", data_dir ? data_dir : "data");
    o->icons_ok = mm_bmp_load(p, &o->icons) == 0;
    snprintf(p, sizeof p, "%s/Resources/mmjb_186.bmp", data_dir ? data_dir : "data");
    o->licons_ok = mm_bmp_load(p, &o->licons) == 0;
    if (o->licons_ok) mm_dlg_list_set_icons(d, 0, LIST, &o->licons, 16);
    const char *h = getenv("HOME");
    snprintf(o->dir, sizeof o->dir, "%s", h && *h ? h : "/");
    mm_dlg_set_visible(d, 0, BAR, 1);
    mm_dlg_set_visible(d, 0, LIST, 1);
    mm_dlg_set_clickable(d, 0, BAR);
    mm_dlg_set_check(d, 0, 1375, 1);
    {
        mm_canvas up;
        snprintf(p, sizeof p, "%s/Resources/mmjb_192.bmp", data_dir ? data_dir : "data");
        if (!mm_bmp_load(p, &up)) {
            int cx, cy, cw, ch;
            mm_dlg_ctl_pos(d, 0, COMBO, &cx, &cy); mm_dlg_ctl_size(d, 0, COMBO, &cw, &ch);
            mm_dlg_add_tool_button(d, 0, UPBTN, cx + cw + 4, cy, 24, 24, &up);
            mm_canvas_free(&up);
        }
    }
    for (int i = 0; i < NTYPE; i++) mm_dlg_combo_add(d, 0, 1575, type_name[i]);
    mm_dlg_combo_set_sel(d, 0, 1575, 0);
    choose(o, my_computer ? SRC_PC : SRC_LIB);
    return o;
}
static void enter(mm_opendlg *o, const char *dir)
{
    snprintf(o->dir, sizeof o->dir, "%s", dir && *dir ? dir : "/");
    fill_combo(o);
    refill(o);
}
int mm_open_command(mm_opendlg *o, int id)
{
    switch (id) {
    case UPBTN:
        if (o->src == SRC_PC && strcmp(o->dir, "/")) {
            char b[1024];
            snprintf(b, sizeof b, "%s", o->dir);
            char *sl = strrchr(b, '/');
            if (sl == b) b[1] = 0; else if (sl) *sl = 0;
            enter(o, b);
        }
        return 1;
    case BAR: {
        int x, y;
        mm_dlg_last_click(o->d, &x, &y);
        for (int i = 0; i < NSRC; i++) if (y >= item_y(i) - 4 && y < item_y(i) + 52) { if (i != o->src) choose(o, i); break; }
        return o->notice ? 3 : 1;
    }
    case COMBO: {
        int s = mm_dlg_combo_sel(o->d, 0, COMBO);
        if (o->src == SRC_LIB) { o->cat = s < 0 ? 0 : s; refill(o); }
        else if (o->src == SRC_PC && s >= 0) {
            char b[1024];
            snprintf(b, sizeof b, "%s", mm_dlg_combo_sel(o->d, 0, COMBO) == 0 ? "/" : "");
            if (s > 0) {
                int k = 0;
                const char *e = o->dir + 1;
                for (; *e; e++) if (*e == '/' && ++k == s) break;
                snprintf(b, sizeof b, "%.*s", (int)(e - o->dir), o->dir);
            }
            enter(o, b);
        }
        return 1;
    }
    case 1575: o->type = mm_dlg_combo_sel(o->d, 0, 1575); if (o->type < 0) o->type = 0; if (o->src == SRC_PC) refill(o); return 1;
    case 1376: mm_dlg_list_select_all(o->d, 0, LIST, 1); return 1;
    case LIST: {
        int i = mm_dlg_list_current(o->d, 0, LIST);
        if (i < 0 || i >= o->nit || !mm_dlg_list_dblclick(o->d)) return 1;
        item *t = &o->it[i];
        if (t->kind == IT_DIR) { char p[1024]; snprintf(p, sizeof p, "%s", t->path); enter(o, p); return 1; }
        if (t->kind == IT_UP) {
            char p[1024];
            snprintf(p, sizeof p, "%s", o->dir);
            char *sl = strrchr(p, '/');
            if (sl == p) p[1] = 0; else if (sl) *sl = 0;
            enter(o, p);
            return 1;
        }
        if (t->kind == IT_MSG) return 1;
        return 2;
    }
    }
    return 0;
}
static void push(mm_opendlg *o, const char *path, const char *title, const char *artist, int ms, int playlist)
{
    mm_open_item *x = realloc(o->res, (size_t)(o->nres + 1) * sizeof *x);
    if (!x) return;
    o->res = x;
    mm_open_item *r = &o->res[o->nres++];
    r->path = strdup(path); r->title = title ? strdup(title) : NULL; r->artist = artist ? strdup(artist) : NULL;
    r->ms = ms; r->playlist = playlist;
}
int mm_open_result(mm_opendlg *o, mm_open_item **items, int *clear, const char **msg)
{
    for (int i = 0; i < o->nres; i++) { free(o->res[i].path); free(o->res[i].title); free(o->res[i].artist); }
    free(o->res); o->res = NULL; o->nres = 0;
    *msg = NULL;
    int any = 0;
    for (int i = 0; i < o->nit; i++) {
        if (!mm_dlg_list_selected(o->d, 0, LIST, i)) continue;
        item *t = &o->it[i];
        any = 1;
        if (t->kind == IT_TRACK) push(o, t->path, t->title, t->artist, t->ms, 0);
        else if (t->kind == IT_PLAYLIST) push(o, t->path, NULL, NULL, 0, 1);
        else if (t->kind == IT_VALUE) {
            const mm_library *l = o->lib;
            for (int k = 0; l && k < l->n; k++)
                if (!l->t[k].cd && !strcmp(cat_field(&l->t[k], o->cat), t->text))
                    push(o, l->t[k].path, l->t[k].tag.title, l->t[k].tag.artist, l->t[k].ms, 0);
        }
    }
    if (!any) *msg = "Make a selection before clicking Play.";
    else if (!o->nres) *msg = "No songs were selected, please choose the songs you want to play.";
    *items = o->res;
    *clear = mm_dlg_check(o->d, 0, 1375);
    return o->nres;
}
void mm_open_free(mm_opendlg *o)
{
    if (!o) return;
    items_free(o);
    for (int i = 0; i < o->nres; i++) { free(o->res[i].path); free(o->res[i].title); free(o->res[i].artist); }
    free(o->res);
    if (o->icons_ok) mm_canvas_free(&o->icons);
    if (o->licons_ok) { mm_dlg_list_set_icons(o->d, 0, LIST, NULL, 0); mm_canvas_free(&o->licons); }
    free(o);
}
const char *mm_open_notice(mm_opendlg *o) { const char *n = o ? o->notice : NULL; if (o) o->notice = NULL; return n; }
