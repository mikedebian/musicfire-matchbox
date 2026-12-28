#define _GNU_SOURCE
#include "visdlg.h"
#include "settings.h"
#include "../skin/ini.h"
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
const int mm_vis_fps_choices[] = { 10, 15, 20, 25, 30, 40, 50, 60, 75, 90, 100, 120, 144, 165, 180, 200, 240, MM_VIS_FPS_UNLIMITED, -1 };
const int mm_vis_sim_choices[] = { 20, 60, 120, 240, -1 };
int mm_visreg_dirs(const char *data_dir, char dirs[][1024], int max)
{
    int n = 0;
    if (max <= 0) return 0;
    char abs[PATH_MAX];
    const char *dd = data_dir ? data_dir : "data";
    if (realpath(dd, abs)) dd = abs;
    snprintf(dirs[n++], 1024, "%.1000s/Plugins/Visual_WA", dd);
    int total = mm_settings_get_int("MainApp", "NumVisualizationDirs", 1);
    for (int i = 1; i < total && n < max; i++) {
        char k[32];
        snprintf(k, sizeof k, "VisualizationDir%d", i);
        const char *d = mm_settings_get_str("MainApp", k);
        if (d && *d) snprintf(dirs[n++], 1024, "%s", d);
    }
    return n;
}
void mm_visreg_set_dirs(char dirs[][1024], int n)
{
    for (int i = 1; i < n; i++) {
        char k[32];
        snprintf(k, sizeof k, "VisualizationDir%d", i);
        mm_settings_set_str("MainApp", k, dirs[i]);
    }
    mm_settings_set_int("MainApp", "NumVisualizationDirs", n);
    mm_settings_save();
}
static int cmp_plug(const void *a, const void *b) { return strcasecmp(((const mm_visplug *)a)->desc, ((const mm_visplug *)b)->desc); }
int mm_visreg_scan(const char *data_dir, mm_visplug *out, int max)
{
    char dirs[16][1024];
    int nd = mm_visreg_dirs(data_dir, dirs, 16), n = 0;
    for (int i = 0; i < nd && n < max; i++) {
        DIR *dd = opendir(dirs[i]);
        if (!dd) continue;
        struct dirent *e;
        while ((e = readdir(dd)) && n < max) {
            size_t l = strlen(e->d_name);
            if (l < 5 || strcasecmp(e->d_name + l - 4, ".vis")) continue;
            mm_visplug *p = &out[n];
            memset(p, 0, sizeof *p);
            snprintf(p->path, sizeof p->path, "%.1000s/%.255s", dirs[i], e->d_name);
            snprintf(p->file, sizeof p->file, "%.255s", e->d_name);
            mm_ini *ini = mm_ini_load(p->path);
            if (!ini) continue;
            const char *eng = mm_ini_get(ini, "Visualization", "Engine"), *desc = mm_ini_get(ini, "Visualization", "Description");
            if (!eng || strcasecmp(eng, "MMVisual") || !desc) { mm_ini_free(ini); continue; }
            snprintf(p->desc, sizeof p->desc, "%s", desc);
            for (int m = 0; m < 8; m++) {
                char k[16]; snprintf(k, sizeof k, "Module%d", m);
                const char *mn = mm_ini_get(ini, "Visualization", k);
                if (!mn) break;
                snprintf(p->mod[p->nmod++], 64, "%s", mn);
            }
            mm_ini_free(ini);
            int same = 0;
            for (int j = 0; j < n; j++) if (!strcmp(out[j].desc, p->desc)) same++;
            if (same) { char d[128]; snprintf(d, sizeof d, "%.110s [%d]", p->desc, same + 1); memcpy(p->desc, d, sizeof d); }
            if (p->nmod) n++;
        }
        closedir(dd);
    }
    qsort(out, (size_t)n, sizeof *out, cmp_plug);
    return n;
}
void mm_visreg_current(char *path, size_t n, int *module)
{
    const char *p = mm_settings_get_str("MainApp", "VisualizationDLL");
    snprintf(path, n, "%s", p ? p : "");
    int m = 0;
    if (*path) {
        const char *b = strrchr(path, '/');
        m = mm_settings_get_int("MainApp", b ? b + 1 : path, 0);
    }
    if (module) *module = m;
}
void mm_visreg_choose(const char *path, const char *desc, int module)
{
    mm_settings_set_str("MainApp", "VisualizationDLL", path ? path : "");
    mm_settings_set_str("MainApp", "VisualizationName", desc ? desc : "");
    if (path && *path) {
        const char *b = strrchr(path, '/');
        mm_settings_set_int("MainApp", b ? b + 1 : path, module);
    }
    mm_settings_save();
}
int mm_visreg_fps(void)
{
    int f = mm_settings_get_int("Play Core", "VisualFrameRate", 30);
    if (f == MM_VIS_FPS_UNLIMITED) return f;
    return f < 5 ? 5 : f > 1000 ? 1000 : f;
}
long mm_visreg_cap(void)
{
    long c = mm_settings_get_int("Play Core", "VisualMaxPixels", 500000);
    return c < 40000 ? 40000 : c > 8294400 ? 8294400 : c;
}
int mm_visreg_simrate(void)
{
    int r = mm_settings_get_int("Play Core", "VisualSimRate", 60), best = 20;
    for (int i = 0; mm_vis_sim_choices[i] > 0; i++) if (mm_vis_sim_choices[i] <= r) best = mm_vis_sim_choices[i];
    return best;
}
void mm_visreg_set_simrate(int hz) { mm_settings_set_int("Play Core", "VisualSimRate", hz); mm_settings_save(); }
void mm_visreg_set_fps(int fps) { mm_settings_set_int("Play Core", "VisualFrameRate", fps); mm_settings_save(); }
enum { ID_PLUG = 1483, ID_OPT = 1484, ID_GETNEW = 1490, ID_DIRS = 1491, ID_UNINST = 1492, ID_CONF = 1493,
       ID_START = 1461, ID_STATUS = 1495, ID_ALWAYS = 1494 };
