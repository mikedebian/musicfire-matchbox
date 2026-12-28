#define _GNU_SOURCE
#include "dspui.h"
#include "dsp.h"
#include "../audio/lv2host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <strings.h>
#define ROWS MM_DSPUI_ROWS
#define ROW0 34
#define ROWH 16
#define STEPS 1000
struct mm_dspui {
    mm_dlg *d;
    char uri[512];
    const mm_lv2_entry *e;
    int gen;
    int page, npages;
    int edit_row;
    float *live; int nlive;
    int trig_port, trig_left;
    int state_on;
    void *held;
    double changed_at;
};
#include <time.h>
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static const mm_lv2_control *ctl_at(const mm_dspui *u, int r)
{
    int i = u->page * ROWS + r;
    return u->e && r >= 0 && r < ROWS && i < u->e->nctl ? &u->e->ctl[i] : NULL;
}
const char *mm_dspui_uri(const mm_dspui *u) { return u->uri; }
mm_dlg *mm_dspui_dialog(mm_dspui *u) { return u->d; }
static void build_template(void)
{
    static int done;
    if (done) return;
    done = 1;
    size_t cap = 16384, n = 0;
    char *t = malloc(cap);
    int yb = ROW0 + ROWS * ROWH + 6;
#define ADD(...) n += (size_t)snprintf(t + n, cap - n, __VA_ARGS__)
    ADD("dialog %d 0 0 380 %d 80c800c0 8 \"MS Sans Serif\" \"Sound Enhancement\"\n", MM_DSPUI_TPL, yb + 21);
    ADD("ctl \"Static\" 9305 7 7 366 8 50020000 \"\"\n");
    ADD("ctl \"Static\" %d 7 19 240 8 50020000 \"\"\n", MM_DSPUI_STATE);
    ADD("ctl \"Static\" 9306 254 19 28 8 50020000 \"Controls:\"\n");
    ADD("ctl \"ComboBox\" %d 284 17 89 160 50210003 \"\"\n", MM_DSPUI_PAGE);
    for (int r = 0; r < ROWS; r++) {
        int y = ROW0 + r * ROWH;
        ADD("ctl \"Static\" %d 7 %d 152 8 50020000 \"\"\n", MM_DSPUI_LABEL(r), y + 3);
        ADD("ctl \"Button\" %d 164 %d 150 10 50010003 \"\"\n", MM_DSPUI_CHECK(r), y + 2);
        ADD("ctl \"msctls_trackbar32\" %d 161 %d 120 14 50030014 \"\"\n", MM_DSPUI_TRACK(r), y);
        ADD("ctl \"Edit\" %d 284 %d 52 12 50810080 \"\"\n", MM_DSPUI_EDIT(r), y + 1);
        ADD("ctl \"Static\" %d 339 %d 36 8 50020000 \"\"\n", MM_DSPUI_UNIT(r), y + 3);
        ADD("ctl \"ComboBox\" %d 164 %d 172 160 50210003 \"\"\n", MM_DSPUI_COMBO(r), y);
        ADD("ctl \"Static\" %d 164 %d 209 8 50020000 \"\"\n", MM_DSPUI_VALUE(r), y + 3);
        ADD("ctl \"Button\" %d 164 %d 60 14 50010000 \"Trigger\"\n", MM_DSPUI_BUTTON(r), y);
    }
    ADD("ctl \"Button\" %d 7 %d 60 14 50010000 \"&Defaults\"\n", MM_DSPUI_DEFAULTS, yb);
    ADD("ctl \"Button\" 2 313 %d 60 14 50010000 \"Close\"\n", yb);
#undef ADD
    mm_dlg_tpl_replace(MM_DSPUI_TPL, t);
    free(t);
}
static void number_text(const mm_lv2_control *c, float v, char *out, size_t n)
{
    mm_lv2_control bare = *c;
    bare.unit[0] = 0; bare.render[0] = 0; bare.npoints = 0;
    mm_lv2_format(&bare, v, out, n);
}
static int steps_of(const mm_lv2_control *c)
{
    if (c->integer && c->max - c->min >= 1 && c->max - c->min <= STEPS) return (int)lrintf(c->max - c->min);
    return STEPS;
}
static float shown_value(const mm_dspui *u, const mm_lv2_control *c)
{
    if (c->output) return u->live && c->index < u->nlive ? u->live[c->index] : c->def;
    return mm_dsp_value(c->index);
}
static void fill_row(mm_dspui *u, int r)
{
    mm_dlg *d = u->d;
    const mm_lv2_control *c = ctl_at(u, r);
    int ids[] = { MM_DSPUI_LABEL(r), MM_DSPUI_CHECK(r), MM_DSPUI_TRACK(r), MM_DSPUI_EDIT(r), MM_DSPUI_UNIT(r),
                  MM_DSPUI_COMBO(r), MM_DSPUI_VALUE(r), MM_DSPUI_BUTTON(r) };
    for (size_t i = 0; i < sizeof ids / sizeof *ids; i++) mm_dlg_set_visible(d, 0, ids[i], 0);
    if (!c) return;
    float v = shown_value(u, c);
    char t[160];
    mm_dlg_set_visible(d, 0, MM_DSPUI_LABEL(r), 1);
    snprintf(t, sizeof t, "%s:", c->name);
    mm_dlg_set_text(d, 0, MM_DSPUI_LABEL(r), t);
    if (c->output) {
        mm_lv2_format(c, v, t, sizeof t);
        mm_dlg_set_text(d, 0, MM_DSPUI_VALUE(r), t);
        mm_dlg_set_visible(d, 0, MM_DSPUI_VALUE(r), 1);
        return;
    }
    switch (c->kind) {
    case MM_LV2_TOGGLE:
        mm_dlg_set_visible(d, 0, MM_DSPUI_CHECK(r), 1);
        mm_dlg_set_check(d, 0, MM_DSPUI_CHECK(r), v > (c->min + c->max) / 2);
        break;
    case MM_LV2_TRIGGER:
        mm_dlg_set_visible(d, 0, MM_DSPUI_BUTTON(r), 1);
        break;
    case MM_LV2_ENUM: {
        mm_dlg_set_visible(d, 0, MM_DSPUI_COMBO(r), 1);
        mm_dlg_combo_clear(d, 0, MM_DSPUI_COMBO(r));
        int sel = 0; float best = INFINITY;
        for (int i = 0; i < c->npoints; i++) {
            mm_dlg_combo_add(d, 0, MM_DSPUI_COMBO(r), c->points[i].label);
            float dv = fabsf(c->points[i].value - v);
            if (dv < best) { best = dv; sel = i; }
        }
        mm_dlg_combo_set_sel(d, 0, MM_DSPUI_COMBO(r), sel);
        break;
    }
    default: {
        mm_dlg_set_visible(d, 0, MM_DSPUI_TRACK(r), 1);
        mm_dlg_set_visible(d, 0, MM_DSPUI_EDIT(r), 1);
        mm_dlg_set_visible(d, 0, MM_DSPUI_UNIT(r), 1);
        int st = steps_of(c);
        mm_dlg_set_track(d, 0, MM_DSPUI_TRACK(r), mm_lv2_to_pos(c, v, st), 0, st);
        if (u->edit_row != r) { number_text(c, v, t, sizeof t); mm_dlg_set_text(d, 0, MM_DSPUI_EDIT(r), t); }
        mm_dlg_set_text(d, 0, MM_DSPUI_UNIT(r), c->unit);
        mm_dlg_enable(d, 0, MM_DSPUI_TRACK(r), c->max > c->min);
        break;
    }
    }
}
static void fill_state(mm_dspui *u)
{
    u->state_on = mm_dsp_enabled();
    mm_dlg_set_text(u->d, 0, MM_DSPUI_STATE, u->state_on ? "Effect on" : "Effect off: choose Enable to hear it");
}
static void fill_page(mm_dspui *u)
{
    u->edit_row = -1;
    for (int r = 0; r < ROWS; r++) fill_row(u, r);
}
mm_dspui *mm_dspui_open(void)
{
    const mm_lv2_entry *e = mm_dsp_entry();
    if (!e || !mm_dsp_current()) return NULL;
    build_template();
    mm_dspui *u = calloc(1, sizeof *u);
    if (!u) return NULL;
    u->d = mm_dlg_new(MM_DSPUI_TPL);
    if (!u->d) { free(u); return NULL; }
    snprintf(u->uri, sizeof u->uri, "%s", mm_dsp_current());
    u->e = e; u->gen = mm_lv2_gen();
    u->held = mm_lv2_hold();
    u->trig_port = -1;
    u->npages = e->nctl ? (e->nctl + ROWS - 1) / ROWS : 1;
    mm_dlg_set_title(u->d, e->name);
    char t[400];
    if (e->author[0]) snprintf(t, sizeof t, "%s (%s)", e->name, e->author);
    else snprintf(t, sizeof t, "%s", e->name);
    if (!e->nctl) snprintf(t + strlen(t), sizeof t - strlen(t), ": this effect has no settings");
    mm_dlg_set_text(u->d, 0, 9305, t);
    int multi = u->npages > 1;
    mm_dlg_set_visible(u->d, 0, 9306, multi);
    mm_dlg_set_visible(u->d, 0, MM_DSPUI_PAGE, multi);
    for (int p = 0; p < u->npages; p++) {
        int a = p * ROWS, b = a + ROWS < e->nctl ? a + ROWS : e->nctl;
        if (b > a + 1) snprintf(t, sizeof t, "%d-%d: %s", a + 1, b, e->ctl[a].name);
        else snprintf(t, sizeof t, "%d: %s", b, e->ctl[a].name);
        mm_dlg_combo_add(u->d, 0, MM_DSPUI_PAGE, t);
    }
    mm_dlg_combo_set_sel(u->d, 0, MM_DSPUI_PAGE, 0);
    u->nlive = 0;
    for (int i = 0; i < e->nctl; i++) if (e->ctl[i].index + 1 > u->nlive) u->nlive = e->ctl[i].index + 1;
    u->live = calloc((size_t)(u->nlive ? u->nlive : 1), sizeof *u->live);
    for (int i = 0; i < e->nctl; i++) u->live[e->ctl[i].index] = e->ctl[i].def;
    fill_state(u);
    fill_page(u);
    return u;
}
void mm_dspui_free(mm_dspui *u)
{
    if (!u) return;
    mm_dsp_live(NULL, 0, 0);
    if (u->trig_port >= 0) {
        for (int i = 0; i < u->e->nctl; i++) if (u->e->ctl[i].index == u->trig_port) mm_dsp_set_value(u->trig_port, u->e->ctl[i].def);
    }
    mm_dlg_free(u->d);
    free(u->live);
    mm_lv2_release(u->held);
    mm_dsp_save();
    free(u);
}
void mm_dspui_set_page(mm_dspui *u, int page)
{
    if (page < 0 || page >= u->npages) return;
    u->page = page;
    mm_dlg_combo_set_sel(u->d, 0, MM_DSPUI_PAGE, page);
    fill_page(u);
}
static void commit_edit(mm_dspui *u)
{
    int r = u->edit_row;
    u->edit_row = -1;
    const mm_lv2_control *c = ctl_at(u, r);
    if (!c) return;
    const char *s = mm_dlg_text(u->d, 0, MM_DSPUI_EDIT(r));
    char *end = NULL;
    float v = s ? strtof(s, &end) : 0;
    if (s && end != s) {
        while (*end == ' ') end++;
        if (!*end || (c->unit[0] && !strcasecmp(end, c->unit))) { mm_dsp_set_value(c->index, v); u->changed_at = now_s(); }
    }
    fill_row(u, r);
}
int mm_dspui_result(mm_dspui *u, int res)
{
    if (!u) return res;
    int pg = 0, id = 0;
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) mm_dlg_last_command(u->d, &pg, &id);
    int edit_cmd = id >= MM_DSPUI_EDIT(0) && id < MM_DSPUI_EDIT(ROWS);
    if (res & MM_DLGR_OK) {
        if (u->edit_row >= 0) commit_edit(u);
        res = (res & ~MM_DLGR_OK) | MM_DLGR_REDRAW;
    }
    if ((res & MM_DLGR_CHANGED) && edit_cmd) {
        if (u->edit_row >= 0 && u->edit_row != id - MM_DSPUI_EDIT(0)) commit_edit(u);
        u->edit_row = id - MM_DSPUI_EDIT(0);
        return res & ~(MM_DLGR_CHANGED | MM_DLGR_COMMAND);
    }
    if ((res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED | MM_DLGR_CANCEL)) && u->edit_row >= 0 && !edit_cmd) commit_edit(u);
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return res;
    res &= ~(MM_DLGR_COMMAND | MM_DLGR_CHANGED);
    u->changed_at = now_s();
    res |= MM_DLGR_REDRAW;
    if (id == MM_DSPUI_PAGE) { mm_dspui_set_page(u, mm_dlg_combo_sel(u->d, 0, MM_DSPUI_PAGE)); return res; }
    if (id == MM_DSPUI_DEFAULTS) { mm_dsp_defaults(); fill_page(u); return res; }
    for (int r = 0; r < ROWS; r++) {
        const mm_lv2_control *c = ctl_at(u, r);
        if (!c || c->output) continue;
        if (id == MM_DSPUI_CHECK(r)) {
            mm_dsp_set_value(c->index, mm_dlg_check(u->d, 0, id) ? c->max : c->min);
        } else if (id == MM_DSPUI_TRACK(r)) {
            mm_dsp_set_value(c->index, mm_lv2_from_pos(c, mm_dlg_track(u->d, 0, id), steps_of(c)));
            char t[64]; number_text(c, mm_dsp_value(c->index), t, sizeof t);
            mm_dlg_set_text(u->d, 0, MM_DSPUI_EDIT(r), t);
            continue;
        } else if (id == MM_DSPUI_COMBO(r)) {
            int s = mm_dlg_combo_sel(u->d, 0, id);
            if (s >= 0 && s < c->npoints) mm_dsp_set_value(c->index, c->points[s].value);
        } else if (id == MM_DSPUI_BUTTON(r)) {
            mm_dsp_set_value(c->index, c->max != c->def ? c->max : c->min);
            u->trig_port = c->index; u->trig_left = 2;
        } else continue;
        fill_row(u, r);
    }
    return res;
}
int mm_dspui_needs_tick(const mm_dspui *u)
{
    if (!u) return 0;
    if (u->trig_port >= 0 || u->changed_at > 0) return 1;
    for (int r = 0; r < ROWS; r++) { const mm_lv2_control *c = ctl_at(u, r); if (c && c->output) return 1; }
    return 0;
}
int mm_dspui_tick(mm_dspui *u)
{
    if (!u) return 0;
    int redraw = 0;
    if (u->changed_at > 0 && now_s() - u->changed_at >= 1.0) { u->changed_at = 0; mm_dsp_save(); }
    if (u->trig_port >= 0 && --u->trig_left <= 0) {
        for (int i = 0; i < u->e->nctl; i++) if (u->e->ctl[i].index == u->trig_port) mm_dsp_set_value(u->trig_port, u->e->ctl[i].def);
        u->trig_port = -1;
    }
    if (u->state_on != mm_dsp_enabled()) { fill_state(u); redraw = 1; }
    int any_out = 0;
    for (int r = 0; r < ROWS; r++) { const mm_lv2_control *c = ctl_at(u, r); if (c && c->output) any_out = 1; }
    if (any_out && mm_dsp_live(u->live, u->nlive, 1) > 0) {
        for (int r = 0; r < ROWS; r++) {
            const mm_lv2_control *c = ctl_at(u, r);
            if (!c || !c->output) continue;
            char t[96]; mm_lv2_format(c, u->live[c->index], t, sizeof t);
            const char *old = mm_dlg_text(u->d, 0, MM_DSPUI_VALUE(r));
            if (!old || strcmp(old, t)) { mm_dlg_set_text(u->d, 0, MM_DSPUI_VALUE(r), t); redraw = 1; }
        }
    } else if (!any_out) mm_dsp_live(NULL, 0, 0);
    return redraw;
}
