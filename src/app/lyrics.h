#ifndef MMJB_LYRICS_H
#define MMJB_LYRICS_H
#include <stddef.h>
typedef struct mm_lyr_query {
    char title[256], artist[256], album[256], album_artist[256];
    int duration_s;
    int track;
} mm_lyr_query;
enum { MM_LYR_AUTH_NONE, MM_LYR_AUTH_HEADER, MM_LYR_AUTH_QUERY, MM_LYR_AUTH_BASIC, MM_LYR_AUTH_CUSTOM };
enum { MM_LYR_FMT_TEXT, MM_LYR_FMT_JSON, MM_LYR_FMT_XML };
typedef struct {
    char id[24];
    char name[64];
    int enabled, builtin;
    char method[8];
    char url[512];
    char params[1024];
    char headers[1024];
    char body[1024];
    int auth;
    char auth_name[64];
    char user[128];
    int format;
    char path[128];
    char title_path[128], artist_path[128], duration_path[128];
    int rate_ms;
} mm_lyr_provider;
enum {
    MM_LYR_FOUND = 1,
    MM_LYR_UNVERIFIED,
    MM_LYR_INSTRUMENTAL,
    MM_LYR_NONE,
    MM_LYR_UNCERTAIN,
    MM_LYR_FAILED
};
typedef struct mm_lyr_result {
    unsigned token;
    int status;
    char *text;
    char provider[64];
    char message[256];
} mm_lyr_result;
int mm_lyr_count(void);
const mm_lyr_provider *mm_lyr_get(int i);
int mm_lyr_set(int i, const mm_lyr_provider *p);
void mm_lyr_remove(int i);
void mm_lyr_move(int i, int delta);
int mm_lyr_save(void);
void mm_lyr_new_provider(mm_lyr_provider *p);
int mm_lyr_set_secret(const char *id, const char *secret);
int mm_lyr_has_secret(const char *id);
int mm_lyr_keyring_available(void);
int mm_lyr_start(const char *config_dir, const char *cache_dir);
void mm_lyr_stop(void);
int mm_lyr_fd(void);
unsigned mm_lyr_request(const mm_lyr_query *q, int explicit_, int provider);
int mm_lyr_take(mm_lyr_result *r);
void mm_lyr_expand(const char *tpl, const mm_lyr_query *q, const char *secret, int mode, char *out, size_t n);
int mm_lyr_plain(const char *in, size_t n, char **out);
int mm_lyr_match(const mm_lyr_query *q, const char *title, const char *artist, const char *album, double duration);
#endif
