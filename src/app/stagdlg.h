#ifndef MMJB_STAGDLG_H
#define MMJB_STAGDLG_H
#include "../ui/dialog.h"
#include "stag.h"
typedef int (*mm_stag_writer)(void *u, const char *path, const mm_st_file *v, unsigned fields, char *err, size_t errn);
int mm_stag_write(const char *path, const mm_st_file *v, unsigned fields, int id3v1, int id3v2, char *err, size_t errn);
typedef struct mm_stagdlg mm_stagdlg;
mm_stagdlg *mm_stagdlg_new(const mm_st_file *f, int n, const char *base, mm_stag_writer w, void *u);
void mm_stagdlg_free(mm_stagdlg *q);
mm_dlg *mm_stagdlg_dialog(mm_stagdlg *q);
int mm_stagdlg_fd(mm_stagdlg *q);
enum { MM_STG_REDRAW = 1, MM_STG_CLOSE = 2, MM_STG_MESSAGE = 4 };
int mm_stagdlg_poll(mm_stagdlg *q);
int mm_stagdlg_event(mm_stagdlg *q, int res);
const char *mm_stagdlg_message(const mm_stagdlg *q);
enum { MM_STG_WAIT, MM_STG_ASKING, MM_STG_FOUND, MM_STG_NONE, MM_STG_FAILED };
#endif
