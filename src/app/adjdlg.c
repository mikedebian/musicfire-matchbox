#define _GNU_SOURCE
#include "adjdlg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum {
    ID_HOURS = 1010, ID_SPIN = 1514, ID_STATUS = 1304, ID_PREVIEW = 1303,
    ID_CRIT1 = 1260, ID_CRIT2 = 1261, ID_CRIT3 = 1262,
    ID_AND2 = 1263, ID_NOT2 = 1264, ID_AND3 = 1099, ID_NOT3 = 1100
};
static const int k_list[3] = { 1171, 1194, 1181 };
static const int k_radio[3] = { 2001, 2011, 2021 };
static const int k_all[3] = { 1596, 1058, 1060 }, k_clear[3] = { 1057, 1059, 1061 };
static const int k_default_field[3] = { MM_ADJ_ALBUM, MM_ADJ_ARTIST, MM_ADJ_GENRE };
#define S_HELP "3. Click on \"Preview\" if you want to see the songs that the current selected criteria will return.\n4. Click on \"Get Tracks\" to add the tracks to be played."
static const char *const k_none[3] = {
    "None of the list entries in the first criteria were selected.  Please make a selection and try again.",
    "None of the list entries in the second criteria were selected.  Please make a selection and try again.",
    "None of the list entries in the third criteria were selected.  Please make a selection and try again." };
