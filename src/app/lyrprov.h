#ifndef MMJB_LYRPROV_H
#define MMJB_LYRPROV_H
#include "../ui/dialog.h"
#include "lyrics.h"
typedef struct mm_lyrprov mm_lyrprov;
mm_lyrprov *mm_lyrprov_new(const mm_lyr_query *q);
void mm_lyrprov_free(mm_lyrprov *p);
mm_dlg *mm_lyrprov_dialog(mm_lyrprov *p);
enum { MM_LP_REDRAW = 1, MM_LP_CLOSE = 2 };
int mm_lyrprov_event(mm_lyrprov *p, int res);
int mm_lyrprov_result(mm_lyrprov *p, const mm_lyr_result *r);
#endif
