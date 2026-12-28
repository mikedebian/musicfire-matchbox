#ifndef MMJB_JCDLG_H
#define MMJB_JCDLG_H
#include "../ui/dialog.h"
#include "printdlg.h"
#include "jewel.h"
typedef struct mm_jcdlg mm_jcdlg;
enum {
    MM_JD_REDRAW = 1, MM_JD_CLOSE = 2, MM_JD_PRINT = 4, MM_JD_PREVIEW = 8,
    MM_JD_PROPS = 16, MM_JD_BROWSE = 32, MM_JD_MESSAGE = 64
};
mm_jcdlg *mm_jcdlg_new(const char *const *paths, int n, const char *mmart);
void mm_jcdlg_free(mm_jcdlg *j);
mm_dlg *mm_jcdlg_dialog(mm_jcdlg *j);
mm_printdlg *mm_jcdlg_printer(mm_jcdlg *j);
int mm_jcdlg_event(mm_jcdlg *j, int res);
const char *mm_jcdlg_message(mm_jcdlg *j);
void mm_jcdlg_set_picture(mm_jcdlg *j, const char *path);
mm_jcdoc *mm_jcdlg_build(mm_jcdlg *j);
void mm_jcdlg_save(mm_jcdlg *j);
void mm_jcdlg_request(mm_jcdlg *j, mm_jc_req *r);
#endif
