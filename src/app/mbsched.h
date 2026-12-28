#ifndef MMJB_MBSCHED_H
#define MMJB_MBSCHED_H
#include <stddef.h>
#include "http.h"
typedef struct {
    int spacing_ms;
    int base_ms, cap_ms;
    int challenge_ms;
    long retry_after_cap_s;
    double jitter;
    int timeout_s;
} mm_mbs_cfg;
void mm_mbs_defaults(mm_mbs_cfg *c);
void mm_mbs_configure(const mm_mbs_cfg *c);
void mm_mbs_get_config(mm_mbs_cfg *c);
void mm_mbs_set_user_agent(const char *ua);
typedef enum {
    MM_MBS_OK = 1,
    MM_MBS_NOTFOUND,
    MM_MBS_TEMP,
    MM_MBS_CHALLENGE,
    MM_MBS_BAD,
    MM_MBS_REFUSED,
    MM_MBS_HELD,
    MM_MBS_CANCELLED,
    MM_MBS_UNREACHED,
    MM_MBS_BLOCKED
} mm_mbs_class;
int mm_mbs_get(const char *url, const char *accept, size_t max, int max_wait_s,
                int (*cancel)(void *), void *cu, mm_http_resp *r);
#define MM_MBS_OVERLOAD_TRIES 30
int mm_mbs_is_overload(const mm_http_resp *r);
void mm_mbs_unusable(void);
double mm_mbs_hold_left(void);
void mm_mbs_last_problem(char *out, size_t n);
int mm_mbs_hold_reason(char *out, size_t n, int *server_asked);
void mm_mbs_describe(const mm_http_resp *r, int cls, char *out, size_t n);
int mm_mbs_classify(const mm_http_resp *r);
long mm_mbs_backoff_ms(const mm_mbs_cfg *c, int n, double r);
#define MM_MBS_UA_NAME "MusicFireMatchbox"
void mm_mbs_make_user_agent(const char *contact, char *out, size_t n);
#endif
