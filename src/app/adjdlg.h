#ifndef MMJB_ADJDLG_H
#define MMJB_ADJDLG_H
#include "../ui/dialog.h"
#include "autodj.h"
typedef struct mm_adjdlg mm_adjdlg;
mm_adjdlg *mm_adjdlg_new(const mm_adj_track *t, int n, unsigned seed);
void mm_adjdlg_free(mm_adjdlg *q);
mm_dlg *mm_adjdlg_dialog(mm_adjdlg *q);
enum {
    MM_ADJ_REDRAW = 1,
    MM_ADJ_MESSAGE = 2,
    MM_ADJ_DONE = 4,
    MM_ADJ_CANCEL = 8
};
int mm_adjdlg_event(mm_adjdlg *q, int res);
const char *mm_adjdlg_message(const mm_adjdlg *q);
int mm_adjdlg_result(const mm_adjdlg *q, const char *const **paths);
const char *mm_adjdlg_summary(const mm_adjdlg *q);
#endif
