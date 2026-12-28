#ifndef MMJB_DEVDLG_H
#define MMJB_DEVDLG_H
#include "../ui/dialog.h"
#include "portdev.h"
typedef struct mm_devdlg mm_devdlg;
mm_devdlg *mm_devdlg_new(int iface, char *const *paths, char *const *names, const mm_pd_meta *meta, int n);
void mm_devdlg_free(mm_devdlg *q);
mm_dlg *mm_devdlg_dialog(mm_devdlg *q);
enum {
    MM_DD_REDRAW = 1,
    MM_DD_CLOSE = 2,
    MM_DD_MESSAGE = 4,
    MM_DD_ASK = 8,
    MM_DD_NEW_FOLDER = 16,
    MM_DD_WATCH = 32,
    MM_DD_DONE = 64
};
int mm_devdlg_event(mm_devdlg *q, int res);
int mm_devdlg_poll(mm_devdlg *q);
int mm_devdlg_fd(mm_devdlg *q);
const char *mm_devdlg_title(mm_devdlg *q);
const char *mm_devdlg_text(mm_devdlg *q);
int mm_devdlg_answer(mm_devdlg *q, int ok);
int mm_devdlg_mkdir(mm_devdlg *q, const char *name);
int mm_devdlg_opened(mm_devdlg *q);
#endif
