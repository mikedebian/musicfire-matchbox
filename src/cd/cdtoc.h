#ifndef MMJB_CDTOC_H
#define MMJB_CDTOC_H
#include <stddef.h>
#define MM_CD_MAX_TRACKS 99
typedef struct {
    int num;
    int lsn, sectors;
    int audio;
    char title[256], artist[256];
} mm_cd_track;
typedef struct mm_cd_disc {
    char dev[256];
    int ntracks;
    mm_cd_track t[MM_CD_MAX_TRACKS];
    int leadout;
    char artist[256], album[256], genre[64];
    int year;
    unsigned discid;
    char category[32];
    int have_cdtext, have_cddb;
} mm_cd_disc;
int mm_cd_read_toc(const char *dev, mm_cd_disc *d, char *err, size_t errn);
unsigned mm_cd_discid(const mm_cd_disc *d);
int mm_cd_eject(const char *dev);
void mm_cd_len_text(int sectors, char *out, size_t n);
void mm_cd_default_names(mm_cd_disc *d);
typedef struct {
    char server[128];
    char path[128];
    char proxy[128];
    int proxy_port;
    int timeout_s;
    char hello_user[64];
} mm_cddb_cfg;
void mm_cddb_defaults(mm_cddb_cfg *c);
int mm_cddb_lookup(const mm_cddb_cfg *c, mm_cd_disc *d, char *err, size_t errn);
int mm_cddb_parse(const char *xmcd, mm_cd_disc *d);
int mm_cddb_fits(const char *xmcd, const mm_cd_disc *d);
int mm_cddb_cache_load(mm_cd_disc *d);
void mm_cddb_cache_save(const mm_cd_disc *d, const char *xmcd);
#endif
