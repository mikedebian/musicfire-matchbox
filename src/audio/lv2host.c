#define _GNU_SOURCE
#include "lv2host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <glob.h>
#include <sys/stat.h>
#include <pthread.h>
float mm_lv2_clamp(const mm_lv2_control *c, float v)
{
    if (!(v == v)) v = c->def;
    if (c->max > c->min) { if (v < c->min) v = c->min; if (v > c->max) v = c->max; }
    if (c->integer || c->kind == MM_LV2_ENUM) v = roundf(v);
    if (c->kind == MM_LV2_TOGGLE || c->kind == MM_LV2_TRIGGER) v = v > (c->min + c->max) / 2 ? c->max : c->min;
    return v;
}
static int log_ok(const mm_lv2_control *c) { return c->logarithmic && c->max > 0 && c->max > c->min; }
static float log_lo(const mm_lv2_control *c) { return c->min > 0 ? c->min : c->max * 1e-4f; }
float mm_lv2_from_pos(const mm_lv2_control *c, int pos, int steps)
{
    if (steps <= 0 || c->max <= c->min) return c->min;
    if (pos <= 0) return c->min;
    if (pos >= steps) return c->max;
    double t = (double)pos / steps, v;
    if (log_ok(c)) { double lo = log_lo(c); v = lo * pow(c->max / lo, t); }
    else v = c->min + t * (c->max - c->min);
    return mm_lv2_clamp(c, (float)v);
}
int mm_lv2_to_pos(const mm_lv2_control *c, float v, int steps)
{
    if (c->max <= c->min || steps <= 0) return 0;
    double t;
    if (log_ok(c)) {
        double lo = log_lo(c);
        t = v <= lo ? (v <= c->min ? 0 : 0) : log(v / lo) / log(c->max / lo);
    } else t = (v - c->min) / (c->max - c->min);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return (int)lround(t * steps);
}
static int render_conv(const char *f)
{
    int n = 0, kind = 0, prec = -1;
    for (const char *p = f; *p; p++) {
        if (*p != '%') continue;
        if (p[1] == '%') { p++; continue; }
        p++;
        while (*p && strchr("-+ #0", *p)) p++;
        while (*p >= '0' && *p <= '9') p++;
        if (*p == '.') { p++; prec = 0; while (*p >= '0' && *p <= '9') prec = prec * 10 + (*p++ - '0'); }
        if (*p && strchr("fFgGeE", *p)) kind = 'f';
        else if (*p == 'd' || *p == 'i') kind = 'd';
        else return 0;
        n++;
    }
    if (kind == 'f' && (prec < 0 || prec > 4)) return 0;
    return n == 1 ? kind : 0;
}
void mm_lv2_format(const mm_lv2_control *c, float v, char *out, size_t n)
{
    for (int i = 0; i < c->npoints; i++)
        if (fabsf(c->points[i].value - v) < 1e-4f * (1 + fabsf(v)) && (c->kind == MM_LV2_ENUM || c->integer)) {
            snprintf(out, n, "%s", c->points[i].label);
            return;
        }
    int k = c->render[0] ? render_conv(c->render) : 0;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
    if (k == 'f') { snprintf(out, n, c->render, (double)v); return; }
    if (k == 'd') { snprintf(out, n, c->render, (int)lrintf(v)); return; }
#pragma GCC diagnostic pop
    char num[48];
    if (c->integer) snprintf(num, sizeof num, "%d", (int)lrintf(v));
    else {
        float a = fabsf(v);
        snprintf(num, sizeof num, a >= 1000 ? "%.0f" : a >= 100 ? "%.1f" : a >= 1 || a == 0 ? "%.2f" : "%.3f", (double)v);
    }
    if (c->unit[0]) snprintf(out, n, "%s %s", num, c->unit);
    else snprintf(out, n, "%s", num);
}
static void path_add(char *out, size_t n, const char *dir)
{
    if (!dir || !*dir) return;
    struct stat st;
    if (stat(dir, &st) || !S_ISDIR(st.st_mode)) return;
    char real[4096];
    if (!realpath(dir, real)) return;
    size_t L = strlen(real);
    for (const char *p = out; *p; ) {
        const char *e = strchr(p, ':');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == L && !strncmp(p, real, L)) return;
        if (!e) break;
        p = e + 1;
    }
    size_t used = strlen(out);
    if (used + L + 2 > n) return;
    if (used) out[used++] = ':';
    memcpy(out + used, real, L + 1);
}
void mm_lv2_search_path(char *out, size_t n)
{
    out[0] = 0;
    const char *env = getenv("LV2_PATH");
    if (env) {
        char *t = strdup(env), *sv = NULL;
        for (char *p = strtok_r(t, ":", &sv); p; p = strtok_r(NULL, ":", &sv)) {
            if (p[0] == '~' && p[1] == '/' && getenv("HOME")) {
                char h[2048]; snprintf(h, sizeof h, "%s%s", getenv("HOME"), p + 1); path_add(out, n, h);
            } else path_add(out, n, p);
        }
        free(t);
    }
    const char *home = getenv("HOME");
    if (home) { char h[2048]; snprintf(h, sizeof h, "%s/.lv2", home); path_add(out, n, h); }
    static const char *const fixed[] = { "/usr/local/lib/lv2", "/usr/local/lib64/lv2", "/usr/lib/lv2", "/usr/lib64/lv2" };
    for (size_t i = 0; i < sizeof fixed / sizeof *fixed; i++) path_add(out, n, fixed[i]);
    static const char *const multi[] = { "/usr/local/lib/*-linux-*/lv2", "/usr/lib/*-linux-*/lv2" };
    for (size_t i = 0; i < sizeof multi / sizeof *multi; i++) {
        glob_t g;
        if (glob(multi[i], GLOB_ONLYDIR, NULL, &g) == 0)
            for (size_t k = 0; k < g.gl_pathc; k++) path_add(out, n, g.gl_pathv[k]);
        globfree(&g);
    }
}
#ifndef MMJB_HAVE_LILV
int mm_lv2_available(void) { return 0; }
int mm_lv2_scan(void) { return 0; }
int mm_lv2_scanned(void) { return 1; }
int mm_lv2_scan_start(void) { return -1; }
int mm_lv2_scan_busy(void) { return 0; }
int mm_lv2_scan_finish(void) { return 0; }
int mm_lv2_gen(void) { return 0; }
void *mm_lv2_hold(void) { return NULL; }
void mm_lv2_release(void *w) { (void)w; }
int mm_lv2_count(void) { return 0; }
const mm_lv2_entry *mm_lv2_entry_at(int i) { (void)i; return NULL; }
int mm_lv2_find(const char *uri) { (void)uri; return -1; }
const mm_lv2_entry *mm_lv2_describe(int i) { (void)i; return NULL; }
mm_lv2_inst *mm_lv2_new(const char *uri, int rate, int channels, char *err, size_t errn)
{
    (void)uri; (void)rate; (void)channels;
    snprintf(err, errn, "this build has no LV2 support (lilv)");
    return NULL;
}
void mm_lv2_free(mm_lv2_inst *in) { (void)in; }
int mm_lv2_rate(const mm_lv2_inst *in) { (void)in; return 0; }
int mm_lv2_channels(const mm_lv2_inst *in) { (void)in; return 0; }
const char *mm_lv2_uri(const mm_lv2_inst *in) { (void)in; return ""; }
int mm_lv2_nports(const mm_lv2_inst *in) { (void)in; return 0; }
void mm_lv2_set(mm_lv2_inst *in, int port, float v) { (void)in; (void)port; (void)v; }
float mm_lv2_get(const mm_lv2_inst *in, int port) { (void)in; (void)port; return 0; }
void mm_lv2_run(mm_lv2_inst *in, int16_t *buf, long frames, int channels) { (void)in; (void)buf; (void)frames; (void)channels; }
void mm_lv2_reset(mm_lv2_inst *in) { (void)in; }
int mm_lv2_bad(const mm_lv2_inst *in) { (void)in; return 0; }
#else
#include <lilv/lilv.h>
#include <lv2/core/lv2.h>
#include <lv2/urid/urid.h>
#include <lv2/options/options.h>
#include <lv2/atom/atom.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/parameters/parameters.h>
#include <lv2/port-props/port-props.h>
#include <lv2/units/units.h>
#include <lv2/log/log.h>
#include <lv2/worker/worker.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <dlfcn.h>
#define BLOCK 1024
#define ATOM_CAP 8192
static pthread_mutex_t g_um = PTHREAD_MUTEX_INITIALIZER;
static char **g_uris; static int g_nuris;
static LV2_URID urid_map(LV2_URID_Map_Handle h, const char *uri)
{
    (void)h;
    pthread_mutex_lock(&g_um);
    for (int i = 0; i < g_nuris; i++) if (!strcmp(g_uris[i], uri)) { pthread_mutex_unlock(&g_um); return (LV2_URID)i + 1; }
    char **n = realloc(g_uris, (size_t)(g_nuris + 1) * sizeof *n);
    if (!n) { pthread_mutex_unlock(&g_um); return 0; }
    g_uris = n;
    g_uris[g_nuris] = strdup(uri);
    LV2_URID id = (LV2_URID)++g_nuris;
    pthread_mutex_unlock(&g_um);
    return id;
}
static const char *urid_unmap(LV2_URID_Unmap_Handle h, LV2_URID id)
{
    (void)h;
    pthread_mutex_lock(&g_um);
    const char *s = id >= 1 && (int)id <= g_nuris ? g_uris[id - 1] : NULL;
    pthread_mutex_unlock(&g_um);
    return s;
}
static int log_vprintf(LV2_Log_Handle h, LV2_URID type, const char *fmt, va_list ap)
{
    (void)h; (void)type; (void)fmt; (void)ap;
    return 0;
}
static int log_printf(LV2_Log_Handle h, LV2_URID type, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int r = log_vprintf(h, type, fmt, ap);
    va_end(ap);
    return r;
}
static int supported_feature(const char *uri)
{
    static const char *const ok[] = {
        LV2_URID__map, LV2_URID__unmap, LV2_OPTIONS__options, LV2_BUF_SIZE__boundedBlockLength,
        LV2_LOG__log, LV2_CORE__hardRTCapable, LV2_CORE__isLive, LV2_CORE__inPlaceBroken,
        "http://lv2plug.in/ns/ext/urid#map", NULL };
    for (int i = 0; ok[i]; i++) if (!strcmp(uri, ok[i])) return 1;
    return 0;
}
typedef struct world {
    LilvWorld *w;
    int refs;
    mm_lv2_entry *e; int ne;
    const LilvPlugin **plug;
    char *info;
    int full;
    LilvNode *audio, *control, *atom, *cv, *input, *output, *optional, *sidechain,
             *toggled, *integer, *enumeration, *logarithmic, *srate, *notongui, *trigger,
             *unit, *usym, *urender, *instrument, *rdfs_label, *designation, *latency,
             *freewheel, *enabled_d, *reports_latency, *lv2_name, *rdf_type;
} world;
static world *g_world;
static int g_scanned;
static void world_unref(world *w)
{
    if (!w || --w->refs > 0) return;
    for (int i = 0; i < w->ne; i++) {
        for (int k = 0; k < w->e[i].nctl; k++) free(w->e[i].ctl[k].points);
        free(w->e[i].ctl);
    }
    free(w->e); free(w->plug); free(w->info);
    LilvNode **nodes[] = { &w->audio, &w->control, &w->atom, &w->cv, &w->input, &w->output, &w->optional, &w->sidechain,
        &w->toggled, &w->integer, &w->enumeration, &w->logarithmic, &w->srate, &w->notongui, &w->trigger,
        &w->unit, &w->usym, &w->urender, &w->instrument, &w->rdfs_label, &w->designation, &w->latency,
        &w->freewheel, &w->enabled_d, &w->reports_latency, &w->lv2_name, &w->rdf_type };
    for (size_t i = 0; i < sizeof nodes / sizeof *nodes; i++) lilv_node_free(*nodes[i]);
    lilv_world_free(w->w);
    free(w);
}
static int cmp_entry(const void *a, const void *b)
{
    const mm_lv2_entry *x = a, *y = b;
    int c = strcasecmp(x->name, y->name);
    return c ? c : strcmp(x->uri, y->uri);
}
static int classify(world *w, const LilvPlugin *p, int *ins, int *outs, char *why, size_t wn)
{
    *ins = *outs = 0;
    const LilvPluginClass *cls = lilv_plugin_get_class(p);
    int instr = cls && lilv_node_equals(lilv_plugin_class_get_uri(cls), w->instrument);
    LilvNodes *types = lilv_plugin_get_value(p, w->rdf_type);
    LILV_FOREACH(nodes, it, types) if (lilv_node_equals(lilv_nodes_get(types, it), w->instrument)) instr = 1;
    lilv_nodes_free(types);
    if (instr) { snprintf(why, wn, "an instrument, not an effect"); return 1; }
    LilvNodes *req = lilv_plugin_get_required_features(p);
    LILV_FOREACH(nodes, it, req) {
        const char *u = lilv_node_as_uri(lilv_nodes_get(req, it));
        if (!supported_feature(u)) { snprintf(why, wn, "needs a feature MFMB does not provide: %s", u); lilv_nodes_free(req); return 1; }
    }
    lilv_nodes_free(req);
    uint32_t n = lilv_plugin_get_num_ports(p);
    for (uint32_t i = 0; i < n; i++) {
        const LilvPort *pt = lilv_plugin_get_port_by_index(p, i);
        int opt = lilv_port_has_property(p, pt, w->optional);
        int in = lilv_port_is_a(p, pt, w->input), out = lilv_port_is_a(p, pt, w->output);
        if (lilv_port_is_a(p, pt, w->audio)) {
            int side = lilv_port_has_property(p, pt, w->sidechain);
            if (side) continue;
            if (in) (*ins)++;
            else if (out) (*outs)++;
        } else if (lilv_port_is_a(p, pt, w->control) || lilv_port_is_a(p, pt, w->atom) || lilv_port_is_a(p, pt, w->cv)) {
            continue;
        } else if (!opt) {
            snprintf(why, wn, "has a port type MFMB does not handle (port %u)", i);
            return 1;
        }
    }
    if (!((*ins == 1 && *outs == 1) || (*ins == 2 && *outs == 2) || (*ins == 1 && *outs == 2))) {
        snprintf(why, wn, "has %d audio input(s) and %d output(s); MFMB plays mono or stereo", *ins, *outs);
        return 1;
    }
    return 0;
}
int mm_lv2_available(void) { return 1; }
int mm_lv2_scanned(void) { return g_scanned; }
static world *world_new(void)
{
    world *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->refs = 1;
    w->w = lilv_world_new();
    char path[8192];
    mm_lv2_search_path(path, sizeof path);
    LilvNode *pn = lilv_new_string(w->w, path);
    lilv_world_set_option(w->w, LILV_OPTION_LV2_PATH, pn);
    lilv_node_free(pn);
    if (path[0]) lilv_world_load_all(w->w);
#define N(f,u) w->f = lilv_new_uri(w->w, u)
    N(audio, LV2_CORE__AudioPort); N(control, LV2_CORE__ControlPort); N(atom, LV2_ATOM__AtomPort);
    N(cv, LV2_CORE__CVPort); N(input, LV2_CORE__InputPort); N(output, LV2_CORE__OutputPort);
    N(optional, LV2_CORE__connectionOptional); N(sidechain, LV2_CORE_PREFIX "isSideChain");
    N(toggled, LV2_CORE__toggled); N(integer, LV2_CORE__integer); N(enumeration, LV2_CORE__enumeration);
    N(logarithmic, LV2_PORT_PROPS__logarithmic); N(srate, LV2_CORE__sampleRate);
    N(notongui, LV2_PORT_PROPS__notOnGUI); N(trigger, LV2_PORT_PROPS__trigger);
    N(unit, LV2_UNITS__unit); N(usym, LV2_UNITS__symbol); N(urender, LV2_UNITS__render);
    N(instrument, LV2_CORE__InstrumentPlugin); N(rdfs_label, "http://www.w3.org/2000/01/rdf-schema#label");
    N(designation, LV2_CORE__designation); N(latency, LV2_CORE__latency); N(freewheel, LV2_CORE__freeWheeling);
    N(enabled_d, LV2_CORE__enabled); N(reports_latency, LV2_CORE__reportsLatency); N(lv2_name, LV2_CORE__name);
    N(rdf_type, "http://www.w3.org/1999/02/22-rdf-syntax-ns#type");
#undef N
    const LilvPlugins *all = lilv_world_get_all_plugins(w->w);
    int cap = (int)lilv_plugins_size(all);
    w->e = calloc((size_t)(cap ? cap : 1), sizeof *w->e);
    w->plug = calloc((size_t)(cap ? cap : 1), sizeof *w->plug);
    w->info = calloc((size_t)(cap ? cap : 1), 1);
    LILV_FOREACH(plugins, it, all) {
        if (w->ne >= cap) break;
        const LilvPlugin *p = lilv_plugins_get(all, it);
        snprintf(w->e[w->ne].uri, sizeof w->e[w->ne].uri, "%s", lilv_node_as_uri(lilv_plugin_get_uri(p)));
        w->plug[w->ne++] = p;
    }
    return w;
}
static void entry_info(world *w, int i)
{
    if (w->info[i]) return;
    w->info[i] = 1;
    const LilvPlugin *p = w->plug[i];
    mm_lv2_entry *e = &w->e[i];
    LilvNode *nm = lilv_plugin_get_name(p);
    snprintf(e->name, sizeof e->name, "%.255s", nm ? lilv_node_as_string(nm) : e->uri);
    lilv_node_free(nm);
    LilvNode *au = lilv_plugin_get_author_name(p);
    if (au) { snprintf(e->author, sizeof e->author, "%s", lilv_node_as_string(au)); lilv_node_free(au); }
    char *bp = lilv_file_uri_parse(lilv_node_as_uri(lilv_plugin_get_bundle_uri(p)), NULL);
    if (bp) { snprintf(e->bundle, sizeof e->bundle, "%s", bp); lilv_free(bp); }
    e->ok = !classify(w, p, &e->ins, &e->outs, e->why, sizeof e->why);
}
static void catalogue(world *w)
{
    for (int i = 0; i < w->ne; i++) entry_info(w, i);
    typedef struct { mm_lv2_entry e; const LilvPlugin *p; } pair;
    pair *pr = calloc(w->ne > 0 ? (size_t)w->ne : 1, sizeof *pr);
    for (int i = 0; i < w->ne; i++) { pr[i].e = w->e[i]; pr[i].p = w->plug[i]; }
    qsort(pr, (size_t)w->ne, sizeof *pr, cmp_entry);
    for (int i = 0; i < w->ne; i++) { w->e[i] = pr[i].e; w->plug[i] = pr[i].p; }
    free(pr);
    w->full = 1;
}
static int g_gen;
int mm_lv2_gen(void) { return g_gen; }
static void world_set(world *w)
{
    g_gen++;
    world *old = g_world;
    g_world = w;
    world_unref(old);
}
int mm_lv2_scan(void)
{
    world *w = world_new();
    if (!w) return 0;
    catalogue(w);
    world_set(w);
    g_scanned = 1;
    return w->ne;
}
static pthread_t g_scan_th;
static int g_scan_run, g_scan_pipe[2] = { -1, -1 };
static world *g_scan_result;
static void *scan_main(void *u)
{
    (void)u;
    world *w = world_new();
    if (w) catalogue(w);
    g_scan_result = w;
    char c = 1;
    if (write(g_scan_pipe[1], &c, 1) < 0) { }
    return NULL;
}
int mm_lv2_scan_start(void)
{
    if (g_scan_run) return g_scan_pipe[0];
    if (g_scan_pipe[0] < 0 && pipe2(g_scan_pipe, O_CLOEXEC | O_NONBLOCK)) return -1;
    g_scan_result = NULL;
    if (pthread_create(&g_scan_th, NULL, scan_main, NULL)) return -1;
    g_scan_run = 1;
    return g_scan_pipe[0];
}
int mm_lv2_scan_busy(void) { return g_scan_run; }
int mm_lv2_scan_finish(void)
{
    if (!g_scan_run) return 0;
    char c;
    while (read(g_scan_pipe[0], &c, 1) == 1) { }
    pthread_join(g_scan_th, NULL);
    g_scan_run = 0;
    if (g_scan_result) { world_set(g_scan_result); g_scanned = 1; }
    g_scan_result = NULL;
    return 1;
}
void *mm_lv2_hold(void) { if (g_world) g_world->refs++; return g_world; }
void mm_lv2_release(void *w) { world_unref(w); }
int mm_lv2_count(void) { return g_world && g_world->full ? g_world->ne : 0; }
const mm_lv2_entry *mm_lv2_entry_at(int i)
{
    if (!g_world || i < 0 || i >= g_world->ne) return NULL;
    entry_info(g_world, i);
    return &g_world->e[i];
}
static world *cur_world(void)
{
    if (!g_world) world_set(world_new());
    return g_world;
}
int mm_lv2_find(const char *uri)
{
    world *w = cur_world();
    if (!w || !uri) return -1;
    for (int i = 0; i < w->ne; i++) if (!strcmp(w->e[i].uri, uri)) return i;
    return -1;
}
static float node_f(const LilvNode *n, float d) { return n && (lilv_node_is_float(n) || lilv_node_is_int(n)) ? lilv_node_as_float(n) : d; }
static void describe_port(world *w, const LilvPlugin *p, const LilvPort *pt, mm_lv2_control *c)
{
    c->index = (int)lilv_port_get_index(p, pt);
    c->output = lilv_port_is_a(p, pt, w->output);
    snprintf(c->symbol, sizeof c->symbol, "%s", lilv_node_as_string(lilv_port_get_symbol(p, pt)));
    LilvNode *nm = lilv_port_get_name(p, pt);
    snprintf(c->name, sizeof c->name, "%s", nm ? lilv_node_as_string(nm) : c->symbol);
    lilv_node_free(nm);
    LilvNode *def = NULL, *mn = NULL, *mx = NULL;
    lilv_port_get_range(p, pt, &def, &mn, &mx);
    int tog = lilv_port_has_property(p, pt, w->toggled);
    c->min = node_f(mn, 0); c->max = node_f(mx, tog ? 1 : c->min + 1);
    if (c->max < c->min) { float t = c->max; c->max = c->min; c->min = t; }
    c->def = node_f(def, c->min);
    lilv_node_free(def); lilv_node_free(mn); lilv_node_free(mx);
    if (lilv_port_has_property(p, pt, w->srate)) { c->min *= 44100; c->max *= 44100; c->def *= 44100; }
    c->integer = lilv_port_has_property(p, pt, w->integer);
    c->logarithmic = lilv_port_has_property(p, pt, w->logarithmic);
    c->kind = tog ? MM_LV2_TOGGLE : lilv_port_has_property(p, pt, w->trigger) ? MM_LV2_TRIGGER
            : lilv_port_has_property(p, pt, w->enumeration) ? MM_LV2_ENUM : MM_LV2_SLIDER;
    LilvNodes *us = lilv_port_get_value(p, pt, w->unit);
    if (us && lilv_nodes_size(us)) {
        const LilvNode *u = lilv_nodes_get_first(us);
        LilvNode *s = lilv_world_get(w->w, u, w->usym, NULL);
        if (s) { snprintf(c->unit, sizeof c->unit, "%s", lilv_node_as_string(s)); lilv_node_free(s); }
        else if (lilv_node_is_uri(u)) {
            static const char *const known[][2] = {
                { "bar", "bars" }, { "beat", "beats" }, { "bpm", "BPM" }, { "cent", "ct" }, { "cm", "cm" }, { "coef", "" },
                { "db", "dB" }, { "degree", "deg" }, { "frame", "frames" }, { "hz", "Hz" }, { "inch", "in" }, { "khz", "kHz" },
                { "km", "km" }, { "m", "m" }, { "mhz", "MHz" }, { "midiNote", "note" }, { "mile", "mi" }, { "min", "min" },
                { "mm", "mm" }, { "ms", "ms" }, { "oct", "oct" }, { "pc", "%" }, { "s", "s" }, { "semitone12TET", "semi" } };
            const char *uu = lilv_node_as_uri(u);
            size_t L = strlen(LV2_UNITS_PREFIX);
            if (!strncmp(uu, LV2_UNITS_PREFIX, L))
                for (size_t i = 0; i < sizeof known / sizeof *known; i++)
                    if (!strcmp(uu + L, known[i][0])) { snprintf(c->unit, sizeof c->unit, "%s", known[i][1]); break; }
        }
        LilvNode *r = lilv_world_get(w->w, u, w->urender, NULL);
        if (r) { snprintf(c->render, sizeof c->render, "%s", lilv_node_as_string(r)); lilv_node_free(r); }
    }
    lilv_nodes_free(us);
    LilvScalePoints *sp = lilv_port_get_scale_points(p, pt);
    if (sp && lilv_scale_points_size(sp)) {
        c->points = calloc(lilv_scale_points_size(sp), sizeof *c->points);
        LILV_FOREACH(scale_points, it, sp) {
            const LilvScalePoint *s = lilv_scale_points_get(sp, it);
            mm_lv2_point *o = &c->points[c->npoints++];
            o->value = node_f(lilv_scale_point_get_value(s), 0);
            snprintf(o->label, sizeof o->label, "%s", lilv_node_as_string(lilv_scale_point_get_label(s)));
        }
        for (int i = 1; i < c->npoints; i++)
            for (int k = i; k > 0 && c->points[k - 1].value > c->points[k].value; k--) {
                mm_lv2_point t = c->points[k]; c->points[k] = c->points[k - 1]; c->points[k - 1] = t;
            }
    }
    lilv_scale_points_free(sp);
    if (c->kind == MM_LV2_ENUM && c->npoints == 0) c->kind = MM_LV2_SLIDER;
    c->def = mm_lv2_clamp(c, c->def);
}
static int host_port(world *w, const LilvPlugin *p, const LilvPort *pt)
{
    if (lilv_port_has_property(p, pt, w->notongui) || lilv_port_has_property(p, pt, w->reports_latency)) return 1;
    LilvNodes *d = lilv_port_get_value(p, pt, w->designation);
    int host = 0;
    LILV_FOREACH(nodes, it, d) {
        const LilvNode *n = lilv_nodes_get(d, it);
        if (lilv_node_equals(n, w->freewheel) || lilv_node_equals(n, w->latency)) host = 1;
    }
    lilv_nodes_free(d);
    return host;
}
const mm_lv2_entry *mm_lv2_describe(int i)
{
    if (!g_world || i < 0 || i >= g_world->ne) return NULL;
    world *w = g_world;
    entry_info(w, i);
    mm_lv2_entry *e = &w->e[i];
    if (e->described) return e;
    e->described = 1;
    const LilvPlugin *p = w->plug[i];
    uint32_t n = lilv_plugin_get_num_ports(p);
    e->ctl = calloc(n ? n : 1, sizeof *e->ctl);
    for (uint32_t k = 0; k < n; k++) {
        const LilvPort *pt = lilv_plugin_get_port_by_index(p, k);
        if (!lilv_port_is_a(p, pt, w->control) || host_port(w, p, pt)) continue;
        describe_port(w, p, pt, &e->ctl[e->nctl++]);
    }
    return e;
}
struct mm_lv2_inst {
    world *w;
    char uri[512];
    int rate, channels;
    LilvInstance *li[2]; int nli;
    int ins, outs;
    int nports;
    float *ctl;
    float *ctl2;
    int *kind;
    float *defs;
    float in[2][BLOCK], out[2][BLOCK], silence[BLOCK], scratch[BLOCK];
    LV2_Atom_Sequence **atom_in; int natom_in;
    LV2_Atom_Sequence **atom_out; int natom_out;
    LV2_URID chunk, sequence;
    int active;
    int bad;
    LV2_URID_Map map; LV2_URID_Unmap unmap; LV2_Log_Log log;
    LV2_Options_Option opts[6];
    int32_t minb, maxb, nomb; float frate;
    LV2_Feature f_map, f_unmap, f_opts, f_bounded, f_log;
    const LV2_Feature *features[6];
};
int mm_lv2_rate(const mm_lv2_inst *in) { return in ? in->rate : 0; }
int mm_lv2_channels(const mm_lv2_inst *in) { return in ? in->channels : 0; }
const char *mm_lv2_uri(const mm_lv2_inst *in) { return in ? in->uri : ""; }
int mm_lv2_nports(const mm_lv2_inst *in) { return in ? in->nports : 0; }
void mm_lv2_set(mm_lv2_inst *in, int port, float v) { if (in && port >= 0 && port < in->nports && in->kind[port] == 1) in->ctl[port] = v; }
float mm_lv2_get(const mm_lv2_inst *in, int port) { return in && port >= 0 && port < in->nports ? in->ctl[port] : 0; }
void mm_lv2_free(mm_lv2_inst *in)
{
    if (!in) return;
    for (int i = 0; i < in->nli; i++) {
        if (in->active) lilv_instance_deactivate(in->li[i]);
        lilv_instance_free(in->li[i]);
    }
    for (int i = 0; i < in->natom_in; i++) free(in->atom_in[i]);
    for (int i = 0; i < in->natom_out; i++) free(in->atom_out[i]);
    free(in->atom_in); free(in->atom_out);
    free(in->ctl); free(in->ctl2); free(in->kind); free(in->defs);
    world_unref(in->w);
    free(in);
}
mm_lv2_inst *mm_lv2_new(const char *uri, int rate, int channels, char *err, size_t errn)
{
    if (err && errn) err[0] = 0;
    int idx = mm_lv2_find(uri);
    if (idx < 0) { snprintf(err, errn, "the plugin is not installed (any more)"); return NULL; }
    world *w = g_world;
    entry_info(w, idx);
    const mm_lv2_entry *e = &w->e[idx];
    if (!e->ok) { snprintf(err, errn, "%s", e->why); return NULL; }
    if (channels < 1 || channels > 2) { snprintf(err, errn, "%d channels: MFMB's effects take mono or stereo", channels); return NULL; }
    const LilvPlugin *p = w->plug[idx];
    mm_lv2_inst *in = calloc(1, sizeof *in);
    if (!in) return NULL;
    in->w = w; w->refs++;
    snprintf(in->uri, sizeof in->uri, "%s", uri);
    in->rate = rate; in->channels = channels;
    in->ins = e->ins; in->outs = e->outs;
    in->map.map = urid_map; in->unmap.unmap = urid_unmap;
    in->log.vprintf = log_vprintf; in->log.printf = log_printf;
    in->minb = 1; in->maxb = BLOCK; in->nomb = BLOCK; in->frate = (float)rate;
    LV2_URID tint = urid_map(NULL, LV2_ATOM__Int), tfl = urid_map(NULL, LV2_ATOM__Float);
    in->opts[0] = (LV2_Options_Option){ LV2_OPTIONS_INSTANCE, 0, urid_map(NULL, LV2_BUF_SIZE__minBlockLength), sizeof(int32_t), tint, &in->minb };
    in->opts[1] = (LV2_Options_Option){ LV2_OPTIONS_INSTANCE, 0, urid_map(NULL, LV2_BUF_SIZE__maxBlockLength), sizeof(int32_t), tint, &in->maxb };
    in->opts[2] = (LV2_Options_Option){ LV2_OPTIONS_INSTANCE, 0, urid_map(NULL, LV2_BUF_SIZE__nominalBlockLength), sizeof(int32_t), tint, &in->nomb };
    in->opts[3] = (LV2_Options_Option){ LV2_OPTIONS_INSTANCE, 0, urid_map(NULL, LV2_PARAMETERS__sampleRate), sizeof(float), tfl, &in->frate };
    in->opts[4] = (LV2_Options_Option){ LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, NULL };
    in->f_map = (LV2_Feature){ LV2_URID__map, &in->map };
    in->f_unmap = (LV2_Feature){ LV2_URID__unmap, &in->unmap };
    in->f_opts = (LV2_Feature){ LV2_OPTIONS__options, in->opts };
    in->f_bounded = (LV2_Feature){ LV2_BUF_SIZE__boundedBlockLength, NULL };
    in->f_log = (LV2_Feature){ LV2_LOG__log, &in->log };
    in->features[0] = &in->f_map; in->features[1] = &in->f_unmap; in->features[2] = &in->f_opts;
    in->features[3] = &in->f_bounded; in->features[4] = &in->f_log; in->features[5] = NULL;
    in->chunk = urid_map(NULL, LV2_ATOM__Chunk); in->sequence = urid_map(NULL, LV2_ATOM__Sequence);
    const LilvNode *lib = lilv_plugin_get_library_uri(p);
    char *lp = lib ? lilv_file_uri_parse(lilv_node_as_uri(lib), NULL) : NULL;
    if (lp) { if (!dlopen(lp, RTLD_NOW | RTLD_NODELETE)) { } lilv_free(lp); }
    in->nli = (e->ins == 1 && e->outs == 1 && channels == 2) ? 2 : 1;
    for (int i = 0; i < in->nli; i++) {
        in->li[i] = lilv_plugin_instantiate(p, rate, in->features);
        if (!in->li[i]) {
            snprintf(err, errn, "the plugin could not be started at %d Hz", rate);
            in->nli = i;
            mm_lv2_free(in);
            return NULL;
        }
    }
    uint32_t n = lilv_plugin_get_num_ports(p);
    in->nports = (int)n;
    in->ctl = calloc(n ? n : 1, sizeof *in->ctl);
    in->ctl2 = calloc(n ? n : 1, sizeof *in->ctl2);
    in->kind = calloc(n ? n : 1, sizeof *in->kind);
    in->defs = calloc(n ? n : 1, sizeof *in->defs);
    in->atom_in = calloc(n ? n : 1, sizeof *in->atom_in);
    in->atom_out = calloc(n ? n : 1, sizeof *in->atom_out);
    float *mins = calloc(n ? n : 1, sizeof *mins), *maxs = calloc(n ? n : 1, sizeof *maxs), *defv = calloc(n ? n : 1, sizeof *defv);
    lilv_plugin_get_port_ranges_float(p, mins, maxs, defv);
    int ai = 0, ao = 0;
    for (uint32_t k = 0; k < n; k++) {
        const LilvPort *pt = lilv_plugin_get_port_by_index(p, k);
        int isin = lilv_port_is_a(p, pt, w->input), opt = lilv_port_has_property(p, pt, w->optional);
        for (int c = 0; c < in->nli; c++) {
            void *buf = NULL;
            if (lilv_port_is_a(p, pt, w->control)) {
                buf = isin || c == 0 ? &in->ctl[k] : &in->ctl2[k];
            } else if (lilv_port_is_a(p, pt, w->audio)) {
                if (lilv_port_has_property(p, pt, w->sidechain)) buf = isin ? in->silence : in->scratch;
                else if (isin) buf = in->in[ai < 2 ? (in->nli == 2 ? c : ai) : 0];
                else buf = in->out[ao < 2 ? (in->nli == 2 ? c : ao) : 0];
            } else if (lilv_port_is_a(p, pt, w->atom)) {
                if (c == 0) {
                    LV2_Atom_Sequence *s = calloc(1, ATOM_CAP);
                    if (isin) in->atom_in[in->natom_in++] = s; else in->atom_out[in->natom_out++] = s;
                }
                buf = isin ? in->atom_in[in->natom_in - 1] : in->atom_out[in->natom_out - 1];
            } else if (lilv_port_is_a(p, pt, w->cv)) {
                buf = opt ? NULL : isin ? in->silence : in->scratch;
            }
            lilv_instance_connect_port(in->li[c], k, buf);
        }
        if (lilv_port_is_a(p, pt, w->audio) && !lilv_port_has_property(p, pt, w->sidechain)) { if (isin) ai++; else ao++; }
        if (lilv_port_is_a(p, pt, w->control)) {
            in->kind[k] = isin ? 1 : 2;
            float d = defv[k] == defv[k] ? defv[k] : (mins[k] == mins[k] ? mins[k] : 0);
            if (mins[k] == mins[k] && d < mins[k]) d = mins[k];
            if (maxs[k] == maxs[k] && d > maxs[k]) d = maxs[k];
            if (lilv_port_has_property(p, pt, w->srate) && defv[k] == defv[k]) d = defv[k] * (float)rate;
            in->ctl[k] = in->defs[k] = d;
        }
    }
    free(mins); free(maxs); free(defv);
    for (int c = 0; c < in->nli; c++) lilv_instance_activate(in->li[c]);
    in->active = 1;
    return in;
}
int mm_lv2_bad(const mm_lv2_inst *in) { return in ? in->bad : 0; }
void mm_lv2_reset(mm_lv2_inst *in)
{
    if (!in) return;
    for (int c = 0; c < in->nli; c++) { lilv_instance_deactivate(in->li[c]); lilv_instance_activate(in->li[c]); }
}
static void atoms_prepare(mm_lv2_inst *in)
{
    for (int i = 0; i < in->natom_in; i++) {
        in->atom_in[i]->atom.size = sizeof(LV2_Atom_Sequence_Body);
        in->atom_in[i]->atom.type = in->sequence;
        in->atom_in[i]->body.unit = 0; in->atom_in[i]->body.pad = 0;
    }
    for (int i = 0; i < in->natom_out; i++) {
        in->atom_out[i]->atom.size = ATOM_CAP - sizeof(LV2_Atom);
        in->atom_out[i]->atom.type = in->chunk;
    }
}
static inline float s2f(int16_t s) { return (float)s * (1.0f / 32768.0f); }
static inline int16_t f2s(float f)
{
    if (!(f == f)) return 0;
    long v = lrintf(f * 32768.0f);
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}
void mm_lv2_run(mm_lv2_inst *in, int16_t *buf, long frames, int channels)
{
    if (!in || channels != in->channels) return;
    while (frames > 0) {
        int n = frames > BLOCK ? BLOCK : (int)frames;
        if (channels == 2) {
            if (in->ins == 1 && in->nli == 1) {
                for (int i = 0; i < n; i++) in->in[0][i] = (s2f(buf[2 * i]) + s2f(buf[2 * i + 1])) * 0.5f;
            } else
                for (int i = 0; i < n; i++) { in->in[0][i] = s2f(buf[2 * i]); in->in[1][i] = s2f(buf[2 * i + 1]); }
        } else {
            for (int i = 0; i < n; i++) in->in[0][i] = in->in[1][i] = s2f(buf[i]);
        }
        atoms_prepare(in);
        for (int c = 0; c < in->nli; c++) lilv_instance_run(in->li[c], (uint32_t)n);
        int stereo_out = in->outs == 2 || in->nli == 2, bad = 0;
        for (int i = 0; i < n && !bad; i++)
            if (!isfinite(in->out[0][i]) || (stereo_out && !isfinite(in->out[1][i]))) bad = 1;
        if (bad) {
            if (!in->bad++) mm_lv2_reset(in);
            buf += (long)n * channels;
            frames -= n;
            continue;
        }
        if (channels == 2) {
            for (int i = 0; i < n; i++) {
                buf[2 * i] = f2s(in->out[0][i]);
                buf[2 * i + 1] = f2s(stereo_out ? in->out[1][i] : in->out[0][i]);
            }
        } else {
            for (int i = 0; i < n; i++) buf[i] = f2s(stereo_out ? (in->out[0][i] + in->out[1][i]) * 0.5f : in->out[0][i]);
        }
        buf += (long)n * channels;
        frames -= n;
    }
}
#endif
