#ifndef MMJB_RADIOMGR_H
#define MMJB_RADIOMGR_H
#include "../ui/dialog.h"
#include "radiodir.h"
int mm_rstore_count(void);
const mm_rstation *mm_rstore_get(int i);
int mm_rstore_add(const mm_rstation *s);
int mm_rstore_find(const char *uuid);
int mm_rstore_is_own(const mm_rstation *s);
typedef struct mm_radiomgr mm_radiomgr;
mm_radiomgr *mm_radiomgr_new(int sel, int new_one);
void mm_radiomgr_free(mm_radiomgr *g);
mm_dlg *mm_radiomgr_dialog(mm_radiomgr *g);
enum { MM_RM_REDRAW = 1, MM_RM_CLOSE = 2, MM_RM_CHANGED = 4, MM_RM_PLAY = 8 };
int mm_radiomgr_event(mm_radiomgr *g, int res);
int mm_radiomgr_play_index(const mm_radiomgr *g);
mm_dlg *mm_radiosearch_new(const char *last);
#endif
