#ifndef MMJB_DSPUI_H
#define MMJB_DSPUI_H
#include "../ui/dialog.h"
#define MM_DSPUI_TPL 9300
typedef struct mm_dspui mm_dspui;
mm_dspui *mm_dspui_open(void);
void mm_dspui_free(mm_dspui *u);
mm_dlg *mm_dspui_dialog(mm_dspui *u);
int mm_dspui_result(mm_dspui *u, int res);
int mm_dspui_tick(mm_dspui *u);
int mm_dspui_needs_tick(const mm_dspui *u);
const char *mm_dspui_uri(const mm_dspui *u);
void mm_dspui_set_page(mm_dspui *u, int page);
#define MM_DSPUI_ROWS 12
#define MM_DSPUI_LABEL(r) (9400 + (r))
#define MM_DSPUI_CHECK(r) (9420 + (r))
#define MM_DSPUI_TRACK(r) (9440 + (r))
#define MM_DSPUI_EDIT(r) (9460 + (r))
#define MM_DSPUI_UNIT(r) (9480 + (r))
#define MM_DSPUI_COMBO(r) (9500 + (r))
#define MM_DSPUI_VALUE(r) (9520 + (r))
#define MM_DSPUI_BUTTON(r) (9540 + (r))
#define MM_DSPUI_PAGE 9302
#define MM_DSPUI_DEFAULTS 9301
#define MM_DSPUI_STATE 9304
#endif
