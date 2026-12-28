#ifndef MMJB_CDSPEED_H
#define MMJB_CDSPEED_H
#include <cdio/cdio.h>
typedef struct {
    int asked_kbs;
    int how;
    int max_kbs;
    int cur_kbs;
} mm_cd_speed_result;
int mm_cd_set_speed(CdIo_t *cdio, int x, mm_cd_speed_result *r);
int mm_cd_speed_of_index(int index);
int mm_cd_parse_caps(const unsigned char *buf, int n, int *max_kbs, int *cur_kbs);
#endif
