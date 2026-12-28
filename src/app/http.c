#include "http.h"
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
static int g_init;
int mm_http_global_init(void)
{
    if (g_init) return 0;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return -1;
    g_init = 1;
    return 0;
}
typedef struct { mm_http_resp *r; size_t max, cap; int toobig; } sink;
static size_t on_body(char *p, size_t sz, size_t nm, void *u)
{
    sink *s = u;
    size_t k = sz * nm;
    if (s->r->n + k > s->max) { s->toobig = 1; return 0; }
    if (s->r->n + k + 1 > s->cap) {
        size_t nc = (s->r->n + k + 1) * 2;
        if (nc > s->max + 1) nc = s->max + 1;
        char *b = realloc(s->r->body, nc);
        if (!b) return 0;
        s->r->body = b; s->cap = nc;
    }
    memcpy(s->r->body + s->r->n, p, k);
    s->r->n += k;
    s->r->body[s->r->n] = 0;
    return k;
}
static size_t on_header(char *p, size_t sz, size_t nm, void *u)
{
    mm_http_resp *r = u;
    size_t k = sz * nm;
    if (k >= 5 && !strncmp(p, "HTTP/", 5)) {
        r->retry_after_s = -1; r->ctype[0] = 0;
        r->rl_zone[0] = 0; r->rl_limit = r->rl_remaining = r->rl_reset = -1;
        return k;
    }
    if (k > 17 && !strncasecmp(p, "X-RateLimit-", 12)) {
        const char *n = p + 12, *c = memchr(p, ':', k);
        if (c) {
            char v[64];
            const char *s = c + 1;
            while (s < p + k && (*s == ' ' || *s == '\t')) s++;
            size_t l = 0;
            while (s + l < p + k && s[l] != '\r' && s[l] != '\n' && l < sizeof v - 1) l++;
            memcpy(v, s, l); v[l] = 0;
            if (!strncasecmp(n, "Zone:", 5)) snprintf(r->rl_zone, sizeof r->rl_zone, "%.47s", v);
            else if (!strncasecmp(n, "Limit:", 6)) r->rl_limit = strtol(v, NULL, 10);
            else if (!strncasecmp(n, "Remaining:", 10)) r->rl_remaining = strtol(v, NULL, 10);
            else if (!strncasecmp(n, "Reset:", 6)) r->rl_reset = strtol(v, NULL, 10);
        }
        return k;
    }
    if (k > 12 && !strncasecmp(p, "Retry-After:", 12)) {
        char v[96];
        size_t l = k - 12 < sizeof v - 1 ? k - 12 : sizeof v - 1;
        memcpy(v, p + 12, l); v[l] = 0;
        char *s = v;
        while (*s == ' ' || *s == '\t') s++;
        char *e = s + strlen(s);
        while (e > s && (e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' ')) *--e = 0;
        if (*s >= '0' && *s <= '9') r->retry_after_s = strtol(s, NULL, 10);
        else {
            time_t t = curl_getdate(s, NULL), now = time(NULL);
            if (t > 0) r->retry_after_s = t > now ? (long)(t - now) : 0;
        }
    }
    if (k > 13 && !strncasecmp(p, "Content-Type:", 13)) {
        const char *s = p + 13;
        while (*s == ' ') s++;
        size_t l = 0;
        while (s + l < p + k && s[l] != '\r' && s[l] != '\n' && l < sizeof r->ctype - 1) l++;
        memcpy(r->ctype, s, l); r->ctype[l] = 0;
    }
    return k;
}
static int http_err(CURLcode e, int toobig, int proxy_status)
{
    if (toobig) return MM_HTTP_E_TOOBIG;
    if (proxy_status) return MM_HTTP_E_PROXY;
    switch (e) {
    case CURLE_OUT_OF_MEMORY: case CURLE_FAILED_INIT: return MM_HTTP_E_INTERNAL;
    case CURLE_COULDNT_RESOLVE_PROXY: return MM_HTTP_E_PROXY_DNS;
    case CURLE_COULDNT_RESOLVE_HOST: return MM_HTTP_E_DNS;
    case CURLE_COULDNT_CONNECT: return MM_HTTP_E_CONNECT;
    case CURLE_OPERATION_TIMEDOUT: return MM_HTTP_E_TIMEOUT;
    case CURLE_SSL_CONNECT_ERROR: case CURLE_PEER_FAILED_VERIFICATION: case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CIPHER: case CURLE_SSL_CACERT_BADFILE: case CURLE_SSL_ISSUER_ERROR:
    case CURLE_SSL_PINNEDPUBKEYNOTMATCH: case CURLE_SSL_INVALIDCERTSTATUS: case CURLE_USE_SSL_FAILED:
    case CURLE_SSL_ENGINE_NOTFOUND: case CURLE_SSL_ENGINE_SETFAILED: case CURLE_SSL_CRL_BADFILE:
        return MM_HTTP_E_TLS;
    default: return MM_HTTP_E_NET;
    }
}
typedef struct { int (*cancel)(void *); void *cu; int hit; } cancel_ctx;
static int on_progress(void *u, curl_off_t dt, curl_off_t dn, curl_off_t ut, curl_off_t un)
{
    (void)dt; (void)dn; (void)ut; (void)un;
    cancel_ctx *k = u;
    if (k->cancel(k->cu)) { k->hit = 1; return 1; }
    return 0;
}
int mm_http_do(const mm_http_req *q, mm_http_resp *r)
{
    memset(r, 0, sizeof *r);
    r->retry_after_s = -1;
    r->rl_limit = r->rl_remaining = r->rl_reset = -1;
    if (mm_http_global_init()) { r->err = MM_HTTP_E_INTERNAL; return -1; }
    CURL *c = curl_easy_init();
    if (!c) { r->err = MM_HTTP_E_INTERNAL; return -1; }
    sink s = { r, q->max ? q->max : (1u << 20), 0, 0 };
    struct curl_slist *h = NULL;
    char acc[160], ct[160];
    if (q->accept) { snprintf(acc, sizeof acc, "Accept: %s", q->accept); h = curl_slist_append(h, acc); }
    for (int i = 0; q->headers && q->headers[i]; i++) h = curl_slist_append(h, q->headers[i]);
    int post = q->method && !strcasecmp(q->method, "POST");
    if (post && q->body_type) { snprintf(ct, sizeof ct, "Content-Type: %s", q->body_type); h = curl_slist_append(h, ct); }
    curl_easy_setopt(c, CURLOPT_URL, q->url);
    if (post) {
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, q->body ? q->body : "");
    } else curl_easy_setopt(c, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    if (q->user_agent) curl_easy_setopt(c, CURLOPT_USERAGENT, q->user_agent);
    if (h) curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    if (q->userpwd) { curl_easy_setopt(c, CURLOPT_HTTPAUTH, (long)CURLAUTH_BASIC); curl_easy_setopt(c, CURLOPT_USERPWD, q->userpwd); }
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, (long)(q->timeout_s > 0 ? q->timeout_s : 20));
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &s);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, r);
    cancel_ctx kc = { q->cancel, q->cu, 0 };
    if (q->cancel) {
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &kc);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    }
    char eb[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, eb);
    CURLcode e;
    if (q->cancel) {
        CURLM *m = curl_multi_init();
        e = CURLE_FAILED_INIT;
        if (m && curl_multi_add_handle(m, c) == CURLM_OK) {
            int running = 1;
            while (running) {
                if (curl_multi_perform(m, &running) != CURLM_OK) break;
                if (!running) break;
                if (q->cancel(q->cu)) { kc.hit = 1; break; }
                curl_multi_poll(m, NULL, 0, 100, NULL);
            }
            CURLMsg *msg; int left;
            e = kc.hit ? CURLE_ABORTED_BY_CALLBACK : CURLE_FAILED_INIT;
            while (!kc.hit && (msg = curl_multi_info_read(m, &left)))
                if (msg->msg == CURLMSG_DONE && msg->easy_handle == c) e = msg->data.result;
            curl_multi_remove_handle(m, c);
        }
        if (m) curl_multi_cleanup(m);
    } else e = curl_easy_perform(c);
    long code = 0, cc = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_getinfo(c, CURLINFO_HTTP_CONNECTCODE, &cc);
    curl_slist_free_all(h);
    curl_easy_cleanup(c);
    if (e != CURLE_OK) {
        free(r->body); r->body = NULL; r->n = 0;
        r->status = 0;
        snprintf(r->error, sizeof r->error, "%s", eb[0] ? eb : curl_easy_strerror(e));
        r->curl_code = (int)e;
        if (cc && (cc < 200 || cc >= 300)) r->proxy_status = (int)cc;
        r->err = kc.hit ? MM_HTTP_E_CANCELLED : http_err(e, s.toobig, r->proxy_status);
        return -1;
    }
    r->status = (int)code;
    return 0;
}
int mm_http_fetch(const char *url, const char *user_agent, const char *accept, int timeout_s,
                  size_t max, mm_http_resp *r)
{
    mm_http_req q = { "GET", url, user_agent, accept, NULL, NULL, NULL, NULL, timeout_s, max, NULL, NULL };
    return mm_http_do(&q, r);
}
int mm_http_fetch_c(const char *url, const char *user_agent, const char *accept, int timeout_s,
                    size_t max, int (*cancel)(void *), void *cu, mm_http_resp *r)
{
    mm_http_req q = { "GET", url, user_agent, accept, NULL, NULL, NULL, NULL, timeout_s, max, cancel, cu };
    return mm_http_do(&q, r);
}
void mm_http_resp_free(mm_http_resp *r)
{
    free(r->body);
    r->body = NULL; r->n = 0;
}
void mm_url_escape(const char *in, char *out, size_t n)
{
    static const char hx[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 4 < n; p++) {
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || strchr("-._~", *p)) out[o++] = (char)*p;
        else { out[o++] = '%'; out[o++] = hx[*p >> 4]; out[o++] = hx[*p & 15]; }
    }
    out[o] = 0;
}
const char *mm_http_reason(int s)
{
    switch (s) {
    case 400: return "Bad Request"; case 401: return "Unauthorized"; case 403: return "Forbidden";
    case 404: return "Not Found"; case 407: return "Proxy Authentication Required"; case 429: return "Too Many Requests";
    case 500: return "Internal Server Error"; case 502: return "Bad Gateway"; case 503: return "Service Unavailable";
    case 504: return "Gateway Timeout";
    default: return "";
    }
}
int mm_http_failure_blocked(const mm_http_resp *r)
{
    return !r->status && (r->err == MM_HTTP_E_TLS || (r->err == MM_HTTP_E_PROXY && r->proxy_status < 500));
}
void mm_http_describe_failure(const mm_http_resp *r, const char *service, char *out, size_t n)
{
    const char *e = r->error[0] ? r->error : "no details";
    const char *rs = mm_http_reason(r->proxy_status);
    switch (r->err) {
    case MM_HTTP_E_PROXY:
        if (r->proxy_status == 407) snprintf(out, n, "the proxy asks for a login before it connects to %s (407 %s)", service, rs);
        else if (r->proxy_status >= 500) snprintf(out, n, "the proxy could not reach %s (it answered %d%s%s)", service, r->proxy_status, rs[0] ? " " : "", rs);
        else snprintf(out, n, "the proxy refused the connection to %s (it answered %d%s%s)", service, r->proxy_status, rs[0] ? " " : "", rs);
        break;
    case MM_HTTP_E_PROXY_DNS: snprintf(out, n, "the proxy's name did not resolve (%.120s)", e); break;
    case MM_HTTP_E_DNS: snprintf(out, n, "the name did not resolve: no network, or DNS (%.120s)", e); break;
    case MM_HTTP_E_CONNECT: snprintf(out, n, "no connection (%.140s)", e); break;
    case MM_HTTP_E_TIMEOUT: snprintf(out, n, "no answer in time (%.140s)", e); break;
    case MM_HTTP_E_TLS: snprintf(out, n, "the secure connection to %s could not be made or verified (%.120s)", service, e); break;
    case MM_HTTP_E_TOOBIG: snprintf(out, n, "%s's answer was larger than allowed", service); break;
    case MM_HTTP_E_INTERNAL: snprintf(out, n, "the request could not be made (%.120s)", e); break;
    case MM_HTTP_E_CANCELLED: snprintf(out, n, "stopped here before %s answered", service); break;
    default: snprintf(out, n, "the connection broke off (%.140s)", e); break;
    }
}
