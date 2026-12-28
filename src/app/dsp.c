#define _GNU_SOURCE
#include "dsp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
typedef struct { char *sec, *key, *val; } kv;
static kv *g_kv; static int g_nkv, g_loaded, g_dirty;
static mm_audio *g_a;
static char g_cur[512];
static int g_rate, g_ch;
static const mm_lv2_entry *g_e; static int g_egen = -1;
static float *g_val; static int g_nval;
static void file_path(char *out, size_t n, int mk)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    char dir[1024];
    if (x && *x) snprintf(dir, sizeof dir, "%s/" MM_DSP_CFG_DIR, x);
    else snprintf(dir, sizeof dir, "%s/.config/" MM_DSP_CFG_DIR, h ? h : ".");
    if (mk) {
        char parent[1024]; snprintf(parent, sizeof parent, "%s", dir);
        char *sl = strrchr(parent, '/'); if (sl) { *sl = 0; mkdir(parent, 0755); }
        mkdir(dir, 0755);
    }
    snprintf(out, n, "%s/dsp.ini", dir);
}
static void kv_clear(void)
{
    for (int i = 0; i < g_nkv; i++) { free(g_kv[i].sec); free(g_kv[i].key); free(g_kv[i].val); }
    free(g_kv); g_kv = NULL; g_nkv = 0;
}
static kv *kv_find(const char *sec, const char *key)
{
    for (int i = 0; i < g_nkv; i++) if (!strcmp(g_kv[i].sec, sec) && !strcasecmp(g_kv[i].key, key)) return &g_kv[i];
    return NULL;
}
static const char *get(const char *sec, const char *key) { kv *k = kv_find(sec, key); return k ? k->val : NULL; }
static void set(const char *sec, const char *key, const char *val)
{
    kv *k = kv_find(sec, key);
    if (k) {
        if (!strcmp(k->val, val)) return;
        free(k->val); k->val = strdup(val);
    } else {
        kv *n = realloc(g_kv, (size_t)(g_nkv + 1) * sizeof *n);
        if (!n) return;
        g_kv = n;
        g_kv[g_nkv++] = (kv){ strdup(sec), strdup(key), strdup(val) };
    }
    g_dirty = 1;
}
static void load(void)
{
    if (g_loaded) return;
    g_loaded = 1;
    kv_clear();
    char p[1100];
    file_path(p, sizeof p, 0);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[2048], sec[600] = "";
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') {
            char *e = strrchr(line, ']');
            if (e) { *e = 0; snprintf(sec, sizeof sec, "%.599s", line + 1); }
            continue;
        }
        char *eq = strchr(line, '=');
        if (!eq || line[0] == ';' || line[0] == '#' || !sec[0]) continue;
        *eq = 0;
        kv *n = realloc(g_kv, (size_t)(g_nkv + 1) * sizeof *n);
        if (!n) break;
        g_kv = n;
        g_kv[g_nkv++] = (kv){ strdup(sec), strdup(line), strdup(eq + 1) };
    }
    fclose(f);
}
void mm_dsp_save(void)
{
    if (!g_dirty) return;
    char p[1100], t[1200];
    file_path(p, sizeof p, 1);
    snprintf(t, sizeof t, "%s.new", p);
    FILE *f = fopen(t, "w");
    if (!f) { fprintf(stderr, "mfmb: cannot write %s: %s\n", t, strerror(errno)); return; }
    fprintf(f, "# View > Sound Enhancement: the chosen LV2 plugin and its settings\n");
    const char *done[512]; int nd = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g_nkv; i++) {
            const char *s = g_kv[i].sec;
            if ((pass == 0) != !strcmp(s, "DSP Plugin")) continue;
            int seen = 0;
            for (int k = 0; k < nd; k++) if (!strcmp(done[k], s)) seen = 1;
            if (seen) continue;
            if (nd < 512) done[nd++] = s;
            fprintf(f, "[%s]\n", s);
            for (int k = 0; k < g_nkv; k++) if (!strcmp(g_kv[k].sec, s)) fprintf(f, "%s=%s\n", g_kv[k].key, g_kv[k].val);
        }
    if (fclose(f) == 0 && rename(t, p) == 0) g_dirty = 0;
    else { fprintf(stderr, "mfmb: cannot write %s\n", p); unlink(t); }
}
static int uri_ok(const char *u) { return u && *u && !strpbrk(u, "\r\n") && strlen(u) < 500; }
static const mm_lv2_entry *entry(void)
{
    if (!g_cur[0]) return NULL;
    if (g_e && g_egen == mm_lv2_gen()) return g_e;
    int i = mm_lv2_find(g_cur);
    g_e = i >= 0 ? mm_lv2_describe(i) : NULL;
    if (g_egen != mm_lv2_gen()) { free(g_val); g_val = NULL; g_nval = 0; }
    g_egen = mm_lv2_gen();
    return g_e;
}
static void model_load(void)
{
    free(g_val); g_val = NULL; g_nval = 0;
    const mm_lv2_entry *e = entry();
    if (!e) return;
    for (int i = 0; i < e->nctl; i++) if (e->ctl[i].index + 1 > g_nval) g_nval = e->ctl[i].index + 1;
    g_val = calloc((size_t)(g_nval ? g_nval : 1), sizeof *g_val);
    for (int i = 0; i < e->nctl; i++) {
        const mm_lv2_control *c = &e->ctl[i];
        char key[96]; snprintf(key, sizeof key, "port.%s", c->symbol);
        const char *v = c->output ? NULL : get(g_cur, key);
        char *end = NULL;
        float f = v ? strtof(v, &end) : c->def;
        if (v && (end == v || *end)) f = c->def;
        g_val[c->index] = c->output ? c->def : mm_lv2_clamp(c, f);
    }
}
const mm_lv2_entry *mm_dsp_entry(void);
static void apply_values(mm_lv2_inst *in)
{
    const mm_lv2_entry *e = mm_dsp_entry();
    if (!e || !in) return;
    for (int i = 0; i < e->nctl; i++) if (!e->ctl[i].output) mm_lv2_set(in, e->ctl[i].index, g_val[e->ctl[i].index]);
}
static void free_returned(void)
{
    if (!g_a) return;
    for (mm_lv2_inst *o; (o = mm_audio_dsp_reclaim(g_a)); ) mm_lv2_free(o);
}
static mm_lv2_inst *start(int rate, int ch, char *msg, size_t n)
{
    char err[256];
    mm_lv2_inst *in = mm_lv2_new(g_cur, rate > 0 ? rate : 44100, ch > 0 ? ch : 2, err, sizeof err);
    if (!in) { snprintf(msg, n, "%s", err); return NULL; }
    apply_values(in);
    return in;
}
void mm_dsp_init(mm_audio *a)
{
    g_a = a;
    load();
    const char *c = get("DSP Plugin", "Current Plugin");
    snprintf(g_cur, sizeof g_cur, "%s", c && strcmp(c, MM_LV2_NONE) && uri_ok(c) ? c : "");
    g_e = NULL;
    model_load();
    if (g_a) mm_audio_dsp_enable(g_a, mm_dsp_enabled());
}
void mm_dsp_quit(void) { mm_dsp_save(); }
const char *mm_dsp_current(void) { return g_cur[0] ? g_cur : NULL; }
const char *mm_dsp_name(void) { const mm_lv2_entry *e = entry(); return e ? e->name : ""; }
static int flag(const char *key) { if (!g_cur[0]) return 0; const char *v = get(g_cur, key); return v && atoi(v); }
int mm_dsp_enabled(void) { return flag("Activate"); }
int mm_dsp_ui_shown(void) { return flag("ShowUI"); }
void mm_dsp_set_enabled(int on)
{
    if (!g_cur[0]) return;
    set(g_cur, "Activate", on ? "1" : "0");
    if (g_a) mm_audio_dsp_enable(g_a, on);
    mm_dsp_save();
}
void mm_dsp_set_ui_shown(int on)
{
    if (!g_cur[0]) return;
    set(g_cur, "ShowUI", on ? "1" : "0");
    mm_dsp_save();
}
int mm_dsp_select(const char *uri, char *msg, size_t n)
{
    if (msg && n) msg[0] = 0;
    if (!uri || !strcmp(uri, MM_LV2_NONE) || !uri_ok(uri)) uri = "";
    if (!strcmp(uri, g_cur)) return 0;
    mm_dsp_save();
    snprintf(g_cur, sizeof g_cur, "%s", uri);
    g_e = NULL;
    model_load();
    int failed = 0;
    mm_lv2_inst *in = NULL;
    if (g_cur[0]) {
        in = start(g_rate, g_ch, msg, n);
        if (!in) { failed = 1; g_cur[0] = 0; g_e = NULL; model_load(); }
    }
    set("DSP Plugin", "Current Plugin", g_cur[0] ? g_cur : MM_LV2_NONE);
    if (g_a) {
        mm_audio_set_dsp(g_a, in);
        mm_audio_dsp_enable(g_a, mm_dsp_enabled());
        free_returned();
    } else mm_lv2_free(in);
    mm_dsp_save();
    return failed;
}
int mm_dsp_format(int rate, int channels, char *msg, size_t n)
{
    if (msg && n) msg[0] = 0;
    g_rate = rate; g_ch = channels;
    if (!g_a || !g_cur[0] || channels < 1 || channels > 2) return 0;
    mm_lv2_inst *have = mm_audio_dsp(g_a);
    if (have && mm_lv2_rate(have) == rate && mm_lv2_channels(have) == channels && !strcmp(mm_lv2_uri(have), g_cur)) return 0;
    mm_lv2_inst *in = start(rate, channels, msg, n);
    if (!in) {
        char why[300]; snprintf(why, sizeof why, "%s", msg);
        const char *name = mm_dsp_name();
        snprintf(msg, n, "The sound enhancement \"%s\" could not be started: %s. No effects are used.", name[0] ? name : g_cur, why);
        g_cur[0] = 0; g_e = NULL; model_load();
        set("DSP Plugin", "Current Plugin", MM_LV2_NONE);
        mm_audio_set_dsp(g_a, NULL);
        mm_dsp_save();
        return 1;
    }
    mm_audio_set_dsp(g_a, in);
    free_returned();
    return 0;
}
int mm_dsp_audio_event(char *msg, size_t n)
{
    if (msg && n) msg[0] = 0;
    if (!g_a) return 0;
    free_returned();
    int rate, ch, bad;
    int r = 0;
    if (mm_audio_dsp_wanted(g_a, &rate, &ch, &bad)) r = mm_dsp_format(rate, ch, msg, n);
    if (!r && bad > 0) {
        static char told[512];
        if (strcmp(told, g_cur)) {
            snprintf(told, sizeof told, "%s", g_cur);
            const char *name = mm_dsp_name();
            snprintf(msg, n, "The sound enhancement \"%s\" produced invalid audio (not a number) with its current settings; "
                     "that audio was played without the effect. Changing the plugin's settings may help.", name);
            r = 1;
        }
    }
    return r;
}
const mm_lv2_entry *mm_dsp_entry(void)
{
    const mm_lv2_entry *e = entry();
    if (e && !g_val) model_load();
    return e;
}
float mm_dsp_value(int port) { mm_dsp_entry(); return g_val && port >= 0 && port < g_nval ? g_val[port] : 0; }
void mm_dsp_set_value(int port, float v)
{
    const mm_lv2_entry *e = mm_dsp_entry();
    if (!e || !g_val || port < 0 || port >= g_nval) return;
    for (int i = 0; i < e->nctl; i++) {
        const mm_lv2_control *c = &e->ctl[i];
        if (c->index != port || c->output) continue;
        v = mm_lv2_clamp(c, v);
        g_val[port] = v;
        char key[96], val[48];
        snprintf(key, sizeof key, "port.%s", c->symbol);
        snprintf(val, sizeof val, "%.9g", (double)v);
        set(g_cur, key, val);
        if (g_a) mm_audio_dsp_control(g_a, port, v);
        return;
    }
}
void mm_dsp_defaults(void)
{
    const mm_lv2_entry *e = entry();
    if (!e) return;
    for (int i = 0; i < e->nctl; i++) if (!e->ctl[i].output) mm_dsp_set_value(e->ctl[i].index, e->ctl[i].def);
}
int mm_dsp_live(float *vals, int n, int watch)
{
    if (!g_a || !g_cur[0]) return 0;
    mm_lv2_inst *in = mm_audio_dsp(g_a);
    if (!in || strcmp(mm_lv2_uri(in), g_cur)) { mm_audio_dsp_values(g_a, NULL, 0, 0); return 0; }
    return mm_audio_dsp_values(g_a, vals, n, watch);
}