#define S_FOUND "Found %d songs, with a total time of %2.2f hours (%d:%.2d)."
#define S_NOSONGS "No songs were found matching the selected criteria, please try again or click Cancel to exit."
typedef struct {
    int on[3], field[3], and_not[3];
    char *sel[3];
    double hours;
} settings;
struct mm_adjdlg {
    mm_dlg *d;
    mm_adj_track *t; int n;
    char *blk;
    mm_adj_list values[MM_ADJ_NFIELDS];
    int field[3];
    unsigned seed;
    int have; settings made;
    int *res; int nres; long long total_ms;
    char summary[200];
    char msg[300];
    const char **paths;
};
static char *dupe(char **at, const char *s)
{
    size_t n = strlen(s ? s : "") + 1;
    memcpy(*at, s ? s : "", n);
    char *r = *at;
    *at += n;
    return r;
}
static void fill_list(mm_adjdlg *q, int ci, int field)
{
    q->field[ci] = field;
    mm_dlg_list_clear(q->d, 0, k_list[ci]);
    for (int i = 0; i < q->values[field].n; i++) {
        mm_dlg_list_add(q->d, 0, k_list[ci], q->values[field].s[i]);
    }
    for (int f = 0; f < MM_ADJ_NFIELDS; f++) mm_dlg_set_check(q->d, 0, k_radio[ci] + f, f == field);
}
static void enable_crit(mm_adjdlg *q, int ci, int on)
{
    for (int f = 0; f < MM_ADJ_NFIELDS; f++) mm_dlg_enable(q->d, 0, k_radio[ci] + f, on);
    mm_dlg_enable(q->d, 0, k_list[ci], on);
    mm_dlg_enable(q->d, 0, k_all[ci], on);
    mm_dlg_enable(q->d, 0, k_clear[ci], on);
    if (ci == 1) { mm_dlg_enable(q->d, 0, ID_AND2, on); mm_dlg_enable(q->d, 0, ID_NOT2, on); }
    if (ci == 2) { mm_dlg_enable(q->d, 0, ID_AND3, on); mm_dlg_enable(q->d, 0, ID_NOT3, on); }
}
static void crit_toggled(mm_adjdlg *q, int ci)
{
    int on = mm_dlg_check(q->d, 0, ci == 1 ? ID_CRIT2 : ID_CRIT3);
    enable_crit(q, ci, on);
    if (ci == 1) {
        mm_dlg_set_check(q->d, 0, ID_CRIT3, 0);
        mm_dlg_enable(q->d, 0, ID_CRIT3, on);
        crit_toggled(q, 2);
        mm_dlg_set_check(q->d, 0, ID_AND2, 1); mm_dlg_set_check(q->d, 0, ID_NOT2, 0);
    } else {
        mm_dlg_set_check(q->d, 0, ID_AND3, 1); mm_dlg_set_check(q->d, 0, ID_NOT3, 0);
    }
    fill_list(q, ci, k_default_field[ci]);
}
mm_adjdlg *mm_adjdlg_new(const mm_adj_track *t, int n, unsigned seed)
{
    mm_dlg *d = mm_dlg_new(134);
    if (!d) return NULL;
    mm_adjdlg *q = calloc(1, sizeof *q);
    if (!q) { mm_dlg_free(d); return NULL; }
    q->d = d; q->seed = seed;
    size_t sz = 0;
    for (int i = 0; i < n; i++) {
        sz += strlen(t[i].path ? t[i].path : "") + 1;
        for (int f = 0; f < MM_ADJ_NFIELDS; f++) sz += strlen(t[i].v[f] ? t[i].v[f] : "") + 1;
    }
    q->t = calloc((size_t)n + 1, sizeof *q->t);
    q->blk = malloc(sz + 1);
    q->res = calloc((size_t)n + 1, sizeof *q->res);
    q->paths = calloc((size_t)n + 1, sizeof *q->paths);
    if (!q->t || !q->blk || !q->res || !q->paths) { mm_adjdlg_free(q); return NULL; }
    char *at = q->blk;
    for (int i = 0; i < n; i++) {
        q->t[i].path = dupe(&at, t[i].path);
        for (int f = 0; f < MM_ADJ_NFIELDS; f++) q->t[i].v[f] = dupe(&at, t[i].v[f]);
        q->t[i].ms = t[i].ms;
    }
    q->n = n;
    for (int f = 0; f < MM_ADJ_NFIELDS; f++) mm_adj_values(q->t, n, f, &q->values[f]);
    mm_dlg_set_text(d, 0, ID_HOURS, "1");
    mm_dlg_set_spin_range(d, 0, ID_SPIN, 1, 500);
    static const char *const cols[2] = { "", "" };
    static const int widths[2] = { 20, 120 };
    for (int ci = 0; ci < 3; ci++) {
        mm_dlg_set_visible(d, 0, k_list[ci], 1);
        mm_dlg_list_set_columns(d, 0, k_list[ci], cols, widths, 2, 1);
        mm_dlg_list_set_grid(d, 0, k_list[ci], 1);
    }
    mm_dlg_set_text(d, 0, ID_STATUS, S_HELP);
    mm_dlg_set_check(d, 0, ID_CRIT1, 1);
    mm_dlg_enable(d, 0, ID_CRIT1, 0);
    mm_dlg_set_check(d, 0, ID_CRIT2, 0);
    crit_toggled(q, 1);
    fill_list(q, 0, MM_ADJ_ALBUM);
    return q;
}
static void settings_free(settings *s) { for (int i = 0; i < 3; i++) { free(s->sel[i]); s->sel[i] = NULL; } }
void mm_adjdlg_free(mm_adjdlg *q)
{
    if (!q) return;
    for (int f = 0; f < MM_ADJ_NFIELDS; f++) mm_adj_list_free(&q->values[f]);
    settings_free(&q->made);
    mm_dlg_free(q->d);
    free(q->t); free(q->blk); free(q->res); free(q->paths);
    free(q);
}
mm_dlg *mm_adjdlg_dialog(mm_adjdlg *q) { return q ? q->d : NULL; }
const char *mm_adjdlg_message(const mm_adjdlg *q) { return q->msg; }
const char *mm_adjdlg_summary(const mm_adjdlg *q) { return q->summary; }
int mm_adjdlg_result(const mm_adjdlg *q, const char *const **paths)
{
    for (int i = 0; i < q->nres; i++) q->paths[i] = q->t[q->res[i]].path;
    *paths = q->paths;
    return q->nres;
}
static int read_settings(mm_adjdlg *q, settings *s)
{
    memset(s, 0, sizeof *s);
    const char *h = mm_dlg_text(q->d, 0, ID_HOURS);
    char *e;
    double v = strtod(h, &e);
    while (*e == ' ' || *e == '\t') e++;
    if (e == h || *e) { snprintf(q->msg, sizeof q->msg, "Please enter a number."); return -1; }
    if (v < 0 || v > 500) { snprintf(q->msg, sizeof q->msg, "Please enter a number between 0 and 500."); return -1; }
    s->hours = v;
    s->on[0] = 1;
    s->on[1] = mm_dlg_check(q->d, 0, ID_CRIT2);
    s->on[2] = s->on[1] && mm_dlg_check(q->d, 0, ID_CRIT3);
    s->and_not[1] = mm_dlg_check(q->d, 0, ID_NOT2);
    s->and_not[2] = mm_dlg_check(q->d, 0, ID_NOT3);
    for (int ci = 0; ci < 3; ci++) {
        s->field[ci] = q->field[ci];
        size_t len = 1;
        int n = mm_dlg_list_count(q->d, 0, k_list[ci]);
        const mm_adj_list *l = &q->values[q->field[ci]];
        for (int i = 0; i < n && i < l->n; i++) if (mm_dlg_list_checked(q->d, 0, k_list[ci], i)) len += strlen(l->s[i]) + 1;
        s->sel[ci] = calloc(1, len);
        if (!s->sel[ci]) continue;
        for (int i = 0; i < n && i < l->n; i++)
            if (mm_dlg_list_checked(q->d, 0, k_list[ci], i)) { strcat(s->sel[ci], l->s[i]); strcat(s->sel[ci], "\n"); }
    }
    return 0;
}
static int same_settings(const settings *a, const settings *b)
{
    if (a->hours != b->hours) return 0;
    for (int ci = 0; ci < 3; ci++) {
        if (a->on[ci] != b->on[ci]) return 0;
        if (!a->on[ci]) continue;
        if (a->field[ci] != b->field[ci] || (ci && a->and_not[ci] != b->and_not[ci])) return 0;
        if (strcmp(a->sel[ci] ? a->sel[ci] : "", b->sel[ci] ? b->sel[ci] : "")) return 0;
    }
    return 1;
}
static int query(mm_adjdlg *q)
{
    settings s;
    if (read_settings(q, &s)) return -2;
    for (int ci = 0; ci < 3; ci++)
        if (s.on[ci] && (!s.sel[ci] || !s.sel[ci][0])) {
            snprintf(q->msg, sizeof q->msg, "%s", k_none[ci]);
            settings_free(&s);
            return -1;
        }
    if (q->have && same_settings(&s, &q->made)) { settings_free(&s); return q->nres; }
    const char **vals[3] = { NULL, NULL, NULL }; int nv[3] = { 0, 0, 0 };
    char *cp[3] = { NULL, NULL, NULL };
    mm_adj_crit c[3];
    memset(c, 0, sizeof c);
    for (int ci = 0; ci < 3; ci++) {
        if (s.sel[ci]) cp[ci] = strdup(s.sel[ci]);
        size_t lines = 1;
        for (const char *p = cp[ci]; p && *p; p++) lines += *p == '\n';
        vals[ci] = calloc(lines, sizeof *vals[ci]);
        for (char *p = cp[ci], *nl; vals[ci] && p && *p; p = nl + 1) {
            nl = strchr(p, '\n');
            if (!nl) break;
            *nl = 0;
            vals[ci][nv[ci]++] = p;
        }
        c[ci].on = s.on[ci]; c[ci].field = s.field[ci]; c[ci].and_not = s.and_not[ci];
        c[ci].sel = vals[ci]; c[ci].nsel = nv[ci];
    }
    q->nres = mm_adj_query(q->t, q->n, c, s.hours, &q->seed, q->res, &q->total_ms);
    for (int ci = 0; ci < 3; ci++) { free(cp[ci]); free(vals[ci]); }
    int mins = (int)(q->total_ms / 60000);
    snprintf(q->summary, sizeof q->summary, S_FOUND, q->nres, q->total_ms / 3600000.0, mins / 60, mins % 60);
    settings_free(&q->made);
    q->made = s;
    q->have = 1;
    return q->nres;
}
static void preview(mm_adjdlg *q)
{
    int n = query(q);
    if (n == -2) return;
    size_t len = 400;
    for (int i = 0; n > 0 && i < n; i++) len += strlen(q->t[q->res[i]].path) + 1;
    char *b = malloc(len);
    if (!b) return;
    if (n < 0) snprintf(b, len, "%s\n\n", q->msg);
    else {
        snprintf(b, len, "%s\n\n", q->summary);
        for (int i = 0; i < n; i++) { strcat(b, q->t[q->res[i]].path); strcat(b, "\n"); }
    }
    mm_dlg_set_text(q->d, 0, ID_STATUS, b);
    free(b);
}
int mm_adjdlg_event(mm_adjdlg *q, int res)
{
    if (!q) return 0;
    q->msg[0] = 0;
    if (res & MM_DLGR_CANCEL) return MM_ADJ_CANCEL;
    if (res & MM_DLGR_OK) {
        int n = query(q);
        if (n == -2) return MM_ADJ_MESSAGE | MM_ADJ_REDRAW;
        if (n <= 0) { snprintf(q->msg, sizeof q->msg, S_NOSONGS); return MM_ADJ_MESSAGE | MM_ADJ_REDRAW; }
        return MM_ADJ_DONE;
    }
    if (!(res & MM_DLGR_COMMAND)) return res & MM_DLGR_REDRAW ? MM_ADJ_REDRAW : 0;
    int pg, id;
    mm_dlg_last_command(q->d, &pg, &id);
    if (id == ID_PREVIEW) {
        preview(q);
        return MM_ADJ_REDRAW | (q->msg[0] && strncmp(q->msg, "None of", 7) ? MM_ADJ_MESSAGE : 0);
    }
    if (id == ID_CRIT2) { crit_toggled(q, 1); return MM_ADJ_REDRAW; }
    if (id == ID_CRIT3) { crit_toggled(q, 2); return MM_ADJ_REDRAW; }
    for (int ci = 0; ci < 3; ci++) {
        if (id >= k_radio[ci] && id < k_radio[ci] + MM_ADJ_NFIELDS) { fill_list(q, ci, id - k_radio[ci]); return MM_ADJ_REDRAW; }
        if (id == k_all[ci] || id == k_clear[ci]) {
            int n = mm_dlg_list_count(q->d, 0, k_list[ci]);
            for (int i = 0; i < n; i++) mm_dlg_list_set_checked(q->d, 0, k_list[ci], i, id == k_all[ci]);
            return MM_ADJ_REDRAW;
        }
    }
    return MM_ADJ_REDRAW;
}
