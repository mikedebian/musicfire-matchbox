#ifndef MMJB_PRINTDLG_H
#define MMJB_PRINTDLG_H
#include "../ui/dialog.h"
#include "print.h"
typedef struct mm_printdlg mm_printdlg;
mm_printdlg *mm_printdlg_new(int what);
void mm_printdlg_free(mm_printdlg *p);
mm_printdlg *mm_printdlg_on(mm_dlg *d);
void mm_printdlg_printer_changed(mm_printdlg *p);
void mm_printdlg_paper(mm_printdlg *p, double *w, double *h);
mm_dlg *mm_printdlg_dialog(mm_printdlg *p);
enum { MM_PD_REDRAW = 1, MM_PD_CLOSE = 2, MM_PD_OPT_LIB = 4, MM_PD_OPT_PL = 8, MM_PD_PREVIEW = 16, MM_PD_PRINT = 32, MM_PD_PROPS = 64 };
int mm_printdlg_event(mm_printdlg *p, int res);
void mm_printdlg_request(mm_printdlg *p, mm_printreq *r);
const char *mm_printdlg_printer(mm_printdlg *p);
int mm_printdlg_copies(mm_printdlg *p);
int mm_printdlg_to_file(mm_printdlg *p);
const char *mm_printdlg_media(mm_printdlg *p);
const char *mm_printdlg_sides(mm_printdlg *p);
int mm_printdlg_playlists(mm_printdlg *p, const char ***names);
void mm_printprops_init(mm_printdlg *p, mm_dlg *d);
int mm_printprops_event(mm_dlg *d, int res);
void mm_printprops_ok(mm_printdlg *p, mm_dlg *d);
void mm_printopts_init(mm_dlg *d);
int mm_printopts_event(mm_dlg *d, int res);
void mm_printopts_ok(mm_dlg *d);
void mm_printpl_init(mm_printdlg *p, mm_dlg *d, const char *const *names, int n);
int mm_printpl_event(mm_dlg *d, int res);
void mm_printpl_ok(mm_printdlg *p, mm_dlg *d);
#endif
