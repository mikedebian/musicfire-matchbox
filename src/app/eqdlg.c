#define _GNU_SOURCE
#include "eqdlg.h"
#include "settings.h"
#include "../gfx/bmp.h"
#include "../gfx/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#define TPL 512
enum { ID_ENABLE = 1010, ID_AUTOLIMIT = 1011, ID_RESET = 1014, ID_SETS = 1017, ID_SAVE = 1018,
       ID_RESTORE = 1019, ID_DELETE = 1020, ID_VALUE = 1021 };
#define NBUILTIN 7
#define MAXSETS 128
static const int slx[11] = { 28, 112, 148, 184, 220, 256, 292, 328, 364, 400, 436 };
static const char *const bi_name[NBUILTIN] = { "Custom", "Blues", "Classical", "Dance", "Pop", "Rock", "Soft Rock" };
static const int bi_vals[NBUILTIN][10] = {
    { 50, 50, 50, 50, 50, 50, 50, 50, 50, 50 }, { 53, 48, 43, 38, 45, 55, 63, 63, 63, 60 },
    { 50, 50, 50, 50, 50, 50, 35, 35, 35, 28 }, { 73, 63, 53, 50, 50, 38, 30, 33, 50, 50 },
    { 43, 53, 58, 63, 63, 45, 40, 43, 48, 48 }, { 68, 55, 43, 33, 38, 50, 70, 73, 73, 70 },
    { 53, 53, 53, 48, 38, 38, 40, 48, 55, 68 } };
typedef struct { int idx; char name[64]; int v[10]; } eqset;
struct mm_eqdlg {
    mm_dlg *d;
    mm_eqdlg_apply apply; void *user;
    int on, autolimit;
    int v[11];
    int level;
    int drag;
    eqset sets[MAXSETS]; int nsets, next_idx;
    int sel;
    char text_before[64];
    mm_canvas knob[3];
};
mm_dlg *mm_eqdlg_dialog(mm_eqdlg *q) { return q->d; }
static void apply(mm_eqdlg *q) { if (q->apply) q->apply(q->user, q->on, q->v); }
int mm_eqdlg_set_value(mm_eqdlg *q, int i, int val)
{
    if (i < 0 || i > 10) return 0;
    if (val > 100) val = 100;
    if (val < 0) val = 0;
    if (q->v[i] == val) return 0;
    q->v[i] = val;
    apply(q);
    return 1;
}
static void parse_vals(const char *s, int v[10])
{
    int n = 0;
    while (*s && n < 10) {
        if (!isdigit((unsigned char)*s)) { s++; continue; }
        v[n++] = atoi(s);
        while (isdigit((unsigned char)*s)) s++;
    }
    while (n < 10) v[n++] = 50;
}
static void fmt_vals(const int v[10], char *out, size_t n)
{
    size_t o = 0;
    for (int i = 0; i < 10 && o < n; i++) o += (size_t)snprintf(out + o, n - o, i ? ",%d" : "%d", v[i]);
}
static eqset *find_idx(mm_eqdlg *q, int idx) { for (int i = 0; i < q->nsets; i++) if (q->sets[i].idx == idx) return &q->sets[i]; return NULL; }
static int pos_of(mm_eqdlg *q, const eqset *s) { return (int)(s - q->sets); }
static void trim(char *s)
{
    char *b = s; while (*b == ' ' || *b == '\t') b++;
    memmove(s, b, strlen(b) + 1);
    size_t n = strlen(s); while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}
