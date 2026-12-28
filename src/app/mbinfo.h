#ifndef MMJB_MBINFO_H
#define MMJB_MBINFO_H
#include <stddef.h>
typedef enum { MM_MBI_SEARCH, MM_MBI_ARTIST, MM_MBI_RELEASE, MM_MBI_RECORDING, MM_MBI_KINDS } mm_mbi_kind;
typedef enum {
    MM_MBI_OK = 1,
    MM_MBI_NONE,
    MM_MBI_OFFLINE,
    MM_MBI_BUSY,
    MM_MBI_ERROR,
    MM_MBI_WAITING,
    MM_MBI_BLOCKED
} mm_mbi_state;
int mm_mbi_start(const char *dir, const char *base);
void mm_mbi_set_user_agent(const char *ua);
int mm_mbi_cached(mm_mbi_kind k, const char *key, char **json);
unsigned mm_mbi_fetch(mm_mbi_kind k, const char *key, int refresh);
int mm_mbi_take_why(unsigned *token, mm_mbi_kind *k, char *key, size_t kn, mm_mbi_state *st, char *why, size_t wn);
int mm_mbi_clear(void);
int mm_mbi_url(const char *base, mm_mbi_kind k, const char *key, char *out, size_t n);
void mm_mbi_search_title(const char *artist, const char *title, char *out, size_t n);
#endif
