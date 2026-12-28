#define _GNU_SOURCE
#include "autodj.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static void trimmed(const char *s, size_t n, const char **b, size_t *len)
{
    while (n && isspace((unsigned char)*s)) { s++; n--; }
    while (n && isspace((unsigned char)s[n - 1])) n--;
    *b = s; *len = n;
}
static int each_value(int field, const char *v, int (*f)(const char *s, size_t n, void *u), void *u)
{
    if (!v) return 0;
    for (;;) {
        const char *semi = field == MM_ADJ_SITUATION ? strchr(v, ';') : NULL;
        size_t n = semi ? (size_t)(semi - v) : strlen(v);
        const char *b; size_t len;
        trimmed(v, n, &b, &len);
        if (len && f(b, len, u)) return 1;
        if (!semi) return 0;
        v = semi + 1;
    }
}
static int ieq(const char *a, size_t an, const char *b) { return strlen(b) == an && !strncasecmp(a, b, an); }
static int add_value(const char *s, size_t n, void *u)
{
    mm_adj_list *l = u;
    for (int i = 0; i < l->n; i++) if (ieq(s, n, l->s[i])) return 0;
    char **ns = realloc(l->s, (size_t)(l->n + 1) * sizeof *ns);
    if (!ns) return 1;
    l->s = ns;
    l->s[l->n] = strndup(s, n);
    if (l->s[l->n]) l->n++;
    return 0;
}
static int cmp_ci(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
int mm_adj_values(const mm_adj_track *t, int n, int field, mm_adj_list *out)
{
    out->s = NULL; out->n = 0;
    if (field < 0 || field >= MM_ADJ_NFIELDS) return -1;
    for (int i = 0; i < n; i++) each_value(field, t[i].v[field], add_value, out);
    if (out->n > 1) qsort(out->s, (size_t)out->n, sizeof *out->s, cmp_ci);
    return 0;
}
void mm_adj_list_free(mm_adj_list *l)
{
    for (int i = 0; i < l->n; i++) free(l->s[i]);
    free(l->s);
    l->s = NULL; l->n = 0;
}
static int is_selected(const char *s, size_t n, void *u)
{
    const mm_adj_crit *c = u;
    for (int i = 0; i < c->nsel; i++) if (c->sel[i] && ieq(s, n, c->sel[i])) return 1;
    return 0;
}
int mm_adj_matches(const mm_adj_track *t, const mm_adj_crit *c)
{
    if (c->field < 0 || c->field >= MM_ADJ_NFIELDS) return 0;
    return each_value(c->field, t->v[c->field], is_selected, (void *)c);
}
int mm_adj_match(const mm_adj_track *t, int n, const mm_adj_crit c[3], int *out)
{
    int k = 0;
    if (!c[0].nsel) return 0;
    for (int i = 0; i < n; i++)
        if (mm_adj_matches(&t[i], &c[0])) out[k++] = i;
    for (int ci = 1; ci < 3 && c[ci].on && c[ci].nsel; ci++) {
        int m = 0;
        for (int j = 0; j < k; j++) {
            int hit = mm_adj_matches(&t[out[j]], &c[ci]);
            if (c[ci].and_not ? !hit : hit) out[m++] = out[j];
        }
        k = m;
    }
    return k;
}
void mm_adj_shuffle(int *a, int n, unsigned *seed)
{
    for (int i = 1; i < n; i++) {
        int j = rand_r(seed) % (i + 1);
        int x = a[i]; a[i] = a[j]; a[j] = x;
    }
}
int mm_adj_query(const mm_adj_track *t, int n, const mm_adj_crit c[3], double hours, unsigned *seed,
                 int *out, long long *total_ms)
{
    *total_ms = 0;
    int k = mm_adj_match(t, n, c, out);
    long long limit = hours > 0 ? (long long)(hours * 3600000.0) : 0;
    if (limit > 0) {
        mm_adj_shuffle(out, k, seed);
        int m = 0;
        long long sum = 0;
        for (int i = 0; i < k; i++) {
            long long ms = t[out[i]].ms > 0 ? t[out[i]].ms : 0;
            if (sum + ms > limit) break;
            sum += ms;
            out[m++] = out[i];
        }
        k = m;
    }
    for (int i = 0; i < k; i++) *total_ms += t[out[i]].ms > 0 ? t[out[i]].ms : 0;
    mm_adj_shuffle(out, k, seed);
    return k;
}
