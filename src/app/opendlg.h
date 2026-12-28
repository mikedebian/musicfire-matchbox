#ifndef MMJB_OPENDLG_H
#define MMJB_OPENDLG_H
#include "../ui/dialog.h"
#include "library.h"
typedef struct {
    char *path, *title, *artist;
    int ms;
    int playlist;
} mm_open_item;
typedef struct mm_opendlg mm_opendlg;
mm_opendlg *mm_open_new(mm_dlg *d, const mm_library *lib, const char *data_dir, int my_computer);
int mm_open_command(mm_opendlg *o, int id);
int mm_open_result(mm_opendlg *o, mm_open_item **items, int *clear, const char **msg);
void mm_open_free(mm_opendlg *o);
const char *mm_open_notice(mm_opendlg *o);
#endif
