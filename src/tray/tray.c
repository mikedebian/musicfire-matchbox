#define _GNU_SOURCE
#include "sni.h"
#include "../app/trayctl.h"
#include "../app/assoc.h"
#include "../app/settings.h"
#include "../skin/ini.h"
#include "../ui/dialog.h"
#include "../gfx/text.h"
#include "../platform/window.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <time.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
static mm_ws_backend g_backend = MM_WS_AUTO;
enum {
    ID_CLOSE = 105, ID_RUN = 32771, ID_WEB = 32772, ID_ALARMS = 32775, ID_ALARM0 = 32776,
    ID_ASSOC = 32781, ID_OPEN = 32783, ID_TOGGLE = 32784, ID_NEXT = 32785, ID_PREV = 32786, ID_DISABLE = 32787
};
typedef struct {
    int on, hour, minute, freq, days[7], day, month, year;
    char name[64];
    long long fired;
} alarm_t;
#define NALARMS 5
static alarm_t g_al[NALARMS];
static int g_last_alarm;
static mm_sni *g_sni;
static const char *g_data;
static volatile sig_atomic_t g_quit;
static int g_dialog;
static void alarms_load(void)
{
    g_last_alarm = mm_settings_get_int("TrayApp", "LAST_ALARM_INDEX", 0);
    for (int i = 0; i < NALARMS; i++) {
        char sec[32];
        snprintf(sec, sizeof sec, "Alarm%d", i);
        alarm_t *a = &g_al[i];
        a->on = mm_settings_get_int(sec, "ALARM_IS_ON", 0);
        a->hour = mm_settings_get_int(sec, "ALARM_HOUR", 7);
        a->minute = mm_settings_get_int(sec, "ALARM_MINUTE", 0);
        a->freq = mm_settings_get_int(sec, "ALARM_FREQ", 0);
        static const char *dk[7] = { "ON_MONDAY", "ON_TUESDAY", "ON_WEDNESDAY", "ON_THURSDAY", "ON_FRIDAY", "ON_SATURDAY", "ON_SUNDAY" };
        for (int d = 0; d < 7; d++) a->days[d] = mm_settings_get_int(sec, dk[d], 0);
        time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
        a->day = mm_settings_get_int(sec, "ALARM_DAY", tm.tm_mday);
        a->month = mm_settings_get_int(sec, "ALARM_MONTH", tm.tm_mon + 1);
        a->year = mm_settings_get_int(sec, "ALARM_YEAR", tm.tm_year + 1900);
        const char *n = mm_settings_get_str(sec, "ALARM_NAME");
        if (n && *n) snprintf(a->name, sizeof a->name, "%s", n);
        else snprintf(a->name, sizeof a->name, "Alarm %d", i + 1);
    }
}
static void fresh(void) { mm_settings_use_file("tray.ini"); }
static void alarms_save(void)
{
    fresh();
    mm_settings_set_int("TrayApp", "LAST_ALARM_INDEX", g_last_alarm);
    for (int i = 0; i < NALARMS; i++) {
        char sec[32];
        snprintf(sec, sizeof sec, "Alarm%d", i);
        alarm_t *a = &g_al[i];
        mm_settings_set_int(sec, "ALARM_IS_ON", a->on);
        mm_settings_set_int(sec, "ALARM_HOUR", a->hour);
        mm_settings_set_int(sec, "ALARM_MINUTE", a->minute);
        mm_settings_set_int(sec, "ALARM_AM", a->hour < 12);
        mm_settings_set_int(sec, "ALARM_FREQ", a->freq);
        static const char *dk[7] = { "ON_MONDAY", "ON_TUESDAY", "ON_WEDNESDAY", "ON_THURSDAY", "ON_FRIDAY", "ON_SATURDAY", "ON_SUNDAY" };
        for (int d = 0; d < 7; d++) mm_settings_set_int(sec, dk[d], a->days[d]);
        mm_settings_set_int(sec, "ALARM_DAY", a->day);
        mm_settings_set_int(sec, "ALARM_MONTH", a->month);
        mm_settings_set_int(sec, "ALARM_YEAR", a->year);
        mm_settings_set_str(sec, "ALARM_NAME", a->name);
    }
    mm_settings_save();
}
static void music_path(char *out, size_t n)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    char p[1100];
    if (x && *x) snprintf(p, sizeof p, "%.900s/mfmb/settings.ini", x);
    else snprintf(p, sizeof p, "%.900s/.config/mfmb/settings.ini", h ? h : ".");
    mm_ini *ini = mm_ini_load(p);
    const char *v = ini ? mm_ini_get(ini, "Settings", "127.1105") : NULL;
    if (v && *v) snprintf(out, n, "%s", v);
    else {
        const char *xm = getenv("XDG_MUSIC_DIR");
        if (xm && *xm) snprintf(out, n, "%s", xm);
        else snprintf(out, n, "%s/Music", h ? h : ".");
    }
    if (ini) mm_ini_free(ini);
}
static void alarm_list(int i, char *out, size_t n)
{
    char mp[1024];
    music_path(mp, sizeof mp);
    snprintf(out, n, "%.1000s/AlarmPlayList%d.m3u", mp, i);
}
static void run_mmjb(const char *arg)
{
    char app[1024], exe[1100];
    mm_app_dir(app, sizeof app);
    snprintf(exe, sizeof exe, "%s/mfmb", app);
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() == 0) {
            if (arg) { execl(exe, "mfmb", arg, (char *)NULL); execlp("mfmb", "mfmb", arg, (char *)NULL); }
            else { execl(exe, "mfmb", (char *)NULL); execlp("mfmb", "mfmb", (char *)NULL); }
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
static void open_url(const char *url)
{
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() == 0) { execlp("xdg-open", "xdg-open", url, (char *)NULL); _exit(127); }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
static void alarm_time(const alarm_t *a, char *out, size_t n)
{
    int h12 = a->hour % 12 == 0 ? 12 : a->hour % 12;
    const char *ap = a->hour < 12 ? "AM" : "PM";
    if (a->minute == 0) snprintf(out, n, "%d:00%s", h12, ap);
    else if (a->minute < 10) snprintf(out, n, "%d:0%d%s", h12, a->minute, ap);
    else snprintf(out, n, "%d:%d%s", h12, a->minute, ap);
}
static void alarm_freq(const alarm_t *a, char *out, size_t n)
{
    static const char *dn[7] = { "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su" };
    out[0] = 0;
    if (a->freq == 0) snprintf(out, n, "Daily");
    else if (a->freq == 1) {
        for (int d = 0; d < 7; d++) if (a->days[d]) {
            size_t l = strlen(out);
            snprintf(out + l, n - l, "%s%s", l ? "/" : "", dn[d]);
        }
    } else snprintf(out, n, "%d/%d/%d", a->month, a->day, a->year);
}
static char g_labels[NALARMS][160];
static int menu_cb(void *u, mm_sni_item *it, int max)
{
    (void)u;
    int n = 0, en = !g_dialog;
#define ADD(i,l,sep,e) do { if (n < max) { it[n].id = (i); it[n].label = (l); it[n].separator = (sep); it[n].enabled = (e); it[n].isdefault = 0; n++; } } while (0)
    ADD(ID_CLOSE, "Close QuickPlay", 0, en);
    ADD(ID_DISABLE, "Disable QuickPlay", 0, 1);
    ADD(0, NULL, 1, 1);
    ADD(ID_ALARMS, "Alarm Settings...", 0, en);
    for (int i = 0; i < NALARMS; i++) {
        if (!g_al[i].on) continue;
        char t[32], f[64];
        alarm_time(&g_al[i], t, sizeof t);
        alarm_freq(&g_al[i], f, sizeof f);
        snprintf(g_labels[i], sizeof g_labels[i], "%s: %s, %s", g_al[i].name, t, f);
        ADD(ID_ALARM0 + i, g_labels[i], 0, en);
    }
    ADD(0, NULL, 1, 1);
    ADD(ID_ASSOC, "Set File Associations...", 0, en);
    ADD(0, NULL, 1, 1);
    ADD(ID_PREV, "Previous Track", 0, 1);
    ADD(ID_NEXT, "Next Track", 0, 1);
    ADD(ID_TOGGLE, "Play/Pause", 0, 1);
    ADD(ID_OPEN, "Open Music...", 0, 1);
    ADD(0, NULL, 1, 1);
    ADD(ID_WEB, "&Go To MusicMatch.com", 0, 1);
    ADD(ID_RUN, "Run MusicFire Matchbox", 0, 1);
#undef ADD
    if (n) it[n - 1].isdefault = 1;
    return n;
}
static mm_dlg *g_dlg;
static int g_alarm_sel;
static int dlg_ok(int id);
static void dlg_cmd(int id, int ctl);
static void d_paint(void *u, int win, mm_canvas *c) { (void)u; (void)win; if (g_dlg) mm_dlg_render(g_dlg, c); }
static void p_paint(void *u, int level, mm_canvas *c) { (void)u; (void)level; if (g_dlg) mm_dlg_popup_render(g_dlg, c); }
static void d_result(mm_ws *ws, int res);
static void p_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y) { (void)u; (void)level; d_result(ws, mm_dlg_popup_pointer(g_dlg, (int)k, x, y)); }
static void p_dismissed(void *u, mm_ws *ws) { (void)u; mm_dlg_popup_dismissed(g_dlg); mm_ws_redraw(ws); }
static void d_result(mm_ws *ws, int res)
{
    if (!g_dlg) return;
    if (res & MM_DLGR_POPUP_CLOSE) mm_ws_popup_close(ws, 0);
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) { int pg, id; mm_dlg_last_command(g_dlg, &pg, &id); dlg_cmd(g_dialog, id); }
    if (res & MM_DLGR_POPUP) {
        int x, y, aw, ah, w, h;
        mm_dlg_popup_geom(g_dlg, &x, &y, &aw, &ah, &w, &h);
        mm_ws_popup_callbacks pcb = { NULL, p_paint, p_pointer, p_dismissed };
        mm_ws_popup_close(ws, 0);
        mm_ws_popup_open(ws, 0, x, y + ah, 1, 1, w, h, 0, pcb);
        mm_ws_popup_redraw(ws);
    }
    if (res & MM_DLGR_OK) { if (dlg_ok(g_dialog)) mm_ws_close(ws); return; }
    if (res & MM_DLGR_CANCEL) { mm_ws_close(ws); return; }
    if (res) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
}
static void d_pointer(void *u, mm_ws *ws, int win, mm_ptr_kind k, int x, int y, uint32_t serial)
{
    (void)u; (void)win; (void)serial;
    mm_dlg_set_mods(g_dlg, (int)mm_ws_modifiers(ws));
    d_result(ws, mm_dlg_pointer(g_dlg, (int)k, x, y));
}
static void d_key(void *u, mm_ws *ws, int win, unsigned code, unsigned mods, int ch) { (void)u; (void)win; d_result(ws, mm_dlg_key(g_dlg, code, mods, ch)); }
static void d_close(void *u, mm_ws *ws, int win) { (void)u; (void)win; mm_ws_close(ws); }
static void d_timer(void *u, mm_ws *ws) { (void)u; (void)ws; }
static void bus_cb(void *u, mm_ws *ws);
static void tick_cb(void *u, mm_ws *ws);
static void run_dialog(int id, void (*init)(void))
{
    if (g_dialog) return;
    g_dlg = mm_dlg_new(id);
    if (!g_dlg) { fprintf(stderr, "mfmb_tray: dialog %d missing (Dialogs-tray.txt)\n", id); return; }
    g_dialog = id;
    if (g_sni) mm_sni_menu_changed(g_sni);
    if (init) init();
    int w, h;
    mm_dlg_size(g_dlg, &w, &h);
    mm_ws_callbacks cb = { NULL, d_paint, d_pointer, d_timer, d_timer, d_close, d_key, NULL, NULL, NULL };
    mm_ws_main_is_dialog(1);
    mm_ws_set_caption_painter(mm_dlg_draw_caption);
    mm_ws *ws = mm_ws_open(g_backend, w, h, mm_dlg_title(g_dlg), "mfmb_tray", cb);
    if (ws) {
        if (g_sni) mm_ws_slot_fd(ws, 1, mm_sni_fd(g_sni), bus_cb);
        mm_ws_slot_timer(ws, 2, 1000, tick_cb);
        mm_ws_redraw(ws);
        mm_ws_run(ws);
        mm_ws_destroy(ws);
    } else fprintf(stderr, "mfmb_tray: no Wayland display for the dialog\n");
    mm_dlg_free(g_dlg);
    g_dlg = NULL;
    g_dialog = 0;
    if (g_sni) mm_sni_menu_changed(g_sni);
}
static const int as_ids[MM_AS_COUNT] = { 1030, 1031, 1032, 1033, 1034, 9030, 9031, 9032, 9033 };
static void types133(void)
{
    static int done;
    if (done) return;
    done = 1;
    for (int i = 0; i < 5; i++) mm_dlg_tpl_move(133, as_ids[i], 13, (int[]){ 52, 36, 20, 84, 68 }[i], 88, 10);
    mm_dlg_tpl_add(133, "ctl \"Button\" 9030 104 20 60 10 50010003 \"FLAC\"");
    mm_dlg_tpl_add(133, "ctl \"Button\" 9031 104 36 60 10 50010003 \"Ogg Vorbis\"");
    mm_dlg_tpl_add(133, "ctl \"Button\" 9032 104 52 60 10 50010003 \"Opus\"");
    mm_dlg_tpl_add(133, "ctl \"Button\" 9033 104 68 60 10 50010003 \"Video Files\"");
}
static void init133(void)
{
    fresh();
    for (int t = 0; t < MM_AS_COUNT; t++) mm_dlg_set_check(g_dlg, 0, as_ids[t], mm_assoc_get(t));
    mm_dlg_set_check(g_dlg, 0, 1037, !mm_settings_get_int("MainApp", "DontAsk", 0));
}
static void init134(void)
{
    mm_dlg_set_check(g_dlg, 0, 1038, 1);
    mm_dlg_set_check(g_dlg, 0, 1039, 0);
}
static const int day_ids[7] = { 1005, 1006, 1007, 1008, 1009, 1010, 1014 };
static alarm_t g_edit[NALARMS];
static void list_load(int i)
{
    mm_dlg_list_clear(g_dlg, 0, 2000);
    char p[1100];
    alarm_list(i, p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] && line[0] != '#') mm_dlg_list_add(g_dlg, 0, 2000, line);
    }
    fclose(f);
}
static void list_save(int i)
{
    char p[1100];
    alarm_list(i, p, sizeof p);
    int n = mm_dlg_list_count(g_dlg, 0, 2000);
    if (!n) { unlink(p); return; }
    char d[1100];
    snprintf(d, sizeof d, "%s", p);
    char *sl = strrchr(d, '/');
    if (sl) { *sl = 0; mkdir(d, 0755); }
    FILE *f = fopen(p, "w");
    if (!f) return;
    for (int k = 0; k < n; k++) fprintf(f, "%s\n", mm_dlg_list_text(g_dlg, 0, 2000, k));
    fclose(f);
}
static void show_alarm(void)
{
    alarm_t *a = &g_edit[g_alarm_sel];
    mm_dlg_combo_set_sel(g_dlg, 0, 1027, g_alarm_sel);
    mm_dlg_set_check(g_dlg, 0, 1026, a->on);
    mm_dlg_dtp_set(g_dlg, 0, 1140, "hh':'mm' 'tt", a->year, a->month, a->day, a->hour, a->minute);
    mm_dlg_dtp_set(g_dlg, 0, 1042, "MMMM dd', 'yyyy", a->year, a->month, a->day, a->hour, a->minute);
    mm_dlg_set_check(g_dlg, 0, 1003, a->freq == 0);
    mm_dlg_set_check(g_dlg, 0, 1004, a->freq == 1);
    mm_dlg_set_check(g_dlg, 0, 1012, a->freq == 2);
    for (int d = 0; d < 7; d++) { mm_dlg_set_check(g_dlg, 0, day_ids[d], a->days[d]); mm_dlg_enable(g_dlg, 0, day_ids[d], a->freq == 1); }
    mm_dlg_enable(g_dlg, 0, 1042, a->freq == 2);
    list_load(g_alarm_sel);
}
static void read_alarm(void)
{
    alarm_t *a = &g_edit[g_alarm_sel];
    a->on = mm_dlg_check(g_dlg, 0, 1026);
    int y, mo, dd, h, mi;
    mm_dlg_dtp_get(g_dlg, 0, 1140, NULL, NULL, NULL, &h, &mi);
    a->hour = h; a->minute = mi;
    mm_dlg_dtp_get(g_dlg, 0, 1042, &y, &mo, &dd, NULL, NULL);
    a->year = y; a->month = mo; a->day = dd;
    a->freq = mm_dlg_check(g_dlg, 0, 1004) ? 1 : mm_dlg_check(g_dlg, 0, 1012) ? 2 : 0;
    for (int d = 0; d < 7; d++) a->days[d] = mm_dlg_check(g_dlg, 0, day_ids[d]);
    list_save(g_alarm_sel);
}
static void fill_names(void)
{
    mm_dlg_combo_clear(g_dlg, 0, 1027);
    for (int i = 0; i < NALARMS; i++) mm_dlg_combo_add(g_dlg, 0, 1027, g_edit[i].name);
}
static void init131(void)
{
    memcpy(g_edit, g_al, sizeof g_edit);
    mm_dlg_set_visible(g_dlg, 0, 1040, 0);
    mm_dlg_set_visible(g_dlg, 0, 1041, 0);
    fill_names();
    show_alarm();
}
static char g_name_edit[64];
static void init132(void) { mm_dlg_set_text(g_dlg, 0, 1028, g_name_edit); }
static void add_file_done(void *u, const char *path)
{
    (void)u;
    if (path && g_dlg && g_dialog == 131) mm_dlg_list_add(g_dlg, 0, 2000, path);
}
static void dlg_cmd(int id, int ctl)
{
    if (id == 131) {
        if (ctl == 1027) {
            read_alarm();
            g_alarm_sel = mm_dlg_combo_sel(g_dlg, 0, 1027);
            if (g_alarm_sel < 0) g_alarm_sel = 0;
            show_alarm();
        }
        if (ctl == 1003 || ctl == 1004 || ctl == 1012) {
            int f = ctl == 1004 ? 1 : ctl == 1012 ? 2 : 0;
            mm_dlg_set_check(g_dlg, 0, 1003, f == 0); mm_dlg_set_check(g_dlg, 0, 1004, f == 1); mm_dlg_set_check(g_dlg, 0, 1012, f == 2);
            for (int d = 0; d < 7; d++) mm_dlg_enable(g_dlg, 0, day_ids[d], f == 1);
            mm_dlg_enable(g_dlg, 0, 1042, f == 2);
        }
        if (ctl == 1022 && g_sni) {
            static const char *flt[] = { "MP3 Files (*.MP3)\0*.mp3", "M3U Files (*.M3U)\0*.m3u", "WMA Files (*.WMA)\0*.wma",
                                         "CDA Files (*.CDA)\0*.cda", "PLS Files (*.PLS)\0*.pls" };
            mm_sni_open_file(g_sni, "Add Files To Playback List", flt, 5, add_file_done, NULL);
        }
        if (ctl == 1023) {
            for (int k = mm_dlg_list_count(g_dlg, 0, 2000) - 1; k >= 0; k--)
                if (mm_dlg_list_selected(g_dlg, 0, 2000, k)) mm_dlg_list_remove(g_dlg, 0, 2000, k);
        }
        if (ctl == 1029) {
            snprintf(g_name_edit, sizeof g_name_edit, "%s", g_edit[g_alarm_sel].name);
            mm_dlg *outer = g_dlg;
            mm_dlg *inner = mm_dlg_new(132);
            if (inner) {
                g_dlg = inner; g_dialog = 132;
                init132();
                int w, h;
                mm_dlg_size(g_dlg, &w, &h);
                mm_ws_callbacks cb = { NULL, d_paint, d_pointer, d_timer, d_timer, d_close, d_key, NULL, NULL, NULL };
                mm_ws_set_caption_painter(mm_dlg_draw_caption);
                mm_ws *ws = mm_ws_open(g_backend, w, h, mm_dlg_title(g_dlg), "mfmb_tray", cb);
                if (ws) { mm_ws_redraw(ws); mm_ws_run(ws); mm_ws_destroy(ws); }
                mm_dlg_free(inner);
                g_dlg = outer; g_dialog = 131;
                snprintf(g_edit[g_alarm_sel].name, sizeof g_edit[g_alarm_sel].name, "%s", g_name_edit);
                fill_names();
                mm_dlg_combo_set_sel(g_dlg, 0, 1027, g_alarm_sel);
            }
        }
    }
    if (id == 134 && (ctl == 1038 || ctl == 1039)) {
        mm_dlg_set_check(g_dlg, 0, 1038, ctl == 1038);
        mm_dlg_set_check(g_dlg, 0, 1039, ctl == 1039);
    }
}
static int dlg_ok(int id)
{
    if (id == 131) {
        read_alarm();
        memcpy(g_al, g_edit, sizeof g_al);
        g_last_alarm = g_alarm_sel;
        alarms_save();
        if (g_sni) mm_sni_menu_changed(g_sni);
    }
    if (id == 132) {
        snprintf(g_name_edit, sizeof g_name_edit, "%s", mm_dlg_text(g_dlg, 0, 1028));
    }
    if (id == 133) {
        for (int t = 0; t < MM_AS_COUNT; t++) {
            int on = mm_dlg_check(g_dlg, 0, as_ids[t]);
            if (on != mm_assoc_get(t)) mm_assoc_set(t, on);
            mm_assoc_set_wanted(t, on);
        }
        fresh();
        mm_settings_set_int("MainApp", "DontAsk", !mm_dlg_check(g_dlg, 0, 1037));
        mm_settings_save();
    }
    if (id == 134) {
        if (mm_dlg_check(g_dlg, 0, 1038))
            for (int t = 0; t < MM_AS_COUNT; t++) if (mm_assoc_wanted(t) && !mm_assoc_get(t)) mm_assoc_set(t, 1);
        if (mm_dlg_check(g_dlg, 0, 1034)) { fresh(); mm_settings_set_int("MainApp", "DontAsk", 1); mm_settings_save(); }
    }
    return 1;
}
static void check_alarms(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    long long minute = (long long)now / 60;
    for (int i = 0; i < NALARMS; i++) {
        alarm_t *a = &g_al[i];
        if (!a->on || a->fired == minute || tm.tm_hour != a->hour || tm.tm_min != a->minute) continue;
        int wd = (tm.tm_wday + 6) % 7;
        int due = a->freq == 0 || (a->freq == 1 && a->days[wd]) ||
                  (a->freq == 2 && a->day == tm.tm_mday && a->month == tm.tm_mon + 1 && a->year == tm.tm_year + 1900);
        if (!due) continue;
        a->fired = minute;
        char p[1100];
        alarm_list(i, p, sizeof p);
        fprintf(stderr, "mfmb_tray: alarm %d (%s): %s\n", i, a->name, p);
        run_mmjb(p);
    }
}
static void tick_cb(void *u, mm_ws *ws) { (void)u; (void)ws; check_alarms(); }
static void bus_cb(void *u, mm_ws *ws)
{
    (void)u;
    if (g_sni && mm_sni_process(g_sni) < 0) { g_quit = 1; mm_ws_close(ws); }
    if (g_quit) mm_ws_close(ws);
}
static int g_pending;
static void open_done(void *u, const char *path) { (void)u; if (path) run_mmjb(path); }
static void command(void *u, int id)
{
    (void)u;
    switch (id) {
    case ID_RUN: run_mmjb(NULL); break;
    case ID_WEB: open_url("http://www.musicmatch.com"); break;
    case ID_TOGGLE: run_mmjb("/TogglePlay"); break;
    case ID_NEXT: run_mmjb("/NextTrack"); break;
    case ID_PREV: run_mmjb("/PrevTrack"); break;
    case ID_OPEN: {
        static const char *flt[] = { "MP3 Files (*.MP3)\0*.mp3", "M3U Files (*.M3U)\0*.m3u", "WMA Files (*.WMA)\0*.wma",
                                     "CDA Files (*.CDA)\0*.cda", "PLS Files (*.PLS)\0*.pls",
                                     "Ogg Vorbis, FLAC, Opus, WAV\0*.ogg;*.flac;*.opus;*.wav" };
        if (mm_sni_open_file(g_sni, "Open", flt, 6, open_done, NULL) < 0)
            fprintf(stderr, "mfmb_tray: %s\n", mm_sni_error());
        break;
    }
    case ID_ASSOC: g_pending = 133; break;
    case ID_ALARMS: g_pending = 131; g_alarm_sel = g_last_alarm; break;
    case ID_DISABLE: mm_tray_set_enabled(0); g_quit = 1; break;
    case ID_CLOSE: mm_tray_mark_closed(1); g_quit = 1; break;
    default:
        if (id >= ID_ALARM0 && id < ID_ALARM0 + NALARMS) { g_pending = 131; g_alarm_sel = id - ID_ALARM0; }
    }
}
static void activate(void *u) { (void)u; run_mmjb(NULL); }
static void on_signal(int s) { (void)s; g_quit = 1; }
static volatile sig_atomic_t g_icon_changed;
static void on_usr1(int s) { (void)s; g_icon_changed = 1; }
static uint8_t *g_icon_default; static int g_icon_default_len;
static void load_icon(const uint8_t **out, int *len, uint8_t **owned)
{
    long n = 0;
    *owned = mm_tray_skin_icon(&n);
    if (*owned) { *out = *owned; *len = (int)n; }
    else { *out = g_icon_default; *len = g_icon_default_len; }
}
static const char *find_data(void)
{
    static char out[1200];
    char app[1024];
    mm_app_dir(app, sizeof app);
    const char *cands[5];
    char a[1200], b[1200], c[1200];
    snprintf(a, sizeof a, "%s/data", app);
    snprintf(b, sizeof b, "%s/../share/mfmb", app);
    const char *xh = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (xh && *xh) snprintf(c, sizeof c, "%s/mfmb", xh); else snprintf(c, sizeof c, "%s/.local/share/mfmb", h ? h : ".");
    int n = 0;
    cands[n++] = a; cands[n++] = b; cands[n++] = c;
    cands[n++] = "/usr/local/share/mfmb"; cands[n++] = "/usr/share/mfmb";
    for (int i = 0; i < n; i++) {
        snprintf(out, sizeof out, "%s/Dialogs-tray.txt", cands[i]);
        if (access(out, R_OK) == 0) { snprintf(out, sizeof out, "%s", cands[i]); return out; }
    }
    return NULL;
}
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (!strncmp(argv[i], "--backend=", 10) && mm_ws_backend_parse(argv[i] + 10, &g_backend)) {
            fprintf(stderr, "mfmb_tray: --backend: auto, wayland or x11\n");
            return 2;
        }
    g_data = find_data();
    if (!g_data) { fprintf(stderr, "mfmb_tray: data directory not found\n"); return 1; }
    mm_settings_use_file("tray.ini");
    alarms_load();
    if (mm_text_init()) { fprintf(stderr, "mfmb_tray: font init failed\n"); return 1; }
    char p[1300];
    snprintf(p, sizeof p, "%s/Dialogs-tray.txt", g_data);
    mm_dlg_load(p);
    types133();
    if (!mm_tray_claim()) { fprintf(stderr, "mfmb_tray: QuickPlay is already running\n"); return 0; }
    mm_tray_mark_closed(0);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_usr1;
    sigaction(SIGUSR1, &sa, NULL);
    snprintf(p, sizeof p, "%s/Resources/mm_tray_138.argb", g_data);
    uint8_t *icon = NULL; int icon_len = 0;
    FILE *f = fopen(p, "rb");
    if (f) {
        fseek(f, 0, SEEK_END); icon_len = (int)ftell(f); fseek(f, 0, SEEK_SET);
        icon = malloc((size_t)icon_len);
        if (fread(icon, 1, (size_t)icon_len, f) != (size_t)icon_len) icon_len = 0;
        fclose(f);
    }
    g_icon_default = icon; g_icon_default_len = icon_len;
    mm_sni_cb cb = { NULL, menu_cb, command, activate, NULL };
    const uint8_t *cur; int cur_len; uint8_t *skin_icon;
    g_icon_changed = 0;
    load_icon(&cur, &cur_len, &skin_icon);
    g_sni = mm_sni_new("mfmb_tray", "MusicFire Matchbox", cur, cur_len, cb);
    free(skin_icon);
    if (!g_sni) { fprintf(stderr, "mfmb_tray: %s\n", mm_sni_error()); mm_tray_release(); return 1; }
    if (!mm_sni_registered(g_sni)) fprintf(stderr, "mfmb_tray: %s; waiting for one\n", mm_sni_error());
    if (!mm_settings_get_int("MainApp", "DontAsk", 0)) {
        int lost = 0;
        for (int t = 0; t < MM_AS_COUNT; t++) lost |= mm_assoc_wanted(t) && !mm_assoc_get(t);
        if (lost) g_pending = 134;
    }
    long long last = 0;
    while (!g_quit) {
        if (g_pending) {
            int d = g_pending;
            g_pending = 0;
            run_dialog(d, d == 131 ? init131 : d == 133 ? init133 : d == 134 ? init134 : NULL);
            continue;
        }
        struct pollfd pf = { mm_sni_fd(g_sni), (short)mm_sni_events(g_sni), 0 };
        int r = poll(&pf, 1, 1000);
        if (r < 0 && errno != EINTR) break;
        if (mm_sni_process(g_sni) < 0) break;
        if (g_icon_changed) {
            g_icon_changed = 0;
            load_icon(&cur, &cur_len, &skin_icon);
            mm_sni_set_icon(g_sni, cur, cur_len);
            free(skin_icon);
        }
        time_t now = time(NULL);
        if (now != last) { last = now; check_alarms(); }
    }
    mm_sni_free(g_sni);
    free(g_icon_default);
    mm_tray_release();
    mm_text_shutdown();
    return 0;
}
