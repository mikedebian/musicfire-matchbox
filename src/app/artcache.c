#define _GNU_SOURCE
#include "artcache.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
typedef struct { char *key; mm_ident v; } ident_e;
typedef struct { char *key; mm_artobj v; } art_e;
typedef struct { long until, since; int fails, why; unsigned ua; } svc_e;
static char g_dir[1024], g_ver[24];
static ident_e *g_id; static int g_nid, g_id_lines;
static art_e *g_art; static int g_nart, g_art_lines;
static svc_e g_svc[MM_SVC_N];
static long (*g_clock)(void);
static const char *svc_name[MM_SVC_N] = { "musicbrainz", "coverartarchive" };
long mm_ac_now(void) { return g_clock ? g_clock() : (long)time(NULL); }
unsigned mm_ac_hash(const char *s)
{
    unsigned h = 2166136261u;
    for (; s && *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
    return h;
}
static void mkdirs(const char *dir)
{
    char p[1100];
    snprintf(p, sizeof p, "%s", dir);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}
static void clean(char *d, size_t n, const char *s)
{
    size_t k = 0;
    for (; s && *s && k + 1 < n; s++) d[k++] = (*s == '\t' || *s == '\n' || *s == '\r') ? ' ' : *s;
    d[k] = 0;
}
static void path(char *out, size_t n, const char *name) { snprintf(out, n, "%s/%s", g_dir, name); }
static ident_e *id_find(const char *key)
{
    for (int i = 0; i < g_nid; i++) if (!strcmp(g_id[i].key, key)) return &g_id[i];
    return NULL;
}
static ident_e *id_slot(const char *key)
{
    ident_e *e = id_find(key);
    if (e) return e;
    ident_e *n = realloc(g_id, (size_t)(g_nid + 1) * sizeof *n);
    if (!n) return NULL;
    g_id = n; e = &g_id[g_nid++];
    memset(e, 0, sizeof *e);
    e->key = strdup(key);
    return e;
}
static const char *id_state_name(int s) { return s == MM_ID_OK ? "ok" : s == MM_ID_UNKNOWN ? "unknown" : "bad"; }
static int id_state_of(const char *s) { return !strcmp(s, "ok") ? MM_ID_OK : !strcmp(s, "unknown") ? MM_ID_UNKNOWN : !strcmp(s, "bad") ? MM_ID_BAD : 0; }
static void id_line(FILE *f, const ident_e *e)
{
    fprintf(f, "%s\t%s\t%s\t%s\t%d\t%ld\t%s\n", e->key, id_state_name(e->v.state), e->v.release[0] ? e->v.release : "-",
            e->v.group[0] ? e->v.group : "-", e->v.front, e->v.t, e->v.ver[0] ? e->v.ver : "-");
}
static art_e *art_find(const char *key)
{
    for (int i = 0; i < g_nart; i++) if (!strcmp(g_art[i].key, key)) return &g_art[i];
    return NULL;
}
static art_e *art_slot(const char *key)
{
    art_e *e = art_find(key);
    if (e) return e;
    art_e *n = realloc(g_art, (size_t)(g_nart + 1) * sizeof *n);
    if (!n) return NULL;
    g_art = n; e = &g_art[g_nart++];
    memset(e, 0, sizeof *e);
    e->key = strdup(key);
    return e;
}
static const char *ao_state_name(int s) { return s == MM_AO_IMG ? "img" : s == MM_AO_NOART ? "noart" : "bad"; }
static int ao_state_of(const char *s) { return !strcmp(s, "img") ? MM_AO_IMG : !strcmp(s, "noart") ? MM_AO_NOART : !strcmp(s, "bad") ? MM_AO_BAD : 0; }
static void art_line(FILE *f, const art_e *e)
{
    fprintf(f, "%s\t%s\t%s\t%ld\t%s\n", e->key, ao_state_name(e->v.state), e->v.file[0] ? e->v.file : "-", e->v.t,
            e->v.ver[0] ? e->v.ver : "-");
}
static char *field(char **p)
{
    char *s = *p;
    if (!s) return NULL;
    char *t = strchr(s, '\t');
    if (t) { *t = 0; *p = t + 1; } else { char *nl = strpbrk(s, "\r\n"); if (nl) *nl = 0; *p = NULL; }
    return s;
}
static const char *dash(const char *s) { return s && strcmp(s, "-") ? s : ""; }
static void load_ident(void)
{
    char p[1200], line[2048];
    path(p, sizeof p, "ident.tsv");
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *q = line, *k = field(&q), *st = field(&q), *rel = field(&q), *grp = field(&q), *fr = field(&q), *t = field(&q), *v = field(&q);
        if (!k || !st || !t || !id_state_of(st)) continue;
        g_id_lines++;
        ident_e *e = id_slot(k);
        if (!e) break;
        e->v.state = id_state_of(st);
        snprintf(e->v.release, sizeof e->v.release, "%s", dash(rel));
        snprintf(e->v.group, sizeof e->v.group, "%s", dash(grp));
        e->v.front = fr ? atoi(fr) : -1;
        e->v.t = atol(t);
        snprintf(e->v.ver, sizeof e->v.ver, "%s", dash(v));
    }
    fclose(f);
}
static void load_art(void)
{
    char p[1200], line[2048];
    path(p, sizeof p, "art.tsv");
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *q = line, *k = field(&q), *st = field(&q), *fi = field(&q), *t = field(&q), *v = field(&q);
        if (!k || !st || !t || !ao_state_of(st)) continue;
        g_art_lines++;
        art_e *e = art_slot(k);
        if (!e) break;
        e->v.state = ao_state_of(st);
        snprintf(e->v.file, sizeof e->v.file, "%s", dash(fi));
        e->v.t = atol(t);
        snprintf(e->v.ver, sizeof e->v.ver, "%s", dash(v));
    }
    fclose(f);
}
static void load_net(void)
{
    char p[1200], line[512];
    path(p, sizeof p, "network.tsv");
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *q = line, *n = field(&q), *u = field(&q), *fl = field(&q), *w = field(&q), *ua = field(&q), *si = field(&q);
        if (!n || !u || !fl || !w) continue;
        for (int s = 0; s < MM_SVC_N; s++)
            if (!strcmp(n, svc_name[s])) {
                g_svc[s].until = atol(u); g_svc[s].fails = atoi(fl); g_svc[s].why = atoi(w);
                g_svc[s].ua = ua ? (unsigned)strtoul(ua, NULL, 16) : 0;
                g_svc[s].since = si ? atol(si) : 0;
            }
    }
    fclose(f);
}
static void save_net(void)
{
    char p[1200], tmp[1300];
    mkdirs(g_dir);
    path(p, sizeof p, "network.tsv");
    snprintf(tmp, sizeof tmp, "%s.part", p);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    for (int s = 0; s < MM_SVC_N; s++)
        fprintf(f, "%s\t%ld\t%d\t%d\t%08x\t%ld\n", svc_name[s], g_svc[s].until, g_svc[s].fails, g_svc[s].why, g_svc[s].ua, g_svc[s].since);
    if (fclose(f) || rename(tmp, p)) unlink(tmp);
}
static void compact(const char *name, int ident)
{
    char p[1200], tmp[1300];
    path(p, sizeof p, name);
    snprintf(tmp, sizeof tmp, "%s.part", p);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    if (ident) for (int i = 0; i < g_nid; i++) id_line(f, &g_id[i]);
    else for (int i = 0; i < g_nart; i++) art_line(f, &g_art[i]);
    if (fclose(f) || rename(tmp, p)) unlink(tmp);
    if (ident) g_id_lines = g_nid; else g_art_lines = g_nart;
}
static void append_ident(const ident_e *e)
{
    char p[1200];
    mkdirs(g_dir);
    path(p, sizeof p, "ident.tsv");
    FILE *f = fopen(p, "a");
    if (f) { id_line(f, e); fclose(f); g_id_lines++; }
    if (g_id_lines > 2 * g_nid + 64) compact("ident.tsv", 1);
}
static void append_art(const art_e *e)
{
    char p[1200];
    mkdirs(g_dir);
    path(p, sizeof p, "art.tsv");
    FILE *f = fopen(p, "a");
    if (f) { art_line(f, e); fclose(f); g_art_lines++; }
    if (g_art_lines > 2 * g_nart + 64) compact("art.tsv", 0);
}
static void migrate_r14(void)
{
    char p[1200], ip[1200], line[2048];
    path(ip, sizeof ip, "ident.tsv");
    path(p, sizeof p, "index.tsv");
    if (!access(ip, F_OK)) return;
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *q = line, *k = field(&q), *st = field(&q), *fi = field(&q), *t = field(&q);
        if (!k || !st || !fi || !t) continue;
        ident_e *e = id_slot(k);
        if (!e) break;
        memset(&e->v, 0, sizeof e->v);
        e->v.t = atol(t); e->v.front = -1;
        snprintf(e->v.ver, sizeof e->v.ver, "r14");
        if (!strcmp(st, "img")) {
            const char *id = NULL; int grp = 0;
            if (!strncmp(fi, "release-group-", 14)) { id = fi + 14; grp = 1; }
            else if (!strncmp(fi, "release-", 8)) id = fi + 8;
            if (!id || strlen(id) < 36) continue;
            e->v.state = MM_ID_OK;
            snprintf(grp ? e->v.group : e->v.release, 37, "%.36s", id);
            char obj[64];
            snprintf(obj, sizeof obj, "%s:%.36s", grp ? "release-group" : "release", id);
            art_e *a = art_slot(obj);
            if (a) { a->v.state = MM_AO_IMG; snprintf(a->v.file, sizeof a->v.file, "%s", fi); a->v.t = e->v.t; snprintf(a->v.ver, sizeof a->v.ver, "r14"); }
        } else e->v.state = MM_ID_UNKNOWN;
    }
    fclose(f);
    mkdirs(g_dir);
    compact("ident.tsv", 1);
    compact("art.tsv", 0);
    char old[1300];
    snprintf(old, sizeof old, "%s/index-r14.tsv", g_dir);
    rename(p, old);
}
void mm_ac_open(const char *dir, const char *ver)
{
    mm_ac_close();
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    snprintf(g_ver, sizeof g_ver, "%s", ver ? ver : "");
    load_ident();
    load_art();
    load_net();
    migrate_r14();
    if (g_id_lines > 2 * g_nid + 64) compact("ident.tsv", 1);
    if (g_art_lines > 2 * g_nart + 64) compact("art.tsv", 0);
}
void mm_ac_close(void)
{
    for (int i = 0; i < g_nid; i++) free(g_id[i].key);
    for (int i = 0; i < g_nart; i++) free(g_art[i].key);
    free(g_id); free(g_art);
    g_id = NULL; g_art = NULL; g_nid = g_nart = g_id_lines = g_art_lines = 0;
    memset(g_svc, 0, sizeof g_svc);
}
static int fresh(int negative, int bad, long t, const char *ver)
{
    if (bad && strcmp(ver, g_ver)) return 0;
    if (negative || bad) {
        long age = mm_ac_now() - t;
        return age >= 0 && age < MM_AC_NEG_RETRY_S;
    }
    return 1;
}
int mm_ac_ident_get(const char *key, mm_ident *out)
{
    char k[600];
    clean(k, sizeof k, key);
    ident_e *e = id_find(k);
    memset(out, 0, sizeof *out);
    out->front = -1;
    if (!e) return MM_ID_NONE;
    if (!fresh(e->v.state == MM_ID_UNKNOWN, e->v.state == MM_ID_BAD, e->v.t, e->v.ver)) return MM_ID_NONE;
    *out = e->v;
    return e->v.state;
}
void mm_ac_ident_put(const char *key, int state, const char *release, const char *group, int front)
{
    char k[600];
    clean(k, sizeof k, key);
    ident_e *e = id_slot(k);
    if (!e) return;
    e->v.state = state;
    clean(e->v.release, sizeof e->v.release, release ? release : "");
    clean(e->v.group, sizeof e->v.group, group ? group : "");
    e->v.front = front;
    e->v.t = mm_ac_now();
    snprintf(e->v.ver, sizeof e->v.ver, "%s", g_ver);
    append_ident(e);
}
int mm_ac_art_get(const char *obj, mm_artobj *out)
{
    art_e *e = art_find(obj);
    memset(out, 0, sizeof *out);
    if (!e) return MM_AO_NONE;
    if (!fresh(e->v.state == MM_AO_NOART, e->v.state == MM_AO_BAD, e->v.t, e->v.ver)) return MM_AO_NONE;
    *out = e->v;
    return e->v.state;
}
void mm_ac_art_put(const char *obj, int state, const char *file)
{
    art_e *e = art_slot(obj);
    if (!e) return;
    e->v.state = state;
    clean(e->v.file, sizeof e->v.file, file ? file : "");
    e->v.t = mm_ac_now();
    snprintf(e->v.ver, sizeof e->v.ver, "%s", g_ver);
    append_art(e);
}
int mm_ac_group_release_art(const char *group, char *obj, size_t n)
{
    if (!group || !*group) return 0;
    for (int i = 0; i < g_nid; i++) {
        if (g_id[i].v.state != MM_ID_OK || strcmp(g_id[i].v.group, group) || !g_id[i].v.release[0]) continue;
        char o[64];
        snprintf(o, sizeof o, "release:%s", g_id[i].v.release);
        art_e *a = art_find(o);
        if (a && a->v.state == MM_AO_IMG) { snprintf(obj, n, "%s", o); return 1; }
    }
    return 0;
}
long mm_ac_hold_until(int svc, unsigned ua_hash)
{
    if (svc < 0 || svc >= MM_SVC_N) return 0;
    svc_e *s = &g_svc[svc];
    long now = mm_ac_now();
    if (s->until <= now) return 0;
    if (s->why == MM_FAIL_REFUSED && s->ua != ua_hash) return 0;
    if (now < s->since) { s->until = now + (s->until - s->since); s->since = now; save_net(); }
    return s->until;
}
void mm_ac_fail(int svc, int why, long retry_after_s, unsigned ua_hash)
{
    if (svc < 0 || svc >= MM_SVC_N) return;
    svc_e *s = &g_svc[svc];
    long now = mm_ac_now(), hold;
    s->fails++;
    if (why == MM_FAIL_REFUSED) hold = 24 * 3600;
    else hold = s->fails <= 1 ? 5 * 60 : s->fails == 2 ? 15 * 60 : 60 * 60;
    if (retry_after_s > hold) hold = retry_after_s > 30L * 24 * 3600 ? 30L * 24 * 3600 : retry_after_s;
    if (now + hold > s->until) s->until = now + hold;
    s->since = now;
    s->why = why;
    s->ua = ua_hash;
    save_net();
}
void mm_ac_success(int svc)
{
    if (svc < 0 || svc >= MM_SVC_N) return;
    if (!g_svc[svc].fails && !g_svc[svc].until) return;
    g_svc[svc].fails = 0; g_svc[svc].until = 0; g_svc[svc].why = 0; g_svc[svc].since = 0;
    save_net();
}
