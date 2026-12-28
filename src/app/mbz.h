#ifndef MMJB_MBZ_H
#define MMJB_MBZ_H
#include "json.h"
#include "../cd/cdtoc.h"
int mm_mb_discid(const mm_cd_disc *d, char id[32], char *toc, size_t tocn);
int mm_mb_discid_raw(int first, int last, int leadout, const int *offsets, char id[32]);
typedef struct {
    char release[40], group[40];
    int front;
    int score;
} mm_mb_pick;
int mm_mb_pick_disc(const mm_json *resp, const char *discid, int ntracks, mm_mb_pick *out);
int mm_mb_pick_search(const mm_json *resp, const char *album, const char *artist, int ntracks, mm_mb_pick *out);
void mm_mb_norm(const char *in, char *out, size_t n);
void mm_mb_quote(const char *in, char *out, size_t n);
int mm_mb_is_id(const char *s);
#endif
