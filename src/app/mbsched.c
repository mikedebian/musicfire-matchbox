#define _GNU_SOURCE
#include "mbsched.h"
#include "../version.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static mm_mbs_cfg g_cfg;
static int g_cfg_set;
static char g_ua[400];
static double g_end;
static double g_hold;
static int g_busy, g_fails, g_sent, g_inflight, g_maxin;
static char g_problem[200];
static char g_hold_why[200];
static int g_hold_kind, g_hold_asked;
static unsigned g_seed;
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void init_once(void)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&g_cv, &a);
    pthread_condattr_destroy(&a);
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    g_seed = (unsigned)t.tv_nsec ^ (unsigned)getpid();
}
void mm_mbs_defaults(mm_mbs_cfg *c)
{
    c->spacing_ms = 1100;
    c->base_ms = 2000;
    c->cap_ms = 300000;
    c->challenge_ms = 600000;
    c->retry_after_cap_s = 3600;
    c->jitter = 0.25;
    c->timeout_s = 20;
}
static void ensure(void)
{
    pthread_once(&g_once, init_once);
    if (!g_cfg_set) { mm_mbs_defaults(&g_cfg); g_cfg_set = 1; }
}
void mm_mbs_configure(const mm_mbs_cfg *c)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    g_cfg = *c; g_cfg_set = 1;
    if (g_cfg.jitter < 0) g_cfg.jitter = 0;
    if (g_cfg.jitter > 0.9) g_cfg.jitter = 0.9;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mx);
}
void mm_mbs_get_config(mm_mbs_cfg *c)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    ensure();
    *c = g_cfg;
    pthread_mutex_unlock(&g_mx);
}
void mm_mbs_set_user_agent(const char *ua)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    snprintf(g_ua, sizeof g_ua, "%s", ua ? ua : "");
    pthread_mutex_unlock(&g_mx);
}
void mm_mbs_make_user_agent(const char *contact, char *out, size_t n)
{
    char c[256];
    size_t k = 0;
    for (const unsigned char *s = (const unsigned char *)(contact ? contact : ""); *s && k + 1 < sizeof c; s++)
        if (*s > 0x20 && *s < 0x7f && *s != '(' && *s != ')' && *s != '"' && *s != '\\') c[k++] = (char)*s;
    c[k] = 0;
    if (!c[0] && MMJB_CONTACT_URL[0]) snprintf(c, sizeof c, "%s", MMJB_CONTACT_URL);
    if (c[0]) snprintf(out, n, "%s/%s ( %s )", MM_MBS_UA_NAME, MMJB_VERSION, c);
    else snprintf(out, n, "%s/%s", MM_MBS_UA_NAME, MMJB_VERSION);
}
long mm_mbs_backoff_ms(const mm_mbs_cfg *c, int n, double r)
{
    if (n < 1) n = 1;
    double d = c->base_ms;
    for (int i = 1; i < n && d < c->cap_ms; i++) d *= 2;
    if (d > c->cap_ms) d = c->cap_ms;
    double u = 1 + c->jitter * (2 * r - 1);
    return (long)(d * u);
}
static int is_page(const mm_http_resp *r)
{
    if (!strncasecmp(r->ctype, "text/html", 9) || !strncasecmp(r->ctype, "application/xhtml", 17)) return 1;
    const char *b = r->body;
    if (!b) return 0;
    while (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n' || (unsigned char)*b == 0xef || (unsigned char)*b == 0xbb || (unsigned char)*b == 0xbf) b++;
    return !strncasecmp(b, "<!doctype html", 14) || !strncasecmp(b, "<html", 5);
}
static int is_check(const mm_http_resp *r)
{
    static const char *const mark[] = { "Verifying your browser", "Making sure you", "not a bot", "anubis",
                                        "cf-chl", "challenge-platform", "Just a moment...", NULL };
    if (!r->body || !is_page(r)) return 0;
    for (int i = 0; mark[i]; i++) if (strcasestr(r->body, mark[i])) return 1;
    return 0;
}
int mm_mbs_classify(const mm_http_resp *r)
{
    int s = r->status;
    if (!s) {
        if (r->err == MM_HTTP_E_TOOBIG) return MM_MBS_BAD;
        return mm_http_failure_blocked(r) ? MM_MBS_BLOCKED : MM_MBS_UNREACHED;
    }
    if (s >= 200 && s < 300) return is_page(r) ? MM_MBS_CHALLENGE : MM_MBS_OK;
    if (is_check(r)) return MM_MBS_CHALLENGE;
    if (s == 404 || s == 410) return MM_MBS_NOTFOUND;
    if (s == 401 || s == 403 || s == 407) return MM_MBS_REFUSED;
    if (s == 429 || s >= 500) return MM_MBS_TEMP;
    if (s >= 300 && s < 400) return MM_MBS_TEMP;
    return MM_MBS_BAD;
}
static const char *reason(int s) { return mm_http_reason(s); }
void mm_mbs_describe(const mm_http_resp *r, int cls, char *out, size_t n)
{
    char ra[40] = "", zn[80] = "", st[64];
    if (r->retry_after_s >= 0) snprintf(ra, sizeof ra, ", Retry-After %ld s", r->retry_after_s);
    if (r->rl_zone[0]) snprintf(zn, sizeof zn, ", limit zone %.47s", r->rl_zone);
    snprintf(st, sizeof st, "%d%s%s", r->status ? r->status : r->proxy_status, reason(r->status ? r->status : r->proxy_status)[0] ? " " : "",
             reason(r->status ? r->status : r->proxy_status));
    if (r->status) {
        if (cls == MM_MBS_TEMP && mm_mbs_is_overload(r)) snprintf(out, n, "MusicBrainz answered %s%s: the whole site is overloaded%s", st, zn, ra);
        else if (cls == MM_MBS_CHALLENGE) snprintf(out, n, "MusicBrainz sent a web page instead of data (HTTP %d%s)", r->status, is_check(r) ? ", a browser check" : "");
        else snprintf(out, n, "MusicBrainz answered %s%s%s", st, zn, ra);
        return;
    }
    mm_http_describe_failure(r, "MusicBrainz", out, n);
}
static void fail_locked(int cls, long retry_after_s)
{
    g_fails++;
    double r = (double)rand_r(&g_seed) / ((double)RAND_MAX + 1);
    double h = mm_mbs_backoff_ms(&g_cfg, g_fails, r) / 1000.0;
    if (cls == MM_MBS_CHALLENGE && h < g_cfg.challenge_ms / 1000.0) h = g_cfg.challenge_ms / 1000.0;
    if (retry_after_s >= 0) {
        long ra = retry_after_s > g_cfg.retry_after_cap_s ? g_cfg.retry_after_cap_s : retry_after_s;
        if (ra > h) h = (double)ra;
    }
    double until = now_s() + h;
    if (until > g_hold) g_hold = until;
}
int mm_mbs_is_overload(const mm_http_resp *r)
{
    if (r->status != 503 || !r->rl_zone[0]) return 0;
    size_t n = strlen(r->rl_zone);
    return !strcasecmp(r->rl_zone, "global") || (n > 7 && !strcasecmp(r->rl_zone + n - 7, "/global"));
}
static void overload_locked(long retry_after_s)
{
    double ra = retry_after_s < 0 ? 1.0 : retry_after_s > g_cfg.retry_after_cap_s ? (double)g_cfg.retry_after_cap_s : (double)retry_after_s;
    double r = (double)rand_r(&g_seed) / ((double)RAND_MAX + 1);
    double until = now_s() + ra * (1 + 0.5 * r);
    if (until > g_hold) g_hold = until;
}
static void ok_locked(void) { g_fails = 0; g_hold = 0; g_problem[0] = 0; g_hold_why[0] = 0; g_hold_kind = 0; g_hold_asked = 0; }
static void hold_why_locked(int kind, int asked)
{
    snprintf(g_hold_why, sizeof g_hold_why, "%s", g_problem);
    g_hold_kind = kind; g_hold_asked = asked;
}
int mm_mbs_hold_reason(char *out, size_t n, int *server_asked)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    int k = g_hold > now_s() ? g_hold_kind : 0;
    snprintf(out, n, "%s", k ? g_hold_why : "");
    if (server_asked) *server_asked = k ? g_hold_asked : 0;
    pthread_mutex_unlock(&g_mx);
    return k;
}
int mm_mbs_get(const char *url, const char *accept, size_t max, int max_wait_s,
               int (*cancel)(void *), void *cu, mm_http_resp *r)
{
    memset(r, 0, sizeof *r);
    r->retry_after_s = -1;
    r->rl_limit = r->rl_remaining = r->rl_reset = -1;
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    ensure();
    double started = now_s();
    for (;;) {
        if (cancel && cancel(cu)) { pthread_mutex_unlock(&g_mx); return MM_MBS_CANCELLED; }
        double t = now_s();
        double hold = g_hold - t;
        if (hold > 0 && t + hold > started + max_wait_s + g_cfg.spacing_ms / 1000.0) { pthread_mutex_unlock(&g_mx); return MM_MBS_HELD; }
        double next = g_end + g_cfg.spacing_ms / 1000.0;
        if (g_hold > next) next = g_hold;
        if (!g_busy && next <= t) break;
        double w = g_busy ? 0.1 : next - t;
        if (w > 0.1) w = 0.1;
        struct timespec dl;
        clock_gettime(CLOCK_MONOTONIC, &dl);
        long ns = dl.tv_nsec + (long)(w * 1e9);
        dl.tv_sec += ns / 1000000000L; dl.tv_nsec = ns % 1000000000L;
        pthread_cond_timedwait(&g_cv, &g_mx, &dl);
    }
    g_busy = 1;
    g_sent++;
    if (++g_inflight > g_maxin) g_maxin = g_inflight;
    char ua[400];
    snprintf(ua, sizeof ua, "%s", g_ua);
    int timeout = g_cfg.timeout_s;
    pthread_mutex_unlock(&g_mx);
    mm_http_fetch_c(url, ua[0] ? ua : NULL, accept, timeout, max, cancel, cu, r);
    int cls = r->err == MM_HTTP_E_CANCELLED ? MM_MBS_CANCELLED : mm_mbs_classify(r);
    pthread_mutex_lock(&g_mx);
    g_inflight--;
    g_busy = 0;
    g_end = now_s();
    if (cls == MM_MBS_CANCELLED) {
        pthread_cond_broadcast(&g_cv);
        pthread_mutex_unlock(&g_mx);
        return cls;
    }
    if (cls != MM_MBS_OK && cls != MM_MBS_NOTFOUND) mm_mbs_describe(r, cls, g_problem, sizeof g_problem);
    if (cls == MM_MBS_TEMP && mm_mbs_is_overload(r)) {
        overload_locked(r->retry_after_s);
        hold_why_locked(MM_MBS_TEMP, r->retry_after_s >= 0);
    } else if (cls == MM_MBS_TEMP || cls == MM_MBS_CHALLENGE || cls == MM_MBS_UNREACHED) {
        fail_locked(cls == MM_MBS_UNREACHED ? MM_MBS_TEMP : cls, r->retry_after_s);
        hold_why_locked(cls, r->retry_after_s >= 0);
    } else if (cls == MM_MBS_OK || cls == MM_MBS_NOTFOUND) ok_locked();
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mx);
    return cls;
}
void mm_mbs_unusable(void)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    ensure();
    fail_locked(MM_MBS_TEMP, -1);
    snprintf(g_problem, sizeof g_problem, "MusicBrainz's answer is not the data asked for");
    hold_why_locked(MM_MBS_TEMP, 0);
    pthread_mutex_unlock(&g_mx);
}
double mm_mbs_hold_left(void)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    double l = g_hold - now_s();
    pthread_mutex_unlock(&g_mx);
    return l > 0 ? l : 0;
}
void mm_mbs_last_problem(char *out, size_t n)
{
    pthread_once(&g_once, init_once);
    pthread_mutex_lock(&g_mx);
    snprintf(out, n, "%s", g_problem);
    pthread_mutex_unlock(&g_mx);
}
