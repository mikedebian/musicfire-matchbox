#ifndef MMJB_AUTODJ_H
#define MMJB_AUTODJ_H
enum { MM_ADJ_ALBUM, MM_ADJ_ARTIST, MM_ADJ_GENRE, MM_ADJ_TEMPO, MM_ADJ_MOOD, MM_ADJ_SITUATION,
       MM_ADJ_PREFERENCE, MM_ADJ_NFIELDS };
typedef struct {
    const char *path;
    const char *v[MM_ADJ_NFIELDS];
    int ms;
} mm_adj_track;
typedef struct { char **s; int n; } mm_adj_list;
int mm_adj_values(const mm_adj_track *t, int n, int field, mm_adj_list *out);
void mm_adj_list_free(mm_adj_list *l);
typedef struct {
    int on;
    int field;
    int and_not;
    const char *const *sel;
    int nsel;
} mm_adj_crit;
int mm_adj_matches(const mm_adj_track *t, const mm_adj_crit *c);
int mm_adj_match(const mm_adj_track *t, int n, const mm_adj_crit c[3], int *out);
int mm_adj_query(const mm_adj_track *t, int n, const mm_adj_crit c[3], double hours, unsigned *seed,
                  int *out, long long *total_ms);
void mm_adj_shuffle(int *a, int n, unsigned *seed);
#endif
