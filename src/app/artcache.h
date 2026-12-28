#ifndef MMJB_ARTCACHE_H
#define MMJB_ARTCACHE_H
#include <stddef.h>
#define MM_AC_NEG_RETRY_S (30L * 24 * 3600)
enum { MM_ID_NONE = 0, MM_ID_OK, MM_ID_UNKNOWN, MM_ID_BAD };
typedef struct {
    int state;
    char release[40], group[40];
    int front;
    long t;
    char ver[24];
} mm_ident;
enum { MM_AO_NONE = 0, MM_AO_IMG, MM_AO_NOART, MM_AO_BAD };
typedef struct {
    int state;
    char file[128];
    long t;
    char ver[24];
} mm_artobj;
enum { MM_SVC_MB = 0, MM_SVC_CAA = 1, MM_SVC_N };
enum {
    MM_FAIL_TRANSIENT = 1,
    MM_FAIL_RATE,
    MM_FAIL_MALFORMED,
    MM_FAIL_REFUSED
};
void mm_ac_open(const char *dir, const char *ver);
void mm_ac_close(void);
long mm_ac_now(void);
int mm_ac_ident_get(const char *key, mm_ident *out);
void mm_ac_ident_put(const char *key, int state, const char *release, const char *group, int front);
int mm_ac_art_get(const char *obj, mm_artobj *out);
void mm_ac_art_put(const char *obj, int state, const char *file);
int mm_ac_group_release_art(const char *group, char *obj, size_t n);
long mm_ac_hold_until(int svc, unsigned ua_hash);
void mm_ac_fail(int svc, int why, long retry_after_s, unsigned ua_hash);
void mm_ac_success(int svc);
unsigned mm_ac_hash(const char *s);
#endif