struct mm_visdlg {
    mm_dlg *d;
    char data[1024];
    mm_visplug plug[MM_VIS_MAXPLUG];
    int nplug;
};
mm_dlg *mm_visdlg_dialog(mm_visdlg *q) { return q->d; }
void mm_visdlg_set_running(mm_visdlg *q, int running)
{
    mm_dlg_set_text(q->d, 0, ID_STATUS, running ? "Running" : "Stopped");
    mm_dlg_set_text(q->d, 0, ID_START, running ? "Stop" : "Start");
}
static int cur_plug(mm_visdlg *q)
{
    int s = mm_dlg_combo_sel(q->d, 0, ID_PLUG);
    return s >= 0 && s < q->nplug ? s : -1;
}
static void fill_options(mm_visdlg *q, int module)
{
    mm_dlg_combo_clear(q->d, 0, ID_OPT);
    int p = cur_plug(q);
    if (p < 0) return;
    for (int i = 0; i < q->plug[p].nmod; i++) mm_dlg_combo_add(q->d, 0, ID_OPT, q->plug[p].mod[i]);
    mm_dlg_combo_set_sel(q->d, 0, ID_OPT, module >= 0 && module < q->plug[p].nmod ? module : 0);
}
void mm_visdlg_refresh(mm_visdlg *q, int running)
{
    q->nplug = mm_visreg_scan(q->data, q->plug, MM_VIS_MAXPLUG);
    mm_dlg_combo_clear(q->d, 0, ID_PLUG);
    for (int i = 0; i < q->nplug; i++) mm_dlg_combo_add(q->d, 0, ID_PLUG, q->plug[i].desc);
    char path[1024]; int mod;
    mm_visreg_current(path, sizeof path, &mod);
    int sel = q->nplug ? 0 : -1;
    for (int i = 0; i < q->nplug; i++) if (!strcmp(q->plug[i].path, path)) sel = i;
    if (sel >= 0) mm_dlg_combo_set_sel(q->d, 0, ID_PLUG, sel);
    fill_options(q, sel >= 0 && !strcmp(q->plug[sel].path, path) ? mod : 0);
    if (sel >= 0 && strcmp(q->plug[sel].path, path)) mm_visreg_choose(q->plug[sel].path, q->plug[sel].desc, 0);
    mm_visdlg_set_running(q, running);
}
mm_visdlg *mm_visdlg_new(const char *data_dir)
{
    mm_visdlg *q = calloc(1, sizeof *q);
    if (!q) return NULL;
    q->d = mm_dlg_new(242);
    if (!q->d) { free(q); return NULL; }
    snprintf(q->data, sizeof q->data, "%s", data_dir ? data_dir : "data");
    mm_dlg_set_visible(q->d, 0, ID_ALWAYS, 0);
    mm_visdlg_refresh(q, 0);
    return q;
}
void mm_visdlg_free(mm_visdlg *q) { if (q) { mm_dlg_free(q->d); free(q); } }
int mm_visdlg_result(mm_visdlg *q, int res, int running, const mm_visplug **plug)
{
    if (plug) *plug = NULL;
    if (res & (MM_DLGR_OK | MM_DLGR_CANCEL)) return MM_VISDLG_CLOSE;
    if (!(res & MM_DLGR_COMMAND)) return MM_VISDLG_NONE;
    int pg, id;
    mm_dlg_last_command(q->d, &pg, &id);
    int p = cur_plug(q);
    switch (id) {
    case ID_PLUG:
        if (p < 0) return MM_VISDLG_NONE;
        {
            char path[1024]; int mod;
            mm_visreg_current(path, sizeof path, &mod);
            if (!strcmp(path, q->plug[p].path)) return MM_VISDLG_NONE;
            mm_visreg_choose(q->plug[p].path, q->plug[p].desc, mm_settings_get_int("MainApp", q->plug[p].file, 0));
            mm_visreg_current(path, sizeof path, &mod);
            fill_options(q, mod);
            return running ? MM_VISDLG_STOP : MM_VISDLG_NONE;
        }
    case ID_OPT: {
        if (p < 0) return MM_VISDLG_NONE;
        char path[1024]; int mod;
        mm_visreg_current(path, sizeof path, &mod);
        int m = mm_dlg_combo_sel(q->d, 0, ID_OPT);
        if (m < 0 || m == mod) return MM_VISDLG_NONE;
        mm_visreg_choose(q->plug[p].path, q->plug[p].desc, m);
        return running ? MM_VISDLG_RESTART : MM_VISDLG_NONE;
    }
    case ID_GETNEW: return MM_VISDLG_GETNEW;
    case ID_DIRS: return MM_VISDLG_DIRS;
    case ID_UNINST:
        if (p < 0) return MM_VISDLG_NONE;
        if (plug) *plug = &q->plug[p];
        return MM_VISDLG_UNINSTALL;
    case ID_CONF: return p >= 0 ? MM_VISDLG_CONFIGURE : MM_VISDLG_NONE;
    case ID_START: return p < 0 ? MM_VISDLG_NONE : running ? MM_VISDLG_STOP : MM_VISDLG_START;
    default: return MM_VISDLG_NONE;
    }
}
enum { ID_DLIST = 1505, ID_ADD = 1503, ID_REMOVE = 1504, ID_FOUND = 1373, ID_DUNINST = 1502 };
struct mm_visdirs {
    mm_dlg *d;
    char data[1024];
    char dirs[16][1024];
    int ndirs;
    mm_visplug plug[MM_VIS_MAXPLUG];
    int nplug;
};
mm_dlg *mm_visdirs_dialog(mm_visdirs *q) { return q->d; }
void mm_visdirs_rescan(mm_visdirs *q)
{
    char save[16][1024]; int ns = mm_visreg_dirs(q->data, save, 16);
    int total = mm_settings_get_int("MainApp", "NumVisualizationDirs", 1);
    for (int i = 1; i < q->ndirs; i++) { char k[32]; snprintf(k, sizeof k, "VisualizationDir%d", i); mm_settings_set_str("MainApp", k, q->dirs[i]); }
    mm_settings_set_int("MainApp", "NumVisualizationDirs", q->ndirs);
    q->nplug = mm_visreg_scan(q->data, q->plug, MM_VIS_MAXPLUG);
    for (int i = 1; i < ns; i++) { char k[32]; snprintf(k, sizeof k, "VisualizationDir%d", i); mm_settings_set_str("MainApp", k, save[i]); }
    mm_settings_set_int("MainApp", "NumVisualizationDirs", total);
    mm_dlg_list_clear(q->d, 0, ID_FOUND);
    for (int i = 0; i < q->nplug; i++) {
        char t[1400];
        const char *slash = strrchr(q->plug[i].path, '/');
        snprintf(t, sizeof t, "%s   %s   %.*s", q->plug[i].desc, q->plug[i].file, slash ? (int)(slash - q->plug[i].path) : 0, q->plug[i].path);
        mm_dlg_list_add(q->d, 0, ID_FOUND, t);
    }
    mm_dlg_list_clear(q->d, 0, ID_DLIST);
    for (int i = 0; i < q->ndirs; i++) mm_dlg_list_add(q->d, 0, ID_DLIST, q->dirs[i]);
}
mm_visdirs *mm_visdirs_new(const char *data_dir)
{
    mm_visdirs *q = calloc(1, sizeof *q);
    if (!q) return NULL;
    q->d = mm_dlg_new(243);
    if (!q->d) { free(q); return NULL; }
    snprintf(q->data, sizeof q->data, "%s", data_dir ? data_dir : "data");
    q->ndirs = mm_visreg_dirs(q->data, q->dirs, 16);
    mm_visdirs_rescan(q);
    return q;
}
void mm_visdirs_free(mm_visdirs *q) { if (q) { mm_dlg_free(q->d); free(q); } }
void mm_visdirs_add(mm_visdirs *q, const char *dir)
{
    if (!dir || !*dir || q->ndirs >= 16) return;
    char d[1024]; snprintf(d, sizeof d, "%s", dir);
    size_t l = strlen(d);
    while (l > 1 && d[l - 1] == '/') d[--l] = 0;
    for (int i = 0; i < q->ndirs; i++) if (!strcmp(q->dirs[i], d)) return;
    snprintf(q->dirs[q->ndirs++], 1024, "%s", d);
    mm_visdirs_rescan(q);
}
int mm_visdirs_result(mm_visdirs *q, int res, const mm_visplug **plug)
{
    if (plug) *plug = NULL;
    if (res & MM_DLGR_OK) { mm_visreg_set_dirs(q->dirs, q->ndirs); return MM_VISDIRS_OK; }
    if (res & MM_DLGR_CANCEL) return MM_VISDIRS_CANCEL;
    if (!(res & MM_DLGR_COMMAND)) return MM_VISDIRS_NONE;
    int pg, id;
    mm_dlg_last_command(q->d, &pg, &id);
    if (id == ID_ADD) return MM_VISDIRS_ADD;
    if (id == ID_REMOVE) {
        int s = mm_dlg_list_current(q->d, 0, ID_DLIST);
        if (s > 0 && s < q->ndirs) {
            memmove(q->dirs[s], q->dirs[s + 1], (size_t)(q->ndirs - s - 1) * sizeof q->dirs[0]);
            q->ndirs--;
            mm_visdirs_rescan(q);
        }
        return MM_VISDIRS_NONE;
    }
    if (id == ID_DUNINST) {
        int s = mm_dlg_list_current(q->d, 0, ID_FOUND);
        if (s < 0 || s >= q->nplug) return MM_VISDIRS_NONE;
        if (plug) *plug = &q->plug[s];
        return MM_VISDIRS_UNINSTALL;
    }
    return MM_VISDIRS_NONE;
}
mm_dlg *mm_visconf_new(const char *module_name)
{
    mm_dlg *d = mm_dlg_new(9150);
    if (!d) return NULL;
    char t[256];
    snprintf(t, sizeof t, "MusicMatch Visualization Version 1.0%s%s", module_name ? " - " : "", module_name ? module_name : "");
    mm_dlg_set_text(d, 0, 9151, t);
    int cur = mm_visreg_fps(), sel = 0;
    for (int i = 0; mm_vis_fps_choices[i] >= 0; i++) {
        char b[16];
        if (mm_vis_fps_choices[i] == MM_VIS_FPS_UNLIMITED) snprintf(b, sizeof b, "Unlimited");
        else snprintf(b, sizeof b, "%d", mm_vis_fps_choices[i]);
        mm_dlg_combo_add(d, 0, 9152, b);
        if (cur == MM_VIS_FPS_UNLIMITED ? mm_vis_fps_choices[i] == cur : mm_vis_fps_choices[i] > 0 && mm_vis_fps_choices[i] <= cur) sel = i;
    }
    mm_dlg_combo_set_sel(d, 0, 9152, sel);
    int sr = mm_visreg_simrate();
    sel = 0;
    for (int i = 0; mm_vis_sim_choices[i] > 0; i++) {
        char b[32];
        snprintf(b, sizeof b, mm_vis_sim_choices[i] == 20 ? "%d (original)" : "%d", mm_vis_sim_choices[i]);
        mm_dlg_combo_add(d, 0, 9153, b);
        if (mm_vis_sim_choices[i] == sr) sel = i;
    }
    mm_dlg_combo_set_sel(d, 0, 9153, sel);
    return d;
}
int mm_visconf_fps(mm_dlg *d)
{
    int s = mm_dlg_combo_sel(d, 0, 9152), n = 0;
    while (mm_vis_fps_choices[n] >= 0) n++;
    return s >= 0 && s < n ? mm_vis_fps_choices[s] : mm_visreg_fps();
}
int mm_visconf_simrate(mm_dlg *d)
{
    int s = mm_dlg_combo_sel(d, 0, 9153), n = 0;
    while (mm_vis_sim_choices[n] > 0) n++;
    return s >= 0 && s < n ? mm_vis_sim_choices[s] : mm_visreg_simrate();
}
