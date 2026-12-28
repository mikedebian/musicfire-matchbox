#ifndef MMJB_CDCREATE_H
#define MMJB_CDCREATE_H
#include "../ui/dialog.h"
#include <stddef.h>
typedef struct mm_cdc mm_cdc;
mm_cdc *mm_cdc_new(char *const *paths, char *const *names, int n);
void mm_cdc_free(mm_cdc *c);
mm_dlg *mm_cdc_dialog(mm_cdc *c);
enum {
    MM_CDC_REDRAW = 1,
    MM_CDC_RESIZE = 2,
    MM_CDC_CLOSE = 4,
    MM_CDC_MESSAGE = 8,
    MM_CDC_ASK_BLANK = 16,
    MM_CDC_ADD_SONG = 32,
    MM_CDC_PICK_DIR = 64,
    MM_CDC_WATCH = 128,
    MM_CDC_DONE = 256,
    MM_CDC_HELP = 512,
    MM_CDC_PRINT_INSERT = 1024
};
int mm_cdc_event(mm_cdc *c, int res);
const char *mm_cdc_message(mm_cdc *c);
int mm_cdc_start(mm_cdc *c);
void mm_cdc_add(mm_cdc *c, const char *path, const char *name);
void mm_cdc_set_tmpdir(mm_cdc *c, const char *dir);
int mm_cdc_fd(mm_cdc *c);
int mm_cdc_poll(mm_cdc *c);
int mm_cdc_beep(mm_cdc *c);
int mm_cdc_checked(mm_cdc *c, const char **paths, int max);
#endif
