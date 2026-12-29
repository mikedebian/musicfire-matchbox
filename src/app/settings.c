#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#define MM_SET_MAX 1024
typedef struct { char sec[64], key[64], val[1024]; } kv;
static kv store[MM_SET_MAX];
static int nstore, loaded;
static const char *g_file = "settings.ini";
void mm_settings_use_file(const char *name) { g_file = name; loaded = 0; nstore = 0; }
static void path(char *out, size_t n, int mkdirs)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    char dir[1024];
    if (x && *x) snprintf(dir, sizeof dir, "%s/mfmb", x);
    else snprintf(dir, sizeof dir, "%s/.config/mfmb", h ? h : ".");
    if (mkdirs) {
        char parent[1024];
        snprintf(parent, sizeof parent, "%s", dir);
        char *sl = strrchr(parent, '/');
        if (sl) { *sl = 0; mkdir(parent, 0755); }
        mkdir(dir, 0755);
    }
    snprintf(out, n, "%s/%s", dir, g_file);
}
static void load(void)
{
    if (loaded) return;
    loaded = 1;
    char p[1100], line[1200], sec[64] = "";
    path(p, sizeof p, 0);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f) && nstore < MM_SET_MAX) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') {
            char *e = strchr(line, ']');
            if (e) { *e = 0; snprintf(sec, sizeof sec, "%.63s", line + 1); }
            continue;
        }
        char *eq = strchr(line, '=');
        if (!eq || line[0] == ';' || line[0] == '#') continue;
        *eq = 0;
        kv *k = &store[nstore++];
        snprintf(k->sec, sizeof k->sec, "%s", sec);
        snprintf(k->key, sizeof k->key, "%.63s", line);
        snprintf(k->val, sizeof k->val, "%.1023s", eq + 1);
    }
    fclose(f);
}
static kv *find(const char *sec, const char *key)
{
    load();
    for (int i = 0; i < nstore; i++)
        if (!strcasecmp(store[i].sec, sec) && !strcasecmp(store[i].key, key)) return &store[i];
    return NULL;
}
int mm_settings_get_int(const char *sec, const char *key, int def)
{
    kv *k = find(sec, key);
    return k ? atoi(k->val) : def;
}
void mm_settings_set_int(const char *sec, const char *key, int v)
{
    kv *k = find(sec, key);
    if (!k) {
        if (nstore >= MM_SET_MAX) return;
        k = &store[nstore++];
        snprintf(k->sec, sizeof k->sec, "%s", sec);
        snprintf(k->key, sizeof k->key, "%s", key);
    }
    snprintf(k->val, sizeof k->val, "%d", v);
}
const char *mm_settings_get_str(const char *sec, const char *key)
{
    kv *k = find(sec, key);
    return k ? k->val : NULL;
}
void mm_settings_set_str(const char *sec, const char *key, const char *v)
{
    kv *k = find(sec, key);
    if (!k) {
        if (nstore >= MM_SET_MAX) return;
        k = &store[nstore++];
        snprintf(k->sec, sizeof k->sec, "%s", sec);
        snprintf(k->key, sizeof k->key, "%s", key);
    }
    snprintf(k->val, sizeof k->val, "%s", v);
}
void mm_settings_remove(const char *sec, const char *key)
{
    kv *k = find(sec, key);
    if (k) *k = store[--nstore];
}
int mm_settings_load_rect(const char *name, int rect[4])
{
    char key[96];
    static const int def[4] = { 60, 30, 0, 0 };
    for (int i = 0; i < 4; i++) {
        snprintf(key, sizeof key, "%s_%d", name, i);
        rect[i] = mm_settings_get_int("Windows", key, def[i]);
    }
    return !(rect[2] == 0 && rect[3] == 0);
}
void mm_settings_set_rect(const char *name, const int rect[4])
{
    char key[96];
    for (int i = 0; i < 4; i++) {
        snprintf(key, sizeof key, "%s_%d", name, i);
        mm_settings_set_int("Windows", key, rect[i]);
    }
}
int mm_settings_save(void)
{
    load();
    char p[1100], tmp[1200];
    path(p, sizeof p, 1);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fprintf(f, "; MusicFire Matchbox - remembered state (registry equivalent)\n");
    const char *secs[64];
    int ns = 0;
    for (int i = 0; i < nstore; i++) {
        int seen = 0;
        for (int k = 0; k < ns; k++) if (!strcasecmp(secs[k], store[i].sec)) seen = 1;
        if (!seen) secs[ns++] = store[i].sec;
    }
    for (int s = 0; s < ns; s++) {
        fprintf(f, "[%s]\n", secs[s]);
        for (int i = 0; i < nstore; i++)
            if (!strcasecmp(store[i].sec, secs[s])) fprintf(f, "%s=%s\n", store[i].key, store[i].val);
    }
    if (fclose(f)) return -1;
    return rename(tmp, p);
}
