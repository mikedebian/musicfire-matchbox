#ifndef MMJB_ARTWORK_H
#define MMJB_ARTWORK_H
#include "../gfx/canvas.h"
#include "../cd/cdtoc.h"
typedef enum { MM_ART_NONE = 0, MM_ART_EMBEDDED, MM_ART_LOCAL, MM_ART_CACHED, MM_ART_ONLINE } mm_art_source;
typedef struct {
    int online;
    char mb_url[256];
    char caa_url[256];
    char cache_dir[1024];
    int timeout_s;
    int max_px;
    int rate_ms;
    int settle_ms;
} mm_art_cfg;
typedef struct {
    unsigned requests, answers;
    unsigned mb_requests, caa_requests;
    unsigned held;
    unsigned retries;
} mm_art_stats;
typedef struct {
    unsigned id;
    mm_art_source src;
    mm_canvas img;
    char album[512];
} mm_art_result;
void mm_art_defaults(mm_art_cfg *c);
int mm_art_start(const mm_art_cfg *c, const char *contact);
void mm_art_set_contact(const char *contact);
void mm_art_make_user_agent(const char *contact, char *out, size_t n);
void mm_art_stop(void);
int mm_art_fd(void);
unsigned mm_art_request_file(const char *path);
unsigned mm_art_request_cd(const mm_cd_disc *d);
int mm_art_take(mm_art_result *r);
void mm_art_album_key(const char *path, char *out, size_t n);
int mm_art_file_recording_id(const char *path, char *out, size_t n);
#endif
