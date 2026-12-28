#ifndef MMJB_OPTIONS_H
#define MMJB_OPTIONS_H
#include "../ui/dialog.h"
typedef struct mm_options mm_options;
typedef void (*mm_options_apply_fn)(void *user);
mm_options *mm_options_open(int start_dialog, mm_options_apply_fn apply, void *user);
mm_dlg *mm_options_dialog(mm_options *o);
void mm_options_show(mm_options *o, int dialog_id);
void mm_options_save(mm_options *o);
const char *mm_options_warning(mm_options *o);
int mm_options_command(mm_options *o, int page, int id);
enum { MM_OPT_WP_LOCATE = -9162, MM_OPT_WP_TEST = -9163 };
void mm_options_wp_fields(mm_options *o, char *exe, size_t en, char *args, size_t an);
void mm_options_wp_set_exe(mm_options *o, const char *path);
void mm_options_free(mm_options *o);
const char *mm_options_sound_device(void);
const char *mm_options_cd_device(void);
const char *mm_opt_get(int dlg, int ctl);
int mm_opt_int(int dlg, int ctl);
void mm_opt_load_page(mm_dlg *d, int page, int dlg);
#define MM_OPT_SYSTEM_MANAGED "System-managed"
int mm_opt_system_managed(int dlg, int ctl);
void mm_opt_migrate(void);
void mm_opt_dialog_fixups(void);
void mm_opt_save_page(mm_dlg *d, int page, int dlg);
void mm_opt_track_range(int dlg, int ctl, int *lo, int *hi);
extern const int mm_rec_mp3_kbps[19], mm_rec_wma_kbps[18], mm_rec_opus_kbps[14];
#endif