static void fill_combo(mm_eqdlg *q)
{
    mm_dlg_combo_clear(q->d, 0, ID_SETS);
    for (int i = 0; i < q->nsets; i++) mm_dlg_combo_add(q->d, 0, ID_SETS, q->sets[i].name);
}
static void delete_label(mm_eqdlg *q)
{
    char t[64]; snprintf(t, sizeof t, "%s", mm_dlg_text(q->d, 0, ID_SETS) ? mm_dlg_text(q->d, 0, ID_SETS) : "");
    trim(t);
    if (!*t) return;
    int bi = 0;
    for (int i = 0; i < q->nsets; i++) if (!strcasecmp(t, q->sets[i].name)) { bi = q->sets[i].idx < NBUILTIN; break; }
    mm_dlg_set_text(q->d, 0, ID_DELETE, bi ? "Default" : "Delete");
}
static void store_current(mm_eqdlg *q, const char *text)
{
    char t[64]; snprintf(t, sizeof t, "%s", text ? text : "");
    trim(t);
    if (!*t) return;
    eqset *s = NULL;
    for (int i = 0; i < q->nsets; i++) if (!strcasecmp(t, q->sets[i].name)) { s = &q->sets[i]; break; }
    int created = 0;
    if (!s) {
        if (q->nsets >= MAXSETS) return;
        s = &q->sets[q->nsets++];
        s->idx = q->next_idx++;
        snprintf(s->name, sizeof s->name, "%s", t);
        created = 1;
    }
    memcpy(s->v, q->v + 1, sizeof s->v);
    if (created) {
        mm_dlg_combo_add(q->d, 0, ID_SETS, s->name);
        mm_dlg_combo_set_sel(q->d, 0, ID_SETS, pos_of(q, s));
        q->sel = s->idx;
    }
}
static void select_set(mm_eqdlg *q, int pos)
{
    if (pos < 0 || pos >= q->nsets) return;
    eqset *s = &q->sets[pos];
    if (q->sel >= 0 && q->sel != s->idx) store_current(q, q->text_before);
    s = &q->sets[pos];
    q->sel = s->idx;
    mm_dlg_combo_set_sel(q->d, 0, ID_SETS, pos);
    mm_dlg_set_text(q->d, 0, ID_SETS, s->name);
    int changed = 0;
    for (int i = 0; i < 10; i++) if (q->v[i + 1] != s->v[i]) { q->v[i + 1] = s->v[i]; changed = 1; }
    if (changed) apply(q);
    delete_label(q);
    mm_settings_set_int("Equalizer", "SelectedSetting", q->sel);
}
static void load_sets(mm_eqdlg *q)
{
    q->nsets = 0; q->next_idx = 0;
    int total = mm_settings_get_int("Equalizer", "Total", 0);
    for (int i = 0; (i < total || q->next_idx < NBUILTIN) && q->nsets < MAXSETS; i++) {
        eqset *s = &q->sets[q->nsets++];
        s->idx = q->next_idx++;
        char k[32];
        if (s->idx < NBUILTIN) snprintf(s->name, sizeof s->name, "%s", bi_name[s->idx]);
        else {
            snprintf(k, sizeof k, "SETNAME%03d", i);
            const char *n = mm_settings_get_str("Equalizer", k);
            snprintf(s->name, sizeof s->name, "%s", n ? n : "");
        }
        snprintf(k, sizeof k, "SETVALUES%03d", i);
        const char *vs = mm_settings_get_str("Equalizer", k);
        if ((!vs || !*vs) && s->idx < NBUILTIN) memcpy(s->v, bi_vals[s->idx], sizeof s->v);
        else parse_vals(vs ? vs : "", s->v);
    }
    fill_combo(q);
    int pos = 0;
    eqset *s = find_idx(q, q->sel);
    if (s) pos = pos_of(q, s);
    q->sel = -1;
    snprintf(q->text_before, sizeof q->text_before, "%s", q->sets[pos].name);
    select_set(q, pos);
}
static void save_sets(mm_eqdlg *q)
{
    store_current(q, mm_dlg_text(q->d, 0, ID_SETS));
    char k[32], vs[128];
    for (int i = 0; i < q->nsets; i++) {
        snprintf(k, sizeof k, "SETNAME%03d", i);
        mm_settings_set_str("Equalizer", k, q->sets[i].name);
        snprintf(k, sizeof k, "SETVALUES%03d", i);
        fmt_vals(q->sets[i].v, vs, sizeof vs);
        mm_settings_set_str("Equalizer", k, vs);
    }
    mm_settings_set_int("Equalizer", "Total", q->nsets);
    mm_settings_set_int("Equalizer", "SelectedSetting", q->sel);
    mm_settings_save();
}
static void limiter_zero(mm_eqdlg *q) { if (q->v[0] != 50) { q->v[0] = 50; apply(q); } }
static void delete_set(mm_eqdlg *q)
{
    store_current(q, mm_dlg_text(q->d, 0, ID_SETS));
    int pos = mm_dlg_combo_sel(q->d, 0, ID_SETS);
    if (pos < 0 || pos >= q->nsets) return;
    eqset *s = &q->sets[pos];
    if (s->idx < NBUILTIN) {
        memcpy(s->v, bi_vals[s->idx], sizeof s->v);
        q->sel = -1;
        limiter_zero(q);
    } else {
        memmove(&q->sets[pos], &q->sets[pos + 1], sizeof(eqset) * (size_t)(q->nsets - pos - 1));
        q->nsets--;
        fill_combo(q);
        q->sel = -1;
        if (pos >= q->nsets) pos = q->nsets - 1;
    }
    snprintf(q->text_before, sizeof q->text_before, "%s", q->sets[pos].name);
    select_set(q, pos);
}
static void load_knob(mm_canvas *c, const char *data, int id)
{
    char p[1100];
    snprintf(p, sizeof p, "%s/Resources/mmjb_%d.bmp", data ? data : "data", id);
    if (mm_bmp_load(p, c) != 0) memset(c, 0, sizeof *c);
}
mm_eqdlg *mm_eqdlg_new(const char *data_dir, mm_eqdlg_apply fn, void *user)
{
    mm_eqdlg *q = calloc(1, sizeof *q);
    if (!q) return NULL;
    q->d = mm_dlg_new(TPL);
    if (!q->d) { free(q); return NULL; }
    q->apply = fn; q->user = user;
    for (int i = 0; i < 11; i++) q->v[i] = 50;
    q->level = 50; q->drag = -1;
    load_knob(&q->knob[0], data_dir, 1023); load_knob(&q->knob[1], data_dir, 1024); load_knob(&q->knob[2], data_dir, 1025);
    mm_dlg_set_visible(q->d, 0, ID_VALUE, 0);
    q->on = mm_settings_get_int("Equalizer", "Enable", 0) != 0;
    q->autolimit = mm_settings_get_int("Equalizer", "AutoLimit", 1) != 0;
    mm_dlg_set_check(q->d, 0, ID_ENABLE, q->on);
    mm_dlg_set_check(q->d, 0, ID_AUTOLIMIT, q->autolimit);
    q->sel = mm_settings_get_int("Equalizer", "SelectedSetting", -1);
    load_sets(q);
    apply(q);
    return q;
}
void mm_eqdlg_free(mm_eqdlg *q)
{
    if (!q) return;
    mm_settings_set_int("Equalizer", "Enable", q->on);
    mm_settings_set_int("Equalizer", "AutoLimit", q->autolimit);
    mm_settings_set_int("Equalizer", "SelectedSetting", q->sel);
    for (int i = 0; i < 3; i++) mm_canvas_free(&q->knob[i]);
    mm_dlg_free(q->d);
    free(q);
}
void mm_eqdlg_render(mm_eqdlg *q, mm_canvas *c)
{
    mm_dlg_render(q->d, c);
    for (int i = 0; i < 11; i++) {
        int x = slx[i], v = q->v[i];
        if (i == 0) {
            mm_fill(c, (mm_rect){ x, 40, 9, 108 - q->level }, mm_rgb(255, 0, 0));
            mm_fill(c, (mm_rect){ x, 148 - q->level, 9, 7 + q->level }, mm_rgb(0, 0, 255));
        } else {
            int r = ((v + 27) * 2) & 0xff, g = (100 - ((v - 50) * (v - 50)) / 25) & 0xff, b = (-(v + 1) * 2) & 0xff;
            mm_fill(c, (mm_rect){ x, 40, 9, 115 }, mm_rgb(r, g, b));
        }
        const mm_canvas *k = i == 0 || q->on ? &q->knob[q->drag == i ? 1 : 0] : &q->knob[2];
        if (k->px) mm_blit(c, x - 3, 140 - v, k, 0, 0, k->w, k->h);
    }
    if (q->drag >= 0) {
        int v = q->v[q->drag], t = (v * 4 - 200) / 5;
        t += t < 0 ? -1 : 1;
        char s[16]; snprintf(s, sizeof s, "%s%d", v < 51 ? "" : "+", t / 2);
        int w = 27, h = 16;
        mm_rect r = { slx[q->drag] - 28, 140 - v, w, h };
        mm_fill(c, r, mm_rgb(0, 0, 0));
        mm_fill(c, (mm_rect){ r.x + 1, r.y + 1, w - 2, h - 2 }, mm_rgb(255, 255, 255));
        mm_text_draw(c, mm_font_get("MS Sans Serif,8,FW_NORMAL"), s, (mm_rect){ r.x + 3, r.y + 1, w - 4, h - 2 }, MM_ALIGN_LEFT, mm_rgb(0, 0, 0));
    }
}
static int slider_at(const mm_eqdlg *q, int x, int y, int any)
{
    if (y <= 0x27 || y >= 0x9c) return -1;
    for (int i = 0; i < 11; i++)
        if (x >= slx[i] - 3 && x <= slx[i] + 12) return i == 0 || q->on || any ? i : -1;
    return -1;
}
int mm_eqdlg_pointer(mm_eqdlg *q, int kind, int x, int y, int *cursor)
{
    if (cursor) *cursor = slider_at(q, x, y, 0) >= 0 || q->drag >= 0;
    if (q->drag >= 0) {
        if (kind == 0) { mm_eqdlg_set_value(q, q->drag, 0x93 - y); return MM_DLGR_REDRAW; }
        if (kind == 2 || kind == 3) { q->drag = -1; return MM_DLGR_REDRAW; }
        return MM_DLGR_NONE;
    }
    if (kind == 1) {
        int i = slider_at(q, x, y, 0);
        if (i >= 0) {
            q->drag = i;
            mm_eqdlg_set_value(q, i, 0x93 - y);
            return MM_DLGR_REDRAW;
        }
    }
    return mm_eqdlg_result(q, mm_dlg_pointer(q->d, kind, x, y));
}
int mm_eqdlg_key(mm_eqdlg *q, unsigned code, unsigned mods, int ch)
{
    return mm_eqdlg_result(q, mm_dlg_key(q->d, code, mods, ch));
}
int mm_eqdlg_result(mm_eqdlg *q, int res)
{
    int pg, id;
    mm_dlg_last_command(q->d, &pg, &id);
    if (res & MM_DLGR_COMMAND) {
        switch (id) {
        case ID_ENABLE:
            q->on = mm_dlg_check(q->d, 0, ID_ENABLE) != 0;
            mm_settings_set_int("Equalizer", "Enable", q->on);
            mm_settings_save();
            apply(q);
            break;
        case ID_AUTOLIMIT:
            q->autolimit = mm_dlg_check(q->d, 0, ID_AUTOLIMIT) != 0;
            mm_settings_set_int("Equalizer", "AutoLimit", q->autolimit);
            mm_settings_save();
            break;
        case ID_RESET: {
            int ch = 0;
            for (int i = 1; i < 11; i++) if (q->v[i] != 50) { q->v[i] = 50; ch = 1; }
            if (ch) apply(q);
            break;
        }
        case ID_SETS: {
            int pos = mm_dlg_combo_sel(q->d, 0, ID_SETS);
            if (pos >= 0) { select_set(q, pos); mm_settings_save(); }
            break;
        }
        case ID_SAVE: save_sets(q); break;
        case ID_RESTORE: limiter_zero(q); load_sets(q); break;
        case ID_DELETE: delete_set(q); break;
        default: break;
        }
        res |= MM_DLGR_REDRAW;
    } else if ((res & MM_DLGR_CHANGED) && id == ID_SETS) {
        delete_label(q);
    }
    const char *t = mm_dlg_text(q->d, 0, ID_SETS);
    snprintf(q->text_before, sizeof q->text_before, "%s", t ? t : "");
    return res;
}
void mm_eqdlg_limit(mm_eqdlg *q, int level)
{
    if (level == q->level) return;
    int pre = q->v[0];
    q->level = level;
    int over = pre - level;
    if (!q->autolimit || over < 1) return;
    int npre, rest;
    if (over < pre) { npre = pre - over; rest = 0; } else { rest = over - pre; npre = 0; }
    int ch = 0;
    if (pre != npre) { q->v[0] = npre; ch = 1; }
    if (rest > 0)
        for (int i = 1; i < 11; i++) { int nv = q->v[i] > rest ? q->v[i] - rest : 0; if (nv != q->v[i]) { q->v[i] = nv; ch = 1; } }
    if (ch) apply(q);
}
