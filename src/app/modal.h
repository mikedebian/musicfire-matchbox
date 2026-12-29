#ifndef MMJB_MODAL_H
#define MMJB_MODAL_H
#include "../ui/dialog.h"
typedef struct mm_modal mm_modal;
mm_modal *mm_modal_open(int dialog_id);
int mm_modal_id(const mm_modal *m);
mm_dlg *mm_modal_dialog(mm_modal *m);
const char *mm_modal_dir(mm_modal *m);
int mm_modal_command(mm_modal *m, int ctl_id);
void mm_modal_ok(mm_modal *m);
void mm_modal_free(mm_modal *m);
#include "../cd/ripper.h"
void mm_rec_naming(mm_naming *n);
int mm_modal_paths(mm_modal *m, char ***paths, int *recursive);
#include "tags.h"
void mm_modal_mismatch(mm_modal *m, const mm_fileinfo *fi);
int mm_modal_mismatch_choice(mm_modal *m);
#define MM_MODAL_MMDB_PROGRESS (0x10000 + 129)
void mm_modal_mmdb_progress(mm_modal *m, int percent);
void mm_modal_progress(mm_modal *m, const char *text, int permille);
int mm_modal_conv_fd(const mm_modal *m);
void mm_modal_set_export(mm_modal *m, char *const *paths, int n);
const char *mm_modal_x_start(mm_modal *m);
int mm_modal_x_delete(mm_modal *m);
int mm_modal_x_has_selection(mm_modal *m);
int mm_modal_conv_events(mm_modal *m, char *msg, size_t n);
#include "opendlg.h"
void mm_modal_set_context(const mm_library *lib, const char *data_dir);
void mm_modal_open_start(int my_computer);
int mm_modal_open_result(mm_modal *m, mm_open_item **items, int *clear, const char **msg);
void mm_modal_pl_refresh(mm_modal *m);
int mm_modal_pl_selected(mm_modal *m);
int mm_modal_pl_delete(mm_modal *m);
int mm_modal_pl_path(mm_modal *m, char *out, size_t n, char *name, size_t nn);
void mm_modal_bypass_start(int key);
int mm_modal_bypassed(int key);
const char *mm_modal_open_notice(mm_modal *m);
void mm_modal_set_skins(char **names, int n, int cur, int def);
int mm_modal_skin_selected(mm_modal *m);
void mm_modal_dsp_scanned(mm_modal *m);
void mm_modal_scan_folder(mm_modal *m, const char *path);
const char *mm_modal_dsp_choice(mm_modal *m);
#endif
