#define _GNU_SOURCE
#include "mbinfo.h"
#include "mbsched.h"
#include "http.h"
#include "json.h"
#include "mbz.h"
#include "../version.h"
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static const char *kind_dir[MM_MBI_KINDS] = { "search", "artist", "release", "recording" };
#define QMAX 16
typedef struct { mm_mbi_kind k; char key[600]; int refresh; unsigned token; } job;
static job g_cur;
typedef struct { mm_mbi_kind k; char key[600]; unsigned token; mm_mbi_state st; char why[200]; } done_t;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static pthread_t g_thr;
static int g_run, g_efd = -1, g_running, g_requests, g_coalesced;
static char g_dir[1024], g_base[512], g_ua[400];
static job g_q[QMAX]; static int g_nq;
static done_t g_done[QMAX]; static int g_ndone;
static unsigned g_next = 1;
static uint64_t fnv(const char *s)
{
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; }
    return h;
}
static void path_of(mm_mbi_kind k, const char *key, char *out, size_t n)
{
    snprintf(out, n, "%s/%s/%016llx.mb", g_dir, kind_dir[k], (unsigned long long)fnv(key));
}
static void mkdirs(const char *p)
{
    char b[1200];
    snprintf(b, sizeof b, "%s", p);
    for (char *q = b + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(b, 0700); *q = '/'; }
    mkdir(b, 0700);
}
int mm_mbi_cached(mm_mbi_kind k, const char *key, char **json)
{
    if (json) *json = NULL;
    if (k >= MM_MBI_KINDS || !g_dir[0]) return 0;
    char p[1200];
    path_of(k, key, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = n > 0 && n < 64L << 20 ? malloc((size_t)n + 1) : NULL;
    int r = 0;
    if (b && fread(b, 1, (size_t)n, f) == (size_t)n) {
        b[n] = 0;
        char st[8] = ""; long t = 0;
        char *l1 = strchr(b, '\n'), *l2 = l1 ? strchr(l1 + 1, '\n') : NULL;
        if (l2 && sscanf(b, "MMJB-MB 1 %7s %ld", st, &t) == 2) {
            *l2 = 0;
            if (!strcmp(l1 + 1, key)) {
                if (!strcmp(st, "none")) r = MM_MBI_NONE;
                else if (!strcmp(st, "ok")) { r = MM_MBI_OK; if (json) { *json = strdup(l2 + 1); if (!*json) r = 0; } }
            }
        }
    }
    free(b);
    fclose(f);
    return r;
}
static void store(mm_mbi_kind k, const char *key, int state, const char *json, size_t n)
{
    char p[1200], d[1100], tmp[1300];
    snprintf(d, sizeof d, "%s/%s", g_dir, kind_dir[k]);
    mkdirs(d);
    path_of(k, key, p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    fprintf(f, "MMJB-MB 1 %s %ld\n%s\n", state == MM_MBI_OK ? "ok" : "none", (long)time(NULL), key);
    if (state == MM_MBI_OK && json) fwrite(json, 1, n, f);
    if (fclose(f) == 0) rename(tmp, p); else unlink(tmp);
}
int mm_mbi_clear(void)
{
    int n = 0;
    for (int k = 0; k < MM_MBI_KINDS; k++) {
        char d[1100];
        snprintf(d, sizeof d, "%s/%s", g_dir, kind_dir[k]);
        DIR *dd = opendir(d);
        struct dirent *e;
        while (dd && (e = readdir(dd))) {
            size_t l = strlen(e->d_name);
            if (l < 4 || strcmp(e->d_name + l - 3, ".mb")) continue;
            char p[1400];
            snprintf(p, sizeof p, "%s/%s", d, e->d_name);
            if (!unlink(p)) n++;
        }
        if (dd) closedir(dd);
    }
    return n;
}
static int same_ci(const char *a, size_t na, const char *b, size_t nb)
{
    while (na && isspace((unsigned char)*a)) { a++; na--; }
    while (na && isspace((unsigned char)a[na - 1])) na--;
    while (nb && isspace((unsigned char)*b)) { b++; nb--; }
    while (nb && isspace((unsigned char)b[nb - 1])) nb--;
    if (!na || na != nb) return 0;
    for (size_t i = 0; i < na; i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
    return 1;
}
void mm_mbi_search_title(const char *artist, const char *title, char *out, size_t n)
{
    snprintf(out, n, "%s", title ? title : "");
    size_t la = artist ? strlen(artist) : 0, lt = strlen(out);
    if (!la) return;
    static const char *sep[] = { " - ", " / " };
    for (int i = 0; i < 2; i++) {
        for (const char *p = out + lt; p > out; p--) {
            if (strncmp(p - 1, sep[i], 3)) continue;
            const char *tail = p + 2;
            if (p - 1 > out && same_ci(tail, strlen(tail), artist, la)) { out[p - 1 - out] = 0; goto trim; }
            break;
        }
        const char *q = strstr(out, sep[i]);
        if (q && q > out && q[3] && same_ci(out, (size_t)(q - out), artist, la)) { memmove(out, q + 3, strlen(q + 3) + 1); goto trim; }
    }
    return;
trim:
    lt = strlen(out);
    while (lt && isspace((unsigned char)out[lt - 1])) out[--lt] = 0;
    if (!lt) snprintf(out, n, "%s", title);
}
int mm_mbi_url(const char *base, mm_mbi_kind k, const char *key, char *out, size_t n)
{
    char e[2400];
    if (k == MM_MBI_SEARCH) {
        char a[600], t[600];
        const char *tab = strchr(key, '\t');
        if (!tab) return -1;
        snprintf(a, sizeof a, "%.*s", (int)(tab - key), key);
        snprintf(t, sizeof t, "%s", tab + 1);
        if (!t[0]) return -1;
        char qa[700], qt[700], lq[1500];
        mm_mb_quote(a, qa, sizeof qa); mm_mb_quote(t, qt, sizeof qt);
        if (a[0]) snprintf(lq, sizeof lq, "recording:\"%s\" AND artist:\"%s\"", qt, qa);
        else snprintf(lq, sizeof lq, "recording:\"%s\"", qt);
        mm_url_escape(lq, e, sizeof e);
        snprintf(out, n, "%s/recording?query=%s&limit=15&fmt=json", base, e);
        return 0;
    }
    if (!mm_mb_is_id(key)) return -1;
    static const char *inc[MM_MBI_KINDS] = { "", "release-groups+genres", "recordings+artist-credits+labels+release-groups",
                                             "artist-credits+releases+isrcs+genres" };
    snprintf(out, n, "%s/%s/%s?inc=%s&fmt=json", base, kind_dir[k], key, inc[k]);
    return 0;
}
static int usable(mm_mbi_kind k, const mm_http_resp *r, int *empty)
{
    *empty = 0;
    mm_json *j = r->body ? mm_json_parse(r->body, r->n) : NULL;
    int ok = 0;
    if (j && j->type == MM_JOBJ) {
        if (k == MM_MBI_SEARCH) {
            const mm_json *a = mm_json_get(j, "recordings");
            ok = a && a->type == MM_JARR;
            *empty = ok && mm_json_len(a) == 0;
        } else ok = mm_json_str(j, "id") && mm_mb_is_id(mm_json_str(j, "id"));
    }
    mm_json_free(j);
    return ok;
}
static const char *status_text(int s)
{
    switch (s) {
    case 400: return "Bad Request"; case 403: return "Forbidden"; case 404: return "Not Found";
    case 429: return "Too Many Requests"; case 500: return "Internal Server Error"; case 502: return "Bad Gateway";
    case 503: return "Service Unavailable"; case 504: return "Gateway Timeout"; default: return "";
    }
}
static void post_locked(const job *jb, mm_mbi_state st, const char *why)
{
    if (g_ndone == QMAX) memmove(g_done, g_done + 1, sizeof *g_done * (size_t)(--g_ndone));
    done_t *d = &g_done[g_ndone++];
    d->k = jb->k; d->token = jb->token; d->st = st;
    snprintf(d->why, sizeof d->why, "%s", why ? why : "");
    snprintf(d->key, sizeof d->key, "%s", jb->key);
    uint64_t one = 1;
    if (write(g_efd, &one, sizeof one) < 0) {}
}
static int stopping(void *u) { (void)u; pthread_mutex_lock(&g_mx); int r = !g_run; pthread_mutex_unlock(&g_mx); return r; }
#define MAX_TRIES 8
#define MAX_WAIT_S 900
static mm_mbi_state ask(const job *jb, char *why, size_t wn)
{
    char url[3000];
    why[0] = 0;
    if (mm_mbi_url(g_base, jb->k, jb->key, url, sizeof url)) { snprintf(why, wn, "nothing to ask"); return MM_MBI_ERROR; }
    time_t t0 = time(NULL);
    for (int attempt = 1, busy = 0;;) {
        mm_http_resp r;
        long left = MAX_WAIT_S - (long)(time(NULL) - t0);
        if (left < 0) left = 0;
        int cls = mm_mbs_get(url, "application/json", 8u << 20, (int)left, stopping, NULL, &r);
        int ov = cls == MM_MBS_TEMP && mm_mbs_is_overload(&r);
        if (cls != MM_MBS_HELD && cls != MM_MBS_CANCELLED) { pthread_mutex_lock(&g_mx); g_requests++; pthread_mutex_unlock(&g_mx); }
        int s = r.status;
        if (cls == MM_MBS_OK) {
            int empty;
            mm_mbi_state st = !usable(jb->k, &r, &empty) ? MM_MBI_ERROR : empty ? MM_MBI_NONE : MM_MBI_OK;
            if (st == MM_MBI_ERROR) snprintf(why, wn, "MusicBrainz's answer (%zu bytes, %.60s) is not the expected JSON", r.n, r.ctype[0] ? r.ctype : "no type");
            else store(jb->k, jb->key, st, r.body, r.n);
            mm_http_resp_free(&r);
            return st;
        }
        if (cls == MM_MBS_NOTFOUND) {
            mm_http_resp_free(&r);
            if (jb->k == MM_MBI_SEARCH) { snprintf(why, wn, "MusicBrainz answered %d %s", s, status_text(s)); return MM_MBI_ERROR; }
            store(jb->k, jb->key, MM_MBI_NONE, NULL, 0);
            return MM_MBI_NONE;
        }
        mm_http_resp_free(&r);
        if (cls == MM_MBS_CANCELLED) { snprintf(why, wn, "stopped"); return MM_MBI_OFFLINE; }
        if (cls == MM_MBS_BAD) { snprintf(why, wn, "MusicBrainz answered %d %s", s, status_text(s)); return MM_MBI_ERROR; }
        if (cls == MM_MBS_REFUSED) { snprintf(why, wn, "MusicBrainz refused the request (%d %s)", s, status_text(s)); return MM_MBI_ERROR; }
        char prob[200];
        mm_mbs_last_problem(prob, sizeof prob);
        if (cls == MM_MBS_BLOCKED) { snprintf(why, wn, "%s", prob); return MM_MBI_BLOCKED; }
        double hold = mm_mbs_hold_left();
        if (cls == MM_MBS_HELD) {
            char hw[200]; int asked = 0;
            int hk = mm_mbs_hold_reason(hw, sizeof hw, &asked);
            snprintf(why, wn, "%.150s; %s about %.0f minutes", hw[0] ? hw : "an earlier failure",
                     hk == MM_MBS_TEMP && asked ? "MusicBrainz asked to wait" : "the next try is in", hold / 60 + 0.5);
            return hk == MM_MBS_UNREACHED ? MM_MBI_OFFLINE : MM_MBI_BUSY;
        }
        char w[300];
        long after = (long)(time(NULL) - t0);
        if (ov) {
            if (++busy >= MM_MBS_OVERLOAD_TRIES || after + hold > MAX_WAIT_S) {
                snprintf(why, wn, "MusicBrainz stayed overloaded (%d refusals in %ld s)", busy, after);
                return MM_MBI_BUSY;
            }
            snprintf(w, sizeof w, "MusicBrainz is overloaded right now (not a limit on you); trying again in about %.0f s", hold < 1 ? 1.0 : hold + 0.5);
            pthread_mutex_lock(&g_mx);
            post_locked(jb, MM_MBI_WAITING, w);
            pthread_mutex_unlock(&g_mx);
            continue;
        }
        snprintf(why, wn, "%s", prob);
        if (attempt >= MAX_TRIES || after + hold > MAX_WAIT_S) return cls == MM_MBS_UNREACHED ? MM_MBI_OFFLINE : MM_MBI_BUSY;
        snprintf(w, sizeof w, "%s%.160s; trying again in about %.0f s (attempt %d of %d)",
                 cls == MM_MBS_UNREACHED ? "MusicBrainz could not be reached: " : "", why, hold + 0.5, attempt + 1, MAX_TRIES);
        pthread_mutex_lock(&g_mx);
        post_locked(jb, MM_MBI_WAITING, w);
        pthread_mutex_unlock(&g_mx);
        attempt++;
    }
}
static void *worker(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_mx);
    while (g_run) {
        if (!g_nq) { pthread_cond_wait(&g_cv, &g_mx); continue; }
        job jb = g_q[0];
        memmove(g_q, g_q + 1, sizeof *g_q * (size_t)(--g_nq));
        g_running = 1;
        g_cur = jb;
        pthread_mutex_unlock(&g_mx);
        mm_mbi_state st = 0;
        char why[200] = "";
        if (!jb.refresh) { int c = mm_mbi_cached(jb.k, jb.key, NULL); if (c) st = c; }
        if (!st) st = ask(&jb, why, sizeof why);
        pthread_mutex_lock(&g_mx);
        g_running = 0;
        post_locked(&jb, st, why);
    }
    pthread_mutex_unlock(&g_mx);
    return NULL;
}
int mm_mbi_start(const char *dir, const char *base)
{
    if (g_run) return g_efd;
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    snprintf(g_base, sizeof g_base, "%s", base);
    if (!g_ua[0]) snprintf(g_ua, sizeof g_ua, "MusicFireMatchbox/%s", MMJB_VERSION);
    g_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (g_efd < 0) return -1;
    g_run = 1;
    if (pthread_create(&g_thr, NULL, worker, NULL)) { g_run = 0; close(g_efd); g_efd = -1; return -1; }
    return g_efd;
}
void mm_mbi_set_user_agent(const char *ua)
{
    pthread_mutex_lock(&g_mx); snprintf(g_ua, sizeof g_ua, "%s", ua ? ua : ""); pthread_mutex_unlock(&g_mx);
    mm_mbs_set_user_agent(ua);
}
unsigned mm_mbi_fetch(mm_mbi_kind k, const char *key, int refresh)
{
    char u[3000];
    if (!g_run || k >= MM_MBI_KINDS || strlen(key) >= sizeof g_q[0].key || mm_mbi_url("", k, key, u, sizeof u)) return 0;
    unsigned t = 0;
    pthread_mutex_lock(&g_mx);
    for (int i = 0; i < g_nq; i++)
        if (g_q[i].k == k && !strcmp(g_q[i].key, key)) { g_q[i].refresh |= refresh; t = g_q[i].token; }
    if (!t && g_running && g_cur.k == k && !strcmp(g_cur.key, key)) { t = g_cur.token; g_coalesced++; }
    if (!t && g_nq < QMAX) {
        job *j = &g_q[g_nq++];
        j->k = k; j->refresh = refresh; j->token = t = g_next++;
        snprintf(j->key, sizeof j->key, "%s", key);
        pthread_cond_signal(&g_cv);
    }
    pthread_mutex_unlock(&g_mx);
    return t;
}
int mm_mbi_take_why(unsigned *token, mm_mbi_kind *k, char *key, size_t kn, mm_mbi_state *st, char *why, size_t wn)
{
    uint64_t v;
    if (g_efd >= 0 && read(g_efd, &v, sizeof v) < 0) {}
    pthread_mutex_lock(&g_mx);
    int r = 0;
    if (g_ndone) {
        done_t d = g_done[0];
        memmove(g_done, g_done + 1, sizeof *g_done * (size_t)(--g_ndone));
        *token = d.token; *k = d.k; *st = d.st;
        if (why && wn) snprintf(why, wn, "%s", d.why);
        snprintf(key, kn, "%s", d.key);
        r = 1;
        if (g_ndone) { uint64_t one = 1; if (write(g_efd, &one, sizeof one) < 0) {} }
    }
    pthread_mutex_unlock(&g_mx);
    return r;
}
