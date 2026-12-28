#ifndef MMJB_STAG_H
#define MMJB_STAG_H
#include "json.h"
enum { MM_STF_TITLE, MM_STF_ARTIST, MM_STF_ALBUM, MM_STF_TRACK, MM_STF_YEAR, MM_STF_GENRE, MM_STF_N };
typedef struct {
    char path[1024];
    char title[256], artist[256], album[256], genre[64];
    int track, year, ms;
} mm_st_file;
typedef struct { char title[256], artist[256], album[256]; int track; } mm_st_guess;
void mm_st_guess_names(const char *path, mm_st_guess *g);
typedef struct {
    int *files; int nf;
    char album[256], artist[256];
    char label[400];
} mm_st_group;
int mm_st_group_files(const mm_st_file *f, int n, mm_st_group **out);
void mm_st_groups_free(mm_st_group *g, int n);
typedef struct { char title[256], artist[256], recording[40]; int pos, medium, ms; } mm_st_rtrack;
typedef struct {
    char id[40], group[40], title[256], artist[256], date[16], genre[64], status[24], country[8];
    int year;
    mm_st_rtrack *t; int nt;
    int search_score;
} mm_st_release;
int mm_st_parse_release(const mm_json *j, mm_st_release *r);
void mm_st_release_free(mm_st_release *r);
int mm_st_search_releases(const mm_json *j, char (*ids)[40], int *scores, int max);
int mm_st_recording_releases(const mm_json *j, char (*ids)[40], int max);
int mm_st_release_query(const char *base, const char *album, const char *artist, char *out, size_t n);
int mm_st_recording_query(const char *base, const char *title, const char *artist, char *out, size_t n);
void mm_st_release_url(const char *base, const char *id, char *out, size_t n);
#define MM_ST_CANDIDATES 3
typedef int (*mm_st_fetch_fn)(void *u, const char *url, char **body, size_t *n);
int mm_st_find_releases(const char *base, const mm_st_group *g, const mm_st_file *f,
                         mm_st_fetch_fn fetch, void *u, char (*ids)[40], int max);
double mm_st_similar(const char *a, const char *b);
double mm_st_match(const mm_st_file *f, const mm_st_group *g, const mm_st_release *r, int *assign);
#define MM_ST_SURE 0.75
typedef struct {
    int file;
    int field;
    char cur[256], val[256];
    int missing;
    int check;
} mm_st_change;
int mm_st_changes(const mm_st_file *f, const mm_st_group *g, const mm_st_release *r, const int *assign,
                   double score, mm_st_change **out);
const char *mm_st_field_name(int field);
#endif
