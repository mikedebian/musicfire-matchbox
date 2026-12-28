#ifndef MMJB_VISDLG_H
#define MMJB_VISDLG_H
#include "../ui/dialog.h"
#define MM_VIS_MAXPLUG 32
typedef struct {
    char path[1300], file[256], desc[128];
    int nmod;
    char mod[8][64];
} mm_visplug;
int mm_visreg_scan(const char *data_dir, mm_visplug *out, int max);
int mm_visreg_dirs(const char *data_dir, char dirs[][1024], int max);
void mm_visreg_set_dirs(char dirs[][1024], int n);
void mm_visreg_current(char *path, size_t n, int *module);
void mm_visreg_choose(const char *path, const char *desc, int module);
#define MM_VIS_FPS_UNLIMITED 0
int mm_visreg_fps(void);
long mm_visreg_cap(void);
void mm_visreg_set_fps(int fps);
int mm_visreg_simrate(void);
void mm_visreg_set_simrate(int hz);
extern const int mm_vis_sim_choices[];
extern const int mm_vis_fps_choices[];
enum { MM_VISDLG_NONE = 0, MM_VISDLG_START, MM_VISDLG_STOP, MM_VISDLG_RESTART, MM_VISDLG_DIRS, MM_VISDLG_GETNEW,
       MM_VISDLG_UNINSTALL, MM_VISDLG_CONFIGURE, MM_VISDLG_CLOSE };
typedef struct mm_visdlg mm_visdlg;
mm_visdlg *mm_visdlg_new(const char *data_dir);
void mm_visdlg_free(mm_visdlg *q);
mm_dlg *mm_visdlg_dialog(mm_visdlg *q);
void mm_visdlg_refresh(mm_visdlg *q, int running);
void mm_visdlg_set_running(mm_visdlg *q, int running);
int mm_visdlg_result(mm_visdlg *q, int res, int running, const mm_visplug **plug);
enum { MM_VISDIRS_NONE = 0, MM_VISDIRS_ADD, MM_VISDIRS_UNINSTALL, MM_VISDIRS_OK, MM_VISDIRS_CANCEL };
typedef struct mm_visdirs mm_visdirs;
mm_visdirs *mm_visdirs_new(const char *data_dir);
void mm_visdirs_free(mm_visdirs *q);
mm_dlg *mm_visdirs_dialog(mm_visdirs *q);
int mm_visdirs_result(mm_visdirs *q, int res, const mm_visplug **plug);
void mm_visdirs_add(mm_visdirs *q, const char *dir);
void mm_visdirs_rescan(mm_visdirs *q);
mm_dlg *mm_visconf_new(const char *module_name);
int mm_visconf_fps(mm_dlg *d);
int mm_visconf_simrate(mm_dlg *d);
#endif
