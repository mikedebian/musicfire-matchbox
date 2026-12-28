#include "cdspeed.h"
#include <cdio/mmc.h>
#include <cdio/mmc_ll_cmds.h>
#include <cdio/mmc_hl_cmds.h>
#include <string.h>
int mm_cd_speed_of_index(int index)
{
    if (index <= 0 || index > 4) return 0;
    return 5 - index;
}
int mm_cd_parse_caps(const unsigned char *b, int n, int *max_kbs, int *cur_kbs)
{
    *max_kbs = *cur_kbs = 0;
    if (n < 8) return -1;
    int bd = (b[6] << 8) | b[7];
    const unsigned char *p = b + 8 + bd;
    int left = n - 8 - bd;
    if (left < 16 || (p[0] & 0x3f) != 0x2a) return -1;
    *max_kbs = (p[8] << 8) | p[9];
    *cur_kbs = (p[14] << 8) | p[15];
    return 0;
}
static void read_caps(CdIo_t *cdio, mm_cd_speed_result *r)
{
    unsigned char b[64];
    memset(b, 0, sizeof b);
    if (mmc_mode_sense_10(cdio, b, sizeof b, CDIO_MMC_CAPABILITIES_PAGE) == DRIVER_OP_SUCCESS)
        mm_cd_parse_caps(b, sizeof b, &r->max_kbs, &r->cur_kbs);
}
int mm_cd_set_speed(CdIo_t *cdio, int x, mm_cd_speed_result *r)
{
    mm_cd_speed_result tmp;
    if (!r) r = &tmp;
    memset(r, 0, sizeof *r);
    if (!cdio) return -1;
    r->asked_kbs = x > 0 ? x * 353 / 2 + 1 : 0xffff;
    if (mmc_set_speed(cdio, r->asked_kbs, 0) == DRIVER_OP_SUCCESS) r->how = 1;
    else if (cdio_set_speed(cdio, x > 0 ? x : 0) == DRIVER_OP_SUCCESS) r->how = 2;
    read_caps(cdio, r);
    return r->how ? 0 : -1;
}
