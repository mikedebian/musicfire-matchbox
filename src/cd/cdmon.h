#ifndef MMJB_CDMON_H
#define MMJB_CDMON_H
#include "cdtoc.h"
#include "../audio/devices.h"
typedef struct mm_cdmon mm_cdmon;
mm_cdmon *mm_cdmon_new(void);
void mm_cdmon_free(mm_cdmon *m);
void mm_cdmon_set_device(mm_cdmon *m, const char *dev);
const char *mm_cdmon_device(const mm_cdmon *m);
void mm_cdmon_set_cddb(mm_cdmon *m, int enabled, const mm_cddb_cfg *cfg);
int mm_cdmon_poll(mm_cdmon *m);
int mm_cdmon_fd(const mm_cdmon *m);
int mm_cdmon_collect(mm_cdmon *m);
void mm_cdmon_rescan(mm_cdmon *m, int force_cddb);
const mm_cd_disc *mm_cdmon_disc(const mm_cdmon *m);
int mm_cdmon_generation(const mm_cdmon *m);
const char *mm_cdmon_status(const mm_cdmon *m);
void mm_cdmon_rename(mm_cdmon *m, int track, const char *title);
#endif
