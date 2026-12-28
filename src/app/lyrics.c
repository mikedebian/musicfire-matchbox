#define _GNU_SOURCE
#include "lyrics.h"
#include "http.h"
#include "json.h"
#include "mbz.h"
#include "../version.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define MAXP 32
static mm_lyr_provider g_p[MAXP];
static int g_np, g_loaded;
static char g_cfg[1024], g_cache[1024];
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static pthread_t g_thr;
static int g_run, g_efd = -1;
static struct { int have, explicit_, provider; unsigned id; mm_lyr_query q; } g_req;
static unsigned g_next;
static mm_lyr_result g_res; static int g_have_res;
static struct { char id[24]; long until; int fails; double last; } g_hold[MAXP];
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void cp(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }
static void lrclib_defaults(mm_lyr_provider *p)
{
    memset(p, 0, sizeof *p);
    cp(p->id, sizeof p->id, "lrclib");
    cp(p->name, sizeof p->name, "LRCLIB");
    p->enabled = 1; p->builtin = 1;
    cp(p->method, sizeof p->method, "GET");
    cp(p->url, sizeof p->url, "https://lrclib.net");
    p->format = MM_LYR_FMT_JSON;
    p->rate_ms = 1000;
}
void mm_lyr_new_provider(mm_lyr_provider *p)
{
    memset(p, 0, sizeof *p);
    int n = 1;
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < g_np; i++) { char id[24]; snprintf(id, sizeof id, "p%d", n); if (!strcmp(g_p[i].id, id)) { n++; again = 1; } }
    }
    snprintf(p->id, sizeof p->id, "p%d", n);
    cp(p->name, sizeof p->name, "My lyrics provider");
    p->enabled = 1;
    cp(p->method, sizeof p->method, "GET");
    p->format = MM_LYR_FMT_JSON;
    p->rate_ms = 1000;
}
static void esc(FILE *f, const char *k, const char *v)
{
    fprintf(f, "%s=", k);
    for (; *v; v++) { if (*v == '\n') fputs("\\n", f); else if (*v == '\\') fputs("\\\\", f); else if (*v != '\r') fputc(*v, f); }
    fputc('\n', f);
}
static void unesc(char *d, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && *s != '\n' && k + 1 < n; s++) {
        if (*s == '\\' && s[1] == 'n') { d[k++] = '\n'; s++; }
        else if (*s == '\\' && s[1] == '\\') { d[k++] = '\\'; s++; }
        else if (*s != '\r') d[k++] = *s;
    }
    d[k] = 0;
}
static void load(void)
{
    if (g_loaded) return;
    g_loaded = 1;
    char p[1200], line[4096];
    snprintf(p, sizeof p, "%s/lyrics-providers.ini", g_cfg);
    FILE *f = fopen(p, "r");
    g_np = 0;
    if (!f) { lrclib_defaults(&g_p[g_np++]); return; }
    mm_lyr_provider *c = NULL;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "[provider", 9)) {
            if (g_np >= MAXP) break;
            c = &g_p[g_np++];
            memset(c, 0, sizeof *c);
            c->rate_ms = 1000;
            continue;
        }
        char *eq = strchr(line, '=');
        if (!c || !eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
#define S(name) if (!strcmp(k, #name)) { unesc(c->name, sizeof c->name, v); continue; }
#define I(name) if (!strcmp(k, #name)) { c->name = atoi(v); continue; }
        S(id) S(name) S(method) S(url) S(params) S(headers) S(body) S(auth_name) S(user) S(path) S(title_path) S(artist_path) S(duration_path)
        I(enabled) I(builtin) I(auth) I(format) I(rate_ms)
#undef S
#undef I
    }
    fclose(f);
    for (int i = 0; i < g_np; i++)
        if (g_p[i].builtin) { int en = g_p[i].enabled; lrclib_defaults(&g_p[i]); g_p[i].enabled = en; }
    if (!g_np) lrclib_defaults(&g_p[g_np++]);
}
int mm_lyr_save(void)
{
    char p[1200], tmp[1300];
    mkdir(g_cfg, 0755);
    snprintf(p, sizeof p, "%s/lyrics-providers.ini", g_cfg);
    snprintf(tmp, sizeof tmp, "%s.part", p);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fputs("# MusicFire Matchbox: lyrics providers, tried in this order.\n# Secrets are kept in the system keyring, not here.\n", f);
    pthread_mutex_lock(&g_mx);
    for (int i = 0; i < g_np; i++) {
        const mm_lyr_provider *c = &g_p[i];
        fprintf(f, "[provider%d]\n", i + 1);
        esc(f, "id", c->id); esc(f, "name", c->name);
        fprintf(f, "enabled=%d\nbuiltin=%d\nauth=%d\nformat=%d\nrate_ms=%d\n", c->enabled, c->builtin, c->auth, c->format, c->rate_ms);
        if (c->builtin) continue;
        esc(f, "method", c->method); esc(f, "url", c->url); esc(f, "params", c->params); esc(f, "headers", c->headers);
        esc(f, "body", c->body); esc(f, "auth_name", c->auth_name); esc(f, "user", c->user); esc(f, "path", c->path);
        esc(f, "title_path", c->title_path); esc(f, "artist_path", c->artist_path); esc(f, "duration_path", c->duration_path);
    }
    pthread_mutex_unlock(&g_mx);
    chmod(tmp, 0600);
    if (fclose(f) || rename(tmp, p)) { unlink(tmp); return -1; }
    return 0;
}
int mm_lyr_count(void) { load(); return g_np; }
const mm_lyr_provider *mm_lyr_get(int i) { load(); return i >= 0 && i < g_np ? &g_p[i] : NULL; }
int mm_lyr_set(int i, const mm_lyr_provider *p)
{
    load();
    if (i < 0 || i > g_np || i >= MAXP) return -1;
    pthread_mutex_lock(&g_mx);
    g_p[i] = *p;
    if (g_p[i].rate_ms < 1000) g_p[i].rate_ms = 1000;
    if (i == g_np) g_np++;
    pthread_mutex_unlock(&g_mx);
    return 0;
}
void mm_lyr_remove(int i)
{
    load();
    if (i < 0 || i >= g_np || g_p[i].builtin) return;
    mm_lyr_set_secret(g_p[i].id, NULL);
    pthread_mutex_lock(&g_mx);
    memmove(&g_p[i], &g_p[i + 1], (size_t)(g_np - i - 1) * sizeof g_p[0]);
    g_np--;
    pthread_mutex_unlock(&g_mx);
}
void mm_lyr_move(int i, int d)
{
    load();
    int j = i + d;
    if (i < 0 || i >= g_np || j < 0 || j >= g_np) return;
    pthread_mutex_lock(&g_mx);
    mm_lyr_provider t = g_p[i]; g_p[i] = g_p[j]; g_p[j] = t;
    pthread_mutex_unlock(&g_mx);
}
static int run_secret_tool(char *const argv[], const char *in, char *out, size_t outn)
{
    int pin[2], pout[2];
    if (pipe2(pin, O_CLOEXEC) || pipe2(pout, O_CLOEXEC)) return -1;
    pid_t p = fork();
    if (p < 0) return -1;
    if (p == 0) {
        dup2(pin[0], 0); dup2(pout[1], 1);
        int dn = open("/dev/null", O_WRONLY); if (dn >= 0) dup2(dn, 2);
        execvp("secret-tool", argv);
        _exit(127);
    }
    close(pin[0]); close(pout[1]);
    signal(SIGPIPE, SIG_IGN);
    if (in) { ssize_t w = write(pin[1], in, strlen(in)); (void)w; }
    close(pin[1]);
    size_t k = 0;
    if (out) {
        ssize_t r;
        while (k + 1 < outn && (r = read(pout[0], out + k, outn - 1 - k)) > 0) k += (size_t)r;
        out[k] = 0;
    }
    close(pout[0]);
    int st = 0;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
int mm_lyr_keyring_available(void)
{
    char *argv[] = { "secret-tool", "search", "application", "mfmb-probe", NULL };
    int r = run_secret_tool(argv, NULL, NULL, 0);
    return r == 0 || r == 1;
}
int mm_lyr_set_secret(const char *id, const char *secret)
{
    char pid[40];
    snprintf(pid, sizeof pid, "%s", id);
    if (!secret || !*secret) {
        char *argv[] = { "secret-tool", "clear", "application", "mfmb", "lyrics-provider", pid, NULL };
        run_secret_tool(argv, NULL, NULL, 0);
        return 0;
    }
    char label[96];
    snprintf(label, sizeof label, "MusicFire Matchbox lyrics provider %s", id);
    char *argv[] = { "secret-tool", "store", "--label", label, "application", "mfmb", "lyrics-provider", pid, NULL };
    return run_secret_tool(argv, secret, NULL, 0) == 0 ? 0 : -1;
}
static int get_secret(const char *id, char *out, size_t n)
{
    char pid[40];
    snprintf(pid, sizeof pid, "%s", id);
    char *argv[] = { "secret-tool", "lookup", "application", "mfmb", "lyrics-provider", pid, NULL };
    out[0] = 0;
    if (run_secret_tool(argv, NULL, out, n) != 0) { out[0] = 0; return -1; }
    size_t l = strlen(out);
    while (l && (out[l - 1] == '\n' || out[l - 1] == '\r')) out[--l] = 0;
    return out[0] ? 0 : -1;
}
int mm_lyr_has_secret(const char *id) { char b[512]; int r = !get_secret(id, b, sizeof b); memset(b, 0, sizeof b); return r; }
static void put_enc(char *out, size_t n, size_t *k, const char *v, int mode)
{
    static const char hx[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)v; *p && *k + 7 < n; p++) {
        if (mode == 1) {
            if (isalnum(*p) || strchr("-._~", *p)) out[(*k)++] = (char)*p;
            else { out[(*k)++] = '%'; out[(*k)++] = hx[*p >> 4]; out[(*k)++] = hx[*p & 15]; }
        } else if (mode == 2) {
            if (*p == '"' || *p == '\\') { out[(*k)++] = '\\'; out[(*k)++] = (char)*p; }
            else if (*p < 0x20) { *k += (size_t)snprintf(out + *k, n - *k, "\\u%04x", *p); }
            else out[(*k)++] = (char)*p;
        } else if (*p != '\r' && *p != '\n') out[(*k)++] = (char)*p;
    }
}
void mm_lyr_expand(const char *tpl, const mm_lyr_query *q, const char *secret, int mode, char *out, size_t n)
{
    size_t k = 0;
    char num[16];
    for (const char *s = tpl; *s && k + 1 < n;) {
        if (*s == '{') {
            const char *e = strchr(s, '}');
            if (e) {
                char name[32];
                size_t l = (size_t)(e - s - 1);
                if (l < sizeof name) {
                    memcpy(name, s + 1, l); name[l] = 0;
                    const char *v = NULL;
                    if (!strcmp(name, "title")) v = q->title;
                    else if (!strcmp(name, "artist")) v = q->artist;
                    else if (!strcmp(name, "album")) v = q->album;
                    else if (!strcmp(name, "album_artist")) v = q->album_artist[0] ? q->album_artist : q->artist;
                    else if (!strcmp(name, "duration")) { snprintf(num, sizeof num, "%d", q->duration_s); v = q->duration_s > 0 ? num : ""; }
                    else if (!strcmp(name, "track_number")) { snprintf(num, sizeof num, "%d", q->track); v = q->track > 0 ? num : ""; }
                    else if (!strcmp(name, "secret") || !strcmp(name, "api_key")) v = secret ? secret : "";
                    if (v) { put_enc(out, n, &k, v, mode); s = e + 1; continue; }
                }
            }
        }
        out[k++] = *s++;
    }
    out[k] = 0;
}
static int looks_html(const char *s, size_t n)
{
    static const char *tags[] = { "<html", "<!doctype", "<script", "<body", "<head", "<iframe", "<style", "<meta", "<object", "<embed", "<svg", "<a href", NULL };
    for (size_t i = 0; i < n; i++) {
        if (s[i] != '<') continue;
        for (int t = 0; tags[t]; t++) { size_t l = strlen(tags[t]); if (i + l <= n && !strncasecmp(s + i, tags[t], l)) return 1; }
    }
    return 0;
}
int mm_lyr_plain(const char *in, size_t n, char **out)
{
    *out = NULL;
    if (!in || !n || n > 65536 || looks_html(in, n)) return -1;
    char *o = malloc(n + 1);
    if (!o) return -1;
    size_t k = 0;
    const unsigned char *p = (const unsigned char *)in, *end = p + n;
    int bol = 1;
    while (p < end) {
        if (bol && *p == '[') {
            const unsigned char *q = p;
            int tagged = 0;
            while (q < end && *q == '[') {
                const unsigned char *c = q + 1;
                while (c < end && (isdigit(*c) || *c == ':' || *c == '.')) c++;
                if (c < end && *c == ']' && c > q + 1) { q = c + 1; tagged = 1; continue; }
                break;
            }
            if (tagged) { p = q; if (p < end && *p == ' ') p++; bol = 0; continue; }
            const unsigned char *c = p + 1;
            while (c < end && isalpha(*c)) c++;
            if (c < end && *c == ':' && c > p + 1) {
                const unsigned char *e = c;
                while (e < end && *e != ']' && *e != '\n') e++;
                if (e < end && *e == ']') { p = e + 1; while (p < end && (*p == '\r' || *p == '\n')) p++; continue; }
            }
        }
        bol = 0;
        unsigned c = *p;
        if (c == '\r') { o[k++] = '\n'; p++; if (p < end && *p == '\n') p++; bol = 1; continue; }
        if (c == '\n') { o[k++] = '\n'; p++; bol = 1; continue; }
        if (c == '\t') { o[k++] = ' '; p++; continue; }
        if (c < 0x20 || c == 0x7f) { p++; continue; }
        if (c < 0x80) { o[k++] = (char)c; p++; continue; }
        int len = c >= 0xf0 && c < 0xf5 ? 4 : c >= 0xe0 ? 3 : c >= 0xc2 && c < 0xe0 ? 2 : 0;
        if (!len || p + len > end) { free(o); return -1; }
        for (int i = 1; i < len; i++) if ((p[i] & 0xc0) != 0x80) { free(o); return -1; }
        memcpy(o + k, p, (size_t)len); k += (size_t)len; p += len;
    }
    while (k && (o[k - 1] == '\n' || o[k - 1] == ' ')) k--;
    o[k] = 0;
    size_t lead = 0;
    while (o[lead] == '\n') lead++;
    if (lead) memmove(o, o + lead, k - lead + 1);
    if (!o[0]) { free(o); return -1; }
    *out = o;
    return 0;
}
static const char *markers[] = { "live", "remix", "remixed", "mix", "acoustic", "demo", "instrumental", "karaoke", "unplugged", "edit", "version", "remaster", "remastered", "reprise", "cover", NULL };
static unsigned marks(const char *norm)
{
    unsigned m = 0;
    char w[64];
    for (const char *s = norm; *s;) {
        while (*s == ' ') s++;
        size_t l = strcspn(s, " ");
        if (!l) break;
        if (l < sizeof w) {
            memcpy(w, s, l); w[l] = 0;
            for (int i = 0; markers[i]; i++) if (!strcmp(w, markers[i])) m |= 1u << i;
        }
        s += l;
    }
    return m;
}
static int match2(const mm_lyr_query *q, const char *title, const char *artist, const char *album, double duration, int relaxed);
int mm_lyr_match(const mm_lyr_query *q, const char *title, const char *artist, const char *album, double duration)
{
    return match2(q, title, artist, album, duration, 0);
}
static int match2(const mm_lyr_query *q, const char *title, const char *artist, const char *album, double duration, int relaxed)
{
    char qt[300], ct[300], qa[300], ca[300], qb[300], cb[300];
    mm_mb_norm(q->title, qt, sizeof qt); mm_mb_norm(title ? title : "", ct, sizeof ct);
    mm_mb_norm(q->artist[0] ? q->artist : q->album_artist, qa, sizeof qa); mm_mb_norm(artist ? artist : "", ca, sizeof ca);
    mm_mb_norm(q->album, qb, sizeof qb); mm_mb_norm(album ? album : "", cb, sizeof cb);
    if (!qt[0] || !qa[0] || strcmp(qt, ct)) return 0;
    int score = 100;
    if (strcmp(qa, ca)) {
        size_t la = strlen(qa), lc = strlen(ca);
        int ok = lc && la && ((la < lc && !strncmp(ca, qa, la) && ca[la] == ' ') || (lc < la && !strncmp(qa, ca, lc) && qa[lc] == ' '));
        if (!ok) return 0;
        score -= 20;
    }
    unsigned qm = marks(qt) | (marks(qb) & 1u), cm = marks(ct) | (marks(cb) & 1u);
    if (qm != cm) return 0;
    if (q->duration_s > 0 && duration > 0) {
        double d = duration - q->duration_s;
        if (d < 0) d = -d;
        if (d > 2.0) return 0;
        score += 20 - (int)(d * 5);
    } else if (relaxed && !(album && *album)) {
    } else if (!qb[0] || strcmp(qb, cb)) return 0;
    if (qb[0] && !strcmp(qb, cb)) score += 15;
    return score;
}
static int hold_slot(const char *id)
{
    for (int i = 0; i < MAXP; i++) if (!strcmp(g_hold[i].id, id)) return i;
    for (int i = 0; i < MAXP; i++) if (!g_hold[i].id[0]) { cp(g_hold[i].id, sizeof g_hold[i].id, id); return i; }
    return 0;
}
static void holds_io(int save)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/holds.tsv", g_cache);
    if (save) {
        mkdir(g_cache, 0755);
        char tmp[1300]; snprintf(tmp, sizeof tmp, "%s.part", p);
        FILE *f = fopen(tmp, "w");
        if (!f) return;
        for (int i = 0; i < MAXP; i++) if (g_hold[i].id[0] && g_hold[i].until) fprintf(f, "%s\t%ld\t%d\n", g_hold[i].id, g_hold[i].until, g_hold[i].fails);
        if (fclose(f) || rename(tmp, p)) unlink(tmp);
        return;
    }
    FILE *f = fopen(p, "r");
    char id[64]; long u; int fl;
    while (f && fscanf(f, "%63s %ld %d", id, &u, &fl) == 3) { int s = hold_slot(id); g_hold[s].until = u; g_hold[s].fails = fl; }
    if (f) fclose(f);
}
static void fail(const char *id, long retry_after)
{
    int s = hold_slot(id);
    g_hold[s].fails++;
    long h = g_hold[s].fails <= 1 ? 300 : g_hold[s].fails == 2 ? 900 : 3600;
    if (retry_after > h) h = retry_after > 30L * 86400 ? 30L * 86400 : retry_after;
    g_hold[s].until = (long)time(NULL) + h;
    holds_io(1);
}
static void ok(const char *id) { int s = hold_slot(id); if (g_hold[s].fails || g_hold[s].until) { g_hold[s].fails = 0; g_hold[s].until = 0; holds_io(1); } }
static void qkey(const mm_lyr_query *q, char *out, size_t n)
{
    char t[300], a[300], b[300], s[1000];
    mm_mb_norm(q->title, t, sizeof t); mm_mb_norm(q->artist, a, sizeof a); mm_mb_norm(q->album, b, sizeof b);
    snprintf(s, sizeof s, "%s|%s|%s|%d", t, a, b, q->duration_s);
    unsigned long long h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) { h ^= *p; h *= 1099511628211ULL; }
    snprintf(out, n, "%016llx", h);
}
static int cache_get(const char *key, char **out, int *status)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s.txt", g_cache, key);
    FILE *f = fopen(p, "rb");
    if (f) {
        fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
        char *b = l > 0 && l < 70000 ? malloc((size_t)l + 1) : NULL;
        if (b && fread(b, 1, (size_t)l, f) == (size_t)l) { b[l] = 0; fclose(f); *out = b; return 1; }
        free(b); fclose(f);
    }
    snprintf(p, sizeof p, "%s/%s.none", g_cache, key);
    struct stat st;
    if (!stat(p, &st) && time(NULL) - st.st_mtime < 30L * 86400) {
        f = fopen(p, "r");
        *status = MM_LYR_NONE;
        if (f) { int c = fgetc(f); if (c == 'i') *status = MM_LYR_INSTRUMENTAL; fclose(f); }
        return 2;
    }
    return 0;
}
static void cache_put(const char *key, const char *text, int status)
{
    char p[1200], tmp[1300];
    mkdir(g_cache, 0755);
    snprintf(p, sizeof p, "%s/%s.%s", g_cache, key, text ? "txt" : "none");
    snprintf(tmp, sizeof tmp, "%s.part", p);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    if (text) fputs(text, f); else fputs(status == MM_LYR_INSTRUMENTAL ? "instrumental\n" : "none\n", f);
    if (fclose(f) || rename(tmp, p)) unlink(tmp);
}
typedef struct { int status; char *text; char msg[200]; } outcome;
static int send_req(mm_lyr_provider *pv, mm_http_req *rq, mm_http_resp *r, outcome *o)
{
    int s = hold_slot(pv->id);
    long now = (long)time(NULL);
    if (g_hold[s].until > now) { snprintf(o->msg, sizeof o->msg, "%s: waiting %ld s before asking again", pv->name, g_hold[s].until - now); return -1; }
    double w = g_hold[s].last + (pv->rate_ms > 0 ? pv->rate_ms : 1000) / 1000.0 - mono();
    if (w > 0) usleep((useconds_t)(w * 1e6));
    mm_http_do(rq, r);
    g_hold[s].last = mono();
    if (!r->status) { fail(pv->id, -1); snprintf(o->msg, sizeof o->msg, "%s: no connection", pv->name); return -1; }
    if (r->status == 429 || r->status == 503) { fail(pv->id, r->retry_after_s); snprintf(o->msg, sizeof o->msg, "%s: busy (HTTP %d)", pv->name, r->status); return -1; }
    if (r->status >= 500) { fail(pv->id, r->retry_after_s); snprintf(o->msg, sizeof o->msg, "%s: server error (HTTP %d)", pv->name, r->status); return -1; }
    if (r->status == 401 || r->status == 403) {
        fail(pv->id, 86400 > r->retry_after_s ? 86400 : r->retry_after_s);
        snprintf(o->msg, sizeof o->msg, "%s: refused (HTTP %d) - check its key or login", pv->name, r->status);
        return -1;
    }
    return 0;
}
static const mm_json *jpath(const mm_json *j, const char *path)
{
    char k[128];
    while (j && *path) {
        size_t n = strcspn(path, ".");
        if (n >= sizeof k) return NULL;
        memcpy(k, path, n); k[n] = 0;
        if (j->type == MM_JARR) { char *e; long i = strtol(k, &e, 10); j = *e ? NULL : mm_json_at(j, (int)i); }
        else j = mm_json_get(j, k);
        path += n;
        if (*path == '.') path++;
    }
    return j;
}
static int json_answer(const mm_http_resp *r)
{
    if (strcasestr(r->ctype, "html")) return 0;
    return r->body && r->n && (strcasestr(r->ctype, "json") || r->body[strspn(r->body, " \r\n\t")] == '{' || r->body[strspn(r->body, " \r\n\t")] == '[');
}
static void lrclib(mm_lyr_provider *pv, const mm_lyr_query *q, outcome *o)
{
    char ua[200], url[3200], e1[800], e2[800], e3[800];
    snprintf(ua, sizeof ua, "MusicFireMatchbox/%s (lyrics lookups of a personal music player)", MMJB_VERSION);
    mm_url_escape(q->title, e1, sizeof e1);
    mm_url_escape(q->artist[0] ? q->artist : q->album_artist, e2, sizeof e2);
    mm_url_escape(q->album, e3, sizeof e3);
    o->status = MM_LYR_NONE;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0) {
            if (q->duration_s <= 0) continue;
            snprintf(url, sizeof url, "%s/api/get?track_name=%s&artist_name=%s&album_name=%s&duration=%d", pv->url, e1, e2, e3, q->duration_s);
        } else snprintf(url, sizeof url, "%s/api/search?track_name=%s&artist_name=%s", pv->url, e1, e2);
        mm_http_req rq = { "GET", url, ua, "application/json", NULL, NULL, NULL, NULL, 20, 2 << 20, NULL, NULL };
        mm_http_resp r;
        if (send_req(pv, &rq, &r, o)) { mm_http_resp_free(&r); o->status = MM_LYR_FAILED; return; }
        if (r.status == 404) { ok(pv->id); mm_http_resp_free(&r); continue; }
        if (r.status != 200 || !json_answer(&r)) {
            snprintf(o->msg, sizeof o->msg, "%s: unexpected answer (HTTP %d)", pv->name, r.status);
            if (r.status == 200) fail(pv->id, -1);
            mm_http_resp_free(&r); o->status = MM_LYR_FAILED; return;
        }
        mm_json *j = mm_json_parse(r.body, r.n);
        mm_http_resp_free(&r);
        if (!j || (pass == 0 && j->type != MM_JOBJ) || (pass == 1 && j->type != MM_JARR)) {
            mm_json_free(j); fail(pv->id, -1);
            snprintf(o->msg, sizeof o->msg, "%s: unreadable answer", pv->name); o->status = MM_LYR_FAILED; return;
        }
        ok(pv->id);
        int n = pass == 0 ? 1 : mm_json_len(j), best = -1, bscore = 0, ties = 0, near = 0;
        char *btext = NULL;
        int binst = 0;
        for (int i = 0; i < n && i < 50; i++) {
            const mm_json *c = pass == 0 ? j : mm_json_at(j, i);
            const char *t = mm_json_str(c, "trackName"), *a = mm_json_str(c, "artistName"), *al = mm_json_str(c, "albumName");
            double du = mm_json_num(c, "duration", -1);
            int sc = mm_lyr_match(q, t, a, al, du);
            if (!sc) {
                char nt[300], qt[300];
                mm_mb_norm(t ? t : "", nt, sizeof nt); mm_mb_norm(q->title, qt, sizeof qt);
                if (!strcmp(nt, qt)) near++;
                continue;
            }
            const char *pl = mm_json_str(c, "plainLyrics"), *sy = mm_json_str(c, "syncedLyrics");
            int inst = mm_json_bool(c, "instrumental");
            char *txt = NULL;
            if (!inst && ((pl && mm_lyr_plain(pl, strlen(pl), &txt)) || (!pl && (!sy || mm_lyr_plain(sy, strlen(sy), &txt))))) {
                free(txt);
                continue;
            }
            if (sc > bscore) {
                if (best >= 0 && bscore >= sc - 15 && !(btext && txt && !strcmp(btext, txt)) && !(binst && inst)) ties++;
                else if (best >= 0 && bscore < sc - 15) ties = 0;
                free(btext); btext = txt; bscore = sc; best = i; binst = inst;
            } else {
                if (sc >= bscore - 15 && !(btext && txt && !strcmp(btext, txt)) && !(binst && inst)) ties++;
                free(txt);
            }
        }
        mm_json_free(j);
        if (best >= 0 && !ties) {
            if (binst) { o->status = MM_LYR_INSTRUMENTAL; snprintf(o->msg, sizeof o->msg, "%s: an instrumental recording", pv->name); free(btext); return; }
            o->status = MM_LYR_FOUND; o->text = btext;
            snprintf(o->msg, sizeof o->msg, "Lyrics from %s", pv->name);
            return;
        }
        free(btext);
        if (best >= 0 && ties) { o->status = MM_LYR_UNCERTAIN; snprintf(o->msg, sizeof o->msg, "%s: several different matches, none certain", pv->name); return; }
        if (near && pass == 1) { o->status = MM_LYR_UNCERTAIN; snprintf(o->msg, sizeof o->msg, "%s: only other versions of this title", pv->name); return; }
    }
    if (o->status == MM_LYR_NONE) snprintf(o->msg, sizeof o->msg, "%s: no lyrics for this track", pv->name);
}
static char *xml_element(const char *s, const char *name)
{
    char open[160], close[160];
    snprintf(open, sizeof open, "<%s", name);
    snprintf(close, sizeof close, "</%s>", name);
    const char *a = s;
    while ((a = strstr(a, open)) && a[strlen(open)] != '>' && a[strlen(open)] != ' ') a++;
    if (!a) return NULL;
    a = strchr(a, '>');
    if (!a) return NULL;
    a++;
    const char *b = strstr(a, close);
    if (!b) return NULL;
    if (!strncmp(a, "<![CDATA[", 9)) { const char *e = strstr(a, "]]>"); if (e && e < b) { char *r = strndup(a + 9, (size_t)(e - a - 9)); return r; } }
    char *r = malloc((size_t)(b - a) + 1), *w = r;
    if (!r) return NULL;
    for (const char *p = a; p < b; p++) {
        if (*p == '&') {
            if (!strncmp(p, "&lt;", 4)) { *w++ = '<'; p += 3; continue; }
            if (!strncmp(p, "&gt;", 4)) { *w++ = '>'; p += 3; continue; }
            if (!strncmp(p, "&amp;", 5)) { *w++ = '&'; p += 4; continue; }
            if (!strncmp(p, "&quot;", 6)) { *w++ = '"'; p += 5; continue; }
            if (!strncmp(p, "&apos;", 6)) { *w++ = '\''; p += 5; continue; }
            if (p[1] == '#') {
                char *e; long c = p[2] == 'x' ? strtol(p + 3, &e, 16) : strtol(p + 2, &e, 10);
                if (*e == ';' && c > 0 && c < 0x110000) {
                    if (c < 0x80) *w++ = (char)c;
                    else if (c < 0x800) { *w++ = (char)(0xc0 | c >> 6); *w++ = (char)(0x80 | (c & 63)); }
                    else if (c < 0x10000) { *w++ = (char)(0xe0 | c >> 12); *w++ = (char)(0x80 | (c >> 6 & 63)); *w++ = (char)(0x80 | (c & 63)); }
                    else { *w++ = (char)(0xf0 | c >> 18); *w++ = (char)(0x80 | (c >> 12 & 63)); *w++ = (char)(0x80 | (c >> 6 & 63)); *w++ = (char)(0x80 | (c & 63)); }
                    p = e; continue;
                }
            }
        }
        *w++ = *p;
    }
    *w = 0;
    return r;
}
static void custom(mm_lyr_provider *pv, const mm_lyr_query *q, int explicit_, outcome *o)
{
    char secret[512] = "";
    if (pv->auth != MM_LYR_AUTH_NONE && get_secret(pv->id, secret, sizeof secret)) {
        o->status = MM_LYR_FAILED;
        snprintf(o->msg, sizeof o->msg, "%s: its key or password is not in the keyring", pv->name);
        return;
    }
    int post = !strcasecmp(pv->method, "POST");
    char url[4096], params[4096] = "", body[4096] = "", line[1200];
    mm_lyr_expand(pv->url, q, secret, 1, url, sizeof url);
    size_t pk = 0;
    for (const char *s = pv->params; *s;) {
        size_t l = strcspn(s, "\n");
        if (l && l < sizeof line) {
            memcpy(line, s, l); line[l] = 0;
            char *eq = strchr(line, '=');
            if (eq) {
                *eq = 0;
                char v[2048], nm[256];
                mm_url_escape(line, nm, sizeof nm);
                mm_lyr_expand(eq + 1, q, secret, 1, v, sizeof v);
                pk += (size_t)snprintf(params + pk, sizeof params - pk, "%s%s=%s", pk ? "&" : "", nm, v);
            }
        }
        s += l; if (*s) s++;
    }
    if (pv->auth == MM_LYR_AUTH_QUERY && pv->auth_name[0]) {
        char nm[128], v[1600];
        mm_url_escape(pv->auth_name, nm, sizeof nm); mm_url_escape(secret, v, sizeof v);
        pk += (size_t)snprintf(params + pk, sizeof params - pk, "%s%s=%s", pk ? "&" : "", nm, v);
    }
    if (params[0] && (!post || pv->body[0])) { size_t ul = strlen(url); snprintf(url + ul, sizeof url - ul, "%s%s", strchr(url, '?') ? "&" : "?", params); }
    const char *btype = NULL;
    if (post) {
        if (pv->body[0]) {
            int json = pv->body[strspn(pv->body, " \n")] == '{' || pv->body[strspn(pv->body, " \n")] == '[';
            mm_lyr_expand(pv->body, q, secret, json ? 2 : 1, body, sizeof body);
            btype = json ? "application/json" : "application/x-www-form-urlencoded";
        } else { snprintf(body, sizeof body, "%s", params); btype = "application/x-www-form-urlencoded"; }
    }
    char hb[16][1100]; const char *hv[18]; int nh = 0;
    for (const char *s = pv->headers; *s && nh < 15;) {
        size_t l = strcspn(s, "\n");
        if (l && l < sizeof line) { memcpy(line, s, l); line[l] = 0; if (strchr(line, ':')) { mm_lyr_expand(line, q, secret, 0, hb[nh], sizeof hb[nh]); hv[nh] = hb[nh]; nh++; } }
        s += l; if (*s) s++;
    }
    if (pv->auth == MM_LYR_AUTH_HEADER && pv->auth_name[0] && nh < 16) { snprintf(hb[nh], sizeof hb[nh], "%s: %s", pv->auth_name, secret); hv[nh] = hb[nh]; nh++; }
    hv[nh] = NULL;
    char userpwd[700];
    snprintf(userpwd, sizeof userpwd, "%s:%s", pv->user, secret);
    char ua[160];
    snprintf(ua, sizeof ua, "MusicFireMatchbox/%s", MMJB_VERSION);
    mm_http_req rq = { post ? "POST" : "GET", url, ua, pv->format == MM_LYR_FMT_JSON ? "application/json" : pv->format == MM_LYR_FMT_XML ? "application/xml, text/xml" : "text/plain",
                       hv, post ? body : NULL, btype, pv->auth == MM_LYR_AUTH_BASIC ? userpwd : NULL, 20, 2 << 20, NULL, NULL };
    mm_http_resp r;
    int sent = send_req(pv, &rq, &r, o);
    memset(secret, 0, sizeof secret); memset(userpwd, 0, sizeof userpwd);
    for (int i = 0; i < nh; i++) memset(hb[i], 0, sizeof hb[i]);
    if (sent) { mm_http_resp_free(&r); o->status = MM_LYR_FAILED; return; }
    if (r.status == 404 || r.status == 204) { ok(pv->id); mm_http_resp_free(&r); o->status = MM_LYR_NONE; snprintf(o->msg, sizeof o->msg, "%s: no lyrics for this track", pv->name); return; }
    if (r.status != 200 || !r.body || strcasestr(r.ctype, "html")) {
        if (r.status == 200) fail(pv->id, -1);
        snprintf(o->msg, sizeof o->msg, "%s: %s (HTTP %d)", pv->name, r.status == 200 ? "an HTML page, not lyrics" : "request rejected", r.status);
        mm_http_resp_free(&r); o->status = MM_LYR_FAILED; return;
    }
    char *raw = NULL, *t = NULL, *a = NULL;
    double du = -1;
    int verifiable = 0;
    if (pv->format == MM_LYR_FMT_JSON) {
        mm_json *j = json_answer(&r) ? mm_json_parse(r.body, r.n) : NULL;
        const mm_json *v = j ? jpath(j, pv->path) : NULL;
        if (v && v->type == MM_JSTR) raw = strdup(v->str);
        if (j && pv->title_path[0] && pv->artist_path[0]) {
            const mm_json *tv = jpath(j, pv->title_path), *av = jpath(j, pv->artist_path), *dv = pv->duration_path[0] ? jpath(j, pv->duration_path) : NULL;
            if (tv && tv->type == MM_JSTR) t = strdup(tv->str);
            if (av && av->type == MM_JSTR) a = strdup(av->str);
            if (dv && dv->type == MM_JNUM) du = dv->num;
            verifiable = 1;
        }
        if (!j) { fail(pv->id, -1); snprintf(o->msg, sizeof o->msg, "%s: not JSON", pv->name); }
        mm_json_free(j);
    } else if (pv->format == MM_LYR_FMT_XML) {
        raw = pv->path[0] ? xml_element(r.body, pv->path) : NULL;
        if (pv->title_path[0] && pv->artist_path[0]) {
            t = xml_element(r.body, pv->title_path); a = xml_element(r.body, pv->artist_path);
            char *d = pv->duration_path[0] ? xml_element(r.body, pv->duration_path) : NULL;
            if (d) { du = atof(d); free(d); }
            verifiable = 1;
        }
    } else raw = strndup(r.body, r.n);
    mm_http_resp_free(&r);
    char *txt = NULL;
    if (!raw || mm_lyr_plain(raw, strlen(raw), &txt)) {
        free(raw); free(t); free(a); free(txt);
        if (!o->msg[0]) snprintf(o->msg, sizeof o->msg, "%s: the answer holds no usable lyrics", pv->name);
        o->status = MM_LYR_FAILED;
        return;
    }
    ok(pv->id);
    free(raw);
    if (verifiable) {
        int sc = match2(q, t, a, NULL, du, 1);
        if (!sc) { free(txt); o->status = MM_LYR_UNCERTAIN; snprintf(o->msg, sizeof o->msg, "%s: its answer is for another recording", pv->name); }
        else { o->status = MM_LYR_FOUND; o->text = txt; snprintf(o->msg, sizeof o->msg, "Lyrics from %s", pv->name); }
    } else if (explicit_) {
        o->status = MM_LYR_UNVERIFIED; o->text = txt;
        snprintf(o->msg, sizeof o->msg, "From %s, which cannot say which recording it found: please check", pv->name);
    } else { free(txt); o->status = MM_LYR_UNCERTAIN; snprintf(o->msg, sizeof o->msg, "%s cannot say which recording it found, so its answer was not used", pv->name); }
    free(t); free(a);
}
static void deliver(unsigned id, outcome *o, const char *prov)
{
    pthread_mutex_lock(&g_mx);
    if (g_have_res) free(g_res.text);
    memset(&g_res, 0, sizeof g_res);
    g_res.token = id; g_res.status = o->status; g_res.text = o->text;
    cp(g_res.provider, sizeof g_res.provider, prov);
    cp(g_res.message, sizeof g_res.message, o->msg);
    g_have_res = 1;
    pthread_mutex_unlock(&g_mx);
    uint64_t one = 1;
    if (write(g_efd, &one, sizeof one) < 0) {}
}
static void *worker(void *u)
{
    (void)u;
    pthread_mutex_lock(&g_mx);
    while (g_run) {
        if (!g_req.have) { pthread_cond_wait(&g_cv, &g_mx); continue; }
        mm_lyr_query q = g_req.q;
        int ex = g_req.explicit_, only = g_req.provider;
        unsigned id = g_req.id;
        g_req.have = 0;
        mm_lyr_provider ps[MAXP];
        int np = g_np;
        memcpy(ps, g_p, sizeof ps);
        pthread_mutex_unlock(&g_mx);
        outcome o = { MM_LYR_NONE, NULL, "" };
        char key[40], pname[64] = "";
        qkey(&q, key, sizeof key);
        int st = 0;
        if (only < 0 && cache_get(key, &o.text, &st) == 1) { o.status = MM_LYR_FOUND; snprintf(o.msg, sizeof o.msg, "Lyrics (found earlier)"); cp(pname, sizeof pname, "an earlier lookup"); }
        else if (only < 0 && !ex && st) { o.status = st; snprintf(o.msg, sizeof o.msg, st == MM_LYR_INSTRUMENTAL ? "An instrumental recording" : "No lyrics were found earlier (use Find Lyrics to ask again)"); }
        else {
            int failed = 0, uncertain = 0;
            char last[200] = "";
            for (int i = 0; i < np; i++) {
                if (only >= 0 ? i != only : !ps[i].enabled) continue;
                outcome t = { MM_LYR_NONE, NULL, "" };
                if (ps[i].builtin) lrclib(&ps[i], &q, &t);
                else custom(&ps[i], &q, only >= 0, &t);
                if (t.status == MM_LYR_FOUND || t.status == MM_LYR_INSTRUMENTAL || t.status == MM_LYR_UNVERIFIED) { o = t; cp(pname, sizeof pname, ps[i].name); break; }
                if (t.status == MM_LYR_FAILED) failed = 1;
                if (t.status == MM_LYR_UNCERTAIN) uncertain = 1;
                if (t.msg[0]) cp(last, sizeof last, t.msg);
                free(t.text);
                pthread_mutex_lock(&g_mx);
                int newer = g_req.have || !g_run;
                pthread_mutex_unlock(&g_mx);
                if (newer) break;
            }
            if (o.status != MM_LYR_FOUND && o.status != MM_LYR_INSTRUMENTAL && o.status != MM_LYR_UNVERIFIED) {
                o.status = uncertain ? MM_LYR_UNCERTAIN : failed ? MM_LYR_FAILED : MM_LYR_NONE;
                cp(o.msg, sizeof o.msg, last[0] ? last : "No lyrics provider is enabled");
            }
            if (only < 0) {
                if (o.status == MM_LYR_FOUND) cache_put(key, o.text, o.status);
                else if (o.status == MM_LYR_NONE || o.status == MM_LYR_INSTRUMENTAL) cache_put(key, NULL, o.status);
            }
        }
        deliver(id, &o, pname);
        pthread_mutex_lock(&g_mx);
    }
    pthread_mutex_unlock(&g_mx);
    return NULL;
}
int mm_lyr_start(const char *config_dir, const char *cache_dir)
{
    if (g_run) return g_efd;
    cp(g_cfg, sizeof g_cfg, config_dir);
    cp(g_cache, sizeof g_cache, cache_dir);
    g_loaded = 0;
    load();
    memset(g_hold, 0, sizeof g_hold);
    holds_io(0);
    mm_http_global_init();
    g_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (g_efd < 0) return -1;
    g_run = 1;
    if (pthread_create(&g_thr, NULL, worker, NULL)) { g_run = 0; close(g_efd); g_efd = -1; return -1; }
    return g_efd;
}
void mm_lyr_stop(void)
{
    if (!g_run) return;
    pthread_mutex_lock(&g_mx);
    g_run = 0;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mx);
    pthread_join(g_thr, NULL);
    close(g_efd); g_efd = -1;
}
int mm_lyr_fd(void) { return g_efd; }
unsigned mm_lyr_request(const mm_lyr_query *q, int explicit_, int provider)
{
    pthread_mutex_lock(&g_mx);
    g_req.have = 1; g_req.q = *q; g_req.explicit_ = explicit_; g_req.provider = provider;
    g_req.id = ++g_next;
    unsigned id = g_req.id;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mx);
    return id;
}
int mm_lyr_take(mm_lyr_result *r)
{
    uint64_t v;
    if (g_efd >= 0 && read(g_efd, &v, sizeof v) < 0) {}
    pthread_mutex_lock(&g_mx);
    int h = g_have_res;
    if (h) { *r = g_res; g_have_res = 0; memset(&g_res, 0, sizeof g_res); }
    pthread_mutex_unlock(&g_mx);
    return h;
}
