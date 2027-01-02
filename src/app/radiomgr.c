#define _GNU_SOURCE
#include "radiomgr.h"
#include "instance.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static mm_rstation *g_st; static int g_n, g_loaded;
static void file_path(char *out, size_t n)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%s/mfmb/radio-stations.tsv", x);
    else snprintf(out, n, "%s/.config/mfmb/radio-stations.tsv", h ? h : ".");
}
static void field(char *dst, size_t n, char **p)
{
    char *s = *p, *e = strchr(s, '\t');
    if (!e) e = s + strlen(s);
    size_t k = (size_t)(e - s) < n - 1 ? (size_t)(e - s) : n - 1;
    memcpy(dst, s, k); dst[k] = 0;
    *p = *e ? e + 1 : e;
}
static void load(void)
{
    if (g_loaded) return;
    g_loaded = 1;
    char path[1024], line[4096];
    file_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        mm_rstation s; memset(&s, 0, sizeof s);
        char *p = line, br[16];
        field(s.uuid, sizeof s.uuid, &p); field(s.name, sizeof s.name, &p); field(s.url, sizeof s.url, &p);
        field(s.homepage, sizeof s.homepage, &p); field(s.favicon, sizeof s.favicon, &p); field(s.tags, sizeof s.tags, &p);
        field(s.cc, sizeof s.cc, &p); field(s.country, sizeof s.country, &p); field(s.language, sizeof s.language, &p);
        field(s.codec, sizeof s.codec, &p); field(br, sizeof br, &p);
        s.bitrate = atoi(br); s.ok = 1;
        if (!s.uuid[0] || !s.url[0]) continue;
        mm_rstation *n = realloc(g_st, (size_t)(g_n + 1) * sizeof *n);
        if (!n) break;
        g_st = n; g_st[g_n++] = s;
    }
    fclose(f);
}
static void clean(char *d, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 1 < n; s++) d[k++] = (*s == '\t' || *s == '\n' || *s == '\r') ? ' ' : *s;
    d[k] = 0;
}
static int save(void)
{
    char path[1024], tmp[1100];
    file_path(path, sizeof path);
    char dir[1024]; snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; mm_mkdirs(dir); }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fprintf(f, "# MusicFire Matchbox: Custom Radio Stations (uuid, name, stream, homepage, logo, genres, country code, country, language, codec, kbps)\n");
    for (int i = 0; i < g_n; i++) {
        const mm_rstation *s = &g_st[i];
        char c[11][1100];
        clean(c[0], sizeof c[0], s->uuid); clean(c[1], sizeof c[1], s->name); clean(c[2], sizeof c[2], s->url);
        clean(c[3], sizeof c[3], s->homepage); clean(c[4], sizeof c[4], s->favicon); clean(c[5], sizeof c[5], s->tags);
        clean(c[6], sizeof c[6], s->cc); clean(c[7], sizeof c[7], s->country); clean(c[8], sizeof c[8], s->language);
        clean(c[9], sizeof c[9], s->codec);
        fprintf(f, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\n", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], s->bitrate);
    }
    int bad = ferror(f);
    if (fclose(f) || bad || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}
int mm_rstore_count(void) { load(); return g_n; }
const mm_rstation *mm_rstore_get(int i) { load(); return i >= 0 && i < g_n ? &g_st[i] : NULL; }
int mm_rstore_find(const char *uuid)
{
    load();
    for (int i = 0; i < g_n; i++) if (!strcmp(g_st[i].uuid, uuid)) return i;
    return -1;
}
int mm_rstore_add(const mm_rstation *s)
{
    load();
    for (int i = 0; i < g_n; i++) if (!strcmp(g_st[i].uuid, s->uuid) || !strcmp(g_st[i].url, s->url)) return 0;
    mm_rstation *n = realloc(g_st, (size_t)(g_n + 1) * sizeof *n);
    if (!n) return -1;
    g_st = n; g_st[g_n++] = *s;
    return save() ? -1 : 1;
}
int mm_rstore_is_own(const mm_rstation *s) { return !strncmp(s->uuid, "own-", 4); }
enum { L_LIST = 9411, B_NEW = 9412, B_REMOVE = 9413, B_UP = 9414, B_DOWN = 9415, B_PLAY = 9416,
       E_NAME = 9417, E_URL = 9418, B_SAVE = 9419, S_STATUS = 9420 };
struct mm_radiomgr { mm_dlg *d; int cur, fresh, play; };
static void status(mm_radiomgr *g, const char *s) { mm_dlg_set_text(g->d, 0, S_STATUS, s); }
static void fill(mm_radiomgr *g)
{
    mm_dlg_list_clear(g->d, 0, L_LIST);
    for (int i = 0; i < g_n; i++) {
        char s[1100];
        snprintf(s, sizeof s, "%s%s", g_st[i].name[0] ? g_st[i].name : g_st[i].url, mm_rstore_is_own(&g_st[i]) ? "" : " (directory)");
        mm_dlg_list_add(g->d, 0, L_LIST, s);
    }
    if (g->cur >= g_n) g->cur = g_n - 1;
    if (g->cur >= 0 && !g->fresh) { mm_dlg_list_set_selected(g->d, 0, L_LIST, g->cur, 1); mm_dlg_list_set_current(g->d, 0, L_LIST, g->cur); }
}
static void show(mm_radiomgr *g)
{
    const mm_rstation *s = !g->fresh && g->cur >= 0 ? &g_st[g->cur] : NULL;
    mm_dlg_set_text(g->d, 0, E_NAME, s ? s->name : "");
    mm_dlg_set_text(g->d, 0, E_URL, s ? s->url : "");
    int any = s != NULL;
    mm_dlg_enable(g->d, 0, B_REMOVE, any);
    mm_dlg_enable(g->d, 0, B_PLAY, any);
    mm_dlg_enable(g->d, 0, B_UP, any && g->cur > 0);
    mm_dlg_enable(g->d, 0, B_DOWN, any && g->cur < g_n - 1);
    mm_dlg_enable(g->d, 0, E_URL, !s || mm_rstore_is_own(s));
}
mm_radiomgr *mm_radiomgr_new(int sel, int new_one)
{
    load();
    mm_dlg *d = mm_dlg_new(9410);
    if (!d) return NULL;
    mm_radiomgr *g = calloc(1, sizeof *g);
    g->d = d;
    g->cur = sel >= 0 && sel < g_n ? sel : g_n ? 0 : -1;
    g->fresh = new_one || g_n == 0;
    g->play = -1;
    fill(g); show(g);
    if (g->fresh) { status(g, "Give the station a name and its stream address, then Save."); mm_dlg_set_focus(d, 0, E_NAME); }
    return g;
}
void mm_radiomgr_free(mm_radiomgr *g) { if (g) { mm_dlg_free(g->d); free(g); } }
mm_dlg *mm_radiomgr_dialog(mm_radiomgr *g) { return g ? g->d : NULL; }
int mm_radiomgr_play_index(const mm_radiomgr *g) { return g ? g->play : -1; }
static int do_save(mm_radiomgr *g)
{
    const char *name = mm_dlg_text(g->d, 0, E_NAME), *url = mm_dlg_text(g->d, 0, E_URL);
    char n[160], u[1024];
    snprintf(n, sizeof n, "%s", name ? name : "");
    snprintf(u, sizeof u, "%s", url ? url : "");
    if (!n[0]) { status(g, "The station needs a name."); return 0; }
    if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8)) { status(g, "The stream address must begin with http:// or https://."); return 0; }
    if (g->fresh) {
        mm_rstation s; memset(&s, 0, sizeof s);
        snprintf(s.uuid, sizeof s.uuid, "own-%08lx%04x", (unsigned long)time(NULL), (unsigned)(rand() & 0xffff));
        snprintf(s.name, sizeof s.name, "%s", n);
        snprintf(s.url, sizeof s.url, "%s", u);
        s.ok = 1;
        int r = mm_rstore_add(&s);
        if (r == 0) { status(g, "A station with that stream address is kept already."); return 0; }
        if (r < 0) { status(g, "The station could not be saved."); return 0; }
        g->fresh = 0; g->cur = g_n - 1;
    } else if (g->cur >= 0) {
        snprintf(g_st[g->cur].name, sizeof g_st[g->cur].name, "%s", n);
        if (mm_rstore_is_own(&g_st[g->cur])) snprintf(g_st[g->cur].url, sizeof g_st[g->cur].url, "%s", u);
        if (save()) { status(g, "The stations could not be saved."); return 0; }
    }
    fill(g); show(g);
    status(g, "Saved.");
    return 1;
}
int mm_radiomgr_event(mm_radiomgr *g, int res)
{
    int r = (res & MM_DLGR_REDRAW) ? MM_RM_REDRAW : 0;
    if (res & (MM_DLGR_CANCEL | MM_DLGR_OK)) return MM_RM_CLOSE;
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return r;
    int pg, id;
    mm_dlg_last_command(g->d, &pg, &id);
    if (id == L_LIST) {
        int c = mm_dlg_list_current(g->d, 0, L_LIST);
        if (c >= 0 && (c != g->cur || g->fresh)) { g->cur = c; g->fresh = 0; show(g); status(g, ""); }
        return MM_RM_REDRAW;
    }
    if (!(res & MM_DLGR_COMMAND)) return r;
    switch (id) {
    case B_NEW: g->fresh = 1; fill(g); show(g); status(g, "Give the station a name and its stream address, then Save."); mm_dlg_set_focus(g->d, 0, E_NAME); return MM_RM_REDRAW;
    case B_SAVE: return MM_RM_REDRAW | (do_save(g) ? MM_RM_CHANGED : 0);
    case B_REMOVE:
        if (g->cur < 0 || g->fresh) return MM_RM_REDRAW;
        memmove(g_st + g->cur, g_st + g->cur + 1, (size_t)(g_n - g->cur - 1) * sizeof *g_st);
        g_n--;
        save();
        if (g->cur >= g_n) g->cur = g_n - 1;
        fill(g); show(g); status(g, "Removed.");
        return MM_RM_REDRAW | MM_RM_CHANGED;
    case B_UP: case B_DOWN: {
        int to = g->cur + (id == B_UP ? -1 : 1);
        if (g->cur < 0 || g->fresh || to < 0 || to >= g_n) return MM_RM_REDRAW;
        mm_rstation t = g_st[g->cur]; g_st[g->cur] = g_st[to]; g_st[to] = t;
        g->cur = to; save();
        fill(g); show(g);
        return MM_RM_REDRAW | MM_RM_CHANGED;
    }
    case B_PLAY:
        if (g->cur < 0 || g->fresh) return MM_RM_REDRAW;
        g->play = g->cur;
        return MM_RM_REDRAW | MM_RM_PLAY;
    }
    return r;
}
mm_dlg *mm_radiosearch_new(const char *last)
{
    mm_dlg *d = mm_dlg_new(9430);
    if (!d) return NULL;
    mm_dlg_set_text(d, 0, 9431, last ? last : "");
    mm_dlg_set_focus(d, 0, 9431);
    return d;
}
