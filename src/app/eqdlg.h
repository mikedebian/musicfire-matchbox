#ifndef MMJB_EQDLG_H
#define MMJB_EQDLG_H
#include "../ui/dialog.h"
#include "../gfx/canvas.h"
typedef struct mm_eqdlg mm_eqdlg;
typedef void (*mm_eqdlg_apply)(void *user, int on, const int v[11]);
mm_eqdlg *mm_eqdlg_new(const char *data_dir, mm_eqdlg_apply apply, void *user);
void mm_eqdlg_free(mm_eqdlg *q);
mm_dlg *mm_eqdlg_dialog(mm_eqdlg *q);
void mm_eqdlg_render(mm_eqdlg *q, mm_canvas *c);
int mm_eqdlg_pointer(mm_eqdlg *q, int kind, int x, int y, int *cursor);
int mm_eqdlg_key(mm_eqdlg *q, unsigned code, unsigned mods, int ch);
int mm_eqdlg_result(mm_eqdlg *q, int res);
void mm_eqdlg_limit(mm_eqdlg *q, int level);
int mm_eqdlg_set_value(mm_eqdlg *q, int slider, int v);
#endif
