#ifndef MMJB_LIBRARY_H
#define MMJB_LIBRARY_H
#include "tags.h"
typedef struct {
    const char *title, *artist, *album, *genre, *mood, *pref, *situation, *tempo;
    const char *commercial, *artist_url, *file_url, *mode;
    int track, year;
} mm_ltag;
typedef struct {
    char *path;
    mm_ltag tag;
    char *blk;
    int ms, kbps;
    long long added;
    int cd;
    struct mm_ddfx *ddf;
} mm_libtrack;
typedef struct {
    mm_libtrack *t;
    int n, cap;
    char file[1024];
    int gen;
    int ddf;
    unsigned char ddf_hdr[0x400];
} mm_library;
mm_library *mm_lib_open(void);
int mm_lib_use_ddf(mm_library *l, const char *path);
void mm_lib_set_tag(mm_libtrack *t, const mm_tag *g);
void mm_lib_get_tag(const mm_libtrack *t, mm_tag *g);
void mm_lib_free(mm_library *l);
int mm_lib_save(mm_library *l);
int mm_lib_find(const mm_library *l, const char *path);
int mm_lib_put(mm_library *l, const char *path, const mm_fileinfo *fi, const mm_tag *use);
void mm_lib_remove(mm_library *l, int idx);
struct mm_cd_disc;
void mm_lib_set_cd(mm_library *l, const char *dev, const struct mm_cd_disc *d);
int mm_lib_is_audio_file(const char *path);
void mm_lib_field(const mm_libtrack *t, int field, char *out, size_t n);
int mm_libui_get(int *view, int *cols, int max);
void mm_libui_set(int view, const int *cols, int ncols);
#endif
