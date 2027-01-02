#define _GNU_SOURCE
#include "radiodir.h"
#include "http.h"
#include "json.h"
#include "instance.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define LIST_TTL (10L * 60)
#define FACET_TTL (24L * 3600)
#define LOGO_TTL (30L * 24 * 3600)
#define LOGO_NEG (24L * 3600)
#define LOGO_MAX (1 << 20)
#define JSON_MAX (16 << 20)
#define WORKERS 2
#define NSERVERS 16
typedef struct req {
    int kind, max_kbps, offset, limit;
    unsigned id;
    char arg[512];
    struct req *next;
} req;
struct mm_radiodir {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t th[WORKERS];
    int nth, quit;
    req *head, *tail;
    mm_rresult **out; int nout, capout;
    int pipe[2];
    unsigned next_id;
    char cache[768];
    char ua[128];
    char servers[NSERVERS][128]; int nservers, cur, looked_up;
};
static long now_s(void) { return (long)time(NULL); }
static void scpy(char *dst, size_t n, const char *s)
{
    size_t l = strnlen(s, n - 1);
    memcpy(dst, s, l);
    dst[l] = 0;
}
static uint64_t fnv(const char *s)
{
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; }
    return h;
}
static void enc(char *out, size_t n, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t k = 0;
    for (; *s && k + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out[k++] = (char)c;
        else { out[k++] = '%'; out[k++] = hex[c >> 4]; out[k++] = hex[c & 15]; }
    }
    out[k] = 0;
}
static void look_up(mm_radiodir *d)
{
    struct addrinfo hint = { 0 }, *res = NULL;
    hint.ai_socktype = SOCK_STREAM;
    char names[NSERVERS][128]; int n = 0;
    if (getaddrinfo("all.api.radio-browser.info", "443", &hint, &res) == 0) {
        for (struct addrinfo *a = res; a && n < NSERVERS; a = a->ai_next) {
            char host[NI_MAXHOST];
            if (getnameinfo(a->ai_addr, a->ai_addrlen, host, sizeof host, NULL, 0, NI_NAMEREQD)) continue;
            int dup = 0;
            for (int i = 0; i < n; i++) if (!strcmp(names[i], host)) dup = 1;
            if (!dup) scpy(names[n++], sizeof names[0], host);
        }
        freeaddrinfo(res);
    }
    unsigned seed = (unsigned)time(NULL) ^ (unsigned)getpid();
    for (int i = n - 1; i > 0; i--) { int j = (int)(rand_r(&seed) % (unsigned)(i + 1)); char t[128]; memcpy(t, names[i], 128); memcpy(names[i], names[j], 128); memcpy(names[j], t, 128); }
    pthread_mutex_lock(&d->mu);
    d->nservers = n; d->cur = 0; d->looked_up = 1;
    for (int i = 0; i < n; i++) snprintf(d->servers[i], sizeof d->servers[i], "https://%s", names[i]);
    pthread_mutex_unlock(&d->mu);
}
static int server(mm_radiodir *d, int try, char *out, size_t n)
{
    pthread_mutex_lock(&d->mu);
    int need = !d->looked_up;
    pthread_mutex_unlock(&d->mu);
    if (need) look_up(d);
    pthread_mutex_lock(&d->mu);
    int ok = 0;
    if (try < d->nservers) { snprintf(out, n, "%s", d->servers[(d->cur + try) % d->nservers]); ok = 1; }
    pthread_mutex_unlock(&d->mu);
    return ok;
}
static void server_failed(mm_radiodir *d, int try)
{
    pthread_mutex_lock(&d->mu);
    if (d->nservers > 1 && try == 0) d->cur = (d->cur + 1) % d->nservers;
    pthread_mutex_unlock(&d->mu);
}
static char *read_file(const char *path, size_t *n, long *mtime)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    struct stat st;
    if (fstat(fileno(f), &st) || st.st_size > JSON_MAX) { fclose(f); return NULL; }
    char *b = malloc((size_t)st.st_size + 1);
    size_t k = b ? fread(b, 1, (size_t)st.st_size, f) : 0;
    fclose(f);
    if (!b) return NULL;
    b[k] = 0;
    if (n) *n = k;
    if (mtime) *mtime = (long)st.st_mtime;
    return b;
}
static int write_file(const char *path, const void *data, size_t n)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.%d.tmp", path, (int)gettid());
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) || !ok || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}
static char *api_get(mm_radiodir *d, const char *path, long ttl, size_t *n, int *stale, char *msg, size_t mn)
{
    char file[1100];
    snprintf(file, sizeof file, "%s/api/%016llx.json", d->cache, (unsigned long long)fnv(path));
    long mt = 0;
    char *cached = read_file(file, n, &mt);
    if (cached && now_s() - mt < ttl) return cached;
    char base[160] = "", url[2048];
    msg[0] = 0;
    for (int try = 0; server(d, try, base, sizeof base); try++) {
        snprintf(url, sizeof url, "%s%s", base, path);
        mm_http_resp r;
        if (mm_http_fetch(url, d->ua, "application/json", 20, JSON_MAX, &r) == 0 && r.status == 200 && r.body) {
            mm_json *j = mm_json_parse(r.body, r.n);
            if (j) {
                mm_json_free(j);
                write_file(file, r.body, r.n);
                free(cached);
                char *b = r.body; r.body = NULL;
                if (n) *n = r.n;
                mm_http_resp_free(&r);
                return b;
            }
            snprintf(msg, mn, "The station directory sent an answer that could not be read.");
        } else if (r.status) snprintf(msg, mn, "The station directory answered %d %s.", r.status, mm_http_reason(r.status));
        else mm_http_describe_failure(&r, "the station directory", msg, mn);
        mm_http_resp_free(&r);
        server_failed(d, try);
    }
    if (!base[0] && !msg[0]) snprintf(msg, mn, "The station directory could not be found (no connection?).");
    if (cached) { *stale = 1; return cached; }
    return NULL;
}
static void cp(char *dst, size_t n, const mm_json *o, const char *key)
{
    const char *s = mm_json_str(o, key);
    snprintf(dst, n, "%s", s ? s : "");
}
static int num(const mm_json *o, const char *key)
{
    const mm_json *v = mm_json_get(o, key);
    if (!v) return 0;
    if (v->type == MM_JNUM) return (int)v->num;
    if (v->type == MM_JSTR && v->str) return atoi(v->str);
    if (v->type == MM_JTRUE) return 1;
    return 0;
}
static void stations(mm_rresult *r, const char *body, size_t n)
{
    mm_json *j = mm_json_parse(body, n);
    int k = j && j->type == MM_JARR ? mm_json_len(j) : 0;
    r->st = k ? calloc((size_t)k, sizeof *r->st) : NULL;
    for (int i = 0; i < k && r->st; i++) {
        const mm_json *o = mm_json_at(j, i);
        mm_rstation *s = &r->st[r->nst];
        cp(s->uuid, sizeof s->uuid, o, "stationuuid");
        cp(s->url, sizeof s->url, o, "url_resolved");
        if (!s->url[0]) cp(s->url, sizeof s->url, o, "url");
        if (!s->uuid[0] || !s->url[0]) continue;
        cp(s->name, sizeof s->name, o, "name");
        cp(s->homepage, sizeof s->homepage, o, "homepage");
        cp(s->favicon, sizeof s->favicon, o, "favicon");
        cp(s->tags, sizeof s->tags, o, "tags");
        cp(s->cc, sizeof s->cc, o, "countrycode");
        cp(s->country, sizeof s->country, o, "country");
        cp(s->language, sizeof s->language, o, "language");
        cp(s->codec, sizeof s->codec, o, "codec");
        cp(s->changed, sizeof s->changed, o, "lastchangetime_iso8601");
        s->bitrate = num(o, "bitrate"); s->hls = num(o, "hls"); s->ok = num(o, "lastcheckok");
        s->clicks = num(o, "clickcount"); s->votes = num(o, "votes");
        r->nst++;
    }
    mm_json_free(j);
}
static void facets(mm_rresult *r, const char *body, size_t n, const char *code_key)
{
    mm_json *j = mm_json_parse(body, n);
    int k = j && j->type == MM_JARR ? mm_json_len(j) : 0;
    r->fa = k ? calloc((size_t)k, sizeof *r->fa) : NULL;
    for (int i = 0; i < k && r->fa; i++) {
        const mm_json *o = mm_json_at(j, i);
        mm_rfacet *f = &r->fa[r->nfa];
        cp(f->name, sizeof f->name, o, "name");
        if (code_key) cp(f->code, sizeof f->code, o, code_key);
        f->count = num(o, "stationcount");
        if (f->name[0] && f->count > 0) r->nfa++;
    }
    mm_json_free(j);
}
static void list_path(const req *q, char *p, size_t n)
{
    char a[1600], lim[96], br[32] = "";
    enc(a, sizeof a, q->arg);
    snprintf(lim, sizeof lim, "hidebroken=true&offset=%d&limit=%d", q->offset, q->limit > 0 ? q->limit : 100);
    if (q->max_kbps > 0) snprintf(br, sizeof br, "&bitrateMax=%d", q->max_kbps);
    switch (q->kind) {
    case MM_RB_TOP: snprintf(p, n, "/json/stations/search?order=clickcount&reverse=true&%s%s", lim, br); break;
    case MM_RB_VOTES: snprintf(p, n, "/json/stations/search?order=votes&reverse=true&%s%s", lim, br); break;
    case MM_RB_RECENT: snprintf(p, n, "/json/stations/search?order=changetimestamp&reverse=true&%s%s", lim, br); break;
    case MM_RB_SEARCH: snprintf(p, n, "/json/stations/search?name=%s&order=clickcount&reverse=true&%s%s", a, lim, br); break;
    case MM_RB_TAG: snprintf(p, n, "/json/stations/search?tag=%s&tagExact=true&order=clickcount&reverse=true&%s%s", a, lim, br); break;
    case MM_RB_COUNTRY: snprintf(p, n, "/json/stations/search?countrycode=%s&order=clickcount&reverse=true&%s%s", a, lim, br); break;
    case MM_RB_LANGUAGE: snprintf(p, n, "/json/stations/search?language=%s&languageExact=true&order=clickcount&reverse=true&%s%s", a, lim, br); break;
    case MM_RB_BYUUID: snprintf(p, n, "/json/stations/byuuid?uuids=%s", a); break;
    case MM_RB_TAGS: snprintf(p, n, "/json/tags?order=stationcount&reverse=true&hidebroken=true&limit=%d", q->limit > 0 ? q->limit : 200); break;
    case MM_RB_COUNTRIES: snprintf(p, n, "/json/countries?order=name&hidebroken=true"); break;
    case MM_RB_LANGUAGES: snprintf(p, n, "/json/languages?order=stationcount&reverse=true&hidebroken=true&limit=%d", q->limit > 0 ? q->limit : 200); break;
    default: p[0] = 0;
    }
}
static void do_click(mm_radiodir *d, const req *q, mm_rresult *r)
{
    char a[160], path[256], base[160], url[512];
    enc(a, sizeof a, q->arg);
    snprintf(path, sizeof path, "/json/url/%s", a);
    for (int try = 0; server(d, try, base, sizeof base); try++) {
        snprintf(url, sizeof url, "%s%s", base, path);
        mm_http_resp h;
        if (mm_http_fetch(url, d->ua, "application/json", 15, 1 << 16, &h) == 0 && h.status == 200 && h.body) {
            mm_json *j = mm_json_parse(h.body, h.n);
            const char *u = j ? mm_json_str(j, "url") : NULL;
            if (u) snprintf(r->path, sizeof r->path, "%s", u);
            mm_json_free(j);
            mm_http_resp_free(&h);
            return;
        }
        mm_http_resp_free(&h);
        server_failed(d, try);
    }
    r->err = 1;
}
static void do_logo(mm_radiodir *d, const req *q, mm_rresult *r)
{
    if (strncmp(q->arg, "http://", 7) && strncmp(q->arg, "https://", 8)) { r->err = 1; return; }
    char file[900], neg[960];
    snprintf(file, sizeof file, "%s/logos/%016llx", d->cache, (unsigned long long)fnv(q->arg));
    snprintf(neg, sizeof neg, "%s.none", file);
    struct stat st;
    if (!stat(file, &st) && now_s() - st.st_mtime < LOGO_TTL) { scpy(r->path, sizeof r->path, file); return; }
    if (!stat(neg, &st) && now_s() - st.st_mtime < LOGO_NEG) { r->err = 1; return; }
    mm_http_resp h;
    if (mm_http_fetch(q->arg, d->ua, "image/*", 15, LOGO_MAX, &h) == 0 && h.status == 200 && h.body && h.n > 0 &&
        write_file(file, h.body, h.n) == 0) {
        unlink(neg);
        scpy(r->path, sizeof r->path, file);
    } else if (!stat(file, &st)) scpy(r->path, sizeof r->path, file);
    else { write_file(neg, "", 0); r->err = 1; }
    mm_http_resp_free(&h);
}
static void run(mm_radiodir *d, const req *q, mm_rresult *r)
{
    if (q->kind == MM_RB_CLICK) { do_click(d, q, r); return; }
    if (q->kind == MM_RB_LOGO) { do_logo(d, q, r); return; }
    char path[2048];
    list_path(q, path, sizeof path);
    if (!path[0]) { r->err = 1; return; }
    int facet = q->kind == MM_RB_TAGS || q->kind == MM_RB_COUNTRIES || q->kind == MM_RB_LANGUAGES;
    size_t n = 0;
    char *b = api_get(d, path, facet ? FACET_TTL : LIST_TTL, &n, &r->stale, r->msg, sizeof r->msg);
    if (!b) { r->err = 1; if (!r->msg[0]) snprintf(r->msg, sizeof r->msg, "The station directory could not be reached."); return; }
    if (facet) facets(r, b, n, q->kind == MM_RB_COUNTRIES ? "iso_3166_1" : q->kind == MM_RB_LANGUAGES ? "iso_639" : NULL);
    else stations(r, b, n);
    free(b);
}
static void *worker(void *p)
{
    mm_radiodir *d = p;
    pthread_mutex_lock(&d->mu);
    for (;;) {
        while (!d->quit && !d->head) pthread_cond_wait(&d->cv, &d->mu);
        if (d->quit) break;
        req *q = d->head;
        d->head = q->next;
        if (!d->head) d->tail = NULL;
        pthread_mutex_unlock(&d->mu);
        mm_rresult *r = calloc(1, sizeof *r);
        if (r) {
            r->kind = q->kind; r->id = q->id;
            snprintf(r->arg, sizeof r->arg, "%s", q->arg);
            run(d, q, r);
        }
        free(q);
        pthread_mutex_lock(&d->mu);
        if (r && !d->quit) {
            if (d->nout == d->capout) {
                int nc = d->capout ? d->capout * 2 : 16;
                mm_rresult **o = realloc(d->out, (size_t)nc * sizeof *o);
                if (o) { d->out = o; d->capout = nc; }
            }
            if (d->nout < d->capout) {
                d->out[d->nout++] = r; r = NULL;
                char c = 1;
                if (write(d->pipe[1], &c, 1) < 0) { }
            }
        }
        if (r) mm_rresult_free(r);
    }
    pthread_mutex_unlock(&d->mu);
    return NULL;
}
mm_radiodir *mm_radiodir_new(const char *cache, const char *version)
{
    mm_radiodir *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    if (pipe2(d->pipe, O_NONBLOCK | O_CLOEXEC)) { free(d); return NULL; }
    pthread_mutex_init(&d->mu, NULL);
    pthread_cond_init(&d->cv, NULL);
    snprintf(d->cache, sizeof d->cache, "%s", cache);
    snprintf(d->ua, sizeof d->ua, "%s", version);
    char sub[800];
    snprintf(sub, sizeof sub, "%s/api", cache); mm_mkdirs(sub);
    snprintf(sub, sizeof sub, "%s/logos", cache); mm_mkdirs(sub);
    mm_http_global_init();
    for (int i = 0; i < WORKERS; i++) if (!pthread_create(&d->th[d->nth], NULL, worker, d)) d->nth++;
    if (!d->nth) { mm_radiodir_free(d); return NULL; }
    return d;
}
void mm_radiodir_free(mm_radiodir *d)
{
    if (!d) return;
    pthread_mutex_lock(&d->mu);
    d->quit = 1;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
    for (int i = 0; i < d->nth; i++) pthread_join(d->th[i], NULL);
    while (d->head) { req *q = d->head; d->head = q->next; free(q); }
    for (int i = 0; i < d->nout; i++) mm_rresult_free(d->out[i]);
    free(d->out);
    close(d->pipe[0]); close(d->pipe[1]);
    pthread_mutex_destroy(&d->mu);
    pthread_cond_destroy(&d->cv);
    free(d);
}
int mm_radiodir_fd(mm_radiodir *d) { return d ? d->pipe[0] : -1; }
unsigned mm_radiodir_ask(mm_radiodir *d, int kind, const char *arg, int max_kbps, int offset, int limit)
{
    if (!d) return 0;
    req *q = calloc(1, sizeof *q);
    if (!q) return 0;
    q->kind = kind; q->max_kbps = max_kbps; q->offset = offset; q->limit = limit;
    snprintf(q->arg, sizeof q->arg, "%s", arg ? arg : "");
    pthread_mutex_lock(&d->mu);
    q->id = ++d->next_id ? d->next_id : ++d->next_id;
    if (d->tail) d->tail->next = q; else d->head = q;
    d->tail = q;
    unsigned id = q->id;
    pthread_cond_signal(&d->cv);
    pthread_mutex_unlock(&d->mu);
    return id;
}
void mm_radiodir_drop(mm_radiodir *d)
{
    if (!d) return;
    pthread_mutex_lock(&d->mu);
    req **pp = &d->head, *last = NULL;
    while (*pp) {
        req *q = *pp;
        if (q->kind != MM_RB_CLICK) { *pp = q->next; free(q); }
        else { last = q; pp = &q->next; }
    }
    d->tail = last;
    pthread_mutex_unlock(&d->mu);
}
mm_rresult *mm_radiodir_take(mm_radiodir *d)
{
    if (!d) return NULL;
    char c;
    while (read(d->pipe[0], &c, 1) == 1) {}
    pthread_mutex_lock(&d->mu);
    mm_rresult *r = NULL;
    if (d->nout) {
        r = d->out[0];
        memmove(d->out, d->out + 1, (size_t)(d->nout - 1) * sizeof *d->out);
        d->nout--;
        if (d->nout) { c = 1; if (write(d->pipe[1], &c, 1) < 0) {} }
    }
    pthread_mutex_unlock(&d->mu);
    return r;
}
void mm_rresult_free(mm_rresult *r)
{
    if (!r) return;
    free(r->st); free(r->fa); free(r);
}
