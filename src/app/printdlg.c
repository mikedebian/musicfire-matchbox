#define _GNU_SOURCE
#include "printdlg.h"
#include "settings.h"
#include "cupsapi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
struct mm_printdlg {
    mm_dlg *d;
    char **printers; int nprinters;
    char **pls; int npls;
    int props_for;
    char media[128], sides[32];
    double paper_w, paper_h;
    int landscape;
    int borrowed;
};
static void printer_info(mm_printdlg *p)
{
    int s = mm_dlg_combo_sel(p->d, 0, 1139);
    char st[256] = "", ty[256] = "", wh[256] = "", co[256] = "";
    if (s >= 0 && s < p->nprinters) mm_cups_info(p->printers[s], st, ty, wh, co, sizeof st);
    mm_dlg_set_text(p->d, 0, 1099, st);
    mm_dlg_set_text(p->d, 0, 1098, ty);
    mm_dlg_set_text(p->d, 0, 1101, wh);
    mm_dlg_set_text(p->d, 0, 1100, co);
}
mm_printdlg *mm_printdlg_new(int what)
{
    mm_dlg *d = mm_dlg_new(225);
    if (!d) return NULL;
    mm_printdlg *p = calloc(1, sizeof *p);
    p->d = d;
    int def;
    p->nprinters = mm_cups_printers(&p->printers, &def);
    if (p->nprinters < 0) p->nprinters = 0;
    p->props_for = -1;
    mm_dlg_combo_clear(d, 0, 1139);
    for (int i = 0; i < p->nprinters; i++) mm_dlg_combo_add(d, 0, 1139, p->printers[i]);
    mm_dlg_combo_set_sel(d, 0, 1139, def >= 0 ? def : p->nprinters ? 0 : -1);
    mm_dlg_enable(d, 0, 1025, p->nprinters > 0);
    printer_info(p);
    mm_dlg_combo_clear(d, 0, 4000);
    mm_dlg_combo_add(d, 0, 4000, "Music Library");
    mm_dlg_combo_add(d, 0, 4000, "Playlist");
    mm_dlg_combo_set_sel(d, 0, 4000, what);
    mm_dlg_combo_clear(d, 0, 1558);
    mm_dlg_combo_add(d, 0, 1558, "<default>");
    for (int k = 1; k <= mm_print_layouts(); k++) mm_dlg_combo_add(d, 0, 1558, mm_print_layout_name(k));
    mm_dlg_combo_set_sel(d, 0, 1558, 0);
    mm_dlg_set_text(d, 0, 1154, "1");
    p->pls = calloc(1, sizeof *p->pls);
    p->pls[0] = strdup("Current Playlist");
    p->npls = 1;
    return p;
}
mm_printdlg *mm_printdlg_on(mm_dlg *d)
{
    mm_printdlg *p = calloc(1, sizeof *p);
    p->d = d; p->borrowed = 1;
    int def;
    p->nprinters = mm_cups_printers(&p->printers, &def);
    if (p->nprinters < 0) p->nprinters = 0;
    p->props_for = -1;
    mm_dlg_combo_clear(d, 0, 1139);
    for (int i = 0; i < p->nprinters; i++) mm_dlg_combo_add(d, 0, 1139, p->printers[i]);
    mm_dlg_combo_set_sel(d, 0, 1139, def >= 0 ? def : p->nprinters ? 0 : -1);
    mm_dlg_enable(d, 0, 1025, p->nprinters > 0);
    printer_info(p);
    mm_dlg_set_text(d, 0, 1154, "1");
    return p;
}
void mm_printdlg_printer_changed(mm_printdlg *p)
{
    printer_info(p);
    p->props_for = -1; p->landscape = 0; p->paper_w = p->paper_h = 0; p->media[0] = p->sides[0] = 0;
}
void mm_printdlg_paper(mm_printdlg *p, double *w, double *h)
{
    *w = p->paper_w; *h = p->paper_h;
    if (*w > 0 && *h > 0) return;
    *w = *h = 0;
    const char *pr = mm_printdlg_printer(p);
    mm_cups_media *m = NULL;
    int def = -1, n = pr ? mm_cups_media_list(pr, &m, &def) : 0;
    if (n > 0 && def >= 0 && def < n && m[def].w > 0 && m[def].h > 0) {
        double a = m[def].w / 2540.0, b = m[def].h / 2540.0;
        *w = a < b ? a : b; *h = a < b ? b : a;
    }
    free(m);
}
void mm_printdlg_free(mm_printdlg *p)
{
    if (!p) return;
    for (int i = 0; i < p->nprinters; i++) free(p->printers[i]);
    for (int i = 0; i < p->npls; i++) free(p->pls[i]);
    free(p->printers); free(p->pls);
    if (!p->borrowed) mm_dlg_free(p->d);
    free(p);
}
mm_dlg *mm_printdlg_dialog(mm_printdlg *p) { return p->d; }
int mm_printdlg_event(mm_printdlg *p, int res)
{
    int r = (res & MM_DLGR_REDRAW) ? MM_PD_REDRAW : 0;
    if (res & MM_DLGR_OK) return MM_PD_PRINT;
    if (res & MM_DLGR_CANCEL) return MM_PD_CLOSE;
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) {
        int pg, id;
        mm_dlg_last_command(p->d, &pg, &id);
        if (id == 1139) { mm_printdlg_printer_changed(p); return MM_PD_REDRAW; }
        if (id == 1025 && (res & MM_DLGR_COMMAND)) return mm_dlg_combo_sel(p->d, 0, 1139) >= 0 ? MM_PD_PROPS : r;
        if (id == 4002 && (res & MM_DLGR_COMMAND)) return mm_dlg_combo_sel(p->d, 0, 4000) ? MM_PD_OPT_PL : MM_PD_OPT_LIB;
        if (id == 1517 && (res & MM_DLGR_COMMAND)) return MM_PD_PREVIEW;
    }
    return r;
}
static int g_cols_default[5] = { 0x1cc, 0x1fc, 0x22c, 0x58c, 0 };
static void lib_options(int cols[5], int *sortby, int *grid, int *pnum)
{
    *grid = mm_settings_get_int("MusicLibraryUI", "Print Gridlines", 1);
    *pnum = mm_settings_get_int("MusicLibraryUI", "Print Page Numbers", 1);
    *sortby = mm_settings_get_int("MusicLibraryUI", "Sort By", 0x1b4);
    memcpy(cols, g_cols_default, sizeof g_cols_default);
    const char *v = mm_settings_get_str("MusicLibraryUI", "Print Column list");
    if (v) {
        for (int i = 0; i < 5 && *v; i++) {
            cols[i] = atoi(v);
            const char *s = strchr(v, ';');
            if (!s) break;
            v = s + 1;
        }
    }
}
void mm_printdlg_request(mm_printdlg *p, mm_printreq *r)
{
    memset(r, 0, sizeof *r);
    r->what = mm_dlg_combo_sel(p->d, 0, 4000) > 0;
    r->layout = mm_dlg_combo_sel(p->d, 0, 1558);
    if (r->layout < 0) r->layout = 0;
    lib_options(r->cols, &r->sortby, &r->gridlines, &r->pagenums);
    r->paper_w = p->paper_w; r->paper_h = p->paper_h; r->landscape = p->landscape;
}
const char *mm_printdlg_media(mm_printdlg *p) { return p->media; }
const char *mm_printdlg_sides(mm_printdlg *p) { return p->sides; }
static mm_cups_media *g_media; static int g_nmedia;
void mm_printprops_init(mm_printdlg *p, mm_dlg *d)
{
    const char *pr = mm_printdlg_printer(p);
    free(g_media); g_media = NULL;
    int def = -1;
    g_nmedia = pr ? mm_cups_media_list(pr, &g_media, &def) : 0;
    mm_dlg_combo_clear(d, 0, 9141);
    int sel = def;
    for (int i = 0; i < g_nmedia; i++) {
        mm_dlg_combo_add(d, 0, 9141, g_media[i].name);
        if (p->media[0] && !strcmp(p->media, g_media[i].media)) sel = i;
    }
    if (!g_nmedia) mm_dlg_combo_add(d, 0, 9141, "(the printer's default)");
    mm_dlg_combo_set_sel(d, 0, 9141, g_nmedia ? (sel >= 0 ? sel : 0) : 0);
    mm_dlg_enable(d, 0, 9141, g_nmedia > 0);
    mm_dlg_set_check(d, 0, 9142, !p->landscape);
    mm_dlg_set_check(d, 0, 9143, p->landscape);
    mm_dlg_combo_clear(d, 0, 9144);
    mm_dlg_combo_add(d, 0, 9144, "None");
    mm_dlg_combo_add(d, 0, 9144, "Flip on long edge");
    mm_dlg_combo_add(d, 0, 9144, "Flip on short edge");
    int dup = pr && mm_cups_can_duplex(pr);
    mm_dlg_combo_set_sel(d, 0, 9144, !dup ? 0 : !strcmp(p->sides, "two-sided-long-edge") ? 1 : !strcmp(p->sides, "two-sided-short-edge") ? 2 : 0);
    mm_dlg_enable(d, 0, 9144, dup);
    char t[300];
    snprintf(t, sizeof t, "%s Document Properties", pr ? pr : "");
    mm_dlg_set_title(d, t);
}
int mm_printprops_event(mm_dlg *d, int res)
{
    if (res & (MM_DLGR_OK | MM_DLGR_CANCEL)) return 0;
    if (!(res & MM_DLGR_COMMAND)) return 0;
    int pg, id;
    mm_dlg_last_command(d, &pg, &id);
    if (id == 9142 || id == 9143) { mm_dlg_set_check(d, 0, 9142, id == 9142); mm_dlg_set_check(d, 0, 9143, id == 9143); return 1; }
    return 0;
}
void mm_printprops_ok(mm_printdlg *p, mm_dlg *d)
{
    int m = mm_dlg_combo_sel(d, 0, 9141);
    if (g_nmedia && m >= 0 && m < g_nmedia) {
        snprintf(p->media, sizeof p->media, "%s", g_media[m].media);
        p->paper_w = g_media[m].w / 2540.0; p->paper_h = g_media[m].h / 2540.0;
    }
    p->landscape = mm_dlg_check(d, 0, 9143);
    int sd = mm_dlg_is_enabled(d, 0, 9144) ? mm_dlg_combo_sel(d, 0, 9144) : 0;
    snprintf(p->sides, sizeof p->sides, "%s", sd == 1 ? "two-sided-long-edge" : sd == 2 ? "two-sided-short-edge" : "");
    p->props_for = mm_dlg_combo_sel(p->d, 0, 1139);
}
const char *mm_printdlg_printer(mm_printdlg *p)
{
    int s = mm_dlg_combo_sel(p->d, 0, 1139);
    return s >= 0 && s < p->nprinters ? p->printers[s] : NULL;
}
int mm_printdlg_copies(mm_printdlg *p) { int n = atoi(mm_dlg_text(p->d, 0, 1154)); return n < 1 ? 1 : n > 999 ? 999 : n; }
int mm_printdlg_to_file(mm_printdlg *p) { return mm_dlg_check(p->d, 0, 1040); }
int mm_printdlg_playlists(mm_printdlg *p, const char ***names) { *names = (const char **)p->pls; return p->npls; }
typedef struct { const char *label; int id; int set; } item;
static const item items[] = {
    { "Album", 0x1fc, 0 }, { "Artist", 0x1cc, 0 }, { "Genre", 0x22c, 0 }, { "Mood", 0x34, 0 }, { "Preference", 0x6c, 0 },
    { "Song Name", 0x1b4, 0 }, { "Tempo", 0x18, 0 }, { "Recording Year", 0x208, 0 },
    { "Album/Artist Summary", 2, 2 }, { "Artist/Album Summary", 1, 2 }, { "< Empty >", 0, 3 },
    { "Bitrate", 0x5a4, 1 }, { "Situation", 0x50, 1 }, { "File Name", 0x5bc, 1 }, { "Time", 0x58c, 1 }, { "Track #", 0x238, 1 } };
