#ifndef MMJB_RADIODIR_H
#define MMJB_RADIODIR_H
typedef struct {
    char uuid[40];
    char name[160];
    char url[1024];
    char homepage[512];
    char favicon[512];
    char tags[256];
    char cc[4];
    char country[64];
    char language[128];
    char codec[16];
    int bitrate;
    int hls, ok;
    int clicks, votes;
    char changed[24];
} mm_rstation;
typedef struct { char name[96]; char code[8]; int count; } mm_rfacet;
enum {
    MM_RB_TOP,
    MM_RB_VOTES,
    MM_RB_RECENT,
    MM_RB_SEARCH,
    MM_RB_TAG,
    MM_RB_COUNTRY,
    MM_RB_LANGUAGE,
    MM_RB_BYUUID,
    MM_RB_TAGS,
    MM_RB_COUNTRIES,
    MM_RB_LANGUAGES,
    MM_RB_CLICK,
    MM_RB_LOGO
};
typedef struct {
    int kind;
    unsigned id;
    int err;
    int stale;
    char msg[200];
    mm_rstation *st; int nst;
    mm_rfacet *fa; int nfa;
    char arg[512];
    char path[1024];
} mm_rresult;
typedef struct mm_radiodir mm_radiodir;
mm_radiodir *mm_radiodir_new(const char *cache, const char *version);
void mm_radiodir_free(mm_radiodir *d);
int mm_radiodir_fd(mm_radiodir *d);
unsigned mm_radiodir_ask(mm_radiodir *d, int kind, const char *arg, int max_kbps, int offset, int limit);
void mm_radiodir_drop(mm_radiodir *d);
mm_rresult *mm_radiodir_take(mm_radiodir *d);
void mm_rresult_free(mm_rresult *r);
#endif
