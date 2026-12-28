#ifndef MMJB_HTTP_H
#define MMJB_HTTP_H
#include <stddef.h>
typedef struct {
    int status;
    int err;
    long retry_after_s;
    char *body;
    size_t n;
    char ctype[96];
    char error[160];
    int curl_code;
    int proxy_status;
    char rl_zone[48];
    long rl_limit, rl_remaining, rl_reset;
} mm_http_resp;
enum {
    MM_HTTP_E_NONE = 0,
    MM_HTTP_E_NET,
    MM_HTTP_E_TOOBIG,
    MM_HTTP_E_INTERNAL,
    MM_HTTP_E_DNS,
    MM_HTTP_E_CONNECT,
    MM_HTTP_E_TIMEOUT,
    MM_HTTP_E_TLS,
    MM_HTTP_E_PROXY,
    MM_HTTP_E_PROXY_DNS,
    MM_HTTP_E_CANCELLED
};
int mm_http_global_init(void);
int mm_http_fetch(const char *url, const char *user_agent, const char *accept, int timeout_s,
                   size_t max, mm_http_resp *r);
int mm_http_fetch_c(const char *url, const char *user_agent, const char *accept, int timeout_s,
                     size_t max, int (*cancel)(void *), void *cu, mm_http_resp *r);
void mm_http_resp_free(mm_http_resp *r);
typedef struct {
    const char *method, *url, *user_agent, *accept;
    const char *const *headers;
    const char *body, *body_type;
    const char *userpwd;
    int timeout_s;
    size_t max;
    int (*cancel)(void *);
    void *cu;
} mm_http_req;
int mm_http_do(const mm_http_req *q, mm_http_resp *r);
void mm_http_describe_failure(const mm_http_resp *r, const char *service, char *out, size_t n);
int mm_http_failure_blocked(const mm_http_resp *r);
const char *mm_http_reason(int status);
void mm_url_escape(const char *in, char *out, size_t n);
#endif