#define NITEMS ((int)(sizeof items / sizeof *items))
static int combo_items(int empty, int ext, const item **out)
{
    int n = 0;
    for (int i = 0; i < NITEMS; i++) {
        int s = items[i].set;
        if ((s == 2 && ext) || (s == 3 && !empty) || (s == 1 && !ext)) continue;
        out[n++] = &items[i];
    }
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (strcmp(out[j]->label, out[i]->label) < 0) { const item *x = out[i]; out[i] = out[j]; out[j] = x; }
    return n;
}
static const int combo_ids[6] = { 4010, 4011, 4012, 4013, 4014, 4017 };
static void combo_flags(int k, int *empty, int *ext) { *empty = k >= 1 && k <= 4; *ext = k >= 1; }
static void fill(mm_dlg *d, int k, int value)
{
    const item *it[NITEMS];
    int empty, ext; combo_flags(k, &empty, &ext);
    int n = combo_items(empty, ext, it);
    mm_dlg_combo_clear(d, 0, combo_ids[k]);
    int sel = -1;
    for (int i = 0; i < n; i++) { mm_dlg_combo_add(d, 0, combo_ids[k], it[i]->label); if (it[i]->id == value) sel = i; }
    mm_dlg_combo_set_sel(d, 0, combo_ids[k], sel);
}
static int value(mm_dlg *d, int k)
{
    const item *it[NITEMS];
    int empty, ext; combo_flags(k, &empty, &ext);
    int n = combo_items(empty, ext, it), s = mm_dlg_combo_sel(d, 0, combo_ids[k]);
    return s >= 0 && s < n ? it[s]->id : 0;
}
static void summary_state(mm_dlg *d)
{
    int v = value(d, 0), on = !(v == 1 || v == 2);
    for (int k = 1; k < 6; k++) mm_dlg_enable(d, 0, combo_ids[k], on);
}
void mm_printopts_init(mm_dlg *d)
{
    int cols[5], sortby, grid, pnum;
    lib_options(cols, &sortby, &grid, &pnum);
    for (int k = 0; k < 5; k++) fill(d, k, cols[k]);
    fill(d, 5, sortby);
    mm_dlg_set_check(d, 0, 4021, grid);
    mm_dlg_set_check(d, 0, 4022, pnum);
    summary_state(d);
}
int mm_printopts_event(mm_dlg *d, int res)
{
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return 0;
    int pg, id;
    mm_dlg_last_command(d, &pg, &id);
    if (id == 4010) { summary_state(d); return 1; }
    if (id == 1464 && (res & MM_DLGR_COMMAND)) {
        for (int k = 0; k < 5; k++) fill(d, k, g_cols_default[k]);
        fill(d, 5, 0x1b4);
        mm_dlg_set_check(d, 0, 4021, 1);
        mm_dlg_set_check(d, 0, 4022, 1);
        summary_state(d);
        return 1;
    }
    return 0;
}
void mm_printopts_ok(mm_dlg *d)
{
    int c[5];
    for (int k = 0; k < 5; k++) c[k] = value(d, k);
    for (int i = 1; i < 5; i++) {
        if (c[i]) continue;
        int j = i + 1;
        while (j < 5 && !c[j]) j++;
        if (j < 5) { c[i] = c[j]; c[j] = 0; }
    }
    char b[96];
    snprintf(b, sizeof b, "%d;%d;%d;%d;%d;", c[0], c[1], c[2], c[3], c[4]);
    mm_settings_set_str("MusicLibraryUI", "Print Column list", b);
    mm_settings_set_int("MusicLibraryUI", "Sort By", value(d, 5));
    mm_settings_set_int("MusicLibraryUI", "Print Gridlines", mm_dlg_check(d, 0, 4021));
    mm_settings_set_int("MusicLibraryUI", "Print Page Numbers", mm_dlg_check(d, 0, 4022));
    mm_settings_save();
}
void mm_printpl_init(mm_printdlg *p, mm_dlg *d, const char *const *names, int n)
{
    mm_dlg_list_clear(d, 0, 1373);
    mm_dlg_list_add(d, 0, 1373, "Current Playlist");
    for (int i = 0; i < n; i++) mm_dlg_list_add(d, 0, 1373, names[i]);
    for (int i = 0; i < mm_dlg_list_count(d, 0, 1373); i++)
        for (int k = 0; k < p->npls; k++) if (!strcmp(mm_dlg_list_text(d, 0, 1373, i), p->pls[k])) mm_dlg_list_set_selected(d, 0, 1373, i, 1);
}
int mm_printpl_event(mm_dlg *d, int res)
{
    if (!(res & MM_DLGR_COMMAND)) return 0;
    int pg, id;
    mm_dlg_last_command(d, &pg, &id);
    if (id == 4 || id == 3) { mm_dlg_list_select_all(d, 0, 1373, id == 4); return 1; }
    return 0;
}
void mm_printpl_ok(mm_printdlg *p, mm_dlg *d)
{
    for (int i = 0; i < p->npls; i++) free(p->pls[i]);
    p->npls = 0;
    int n = mm_dlg_list_count(d, 0, 1373);
    p->pls = realloc(p->pls, (size_t)(n + 1) * sizeof *p->pls);
    for (int i = 0; i < n; i++) if (mm_dlg_list_selected(d, 0, 1373, i)) p->pls[p->npls++] = strdup(mm_dlg_list_text(d, 0, 1373, i));
}
