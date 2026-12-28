#include "ini.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
typedef struct { char *sec, *key, *val; } entry;
struct mm_ini { entry *e; int n, cap; char **secs; int nsec; };
static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}
static mm_ini *parse(FILE *f);
mm_ini *mm_ini_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    return parse(f);
}
mm_ini *mm_ini_parse(const char *text, size_t n)
{
    if (!text || !n) return NULL;
    FILE *f = fmemopen((void *)text, n, "rb");
    if (!f) return NULL;
    return parse(f);
}
static mm_ini *parse(FILE *f)
{
    mm_ini *ini = calloc(1, sizeof *ini);
    char line[4096], *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        if (!*s || *s == '#' || *s == ';') continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (!e) continue;
            *e = 0;
            cur = strdup(trim(s + 1));
            ini->secs = realloc(ini->secs, sizeof(char *) * (ini->nsec + 1));
            ini->secs[ini->nsec++] = cur;
            continue;
        }
        char *eq = strchr(s, '=');
        if (!cur || !eq) continue;
        *eq = 0;
        char *k = trim(s), *v = trim(eq + 1);
        size_t vl = strlen(v);
        if (vl >= 2 && v[0] == '"' && v[vl - 1] == '"') { v[vl - 1] = 0; v++; }
        if (ini->n == ini->cap) {
            ini->cap = ini->cap ? ini->cap * 2 : 128;
            ini->e = realloc(ini->e, sizeof(entry) * ini->cap);
        }
        ini->e[ini->n++] = (entry){ cur, strdup(k), strdup(v) };
    }
    fclose(f);
    return ini;
}
void mm_ini_free(mm_ini *ini)
{
    if (!ini) return;
    for (int i = 0; i < ini->n; i++) { free(ini->e[i].key); free(ini->e[i].val); }
    for (int i = 0; i < ini->nsec; i++) free(ini->secs[i]);
    free(ini->e); free(ini->secs); free(ini);
}
const char *mm_ini_get(const mm_ini *ini, const char *sec, const char *key)
{
    if (!ini) return NULL;
    for (int i = 0; i < ini->n; i++)
        if (!strcasecmp(ini->e[i].sec, sec) && !strcasecmp(ini->e[i].key, key))
            return ini->e[i].val;
    return NULL;
}
int mm_ini_int(const mm_ini *ini, const char *sec, const char *key, int def)
{
    const char *v = mm_ini_get(ini, sec, key);
    return v && *v ? atoi(v) : def;
}
int mm_ini_ints(const mm_ini *ini, const char *sec, const char *key, int *out, int n)
{
    const char *v = mm_ini_get(ini, sec, key);
    if (!v) return 0;
    int k = 0;
    while (*v && k < n) {
        char *end;
        long x = strtol(v, &end, 10);
        if (end == v) { v++; continue; }
        out[k++] = (int)x;
        v = end;
    }
    return k;
}
int mm_ini_has_section(const mm_ini *ini, const char *sec)
{
    for (int i = 0; ini && i < ini->nsec; i++)
        if (!strcasecmp(ini->secs[i], sec)) return 1;
    return 0;
}
