#ifndef MMJB_DDF_H
#define MMJB_DDF_H
#include "library.h"
#include <stddef.h>
#define MM_DDF_HDR 0x400
typedef struct mm_ddfx {
    char *f88, *f34c;
    char *track_s, *year_s;
    int plays;
    int f88_set, f34c_set;
} mm_ddfx;
enum { MM_DDF_OK = 0, MM_DDF_EOPEN = -1, MM_DDF_EPRE4X = -2, MM_DDF_EV1 = -3 , MM_DDF_EFORMAT = -4 };
int mm_ddf_load(const char *path, mm_library *l);
int mm_ddf_save(const char *path, const mm_library *l);
int mm_ddf_export(const char *path, const mm_library *l);
int mm_ddf_import(const char *path, mm_library *l);
int mm_ddf_create(const char *path);
void mm_ddfx_free(mm_ddfx *x);
typedef struct mm_ddf_v1 mm_ddf_v1;
int mm_ddf_v1_check(const char *path);
mm_ddf_v1 *mm_ddf_v1_begin(const char *path, mm_library *l);
int mm_ddf_v1_count(const mm_ddf_v1 *c);
int mm_ddf_v1_percent(const mm_ddf_v1 *c);
int mm_ddf_v1_step(mm_ddf_v1 *c);
int mm_ddf_v1_end(mm_ddf_v1 *c, int ok);
void mm_ddf_cp_to_utf8(const unsigned char *s, size_t n, char *out, size_t on);
void mm_ddf_utf8_to_cp(const char *s, char *out, size_t on);
#endif
