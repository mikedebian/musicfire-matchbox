#include "gfx/text.h"
#include "app/settings.h"
#include "gfx/bmp.h"
#include "skin/theme.h"
#include "skin/builtin.h"
#include "ui/mainwnd.h"
#include "platform/window.h"
#include "audio/audio.h"
#include "app/options.h"
#include "ui/dialog.h"
#include "app/modal.h"
#include "app/recorder.h"
#include "app/update.h"
#include "audio/video.h"
#include "cd/cdmon.h"
#include "app/library.h"
#include "app/ddf.h"
#include "app/datpl.h"
#include "app/tags.h"
#include "ui/libgrid.h"
#include "app/instance.h"
#include "ui/balloon.h"
#include "ui/media.h"
#include "version.h"
#include "ui/controls.h"
#include "ui/mediawnd.h"
#include "ui/welcome.h"
#include "app/artwork.h"
#include "app/mbinfo.h"
#include "app/mbpage.h"
#include "app/trayctl.h"
#include "app/tagedit.h"
#include "app/lyrics.h"
#include "app/lyrprov.h"
#include "app/radiodir.h"
#include "app/radiomgr.h"
#include "ui/radiopage.h"
#include "app/cupsapi.h"
#include "app/cupsgate.h"
#include "audio/chime.h"
#include "app/print.h"
#include "app/printdlg.h"
#include "app/cdcreate.h"
#include "app/devdlg.h"
#include "app/adjdlg.h"
#include "app/stagdlg.h"
#include "app/mbsched.h"
#include "app/jcdlg.h"
#include "app/jewel.h"
#include "audio/decoder.h"
#include <math.h>
#include <dirent.h>
#include "app/eqdlg.h"
#include "app/dsp.h"
#include "app/dspui.h"
#include "audio/lv2host.h"
#include "platform/portal.h"
#include "app/wallpaper.h"
#include "gfx/image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "vis/mmvisual.h"
#include "app/visdlg.h"
#include "vis/render_sw.h"
#include "app/rack.h"
#include <errno.h>
#include <sys/wait.h>
#include <poll.h>
#include <time.h>
static int has_skins(const char *dir)
{
    char p[1300];
    struct stat st;
    snprintf(p, sizeof p, "%s/Skins", dir);
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static const char *find_data_dir(void)
{
    static char out[1200];
    char exe[1024];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        char *sl = strrchr(exe, '/');
        if (sl) *sl = 0;
        snprintf(out, sizeof out, "%s/data", exe);
        if (has_skins(out)) return out;
        snprintf(out, sizeof out, "%s/../share/mfmb", exe);
        if (has_skins(out)) return out;
    }
    const char *xh = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (xh && *xh) snprintf(out, sizeof out, "%s/mfmb", xh);
    else snprintf(out, sizeof out, "%s/.local/share/mfmb", home ? home : ".");
    if (has_skins(out)) return out;
    const char *xd = getenv("XDG_DATA_DIRS");
    char dirs[2048];
    snprintf(dirs, sizeof dirs, "%s", xd && *xd ? xd : "/usr/local/share:/usr/share");
    for (char *d = strtok(dirs, ":"); d; d = strtok(NULL, ":")) {
        snprintf(out, sizeof out, "%s/mfmb", d);
        if (has_skins(out)) return out;
    }
    return NULL;
}
static void default_theme(const char *data, char *name, size_t n)
{
    char p[1300], line[256];
    snprintf(name, n, "Neutronium");
    snprintf(p, sizeof p, "%s/MMSetup.ini", data);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (!strncasecmp(line, "DefaultTheme=", 13)) {
            char *v = line + 13;
            v[strcspn(v, "\r\n")] = 0;
            if (*v) snprintf(name, n, "%s", v);
            break;
        }
    }
    fclose(f);
}
static const mm_canvas *load_res(const char *data, int id, mm_canvas *c)
{
    char p[1300];
    snprintf(p, sizeof p, "%s/Resources/mmjb_%d.bmp", data, id);
    if (mm_bmp_load(p, c) == 0) return c;
    fprintf(stderr, "mfmb: note: %s missing\n", p);
    return NULL;
}
static const char *win_title[MM_WIN_COUNT] = { "MusicFire Matchbox", "PlayListMgr", "Expansion Window" };
static void menu_paint(void *u, int level, mm_canvas *c) { mm_mainwnd_menu_render(u, level, c); }
static void apply(mm_mainwnd *m, mm_ws *ws, mm_req r, uint32_t serial);
static int change_skin_apply(mm_ws *ws);
static uint32_t g_press_serial;
static void menu_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y)
{
    if (k == MM_PTR_WHEEL) return;
    apply(u, ws, mm_mainwnd_menu_pointer(u, level, (int)k, x, y), 0);
}
static void menu_dismissed(void *u, mm_ws *ws) { mm_mainwnd_menu_dismissed(u); mm_ws_redraw(ws); }
static void on_oneshot(void *u, mm_ws *ws) { apply(u, ws, mm_mainwnd_menu_timer(u), 0); }
static int g_iconized, g_hidden;
static void rec_place(mm_ws *ws);
static void rec_small(mm_ws *ws, int small);
static int g_rec_small_hidden;
static int g_rack;
static void rk_before_open(mm_ws *ws, int win, int w, int h);
static void rk_after_sync(mm_ws *ws);
static void rk_save(mm_ws *ws, int win);
static int rk_drag_begin(mm_ws *ws, int win);
static void rk_resize_begin(mm_ws *ws, int win, unsigned edges);
static void sync_windows(mm_mainwnd *m, mm_ws *ws, int resize)
{
    if (g_iconized) return;
    for (int i = 0; i < MM_WIN_COUNT; i++) {
        int open = mm_ws_win_is_open(ws, i);
        if (i > 0) {
            int mw, mh;
            mm_mainwnd_min_size(m, i, &mw, &mh);
            mm_ws_set_resizable(ws, i, m->compositor_resize, mw, mh, 0, 0);
        }
        if (i > 0 && m->win_vis[i] && !open) { rk_before_open(ws, i, m->win_w[i], m->win_h[i]); mm_ws_win_open(ws, i, m->win_w[i], m->win_h[i], win_title[i]); }
        else if (i > 0 && !m->win_vis[i] && open) mm_ws_win_close(ws, i);
        else if (open && resize) mm_ws_resize(ws, i, m->win_w[i], m->win_h[i]);
    }
    rec_place(ws);
    rec_small(ws, m->mode == MM_MODE_SMALL);
    rk_after_sync(ws);
}
static const char *g_data;
static mm_mainwnd *g_mw;
static mm_library *g_lib;
static mm_libgrid g_lg;
static mm_recorder *g_rec;
static char g_skin[1600];
static mm_theme *g_theme;
static int ci_cmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static int skin_list(char *names[], int max)
{
    char p[1400];
    int n = 0;
    snprintf(p, sizeof p, "%s/Skins", g_data);
    DIR *d = opendir(p);
    if (!d) return 0;
    struct dirent *de;
    while ((de = readdir(d)) && n < max) {
        if (de->d_name[0] == '.') continue;
        char q[1700];
        struct stat st;
        snprintf(q, sizeof q, "%s/%s", p, de->d_name);
        if (stat(q, &st) == 0 && S_ISDIR(st.st_mode)) names[n++] = strdup(de->d_name);
    }
    closedir(d);
    for (int i = 0; i < mm_builtin_n && n < max; i++) {
        int dup = 0;
        for (int k = 0; k < n && !dup; k++) dup = !strcasecmp(names[k], mm_builtin_table[i].name);
        if (!dup) names[n++] = strdup(mm_builtin_table[i].name);
    }
    qsort(names, n, sizeof names[0], ci_cmp);
    return n;
}
static void publish_skins(mm_mainwnd *m)
{
    char *names[64];
    int n = skin_list(names, 64);
    m->nskins = n; m->cur_skin = -1;
    for (int i = 0; i < n; i++) {
        snprintf(m->skins[i], sizeof m->skins[i], "%s", names[i]);
        if (!strcmp(names[i], g_skin)) m->cur_skin = i;
        free(names[i]);
    }
}
static void sync_tray_icon(const mm_theme *t)
{
    const char *f = t ? mm_ini_get(mm_theme_ini(t), "MMJBTray", "Icon") : NULL;
    unsigned char *d = NULL;
    long len = 0;
    char p[1400];
    if (f && mm_theme_file(t, f, p, sizeof p) == 0) {
        FILE *fp = fopen(p, "rb");
        if (fp) {
            if (fseek(fp, 0, SEEK_END) == 0) {
                long n = ftell(fp);
                if (n > 0 && n <= 4L << 20 && fseek(fp, 0, SEEK_SET) == 0 && (d = malloc((size_t)n)) &&
                    fread(d, 1, (size_t)n, fp) == (size_t)n) len = n;
            }
            fclose(fp);
        }
        if (d && !mm_tray_icon_valid(d, len)) {
            fprintf(stderr, "mfmb: the skin's tray icon '%s' is not valid; the original is used\n", f);
            free(d); d = NULL; len = 0;
        }
    }
    mm_tray_set_skin_icon(d, len);
    free(d);
}
static void apply_skin(mm_mainwnd *m, int dir, int pick)
{
    char p[1400], *names[128];
    int n = skin_list(names, 128), cur;
    if (!n) return;
    for (cur = 0; cur < n && strcmp(names[cur], g_skin); cur++) {}
    int next = pick < 0 ? cur : pick > 0 ? (pick - 1 < n ? pick - 1 : cur)
             : dir > 0 ? (cur + 1 >= n ? 0 : cur + 1) : (cur - 1 < 0 ? n - 1 : cur - 1);
    if (next >= n) { for (int i = 0; i < n; i++) free(names[i]); return; }
    snprintf(p, sizeof p, "%s/Skins/%s", g_data, names[next]);
    mm_theme *t = mm_theme_load(p);
    if (t) {
        mm_mainwnd_change_theme(m, t);
        if (g_theme) mm_theme_free(g_theme);
        g_theme = t;
        snprintf(g_skin, sizeof g_skin, "%s", names[next]);
        mm_settings_set_str("MMSkin", "CurrentTheme", g_skin);
        sync_tray_icon(t);
    } else fprintf(stderr, "mfmb: could not load skin '%s'\n", names[next]);
    for (int i = 0; i < n; i++) free(names[i]);
    publish_skins(m);
}
static mm_audio *g_audio;
static int g_preview, g_preview_kbps;
static char g_preview_path[1024];
static double vis_now(void);
static int g_trackmark;
static double g_tm_since;
static void track_ended(mm_mainwnd *m, mm_ws *ws);
static void radio_tick(mm_ws *ws);
static int g_radio;
static int g_radio_kbps;
static void audio_tick(void *u, mm_ws *ws)
{
    mm_mainwnd *m = u;
    if (g_radio) radio_tick(ws);
    if (g_tm_since > 0 && vis_now() - g_tm_since >= 3.75) { g_tm_since = 0; track_ended(m, ws); return; }
    if (!g_audio || !m->playing) return;
    double pos = mm_audio_position(g_audio), dur = mm_audio_duration(g_audio);
    int kbps = g_radio ? g_radio_kbps : g_preview ? g_preview_kbps : m->cur_track >= 0 ? m->tracks[m->cur_track].kbps : 0;
    mm_mainwnd_track_position(m, (int)(pos * 1000), (int)(dur * 1000), dur > 0 ? pos / dur : 0, kbps);
    mm_ws_redraw(ws);
}
static mm_media g_media;
static mm_mediawnd g_mwv;
static int g_media_open;
static unsigned g_art_req;
static mm_cdmon *g_mon;
static void well_draw(void *u, mm_canvas *c, mm_rect r, const mm_canvas *idle)
{
    (void)u;
    if (g_media_open) { if (idle) mm_blit(c, r.x, r.y, idle, 0, 0, r.w, r.h); return; }
    mm_media_render(&g_media, c, r, idle);
}
static void art_for(const char *path)
{
    if (mm_art_fd() < 0 || !path) return;
    if (!strncmp(path, "cdda://", 7)) {
        const mm_cd_disc *d = g_mon ? mm_cdmon_disc(g_mon) : NULL;
        if (d && d->ntracks > 0) g_art_req = mm_art_request_cd(d);
        else { g_art_req = 0; mm_media_set_art(&g_media, NULL, NULL); }
        return;
    }
    if (strstr(path, "://")) { g_art_req = 0; mm_media_set_art(&g_media, NULL, NULL); return; }
    g_art_req = mm_art_request_file(path);
}
static void msgbox(void *u, const char *title, const char *text);
static void portal_watch(mm_ws *ws);
static mm_options *g_opt;
static void wp_event(void *u, mm_ws *ws)
{
    (void)u;
    char msg[900];
    int closed;
    if (mm_wp_reap(msg, sizeof msg, &closed) && msg[0]) msgbox(NULL, "Wallpaper", msg);
    if (closed) mm_ws_slot_fd(ws, MM_WS_SLOT_WALLPAPER, -1, NULL);
}
static void wp_watch(mm_ws *ws, int fd) { if (fd >= 0) mm_ws_slot_fd(ws, MM_WS_SLOT_WALLPAPER, fd, wp_event); }
static void wp_art(mm_ws *ws)
{
    const char *exe = mm_opt_get(103, 9160);
    if (!mm_opt_int(103, 1603) || !exe || !*exe || !g_media.have_art) return;
    if (!mm_wp_art_changed(&g_media.art)) return;
    char path[1200], err[600];
    if (mm_wp_write_art(&g_media.art, path, sizeof path)) { fprintf(stderr, "wallpaper: the album art file could not be written\n"); return; }
    int fd = mm_wp_run(exe, mm_opt_get(103, 9161), path, 0, err, sizeof err);
    if (fd == -1) fprintf(stderr, "wallpaper: %s\n", err);
    else wp_watch(ws, fd);
}
static void wp_test(mm_ws *ws)
{
    char exe[1100], args[2100], path[1200], err[600], cmd[3600], t[3800];
    mm_options_wp_fields(g_opt, exe, sizeof exe, args, sizeof args);
    if (!*exe) { msgbox(NULL, "Wallpaper", "Enter the wallpaper application first (or use Locate Wallpaper Application...)."); return; }
    if (!g_media.have_art) { msgbox(NULL, "Wallpaper", "There is no album art to test with: play a song that has album art, then test again."); return; }
    if (mm_wp_write_art(&g_media.art, path, sizeof path)) { msgbox(NULL, "Wallpaper", "The album art file could not be written."); return; }
    int fd = mm_wp_run(exe, args, path, 1, err, sizeof err);
    if (fd == -1) { msgbox(NULL, "Wallpaper", err); return; }
    wp_watch(ws, fd);
    mm_wp_command_text(exe, args, path, cmd, sizeof cmd);
    snprintf(t, sizeof t, "Started:\n%s", cmd);
    msgbox(NULL, "Wallpaper", t);
    if (fd == -2) wp_event(NULL, ws);
}
static void wp_located(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "Wallpaper", err); return; }
    if (g_opt) { mm_options_wp_set_exe(g_opt, path); mm_ws_redraw(ws); }
}
static void art_event(void *u, mm_ws *ws)
{
    (void)u;
    mm_art_result r;
    if (!mm_art_take(&r)) return;
    if (r.id != g_art_req) { if (r.src != MM_ART_NONE) mm_canvas_free(&r.img); return; }
    mm_media_set_art(&g_media, r.src != MM_ART_NONE ? &r.img : NULL, r.album);
    wp_art(ws);
    mm_ws_redraw(ws);
}
static const char *art_contact(void)
{
    const char *v = mm_opt_get(136, 9132);
    return v ? v : "";
}
static void art_start(mm_ws *ws)
{
    mm_art_cfg c;
    mm_art_defaults(&c);
    c.online = mm_settings_get_int("Artwork", "Online", 1);
    int fd = mm_art_start(&c, art_contact());
    if (fd >= 0 && ws) mm_ws_slot_fd(ws, MM_WS_SLOT_ART, fd, art_event);
}
static mm_tagedit *g_te;
static mm_lyrprov *g_lpd;
static void lyr_event(void *u, mm_ws *ws)
{
    (void)u;
    mm_lyr_result r;
    while (mm_lyr_take(&r)) {
        int hit = 0;
        if (g_te && mm_tagedit_lyrics_result(g_te, &r)) hit = 1;
        if (g_lpd && mm_lyrprov_result(g_lpd, &r)) hit = 1;
        free(r.text);
        if (hit) mm_ws_redraw(ws);
    }
}
static void lyr_start(mm_ws *ws)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *c = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    char cfg[1024], cache[1100], base[1024];
    if (x && *x) snprintf(cfg, sizeof cfg, "%s/mfmb", x); else snprintf(cfg, sizeof cfg, "%s/.config/mfmb", h ? h : ".");
    if (c && *c) snprintf(base, sizeof base, "%s", c); else snprintf(base, sizeof base, "%s/.cache", h ? h : ".");
    mkdir(base, 0700);
    snprintf(cache, sizeof cache, "%s/mfmb", base);
    mkdir(cache, 0755);
    snprintf(cache, sizeof cache, "%s/mfmb/lyrics", base);
    int fd = mm_lyr_start(cfg, cache);
    if (fd >= 0 && ws) mm_ws_slot_fd(ws, MM_WS_SLOT_LYRICS, fd, lyr_event);
}
static mm_eqdlg *g_eq;
static void eq_apply(void *u, int on, const int v[11]) { (void)u; if (g_audio) mm_audio_set_eq(g_audio, on, v); }
static void eq_result(mm_ws *ws, int res);
static void eqpop_paint(void *u, int level, mm_canvas *c) { (void)u; (void)level; if (g_eq) mm_dlg_popup_render(mm_eqdlg_dialog(g_eq), c); }
static void eqpop_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y)
{
    (void)u; (void)level;
    if (!g_eq) return;
    mm_dlg *d = mm_eqdlg_dialog(g_eq);
    int res = k == MM_PTR_WHEEL ? mm_dlg_popup_wheel(d, mm_ws_wheel(ws)) : mm_dlg_popup_pointer(d, (int)k, x, y);
    eq_result(ws, mm_eqdlg_result(g_eq, res));
}
static void eqpop_dismissed(void *u, mm_ws *ws) { (void)u; if (g_eq) mm_dlg_popup_dismissed(mm_eqdlg_dialog(g_eq)); mm_ws_redraw(ws); }
static void eq_result(mm_ws *ws, int res)
{
    mm_dlg *d = mm_eqdlg_dialog(g_eq);
    if (res & MM_DLGR_POPUP_CLOSE) mm_ws_popup_close(ws, 0);
    if (res & MM_DLGR_POPUP) {
        int x, y, aw, ah, w, h;
        mm_dlg_popup_geom(d, &x, &y, &aw, &ah, &w, &h);
        mm_ws_popup_callbacks pcb = { NULL, eqpop_paint, eqpop_pointer, eqpop_dismissed };
        mm_ws_popup_close(ws, 0);
        mm_ws_popup_open(ws, MM_WS_EQ_WIN, x, y + ah, 1, 1, w, h, 0, pcb);
        mm_ws_popup_redraw(ws);
    }
    if (res & (MM_DLGR_CANCEL | MM_DLGR_OK)) { mm_ws_popup_close(ws, 0); mm_ws_win_close(ws, MM_WS_EQ_WIN); return; }
    if (res) { mm_ws_redraw_win(ws, MM_WS_EQ_WIN); mm_ws_popup_redraw(ws); }
}
static mm_dspui *g_dspui;
static mm_modal *g_modal;
static void msgbox(void *u, const char *title, const char *text);
static void dsp_msg(const char *t) { if (t && *t) msgbox(NULL, "Sound Enhancement", t); }
static void dspui_tick(void *u, mm_ws *ws);
static void dspui_timer(mm_ws *ws) { mm_ws_slot_timer(ws, MM_WS_SLOT_DSPUI, g_dspui && mm_dspui_needs_tick(g_dspui) ? 100 : 0, dspui_tick); }
static void dspui_close(mm_ws *ws)
{
    if (!g_dspui) return;
    if (ws) { mm_ws_popup_close(ws, 0); mm_ws_win_close(ws, MM_WS_DSP_WIN); mm_ws_slot_timer(ws, MM_WS_SLOT_DSPUI, 0, NULL); }
    mm_dspui_free(g_dspui);
    g_dspui = NULL;
}
static void dspui_show(mm_ws *ws)
{
    if (!ws) return;
    if (g_dspui && (!mm_dsp_current() || strcmp(mm_dspui_uri(g_dspui), mm_dsp_current()))) dspui_close(ws);
    if (!g_dspui) g_dspui = mm_dspui_open();
    if (!g_dspui) return;
    int w, h;
    mm_dlg_size(mm_dspui_dialog(g_dspui), &w, &h);
    mm_ws_win_open(ws, MM_WS_DSP_WIN, w, h, mm_dlg_title(mm_dspui_dialog(g_dspui)));
    mm_ws_redraw_win(ws, MM_WS_DSP_WIN);
    dspui_timer(ws);
}
static void dspui_sync(mm_ws *ws)
{
    if (mm_dsp_current() && mm_dsp_ui_shown()) dspui_show(ws);
    else dspui_close(ws);
}
static void dspui_result(mm_ws *ws, int res);
static void dspop_paint(void *u, int level, mm_canvas *c) { (void)u; (void)level; if (g_dspui) mm_dlg_popup_render(mm_dspui_dialog(g_dspui), c); }
static void dspop_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y)
{
    (void)u; (void)level;
    if (!g_dspui) return;
    mm_dlg *d = mm_dspui_dialog(g_dspui);
    dspui_result(ws, k == MM_PTR_WHEEL ? mm_dlg_popup_wheel(d, mm_ws_wheel(ws)) : mm_dlg_popup_pointer(d, (int)k, x, y));
}
static void dspop_dismissed(void *u, mm_ws *ws) { (void)u; if (g_dspui) mm_dlg_popup_dismissed(mm_dspui_dialog(g_dspui)); mm_ws_redraw(ws); }
static void dspui_result(mm_ws *ws, int res)
{
    if (!g_dspui) return;
    mm_dlg *d = mm_dspui_dialog(g_dspui);
    if (res & MM_DLGR_POPUP_CLOSE) mm_ws_popup_close(ws, 0);
    if (res & MM_DLGR_POPUP) {
        int x, y, aw, ah, w, h;
        mm_dlg_popup_geom(d, &x, &y, &aw, &ah, &w, &h);
        mm_ws_popup_callbacks pcb = { NULL, dspop_paint, dspop_pointer, dspop_dismissed };
        mm_ws_popup_close(ws, 0);
        mm_ws_popup_open(ws, MM_WS_DSP_WIN, x, y + ah, 1, 1, w, h, 0, pcb);
        mm_ws_popup_redraw(ws);
    }
    res = mm_dspui_result(g_dspui, res & ~(MM_DLGR_POPUP | MM_DLGR_POPUP_CLOSE));
    if (res & MM_DLGR_CANCEL) { mm_dsp_set_ui_shown(0); dspui_close(ws); return; }
    dspui_timer(ws);
    if (res) { mm_ws_redraw_win(ws, MM_WS_DSP_WIN); mm_ws_popup_redraw(ws); }
}
static void dspui_tick(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_dspui) { mm_ws_slot_timer(ws, MM_WS_SLOT_DSPUI, 0, NULL); return; }
    if (mm_dspui_tick(g_dspui)) mm_ws_redraw_win(ws, MM_WS_DSP_WIN);
    dspui_timer(ws);
}
static void dsp_track(mm_ws *ws, int rate, int channels)
{
    char msg[700];
    if (mm_dsp_format(rate, channels, msg, sizeof msg)) { dsp_msg(msg); dspui_sync(ws); }
}
static int g_dsp_gen_shown = -1;
static void dsp_scanned(void *u, mm_ws *ws)
{
    (void)u;
    mm_ws_slot_fd(ws, MM_WS_SLOT_DSPSCAN, -1, NULL);
    mm_lv2_scan_finish();
    if (g_modal && mm_modal_id(g_modal) == 297) { mm_modal_dsp_scanned(g_modal); mm_ws_redraw(ws); }
    g_dsp_gen_shown = mm_lv2_gen();
}
static void dsp_scan(mm_ws *ws)
{
    if (!ws || !mm_lv2_available()) return;
    int fd = mm_lv2_scan_start();
    if (fd >= 0) mm_ws_slot_fd(ws, MM_WS_SLOT_DSPSCAN, fd, dsp_scanned);
}
static void eq_show(mm_ws *ws)
{
    if (!g_eq || !ws) return;
    int w, h;
    mm_dlg_size(mm_eqdlg_dialog(g_eq), &w, &h);
    mm_ws_win_open(ws, MM_WS_EQ_WIN, w, h, mm_dlg_title(mm_eqdlg_dialog(g_eq)));
    mm_ws_redraw_win(ws, MM_WS_EQ_WIN);
}
static mm_mediawnd g_gsv;
static mm_welcome g_gs;
static int g_gs_open, g_gs_pending;
static int g_gs_init;
static mm_ws *g_ws;
static void gs_content(void *u, mm_canvas *c, mm_rect r)
{
    (void)u;
    mm_welcome_render(&g_gs, c, r);
    static int frames;
    if (mm_welcome_animating(&g_gs)) { mm_ws_animate(g_ws, MM_WS_WELCOME_WIN); frames++; }
    else if (frames) frames = 0;
}
static void gs_open(mm_ws *ws, int open)
{
    if (open == g_gs_open) { if (open) mm_ws_redraw_win(ws, MM_WS_WELCOME_WIN); return; }
    const mm_ini *ini = mm_theme_ini(g_theme);
    if (open) {
        g_gsv.theme = g_theme; g_gsv.section = "MMJBWelcome"; g_gsv.label = "wellabel.bmp";
        int mw = mm_ini_int(ini, "MMJBWelcome", "MinX", 100), mh = mw, rc[4];
        if (mm_settings_load_rect("Getting Started", rc) && rc[2] - rc[0] >= mw && rc[3] - rc[1] >= mh) { g_gsv.w = rc[2] - rc[0]; g_gsv.h = rc[3] - rc[1]; }
        else { g_gsv.w = mm_ini_int(ini, "MMJBWelcome", "Width", 620); g_gsv.h = mm_ini_int(ini, "MMJBWelcome", "Height", 425); }
        g_gsv.hover_close = g_gsv.press_close = 0;
        if (!g_gs_init && g_data) {
            char dir[1024];
            snprintf(dir, sizeof dir, "%s/HTML_HELP", g_data);
            mm_welcome_init(&g_gs, dir);
            g_gs_init = 1;
        }
        mm_welcome_reset(&g_gs);
        rk_before_open(ws, MM_WS_WELCOME_WIN, g_gsv.w, g_gsv.h);
        mm_ws_win_open(ws, MM_WS_WELCOME_WIN, g_gsv.w, g_gsv.h, "Getting Started");
        mm_ws_set_resizable(ws, MM_WS_WELCOME_WIN, g_mw ? g_mw->compositor_resize : 1, mw, mh, 0, 0);
    } else {
        int rc[4] = { 0, 0, g_gsv.w, g_gsv.h };
        mm_settings_set_rect("Getting Started", rc);
        rk_save(ws, MM_WS_WELCOME_WIN);
        mm_ws_win_close(ws, MM_WS_WELCOME_WIN);
    }
    g_gs_open = open;
}
static void gs_pointer(mm_ws *ws, int k, int x, int y, uint32_t serial)
{
    int hand = 0, inside = 0;
    int r = mm_welcome_pointer(&g_gs, k, x, y, k == MM_PTR_WHEEL ? mm_ws_wheel(ws) : 0, &hand, &inside);
    if (r) mm_ws_redraw_win(ws, MM_WS_WELCOME_WIN);
    if (inside) { if (k == MM_PTR_MOTION) mm_ws_set_cursor(ws, hand ? MM_CURSOR_HAND : MM_CURSOR_ARROW); return; }
    if (k == MM_PTR_WHEEL) return;
    int f = mm_mediawnd_pointer(&g_gsv, k, x, y);
    if (k == MM_PTR_MOTION) mm_ws_set_cursor(ws, mm_cursor_for_edges(mm_mediawnd_edges(&g_gsv, x, y)));
    if (f == MM_MW_CLOSE) gs_open(ws, 0);
    else if (f == MM_MW_MOVE) { if (!rk_drag_begin(ws, MM_WS_WELCOME_WIN)) mm_ws_move(ws, MM_WS_WELCOME_WIN, serial); }
    else if (f == MM_MW_RESIZE) { if (g_rack) rk_resize_begin(ws, MM_WS_WELCOME_WIN, g_gsv.resize_edges); else mm_ws_begin_resize(ws, MM_WS_WELCOME_WIN, serial, g_gsv.resize_edges); }
    else if (f == MM_MW_REDRAW) mm_ws_redraw_win(ws, MM_WS_WELCOME_WIN);
}
static void vis_timer(mm_ws *ws);
static void media_open(mm_ws *ws, int open)
{
    if (open == g_media_open) return;
    if (open) {
        g_mwv.theme = g_theme;
        int rc[4], mw, mh;
        mm_mediawnd_min_size(g_theme, &mw, &mh);
        if (mm_settings_load_rect("Media Window", rc) && rc[2] - rc[0] >= mw && rc[3] - rc[1] >= mh) { g_mwv.w = rc[2] - rc[0]; g_mwv.h = rc[3] - rc[1]; }
        else { g_mwv.w = 200; g_mwv.h = 200; }
        g_mwv.hover_close = g_mwv.press_close = 0;
        rk_before_open(ws, MM_WS_MEDIA_WIN, g_mwv.w, g_mwv.h);
        mm_ws_win_open(ws, MM_WS_MEDIA_WIN, g_mwv.w, g_mwv.h, "Media Window");
        mm_ws_set_resizable(ws, MM_WS_MEDIA_WIN, g_mw ? g_mw->compositor_resize : 1, mw, mh, 0, 0);
    } else {
        int rc[4] = { 0, 0, g_mwv.w, g_mwv.h };
        mm_settings_set_rect("Media Window", rc);
        rk_save(ws, MM_WS_MEDIA_WIN);
        mm_ws_win_close(ws, MM_WS_MEDIA_WIN);
    }
    g_media_open = open;
    vis_timer(ws);
    if (g_mw) g_mw->media_visible = open;
    mm_settings_set_int("MainApp", "ArtVisible", open);
    mm_ws_redraw(ws);
}
static int g_mute;
static void audio_volume(double v) { if (g_audio) mm_audio_set_volume(g_audio, g_mute ? 0 : v); }
static int g_first_play;
static void arm_first_play(void) { g_first_play = 1; }
static mm_video *g_video;
static int vis_where(mm_rect *r);
static mm_rect g_vis_place;
static void video_paint(void *u, mm_canvas *c, mm_rect r) { (void)u; mm_media_render(&g_media, c, r, NULL); }
static void video_end(mm_ws *ws, int idle)
{
    if (!g_video && !g_media.have_video) return;
    mm_video_close(g_video); g_video = NULL;
    mm_media_video_off(&g_media);
    if (idle) mm_media_set_art(&g_media, NULL, NULL);
    if (ws) { mm_ws_slot_timer(ws, MM_WS_SLOT_VIDEO, 0, NULL); mm_ws_redraw(ws); }
}
static void video_tick(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_video || !g_mw || !g_mw->playing || !g_audio) { video_end(ws, 1); return; }
    mm_rect r;
    int win = vis_where(&r) - 1;
    mm_video_set(g_video, mm_audio_position(g_audio), !g_mw->paused, win >= 0 ? r.w : 0, win >= 0 ? r.h : 0);
    if (win < 0 || !mm_video_take(g_video, &g_media.video)) return;
    g_media.have_video = 1;
    if (!mm_ws_can_update(ws, win)) return;
    if (!mm_ws_update_rect(ws, win, r, video_paint, NULL)) mm_ws_redraw_win(ws, win);
}
static void video_begin(mm_ws *ws, const char *path)
{
    video_end(ws, 0);
    if (!ws || !mm_decoder_is_video(path) || !(g_video = mm_video_open(path))) return;
    mm_ws_vis_close(ws);
    g_vis_place = (mm_rect){ 0, 0, 0, 0 };
    mm_ws_slot_timer(ws, MM_WS_SLOT_VIDEO, 15, video_tick);
}
static int radio_opened(mm_ws *ws);
static void radio_ended(mm_ws *ws, int error);
static void radio_off(void);
static unsigned g_open_gen;
static int g_open_idx = -1, g_open_tries;
static void play_started(mm_mainwnd *m, mm_ws *ws, int idx, const mm_audio_info *in)
{
    if (in->kbps > 0) m->tracks[idx].kbps = in->kbps;
    dsp_track(ws, in->rate, in->channels);
    audio_volume(m->volume);
    mm_audio_play(g_audio);
    mm_mainwnd_track_started(m, idx);
    art_for(m->tracks[idx].path);
    video_begin(ws, m->tracks[idx].path);
    if (g_first_play && mm_opt_int(103, 1497) == 1 && strncmp(m->tracks[idx].path, "MMJB::", 6)) {
        g_first_play = 0;
        if (ws) media_open(ws, 1);
    }
    if (ws) mm_ws_set_aux_timer(ws, 500, audio_tick);
}
static void play_from(mm_mainwnd *m, mm_ws *ws, int idx, int tries)
{
    g_preview = 0;
    radio_off();
    g_open_idx = -1;
    for (; tries < m->ntracks && idx >= 0; tries++) {
        mm_audio_info in;
        if (mm_decoder_is_stream(m->tracks[idx].path)) {
            unsigned g = mm_audio_open_async(g_audio, m->tracks[idx].path);
            if (g) { g_open_gen = g; g_open_idx = idx; g_open_tries = tries; m->cur_track = idx; return; }
        } else if (mm_audio_open(g_audio, m->tracks[idx].path, &in) == 0) {
            play_started(m, ws, idx, &in);
            return;
        }
        fprintf(stderr, "mfmb: %s\n", mm_audio_error(g_audio));
        m->cur_track = idx;
        idx = mm_mainwnd_next_index(m, 1);
    }
    mm_mainwnd_track_stopped(m);
}
static void play_index(mm_mainwnd *m, mm_ws *ws, int idx) { play_from(m, ws, idx, 0); }
static void stream_opened(mm_mainwnd *m, mm_ws *ws)
{
    mm_audio_info in;
    int r = mm_audio_open_result(g_audio, g_open_gen, &in), idx = g_open_idx;
    if (r == -2 || idx < 0 || idx >= m->ntracks) return;
    g_open_idx = -1;
    if (r == 0) { play_started(m, ws, idx, &in); return; }
    fprintf(stderr, "mfmb: %s\n", mm_audio_error(g_audio));
    m->cur_track = idx;
    play_from(m, ws, mm_mainwnd_next_index(m, 1), g_open_tries + 1);
}
static void track_ended(mm_mainwnd *m, mm_ws *ws)
{
    int n = mm_mainwnd_next_index(m, 1);
    if (n >= 0) play_index(m, ws, n);
    else { mm_audio_stop(g_audio); mm_mainwnd_track_stopped(m); mm_ws_set_aux_timer(ws, 0, NULL); }
}
static void audio_event(void *u, mm_ws *ws)
{
    mm_mainwnd *m = u;
    mm_audio_event ev;
    while ((ev = mm_audio_take_event(g_audio)) != MM_AUDIO_EV_NONE) {
        if ((ev == MM_AUDIO_EV_END || ev == MM_AUDIO_EV_ERROR) && g_radio) {
            radio_ended(ws, ev == MM_AUDIO_EV_ERROR);
        } else if (ev == MM_AUDIO_EV_END && g_preview) {
            g_preview = 0;
            mm_audio_stop(g_audio); mm_mainwnd_track_stopped(m); mm_ws_set_aux_timer(ws, 0, NULL);
        } else if (ev == MM_AUDIO_EV_END) {
            if (g_trackmark) g_tm_since = vis_now();
            else track_ended(m, ws);
        } else if (ev == MM_AUDIO_EV_EQLEVEL) {
            if (g_eq) { mm_eqdlg_limit(g_eq, mm_audio_eq_level(g_audio)); if (mm_ws_win_is_open(ws, MM_WS_EQ_WIN)) mm_ws_redraw_win(ws, MM_WS_EQ_WIN); }
        } else if (ev == MM_AUDIO_EV_DSP) {
            char msg[700];
            if (mm_dsp_audio_event(msg, sizeof msg)) { dsp_msg(msg); dspui_sync(ws); }
        } else if (ev == MM_AUDIO_EV_OPENED) {
            if (!radio_opened(ws)) stream_opened(m, ws);
        } else if (ev == MM_AUDIO_EV_ERROR) {
            fprintf(stderr, "mfmb: playback error: %s\n", mm_audio_error(g_audio));
            mm_mainwnd_track_stopped(m);
            mm_ws_set_aux_timer(ws, 0, NULL);
        }
    }
    mm_ws_redraw(ws);
}
static void do_audio(mm_mainwnd *m, mm_ws *ws, int cmd, int arg)
{
    if (!g_audio) return;
    if (cmd == MM_AUD_PLAY || cmd == MM_AUD_STOP || cmd == MM_AUD_SEEK) g_tm_since = 0;
    switch (cmd) {
    case MM_AUD_PLAY: mm_audio_stop(g_audio); play_index(m, ws, arg); break;
    case MM_AUD_PAUSE: mm_audio_pause(g_audio, 1); mm_mainwnd_track_paused(m, 1); break;
    case MM_AUD_RESUME: mm_audio_pause(g_audio, 0); mm_mainwnd_track_paused(m, 0); break;
    case MM_AUD_STOP:
        radio_off();
        mm_audio_stop(g_audio); mm_mainwnd_track_stopped(m);
        if (ws) mm_ws_set_aux_timer(ws, 0, NULL);
        break;
    case MM_AUD_SEEK: {
        double d = mm_audio_duration(g_audio);
        if (d > 0) mm_audio_seek(g_audio, d * arg / 1000.0);
        break;
    }
    case MM_AUD_VOLUME: audio_volume(arg / 100.0); break;
    }
}
static mm_options *g_opt;
static void open_modal(mm_ws *ws, int id);
static void open_url(const char *url);
static void cddb_config(void);
static void msgbox(void *u, const char *title, const char *text);
static void libui_apply(void);
static mm_ws *g_ws;
static void opt_applied(void *u)
{
    (void)u;
    if (g_audio) mm_audio_set_device(g_audio, mm_options_sound_device());
    cddb_config();
    if (mm_art_fd() >= 0) mm_art_set_contact(art_contact());
    libui_apply();
    if (g_rec) mm_recorder_settings_changed(g_rec);
    {
        static char last[3300];
        char now[3300];
        const char *e = mm_opt_get(103, 9160), *a = mm_opt_get(103, 9161);
        snprintf(now, sizeof now, "%d\n%s\n%s", mm_opt_int(103, 1603), e ? e : "", a ? a : "");
        if (strcmp(now, last)) {
            int first = !last[0];
            snprintf(last, sizeof last, "%s", now);
            if (!first) { mm_wp_stop(); if (g_ws) wp_art(g_ws); }
        }
    }
    if (g_ws) mm_ws_redraw(g_ws);
    const char *w = g_opt ? mm_options_warning(g_opt) : NULL;
    if (w) msgbox(NULL, "MusicFire Matchbox", w);
}
static void dlg_close(mm_ws *ws)
{
    if (!g_opt) return;
    mm_ws_popup_close(ws, 0);
    mm_ws_win_close(ws, MM_WS_DIALOG_WIN);
    mm_options_free(g_opt);
    g_opt = NULL;
}
static void dpop_paint(void *u, int level, mm_canvas *c) { (void)u; (void)level; if (g_opt) mm_dlg_popup_render(mm_options_dialog(g_opt), c); }
static void dlg_result(mm_ws *ws, int res);
static void dpop_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y)
{
    (void)u; (void)level;
    if (!g_opt) return;
    mm_dlg *d = mm_options_dialog(g_opt);
    int res = k == MM_PTR_WHEEL ? mm_dlg_popup_wheel(d, mm_ws_wheel(ws)) : mm_dlg_popup_pointer(d, (int)k, x, y);
    dlg_result(ws, res);
}
static void dpop_dismissed(void *u, mm_ws *ws) { (void)u; if (g_opt) mm_dlg_popup_dismissed(mm_options_dialog(g_opt)); mm_ws_redraw(ws); }
static void dlg_result(mm_ws *ws, int res)
{
    mm_dlg *d = mm_options_dialog(g_opt);
    if (res & MM_DLGR_POPUP_CLOSE) mm_ws_popup_close(ws, 0);
    if (res & MM_DLGR_COMMAND) {
        int pg, id; mm_dlg_last_command(d, &pg, &id);
        int modal = mm_options_command(g_opt, pg, id);
        if (modal == MM_OPT_WP_LOCATE) {
            if (mm_portal_open_file("Locate Wallpaper Application", NULL, NULL, wp_located, ws))
                msgbox(NULL, "Wallpaper", "No file chooser is available (xdg-desktop-portal): type the application's path instead.");
            else portal_watch(ws);
        }
        else if (modal == MM_OPT_WP_TEST) wp_test(ws);
        else if (modal) open_modal(ws, modal);
    }
    if (res & MM_DLGR_POPUP) {
        int x, y, aw, ah, w, h;
        mm_dlg_popup_geom(d, &x, &y, &aw, &ah, &w, &h);
        mm_ws_popup_callbacks pcb = { NULL, dpop_paint, dpop_pointer, dpop_dismissed };
        mm_ws_popup_close(ws, 0);
        mm_ws_popup_open(ws, MM_WS_DIALOG_WIN, x, y + ah, 1, 1, w, h, 0, pcb);
        mm_ws_popup_redraw(ws);
    }
    if (res & (MM_DLGR_APPLY | MM_DLGR_OK)) mm_options_save(g_opt);
    if (res & MM_DLGR_HELP) {
        msgbox(NULL, "MusicFire Matchbox", "Help is not available: the original's help file (mmjb.hlp) is a Windows Help file.");
        return;
    }
    if (res & (MM_DLGR_OK | MM_DLGR_CANCEL)) { dlg_close(ws); return; }
    if (res) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
}
static void dlg_open(mm_ws *ws, int page_dialog)
{
    if (g_opt) { mm_options_show(g_opt, page_dialog); mm_ws_redraw(ws); return; }
    if (g_mw) mm_libui_set(g_mw->db_view, g_lg.cols, g_lg.ncols);
    g_opt = mm_options_open(page_dialog, opt_applied, NULL);
    int w, h;
    mm_dlg_size(mm_options_dialog(g_opt), &w, &h);
    mm_ws_win_open(ws, MM_WS_DIALOG_WIN, w, h, mm_dlg_title(mm_options_dialog(g_opt)));
}
static mm_modal *g_modal;
static mm_dlg *g_msg;
static mm_modal *g_pmodal;
static mm_dlg *g_pmsg;
static int g_child;
static mm_printdlg *g_pd;
static mm_printdlg *active_pd(void);
static mm_cdc *g_cdc;
static mm_devdlg *g_dd;
static mm_adjdlg *g_adj;
static mm_stagdlg *g_stg;
static mm_jcdlg *g_jd;
static mm_dlg *g_ext, *g_pext;
static mm_visdirs *g_vdirs;
static mm_dlg *g_vconf;
static struct mm_radiomgr *g_rmgr;
static mm_dlg *g_rsearch;
static void lib_changed(mm_ws *ws);
static void scan_browsed(void *u, const char *path, const char *err);
static mm_dlg *modal_dlg(void) { return g_modal ? mm_modal_dialog(g_modal) : g_msg ? g_msg : g_ext; }
static mm_dlg *owner_dlg(void) { return g_pmodal ? mm_modal_dialog(g_pmodal) : g_pmsg ? g_pmsg : g_pext; }
static int modal_win(void) { return g_child ? MM_WS_MODAL2_WIN : MM_WS_MODAL_WIN; }
static void modal_close(mm_ws *ws)
{
    if (!g_modal && !g_msg && !g_ext) return;
    int back_to_cdc = 0;
    mm_ws_popup_close(ws, 0);
    mm_ws_win_close(ws, modal_win());
    if (g_modal && (mm_modal_id(g_modal) == 128 || mm_modal_id(g_modal) == 137)) mm_ws_slot_fd(ws, MM_WS_SLOT_CONV, -1, NULL);
    mm_modal_free(g_modal); g_modal = NULL;
    if (g_lpd && g_msg == mm_lyrprov_dialog(g_lpd)) { mm_lyrprov_free(g_lpd); g_lpd = NULL; g_msg = NULL; }
    mm_dlg_free(g_msg); g_msg = NULL;
    if (g_ext) {
        if (g_te && g_ext == mm_tagedit_dialog(g_te)) { mm_tagedit_free(g_te); g_te = NULL; }
        else if (g_pd && g_ext == mm_printdlg_dialog(g_pd)) { mm_printdlg_free(g_pd); g_pd = NULL; }
        else if (g_cdc && g_ext == mm_cdc_dialog(g_cdc)) { mm_ws_slot_fd(ws, MM_WS_SLOT_BURN, -1, NULL); mm_cdc_free(g_cdc); g_cdc = NULL; }
        else if (g_dd && g_ext == mm_devdlg_dialog(g_dd)) { mm_ws_slot_fd(ws, MM_WS_SLOT_PORTDEV, -1, NULL); mm_devdlg_free(g_dd); g_dd = NULL; }
        else if (g_adj && g_ext == mm_adjdlg_dialog(g_adj)) { mm_adjdlg_free(g_adj); g_adj = NULL; }
        else if (g_stg && g_ext == mm_stagdlg_dialog(g_stg)) { mm_ws_slot_fd(ws, MM_WS_SLOT_STAG, -1, NULL); mm_stagdlg_free(g_stg); g_stg = NULL; }
        else if (g_jd && g_ext == mm_jcdlg_dialog(g_jd)) { mm_jcdlg_free(g_jd); g_jd = NULL; back_to_cdc = !g_child; }
        else if (g_vdirs && g_ext == mm_visdirs_dialog(g_vdirs)) { mm_visdirs_free(g_vdirs); g_vdirs = NULL; }
        else if (g_vconf && g_ext == g_vconf) { mm_dlg_free(g_vconf); g_vconf = NULL; }
        else if (g_rmgr && g_ext == mm_radiomgr_dialog(g_rmgr)) { mm_radiomgr_free(g_rmgr); g_rmgr = NULL; }
        else if (g_rsearch && g_ext == g_rsearch) { mm_dlg_free(g_rsearch); g_rsearch = NULL; }
        g_ext = NULL;
    }
    if (g_child) {
        g_child = 0;
        g_modal = g_pmodal; g_msg = g_pmsg; g_ext = g_pext;
        g_pmodal = NULL; g_pmsg = NULL; g_pext = NULL;
        mm_ws_redraw(ws);
    }
    if (back_to_cdc && g_cdc) {
        g_ext = mm_cdc_dialog(g_cdc);
        int w, h;
        mm_dlg_size(g_ext, &w, &h);
        mm_ws_win_open(ws, modal_win(), w, h, mm_dlg_title(g_ext));
        mm_ws_redraw(ws);
    }
}
static void modal_close_all(mm_ws *ws) { modal_close(ws); modal_close(ws); }
static void modal_result(mm_ws *ws, int res);
static void modal_done(mm_ws *ws, int id, int ok);
static int lib_find(mm_ws *ws, int id);
static int g_yesno_id;
static void mpop_paint(void *u, int level, mm_canvas *c) { (void)u; (void)level; if (modal_dlg()) mm_dlg_popup_render(modal_dlg(), c); }
static void mpop_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y)
{
    (void)u; (void)level;
    if (modal_dlg()) modal_result(ws, k == MM_PTR_WHEEL ? mm_dlg_popup_wheel(modal_dlg(), mm_ws_wheel(ws))
                                                        : mm_dlg_popup_pointer(modal_dlg(), (int)k, x, y));
}
static void mpop_dismissed(void *u, mm_ws *ws) { (void)u; if (modal_dlg()) mm_dlg_popup_dismissed(modal_dlg()); mm_ws_redraw(ws); }
static void child_msg(mm_ws *ws, const char *title, const char *text);
static void child_show(mm_ws *ws, mm_modal *m, mm_dlg *msg);
static mm_modal *child_modal(mm_ws *ws, int id);
static void conv_watch(mm_ws *ws);
static void conv_event(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_modal || (mm_modal_id(g_modal) != 128 && mm_modal_id(g_modal) != 137)) { mm_ws_slot_fd(ws, MM_WS_SLOT_CONV, -1, NULL); return; }
    char msg[1400] = "";
    int r = mm_modal_conv_events(g_modal, msg, sizeof msg);
    if (r & 2) conv_watch(ws);
    if (r & 4) child_msg(ws, "MusicFire Matchbox", msg);
    if (r) mm_ws_redraw(ws);
}
static void conv_watch(mm_ws *ws)
{
    int fd = g_modal && (mm_modal_id(g_modal) == 128 || mm_modal_id(g_modal) == 137) ? mm_modal_conv_fd(g_modal) : -1;
    mm_ws_slot_fd(ws, MM_WS_SLOT_CONV, fd, fd >= 0 ? conv_event : NULL);
}
static void apply(mm_mainwnd *m, mm_ws *ws, mm_req r, uint32_t serial);
static void add_path(void *u, const char *path, const char *title, int secs);
struct addctx { mm_mainwnd *m; int first, lib, pl; };
static int open_play(mm_ws *ws)
{
    mm_open_item *it; int clear; const char *msg;
    int n = mm_modal_open_result(g_modal, &it, &clear, &msg);
    if (!n) { child_msg(ws, "MusicFire Matchbox", msg ? msg : "Make a selection before clicking Play."); return 0; }
    if (clear) apply(g_mw, ws, mm_mainwnd_pl_command(g_mw, 32904), 0);
    struct addctx a = { g_mw, -1, 0, 1 };
    for (int i = 0; i < n; i++) {
        if (it[i].playlist) mm_plfile_read(it[i].path, add_path, &a);
        else if (it[i].title) {
            int k = mm_mainwnd_add_track(g_mw, it[i].path, it[i].title, it[i].artist ? it[i].artist : "", it[i].ms, 0);
            if (a.first < 0) a.first = k;
        } else add_path(&a, it[i].path, NULL, -1);
    }
    modal_close(ws);
    if (a.first >= 0) { arm_first_play(); do_audio(g_mw, ws, MM_AUD_PLAY, a.first); }
    mm_ws_redraw(ws);
    return 1;
}
static char g_pl_path[1400], g_pl_name[512];
static void pl_write(mm_ws *ws)
{
    int n;
    const mm_track *t = mm_mainwnd_files(g_mw, &n);
    mm_plentry *e = calloc((size_t)n + 1, sizeof *e);
    for (int i = 0; i < n; i++) {
        e[i].path = t[i].path; e[i].title = t[i].title; e[i].artist = t[i].artist;
        e[i].secs = t[i].ms > 0 ? (t[i].ms + 500) / 1000 : -1;
    }
    int r = mm_plfile_write(g_pl_path, e, n);
    free(e);
    if (r) {
        char m[1700];
        snprintf(m, sizeof m, "The playlist could not be saved:\n%s\n%s", g_pl_path, strerror(errno));
        child_msg(ws, "MusicFire Matchbox", m);
        return;
    }
    modal_close_all(ws);
    mm_ws_redraw(ws);
}
static void pl_save(mm_ws *ws)
{
    int r = mm_modal_pl_path(g_modal, g_pl_path, sizeof g_pl_path, g_pl_name, sizeof g_pl_name);
    if (r == 0) { mm_dlg_set_focus(mm_modal_dialog(g_modal), 0, 1089); mm_ws_redraw(ws); return; }
    if (r < 0) { child_msg(ws, "MusicFire Matchbox", "This playlist name reserved for system use.\nPlease choose another name."); return; }
    if (access(g_pl_path, F_OK) == 0) {
        char q[700];
        snprintf(q, sizeof q, "The playlist %s exists, do you want to replace it?", g_pl_name);
        child_show(ws, NULL, mm_dlg_msgbox2("Playlist Exists", q, "&Yes", "&No"));
        g_yesno_id = -4;
        return;
    }
    pl_write(ws);
}
static void pl_delete_now(mm_ws *ws)
{
    if (!g_modal || mm_modal_id(g_modal) != 122) return;
    mm_modal_pl_delete(g_modal);
    mm_ws_redraw(ws);
}
static void pl_delete_ask(mm_ws *ws)
{
    if (!mm_modal_pl_selected(g_modal)) { child_msg(ws, "MFMB Help", "Select one or more playlists to delete first."); return; }
    if (mm_modal_bypassed(0x3ed)) { pl_delete_now(ws); return; }
    mm_modal_bypass_start(0x3ed);
    mm_modal *b = child_modal(ws, 146);
    if (b) mm_dlg_set_text(mm_modal_dialog(b), 0, 1232, "All selected playlists will now be deleted.");
    else pl_delete_now(ws);
}
static int lib_modal_result(mm_ws *ws, int res);
static void modal_result(mm_ws *ws, int res)
{
    mm_dlg *d = modal_dlg();
    if (!d) return;
    if (g_modal && !g_child && mm_modal_id(g_modal) == MM_MODAL_MMDB_PROGRESS) return;
    if (res & MM_DLGR_POPUP_CLOSE) mm_ws_popup_close(ws, 0);
    if ((res & MM_DLGR_COMMAND) && g_modal) {
        int pg, id; mm_dlg_last_command(d, &pg, &id);
        int r = mm_modal_command(g_modal, id);
        if (r == 2 && mm_modal_id(g_modal) == 181) { open_play(ws); return; }
        if (r == 3 && mm_modal_id(g_modal) == 181) { const char *n = mm_modal_open_notice(g_modal); if (n) child_msg(ws, "MusicFire Matchbox", n); return; }
        if (r == 3 && mm_modal_id(g_modal) == 122) { pl_delete_ask(ws); return; }
        if (r == 3 && mm_modal_id(g_modal) == 161) { if (g_mw) mm_mainwnd_restyle(g_mw); mm_ws_redraw(ws); return; }
        if (r == 3 && mm_modal_id(g_modal) == 182) { mm_portal_open_folder("Select Root Folder to search for music", NULL, scan_browsed, ws); return; }
        if (r == 3 && mm_modal_id(g_modal) == 137) {
            child_show(ws, NULL, mm_dlg_msgbox2("Export Playlist Tracks", "Delete the selected files from the folder?", "&Yes", "&No"));
            g_yesno_id = -5;
            return;
        }
        if (r == 5 && mm_modal_id(g_modal) == 137) {
            const char *e = mm_modal_x_start(g_modal);
            if (e) child_msg(ws, "MusicFire Matchbox", e);
            else conv_watch(ws);
            mm_ws_redraw(ws);
            return;
        }
        if (r == 4 && mm_modal_id(g_modal) == 129) { change_skin_apply(ws); mm_ws_redraw(ws); return; }
        if (r == 5 && mm_modal_id(g_modal) == 297) { dsp_scan(ws); mm_modal_dsp_scanned(g_modal); mm_ws_redraw(ws); return; }
    }
    if ((res & MM_DLGR_OK) && g_modal && mm_modal_id(g_modal) == 181) { open_play(ws); return; }
    if ((res & MM_DLGR_OK) && g_modal && mm_modal_id(g_modal) == 122) { pl_save(ws); return; }
    if ((res & MM_DLGR_OK) && g_modal && mm_modal_id(g_modal) == 129) { if (change_skin_apply(ws)) { modal_close(ws); mm_ws_redraw(ws); } return; }
    if ((res & (MM_DLGR_OK | MM_DLGR_CANCEL)) && g_child && g_pmodal && mm_modal_id(g_pmodal) == 137 && g_msg && g_yesno_id == -5) {
        int yes = !!(res & MM_DLGR_OK);
        g_yesno_id = 0;
        modal_close(ws);
        if (yes && g_modal) mm_modal_x_delete(g_modal);
        mm_ws_redraw(ws);
        return;
    }
    if ((res & (MM_DLGR_OK | MM_DLGR_CANCEL)) && g_child && g_pmodal && mm_modal_id(g_pmodal) == 122) {
        if (g_modal && mm_modal_id(g_modal) == 146) {
            if (res & MM_DLGR_OK) mm_modal_ok(g_modal);
            modal_close(ws);
            pl_delete_now(ws);
            return;
        }
        if (g_msg && g_yesno_id == -4) {
            int yes = !!(res & MM_DLGR_OK);
            g_yesno_id = 0;
            modal_close(ws);
            if (yes) pl_write(ws);
            else {
                char t[700];
                snprintf(t, sizeof t, "Please choose a different playlist name, \"%s\" is already taken.", g_pl_name);
                mm_dlg_set_text(mm_modal_dialog(g_modal), 0, 1088, t);
                mm_ws_redraw(ws);
            }
            return;
        }
    }
    if ((res & MM_DLGR_CHANGED) && g_modal && !(res & MM_DLGR_COMMAND)) { int pg, id; mm_dlg_last_command(d, &pg, &id); mm_modal_command(g_modal, id); }
    if (g_modal && mm_modal_id(g_modal) == 128 && (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) conv_watch(ws);
    if (res & MM_DLGR_POPUP) {
        int x, y, aw, ah, w, h;
        mm_dlg_popup_geom(d, &x, &y, &aw, &ah, &w, &h);
        mm_ws_popup_callbacks pcb = { NULL, mpop_paint, mpop_pointer, mpop_dismissed };
        mm_ws_popup_close(ws, 0);
        mm_ws_popup_open(ws, modal_win(), x, y + ah, 1, 1, w, h, 0, pcb);
        mm_ws_popup_redraw(ws);
    }
    if (lib_modal_result(ws, res)) return;
    if (g_modal && mm_modal_id(g_modal) == 176 && ((res & MM_DLGR_OK) || (res & MM_DLGR_COMMAND))) {
        int pg, id = 1;
        if (!(res & MM_DLGR_OK)) mm_dlg_last_command(d, &pg, &id);
        if (lib_find(ws, id)) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
        if (res & MM_DLGR_OK) return;
    }
    if (res & (MM_DLGR_OK | MM_DLGR_CANCEL)) {
        int ok = !!(res & MM_DLGR_OK);
        if (ok && g_modal) mm_modal_ok(g_modal);
        int id = g_modal ? mm_modal_id(g_modal) : g_yesno_id;
        g_yesno_id = 0;
        void *was = g_modal ? (void *)g_modal : (void *)g_msg;
        if (id) modal_done(ws, id, ok);
        if (was == (g_modal ? (void *)g_modal : (void *)g_msg)) modal_close(ws);
        return;
    }
    if (res) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
}
static void modal_show(mm_ws *ws)
{
    int w, h;
    mm_dlg_size(modal_dlg(), &w, &h);
    mm_ws_win_open(ws, modal_win(), w, h, mm_dlg_title(modal_dlg()));
    mm_ws_redraw(ws);
}
static void child_show(mm_ws *ws, mm_modal *m, mm_dlg *msg)
{
    if (ws) mm_ws_popup_close(ws, 0);
    if (g_child) modal_close(ws);
    if (g_modal || g_msg || g_ext) { g_pmodal = g_modal; g_pmsg = g_msg; g_pext = g_ext; g_child = 1; g_ext = NULL; }
    g_modal = m; g_msg = msg;
    modal_show(ws);
}
static mm_modal *child_modal(mm_ws *ws, int id)
{
    mm_modal *m = mm_modal_open(id);
    if (!m) { fprintf(stderr, "mfmb: dialog %d not available\n", id); return NULL; }
    child_show(ws, m, NULL);
    return m;
}
static void child_msg(mm_ws *ws, const char *title, const char *text) { child_show(ws, NULL, mm_dlg_msgbox(title, text)); }
static void open_modal(mm_ws *ws, int id)
{
    if (!ws) return;
    modal_close_all(ws);
    g_modal = mm_modal_open(id);
    if (!g_modal) { fprintf(stderr, "mfmb: dialog %d not available\n", id); return; }
    modal_show(ws);
}
static void msgbox(void *u, const char *title, const char *text)
{
    (void)u;
    if (!g_ws) { fprintf(stderr, "mfmb: %s: %s\n", title, text); return; }
    modal_close_all(g_ws);
    g_msg = mm_dlg_msgbox(title, text);
    modal_show(g_ws);
}
static mm_vis *g_vis;
static char g_vis_path[1300];
static mm_media_vis g_mvis;
static double g_vis_t;
static unsigned g_vis_gen;
static mm_visdlg *g_vdlg;
enum { VASK_NONE = 0, VASK_INFO, VASK_UNINST, VASK_DIRS_UNINST };
static int g_vask;
static char g_vdel[1300], g_vdel_desc[128];
static double vis_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + ts.tv_nsec / 1e9; }
static int g_vis_want;
static double g_vis_an_t;
static mm_rect g_vis_place;
static void vis_render_cb(mm_media_vis *v, mm_canvas *c, mm_rect r)
{
    (void)v;
    if (!g_vis) return;
    if (g_media_open && g_vis_place.w > 0) { mm_fill(c, r, 0xff000000u); return; }
    mm_vis_render(g_vis, c, r);
}
static void vis_paint(void *u, mm_canvas *c, mm_rect r) { (void)u; if (g_vis) mm_vis_render(g_vis, c, r); }
static int vis_where(mm_rect *r)
{
    if (g_media_open) { *r = mm_mediawnd_content(&g_mwv); return r->w > 0 && r->h > 0 ? MM_WS_MEDIA_WIN + 1 : 0; }
    if (g_mw && mm_mainwnd_art_rect(g_mw, r)) return MM_WIN_MAIN + 1;
    return 0;
}
static void vis_feed(double dt, int every)
{
    static int16_t pcm[2048 * 2];
    static uint8_t spec[2][576];
    int rate;
    double now = vis_now();
    if (g_audio) {
        unsigned gen = mm_audio_vis_gen(g_audio);
        if (gen != g_vis_gen) { g_vis_gen = gen; mm_vis_reset(g_vis); every = 1; }
    }
    if (every || now - g_vis_an_t >= 0.045) {
        if (g_audio) mm_audio_vis_pcm(g_audio, pcm, 2048, &rate);
        else memset(pcm, 0, sizeof pcm);
        mm_vis_analyse(pcm, spec);
        g_vis_an_t = now;
    }
    mm_vis_update(g_vis, spec, dt);
}
static int vis_present_floating(mm_ws *ws, mm_rect r);
static void vis_done(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_vis || !g_media_open || g_video) return;
    if (mm_visreg_fps() == MM_VIS_FPS_UNLIMITED || g_vis_want) {
        mm_rect r;
        if (vis_where(&r) - 1 == MM_WS_MEDIA_WIN) vis_present_floating(ws, r);
    }
}
static int vis_present_floating(mm_ws *ws, mm_rect r)
{
    int o = mm_ws_vis_open(ws, MM_WS_MEDIA_WIN, vis_done);
    if (o < 0) return 0;
    if (o == 1 || r.x != g_vis_place.x || r.y != g_vis_place.y || r.w != g_vis_place.w || r.h != g_vis_place.h) {
        mm_ws_vis_place(ws, r.x, r.y, r.w, r.h);
        g_vis_place = r;
    }
    if (!mm_ws_vis_ready(ws)) { g_vis_want = 1; return 1; }
    g_vis_want = 0;
    double now = vis_now(), dt = now - g_vis_t;
    g_vis_t = now;
    if (dt < 0 || dt > 0.25) dt = 0.25;
    mm_vis_set_size(g_vis, r.w, r.h);
    mm_vis_set_cap(g_vis, mm_visreg_cap());
    mm_vis_present_t f;
    mm_vis_get_frame(g_vis, &f);
    vis_feed(dt, f.kind == MM_VISF_DRAW);
    mm_vis_get_frame(g_vis, &f);
    uint32_t *px;
    if (f.kind == MM_VISF_SMOKE) {
        if (!(px = mm_ws_vis_buffer(ws, f.w, f.h))) return 1;
        mm_vis_sw_blend(f.prev, f.cur, px, (size_t)f.w * f.h, f.t);
    } else {
        if (!(px = mm_ws_vis_buffer(ws, r.w, r.h))) return 1;
        mm_canvas c = { 0 };
        c.px = px; c.w = r.w; c.h = r.h; c.stride = r.w;
        mm_vis_render(g_vis, &c, (mm_rect){ 0, 0, r.w, r.h });
    }
    mm_ws_vis_commit(ws);
    return 1;
}
static void vis_tick(void *u, mm_ws *ws)
{
    (void)u;
    mm_rect r;
    int win = vis_where(&r) - 1;
    if (!g_vis || win < 0 || g_video) return;
    if (win == MM_WS_MEDIA_WIN && vis_present_floating(ws, r)) return;
    if (!mm_ws_can_update(ws, win)) return;
    if (win != MM_WS_MEDIA_WIN) mm_vis_set_size(g_vis, 0, 0);
    double now = vis_now(), dt = now - g_vis_t;
    g_vis_t = now;
    if (dt < 0 || dt > 0.25) dt = 0.25;
    if (win == MM_WS_MEDIA_WIN) { mm_vis_set_size(g_vis, r.w, r.h); mm_vis_set_cap(g_vis, mm_visreg_cap()); }
    vis_feed(dt, 1);
    if (!mm_ws_update_rect(ws, win, r, vis_paint, NULL)) mm_ws_redraw_win(ws, win);
}
static void vis_timer(mm_ws *ws)
{
    int fps = mm_visreg_fps();
    long long us = fps == MM_VIS_FPS_UNLIMITED ? (g_media_open ? 250000 : 16667) : 1000000LL / fps;
    if (ws) mm_ws_slot_timer_us(ws, MM_WS_SLOT_VIS, g_vis ? us : 0, g_vis ? vis_tick : NULL);
}
static void vis_state_changed(mm_ws *ws)
{
    if (g_mw) g_mw->vis_running = g_vis != NULL;
    if (g_vdlg) { mm_visdlg_set_running(g_vdlg, g_vis != NULL); if (ws) mm_ws_redraw_win(ws, MM_WS_VIS_WIN); }
    if (ws) mm_ws_redraw(ws);
}
static void vis_stop(mm_ws *ws)
{
    if (!g_vis) return;
    if (ws) { mm_ws_slot_timer(ws, MM_WS_SLOT_VIS, 0, NULL); mm_ws_vis_close(ws); }
    g_vis_place = (mm_rect){ 0, 0, 0, 0 }; g_vis_want = 0;
    g_media.vis_wanted = 0;
    mm_media_set_vis(&g_media, NULL);
    mm_vis_free(g_vis); g_vis = NULL;
    g_vis_path[0] = 0;
    vis_state_changed(ws);
}
static void vis_start(mm_ws *ws)
{
    char path[1300]; int mod;
    mm_visplug pl[MM_VIS_MAXPLUG];
    int n = mm_visreg_scan(g_data, pl, MM_VIS_MAXPLUG), found = -1;
    if (!mm_settings_get_str("MainApp", "VisualizationDLL") && n > 0) mm_visreg_choose(pl[0].path, pl[0].desc, 0);
    mm_visreg_current(path, sizeof path, &mod);
    if (!path[0] || mod < 0) return;
    for (int i = 0; i < n; i++) if (!strcmp(pl[i].path, path)) found = i;
    if (found < 0) return;
    if (mod >= pl[found].nmod) mod = 0;
    if (g_vis) vis_stop(ws);
    g_vis = mm_vis_new(mod, g_skin);
    if (!g_vis) return;
    mm_vis_set_simrate(g_vis, mm_visreg_simrate());
    snprintf(g_vis_path, sizeof g_vis_path, "%s", path);
    g_mvis.name = mm_vis_module_name[mod];
    g_mvis.render = vis_render_cb;
    g_mvis.free = NULL;
    g_mvis.state = NULL;
    g_media.vis_wanted = 1;
    mm_media_set_vis(&g_media, &g_mvis);
    g_vis_t = vis_now();
    g_vis_gen = g_audio ? mm_audio_vis_gen(g_audio) : 0;
    vis_timer(ws);
    vis_state_changed(ws);
}
static void vis_step(mm_ws *ws, int dir)
{
    if (g_video) return;
    mm_visplug pl[MM_VIS_MAXPLUG];
    int n = mm_visreg_scan(g_data, pl, MM_VIS_MAXPLUG);
    int p = -1, m = 0;
    if (g_vis) for (int i = 0; i < n; i++) if (!strcmp(pl[i].path, g_vis_path)) { p = i; m = mm_vis_module(g_vis); }
    vis_stop(ws);
    if (dir > 0) {
        if (p < 0) { p = 0; m = 0; }
        else if (++m >= pl[p].nmod) { p++; m = 0; }
    } else {
        if (p < 0) { p = n - 1; m = p >= 0 ? pl[p].nmod - 1 : 0; }
        else if (--m < 0) { p--; m = p >= 0 ? pl[p].nmod - 1 : 0; }
    }
    if (p < 0 || p >= n) { mm_ws_redraw(ws); return; }
    mm_visreg_choose(pl[p].path, pl[p].desc, m);
    vis_start(ws);
    if (g_vdlg) mm_visdlg_refresh(g_vdlg, g_vis != NULL);
}
static void vis_toggle(mm_ws *ws) { if (g_video) return; if (g_vis) vis_stop(ws); else vis_start(ws); }
static void vis_skin_changed(mm_ws *ws) { if (g_vis) vis_start(ws); }
static int vis_any_modal(void) { return g_modal || g_msg || g_ext; }
static void vis_msg(mm_ws *ws, int ask, mm_dlg *d)
{
    if (vis_any_modal()) { child_show(ws, NULL, d); g_vask = ask; return; }
    g_msg = d; g_vask = ask;
    modal_show(ws);
}
static void vis_info(mm_ws *ws, const char *text) { vis_msg(ws, VASK_INFO, mm_dlg_msgbox("MusicFire Matchbox", text)); }
static void vis_confirm_uninstall(mm_ws *ws, const mm_visplug *p, int ask)
{
    char t[2000];
    const char *slash = strrchr(p->path, '/');
    snprintf(t, sizeof t, "Do you want to permanently delete the following visualization from your system?\n\n"
             "Name:\t%s\n\nLocation:\t%.*s\n\n"
             "Its modules will no longer be available. To get them back, MusicFire Matchbox may have to be "
             "rebuilt or reinstalled.", p->desc, slash ? (int)(slash - p->path) : (int)strlen(p->path), p->path);
    snprintf(g_vdel, sizeof g_vdel, "%s", p->path);
    snprintf(g_vdel_desc, sizeof g_vdel_desc, "%s", p->desc);
    vis_msg(ws, ask, mm_dlg_msgbox2("Confirm Removal", t, "&Yes", "&No"));
}
static void vis_uninstall(mm_ws *ws)
{
    if (g_vis && !strcmp(g_vis_path, g_vdel)) vis_stop(ws);
    if (unlink(g_vdel)) {
        char m[1700];
        snprintf(m, sizeof m, "%s could not be removed:\n%s\n%s", g_vdel_desc, g_vdel, strerror(errno));
        vis_info(ws, m);
        return;
    }
    char cur[1300]; int mod;
    mm_visreg_current(cur, sizeof cur, &mod);
    if (!strcmp(cur, g_vdel)) mm_visreg_choose("", "", 0);
    if (g_vdirs) { mm_visdirs_rescan(g_vdirs); mm_ws_redraw(ws); }
    if (g_vdlg) mm_visdlg_refresh(g_vdlg, g_vis != NULL);
}
static void vis_configure(mm_ws *ws)
{
    if (vis_any_modal()) return;
    g_vconf = mm_visconf_new(g_vis ? mm_vis_module_name[mm_vis_module(g_vis)] : NULL);
    if (!g_vconf) return;
    g_ext = g_vconf;
    modal_show(ws);
}
static void vispop_paint(void *u, int level, mm_canvas *c) { (void)u; (void)level; if (g_vdlg) mm_dlg_popup_render(mm_visdlg_dialog(g_vdlg), c); }
static void visdlg_result(mm_ws *ws, int res);
static void vispop_pointer(void *u, mm_ws *ws, int level, mm_ptr_kind k, int x, int y)
{
    (void)u; (void)level;
    if (!g_vdlg) return;
    mm_dlg *d = mm_visdlg_dialog(g_vdlg);
    visdlg_result(ws, k == MM_PTR_WHEEL ? mm_dlg_popup_wheel(d, mm_ws_wheel(ws)) : mm_dlg_popup_pointer(d, (int)k, x, y));
}
static void vispop_dismissed(void *u, mm_ws *ws) { (void)u; if (g_vdlg) mm_dlg_popup_dismissed(mm_visdlg_dialog(g_vdlg)); mm_ws_redraw(ws); }
static void visdlg_close(mm_ws *ws)
{
    if (!g_vdlg) return;
    modal_close_all(ws);
    mm_ws_popup_close(ws, 0);
    mm_ws_win_close(ws, MM_WS_VIS_WIN);
    mm_visdlg_free(g_vdlg); g_vdlg = NULL;
    mm_ws_redraw(ws);
}
static void visdlg_result(mm_ws *ws, int res)
{
    if (!g_vdlg) return;
    mm_dlg *d = mm_visdlg_dialog(g_vdlg);
    if (res & MM_DLGR_POPUP_CLOSE) mm_ws_popup_close(ws, 0);
    if (res & MM_DLGR_POPUP) {
        int x, y, aw, ah, w, h;
        mm_dlg_popup_geom(d, &x, &y, &aw, &ah, &w, &h);
        mm_ws_popup_callbacks pcb = { NULL, vispop_paint, vispop_pointer, vispop_dismissed };
        mm_ws_popup_close(ws, 0);
        mm_ws_popup_open(ws, MM_WS_VIS_WIN, x, y + ah, 1, 1, w, h, 0, pcb);
        mm_ws_popup_redraw(ws);
    }
    const mm_visplug *p = NULL;
    int a = mm_visdlg_result(g_vdlg, res & ~MM_DLGR_POPUP, g_vis != NULL, &p);
    switch (a) {
    case MM_VISDLG_CLOSE: visdlg_close(ws); return;
    case MM_VISDLG_START: if (!g_video) vis_start(ws); break;
    case MM_VISDLG_STOP: if (!g_video) vis_stop(ws); break;
    case MM_VISDLG_RESTART: vis_start(ws); break;
    case MM_VISDLG_GETNEW: vis_info(ws, "You have to do that manually."); break;
    case MM_VISDLG_DIRS:
        if (vis_any_modal()) break;
        g_vdirs = mm_visdirs_new(g_data);
        if (g_vdirs) { g_ext = mm_visdirs_dialog(g_vdirs); modal_show(ws); }
        break;
    case MM_VISDLG_UNINSTALL: if (p) vis_confirm_uninstall(ws, p, VASK_UNINST); break;
    case MM_VISDLG_CONFIGURE: vis_configure(ws); break;
    }
    if (res || a) { mm_ws_redraw_win(ws, MM_WS_VIS_WIN); mm_ws_popup_redraw(ws); }
}
static void visdlg_open(mm_ws *ws)
{
    if (!ws) return;
    if (g_vdlg) { mm_ws_redraw_win(ws, MM_WS_VIS_WIN); return; }
    g_vdlg = mm_visdlg_new(g_data);
    if (!g_vdlg) { fprintf(stderr, "mfmb: dialog 242 not available\n"); return; }
    mm_visdlg_refresh(g_vdlg, g_vis != NULL);
    int w, h;
    mm_dlg_size(mm_visdlg_dialog(g_vdlg), &w, &h);
    mm_ws_win_open(ws, MM_WS_VIS_WIN, w, h, mm_dlg_title(mm_visdlg_dialog(g_vdlg)));
    mm_ws_redraw_win(ws, MM_WS_VIS_WIN);
}
static int vis_modal_result(mm_ws *ws, int res)
{
    mm_dlg *d = modal_dlg();
    if (!d) return 0;
    int done = !!(res & (MM_DLGR_OK | MM_DLGR_CANCEL));
    if (g_msg && g_vask) {
        int pg, id; mm_dlg_last_command(d, &pg, &id);
        int yes = !!(res & MM_DLGR_OK), no = !!(res & MM_DLGR_CANCEL);
        if (!yes && !no) return 0;
        int ask = g_vask;
        g_vask = VASK_NONE;
        modal_close(ws);
        if (yes && (ask == VASK_UNINST || ask == VASK_DIRS_UNINST)) vis_uninstall(ws);
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_vconf && g_ext == g_vconf && !g_child) {
        if (!done) return 0;
        if (res & MM_DLGR_OK) {
            mm_visreg_set_fps(mm_visconf_fps(g_vconf));
            mm_visreg_set_simrate(mm_visconf_simrate(g_vconf));
            if (g_vis) mm_vis_set_simrate(g_vis, mm_visreg_simrate());
            vis_timer(ws);
        }
        modal_close(ws);
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_child && g_pext && g_vdirs && g_pext == mm_visdirs_dialog(g_vdirs) && g_modal && mm_modal_id(g_modal) == 244) {
        if (!done) return 0;
        char dir[1100] = "";
        if (res & MM_DLGR_OK) { mm_modal_ok(g_modal); snprintf(dir, sizeof dir, "%s", mm_modal_dir(g_modal)); }
        modal_close(ws);
        if (dir[0]) mm_visdirs_add(g_vdirs, dir);
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_vdirs && g_ext == mm_visdirs_dialog(g_vdirs) && !g_child) {
        const mm_visplug *p = NULL;
        int a = mm_visdirs_result(g_vdirs, res, &p);
        if (a == MM_VISDIRS_ADD) { child_modal(ws, 244); return 1; }
        if (a == MM_VISDIRS_UNINSTALL && p) { vis_confirm_uninstall(ws, p, VASK_DIRS_UNINST); return 1; }
        if (a == MM_VISDIRS_OK || a == MM_VISDIRS_CANCEL) {
            modal_close(ws);
            if (g_vdlg) { mm_visdlg_refresh(g_vdlg, g_vis != NULL); mm_ws_redraw_win(ws, MM_WS_VIS_WIN); }
            mm_ws_redraw(ws);
            return 1;
        }
        return 0;
    }
    return 0;
}
static int g_rec_open, g_rec_muted;
static double g_rec_vol;
static void cddb_config(void)
{
    if (!g_mon) return;
    mm_cddb_cfg c;
    mm_cddb_defaults(&c);
    const char *v = mm_opt_get(136, 9131);
    if (v && *v) snprintf(c.server, sizeof c.server, "%s", v);
    v = mm_opt_get(136, 9132);
    if (v && *v) snprintf(c.hello_user, sizeof c.hello_user, "%s", v);
    if (mm_opt_int(136, 1393) > 0) c.timeout_s = mm_opt_int(136, 1393);
    if (mm_opt_int(136, 1391)) {
        v = mm_opt_get(136, 1392);
        if (v) snprintf(c.proxy, sizeof c.proxy, "%s", v);
        c.proxy_port = mm_opt_int(136, 1368);
    }
    mm_cdmon_set_cddb(g_mon, mm_opt_int(136, 1188), &c);
}
static int g_cd_gen = -1;
static void cd_playlist(mm_ws *ws)
{
    if (!g_mw || !g_mon) return;
    const mm_cd_disc *d = mm_cdmon_disc(g_mon);
    int gen = mm_cdmon_generation(g_mon);
    static mm_track t[MM_CD_MAX_TRACKS];
    int n = 0;
    for (int i = 0; d && i < d->ntracks; i++) {
        if (!d->t[i].audio) continue;
        mm_track *x = &t[n++];
        memset(x, 0, sizeof *x);
        snprintf(x->path, sizeof x->path, "cdda://%.900s#%d", mm_cdmon_device(g_mon), d->t[i].num);
        snprintf(x->title, sizeof x->title, "%s", d->t[i].title);
        snprintf(x->artist, sizeof x->artist, "%s", d->t[i].artist[0] ? d->t[i].artist : d->artist);
        x->ms = d->t[i].sectors * 1000 / 75; x->kbps = 1411;
    }
    if (gen != g_cd_gen && g_mw->play_list == MM_PL_CD && g_mw->playing) {
        mm_audio_stop(g_audio); mm_mainwnd_track_stopped(g_mw);
        if (ws) mm_ws_set_aux_timer(ws, 0, NULL);
    }
    g_cd_gen = gen;
    mm_mainwnd_set_cd(g_mw, t, n, d ? "" : mm_cdmon_status(g_mon));
    if (g_lib) {
        static unsigned long last_sig = 1;
        unsigned long sig = 5381u + (unsigned long)gen;
        const char *strs[3];
        for (int i = -1; d && i < d->ntracks; i++) {
            strs[0] = i < 0 ? d->album : d->t[i].title; strs[1] = i < 0 ? d->artist : d->t[i].artist; strs[2] = i < 0 ? d->genre : "";
            for (int k = 0; k < 3; k++) for (const char *c = strs[k]; *c; c++) sig = sig * 33u + (unsigned char)*c;
        }
        if (!d) sig = 0;
        if (sig != last_sig) { last_sig = sig; mm_lib_set_cd(g_lib, mm_cdmon_device(g_mon), d); if (ws) mm_ws_redraw(ws); }
    }
}
static void rec_event(void *u, mm_ws *ws);
static void rec_fds(mm_ws *ws)
{
    int fd = g_rec ? mm_recorder_fd(g_rec) : -1;
    mm_ws_slot_fd(ws, MM_WS_SLOT_REC, fd, fd >= 0 ? rec_event : NULL);
}
static void rec_event(void *u, mm_ws *ws)
{
    (void)u;
    if (g_rec && mm_recorder_events(g_rec)) mm_ws_redraw(ws);
    rec_fds(ws);
}
static mm_device_list g_drives;
static void drives_refresh(void)
{
    if (!g_mw) return;
    mm_cd_drives(&g_drives);
    const char *cur = mm_options_cd_device();
    g_mw->ndrives = 0; g_mw->cur_drive = -1;
    for (int i = 0; i < g_drives.n && i < MM_MENU_DRIVE_MAX; i++) {
        const char *d = g_drives.dev[i].desc, *dash = strstr(d, " - ");
        snprintf(g_mw->drives[i], sizeof g_mw->drives[i], "%s: %s", g_drives.dev[i].name, dash ? dash + 3 : "CD drive");
        if (!strcmp(g_drives.dev[i].name, cur)) g_mw->cur_drive = i;
        g_mw->ndrives++;
    }
}
static void cd_tick(void *u, mm_ws *ws)
{
    (void)u;
    drives_refresh();
    if (!g_mon) return;
    mm_cdmon_set_device(g_mon, mm_options_cd_device());
    if (g_rec && mm_recorder_tick(g_rec)) { rec_fds(ws); mm_ws_redraw(ws); }
    if (mm_cdmon_poll(g_mon)) { if (g_rec) mm_recorder_sync(g_rec); cd_playlist(ws); mm_ws_redraw(ws); }
}
static void cd_scan(void *u, mm_ws *ws)
{
    (void)u;
    if (g_mon && mm_cdmon_collect(g_mon)) { if (g_rec) mm_recorder_sync(g_rec); cd_playlist(ws); mm_ws_redraw(ws); }
}
static void rec_track_done(void *u, const char *path, const mm_cd_disc *d, int t)
{
    (void)u;
    if (g_lib) {
        mm_fileinfo fi;
        if (mm_tags_read(path, &fi) == 0) { mm_lib_put(g_lib, path, &fi, NULL); lib_changed(g_ws); }
    }
    if (!g_mw || !mm_opt_int(148, 1560)) return;
    const char *artist = d->t[t].artist[0] ? d->t[t].artist : d->artist;
    mm_mainwnd_add_track(g_mw, path, d->t[t].title, artist, d->t[t].sectors * 1000 / 75, 0);
}
static void rec_session(void *u, int active)
{
    (void)u;
    if (!g_audio || !g_mw) return;
    if (active && mm_opt_int(148, 1291)) { g_rec_muted = 1; g_rec_vol = g_mw->volume; mm_audio_set_volume(g_audio, 0); }
    else if (!active && g_rec_muted) { g_rec_muted = 0; audio_volume(g_mw->volume); }
}
static void cd_monitor(mm_ws *ws, int on)
{
    if (on && !g_mon) {
        g_mon = mm_cdmon_new();
        cddb_config();
        mm_cdmon_set_device(g_mon, mm_options_cd_device());
    }
    if (!g_mon || !ws) return;
    mm_ws_slot_timer(ws, MM_WS_SLOT_CD, on ? 1000 : 0, on ? cd_tick : NULL);
    mm_ws_slot_fd(ws, MM_WS_SLOT_SCAN, mm_cdmon_fd(g_mon), on ? cd_scan : NULL);
}
static int g_rec_free;
static int g_rdarm, g_rdx, g_rdy;
static int g_rfocus;
static void rec_rack(mm_recwnd *v)
{
    if (!g_mw) return;
    mm_recwnd_set_rack(v, g_mw->player.w, g_mw->pl_docked ? g_mw->pl_w : g_mw->pl_fw);
}
static void rec_map(mm_ws *ws)
{
    if (!ws || !g_rec_open || !g_rec || !g_mw) return;
    if (g_mw->mode == MM_MODE_SMALL) { g_rec_small_hidden = 1; return; }
    mm_recwnd *v = mm_recorder_view(g_rec);
    rec_rack(v);
    if (!mm_ws_win_is_open(ws, MM_WS_RECORDER_WIN)) {
        int rc[4];
        mm_rect a, pd;
        if (mm_settings_load_rect("MMJB Recorder", rc) && v->w == rc[2] - rc[0] &&
            mm_ws_work_area(ws, rc[0], rc[1], &a) && !mm_rack_on_screen((mm_rect){ rc[0], rc[1], rc[2] - rc[0], rc[3] - rc[1] }, a)) {
            v->w = mm_theme_dim(g_theme, "MMJBPlayer", &pd) ? pd.w : 633;
            mm_recwnd_set_rack(v, v->rack_pw, v->rack_plw);
        }
    }
    if (g_rack) {
        if (!mm_ws_win_is_open(ws, MM_WS_RECORDER_WIN)) {
            mm_ws_set_owned(ws, MM_WS_RECORDER_WIN, 1);
            rk_before_open(ws, MM_WS_RECORDER_WIN, v->w, v->h);
            mm_ws_win_open(ws, MM_WS_RECORDER_WIN, v->w, v->h, "MFMB Recorder");
        }
        return;
    }
    if (g_rec_free) { mm_ws_win_open(ws, MM_WS_RECORDER_WIN, v->w, v->h, "MFMB Recorder"); return; }
    int lib = mm_ws_win_is_open(ws, MM_WIN_EXPANSION);
    int parent = lib ? MM_WIN_EXPANSION : MM_WIN_MAIN;
    mm_ws_child_open(ws, MM_WS_RECORDER_WIN, parent, v->w, v->h, 0, g_mw->win_h[parent]);
}
static void rec_place(mm_ws *ws) { if (!g_rec_free) rec_map(ws); }
static void rec_small(mm_ws *ws, int small)
{
    if (!ws) return;
    if (small) {
        if (g_rec_open && mm_ws_win_is_open(ws, MM_WS_RECORDER_WIN)) {
            mm_ws_win_close(ws, MM_WS_RECORDER_WIN);
            g_rec_small_hidden = 1;
            g_rec_free = 0;
            g_rfocus = 0; g_rdarm = 0;
        }
    } else if (g_rec_small_hidden) {
        g_rec_small_hidden = 0;
        if (g_rec_open) rec_map(ws);
    }
}
static void rec_show(mm_ws *ws, int show)
{
    if (show) {
        cd_monitor(ws, 1);
        if (!g_rec) {
            mm_recorder_cb cb = { NULL, rec_track_done, rec_session, msgbox };
            g_rec = mm_recorder_new(g_theme, g_mon, cb);
        }
        mm_recorder_sync(g_rec);
        mm_recwnd *v = mm_recorder_view(g_rec);
        v->hover[0] = v->press[0] = 0;
        g_rec_open = 1; g_rec_free = 0;
        rec_map(ws);
    } else {
        if (g_rec && mm_recorder_active(g_rec)) mm_recorder_action(g_rec, MM_RA_CANCEL, 0);
        if (ws) mm_ws_win_close(ws, MM_WS_RECORDER_WIN);
        g_rec_open = 0; g_rec_free = 0; g_rdarm = 0; g_rfocus = 0;
    }
    if (g_mw) g_mw->recorder_visible = g_rec_open;
    mm_settings_set_str("MainApp", "RecorderVisible", g_rec_open ? "1" : "0");
    if (ws) { rec_fds(ws); mm_ws_redraw(ws); }
}
static void yesno(mm_ws *ws, int what, const char *text);
static void rec_close(mm_ws *ws)
{
    if (g_rec && mm_recorder_active(g_rec))
        yesno(ws, -3, "Closing the recorder will cancel your recording session.\n\nDo you want to cancel your session?");
    else rec_show(ws, 0);
}
static void rk_rec_resize_snap(mm_ws *ws, mm_recwnd *v);
static void rec_apply(mm_ws *ws, mm_recreq q, uint32_t serial)
{
    if (q.act == MM_RA_CLOSE) { rec_close(ws); return; }
    if (q.act && g_rec) { if (mm_recorder_action(g_rec, q.act, q.arg)) q.redraw = 1; rec_fds(ws); }
    if (q.move && !rk_drag_begin(ws, MM_WS_RECORDER_WIN)) mm_ws_move(ws, MM_WS_RECORDER_WIN, serial);
    if (q.cursor >= 0) mm_ws_set_cursor(ws, (mm_cursor)q.cursor);
    if (q.resize && g_rec) {
        mm_recwnd *v = mm_recorder_view(g_rec);
        if (v->resizing) rk_rec_resize_snap(ws, v);
        mm_ws_resize(ws, MM_WS_RECORDER_WIN, v->w, v->h);
    }
    if (q.redraw || q.resize) mm_ws_redraw(ws);
}
static const int rk_order[] = { MM_WIN_MAIN, MM_WS_RECORDER_WIN, MM_WS_MEDIA_WIN, MM_WS_WELCOME_WIN, MM_WIN_EXPANSION, MM_WIN_PLAYLIST };
#define RK_N ((int)(sizeof rk_order / sizeof rk_order[0]))
static mm_rect g_rk[MM_WS_MAX_WIN];
static int g_rk_known[MM_WS_MAX_WIN];
static struct { int on, win, px, py; unsigned moving; mm_rect start[MM_WS_MAX_WIN]; } g_drag;
static struct { int on, win, px, py; unsigned edges; mm_rect start; } g_rsz;
static const char *rk_key(int win)
{
    switch (win) {
    case MM_WIN_MAIN: return "Player";
    case MM_WIN_PLAYLIST: return "PLWndRect";
    case MM_WIN_EXPANSION: return "Expansion Window";
    case MM_WS_RECORDER_WIN: return "MMJB Recorder";
    case MM_WS_MEDIA_WIN: return "Media Window";
    case MM_WS_WELCOME_WIN: return "Getting Started";
    }
    return NULL;
}
static int rk_is(int win) { for (int i = 0; i < RK_N; i++) if (rk_order[i] == win) return 1; return 0; }
static void rk_snapshot(mm_ws *ws, mm_rack_win *w)
{
    memset(w, 0, sizeof *w * MM_WS_MAX_WIN);
    for (int i = 0; i < RK_N; i++) {
        int k = rk_order[i];
        mm_rect r;
        if (mm_ws_win_is_open(ws, k) && mm_ws_win_rect(ws, k, &r)) { w[k].r = r; w[k].visible = 1; g_rk[k] = r; g_rk_known[k] = 1; }
    }
}
static unsigned rk_group(const mm_rack_win *w)
{
    unsigned g = mm_rack_group(w, MM_WS_MAX_WIN, MM_WIN_MAIN);
    if (g_mw && g_mw->pl_docked && w[MM_WIN_PLAYLIST].visible) g |= 1u << MM_WIN_PLAYLIST;
    return g;
}
static void rk_place(mm_ws *ws, int win, int x, int y)
{
    mm_ws_win_place(ws, win, x, y);
    g_rk[win].x = x; g_rk[win].y = y;
}
static mm_rect rk_player(mm_ws *ws) { mm_rect r = g_rk[MM_WIN_MAIN]; mm_ws_win_rect(ws, MM_WIN_MAIN, &r); return r; }
static int rk_dock_spot(mm_ws *ws, int win, int *x, int *y)
{
    if (!g_mw || g_mw->mode != MM_MODE_FULL) return 0;
    mm_rect p = rk_player(ws);
    if (win == MM_WIN_PLAYLIST && g_mw->pl_docked) { *x = p.x + g_mw->pl_dock_x; *y = p.y + g_mw->pl_dock_y; return 1; }
    if (win == MM_WIN_EXPANSION && g_mw->exp_docked) { *x = p.x; *y = p.y + p.h; return 1; }
    return 0;
}
static int rk_saved(int win, int w, int h, mm_ws *ws, mm_rect *r)
{
    int rc[4];
    const char *k = rk_key(win);
    if (!k || !mm_settings_load_rect(k, rc) || (rc[0] == 0 && rc[1] == 0)) return 0;
    *r = (mm_rect){ rc[0], rc[1], w, h };
    mm_rect a;
    return !mm_ws_work_area(ws, r->x, r->y, &a) || mm_rack_on_screen(*r, a);
}
static void rk_before_open(mm_ws *ws, int win, int w, int h)
{
    if (!g_rack || !rk_is(win)) return;
    int x, y;
    mm_rect r, a;
    if (rk_dock_spot(ws, win, &x, &y)) { rk_place(ws, win, x, y); return; }
    if (g_rk_known[win]) { rk_place(ws, win, g_rk[win].x, g_rk[win].y); return; }
    if (rk_saved(win, w, h, ws, &r)) { rk_place(ws, win, r.x, r.y); return; }
    mm_rect p = rk_player(ws);
    mm_ws_work_area(ws, p.x, p.y, &a);
    switch (win) {
    case MM_WIN_MAIN: {
        int tw = w, th = h;
        if (g_mw && g_mw->mode == MM_MODE_FULL) {
            if (g_mw->pl_docked && g_mw->pl_dock_x + g_mw->pl_w > tw) tw = g_mw->pl_dock_x + g_mw->pl_w;
            if (g_mw->exp_docked && g_mw->exp_visible) { th += g_mw->exp_h; if (g_mw->exp_w > tw) tw = g_mw->exp_w; }
        }
        x = a.x + (a.w - tw) / 2; y = a.y + (a.h - th) / 2;
        break;
    }
    case MM_WIN_PLAYLIST: x = p.x + p.w + 72; y = p.y; break;
    case MM_WIN_EXPANSION: x = p.x + 36; y = p.y + p.h + 36; break;
    case MM_WS_RECORDER_WIN: {
        mm_rect l;
        int lib = g_mw && g_mw->exp_docked && mm_ws_win_is_open(ws, MM_WIN_EXPANSION) && mm_ws_win_rect(ws, MM_WIN_EXPANSION, &l);
        x = p.x; y = lib ? l.y + l.h : p.y + p.h;
        break;
    }
    default: return;
    }
    r = (mm_rect){ x, y, w, h };
    if (win == MM_WIN_PLAYLIST && !mm_rack_on_screen(r, a)) { x = a.x + 200; y = a.y + 200; }
    else if (win != MM_WIN_MAIN && !mm_rack_on_screen(r, a)) {
        if (y + h > a.y + a.h) y = a.y + a.h - h;
        if (x + w > a.x + a.w) x = a.x + a.w - w;
        if (x < a.x) x = a.x;
        if (y < a.y) y = a.y;
    }
    rk_place(ws, win, x, y);
}
static void rk_save(mm_ws *ws, int win)
{
    mm_rect r;
    const char *k = rk_key(win);
    if (!g_rack || !k || !mm_ws_win_is_open(ws, win) || !mm_ws_win_rect(ws, win, &r)) return;
    if ((win == MM_WIN_PLAYLIST && g_mw->pl_docked) || (win == MM_WIN_EXPANSION && g_mw->exp_docked)) return;
    int rc[4] = { r.x, r.y, r.x + r.w, r.y + r.h };
    mm_settings_set_rect(k, rc);
}
static void rk_save_all(mm_ws *ws) { for (int i = 0; i < RK_N; i++) rk_save(ws, rk_order[i]); }
static int rk_in_rack(int win)
{
    for (int i = 0; i < RK_N; i++) if (rk_order[i] == win) return 1;
    return 0;
}
static void rk_restack(mm_ws *ws, int top)
{
    int list[RK_N], n = 0;
    for (int i = RK_N - 1; i >= 0; i--)
        if (rk_order[i] != top && mm_ws_win_is_open(ws, rk_order[i])) list[n++] = rk_order[i];
    if (mm_ws_win_is_open(ws, top)) list[n++] = top;
    mm_ws_restack(ws, list, n);
}
static int g_rk_pl = -1, g_rk_exp = -1;
static int g_rk_dragdock;
static void rk_docking(mm_ws *ws)
{
    mm_rect p = rk_player(ws), r, a;
    if (g_rk_pl == 1 && !g_mw->pl_docked && mm_ws_win_is_open(ws, MM_WIN_PLAYLIST)) {
        int x = p.x + p.w + 72, y = p.y, w = g_mw->win_w[MM_WIN_PLAYLIST], h = g_mw->win_h[MM_WIN_PLAYLIST];
        if (rk_saved(MM_WIN_PLAYLIST, w, h, ws, &r)) { x = r.x; y = r.y; }
        else if (mm_ws_work_area(ws, x, y, &a) && !mm_rack_on_screen((mm_rect){ x, y, w, h }, a)) { x = a.x + 200; y = a.y + 200; }
        rk_place(ws, MM_WIN_PLAYLIST, x, y);
    }
    if (g_rk_exp >= 0 && g_rk_exp != g_mw->exp_docked && !g_rk_dragdock && mm_ws_win_is_open(ws, MM_WIN_EXPANSION) && mm_ws_win_rect(ws, MM_WIN_EXPANSION, &r)) {
        if (!g_mw->exp_docked) {
            mm_rect n = { r.x + 36, r.y + 36, r.w, r.h };
            if (!mm_ws_work_area(ws, n.x, n.y, &a) || mm_rack_on_screen(n, a)) rk_place(ws, MM_WIN_EXPANSION, n.x, n.y);
        } else {
            mm_rack_win w[MM_WS_MAX_WIN];
            memset(w, 0, sizeof w);
            for (int i = 0; i < RK_N; i++) { int k = rk_order[i]; if (k != MM_WIN_EXPANSION && mm_ws_win_is_open(ws, k)) { mm_ws_win_rect(ws, k, &w[k].r); w[k].visible = 1; } }
            unsigned b = mm_rack_beyond(w, MM_WS_MAX_WIN, MM_WIN_MAIN, 2);
            for (int k = 0; k < MM_WS_MAX_WIN; k++) if (b >> k & 1) rk_place(ws, k, w[k].r.x, w[k].r.y + r.h);
        }
    }
    g_rk_pl = g_mw->pl_docked; g_rk_exp = g_mw->exp_docked; g_rk_dragdock = 0;
}
static void rk_after_sync(mm_ws *ws)
{
    if (!g_rack || g_drag.on) return;
    if (g_mw && g_mw->mode == MM_MODE_FULL) rk_docking(ws);
    mm_rack_win old[MM_WS_MAX_WIN];
    memset(old, 0, sizeof old);
    for (int i = 0; i < RK_N; i++) { int k = rk_order[i]; old[k].r = g_rk[k]; old[k].visible = g_rk_known[k] && mm_ws_win_is_open(ws, k); }
    for (int i = 0; i < RK_N; i++) {
        int k = rk_order[i];
        mm_rect r;
        if (!old[k].visible || !mm_ws_win_rect(ws, k, &r)) continue;
        int dw = r.w - old[k].r.w, dh = r.h - old[k].r.h;
        unsigned b = (dh ? mm_rack_beyond(old, MM_WS_MAX_WIN, k, 2) : 0), c = (dw ? mm_rack_beyond(old, MM_WS_MAX_WIN, k, 8) : 0);
        for (int j = 0; j < MM_WS_MAX_WIN; j++) {
            int mx = (c >> j & 1) ? dw : 0, my = (b >> j & 1) ? dh : 0;
            if (mx || my) { rk_place(ws, j, g_rk[j].x + mx, g_rk[j].y + my); old[j].r.x += mx; old[j].r.y += my; }
        }
        g_rk[k].w = r.w; g_rk[k].h = r.h;
    }
    int x, y;
    for (int k = MM_WIN_PLAYLIST; k <= MM_WIN_EXPANSION; k++)
        if (mm_ws_win_is_open(ws, k) && rk_dock_spot(ws, k, &x, &y)) rk_place(ws, k, x, y);
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
}
static int rk_drag_begin(mm_ws *ws, int win)
{
    if (!g_rack || !rk_is(win) || !mm_ws_win_is_open(ws, win)) return 0;
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
    g_drag.moving = win == MM_WIN_MAIN || (win == MM_WIN_PLAYLIST && g_mw->pl_docked) ? rk_group(w) | 1u << MM_WIN_MAIN : 1u << win;
    g_drag.moving |= 1u << win;
    mm_ws_pointer_root(ws, &g_drag.px, &g_drag.py);
    for (int i = 0; i < MM_WS_MAX_WIN; i++) g_drag.start[i] = w[i].r;
    g_drag.on = 1; g_drag.win = win;
    rk_restack(ws, win);
    return 1;
}
static void rk_drag_motion(mm_ws *ws)
{
    int x, y;
    mm_ws_pointer_root(ws, &x, &y);
    int dx = x - g_drag.px, dy = y - g_drag.py;
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
    if (g_drag.moving == 1u << g_drag.win) {
        int k = g_drag.win;
        mm_rect r = g_drag.start[k];
        r.x += dx; r.y += dy;
        unsigned g = rk_group(w), t = g & ~(1u << k);
        if (g_mw->pl_docked) t &= ~(1u << MM_WIN_PLAYLIST);
        mm_rack_snap_move(&r, k, w, MM_WS_MAX_WIN, rk_order, RK_N, t, g >> k & 1);
        rk_place(ws, k, r.x, r.y);
        return;
    }
    unsigned others = 0;
    for (int i = 0; i < MM_WS_MAX_WIN; i++) if (w[i].visible && !(g_drag.moving >> i & 1)) others |= 1u << i;
    for (int i = 0; i < RK_N && others; i++) {
        int k = rk_order[i];
        if (!(g_drag.moving >> k & 1)) continue;
        mm_rect r = g_drag.start[k], s;
        r.x += dx; r.y += dy; s = r;
        mm_rack_snap_move(&s, k, w, MM_WS_MAX_WIN, rk_order, RK_N, others, 1);
        if (s.x != r.x || s.y != r.y) { dx += s.x - r.x; dy += s.y - r.y; break; }
    }
    for (int k = 0; k < MM_WS_MAX_WIN; k++)
        if (g_drag.moving >> k & 1) rk_place(ws, k, g_drag.start[k].x + dx, g_drag.start[k].y + dy);
}
static void rk_drag_end(mm_ws *ws)
{
    g_drag.on = 0;
    if (g_drag.win == MM_WIN_EXPANSION && g_mw && g_mw->mode == MM_MODE_FULL) {
        mm_rect l, p = rk_player(ws);
        if (mm_ws_win_rect(ws, MM_WIN_EXPANSION, &l)) {
            int docked = mm_rack_docked_under(l, p);
            if (docked != g_mw->exp_docked) {
                g_rk_dragdock = 1;
                mm_mainwnd_set_exp_docked(g_mw, docked);
                sync_windows(g_mw, ws, 1);
                mm_ws_redraw(ws);
            }
        }
    }
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
    rk_save_all(ws);
}
static void on_moved(void *u, mm_ws *ws, int win, int x, int y)
{
    (void)u;
    if (!g_rack || !rk_is(win)) return;
    if (win == MM_WIN_MAIN && !g_drag.on && g_rk_known[win]) {
        mm_rack_win w[MM_WS_MAX_WIN];
        memset(w, 0, sizeof w);
        for (int i = 0; i < RK_N; i++) { int k = rk_order[i]; w[k].r = g_rk[k]; w[k].visible = g_rk_known[k] && mm_ws_win_is_open(ws, k); }
        unsigned g = rk_group(w);
        int dx = x - g_rk[win].x, dy = y - g_rk[win].y;
        for (int k = 1; k < MM_WS_MAX_WIN; k++)
            if ((g >> k & 1) && (dx || dy)) rk_place(ws, k, g_rk[k].x + dx, g_rk[k].y + dy);
    }
    g_rk[win].x = x; g_rk[win].y = y; g_rk_known[win] = 1;
}
static void rk_resize_snap(mm_ws *ws, mm_mainwnd *m)
{
    int win = m->rs_win;
    if (!g_rack || (win != MM_WIN_PLAYLIST && win != MM_WIN_EXPANSION)) return;
    unsigned edges = m->resizing == 2 ? 8 : m->rs_kind == MM_EL_GRIP_V ? 2 : m->rs_kind == MM_EL_GRIP_H ? 8 : 2 | 8;
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
    mm_rect r = { w[win].r.x, w[win].r.y, m->win_w[win], m->win_h[win] };
    unsigned g = rk_group(w);
    if (mm_rack_snap_size(&r, edges, win, w, MM_WS_MAX_WIN, g & ~(1u << win)))
        mm_mainwnd_set_part_size(m, win, r.w, r.h);
}
static void rk_rec_resize_snap(mm_ws *ws, mm_recwnd *v)
{
    if (!g_rack) return;
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
    if (!w[MM_WS_RECORDER_WIN].visible) return;
    mm_rect r = { w[MM_WS_RECORDER_WIN].r.x, w[MM_WS_RECORDER_WIN].r.y, v->w, v->h };
    unsigned g = rk_group(w);
    rec_rack(v);
    if (mm_rack_snap_size(&r, 8, MM_WS_RECORDER_WIN, w, MM_WS_MAX_WIN, g & ~(1u << MM_WS_RECORDER_WIN)))
        v->w = r.w < v->min_w ? v->min_w : r.w;
}
static void rk_resize_begin(mm_ws *ws, int win, unsigned edges)
{
    mm_rect r;
    if (!mm_ws_win_rect(ws, win, &r)) return;
    g_rsz.on = 1; g_rsz.win = win; g_rsz.edges = edges; g_rsz.start = r;
    mm_ws_pointer_root(ws, &g_rsz.px, &g_rsz.py);
    rk_restack(ws, win);
}
static void on_configure(void *u, mm_ws *ws, int win, int w, int h, int activated);
static void rk_resize_motion(mm_ws *ws)
{
    int x, y;
    mm_ws_pointer_root(ws, &x, &y);
    int dx = x - g_rsz.px, dy = y - g_rsz.py, mw = 1, mh = 1;
    if (g_rsz.win == MM_WS_MEDIA_WIN) mm_mediawnd_min_size(g_theme, &mw, &mh);
    else { const mm_ini *ini = mm_theme_ini(g_theme); mw = mh = mm_ini_int(ini, "MMJBWelcome", "MinX", 100); }
    int l = g_rsz.start.x, t = g_rsz.start.y, rr = l + g_rsz.start.w, b = t + g_rsz.start.h;
    if (g_rsz.edges & 4) l += dx;
    if (g_rsz.edges & 8) rr += dx;
    if (g_rsz.edges & 1) t += dy;
    if (g_rsz.edges & 2) b += dy;
    mm_rect r = { l, t, rr - l, b - t };
    mm_rack_win w[MM_WS_MAX_WIN];
    rk_snapshot(ws, w);
    unsigned g = rk_group(w);
    mm_rack_snap_size(&r, g_rsz.edges, g_rsz.win, w, MM_WS_MAX_WIN, g & ~(1u << g_rsz.win));
    if (r.w < mw) { if (g_rsz.edges & 4) r.x = r.x + r.w - mw; r.w = mw; }
    if (r.h < mh) { if (g_rsz.edges & 1) r.y = r.y + r.h - mh; r.h = mh; }
    on_configure(g_mw, ws, g_rsz.win, r.w, r.h, 1);
    rk_place(ws, g_rsz.win, r.x, r.y);
}
static void rk_auto_arrange(mm_ws *ws)
{
    if (!g_mw || g_mw->mode != MM_MODE_FULL) return;
    mm_rect p = rk_player(ws);
    int w = g_mw->exp_visible && g_mw->exp_w > 0 ? g_mw->exp_w : p.w;
    int y = p.y + p.h + (g_mw->exp_visible ? g_mw->exp_h : 0);
    static const int col[] = { MM_WS_RECORDER_WIN, MM_WS_MEDIA_WIN, MM_WS_WELCOME_WIN };
    for (int i = 0; i < 3; i++) {
        int k = col[i];
        mm_rect r;
        if (!mm_ws_win_is_open(ws, k) || !mm_ws_win_rect(ws, k, &r)) continue;
        rk_place(ws, k, p.x, y);
        if (k != MM_WS_RECORDER_WIN && r.w != w) on_configure(g_mw, ws, k, w, r.h, 1);
        mm_ws_win_rect(ws, k, &r);
        y += r.h;
    }
    rk_save_all(ws);
}
static void libui_apply(void)
{
    int view, cols[MM_LG_MAXCOLS];
    int n = mm_libui_get(&view, cols, MM_LG_MAXCOLS - 1);
    if (g_mw) g_mw->db_view = view;
    g_lg.ncols = n;
    memcpy(g_lg.cols, cols, (size_t)n * sizeof *cols);
    g_lg.built_gen = -1;
}
static void lib_changed(mm_ws *ws)
{
    if (g_lib) mm_lib_save(g_lib);
    if (ws) mm_ws_redraw(ws);
}
static int ext_is(const char *p, const char *e)
{
    size_t a = strlen(p), b = strlen(e);
    return a >= b && !strcasecmp(p + a - b, e);
}
static void lib_open_ddf_result(mm_ws *ws, const char *path, int r)
{
    char t[1400];
    if (r == MM_DDF_EPRE4X)
        snprintf(t, sizeof t, "%.1100s is a music library from a MusicMatch Jukebox version before 4.0. It cannot be opened.", path);
    else if (r == MM_DDF_EV1)
        snprintf(t, sizeof t, "%.1100s is a music library from an earlier version of MusicMatch Jukebox. It could not be converted: a song file it lists could not be read.", path);
    else if (r != MM_DDF_OK)
        snprintf(t, sizeof t, "The music library %.1100s could not be read.", path);
    else { lib_changed(ws); return; }
    msgbox(NULL, "MusicFire Matchbox", t);
}
static struct { mm_ddf_v1 *c; mm_library *x; char path[1100]; } g_v1;
static void v1_finish(mm_ws *ws, int st)
{
    mm_ws_slot_timer(ws, MM_WS_SLOT_DDF, 0, NULL);
    if (g_modal && mm_modal_id(g_modal) == MM_MODAL_MMDB_PROGRESS) modal_close(ws);
    int rr = mm_ddf_v1_end(g_v1.c, st == 0);
    mm_lib_free(g_v1.x);
    g_v1.c = NULL; g_v1.x = NULL;
    if (st < 0) { lib_open_ddf_result(ws, g_v1.path, st); return; }
    if (rr) { lib_open_ddf_result(ws, g_v1.path, rr); return; }
    lib_open_ddf_result(ws, g_v1.path, mm_lib_use_ddf(g_lib, g_v1.path));
}
static void v1_tick(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_v1.c) return;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int st;
    for (;;) {
        if (g_modal && mm_modal_id(g_modal) == MM_MODAL_MMDB_PROGRESS) mm_modal_mmdb_progress(g_modal, mm_ddf_v1_percent(g_v1.c));
        st = mm_ddf_v1_step(g_v1.c);
        if (st != 1) break;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        if ((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000 > 40) break;
    }
    if (st != 1) { v1_finish(ws, st); return; }
    mm_ws_redraw(ws);
}
static void lib_open_ddf(mm_ws *ws, const char *path)
{
    if (!g_lib || g_v1.c) return;
    mm_lib_save(g_lib);
    if (mm_ddf_v1_check(path)) {
        snprintf(g_v1.path, sizeof g_v1.path, "%s", path);
        g_v1.x = calloc(1, sizeof *g_v1.x);
        g_v1.c = g_v1.x ? mm_ddf_v1_begin(path, g_v1.x) : NULL;
        if (!g_v1.c) { mm_lib_free(g_v1.x); g_v1.x = NULL; lib_open_ddf_result(ws, path, MM_DDF_EOPEN); return; }
        if (mm_ddf_v1_count(g_v1.c) > 100 && ws) {
            open_modal(ws, MM_MODAL_MMDB_PROGRESS);
            mm_ws_slot_timer(ws, MM_WS_SLOT_DDF, 1, v1_tick);
            return;
        }
        int st;
        while ((st = mm_ddf_v1_step(g_v1.c)) == 1) {}
        v1_finish(ws, st);
        return;
    }
    lib_open_ddf_result(ws, path, mm_lib_use_ddf(g_lib, path));
}
static void lib_open_picked(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "Open Music Library", err); return; }
    if (ext_is(path, ".ddf")) lib_open_ddf(ws, path);
    else if (ext_is(path, ".mmd"))
        msgbox(NULL, "MusicFire Matchbox", "Opening music libraries of MusicMatch Jukebox 3.x is not supported yet.");
    else if (ext_is(path, ".dat")) {
        char dir[1100];
        mm_playlists_dir(dir, sizeof dir);
        mm_mkdirs(dir);
        if (mm_dat_convert(path, dir)) {}
    }
}
static void lib_new_picked(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "New Music Library", err); return; }
    char p[1100];
    snprintf(p, sizeof p, "%s%s", path, ext_is(path, ".ddf") ? "" : ".DDF");
    if (g_lib) mm_lib_save(g_lib);
    unlink(p);
    if (mm_ddf_create(p)) { char t[1300]; snprintf(t, sizeof t, "Error trying to write to %.1100s.", p); msgbox(NULL, "MusicFire Matchbox", t); return; }
    lib_open_ddf(ws, p);
}
static void def_ext(char *out, size_t n, const char *path, const char *ext)
{
    const char *b = strrchr(path, '/');
    snprintf(out, n, "%s%s", path, strchr(b ? b : path, '.') ? "" : ext);
}
static void mmdb_exception(int line)
{
    char t[200];
    snprintf(t, sizeof t, "Exception in file S:\\mmjb\\src\\major_functionality\\database\\mmdbdll\\ImportExport.cpp line %d (3004).", line);
    msgbox(NULL, "MusicFire Matchbox", t);
}
static void lib_saveas_picked(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "Save Music Library", err); return; }
    if (!g_lib) return;
    char p[1100];
    def_ext(p, sizeof p, path, ".DDF");
    mm_lib_save(g_lib);
    if (!g_lib->ddf) {
        memset(g_lib->ddf_hdr, 0, sizeof g_lib->ddf_hdr);
        memcpy(g_lib->ddf_hdr, "6.00.4044", 9);
        g_lib->ddf_hdr[0xc] = 2;
    }
    if (mm_ddf_save(p, g_lib)) { char t[1300]; snprintf(t, sizeof t, "Error trying to write to %.1100s.", p); msgbox(NULL, "MusicFire Matchbox", t); return; }
    lib_open_ddf_result(ws, p, mm_lib_use_ddf(g_lib, p));
}
static void lib_export_picked(void *u, const char *path, const char *err)
{
    (void)u;
    if (!path) { if (err) msgbox(NULL, "Export Music Library", err); return; }
    char p[1100];
    def_ext(p, sizeof p, path, ".txt");
    if (g_lib && mm_ddf_export(p, g_lib)) mmdb_exception(417);
}
static void lib_import_picked(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "Import Music Library", err); return; }
    if (!g_lib) return;
    int r = mm_ddf_import(path, g_lib);
    if (r == MM_DDF_EOPEN) { mmdb_exception(793); return; }
    if (r == MM_DDF_EFORMAT) msgbox(NULL, "MusicFire Matchbox", "Invalid file content.");
    mm_lib_save(g_lib);
    lib_changed(ws);
}
static void scan_browsed(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "Select Root Folder to search for music", err); return; }
    if (g_modal && mm_modal_id(g_modal) == 182) { mm_modal_scan_folder(g_modal, path); mm_ws_redraw(ws); }
}
static int g_upd_rev;
static mm_update_place g_upd;
static char *g_upd_log;
static size_t g_upd_n;
static void upd_tick(void *u, mm_ws *ws)
{
    (void)u;
    char buf[8192];
    int st = 0, r = mm_update_poll(buf, sizeof buf, &st);
    if (buf[0]) {
        size_t k = strlen(buf);
        char *x = realloc(g_upd_log, g_upd_n + k + 1);
        if (x) { g_upd_log = x; memcpy(x + g_upd_n, buf, k + 1); g_upd_n += k; }
        if (g_upd_log && g_upd_n > 7000) {
            char *nl = strchr(g_upd_log + g_upd_n - 6000, '\n');
            size_t cut = nl ? (size_t)(nl + 1 - g_upd_log) : g_upd_n - 6000;
            memmove(g_upd_log, g_upd_log + cut, g_upd_n - cut + 1); g_upd_n -= cut;
        }
    }
    mm_dlg *d = g_modal && mm_modal_id(g_modal) == 9400 ? mm_modal_dialog(g_modal) : NULL;
    if (d && (buf[0] || r == 1)) { mm_dlg_set_text(d, 0, 9401, g_upd_log ? g_upd_log : ""); mm_dlg_edit_set_top(d, 0, 9401, 1 << 30); }
    if (r == 1) {
        mm_ws_slot_timer(ws, MM_WS_SLOT_UPDATE, 0, NULL);
        if (d) mm_dlg_enable(d, 0, 2, 1);
        if (st == 0) child_msg(ws, "Software Update", "Please restart the application to use the newest version.");
        else if (st != 3 && st != 4) child_msg(ws, "Software Update", "There was a problem updating MusicMatch Jukebox.\nPlease try again.");
    }
    mm_ws_redraw(ws);
}
static void upd_run(mm_ws *ws, const char *originals)
{
    free(g_upd_log); g_upd_log = NULL; g_upd_n = 0;
    if (mm_update_start(&g_upd, originals)) { msgbox(NULL, "Software Update", "There was a problem updating MusicMatch Jukebox.\nPlease try again."); return; }
    open_modal(ws, 9400);
    mm_ws_slot_timer(ws, MM_WS_SLOT_UPDATE, 200, upd_tick);
}
static void upd_originals_picked(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!path) { if (err) msgbox(NULL, "Software Update", err); return; }
    if (!mm_update_originals_ok(path)) { msgbox(NULL, "Software Update", "That folder does not hold the MusicMatch Jukebox 6.0 installer (mmatch60.exe)."); return; }
    mm_settings_set_str("Update", "OriginalFolder", path);
    mm_settings_save();
    upd_run(ws, path);
}
static void upd_status_tick(void *u, mm_ws *ws)
{
    (void)u;
    mm_ws_slot_timer(ws, MM_WS_SLOT_UPDATE, 0, NULL);
    if (!g_modal || mm_modal_id(g_modal) != 239) return;
    mm_dlg *d = mm_modal_dialog(g_modal);
    if (g_upd_rev <= mm_update_local_rev()) {
        mm_dlg_set_text(d, 0, 1472, "No later versions are available at this time.\nPlease try again later.");
        mm_dlg_set_visible(d, 0, 2, 1);
        mm_ws_redraw(ws);
        return;
    }
    modal_close(ws);
    if (mm_update_where(&g_upd)) { msgbox(NULL, "Software Update", "This copy was neither run from a git clone nor installed with make install, so it cannot update itself."); return; }
    const char *o = mm_settings_get_str("Update", "OriginalFolder");
    if (g_upd.folder) upd_run(ws, NULL);
    else if (o && mm_update_originals_ok(o)) upd_run(ws, o);
    else mm_portal_open_folder("Select the folder with the original files", NULL, upd_originals_picked, ws);
}
static void upd_status_open(void *u, mm_ws *ws)
{
    (void)u;
    open_modal(ws, 239);
    mm_ws_slot_timer(ws, MM_WS_SLOT_UPDATE, 500, upd_status_tick);
}
static void upd_start(mm_ws *ws)
{
    if (mm_update_remote_rev(&g_upd_rev)) { msgbox(NULL, "Software update", "It appears that you are not connected to the Internet.\nPlease click OK, connect your PC to the internet\n and try again."); return; }
    open_modal(ws, 238);
}
static void lib_to_playlist(mm_ws *ws, int play)
{
    if (!g_lib || !g_mw) return;
    int *sel = malloc((size_t)(g_lib->n + 1) * sizeof *sel);
    int n = mm_libgrid_selected(&g_lg, sel, g_lib->n);
    if (n > 0 && play && g_mw->play_list != MM_PL_FILES) {
        if (g_mw->playing) do_audio(g_mw, ws, MM_AUD_STOP, 0);
        mm_mainwnd_show_files(g_mw);
    }
    int first = -1;
    for (int i = 0; i < n; i++) {
        const mm_libtrack *t = &g_lib->t[sel[i]];
        int k = mm_mainwnd_add_track(g_mw, t->path, t->tag.title, t->tag.artist, t->ms, t->kbps);
        if (first < 0) first = k;
    }
    free(sel);
    if (play && first >= 0) { arm_first_play(); do_audio(g_mw, ws, MM_AUD_PLAY, first); }
    if (ws) mm_ws_redraw(ws);
}
static struct {
    char **q; int n, cap, i;
    int active, waiting;
    mm_fileinfo fi;
} g_add;
static void add_queue(const char *path, int recursive, int depth)
{
    struct stat st;
    if (stat(path, &st)) return;
    if (S_ISREG(st.st_mode)) {
        if (!mm_lib_is_audio_file(path)) return;
        if (g_add.n == g_add.cap) {
            g_add.cap = g_add.cap ? g_add.cap * 2 : 256;
            g_add.q = realloc(g_add.q, (size_t)g_add.cap * sizeof *g_add.q);
        }
        g_add.q[g_add.n++] = strdup(path);
        return;
    }
    if (!S_ISDIR(st.st_mode) || depth > 32) return;
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    char **names = NULL; int nn = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        names = realloc(names, (size_t)(nn + 1) * sizeof *names);
        names[nn++] = strdup(e->d_name);
    }
    closedir(d);
    for (int i = 0; i < nn; i++) {
        char p[4096];
        snprintf(p, sizeof p, "%s/%s", path, names[i]);
        struct stat s2;
        if (!stat(p, &s2) && (S_ISREG(s2.st_mode) || recursive)) add_queue(p, recursive, depth + 1);
        free(names[i]);
    }
    free(names);
}
static void add_finish(mm_ws *ws)
{
    for (int i = 0; i < g_add.n; i++) free(g_add.q[i]);
    free(g_add.q);
    memset(&g_add, 0, sizeof g_add);
    mm_ws_slot_timer(ws, MM_WS_SLOT_LIB, 0, NULL);
    if (g_modal && mm_modal_id(g_modal) == 166) modal_close(ws);
    lib_changed(ws);
}
static int add_one(mm_ws *ws, const char *path)
{
    mm_fileinfo fi;
    if (mm_tags_read(path, &fi)) return 1;
    const mm_tag *use = NULL;
    if (mm_tags_mismatch(&fi)) {
        if (mm_opt_int(130, 1589)) {
            g_add.fi = fi; g_add.waiting = 1;
            open_modal(ws, 175);
            if (g_modal) mm_modal_mismatch(g_modal, &fi);
            mm_ws_redraw(ws);
            return 0;
        }
        use = mm_opt_int(130, 1009) ? &fi.v1 : &fi.v2;
    }
    if (fi.has_old && mm_opt_int(130, 1218)) {
        char err[256];
        if (mm_tags_write_mp3(path, use ? use : &fi.t, mm_opt_int(130, 1217), mm_opt_int(130, 1216), err, sizeof err))
            fprintf(stderr, "mfmb: %s: %s\n", path, err);
    }
    mm_lib_put(g_lib, path, &fi, use);
    return 1;
}
static void add_tick(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_add.active || g_add.waiting) return;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (g_add.i < g_add.n) {
        const char *path = g_add.q[g_add.i++];
        if (!add_one(ws, path)) return;
        clock_gettime(CLOCK_MONOTONIC, &t1);
        if ((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000 > 40) break;
    }
    if (g_add.i >= g_add.n) { add_finish(ws); return; }
    if (g_modal && mm_modal_id(g_modal) == 166) {
        const char *b = strrchr(g_add.q[g_add.i], '/');
        char txt[600];
        snprintf(txt, sizeof txt, "Adding %.500s", b ? b + 1 : g_add.q[g_add.i]);
        mm_modal_progress(g_modal, txt, (int)(1000LL * g_add.i / g_add.n));
        mm_ws_redraw(ws);
    }
}
static void add_progress_open(mm_ws *ws)
{
    open_modal(ws, 166);
    if (g_modal) mm_modal_progress(g_modal, "", (int)(g_add.n ? 1000LL * g_add.i / g_add.n : 0));
}
static void add_start(mm_ws *ws, char **paths, int n, int recursive)
{
    if (g_add.active) return;
    for (int i = 0; i < n; i++) add_queue(paths[i], recursive, 0);
    if (!g_add.n) { add_finish(ws); return; }
    g_add.active = 1;
    add_progress_open(ws);
    mm_ws_slot_timer(ws, MM_WS_SLOT_LIB, 1, add_tick);
}
static void modal_done(mm_ws *ws, int id, int ok)
{
    switch (id) {
    case 297:
        if (ok && g_modal) {
            char uri[512], msg[700] = "";
            snprintf(uri, sizeof uri, "%s", mm_modal_dsp_choice(g_modal) ? mm_modal_dsp_choice(g_modal) : MM_LV2_NONE);
            modal_close(ws);
            if (mm_dsp_select(uri, msg, sizeof msg)) {
                char t[900]; snprintf(t, sizeof t, "The sound enhancement could not be started: %s. No effects are used.", msg);
                dsp_msg(t);
            }
            dspui_sync(ws);
        }
        break;
    case 106:
        if (ok) {
            char **paths; int rec;
            int n = mm_modal_paths(g_modal, &paths, &rec);
            char **cp = calloc((size_t)n + 1, sizeof *cp);
            for (int i = 0; i < n; i++) cp[i] = strdup(paths[i]);
            modal_close(ws);
            add_start(ws, cp, n, rec);
            for (int i = 0; i < n; i++) free(cp[i]);
            free(cp);
        }
        break;
    case 161:
        if (ok && g_mw) { mm_mainwnd_restyle(g_mw); mm_ws_redraw(ws); }
        break;
    case 238:
        if (ok) mm_ws_slot_timer(ws, MM_WS_SLOT_UPDATE, 10, upd_status_open);
        break;
    case 182:
        if (ok) {
            char **paths; int rec;
            int n = mm_modal_paths(g_modal, &paths, &rec);
            char **cp = calloc((size_t)n + 1, sizeof *cp);
            for (int i = 0; i < n; i++) cp[i] = strdup(paths[i]);
            modal_close(ws);
            add_start(ws, cp, n, 0);
            for (int i = 0; i < n; i++) free(cp[i]);
            free(cp);
        }
        break;
    case 166:
        if (g_add.active) {
            g_add.i = g_add.n;
            add_finish(ws);
        }
        break;
    case 175: {
        int c = mm_modal_mismatch_choice(g_modal);
        mm_fileinfo fi = g_add.fi;
        const char *path = g_add.q[g_add.i - 1];
        if (fi.has_old && mm_opt_int(130, 1218)) {
            char err[256];
            mm_tags_write_mp3(path, c == 1 ? &fi.v1 : &fi.v2, mm_opt_int(130, 1217), mm_opt_int(130, 1216), err, sizeof err);
        }
        mm_lib_put(g_lib, path, &fi, c == 1 ? &fi.v1 : &fi.v2);
        g_add.waiting = 0;
        modal_close(ws);
        if (g_add.i < g_add.n) add_progress_open(ws);
        else add_finish(ws);
        break;
    }
    case 171:
        if (ok) {
            int files = mm_dlg_check(mm_modal_dialog(g_modal), 0, 1025);
            int *sel = malloc((size_t)(g_lib->n + 1) * sizeof *sel);
            int n = mm_libgrid_selected(&g_lg, sel, g_lib->n);
            for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (sel[j] > sel[i]) { int t = sel[i]; sel[i] = sel[j]; sel[j] = t; }
            for (int i = 0; i < n; i++) {
                if (g_lib->t[sel[i]].cd) continue;
                if (files && unlink(g_lib->t[sel[i]].path)) perror(g_lib->t[sel[i]].path);
                mm_lib_remove(g_lib, sel[i]);
            }
            free(sel);
            memset(g_lg.sel, 0, (size_t)g_lg.nrows);
            lib_changed(ws);
        }
        break;
    case -3:
        if (ok) rec_show(ws, 0);
        break;
    case -2:
        if (ok) {
            while (g_lib->n > 0) {
                int i = g_lib->n - 1;
                while (i >= 0 && g_lib->t[i].cd) i--;
                if (i < 0) break;
                mm_lib_remove(g_lib, i);
            }
            lib_changed(ws);
        }
        break;
    }
}
static void yesno(mm_ws *ws, int what, const char *text)
{
    modal_close_all(ws);
    g_msg = mm_dlg_msgbox2("MusicFire Matchbox", text, "Yes", "No");
    g_yesno_id = what;
    modal_show(ws);
}
static int lib_find(mm_ws *ws, int id)
{
    static int pos, col;
    mm_dlg *d = mm_modal_dialog(g_modal);
    if (id != 1 && id != 1343 && id != 1348) return 0;
    if (id == 1348) lib_to_playlist(ws, 0);
    const char *what = mm_dlg_text(d, 0, 1342);
    if (!what[0]) return 1;
    int flags = (mm_dlg_check(d, 0, 1346) ? 0 : 1) | (mm_dlg_check(d, 0, 1347) ? 0 : 2) | (mm_dlg_check(d, 0, 1344) ? 4 : 0);
    if (id == 1) flags |= 8;
    int r = mm_libgrid_find(&g_lg, what, flags, &pos, &col);
    if (r == 0 && id == 1) mm_dlg_enable(d, 0, 1343, 1);
    mm_dlg_enable(d, 0, 1348, r == 0);
    if (r == 0) mm_ws_redraw(ws);
    return 1;
}
static int g_ask;
enum { ASK_NONE, ASK_LOAD_ALBUM, ASK_RM_DONE, ASK_PRINT_MSG };
static int lib_selected_paths(char ***out)
{
    int *sel = malloc((size_t)(g_lib->n + 1) * sizeof *sel);
    int n = mm_libgrid_selected(&g_lg, sel, g_lib->n), k = 0;
    char **p = calloc((size_t)n + 1, sizeof *p);
    for (int i = 0; i < n; i++) if (!g_lib->t[sel[i]].cd) p[k++] = strdup(g_lib->t[sel[i]].path);
    free(sel);
    *out = p;
    return k;
}
static void free_paths(char **p, int n) { for (int i = 0; i < n; i++) free(p[i]); free(p); }
static void lib_properties(mm_ws *ws)
{
    open_modal(ws, 205);
    if (!g_modal) return;
    int n = 0;
    for (int i = 0; i < g_lib->n; i++) n += !g_lib->t[i].cd;
    char b[32];
    snprintf(b, sizeof b, "%d", n);
    mm_dlg_set_text(mm_modal_dialog(g_modal), 0, 1412, b);
    mm_dlg_set_text(mm_modal_dialog(g_modal), 0, 1413, g_lib->file);
    mm_ws_redraw(ws);
}
static void lib_preview(mm_ws *ws)
{
    if (g_rec && mm_recorder_active(g_rec) && !mm_opt_int(148, 1291)) {
        msgbox(NULL, "MusicFire Matchbox", "The song being recorded is playing while recording.\nYou need to wait for your recording session to finish\nbefore previewing the selected song.");
        return;
    }
    if (g_lg.cursor < 0 || g_lg.cursor >= g_lg.nrows) return;
    int t = g_lg.rows[g_lg.cursor].track;
    if (t < 0 || !g_audio || !g_mw) return;
    mm_libtrack *lt = &g_lib->t[t];
    if (g_mw->playing) do_audio(g_mw, ws, MM_AUD_STOP, 0);
    mm_audio_info in;
    radio_off();
    if (mm_audio_open(g_audio, lt->path, &in)) { fprintf(stderr, "mfmb: %s\n", mm_audio_error(g_audio)); return; }
    g_preview = 1;
    dsp_track(ws, in.rate, in.channels);
    snprintf(g_preview_path, sizeof g_preview_path, "%s", lt->path);
    g_preview_kbps = in.kbps > 0 ? in.kbps : lt->kbps;
    audio_volume(g_mw->volume);
    mm_audio_play(g_audio);
    const char *b = strrchr(lt->path, '/');
    mm_mainwnd_preview_started(g_mw, lt->tag.title[0] ? lt->tag.title : b ? b + 1 : lt->path, lt->tag.artist, g_preview_kbps);
    mm_ws_set_aux_timer(ws, 500, audio_tick);
    mm_ws_redraw(ws);
}
static struct {
    char **files; int n, i, done;
    int v1, v2, skip_missing, skip_ro, asking;
} g_rm;
static void rm_finish(mm_ws *ws)
{
    free_paths(g_rm.files, g_rm.n);
    g_rm.files = NULL; g_rm.n = 0;
    if (g_child) modal_close(ws);
    if (g_rm.done > 0) {
        const char *t = g_rm.v1 && g_rm.v2 ? "Both ID3V1 and ID3V2 tags were removed." : g_rm.v2 ? "The ID3V2 tag was removed." : "The ID3V1 tag was removed.";
        child_msg(ws, "MusicFire Matchbox", t);
        g_ask = ASK_RM_DONE;
        return;
    }
    modal_close(ws);
}
static void rm_step(mm_ws *ws)
{
    mm_dlg *d = g_child ? owner_dlg() : modal_dlg();
    while (g_rm.i < g_rm.n) {
        const char *path = g_rm.files[g_rm.i];
        if (access(path, F_OK)) {
            if (!g_rm.skip_missing) {
                g_rm.asking = 1;
                goto ask;
            }
        } else if (access(path, W_OK)) {
            if (!g_rm.skip_ro) { g_rm.asking = 2; goto ask; }
        } else {
            const char *e = strrchr(path, '.');
            if (e && !strcasecmp(e, ".mp3") && mm_tags_remove_mp3(path, g_rm.v1, g_rm.v2)) fprintf(stderr, "mfmb: %s: the tag could not be removed\n", path);
            g_rm.done++;
            if (d) mm_dlg_set_progress(d, 0, 1163, g_rm.i * 1000 / g_rm.n);
        }
        g_rm.i++;
        continue;
    ask: {
            char t[2048];
            if (g_rm.asking == 1)
                snprintf(t, sizeof t, "%s could not be found\nIf this file is on a removable media, please replace the media and try again.Otherwise, please click on the desired button.", path);
            else snprintf(t, sizeof t, "%s is a read-only file.\nPlease click on the desired button.", path);
            mm_modal *m = child_modal(ws, 138);
            if (!m) { g_rm.i = g_rm.n; break; }
            mm_dlg *q = mm_modal_dialog(m);
            mm_dlg_set_text(q, 0, 1201, t);
            static const int ids[4] = { 1056, 1067, 1063, 1066 };
            static const char *lab[4] = { "Skip", "Skip All", "Retry", "Abort" };
            for (int k = 0; k < 4; k++) { mm_dlg_set_text(q, 0, ids[k], lab[k]); mm_dlg_set_visible(q, 0, ids[k], 1); }
            mm_ws_redraw(ws);
            return;
        }
    }
    if (d) mm_dlg_set_progress(d, 0, 1163, 1000);
    rm_finish(ws);
}
static void rm_answer(mm_ws *ws, int id)
{
    int a = g_rm.asking;
    g_rm.asking = 0;
    modal_close(ws);
    switch (id) {
    case 1056: g_rm.i++; break;
    case 1067: if (a == 1) g_rm.skip_missing = 1; else g_rm.skip_ro = 1; g_rm.i++; break;
    case 1063: break;
    default: g_rm.i = g_rm.n; rm_finish(ws); return;
    }
    rm_step(ws);
}
static void lib_remove_tag(mm_ws *ws)
{
    char **p;
    int n = lib_selected_paths(&p);
    if (!n) {
        free_paths(p, n);
        msgbox(NULL, "Ignoring", "Nothing is selected.");
        return;
    }
    free_paths(g_rm.files, g_rm.n);
    memset(&g_rm, 0, sizeof g_rm);
    g_rm.files = p; g_rm.n = n;
    open_modal(ws, 172);
}
static int te_album(void *u, const char *artist, const char *album, char ***paths)
{
    (void)u;
    int n = 0;
    *paths = calloc((size_t)g_lib->n + 1, sizeof **paths);
    for (int i = 0; i < g_lib->n; i++) {
        mm_libtrack *t = &g_lib->t[i];
        if (t->cd || strcasecmp(t->tag.artist, artist) || strcasecmp(t->tag.album, album)) continue;
        (*paths)[n++] = strdup(t->path);
    }
    return n;
}
static int g_te_written;
static void te_written(void *u, const char *path)
{
    (void)u;
    mm_fileinfo fi;
    if (mm_tags_read(path, &fi)) return;
    mm_lib_put(g_lib, path, &fi, NULL); g_te_written = 1;
    for (int l = 0; l < 2; l++) {
        mm_track *t = l ? g_mw->alt.t : g_mw->tracks;
        int n = l ? g_mw->alt.n : g_mw->ntracks;
        for (int i = 0; i < n; i++) if (!strcmp(t[i].path, path)) {
            if (fi.t.title[0]) snprintf(t[i].title, sizeof t[i].title, "%s", fi.t.title);
            snprintf(t[i].artist, sizeof t[i].artist, "%s", fi.t.artist);
            if (!l && i == g_mw->cur_track && g_mw->lcd_title[0]) {
                if (fi.t.title[0]) snprintf(g_mw->lcd_title, sizeof g_mw->lcd_title, "%s", fi.t.title);
                snprintf(g_mw->lcd_artist, sizeof g_mw->lcd_artist, "%s", fi.t.artist);
            }
        }
    }
}
static int g_te_skipped;
static void lib_edit_tags(mm_ws *ws, int pl)
{
    g_te_skipped = 0;
    char **p;
    int n = 0;
    if (pl) {
        int act = g_mw->pl_tab == g_mw->play_list, tn = act ? g_mw->ntracks : g_mw->alt.n;
        const mm_track *t = act ? g_mw->tracks : g_mw->alt.t;
        p = calloc((size_t)tn + 1, sizeof *p);
        int skipped = 0;
        for (int i = 0; i < tn; i++) {
            if (!t[i].sel) continue;
            if (!strncmp(t[i].path, "cdda:", 5) || strstr(t[i].path, "://")) { skipped++; continue; }
            p[n++] = strdup(t[i].path);
        }
        g_te_skipped = skipped;
    } else n = lib_selected_paths(&p);
    static const char nofile[] = "One or more tracks which you selected cannot be tagged because it is not an MP2, MP3, WMA, Ogg or FLAC file.";
    if (!n) { free(p); if (g_te_skipped) msgbox(NULL, "MusicFire Matchbox", nofile); return; }
    modal_close_all(ws);
    mm_tagedit_cb cb = { NULL, te_album, te_written };
    {
        const char **gl = malloc((size_t)(g_lib->n + 1) * sizeof *gl);
        int ng = 0;
        for (int i = 0; gl && i < g_lib->n; i++) {
            const char *gv = g_lib->t[i].tag.genre;
            if (g_lib->t[i].cd || !gv[0]) continue;
            int dup = 0;
            for (int k = 0; k < ng && !dup; k++) dup = !strcasecmp(gl[k], gv);
            if (!dup) gl[ng++] = gv;
        }
        mm_tagedit_set_genres(gl, ng);
        free(gl);
    }
    g_te = mm_tagedit_new(p, n, mm_opt_int(130, 1217), mm_opt_int(130, 1216), cb);
    free_paths(p, n);
    if (!g_te) return;
    g_ext = mm_tagedit_dialog(g_te);
    modal_show(ws);
    if (g_te_skipped) child_msg(ws, "MusicFire Matchbox", nofile);
}
static void art_copy(mm_ws *ws)
{
    if (!g_media.have_art) return;
    size_t n;
    unsigned char *png = mm_image_png(&g_media.art, &n);
    if (png) { mm_ws_clip_set(ws, "image/png", png, n); free(png); }
}
static void art_paste(mm_ws *ws)
{
    if (!g_mw || g_mw->cur_track < 0 || g_mw->cur_track >= g_mw->ntracks) return;
    if (strstr(g_mw->tracks[g_mw->cur_track].path, "://") || !strncmp(g_mw->tracks[g_mw->cur_track].path, "cdda:", 5)) return;
    static const char *mimes[] = { "image/png", "image/bmp", "image/x-bmp", "image/jpeg", "image/gif", NULL };
    unsigned char *b; size_t n; char got[64];
    if (mm_ws_clip_get(ws, mimes, &b, &n, got, sizeof got)) return;
    mm_canvas img;
    if (mm_image_decode(b, n, &img)) { free(b); return; }
    const char *cm = mm_image_mime(b, n);
    size_t bn;
    unsigned char *bmp;
    if (cm && !strcmp(cm, "image/jpeg")) { bmp = b; bn = n; b = NULL; }
    else bmp = mm_image_jpeg(&img, &bn);
    free(b);
    int act = g_mw->pl_tab == g_mw->play_list, tn = act ? g_mw->ntracks : g_mw->alt.n;
    const mm_track *t = act ? g_mw->tracks : g_mw->alt.t;
    char msg[4096] = "";
    int wrote = 0;
    for (int i = 0; i < tn && bmp; i++) {
        if (!t[i].sel || strstr(t[i].path, "://") || !strncmp(t[i].path, "cdda:", 5)) continue;
        size_t ml = strlen(msg);
        if (access(t[i].path, W_OK)) {
            snprintf(msg + ml, sizeof msg - ml, "%s[%s] is a read-only file.  Tagging information cannot be updated.", ml ? "\n" : "", t[i].path);
            continue;
        }
        mm_fileinfo fi;
        if (mm_tags_read(t[i].path, &fi)) continue;
        mm_tagx x;
        memset(&x, 0, sizeof x);
        x.art = bmp; x.artn = bn; snprintf(x.art_mime, sizeof x.art_mime, "image/jpeg"); x.art_front = 1;
        char err[300];
        if (mm_tags_update(t[i].path, &fi.t, 0, &x, MM_TX_ART, mm_opt_int(130, 1217), 1, err, sizeof err))
            snprintf(msg + ml, sizeof msg - ml, "%s%s: %s", ml ? "\n" : "", t[i].path, err);
        else wrote++;
    }
    free(bmp);
    if (wrote) {
        char key[512] = "";
        mm_art_album_key(g_mw->tracks[g_mw->cur_track].path, key, sizeof key);
        mm_media_set_art(&g_media, &img, key);
        lib_changed(ws);
    } else mm_canvas_free(&img);
    if (msg[0]) msgbox(NULL, "MusicFire Matchbox", msg);
    mm_ws_redraw(ws);
}
static void te_art_file(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (!g_te) return;
    if (!path) { if (err) child_msg(ws, "MusicFire Matchbox", err); return; }
    FILE *f = fopen(path, "rb");
    unsigned char *b = NULL; long n = 0;
    if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 0 && n < (32L << 20)) { b = malloc((size_t)n); if (fread(b, 1, (size_t)n, f) != (size_t)n) n = 0; } fclose(f); }
    if (!b || n <= 0 || mm_tagedit_set_art(g_te, b, (size_t)n)) child_msg(ws, "MusicFire Matchbox", "The selected file could not be read as a picture.");
    free(b);
    mm_ws_redraw(ws);
}
static void portal_event(void *u, mm_ws *ws) { (void)u; (void)ws; mm_portal_dispatch(); }
static void portal_watch(mm_ws *ws) { if (mm_portal_fd() >= 0) mm_ws_slot_fd(ws, MM_WS_SLOT_PORTAL, mm_portal_fd(), portal_event); }
static void te_result(mm_ws *ws, int r)
{
    if (r & MM_TE_LYRICS_PROVIDERS) {
        mm_lyr_query q;
        mm_tagedit_lyrics_query(g_te, &q);
        mm_lyrprov *p = mm_lyrprov_new(&q);
        if (p) { child_show(ws, NULL, mm_lyrprov_dialog(p)); g_lpd = p; }
        return;
    }
    if (r & MM_TE_FIND_ART) {
        static const char *globs[] = { "*.jpg", "*.jpeg", "*.bmp", "*.png", "*.gif", "*.JPG", "*.JPEG", "*.BMP", "*.PNG", "*.GIF", NULL };
        mm_portal_open_file("Find Art File", "Image Files", globs, te_art_file, ws);
        portal_watch(ws);
    }
    if (r & MM_TE_COPY_ART) {
        size_t n; const char *mime;
        const unsigned char *a = mm_tagedit_art(g_te, &n, &mime);
        if (a) mm_ws_clip_set(ws, mime, a, n);
    }
    if (r & MM_TE_PASTE_ART) {
        static const char *mimes[] = { "image/png", "image/jpeg", "image/bmp", "image/x-bmp", "image/gif", NULL };
        unsigned char *b; size_t n; char got[64];
        if (!mm_ws_clip_get(ws, mimes, &b, &n, got, sizeof got)) {
            if (mm_tagedit_set_art(g_te, b, n)) child_msg(ws, "MusicFire Matchbox", "The clipboard does not hold a picture.");
            free(b);
        } else child_msg(ws, "MusicFire Matchbox", "The clipboard does not hold a picture.");
    }
    if (r & MM_TE_ASK_LOAD) {
        static const char *lab[3] = { "Yes", "No", "Cancel" };
        static const int ids[3] = { 1, 7, 2 };
        child_show(ws, NULL, mm_dlg_msgboxn("Unsaved Tagging Changes",
                   "One or more tags have been modified.\n\nDo you want to save the changes before Loading the Album Tracks?", lab, ids, 3));
        g_ask = ASK_LOAD_ALBUM;
    }
    if (g_te_written) { g_te_written = 0; lib_changed(ws); }
    if (r & MM_TE_RESULTS) {
        const char **lines, **paths;
        int n = mm_tagedit_results(g_te, &lines, &paths);
        mm_modal *m = child_modal(ws, 298);
        if (m) {
            mm_dlg *q = mm_modal_dialog(m);
            mm_dlg_list_clear(q, 0, 1373);
            for (int i = 0; i < n; i++) mm_dlg_list_add(q, 0, 1373, lines[i]);
            if (n) { mm_dlg_list_set_selected(q, 0, 1373, 0, 1); mm_dlg_set_text(q, 0, 1583, paths[0]); }
        }
        return;
    }
    if (r & MM_TE_CLOSE) { modal_close(ws); return; }
    mm_ws_redraw(ws);
    mm_ws_popup_redraw(ws);
}
static mm_prtrack *pr_library(int *n)
{
    mm_prtrack *t = calloc((size_t)g_lib->n + 1, sizeof *t);
    int k = 0;
    for (int i = 0; i < g_lib->n; i++) {
        if (g_lib->t[i].cd) continue;
        t[k].path = g_lib->t[i].path; mm_lib_get_tag(&g_lib->t[i], &t[k].tag); t[k].ms = g_lib->t[i].ms; t[k].kbps = g_lib->t[i].kbps;
        k++;
    }
    *n = k;
    return t;
}
static mm_prgroup *pr_playlists(int *n)
{
    const char **names;
    int np = mm_printdlg_playlists(g_pd, &names), k = 0;
    mm_prgroup *g = calloc((size_t)np + 1, sizeof *g);
    for (int i = 0; i < np; i++) {
        if (strcmp(names[i], "Current Playlist") || !g_mw) continue;
        mm_prgroup *p = &g[k++];
        snprintf(p->name, sizeof p->name, "%s", names[i]);
        p->t = calloc((size_t)g_mw->ntracks + 1, sizeof *p->t);
        for (int j = 0; j < g_mw->ntracks; j++) {
            mm_prtrack *t = &p->t[p->n++];
            const mm_track *s = &g_mw->tracks[j];
            t->path = s->path;
            int li = g_lib ? mm_lib_find(g_lib, s->path) : -1;
            if (li >= 0) mm_lib_get_tag(&g_lib->t[li], &t->tag);
            else { snprintf(t->tag.title, sizeof t->tag.title, "%s", s->title); snprintf(t->tag.artist, sizeof t->tag.artist, "%s", s->artist); }
            t->ms = s->ms; t->kbps = s->kbps;
        }
    }
    *n = k;
    return g;
}
static struct { mm_prtrack *lib; mm_prgroup *pls; int npls; } g_prdata;
static void pr_data_free(void)
{
    free(g_prdata.lib);
    for (int i = 0; i < g_prdata.npls; i++) free(g_prdata.pls[i].t);
    free(g_prdata.pls);
    memset(&g_prdata, 0, sizeof g_prdata);
}
static mm_printdoc *pr_build(void)
{
    mm_printreq r;
    mm_printdlg_request(g_pd, &r);
    pr_data_free();
    int n;
    g_prdata.lib = pr_library(&n);
    r.lib = g_prdata.lib; r.nlib = n;
    g_prdata.pls = pr_playlists(&g_prdata.npls);
    r.pls = g_prdata.pls; r.npls = g_prdata.npls;
    return mm_print_prepare(&r);
}
static struct {
    mm_printdoc *doc;
    mm_dlg *bar;
    int page, zoom, w, h, sx, sy;
    mm_canvas pg; int pg_page, pg_w; double pg_dpi;
} g_pv;
static void preview_close(mm_ws *ws)
{
    if (!g_pv.doc) return;
    mm_ws_win_close(ws, MM_WS_PREVIEW_WIN);
    mm_print_free(g_pv.doc);
    mm_dlg_free(g_pv.bar);
    if (g_pv.pg.px) mm_canvas_free(&g_pv.pg);
    memset(&g_pv, 0, sizeof g_pv);
}
static void preview_buttons(void)
{
    mm_dlg_enable(g_pv.bar, 0, 58114, g_pv.page + 1 < mm_print_pages(g_pv.doc));
    mm_dlg_enable(g_pv.bar, 0, 58115, g_pv.page > 0);
    mm_dlg_enable(g_pv.bar, 0, 58117, g_pv.zoom < 2);
    mm_dlg_enable(g_pv.bar, 0, 58118, g_pv.zoom > 0);
}
static void preview_open_doc(mm_ws *ws, mm_printdoc *doc)
{
    preview_close(ws);
    if (!doc) return;
    g_pv.doc = doc;
    g_pv.bar = mm_dlg_new(263);
    g_pv.w = 820; g_pv.h = 1000; g_pv.pg_page = -1;
    preview_buttons();
    mm_ws_set_resizable(ws, MM_WS_PREVIEW_WIN, 1, 600, 400, 4096, 4096);
    mm_ws_win_open(ws, MM_WS_PREVIEW_WIN, g_pv.w, g_pv.h, "MusicFire Matchbox Jewel Case Print Preview");
    mm_ws_maximize(ws, MM_WS_PREVIEW_WIN);
    mm_ws_redraw(ws);
}
static void preview_open(mm_ws *ws) { preview_open_doc(ws, pr_build()); }
static void preview_paint(mm_canvas *c)
{
    if (!g_pv.doc) return;
    int bw, bh;
    mm_dlg_size(g_pv.bar, &bw, &bh);
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, mm_rgb(171, 171, 171));
    double pw, ph;
    mm_print_page_size(g_pv.doc, g_pv.page, &pw, &ph, NULL);
    int avw = c->w - 40, avh = c->h - bh - 40;
    double fit = avw / pw < avh / ph ? avw / pw : avh / ph;
    static const double zf[3] = { 1.0, 1.75, 3.0 };
    double dpi = fit * zf[g_pv.zoom];
    int W = (int)(pw * dpi), H = (int)(ph * dpi);
    if (g_pv.pg_page != g_pv.page || g_pv.pg_dpi != dpi) {
        if (g_pv.pg.px) mm_canvas_free(&g_pv.pg);
        if (mm_canvas_init(&g_pv.pg, W, H)) { g_pv.pg.px = NULL; return; }
        mm_print_render(g_pv.doc, g_pv.page, &g_pv.pg, dpi);
        g_pv.pg_page = g_pv.page; g_pv.pg_dpi = dpi;
    }
    int x = W < c->w ? (c->w - W) / 2 : 20 - g_pv.sx, y = bh + 20 - (H + 40 > c->h - bh ? g_pv.sy : 0);
    if (g_pv.sx > W - c->w + 40) g_pv.sx = W - c->w + 40 > 0 ? W - c->w + 40 : 0;
    mm_fill(c, (mm_rect){ x + 4, y + 4, W, H }, mm_rgb(0, 0, 0));
    mm_blit(c, x, y, &g_pv.pg, 0, 0, W, H);
    mm_fill(c, (mm_rect){ x - 1, y - 1, W + 2, 1 }, 0xff000000); mm_fill(c, (mm_rect){ x - 1, y + H, W + 2, 1 }, 0xff000000);
    mm_fill(c, (mm_rect){ x - 1, y - 1, 1, H + 2 }, 0xff000000); mm_fill(c, (mm_rect){ x + W, y - 1, 1, H + 2 }, 0xff000000);
    mm_canvas bar2;
    if (!mm_canvas_init(&bar2, c->w, bh)) {
        mm_fill(&bar2, (mm_rect){ 0, 0, c->w, bh }, mm_rgb(240, 240, 240));
        mm_dlg_render(g_pv.bar, &bar2);
        mm_blit(c, 0, 0, &bar2, 0, 0, c->w, bh);
        mm_canvas_free(&bar2);
    }
}
static void preview_cmd(mm_ws *ws, int id)
{
    switch (id) {
    case 58114: if (g_pv.page + 1 < mm_print_pages(g_pv.doc)) { g_pv.page++; g_pv.sy = 0; } break;
    case 58115: if (g_pv.page > 0) { g_pv.page--; g_pv.sy = 0; } break;
    case 58117: if (g_pv.zoom < 2) g_pv.zoom++; break;
    case 58118: if (g_pv.zoom > 0) { g_pv.zoom--; g_pv.sx = g_pv.sy = 0; } break;
    case 58112: preview_close(ws); return;
    }
    preview_buttons();
    mm_ws_redraw(ws);
}
static void preview_pointer(mm_ws *ws, int kind, int x, int y)
{
    if (!g_pv.doc) return;
    int bw, bh;
    mm_dlg_size(g_pv.bar, &bw, &bh);
    if (y < bh || kind == MM_PTR_UP || kind == MM_PTR_MOTION) {
        int r = mm_dlg_pointer(g_pv.bar, kind, x, y);
        if (r & MM_DLGR_COMMAND) { int pg, id; mm_dlg_last_command(g_pv.bar, &pg, &id); preview_cmd(ws, id); return; }
        if (r & MM_DLGR_REDRAW) mm_ws_redraw(ws);
        return;
    }
    if (kind == MM_PTR_DOWN) preview_cmd(ws, g_pv.zoom < 2 ? 58117 : 58118);
}
static void preview_key(mm_ws *ws, unsigned code)
{
    if (!g_pv.doc) return;
    switch (code) {
    case 104: case 105: preview_cmd(ws, 58115); return;
    case 109: case 106: preview_cmd(ws, 58114); return;
    case 103: g_pv.sy -= 60; if (g_pv.sy < 0) g_pv.sy = 0; break;
    case 108: g_pv.sy += 60; break;
    case 1: preview_close(ws); return;
    default: return;
    }
    mm_ws_redraw(ws);
}
static void pr_saved(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    mm_printdoc *doc = pr_build();
    if (!path) { mm_print_free(doc); if (err) msgbox(NULL, "MusicFire Matchbox", err); return; }
    if (mm_print_pdf(doc, path, -1, -1, 300)) msgbox(NULL, "MusicFire Matchbox", "The print file could not be written.");
    mm_print_free(doc);
    (void)ws;
}
static void pr_print(mm_ws *ws)
{
    mm_printreq r;
    mm_printdlg_request(g_pd, &r);
    if (r.layout > 0 && r.what == 0 && (r.cols[0] == 1 || r.cols[0] == 2)) {
        modal_close(ws);
        msgbox(NULL, "MusicFire Matchbox", "You cannot use summary mode with enhanced printing.");
        return;
    }
    if (mm_printdlg_to_file(g_pd)) {
        mm_printdlg *keep = g_pd;
        g_ext = NULL; g_pd = NULL;
        modal_close(ws);
        g_pd = keep;
        mm_portal_save_file("Print to File", "MusicFire Matchbox Print Job.pdf", NULL, pr_saved, ws);
        portal_watch(ws);
        return;
    }
    const char *printer = mm_printdlg_printer(g_pd);
    if (!printer) { modal_close(ws); msgbox(NULL, "MusicFire Matchbox", "No printer is selected."); return; }
    char pname[256], media[128], sides[32];
    snprintf(pname, sizeof pname, "%s", printer);
    snprintf(media, sizeof media, "%s", mm_printdlg_media(g_pd));
    snprintf(sides, sizeof sides, "%s", mm_printdlg_sides(g_pd));
    int copies = mm_printdlg_copies(g_pd);
    mm_printdoc *doc = pr_build();
    modal_close(ws);
    char tmp[] = "/tmp/mfmb-print-XXXXXX";
    int fd = mkstemp(tmp);
    if (fd < 0) { mm_print_free(doc); return; }
    close(fd);
    char err[1024] = "";
    int r1 = mm_print_pdf(doc, tmp, -1, -1, 300);
    mm_print_free(doc);
    if (r1) snprintf(err, sizeof err, "The print job could not be created.");
    if (r1 || mm_cups_submit(pname, tmp, copies, "MusicFire Matchbox Print Job", media, sides, err, sizeof err))
        msgbox(NULL, "MusicFire Matchbox", err[0] ? err : "The print job could not be created.");
    else {
        char ok[400];
        snprintf(ok, sizeof ok, "MusicFire Matchbox Print Job was sent to %s.", pname);
        msgbox(NULL, "MusicFire Matchbox", ok);
    }
    unlink(tmp);
}
enum { PG_IDLE, PG_CHECK, PG_START, PG_WEB };
static struct { int what, phase; unsigned tok; } g_pg = { 0, PG_IDLE, 0 };
enum { ASK_CUPS_START = 100, ASK_CUPS_PRINTER, ASK_MB_DONATE, ASK_MB_SUPPORT, ASK_MB_CLEAR };
static void mb_answer(mm_ws *ws, int ask, int id);
static void lib_print_dialog(mm_ws *ws, int what);
static void cups_ask(mm_ws *ws, const char *text, int ask)
{
    static const char *lab[2] = { "Yes", "No" };
    static const int ids[2] = { 6, 7 };
    modal_close_all(ws);
    g_msg = mm_dlg_msgboxi("MusicFire Matchbox", text, 1, lab, ids, 2);
    g_ask = ask;
    modal_show(ws);
}
static void cups_event(void *u, mm_ws *ws)
{
    (void)u;
    mm_cg_result r;
    while (mm_cupsgate_take(&r)) {
        if (r.token != g_pg.tok) continue;
        int phase = g_pg.phase;
        g_pg.phase = PG_IDLE;
        if (phase == PG_CHECK) {
            char m[600];
            switch (mm_cupsgate_verdict(&r.st)) {
            case MM_CG_READY: lib_print_dialog(ws, g_pg.what); break;
            case MM_CG_NO_PRINTER:
                if (!r.st.local) {
                    snprintf(m, sizeof m, "The print server %s has no printers. Please ask its administrator to add one.", r.st.server);
                    msgbox(NULL, "MusicFire Matchbox", m);
                    break;
                }
                cups_ask(ws, "Before you can perform printer-related tasks such as page setup or printing a document, you need to install a printer. Do you want to install a printer now?", ASK_CUPS_PRINTER);
                break;
            case MM_CG_INACTIVE:
                cups_ask(ws, "CUPS seems to be inactive on your system. Do you want to start it now?", ASK_CUPS_START);
                break;
            case MM_CG_FAILED:
                cups_ask(ws, "CUPS failed to start on your system. Do you want to try to start it now?", ASK_CUPS_START);
                break;
            case MM_CG_NOT_INSTALLED:
                msgbox(NULL, "MusicFire Matchbox", "CUPS does not appear to be installed on your system. Please install CUPS using your distribution's package management system before printing.");
                break;
            case MM_CG_NO_SYSTEMD:
                msgbox(NULL, "MusicFire Matchbox", "CUPS seems to be inactive on your system, and MusicFire Matchbox can only start it through systemd. Please start CUPS with your system's service manager, then try again.");
                break;
            case MM_CG_NO_ANSWER:
                snprintf(m, sizeof m, "CUPS is active on your system (%s), but it does not answer. \"systemctl status cups.service cups.socket\" shows why.",
                         !strcmp(r.st.svc_active, "active") ? "cups.service" : "cups.socket");
                msgbox(NULL, "MusicFire Matchbox", m);
                break;
            default:
                snprintf(m, sizeof m, "The print server %s does not answer.", r.st.server);
                msgbox(NULL, "MusicFire Matchbox", m);
                break;
            }
        } else if (phase == PG_START) {
            if (r.ok) {
                if (r.st.nprinters > 0) lib_print_dialog(ws, g_pg.what);
                else { g_pg.phase = PG_WEB; g_pg.tok = mm_cupsgate_web(); }
            } else if (r.auth == MM_CG_AUTH_DENIED) {
            } else if (r.auth == MM_CG_AUTH_NO_AGENT) {
                char m[800];
                snprintf(m, sizeof m, "%s\n\nTo start CUPS yourself, run this in a terminal:\n    systemctl start %s", r.msg, r.unit[0] ? r.unit : "cups.service");
                msgbox(NULL, "MusicFire Matchbox", m);
            } else msgbox(NULL, "MusicFire Matchbox", r.msg[0] ? r.msg : "CUPS could not be started.");
        } else if (phase == PG_WEB) {
            if (r.ok) open_url(MM_CUPS_WEB_URL);
            else msgbox(NULL, "MusicFire Matchbox", r.web_disabled ?
                "CUPS is running, but its web interface (http://localhost:631/) is turned off, so a printer cannot be added there. Please add a printer with your desktop's printer settings or \"lpadmin\"." :
                "CUPS is running, but its web interface at http://localhost:631/ does not answer, so a printer cannot be added there. Please add a printer with your desktop's printer settings or \"lpadmin\".");
        }
        mm_ws_redraw(ws);
    }
}
static void print_command(mm_ws *ws, int what)
{
    if (g_pg.phase != PG_IDLE) return;
    int fd = mm_cupsgate_init();
    if (fd < 0) { lib_print_dialog(ws, what); return; }
    mm_ws_slot_fd(ws, MM_WS_SLOT_PRINT, fd, cups_event);
    g_pg.what = what;
    g_pg.phase = PG_CHECK;
    g_pg.tok = mm_cupsgate_check();
}
static int cups_answer(mm_ws *ws, int ask, int yes)
{
    if (ask != ASK_CUPS_START && ask != ASK_CUPS_PRINTER) return 0;
    if (!yes) return 1;
    if (ask == ASK_CUPS_START) { g_pg.phase = PG_START; g_pg.tok = mm_cupsgate_start(); }
    else { g_pg.phase = PG_WEB; g_pg.tok = mm_cupsgate_web(); }
    (void)ws;
    return 1;
}
static mm_printdlg *active_pd(void) { return g_pd ? g_pd : g_jd ? mm_jcdlg_printer(g_jd) : NULL; }
static void jd_picture(void *u, const char *path, const char *err)
{
    mm_ws *ws = u;
    if (path && g_jd) { mm_jcdlg_set_picture(g_jd, path); mm_ws_redraw(ws); }
    else if (err) msgbox(NULL, "MusicFire Matchbox", err);
}
static void jd_print(mm_ws *ws)
{
    mm_printdlg *pd = mm_jcdlg_printer(g_jd);
    const char *printer = mm_printdlg_printer(pd);
    if (!printer) { modal_close(ws); child_msg(ws, "MusicFire Matchbox", "No printer is selected."); return; }
    char pname[256], media[128];
    snprintf(pname, sizeof pname, "%s", printer);
    snprintf(media, sizeof media, "%s", mm_printdlg_media(pd));
    mm_jcdlg_save(g_jd);
    mm_printdoc *doc = mm_print_jewel(mm_jcdlg_build(g_jd));
    modal_close(ws);
    if (!doc) { child_msg(ws, "MusicFire Matchbox", "The print job could not be created."); return; }
    char tmp[] = "/tmp/mfmb-insert-XXXXXX";
    int fd = mkstemp(tmp);
    if (fd < 0) { mm_print_free(doc); return; }
    close(fd);
    char err[1024] = "";
    int r1 = mm_print_pdf(doc, tmp, -1, -1, 300);
    mm_print_free(doc);
    if (r1 || mm_cups_submit_ex(pname, tmp, 1, "MusicFire Matchbox", media, "", 1, err, sizeof err))
        child_msg(ws, "MusicFire Matchbox", err[0] ? err : "The print job could not be created.");
    else {
        char ok[400];
        snprintf(ok, sizeof ok, "MusicFire Matchbox was sent to %s.", pname);
        child_msg(ws, "MusicFire Matchbox", ok);
    }
    unlink(tmp);
}
static void lib_print_dialog(mm_ws *ws, int what)
{
    modal_close_all(ws);
    g_pd = mm_printdlg_new(what);
    if (!g_pd) return;
    g_ext = mm_printdlg_dialog(g_pd);
    modal_show(ws);
}
static void cd_burn_event(void *u, mm_ws *ws);
static void cd_flags(mm_ws *ws, int f);
static void cd_beep(void)
{
    char p[600];
    const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(p, sizeof p, "%s/mfmb-beep.wav", rt && *rt ? rt : "/tmp");
    if (access(p, R_OK)) {
        FILE *f = fopen(p, "wb");
        if (!f) return;
        enum { R = 22050, N = R / 5 };
        unsigned char h[44] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\0\0\0\0\0\0\0\0\x02\0\x10\0data";
        uint32_t v;
        v = 36 + N * 2; memcpy(h + 4, &v, 4);
        v = R; memcpy(h + 24, &v, 4);
        v = R * 2; memcpy(h + 28, &v, 4);
        v = N * 2; memcpy(h + 40, &v, 4);
        fwrite(h, 1, 44, f);
        for (int i = 0; i < N; i++) {
            double env = i < 200 ? i / 200.0 : i > N - 200 ? (N - i) / 200.0 : 1;
            int16_t smp = (int16_t)(9000 * env * sin(2 * 3.14159265 * 880 * i / R));
            fwrite(&smp, 2, 1, f);
        }
        fclose(f);
    }
    mm_chime_play(p, mm_options_sound_device());
}
static void cd_open(mm_ws *ws)
{
    modal_close_all(ws);
    int n = g_mw ? g_mw->ntracks : 0;
    char **paths = calloc((size_t)n + 1, sizeof *paths), **names = calloc((size_t)n + 1, sizeof *names);
    for (int i = 0; i < n; i++) {
        mm_track *t = &g_mw->tracks[i];
        char b[700];
        if (t->artist[0]) snprintf(b, sizeof b, "\"%s\" by %s", t->title, t->artist);
        else snprintf(b, sizeof b, "\"%s\"", t->title);
        paths[i] = t->path; names[i] = strdup(b);
    }
    g_cdc = mm_cdc_new(paths, names, n);
    for (int i = 0; i < n; i++) free(names[i]);
    free(paths); free(names);
    if (!g_cdc) { fprintf(stderr, "mfmb: dialog 208 not available\n"); return; }
    g_ext = mm_cdc_dialog(g_cdc);
    modal_show(ws);
    if (mm_cdc_message(g_cdc)[0]) child_msg(ws, "MusicFire Matchbox", mm_cdc_message(g_cdc));
}
static void cd_walk(const char *dir, int depth)
{
    DIR *dd = depth < 16 ? opendir(dir) : NULL;
    struct dirent *e;
    while (dd && (e = readdir(dd))) {
        if (e->d_name[0] == '.') continue;
        char p[1400]; struct stat st;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (lstat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) cd_walk(p, depth + 1);
        else if (S_ISREG(st.st_mode) && mm_decoder_format_of(p)) mm_cdc_add(g_cdc, p, NULL);
    }
    if (dd) closedir(dd);
}
static void cd_add_paths(char **paths, int n)
{
    for (int i = 0; i < n; i++) {
        struct stat st;
        if (stat(paths[i], &st)) continue;
        if (S_ISDIR(st.st_mode)) { cd_walk(paths[i], 0); continue; }
        mm_fileinfo fi;
        char b[700] = "";
        if (!mm_tags_read(paths[i], &fi) && fi.t.title[0])
            snprintf(b, sizeof b, fi.t.artist[0] ? "\"%s\" by %s" : "\"%s\"", fi.t.title, fi.t.artist);
        mm_cdc_add(g_cdc, paths[i], b[0] ? b : NULL);
    }
}
static void jd_open(mm_ws *ws)
{
    const char *paths[999];
    int n = mm_cdc_checked(g_cdc, paths, 999);
    char art[2000] = "";
    if (mm_theme_file(g_theme, "mmart.bmp", art, sizeof art)) snprintf(art, sizeof art, "%s/Skins/%s/mmart.bmp", g_data, g_skin);
    mm_jcdlg *j = mm_jcdlg_new(paths, n, art);
    if (!j) { child_msg(ws, "MusicFire Matchbox", "The Print CD Insert dialog is not available."); return; }
    mm_ws_popup_close(ws, 0);
    mm_ws_win_close(ws, modal_win());
    g_jd = j;
    g_ext = mm_jcdlg_dialog(j);
    modal_show(ws);
}
static void cd_flags(mm_ws *ws, int f)
{
    if (f & MM_CDC_CLOSE) { modal_close(ws); mm_ws_redraw(ws); return; }
    if (f & MM_CDC_RESIZE) { int w, h; mm_dlg_size(mm_cdc_dialog(g_cdc), &w, &h); mm_ws_resize(ws, modal_win(), w, h); }
    if (f & MM_CDC_WATCH) mm_ws_slot_fd(ws, MM_WS_SLOT_BURN, mm_cdc_fd(g_cdc), cd_burn_event);
    if ((f & MM_CDC_DONE) && mm_cdc_beep(g_cdc)) cd_beep();
    if (f & MM_CDC_DONE) mm_ws_slot_fd(ws, MM_WS_SLOT_BURN, -1, NULL);
    if (f & MM_CDC_ASK_BLANK) {
        child_show(ws, NULL, mm_dlg_msgbox2("MusicFire Matchbox", mm_cdc_message(g_cdc), "OK", "Cancel"));
        g_yesno_id = -6;
        return;
    }
    if (f & MM_CDC_MESSAGE) { child_msg(ws, "MusicFire Matchbox", mm_cdc_message(g_cdc)); return; }
    if (f & MM_CDC_ADD_SONG) { child_modal(ws, 106); return; }
    if (f & MM_CDC_PICK_DIR) { child_modal(ws, 244); return; }
    if (f & MM_CDC_PRINT_INSERT) { jd_open(ws); return; }
    if (f & MM_CDC_HELP) { gs_open(ws, 1); if (mm_welcome_open(&g_gs, "Create_Music_CDs.htm")) mm_ws_redraw_win(ws, MM_WS_WELCOME_WIN); return; }
    if (f) mm_ws_redraw(ws), mm_ws_popup_redraw(ws);
}
static void cd_burn_event(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_cdc) { mm_ws_slot_fd(ws, MM_WS_SLOT_BURN, -1, NULL); return; }
    int f = mm_cdc_poll(g_cdc);
    if (!f) return;
    if (g_child && (f & MM_CDC_MESSAGE)) modal_close(ws);
    cd_flags(ws, f);
}
static int cd_modal_result(mm_ws *ws, int res)
{
    if (!g_cdc) return 0;
    mm_dlg *cd = mm_cdc_dialog(g_cdc);
    int done = !!(res & (MM_DLGR_OK | MM_DLGR_CANCEL));
    if (g_child && g_pext == cd) {
        if (g_msg && g_yesno_id == -6) {
            if (!done) return 1;
            int ok = !!(res & MM_DLGR_OK);
            g_yesno_id = 0;
            modal_close(ws);
            if (ok) cd_flags(ws, mm_cdc_start(g_cdc));
            mm_ws_redraw(ws);
            return 1;
        }
        if (g_modal && mm_modal_id(g_modal) == 106 && done) {
            if (res & MM_DLGR_OK) {
                mm_modal_ok(g_modal);
                char **p; int rec;
                int n = mm_modal_paths(g_modal, &p, &rec);
                cd_add_paths(p, n);
            }
            modal_close(ws);
            mm_ws_redraw(ws);
            return 1;
        }
        if (g_modal && mm_modal_id(g_modal) == 244 && done) {
            char dir[1100] = "";
            if (res & MM_DLGR_OK) { mm_modal_ok(g_modal); snprintf(dir, sizeof dir, "%s", mm_modal_dir(g_modal)); }
            modal_close(ws);
            if (dir[0]) mm_cdc_set_tmpdir(g_cdc, dir);
            mm_ws_redraw(ws);
            return 1;
        }
        return 0;
    }
    if (g_ext != cd || g_child) return 0;
    cd_flags(ws, mm_cdc_event(g_cdc, res));
    return 1;
}
static int g_dd_kid;
static void dd_flags(mm_ws *ws, int f);
static void dd_event(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_dd) { mm_ws_slot_fd(ws, MM_WS_SLOT_PORTDEV, -1, NULL); return; }
    int f = mm_devdlg_poll(g_dd);
    if (!f) return;
    if (g_child && (f & MM_DD_MESSAGE)) { modal_close(ws); g_dd_kid = 0; }
    dd_flags(ws, f);
}
static void dd_flags(mm_ws *ws, int f)
{
    if (f & MM_DD_CLOSE) { modal_close(ws); mm_ws_redraw(ws); return; }
    if (f & MM_DD_WATCH) mm_ws_slot_fd(ws, MM_WS_SLOT_PORTDEV, mm_devdlg_fd(g_dd), dd_event);
    if (f & MM_DD_DONE) mm_ws_slot_fd(ws, MM_WS_SLOT_PORTDEV, -1, NULL);
    if (f & MM_DD_ASK) {
        g_dd_kid = 1;
        child_show(ws, NULL, mm_dlg_msgbox2(mm_devdlg_title(g_dd), mm_devdlg_text(g_dd), "OK", "Cancel"));
        return;
    }
    if (f & MM_DD_MESSAGE) { g_dd_kid = 3; child_msg(ws, mm_devdlg_title(g_dd), mm_devdlg_text(g_dd)); return; }
    if (f & MM_DD_NEW_FOLDER) {
        mm_dlg *d = mm_dlg_new(207);
        if (d) { g_dd_kid = 2; child_show(ws, NULL, d); }
        return;
    }
    if (f) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
}
static int dd_modal_result(mm_ws *ws, int res)
{
    if (!g_dd) return 0;
    mm_dlg *dd = mm_devdlg_dialog(g_dd);
    int done = !!(res & (MM_DLGR_OK | MM_DLGR_CANCEL)), ok = !!(res & MM_DLGR_OK);
    if (g_child && g_pext == dd) {
        if (!done) return g_dd_kid == 2 ? 0 : 1;
        int kid = g_dd_kid;
        g_dd_kid = 0;
        char name[256] = "";
        if (kid == 2 && ok && g_msg) snprintf(name, sizeof name, "%s", mm_dlg_text(g_msg, 0, 1020));
        modal_close(ws);
        if (kid == 1) dd_flags(ws, mm_devdlg_answer(g_dd, ok));
        else if (kid == 2 && name[0]) dd_flags(ws, mm_devdlg_mkdir(g_dd, name));
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_ext != dd || g_child) return 0;
    dd_flags(ws, mm_devdlg_event(g_dd, res));
    return 1;
}
static void dd_open(mm_ws *ws, int iface)
{
    modal_close_all(ws);
    int n = g_mw ? g_mw->ntracks : 0;
    if (n <= 0) { child_msg(ws, "MusicFire Matchbox", "No songs in playlist!"); return; }
    char **paths = calloc((size_t)n, sizeof *paths), **names = calloc((size_t)n, sizeof *names);
    mm_pd_meta *meta = calloc((size_t)n, sizeof *meta);
    int k = 0;
    for (int i = 0; paths && names && meta && i < n; i++) {
        mm_track *t = &g_mw->tracks[i];
        if (!t->path[0] || strstr(t->path, "://")) continue;
        mm_fileinfo fi;
        mm_pd_meta *m = &meta[k];
        if (!mm_tags_read(t->path, &fi)) {
            snprintf(m->title, sizeof m->title, "%s", fi.t.title);
            snprintf(m->artist, sizeof m->artist, "%s", fi.t.artist);
            snprintf(m->album, sizeof m->album, "%s", fi.t.album);
            snprintf(m->genre, sizeof m->genre, "%s", fi.t.genre);
            m->track = fi.t.track; m->year = fi.t.year; m->secs = fi.ms / 1000; m->kbps = fi.kbps;
        }
        if (!m->title[0]) snprintf(m->title, sizeof m->title, "%s", t->title);
        if (!m->artist[0]) snprintf(m->artist, sizeof m->artist, "%s", t->artist);
        if (!m->kbps) m->kbps = t->kbps;
        char b[600];
        if (t->artist[0]) snprintf(b, sizeof b, "%s - %s", t->artist, t->title);
        else snprintf(b, sizeof b, "%s", t->title);
        paths[k] = t->path; names[k] = strdup(b);
        k++;
    }
    g_dd = k ? mm_devdlg_new(iface, paths, names, meta, k) : NULL;
    for (int i = 0; names && i < k; i++) free(names[i]);
    free(paths); free(names); free(meta);
    if (!g_dd) { if (!k) child_msg(ws, "MusicFire Matchbox", "No songs in playlist!"); else fprintf(stderr, "mfmb: dialog 206 not available\n"); return; }
    g_ext = mm_devdlg_dialog(g_dd);
    modal_show(ws);
    dd_flags(ws, mm_devdlg_opened(g_dd));
}
static void adj_open(mm_ws *ws)
{
    modal_close_all(ws);
    int n = g_lib ? g_lib->n : 0;
    mm_adj_track *t = calloc((size_t)n + 1, sizeof *t);
    if (!t) return;
    int k = 0;
    for (int i = 0; i < n; i++) {
        const mm_libtrack *l = &g_lib->t[i];
        if (l->cd) continue;
        mm_adj_track *a = &t[k++];
        a->path = l->path; a->ms = l->ms;
        a->v[MM_ADJ_ALBUM] = l->tag.album; a->v[MM_ADJ_ARTIST] = l->tag.artist; a->v[MM_ADJ_GENRE] = l->tag.genre;
        a->v[MM_ADJ_TEMPO] = l->tag.tempo; a->v[MM_ADJ_MOOD] = l->tag.mood; a->v[MM_ADJ_SITUATION] = l->tag.situation;
        a->v[MM_ADJ_PREFERENCE] = l->tag.pref;
    }
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    g_adj = mm_adjdlg_new(t, k, (unsigned)ts.tv_sec ^ (unsigned)ts.tv_nsec ^ (unsigned)getpid());
    free(t);
    if (!g_adj) { fprintf(stderr, "mfmb: dialog 134 not available\n"); return; }
    g_ext = mm_adjdlg_dialog(g_adj);
    modal_show(ws);
}
static void adj_done(mm_ws *ws)
{
    const char *const *paths;
    int n = mm_adjdlg_result(g_adj, &paths);
    char **copy = calloc((size_t)n + 1, sizeof *copy);
    char summary[200];
    snprintf(summary, sizeof summary, "%s", mm_adjdlg_summary(g_adj));
    for (int i = 0; copy && i < n; i++) copy[i] = strdup(paths[i]);
    modal_close(ws);
    for (int i = 0; copy && g_mw && i < n; i++) {
        if (!copy[i] || access(copy[i], F_OK)) continue;
        int li = g_lib ? mm_lib_find(g_lib, copy[i]) : -1;
        const mm_libtrack *t = li >= 0 ? &g_lib->t[li] : NULL;
        mm_mainwnd_add_track(g_mw, copy[i], t && t->tag.title[0] ? t->tag.title : NULL, t ? t->tag.artist : "", t ? t->ms : 0, t ? t->kbps : 0);
    }
    for (int i = 0; copy && i < n; i++) free(copy[i]);
    free(copy);
    child_msg(ws, "MusicFire Matchbox", summary);
    mm_ws_redraw(ws);
}
static int adj_modal_result(mm_ws *ws, int res)
{
    if (!g_adj) return 0;
    mm_dlg *ad = mm_adjdlg_dialog(g_adj);
    if (g_child && g_pext == ad) {
        if (res & (MM_DLGR_OK | MM_DLGR_CANCEL)) { modal_close(ws); mm_ws_redraw(ws); }
        return 1;
    }
    if (g_ext != ad || g_child) return 0;
    int f = mm_adjdlg_event(g_adj, res);
    if (f & MM_ADJ_CANCEL) { modal_close(ws); mm_ws_redraw(ws); return 1; }
    if (f & MM_ADJ_DONE) { adj_done(ws); return 1; }
    if (f & MM_ADJ_MESSAGE) child_msg(ws, "MusicFire Matchbox", mm_adjdlg_message(g_adj));
    else if (f & MM_ADJ_REDRAW) mm_ws_redraw(ws);
    return 1;
}
static void te_written(void *u, const char *path);
static int stg_writer(void *u, const char *path, const mm_st_file *v, unsigned fields, char *err, size_t errn)
{
    (void)u;
    if (mm_stag_write(path, v, fields, mm_opt_int(130, 1217), mm_opt_int(130, 1216), err, errn)) return -1;
    te_written(NULL, path);
    lib_changed(g_ws);
    return 0;
}
static void stg_event(void *u, mm_ws *ws)
{
    (void)u;
    if (!g_stg) { mm_ws_slot_fd(ws, MM_WS_SLOT_STAG, -1, NULL); return; }
    if (mm_stagdlg_poll(g_stg) & MM_STG_REDRAW) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
}
static void stg_open(mm_ws *ws)
{
    if (!g_lib) return;
    int *sel = malloc((size_t)(g_lib->n + 1) * sizeof *sel);
    int n = sel ? mm_libgrid_selected(&g_lg, sel, g_lib->n) : 0;
    mm_st_file *f = calloc((size_t)n + 1, sizeof *f);
    int k = 0;
    for (int i = 0; f && i < n; i++) {
        const mm_libtrack *t = &g_lib->t[sel[i]];
        if (t->cd) continue;
        mm_fileinfo fi;
        if (mm_tags_read(t->path, &fi)) continue;
        mm_st_file *x = &f[k++];
        snprintf(x->path, sizeof x->path, "%s", t->path);
        snprintf(x->title, sizeof x->title, "%s", fi.t.title);
        snprintf(x->artist, sizeof x->artist, "%s", fi.t.artist);
        snprintf(x->album, sizeof x->album, "%s", fi.t.album);
        snprintf(x->genre, sizeof x->genre, "%s", fi.t.genre);
        x->track = fi.t.track; x->year = fi.t.year; x->ms = t->ms;
    }
    free(sel);
    if (!k) { free(f); child_msg(ws, "MusicFire Matchbox", "Select the tracks to look up in the Music Library first."); return; }
    modal_close_all(ws);
    g_stg = mm_stagdlg_new(f, k, "https://musicbrainz.org/ws/2", stg_writer, NULL);
    free(f);
    if (!g_stg) { fprintf(stderr, "mfmb: dialog 9200 not available\n"); return; }
    char ua[400];
    mm_art_make_user_agent(art_contact(), ua, sizeof ua);
    mm_mbs_set_user_agent(ua);
    g_ext = mm_stagdlg_dialog(g_stg);
    mm_ws_slot_fd(ws, MM_WS_SLOT_STAG, mm_stagdlg_fd(g_stg), stg_event);
    modal_show(ws);
}
static int stg_modal_result(mm_ws *ws, int res)
{
    if (!g_stg) return 0;
    mm_dlg *sd = mm_stagdlg_dialog(g_stg);
    if (g_child && g_pext == sd) {
        if (res & (MM_DLGR_OK | MM_DLGR_CANCEL)) { modal_close(ws); mm_ws_redraw(ws); }
        return 1;
    }
    if (g_ext != sd || g_child) return 0;
    int f = mm_stagdlg_event(g_stg, res);
    if (f & MM_STG_CLOSE) { modal_close(ws); mm_ws_redraw(ws); return 1; }
    if (f & MM_STG_MESSAGE) child_msg(ws, "Super Tagging", mm_stagdlg_message(g_stg));
    else if (f & MM_STG_REDRAW) mm_ws_redraw(ws);
    return 1;
}
static mm_radiodir *g_rd;
static mm_radiopage g_rp;
static int g_rp_init;
static unsigned g_rd_list, g_rd_pop, g_rd_logo, g_rd_np_logo, g_radio_gen, g_radio_meta;
static int g_rd_limit = 100;
static mm_radio_row *g_rhist; static mm_rstation *g_rhist_st; static int g_nrhist;
static char g_rsearch_last[160];
static void url_add(char *u, size_t n, const char *s);
static void radio_mine(void)
{
    free(g_rp.mine);
    g_rp.mine = NULL; g_rp.nmine = mm_rstore_count();
    if (g_rp.nmine) {
        g_rp.mine = malloc((size_t)g_rp.nmine * sizeof *g_rp.mine);
        if (g_rp.mine) for (int i = 0; i < g_rp.nmine; i++) g_rp.mine[i] = *mm_rstore_get(i);
        else g_rp.nmine = 0;
    }
}
static void radio_event(void *u, mm_ws *ws);
static int radio_start(void)
{
    if (g_rp_init) return g_rd != NULL;
    g_rp_init = 1;
    char dir[700];
    snprintf(dir, sizeof dir, "%s/HTML_HELP", g_data);
    mm_radiopage_init(&g_rp, dir);
    g_rp.low = mm_settings_get_int("Radio", "Bandwidth", 1) == 0;
    radio_mine();
    const char *x = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(dir, sizeof dir, "%s/mfmb/radio", x);
    else snprintf(dir, sizeof dir, "%s/.cache/mfmb/radio", h ? h : ".");
    g_rd = mm_radiodir_new(dir, MMJB_PRODUCT "/" MMJB_VERSION);
    if (g_rd && g_ws) mm_ws_slot_fd(g_ws, MM_WS_SLOT_RADIO, mm_radiodir_fd(g_rd), radio_event);
    return g_rd != NULL;
}
static int radio_kbps(void) { return g_rp.low ? 64 : 0; }
static void radio_load(int more)
{
    if (!radio_start()) return;
    mm_rview *v = &g_rp.v;
    g_rp.status[0] = 0;
    if (v->view == MM_RV_HOME) {
        g_rp.loading = 1;
        g_rd_pop = mm_radiodir_ask(g_rd, MM_RB_TOP, "", radio_kbps(), 0, 18);
        return;
    }
    if (v->view == MM_RV_BROWSE) { g_rp.loading = 0; return; }
    if (v->view == MM_RV_DETAIL) {
        mm_radiopage_set_detail_logo(&g_rp, NULL);
        if (g_rp.detail.favicon[0]) g_rd_logo = mm_radiodir_ask(g_rd, MM_RB_LOGO, g_rp.detail.favicon, 0, 0, 0);
        return;
    }
    if (more) v->offset = g_rp.nst; else v->offset = 0;
    g_rp.loading = 1;
    g_rd_list = mm_radiodir_ask(g_rd, v->kind, v->arg, radio_kbps(), v->offset, v->view == MM_RV_FACETS ? 300 : g_rd_limit);
}
static void radio_open_view(int view, int kind, const char *arg, const char *title)
{
    mm_rview v; memset(&v, 0, sizeof v);
    v.view = view; v.kind = kind;
    snprintf(v.arg, sizeof v.arg, "%s", arg ? arg : "");
    snprintf(v.title, sizeof v.title, "%s", title ? title : "");
    if (g_rd) mm_radiodir_drop(g_rd);
    mm_radiopage_go(&g_rp, &v);
    if (view == MM_RV_LIST || view == MM_RV_FACETS) { free(g_rp.st); g_rp.st = NULL; g_rp.nst = 0; g_rp.more = 0; free(g_rp.fa); g_rp.fa = NULL; g_rp.nfa = 0; }
    radio_load(0);
}
static void radio_event(void *u, mm_ws *ws)
{
    (void)u;
    mm_rresult *r;
    int redraw = 0;
    while (g_rd && (r = mm_radiodir_take(g_rd))) {
        if (r->id == g_rd_pop) { mm_radiopage_set_popular(&g_rp, r); redraw = 1; }
        else if (r->id == g_rd_list) { mm_radiopage_set_list(&g_rp, r, g_rp.v.view == MM_RV_FACETS ? 0 : g_rd_limit); redraw = 1; }
        else if (r->id == g_rd_logo && r->kind == MM_RB_LOGO) { if (!r->err) { mm_radiopage_set_detail_logo(&g_rp, r->path); redraw = 1; } }
        else if (r->id == g_rd_np_logo && r->kind == MM_RB_LOGO && g_radio) {
            mm_canvas img;
            if (!r->err && mm_image_load(r->path, &img) == 0) { mm_media_set_art(&g_media, &img, g_rp.now.name); redraw = 1; }
        }
        mm_rresult_free(r);
    }
    if (redraw && ws) mm_ws_redraw(ws);
}
static void radio_split(const char *title, char *artist, size_t an, char *song, size_t sn)
{
    const char *d = strstr(title, " - ");
    if (d) { snprintf(artist, an, "%.*s", (int)(d - title), title); snprintf(song, sn, "%s", d + 3); }
    else { artist[0] = 0; snprintf(song, sn, "%s", title); }
}
static void radio_history(const char *title)
{
    if (!title[0]) return;
    mm_radio_row rw; memset(&rw, 0, sizeof rw);
    radio_split(title, rw.artist, sizeof rw.artist, rw.title, sizeof rw.title);
    snprintf(rw.station, sizeof rw.station, "%s", g_rp.now.name);
    time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
    strftime(rw.when, sizeof rw.when, "%H:%M", &tm);
    if (g_nrhist && !strcmp(g_rhist[g_nrhist - 1].title, rw.title) && !strcmp(g_rhist[g_nrhist - 1].artist, rw.artist) && !strcmp(g_rhist_st[g_nrhist - 1].uuid, g_rp.now.uuid)) return;
    if (g_nrhist >= 200) {
        memmove(g_rhist, g_rhist + 1, (size_t)(g_nrhist - 1) * sizeof *g_rhist);
        memmove(g_rhist_st, g_rhist_st + 1, (size_t)(g_nrhist - 1) * sizeof *g_rhist_st);
        g_nrhist--;
        if (g_mw && g_mw->radio_sel >= 0) g_mw->radio_sel--;
    }
    mm_radio_row *n = realloc(g_rhist, (size_t)(g_nrhist + 1) * sizeof *n);
    if (!n) return;
    g_rhist = n;
    mm_rstation *s = realloc(g_rhist_st, (size_t)(g_nrhist + 1) * sizeof *s);
    if (!s) return;
    g_rhist_st = s;
    g_rhist_st[g_nrhist] = g_rp.now;
    g_rhist[g_nrhist++] = rw;
    if (g_mw) { g_mw->radio_rows = g_rhist; g_mw->nradio_rows = g_nrhist; }
}
static void radio_tick(mm_ws *ws)
{
    char name[256], title[sizeof g_rp.track];
    unsigned g = mm_audio_stream_meta(g_audio, name, sizeof name, title, sizeof title);
    if (!g || g == g_radio_meta) return;
    g_radio_meta = g;
    snprintf(g_rp.track, sizeof g_rp.track, "%s", title);
    radio_history(title);
    char artist[256], song[256];
    radio_split(title, artist, sizeof artist, song, sizeof song);
    if (g_mw) mm_mainwnd_preview_started(g_mw, song, artist[0] ? artist : g_rp.now.name, g_radio_kbps);
    mm_ws_redraw(ws);
}
static void radio_off(void)
{
    if (!g_radio) return;
    g_radio = 0; g_radio_gen = 0;
    g_rp.playing = g_rp.connecting = 0;
}
static void radio_play(mm_ws *ws, const mm_rstation *s)
{
    if (!g_audio || !g_mw || !s->url[0]) return;
    if (g_mw->playing || g_preview || g_radio) do_audio(g_mw, ws, MM_AUD_STOP, 0);
    g_preview = 0;
    g_rp.now = *s;
    g_rp.track[0] = 0;
    g_rp.failed = 0;
    g_radio_meta = 0;
    g_radio_kbps = s->bitrate;
    unsigned g = mm_audio_open_async(g_audio, s->url);
    if (!g) { g_rp.failed = 1; mm_ws_redraw(ws); return; }
    g_radio = 1; g_radio_gen = g;
    g_rp.connecting = 1; g_rp.playing = 0;
    mm_settings_set_str("Radio", "LastStation", s->uuid);
    if (g_rd && !mm_rstore_is_own(s)) mm_radiodir_ask(g_rd, MM_RB_CLICK, s->uuid, 0, 0, 0);
    mm_mainwnd_preview_started(g_mw, s->name, "", s->bitrate);
    g_mw->playing = 0;
    mm_ws_redraw(ws);
}
static int radio_opened(mm_ws *ws)
{
    if (!g_radio || !g_radio_gen) return 0;
    mm_audio_info in;
    int r = mm_audio_open_result(g_audio, g_radio_gen, &in);
    if (r == -2) return 1;
    g_rp.connecting = 0;
    if (r) {
        g_radio = 0; g_rp.failed = 1;
        fprintf(stderr, "mfmb: %s\n", mm_audio_error(g_audio));
        if (g_mw) mm_mainwnd_track_stopped(g_mw);
        mm_ws_redraw(ws);
        return 1;
    }
    if (in.kbps > 0) g_radio_kbps = in.kbps;
    dsp_track(ws, in.rate, in.channels);
    audio_volume(g_mw->volume);
    mm_audio_play(g_audio);
    g_rp.playing = 1;
    mm_mainwnd_preview_started(g_mw, g_rp.now.name, "", g_radio_kbps);
    mm_media_set_art(&g_media, NULL, g_rp.now.name);
    if (g_rd && g_rp.now.favicon[0]) g_rd_np_logo = mm_radiodir_ask(g_rd, MM_RB_LOGO, g_rp.now.favicon, 0, 0, 0);
    mm_ws_set_aux_timer(ws, 500, audio_tick);
    mm_ws_redraw(ws);
    return 1;
}
static void radio_ended(mm_ws *ws, int error)
{
    radio_off();
    g_rp.failed = error;
    if (error) fprintf(stderr, "mfmb: the station stopped: %s\n", mm_audio_error(g_audio));
    mm_audio_stop(g_audio);
    if (g_mw) mm_mainwnd_track_stopped(g_mw);
    mm_ws_set_aux_timer(ws, 0, NULL);
    mm_ws_redraw(ws);
}
static void radio_send(mm_ws *ws, const mm_rstation *s)
{
    FILE *f = popen("xdg-mime query default x-scheme-handler/mailto 2>/dev/null", "r");
    char h[256] = "";
    if (f) { if (!fgets(h, sizeof h, f)) h[0] = 0; pclose(f); }
    if (!h[0] || h[0] == '\n') {
        child_msg(ws, "Send To Friend", "No e-mail program is set up to send mail.\nChoose a default e-mail application in your desktop's settings, then try again.");
        return;
    }
    char subj[300], body[2600], u[8000] = "mailto:?subject=";
    snprintf(subj, sizeof subj, "A radio station for you: %s", s->name);
    snprintf(body, sizeof body, "I thought you would like this radio station:\n\n%s\n\nListen: %s\n%s%s%s\nFound with MusicFire Matchbox in the Radio Browser directory.\n",
             s->name, s->url, s->homepage[0] ? "Homepage: " : "", s->homepage, s->homepage[0] ? "\n" : "");
    url_add(u, sizeof u, subj);
    snprintf(u + strlen(u), sizeof u - strlen(u), "&body=");
    url_add(u, sizeof u, body);
    open_url(u);
}
static void radio_mgr_open(mm_ws *ws, int sel, int new_one)
{
    if (g_modal || g_msg || g_ext) return;
    g_rmgr = mm_radiomgr_new(sel, new_one);
    if (!g_rmgr) return;
    g_ext = mm_radiomgr_dialog(g_rmgr);
    modal_show(ws);
}
static void radio_search_open(mm_ws *ws)
{
    if (g_modal || g_msg || g_ext) return;
    g_rsearch = mm_radiosearch_new(g_rsearch_last);
    if (!g_rsearch) return;
    g_ext = g_rsearch;
    modal_show(ws);
}
static int radio_modal_result(mm_ws *ws, int res)
{
    if (g_rmgr && g_ext == mm_radiomgr_dialog(g_rmgr) && !g_child) {
        int r = mm_radiomgr_event(g_rmgr, res);
        if (r & MM_RM_CHANGED) radio_mine();
        if (r & MM_RM_PLAY) { int i = mm_radiomgr_play_index(g_rmgr); const mm_rstation *s = mm_rstore_get(i); if (s) { mm_rstation c = *s; radio_play(ws, &c); } }
        if (r & MM_RM_CLOSE) { modal_close(ws); radio_mine(); }
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_rsearch && g_ext == g_rsearch && !g_child) {
        if (!(res & (MM_DLGR_OK | MM_DLGR_CANCEL))) return 0;
        char q[160] = "";
        if (res & MM_DLGR_OK) { const char *s = mm_dlg_text(g_rsearch, 0, 9431); snprintf(q, sizeof q, "%s", s ? s : ""); }
        modal_close(ws);
        if (q[0]) {
            snprintf(g_rsearch_last, sizeof g_rsearch_last, "%s", q);
            char title[220]; snprintf(title, sizeof title, "Search: %s", q);
            radio_open_view(MM_RV_LIST, MM_RB_SEARCH, q, title);
        }
        mm_ws_redraw(ws);
        return 1;
    }
    return 0;
}
static void radio_draw(mm_canvas *c, mm_rect r)
{
    if (!radio_start()) { mm_fill(c, r, mm_rgb(251, 251, 251)); return; }
    static int asked;
    if (!asked) { asked = 1; radio_load(0); }
    mm_radiopage_render(&g_rp, g_theme, c, r);
}
static int radio_pointer(int kind, int x, int y, int wheel)
{
    if (!g_rp_init) return 0;
    int a = mm_radiopage_pointer(&g_rp, kind, x, y, wheel);
    mm_ws *ws = g_ws;
    switch (a) {
    case MM_RP_NONE: return 0;
    case MM_RP_REDRAW: return 1;
    case MM_RP_PLAY: radio_play(ws, &g_rp.act_st); return 1;
    case MM_RP_PLAY_CURRENT:
        if (g_radio) do_audio(g_mw, ws, MM_AUD_STOP, 0);
        else if (g_rp.now.uuid[0]) { mm_rstation s = g_rp.now; radio_play(ws, &s); }
        else if (g_rp.npop) radio_play(ws, &g_rp.pop[0]);
        return 1;
    case MM_RP_SEND: radio_send(ws, &g_rp.act_st); return 1;
    case MM_RP_SAVE: {
        int r = mm_rstore_add(&g_rp.act_st);
        radio_mine();
        if (r < 0) child_msg(ws, "Save Station", "The station could not be saved.");
        else if (r == 0) child_msg(ws, "Save Station", "This station is in your Custom Stations already.");
        return 1;
    }
    case MM_RP_EDIT: radio_mgr_open(ws, -1, 0); return 1;
    case MM_RP_EDIT_ONE: radio_mgr_open(ws, g_rp.act_index, 0); return 1;
    case MM_RP_CREATE: radio_mgr_open(ws, -1, 1); return 1;
    case MM_RP_SEARCH: radio_search_open(ws); return 1;
    case MM_RP_OPEN:
        if (g_rp.act_view == MM_RV_DETAIL) {
            g_rp.detail = g_rp.act_st;
            radio_open_view(MM_RV_DETAIL, -1, g_rp.act_st.uuid, g_rp.act_st.name);
        } else radio_open_view(g_rp.act_view, g_rp.act_kind, g_rp.act_arg, g_rp.act_title);
        return 1;
    case MM_RP_MORE: radio_load(1); return 1;
    case MM_RP_BANDWIDTH:
        mm_settings_set_int("Radio", "Bandwidth", g_rp.low ? 0 : 1);
        if (g_rp.v.view == MM_RV_HOME || g_rp.v.view == MM_RV_LIST) radio_load(0);
        return 1;
    case MM_RP_HOMEPAGE: open_url(g_rp.act_st.homepage); return 1;
    case MM_RP_NO_STATION: child_msg(ws, "MusicFire Matchbox", "Play a station, or open a station's Details, first."); return 1;
    }
    return 1;
}
static void radio_cmd(mm_ws *ws, int cmd)
{
    if (!radio_start()) return;
    switch (cmd) {
    case MM_CMD_RADIO_BACK: if (mm_radiopage_back(&g_rp)) radio_load(0); break;
    case MM_CMD_RADIO_NEXT: if (mm_radiopage_next(&g_rp)) radio_load(0); break;
    case MM_CMD_RADIO_STOP: mm_radiodir_drop(g_rd); g_rd_list = g_rd_pop = 0; g_rp.loading = 0; break;
    case MM_CMD_RADIO_REFRESH: radio_load(0); break;
    case MM_CMD_RADIO_HOME: {
        mm_rview v; memset(&v, 0, sizeof v);
        v.view = MM_RV_HOME; snprintf(v.title, sizeof v.title, "Popular Stations");
        mm_radiopage_go(&g_rp, &v);
        radio_load(0);
        break;
    }
    case MM_CMD_RADIO_BUYCD: {
        char artist[256] = "", song[256] = "", u[1400] = "https://www.discogs.com/search?q=";
        if (!g_radio || !g_rp.track[0]) { open_url("https://www.discogs.com/"); break; }
        radio_split(g_rp.track, artist, sizeof artist, song, sizeof song);
        char q[520]; snprintf(q, sizeof q, "%s%s%s", artist, artist[0] ? " " : "", song);
        url_add(u, sizeof u, q);
        snprintf(u + strlen(u), sizeof u - strlen(u), "&type=release");
        open_url(u);
        break;
    }
    }
    mm_ws_redraw(ws);
}
static int lib_modal_result(mm_ws *ws, int res)
{
    mm_dlg *d = modal_dlg();
    int pg = 0, id = 0;
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) mm_dlg_last_command(d, &pg, &id);
    if (vis_modal_result(ws, res)) return 1;
    if (radio_modal_result(ws, res)) return 1;
    if (cd_modal_result(ws, res)) return 1;
    if (dd_modal_result(ws, res)) return 1;
    if (adj_modal_result(ws, res)) return 1;
    if (stg_modal_result(ws, res)) return 1;
    if (g_msg && !g_child && (g_ask == ASK_CUPS_START || g_ask == ASK_CUPS_PRINTER)) {
        int pg2, id2;
        mm_dlg_last_command(d, &pg2, &id2);
        int yes = (res & MM_DLGR_OK) || ((res & MM_DLGR_COMMAND) && id2 == 6);
        int no = (res & MM_DLGR_CANCEL) || ((res & MM_DLGR_COMMAND) && id2 == 7);
        if (!yes && !no) return 0;
        int ask = g_ask;
        g_ask = 0;
        modal_close(ws);
        cups_answer(ws, ask, yes);
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_msg && !g_child && (g_ask == ASK_MB_DONATE || g_ask == ASK_MB_SUPPORT || g_ask == ASK_MB_CLEAR)) {
        int pg2, id2 = 0;
        if (res & MM_DLGR_COMMAND) mm_dlg_last_command(d, &pg2, &id2);
        if (!(res & (MM_DLGR_OK | MM_DLGR_CANCEL | MM_DLGR_COMMAND))) return 0;
        if ((res & MM_DLGR_COMMAND) && id2 == MM_DLG_MSGBOX_CHECK && !(res & (MM_DLGR_OK | MM_DLGR_CANCEL))) return 1;
        int ask = g_ask;
        g_ask = 0;
        if (ask == ASK_MB_DONATE && !mm_dlg_check(d, 0, MM_DLG_MSGBOX_CHECK)) { mm_settings_set_int("Online", "HideSupportNote", 1); mm_settings_save(); }
        modal_close(ws);
        mb_answer(ws, ask, (res & MM_DLGR_COMMAND) ? id2 : 0);
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_msg && g_child && g_ask) {
        int ask = g_ask;
        if (!(res & (MM_DLGR_OK | MM_DLGR_CANCEL | MM_DLGR_COMMAND))) return 0;
        g_ask = 0;
        modal_close(ws);
        if (ask == ASK_LOAD_ALBUM && g_te) te_result(ws, mm_tagedit_load_album(g_te, (res & MM_DLGR_OK) ? 1 : (res & MM_DLGR_CANCEL) ? -1 : 0));
        if (ask == ASK_RM_DONE) modal_close(ws);
        mm_ws_redraw(ws);
        return 1;
    }
    if (g_lpd && d == mm_lyrprov_dialog(g_lpd)) {
        int r = mm_lyrprov_event(g_lpd, res);
        if (r & MM_LP_CLOSE) { modal_close(ws); mm_ws_redraw(ws); return 1; }
        if (r) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
        return 1;
    }
    if (g_te && d == mm_tagedit_dialog(g_te)) { te_result(ws, mm_tagedit_event(g_te, res)); return 1; }
    if (g_jd && d == mm_jcdlg_dialog(g_jd)) {
        int r = mm_jcdlg_event(g_jd, res);
        if (r & MM_JD_CLOSE) { modal_close(ws); return 1; }
        if (r & MM_JD_PRINT) { jd_print(ws); return 1; }
        if (r & MM_JD_PREVIEW) { preview_open_doc(ws, mm_print_jewel(mm_jcdlg_build(g_jd))); return 1; }
        if (r & MM_JD_PROPS) {
            mm_modal *m = mm_modal_open(9140);
            if (m) { mm_printprops_init(mm_jcdlg_printer(g_jd), mm_modal_dialog(m)); child_show(ws, m, NULL); }
            mm_ws_redraw(ws);
            return 1;
        }
        if (r & MM_JD_BROWSE) {
            static const char *globs[] = { "*.jpg", "*.jpeg", "*.bmp", "*.JPG", "*.JPEG", "*.BMP", NULL };
            mm_portal_open_file("Open", "JPEG and Bitmap Files", globs, jd_picture, ws);
            portal_watch(ws);
        }
        if (r & MM_JD_MESSAGE) { child_msg(ws, "MusicFire Matchbox", mm_jcdlg_message(g_jd)); return 1; }
        if (r) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
        return 1;
    }
    if (g_pd && d == mm_printdlg_dialog(g_pd)) {
        int r = mm_printdlg_event(g_pd, res);
        if (r & MM_PD_CLOSE) { modal_close(ws); return 1; }
        if (r & MM_PD_PRINT) { pr_print(ws); return 1; }
        if (r & MM_PD_OPT_LIB) { mm_modal *m = child_modal(ws, 226); if (m) mm_printopts_init(mm_modal_dialog(m)); mm_ws_redraw(ws); return 1; }
        if (r & MM_PD_OPT_PL) { mm_modal *m = child_modal(ws, 229); if (m) mm_printpl_init(g_pd, mm_modal_dialog(m), NULL, 0); mm_ws_redraw(ws); return 1; }
        if (r & MM_PD_PREVIEW) { preview_open(ws); return 1; }
        if (r & MM_PD_PROPS) {
            mm_modal *m = mm_modal_open(9140);
            if (m) { mm_printprops_init(g_pd, mm_modal_dialog(m)); child_show(ws, m, NULL); }
            mm_ws_redraw(ws);
            return 1;
        }
        if (r) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); }
        return 1;
    }
    if (!g_modal) return 0;
    switch (mm_modal_id(g_modal)) {
    case 138:
        if (res & MM_DLGR_CANCEL) { rm_answer(ws, 1066); return 1; }
        if ((res & MM_DLGR_COMMAND) && (id == 1056 || id == 1067 || id == 1063 || id == 1066)) { rm_answer(ws, id); return 1; }
        return 0;
    case 172:
        if (res & MM_DLGR_OK) {
            g_rm.v1 = mm_dlg_check(d, 0, 1025); g_rm.v2 = mm_dlg_check(d, 0, 1027);
            if (!g_rm.v1 && !g_rm.v2) { child_msg(ws, "MusicFire Matchbox", "Please select which tag type you would like removed."); return 1; }
            g_rm.i = g_rm.done = 0; g_rm.skip_missing = g_rm.skip_ro = 0;
            rm_step(ws);
            mm_ws_redraw(ws);
            return 1;
        }
        if (res & MM_DLGR_CANCEL) { free_paths(g_rm.files, g_rm.n); g_rm.files = NULL; g_rm.n = 0; modal_close(ws); return 1; }
        return 0;
    case 226:
        if (res & MM_DLGR_OK) { mm_printopts_ok(d); modal_close(ws); return 1; }
        if (mm_printopts_event(d, res)) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); return 1; }
        return 0;
    case 9140:
        if (res & MM_DLGR_OK) { if (active_pd()) mm_printprops_ok(active_pd(), d); modal_close(ws); return 1; }
        if (res & MM_DLGR_CANCEL) { modal_close(ws); return 1; }
        if (mm_printprops_event(d, res)) { mm_ws_redraw(ws); mm_ws_popup_redraw(ws); return 1; }
        return 0;
    case 229:
        if (res & MM_DLGR_OK) { mm_printpl_ok(g_pd, d); modal_close(ws); return 1; }
        if (mm_printpl_event(d, res)) { mm_ws_redraw(ws); return 1; }
        return 0;
    case 298:
        if ((res & MM_DLGR_CHANGED) && id == 1373 && g_te) {
            const char **lines, **paths;
            int n = mm_tagedit_results(g_te, &lines, &paths), c = mm_dlg_list_current(d, 0, 1373);
            mm_dlg_set_text(d, 0, 1583, c >= 0 && c < n ? paths[c] : "");
            mm_ws_redraw(ws);
            return 1;
        }
        return 0;
    }
    return 0;
}
static int lib_command(mm_ws *ws, int cmd)
{
    if (!g_lib) return 0;
    switch (cmd) {
    case 39010: lib_to_playlist(ws, 1); return 1;
    case 32888: lib_to_playlist(ws, 0); return 1;
    case 32884: open_modal(ws, 106); return 1;
    case 33247:
        g_trackmark = !mm_settings_get_int("MainApp", "Trackmarking", 0);
        mm_settings_set_int("MainApp", "Trackmarking", g_trackmark);
        mm_settings_save();
        if (!g_trackmark) g_tm_since = 0;
        return 1;
    case 33202: case 33211: cd_open(ws); return 1;
    case 32877: {
        open_modal(ws, 137);
        if (g_modal && mm_modal_id(g_modal) == 137 && g_mw) {
            char **p = calloc((size_t)g_mw->ntracks + 1, sizeof *p);
            for (int i = 0; i < g_mw->ntracks; i++) p[i] = g_mw->tracks[i].path;
            mm_modal_set_export(g_modal, p, g_mw->ntracks);
            free(p);
            mm_ws_redraw(ws);
        }
        return 1;
    }
    case 32885: case 33238: {
        int one;
        if (mm_libgrid_selected(&g_lg, &one, 1) < 1) return 1;
        open_modal(ws, 171);
        return 1;
    }
    case 33254: case 32879: {
        static const char *const globs[] = { "*.ddf", "*.DDF", "*.mmd", "*.MMD", NULL };
        mm_portal_open_file("Open Music Library", "Music Library Files (*.ddf, *.mmd)", globs, lib_open_picked, ws);
        return 1;
    }
    case 32878:
        mm_portal_save_file("Please specify the name and location for your new library", "Music Library.ddf", NULL, lib_new_picked, ws);
        return 1;
    case 32880: {
        char dir[1100];
        snprintf(dir, sizeof dir, "%s", g_lib ? g_lib->file : "");
        char *sl = strrchr(dir, '/');
        if (sl) *sl = 0; else dir[0] = 0;
        mm_portal_save_file("Save Music Library", NULL, dir, lib_saveas_picked, ws);
        return 1;
    }
    case 32882: mm_portal_save_file("Export Music Library", NULL, NULL, lib_export_picked, ws); return 1;
    case 32883: {
        static const char *const globs[] = { "*.txt", "*.TXT", NULL };
        mm_portal_open_file("Import Music Library", "Text Files (*.txt)", globs, lib_import_picked, ws);
        return 1;
    }
    case 33246: open_modal(ws, 182); return 1;
    case 32881:
        yesno(ws, -2, "Are you sure you want to clear the current music library?");
        return 1;
    case 32919: mm_libgrid_select_all(&g_lg); mm_ws_redraw(ws); return 1;
    case 33225: mm_libgrid_expand_all(&g_lg, 1); mm_ws_redraw(ws); return 1;
    case 33226: mm_libgrid_expand_all(&g_lg, 0); mm_ws_redraw(ws); return 1;
    case 32889: dlg_open(ws, 130); return 1;
    case 32928: open_modal(ws, 176); return 1;
    case 32902: adj_open(ws); return 1;
    case 32798: open_modal(ws, 128); return 1;
    case 32797: case 32937:
        mm_modal_set_context(g_lib, g_data);
        mm_modal_open_start(cmd == 32797);
        open_modal(ws, 181);
        return 1;
    case 32886: lib_edit_tags(ws, 0); return 1;
    case 33245: lib_edit_tags(ws, 1); return 1;
    case 33258: lib_edit_tags(ws, 1); return 1;
    case 32917: art_copy(ws); return 1;
    case 32916: art_paste(ws); return 1;
    case 33239: case 32887: lib_preview(ws); return 1;
    case 32922: lib_remove_tag(ws); return 1;
    case 33240: print_command(ws, 0); return 1;
    case 33232: print_command(ws, 0); return 1;
    case 33242: print_command(ws, 1); return 1;
    case 33201: lib_properties(ws); return 1;
    }
    return 0;
}
static void add_path(void *u, const char *path, const char *title, int secs)
{
    struct addctx *a = u;
    if (strstr(path, "://")) {
        if (a->pl) {
            int k = mm_mainwnd_add_track(a->m, path, title && *title ? title : path, "", secs > 0 ? secs * 1000 : 0, 0);
            if (a->first < 0) a->first = k;
        }
        return;
    }
    char abs[4096];
    if (!realpath(path, abs)) snprintf(abs, sizeof abs, "%s", path);
    mm_fileinfo fi;
    if (mm_tags_read(abs, &fi)) { fprintf(stderr, "mfmb: cannot play %s\n", path); return; }
    if (a->lib && g_lib) { mm_lib_put(g_lib, abs, &fi, NULL); }
    if (a->pl) {
        int k = mm_mainwnd_add_track(a->m, abs, fi.t.title[0] ? fi.t.title : (title && *title ? title : NULL),
                                     fi.t.artist, fi.ms, fi.kbps);
        if (a->first < 0) a->first = k;
    }
}
static void handle_args(mm_mainwnd *m, mm_ws *ws, int n, char **args)
{
    struct addctx a = { m, -1, mm_opt_int(135, 1340), mm_opt_int(135, 1341) };
    if (!a.lib && !a.pl) a.pl = 1;
    int files = 0;
    for (int i = 0; i < n; i++) {
        const char *s = args[i];
        if (s[0] == '-') continue;
        const char *c = s[0] == '/' && !strchr(s + 1, '/') ? s + 1 : NULL;
        if (c) {
            mm_req r = { 0 };
            if (!strcasecmp(c, "TogglePlay")) {
                r = mm_mainwnd_button(m, m->playing ? MM_ACT_PAUSE : MM_ACT_PLAY);
            } else if (!strcasecmp(c, "NextTrack")) r = mm_mainwnd_button(m, MM_ACT_NEXT);
            else if (!strcasecmp(c, "PrevTrack")) r = mm_mainwnd_button(m, MM_ACT_PREV);
            else if (!strcasecmp(c, "Stop")) r = mm_mainwnd_button(m, MM_ACT_STOP);
            else continue;
            if (r.audio == MM_AUD_PLAY && r.first_play) arm_first_play();
            if (r.audio) do_audio(m, ws, r.audio, r.audio_arg);
            continue;
        }
        if (!m->playing && a.pl && m->play_list != MM_PL_FILES) mm_mainwnd_show_files(m);
        if (mm_plfile_read(s, add_path, &a) < 0) add_path(&a, s, NULL, -1);
        files++;
    }
    if (files && a.lib) lib_changed(ws);
    if (a.first >= 0 && ws && g_audio) {
        if (m->play_list != MM_PL_FILES) { if (m->playing) do_audio(m, ws, MM_AUD_STOP, 0); mm_mainwnd_show_files(m); }
        arm_first_play();
        do_audio(m, ws, MM_AUD_PLAY, a.first);
    }
    if (ws) mm_ws_redraw(ws);
}
static int g_ipc_fd = -1;
static void ipc_event(void *u, mm_ws *ws)
{
    (void)u;
    int n;
    char **a = mm_instance_accept(g_ipc_fd, &n);
    if (!a) return;
    handle_args(g_mw, ws, n, a);
    mm_instance_free_args(a);
}
static int skin_version_ok(mm_ws *ws, const char *name)
{
    char p[1500];
    double v = 1.0;
    snprintf(p, sizeof p, "%s/Skins/%s", g_data, name);
    mm_theme *th = mm_theme_load(p);
    if (th) {
        const char *tv = mm_ini_get(mm_theme_ini(th), "MMJB_Theme_Version", "ThemeVersion");
        if (tv) v = atof(tv);
        mm_theme_free(th);
    }
    if (v < 2.0 - 1e-9) {
        if (ws) child_msg(ws, "MusicFire Matchbox", "The skin you have selected was designed \nfor an older version of MusicFire Matchbox.\n\nPlease select another skin.");
        return 0;
    }
    if (v > 2.0 + 1e-9) {
        if (ws) child_msg(ws, "MusicFire Matchbox", "The skin you have selected was designed \nfor a newer version of MusicFire Matchbox.\n\nSelect another skin or choose 'Register'\nthen 'Update Software' to download the latest \nversion of MusicFire Matchbox.");
        return 0;
    }
    return 1;
}
static char *g_dlg_skins[128];
static int g_ndlg_skins;
static void change_skin_open(mm_ws *ws)
{
    for (int i = 0; i < g_ndlg_skins; i++) free(g_dlg_skins[i]);
    g_ndlg_skins = skin_list(g_dlg_skins, 128);
    char def[256];
    default_theme(g_data, def, sizeof def);
    const char *dsaved = mm_settings_get_str("MMSkin", "DefaultTheme");
    if (dsaved && *dsaved) snprintf(def, sizeof def, "%s", dsaved);
    int cur = -1, di = -1;
    for (int i = 0; i < g_ndlg_skins; i++) {
        if (!strcasecmp(g_dlg_skins[i], g_skin)) cur = i;
        if (!strcasecmp(g_dlg_skins[i], def)) di = i;
    }
    mm_modal_set_skins(g_dlg_skins, g_ndlg_skins, cur, di);
    open_modal(ws, 129);
}
static int change_skin_apply(mm_ws *ws)
{
    int i = mm_modal_skin_selected(g_modal);
    if (i < 0 || i >= g_ndlg_skins) { child_msg(ws, "MusicFire Matchbox", "Please make a selection"); return 0; }
    if (!strcmp(g_dlg_skins[i], g_skin)) return 1;
    if (!skin_version_ok(ws, g_dlg_skins[i])) return 0;
    mm_req r = { 0 };
    r.skin_pick = i + 1;
    apply(g_mw, ws, r, 0);
    mm_settings_save();
    return 1;
}
static void url_add(char *u, size_t n, const char *s)
{
    size_t o = strlen(u);
    for (; *s && o + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') u[o++] = (char)c;
        else o += (size_t)snprintf(u + o, n - o, "%%%02X", c);
    }
    u[o] = 0;
}
static void track_info(void)
{
    if (!g_mw) return;
    const char *path = NULL, *lt = "", *la = "";
    if (g_preview && g_preview_path[0]) path = g_preview_path;
    else if (g_mw->cur_track >= 0 && g_mw->cur_track < g_mw->ntracks) {
        mm_track *t = &g_mw->tracks[g_mw->cur_track];
        path = t->path; lt = t->title; la = t->artist;
    }
    if (!path) return;
    static mm_fileinfo fi;
    memset(&fi, 0, sizeof fi);
    int tagged = strncmp(path, "cdda://", 7) && mm_tags_read(path, &fi) == 0;
    const char *title = tagged && fi.t.title[0] ? fi.t.title : lt, *artist = tagged && fi.t.artist[0] ? fi.t.artist : la;
    const char *album = tagged ? fi.t.album : "";
    if (!title[0] && !artist[0]) return;
    char q[1024] = "", u[3072] = "https://musicbrainz.org/search?type=recording&method=advanced&query=";
    if (title[0]) snprintf(q + strlen(q), sizeof q - strlen(q), "recording:\"%s\"", title);
    if (artist[0]) snprintf(q + strlen(q), sizeof q - strlen(q), "%sartist:\"%s\"", q[0] ? " AND " : "", artist);
    if (album[0]) snprintf(q + strlen(q), sizeof q - strlen(q), "%srelease:\"%s\"", q[0] ? " AND " : "", album);
    url_add(u, sizeof u, q);
    open_url(u);
}
static void open_url(const char *url)
{
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() == 0) {
            execlp("xdg-open", "xdg-open", url, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
static mm_welcome g_np;
static int g_np_init;
static char g_np_key[1200];
static int np_meta(mm_fileinfo *fi, const char **path, const char **title, const char **artist, const char **album)
{
    *path = NULL; *title = *artist = *album = "";
    const char *lt = "", *la = "";
    if (g_radio && g_rp.now.uuid[0]) {
        static char ra[256], rt[256];
        radio_split(g_rp.track, ra, sizeof ra, rt, sizeof rt);
        memset(fi, 0, sizeof *fi);
        *path = g_rp.now.url; *title = rt; *artist = ra; *album = g_rp.now.name;
        return 1;
    }
    if (g_preview && g_preview_path[0]) *path = g_preview_path;
    else if (g_mw && g_mw->cur_track >= 0 && g_mw->cur_track < g_mw->ntracks) {
        mm_track *t = &g_mw->tracks[g_mw->cur_track];
        *path = t->path; lt = t->title; la = t->artist;
    }
    if (!*path) return 0;
    memset(fi, 0, sizeof *fi);
    int tagged = strncmp(*path, "cdda://", 7) && !strstr(*path, "://") && mm_tags_read(*path, fi) == 0;
    *title = tagged && fi->t.title[0] ? fi->t.title : lt;
    *artist = tagged && fi->t.artist[0] ? fi->t.artist : la;
    *album = tagged ? fi->t.album : "";
    return 1;
}
static void mb_event(void *u, mm_ws *ws);
typedef struct { mm_mbi_kind k; char key[600]; } mb_view;
static struct {
    int started, dirty, msg;
    mb_view v, hist[16]; int nhist;
    unsigned token;
    char artist[300], title[300];
    char mhead[80], mtext[800]; int mlook;
    int asked;
    int keep;
    int waiting;
} g_mb;
static void mb_start(void)
{
    if (g_mb.started) return;
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    char dir[1100];
    if (x && *x) snprintf(dir, sizeof dir, "%.900s/mfmb/musicbrainz", x);
    else snprintf(dir, sizeof dir, "%.900s/.local/share/mfmb/musicbrainz", h ? h : ".");
    int fd = mm_mbi_start(dir, "https://musicbrainz.org/ws/2");
    char ua[400];
    mm_art_make_user_agent(art_contact(), ua, sizeof ua);
    mm_mbi_set_user_agent(ua);
    if (fd >= 0 && g_ws) mm_ws_slot_fd(g_ws, MM_WS_SLOT_MBINFO, fd, mb_event);
    g_mb.started = fd >= 0;
}
static void mb_message(const char *head, const char *text, int lookup)
{
    g_mb.msg = 1; g_mb.mlook = lookup; g_mb.waiting = 0;
    snprintf(g_mb.mhead, sizeof g_mb.mhead, "%s", head);
    snprintf(g_mb.mtext, sizeof g_mb.mtext, "%s", text);
    g_mb.dirty = 1;
}
static void mb_show(void)
{
    g_mb.dirty = 0;
    char *body = NULL, web[300] = "";
    if (!g_mb.msg) {
        char *json = NULL;
        int c = mm_mbi_cached(g_mb.v.k, g_mb.v.key, &json);
        if (c == MM_MBI_OK) {
            switch (g_mb.v.k) {
            case MM_MBI_SEARCH: body = mm_mbp_search(json, g_mb.artist, g_mb.title); break;
            case MM_MBI_ARTIST: body = mm_mbp_artist(json); break;
            case MM_MBI_RELEASE: body = mm_mbp_release(json); break;
            default: body = mm_mbp_recording(json); break;
            }
        } else if (c == MM_MBI_NONE) {
            if (g_mb.v.k == MM_MBI_SEARCH) body = mm_mbp_search("{\"recordings\":[]}", g_mb.artist, g_mb.title);
            else body = mm_mbp_message("Not found", "MusicBrainz no longer has this entry.", 0);
        } else if (!g_mb.token) {
            g_mb.token = mm_mbi_fetch(g_mb.v.k, g_mb.v.key, 0);
            body = mm_mbp_message("MusicBrainz", g_mb.token ? "Asking MusicBrainz..." : "This cannot be looked up.", 0);
        } else body = mm_mbp_message("MusicBrainz", "Asking MusicBrainz...", 0);
        free(json);
        if (g_mb.v.k == MM_MBI_SEARCH) {
            char q[700], u[2400] = "https://musicbrainz.org/search?query=";
            snprintf(q, sizeof q, "%s%s%s", g_mb.artist, g_mb.artist[0] ? " " : "", g_mb.title);
            url_add(u, sizeof u, q);
            snprintf(web, sizeof web, "%.280s&type=recording", u);
        } else {
            static const char *kd[] = { "", "artist", "release", "recording" };
            snprintf(web, sizeof web, "https://musicbrainz.org/%s/%.40s", kd[g_mb.v.k], g_mb.v.key);
        }
    } else body = mm_mbp_message(g_mb.mhead, g_mb.mtext, g_mb.mlook);
    int home = g_mb.nhist > 0 || g_mb.msg || g_mb.v.k != MM_MBI_SEARCH;
    char *foot = mm_mbp_footer(web, home, g_mb.nhist > 0, !g_mb.msg);
    size_t n = (body ? strlen(body) : 0) + strlen(foot) + 1;
    char *all = malloc(n);
    if (all) {
        snprintf(all, n, "%s%s", body ? body : "", foot);
        mm_welcome_open_raw(&g_np, "online.native.htm", "CONTENT", all);
        free(all);
    }
    free(body); free(foot);
}
static void mb_go(mm_mbi_kind k, const char *key, int push)
{
    if (push && !g_mb.msg) {
        if (g_mb.nhist == 16) { memmove(g_mb.hist, g_mb.hist + 1, sizeof g_mb.hist[0] * 15); g_mb.nhist--; }
        g_mb.hist[g_mb.nhist++] = g_mb.v;
    }
    g_mb.v.k = k;
    snprintf(g_mb.v.key, sizeof g_mb.v.key, "%s", key);
    g_mb.msg = 0; g_mb.token = 0; g_mb.dirty = 1; g_mb.waiting = 0;
}
static void mb_track_view(int have, const char *path, const char *artist, const char *title, int lookup)
{
    snprintf(g_mb.artist, sizeof g_mb.artist, "%s", artist);
    snprintf(g_mb.title, sizeof g_mb.title, "%s", title);
    g_mb.nhist = 0;
    if (!have) { mb_message("MusicBrainz", "No track is playing.", 0); return; }
    char rid[40];
    if (path && !strstr(path, "://") && mm_art_file_recording_id(path, rid, sizeof rid)) {
        if (lookup || mm_mbi_cached(MM_MBI_RECORDING, rid, NULL)) { mb_go(MM_MBI_RECORDING, rid, 0); return; }
        char t[400];
        snprintf(t, sizeof t, "Now playing: %s%s%s.", artist, artist[0] ? " - " : "", title);
        mb_message("MusicBrainz", t, 1);
        return;
    }
    if (!title[0]) { mb_message("MusicBrainz", "This track has no title to look up. Add one in the Tag Editor.", 0); return; }
    char key[600], qt[300];
    mm_mbi_search_title(artist, title, qt, sizeof qt);
    snprintf(key, sizeof key, "%.290s\t%.290s", artist, qt);
    if (lookup || mm_mbi_cached(MM_MBI_SEARCH, key, NULL)) { mb_go(MM_MBI_SEARCH, key, 0); return; }
    char t[400];
    snprintf(t, sizeof t, "Now playing: %s%s%s.", artist, artist[0] ? " - " : "", title);
    mb_message("MusicBrainz", t, 1);
}
static void mb_track(int have, const char *path, const char *artist, const char *title)
{
    mb_start();
    mb_track_view(have, path, artist, title, 0);
    mb_show();
}
static void mb_event(void *u, mm_ws *ws)
{
    (void)u;
    unsigned tok; mm_mbi_kind k; char key[600], why[200]; mm_mbi_state st;
    int redraw = 0;
    while (mm_mbi_take_why(&tok, &k, key, sizeof key, &st, why, sizeof why)) {
        if (!g_mw || !g_mw->np_online || (g_mb.msg && !g_mb.waiting) || tok != g_mb.token) continue;
        char t[800];
        if (st == MM_MBI_WAITING) {
            snprintf(t, sizeof t, "%s. This page updates by itself when the answer comes; there is no need to click again.", why);
            mb_message("Waiting for MusicBrainz", t, 0);
            g_mb.waiting = 1;
            redraw = 1;
            continue;
        }
        g_mb.token = 0;
        g_mb.waiting = 0;
        if (st == MM_MBI_OK || st == MM_MBI_NONE) g_mb.msg = 0;
        if (st == MM_MBI_OFFLINE) { snprintf(t, sizeof t, "MusicBrainz could not be reached (%s). Please check your Internet connection and try again.", why); mb_message("No connection", t, 0); }
        else if (st == MM_MBI_BUSY) { snprintf(t, sizeof t, "MusicBrainz did not give the data this time: %s. Please try again later. What is already kept is unchanged.", why); mb_message("MusicBrainz did not answer with the data", t, 0); }
        else if (st == MM_MBI_BLOCKED) { snprintf(t, sizeof t, "MusicBrainz was not asked: %s. The connection was stopped before it reached MusicBrainz, so trying again will not help until that changes; check the proxy or network settings. What is already kept is unchanged.", why); mb_message("No connection to MusicBrainz", t, 0); }
        else if (st == MM_MBI_ERROR) { snprintf(t, sizeof t, "MusicBrainz's answer could not be used (%s).", why); mb_message("MusicBrainz", t, 0); }
        if (st != MM_MBI_OK && st != MM_MBI_NONE) g_mb.mlook = g_mb.v.k == MM_MBI_SEARCH;
        g_mb.dirty = 1;
        redraw = 1;
    }
    if (redraw && g_mb.dirty && g_mw && g_mw->np_online) { mb_show(); mm_ws_redraw(ws); }
}
static void mb_link(mm_ws *ws, const char *h)
{
    static mm_fileinfo fi;
    const char *path, *title, *artist, *album;
    if (!strncasecmp(h, "http://", 7) || !strncasecmp(h, "https://", 8)) { open_url(h); return; }
    if (!strncmp(h, "mfmb:recording:", 15)) mb_go(MM_MBI_RECORDING, h + 15, 1);
    else if (!strncmp(h, "mfmb:artist:", 12)) mb_go(MM_MBI_ARTIST, h + 12, 1);
    else if (!strncmp(h, "mfmb:release:", 13)) mb_go(MM_MBI_RELEASE, h + 13, 1);
    else if (!strcmp(h, "mfmb:back") && g_mb.nhist) { g_mb.v = g_mb.hist[--g_mb.nhist]; g_mb.msg = 0; g_mb.token = 0; g_mb.waiting = 0; g_mb.dirty = 1; }
    else if (!strcmp(h, "mfmb:refresh") && !g_mb.msg) { g_mb.token = mm_mbi_fetch(g_mb.v.k, g_mb.v.key, 1); }
    else if (!strcmp(h, "mfmb:home")) {
        int have = np_meta(&fi, &path, &title, &artist, &album);
        mb_track_view(have, path, artist, title, 0);
    }
    else if (!strcmp(h, "mfmb:lookup")) { int have = np_meta(&fi, &path, &title, &artist, &album); mb_track_view(have, path, artist, title, 1); }
    else if (!strcmp(h, "mfmb:donate")) { open_url("https://metabrainz.org/donate"); return; }
    else if (!strcmp(h, "mfmb:clear")) {
        static const char *lab[2] = { "Yes", "No" };
        static const int ids[2] = { 6, 7 };
        modal_close_all(ws);
        g_msg = mm_dlg_msgboxi("MusicFire Matchbox", "Forget all saved MusicBrainz information? It is asked for again when you look at it.", 1, lab, ids, 2);
        g_ask = ASK_MB_CLEAR;
        modal_show(ws);
        return;
    }
    if (g_mb.dirty) mb_show();
    mm_ws_redraw(ws);
}
static void mb_support_box(mm_ws *ws, int first_use)
{
    static const char *text =
        "MusicBrainz is an independent, community-supported project providing free and open music metadata to applications and music lovers around the world.\n\n"
        "Projects like MusicBrainz help keep the internet open, independent and accessible to everyone.\n\n"
        "If you find MusicBrainz useful, please consider making a small donation to help keep this valuable resource available for years to come.\n\n"
        "Every contribution helps. Thank you!";
    static const char *lab3[2] = { "Support MusicBrainz", "Continue to Online" };
    static const int ids3[2] = { 10, 11 };
    static const char *lab2[2] = { "Support MusicBrainz", "Close" };
    static const int ids2[2] = { 10, 2 };
    modal_close_all(ws);
    g_msg = first_use ? mm_dlg_msgboxc("Support the MusicBrainz Project", text, lab3, ids3, 2, "Show this message every time I go Online", 1)
                      : mm_dlg_msgboxn("Support the MusicBrainz Project", text, lab2, ids2, 2);
    g_ask = first_use ? ASK_MB_DONATE : ASK_MB_SUPPORT;
    modal_show(ws);
}
static void np_online_go(mm_ws *ws)
{
    static mm_fileinfo fi;
    const char *path, *title, *artist, *album;
    g_mw->np_online = 1;
    mb_start();
    int have = np_meta(&fi, &path, &title, &artist, &album);
    mb_track_view(have, path, artist, title, 1);
    g_mb.keep = 1;
    mm_ws_redraw(ws);
}
static void mb_answer(mm_ws *ws, int ask, int id)
{
    if (ask == ASK_MB_CLEAR) {
        if (id != 6) return;
        int n = mm_mbi_clear();
        char t[120];
        snprintf(t, sizeof t, "Saved MusicBrainz information was forgotten (%d entr%s).", n, n == 1 ? "y" : "ies");
        g_mb.nhist = 0;
        mb_message("MusicBrainz", t, 1);
        mb_show();
        return;
    }
    if (id == 10) open_url("https://metabrainz.org/donate");
    if (ask == ASK_MB_DONATE && g_mw) np_online_go(ws);
}
static void np_load(void)
{
    if (!g_np_init) {
        char dir[600];
        snprintf(dir, sizeof dir, "%s/NetMusic", g_data);
        mm_welcome_init(&g_np, dir);
        g_np_init = 1;
    }
    static mm_fileinfo fi;
    const char *path, *title, *artist, *album;
    int have = np_meta(&fi, &path, &title, &artist, &album);
    char key[1200];
    snprintf(key, sizeof key, "%d|%.600s|%.250s|%.250s", g_mw && g_mw->np_online, have ? path : "", title, artist);
    if (g_np.doc && !strcmp(key, g_np_key)) { if (g_mw && g_mw->np_online && g_mb.dirty) mb_show(); return; }
    snprintf(g_np_key, sizeof g_np_key, "%s", key);
    if (g_mw && g_mw->np_online) { if (g_mb.keep) { g_mb.keep = 0; mb_show(); } else mb_track(have, path, artist, title); }
    else if (!have) mm_welcome_open_fill(&g_np, "nosong.html", NULL, NULL, 0);
    else if (g_radio && g_rp.now.uuid[0]) {
        char notes[2400], fmt[64] = "";
        const mm_rstation *s = &g_rp.now;
        if (s->codec[0] || s->bitrate > 0) snprintf(fmt, sizeof fmt, "%s%s%.0d%s", s->codec, s->codec[0] && s->bitrate ? ", " : "", s->bitrate, s->bitrate ? " kbps" : "");
        snprintf(notes, sizeof notes, "Station: %s\n%s%s%s%s%s%s%s%s%s",
                 s->name, s->country[0] ? "Country: " : "", s->country, s->country[0] ? "\n" : "",
                 s->language[0] ? "Language: " : "", s->language, s->language[0] ? "\n" : "",
                 fmt[0] ? "Format: " : "", fmt, s->homepage[0] ? "\n" : "");
        if (s->homepage[0]) snprintf(notes + strlen(notes), sizeof notes - strlen(notes), "Homepage: %s", s->homepage);
        const char *k[] = { "ARTIST", "TRACKTITLE", "ALBUM", "GENRE", "LYRICS", "BIOS", "NOTES" };
        const char *v[] = { artist, title[0] ? title : s->name, album, s->tags, "", "", notes };
        mm_welcome_open_fill(&g_np, "template.html", k, v, 7);
    }
    else if (strstr(path, "://") && strncmp(path, "cdda://", 7)) mm_welcome_open_fill(&g_np, "nodata.html", NULL, NULL, 0);
    else {
        mm_tagx x;
        memset(&x, 0, sizeof x);
        int hx = strncmp(path, "cdda://", 7) && mm_tags_read_x(path, &x) == 0;
        const char *k[] = { "ARTIST", "TRACKTITLE", "ALBUM", "GENRE", "LYRICS", "BIOS", "NOTES" };
        const char *v[] = { artist, title, album, fi.t.genre, hx && x.lyrics ? x.lyrics : "", hx && x.bio ? x.bio : "", hx && x.notes ? x.notes : "" };
        mm_welcome_open_fill(&g_np, "template.html", k, v, 7);
        if (hx) mm_tagx_free(&x);
    }
}
static void np_tick(void *u, mm_ws *ws);
static void np_paint(void *u, mm_canvas *c, mm_rect r)
{
    (void)u;
    mm_rect keep = g_np.view;
    mm_welcome_render(&g_np, c, r);
    g_np.view = keep;
}
static void np_arm(void)
{
    int ms = mm_welcome_next_ms(&g_np);
    if (g_ws) mm_ws_slot_timer(g_ws, MM_WS_SLOT_NETPAGE, ms >= 0 ? (ms > 0 ? ms : 1) : 0, ms >= 0 ? np_tick : NULL);
}
static void np_draw(void *u, mm_canvas *c, mm_rect r)
{
    (void)u;
    if (g_mw && g_mw->page == MM_PAGE_RADIO) { radio_draw(c, r); return; }
    np_load();
    mm_welcome_render(&g_np, c, r);
    np_arm();
}
static void np_tick(void *u, mm_ws *ws)
{
    (void)u;
    mm_ws_slot_timer(ws, MM_WS_SLOT_NETPAGE, 0, NULL);
    if (!g_mw || g_mw->mode != MM_MODE_FULL || !g_mw->exp_visible || g_mw->exp_anim || g_mw->page != MM_PAGE_NOWPLAYING) return;
    if (mm_ws_update_rect(ws, g_mw->page_win, g_mw->page_rect, np_paint, NULL)) np_arm();
    else mm_ws_redraw_win(ws, g_mw->page_win);
}
static int np_pointer(void *u, int kind, int x, int y, int wheel)
{
    (void)u;
    if (g_mw && g_mw->page == MM_PAGE_RADIO) return radio_pointer(kind, x, y, wheel);
    int hand = 0, inside = 0;
    int r = mm_welcome_pointer(&g_np, kind, x, y, wheel, &hand, &inside);
    if (g_np.pending[0]) {
        char h[256];
        snprintf(h, sizeof h, "%s", g_np.pending);
        g_np.pending[0] = 0;
        if (g_ws) mb_link(g_ws, h);
        return 1;
    }
    return r;
}
static void np_online(mm_ws *ws)
{
    if (!g_mw) return;
    if (g_mw->np_online) { g_mw->np_online = 0; g_np_key[0] = 0; mm_ws_redraw(ws); return; }
    if (!mm_settings_get_int("Online", "HideSupportNote", 0)) { mb_support_box(ws, 1); return; }
    np_online_go(ws);
}
static void np_buycd(void)
{
    static mm_fileinfo fi;
    const char *path, *title, *artist, *album;
    if (!np_meta(&fi, &path, &title, &artist, &album) || (!artist[0] && !title[0] && !album[0])) { open_url("https://www.discogs.com/"); return; }
    char q[800], u[3200] = "https://www.discogs.com/search?q=";
    snprintf(q, sizeof q, "%s%s%s", artist, artist[0] && (album[0] || title[0]) ? " " : "", album[0] ? album : title);
    url_add(u, sizeof u, q);
    snprintf(u + strlen(u), sizeof u - strlen(u), "&type=release");
    open_url(u);
}
#define MM_WS_MAIN_WIN_IDX 0
static void on_top_apply(mm_ws *ws, mm_mainwnd *m, int tell)
{
    if (m->on_top && !mm_ws_above_supported(ws)) {
        m->on_top = 0;
        if (tell) msgbox(NULL, "MusicFire Matchbox", "Always on Top is not available: this desktop does not let applications keep a window above others, or MusicFire Matchbox was built without wlr-protocols (wlr-layer-shell).");
        return;
    }
    int x = mm_settings_get_int("MainApp", "OnTopX", -100000), y = mm_settings_get_int("MainApp", "OnTopY", -100000);
    if (x > -100000 && y > -100000) { int cx, cy; if (!mm_ws_above_pos(ws, MM_WS_MAIN_WIN_IDX, &cx, &cy)) mm_ws_set_above_pos(ws, MM_WS_MAIN_WIN_IDX, x, y); }
    if (mm_ws_set_above(ws, MM_WS_MAIN_WIN_IDX, m->on_top)) m->on_top = 0;
    mm_ws_redraw(ws);
}
typedef struct { mm_track t; char album[256], artist[256], title[256]; int trk, cur; } pl_sortrec;
static int pl_sortcmp(const void *a, const void *b)
{
    const pl_sortrec *x = a, *y = b;
    int c = strcasecmp(x->album, y->album);
    if (!c) c = strcasecmp(x->artist, y->artist);
    if (!c) c = x->trk < y->trk ? -1 : x->trk > y->trk;
    if (!c) c = strcasecmp(x->title, y->title);
    return c;
}
static void pl_reorder(mm_ws *ws)
{
    if (!g_mw) return;
    int act = g_mw->pl_tab == g_mw->play_list, n = act ? g_mw->ntracks : g_mw->alt.n;
    mm_track *t = act ? g_mw->tracks : g_mw->alt.t;
    int *cur = act ? &g_mw->cur_track : &g_mw->alt.cur;
    if (n < 2) return;
    pl_sortrec *v = calloc((size_t)n, sizeof *v);
    if (!v) return;
    for (int i = 0; i < n; i++) {
        mm_fileinfo fi;
        v[i].t = t[i]; v[i].cur = i == *cur;
        if (!strstr(t[i].path, "://") && strncmp(t[i].path, "cdda:", 5) && !mm_tags_read(t[i].path, &fi)) {
            snprintf(v[i].album, sizeof v[i].album, "%s", fi.t.album);
            snprintf(v[i].artist, sizeof v[i].artist, "%s", fi.t.artist);
            snprintf(v[i].title, sizeof v[i].title, "%s", fi.t.title);
            v[i].trk = fi.t.track;
        } else {
            snprintf(v[i].artist, sizeof v[i].artist, "%s", t[i].artist);
            snprintf(v[i].title, sizeof v[i].title, "%s", t[i].title);
        }
    }
    qsort(v, (size_t)n, sizeof *v, pl_sortcmp);
    for (int i = 0; i < n; i++) { t[i] = v[i].t; if (v[i].cur) *cur = i; }
    free(v);
    mm_ws_redraw(ws);
}
static void app_command(mm_ws *ws, int cmd)
{
    if (lib_command(ws, cmd)) return;
    if (cmd >= 33000 && cmd < 33200) { if (mm_pd_get(cmd - 33000)) dd_open(ws, cmd - 33000); return; }
    if (cmd >= MM_MENU_DRIVE_FIRST && cmd < MM_MENU_DRIVE_FIRST + MM_MENU_DRIVE_MAX) {
        int i = cmd - MM_MENU_DRIVE_FIRST;
        if (i < g_drives.n) { mm_settings_set_str("Hardware", "CDDrive", g_drives.dev[i].name); mm_settings_save(); }
        cd_tick(NULL, ws);
        return;
    }
    switch (cmd) {
    case 32789: if (g_rec_open) rec_close(ws); else rec_show(ws, 1); return;
    case 32812: open_modal(ws, 123); return;
    case 32808: gs_open(ws, 1); return;
    case 33260: mm_modal_set_context(g_lib, g_data); open_modal(ws, 306); return;
    case 32800: change_skin_open(ws); return;
    case 32918: media_open(ws, !g_media_open); return;
    case 33229: visdlg_open(ws); return;
    case 33243: vis_toggle(ws); return;
    case 33244: vis_configure(ws); return;
    case 33253:
        open_modal(ws, 297);
        if (!mm_lv2_scanned() || g_dsp_gen_shown < 0) { dsp_scan(ws); if (g_modal && mm_modal_id(g_modal) == 297) mm_modal_dsp_scanned(g_modal); }
        mm_ws_redraw(ws);
        return;
    case 33251:
        if (!mm_dsp_current()) return;
        mm_dsp_set_enabled(!mm_dsp_enabled());
        if (g_dspui && mm_dspui_tick(g_dspui)) mm_ws_redraw_win(ws, MM_WS_DSP_WIN);
        return;
    case 33250:
        if (!mm_dsp_current()) return;
        mm_dsp_set_ui_shown(!mm_dsp_ui_shown());
        dspui_sync(ws);
        return;
    case 32914: eq_show(ws); return;
    case 39902: track_info(); return;
    case MM_CMD_NP_ONLINE: np_online(ws); return;
    case MM_CMD_RADIO_BACK: case MM_CMD_RADIO_NEXT: case MM_CMD_RADIO_STOP:
    case MM_CMD_RADIO_REFRESH: case MM_CMD_RADIO_HOME: case MM_CMD_RADIO_BUYCD: radio_cmd(ws, cmd); return;
    case MM_CMD_NP_BUYCD: np_buycd(); return;
    case 32910: np_buycd(); return;
    case 32868: pl_reorder(ws); return;
    case 32801:
        if (g_rack) { rk_auto_arrange(ws); mm_ws_redraw(ws); return; }
        if (g_rec_open && g_rec_free) {
            mm_ws_win_close(ws, MM_WS_RECORDER_WIN);
            g_rec_free = 0; g_rdarm = 0; g_rfocus = 0;
            rec_map(ws);
        }
        mm_ws_redraw(ws);
        return;
    case 32866:
        g_mute = !g_mute;
        if (g_mw && !g_rec_muted) audio_volume(g_mw->volume);
        return;
    case 32796: if (g_mw) on_top_apply(ws, g_mw, 1); return;
    case MM_CMD_SUPPORT_MB: mb_support_box(ws, 0); return;
    case MM_CMD_SUPERTAG: stg_open(ws); return;
    case 39901: {
        static const struct { const char *skin, *url; } oem[] = { { "HP", "https://www.hp.com/" }, { "RCA", "https://www.rca.com/" } };
        for (size_t i = 0; i < sizeof oem / sizeof *oem; i++)
            if (g_skin[0] && !strcasecmp(g_skin, oem[i].skin)) { open_url(oem[i].url); break; }
        return;
    }
    case 32810: open_url("https://en.wikipedia.org/wiki/Musicmatch_Jukebox"); return;
    case 32811:
        msgbox(NULL, "MusicFire Matchbox", "The MusicMatch Frequently Asked Questions are no longer available online.");
        return;
    case 33267: case 32909:
        open_url("https://www.gracenote.com/"); return;
    case 32903: {
        int n;
        mm_mainwnd_files(g_mw, &n);
        if (n > 0) open_modal(ws, 122);
        return;
    }
    case 32860: case 32861: {
        static long long last;
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        long long now = ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
        if (!g_mw->playing || now - last <= 500) return;
        last = now;
        double p = mm_audio_position(g_audio) + (cmd == 32860 ? -1 : 1) * mm_opt_int(103, 1154);
        double d = mm_audio_duration(g_audio);
        if (p < 0) p = 0;
        if (d > 0 && p > d) p = d;
        mm_audio_seek(g_audio, p);
        return;
    }
    case 32862: case 32863: {
        if (g_mw->playing) do_audio(g_mw, ws, MM_AUD_STOP, 0);
        int n = mm_opt_int(103, 1155);
        for (int i = 0; i < n; i++) {
            int k = mm_mainwnd_next_index(g_mw, cmd == 32862 ? -1 : 1);
            if (k < 0) break;
            g_mw->cur_track = k;
        }
        if (g_mw->ntracks > 0) { arm_first_play(); do_audio(g_mw, ws, MM_AUD_PLAY, g_mw->cur_track < 0 ? 0 : g_mw->cur_track); }
        mm_ws_redraw(ws);
        return;
    }
    case 32806: upd_start(ws); return;
    case 32913: open_modal(ws, 161); return;
    case 32807: {
        char p[1100], a[PATH_MAX], u[PATH_MAX + 16];
        snprintf(p, sizeof p, "%s/Help/index.html", g_data ? g_data : "data");
        if (!realpath(p, a)) { msgbox(NULL, "MusicFire Matchbox", "There was an error launching the documentation.\n\nBe sure Internet Explorer 4 or greater is installed."); return; }
        snprintf(u, sizeof u, "file://%s", a);
        open_url(u);
        return;
    }
    case 32953: {
        if (!g_rec_open || !g_rec) {
            msgbox(NULL, "MusicFire Matchbox", "This operation requires the Recorder Component window to be open.\nPlease open it by clicking the Player's Recorder button\nor Menu item Options\\View\\Show Recorder.");
            return;
        }
        const char *rd = getenv("XDG_RUNTIME_DIR");
        char p[1100], u[1200];
        snprintf(p, sizeof p, "%s/mfmb-musicbrainz.html", rd && *rd ? rd : "/tmp");
        if (mm_recorder_mb_seed(g_rec, p) > 0) { snprintf(u, sizeof u, "file://%s", p); open_url(u); }
        return;
    }
    case 32817: case 32819: case 32820: case 32821: case 32822: case 32823:
    case 32825: case 32826: case 32827: case 32828: case 32829: case 32830: case 32831:
    case 32832: case 32833: case 32834: case 32835: case 34110: case 34111: case 34112:
        if (!g_rec_open && cmd == 32817) rec_show(ws, 1);
        if (!g_rec) { mm_recorder_cb cb = { NULL, rec_track_done, rec_session, msgbox }; cd_monitor(ws, 1); g_rec = mm_recorder_new(g_theme, g_mon, cb); }
        if (mm_recorder_command(g_rec, cmd)) mm_ws_redraw(ws);
        rec_fds(ws);
        return;
    default:
        fprintf(stderr, "mfmb: menu command %d is not available\n", cmd);
    }
}
static void apply(mm_mainwnd *m, mm_ws *ws, mm_req r, uint32_t serial)
{
    if (r.app_cmd && ws) app_command(ws, r.app_cmd);
    if (r.dialog && ws) dlg_open(ws, r.dialog);
    if (r.audio == MM_AUD_PLAY && r.first_play) arm_first_play();
    if (r.audio) { do_audio(m, ws, r.audio, r.audio_arg); r.redraw = 1; }
    if (r.radio_play > 0 && r.radio_play <= g_nrhist && ws) { mm_rstation s = g_rhist_st[r.radio_play - 1]; radio_play(ws, &s); r.redraw = 1; }
    if (r.cols_changed) {
        char v[256]; size_t k = 0;
        for (int i = 0; i <= MM_NFIELDS && k < sizeof v; i++) k += (size_t)snprintf(v + k, sizeof v - k, "%s%d", i ? "," : "", m->colw[i]);
        mm_settings_set_str("MainApp", "LibColWidths", v);
        mm_settings_save();
    }
    if (r.idle) {
        g_art_req = 0;
        mm_media_set_art(&g_media, NULL, NULL);
        r.redraw = 1;
        if (ws && g_media_open) mm_ws_redraw(ws);
    }
    if (r.media_step && ws) vis_step(ws, r.media_step);
    if (r.skin_step || r.skin_pick) {
        mm_ws_popup_close(ws, 0);
        apply_skin(m, r.skin_step, r.skin_pick);
        g_mwv.theme = g_theme;
        g_gsv.theme = g_theme;
        if (g_rec) mm_recorder_set_theme(g_rec, g_theme);
        if (g_gs_open) mm_ws_redraw_win(ws, MM_WS_WELCOME_WIN);
        mm_media_theme_changed(&g_media);
        vis_skin_changed(ws);
        if (g_rec && g_rec_open) {
            mm_recwnd *v = mm_recorder_view(g_rec);
            mm_ws_resize(ws, MM_WS_RECORDER_WIN, v->w, v->h);
        }
        r.resize = r.redraw = 1;
    }
    if (r.close) { mm_ws_close(ws); return; }
    if (r.popup_close) mm_ws_popup_close(ws, r.popup_close - 1);
    if (r.popup == 1 && m->nmenus > 0) {
        const mm_menu *mn = &m->menus[m->nmenus - 1];
        mm_ws_popup_callbacks pcb = { m, menu_paint, menu_pointer, menu_dismissed };
        mm_ws_popup_open(ws, m->menu_win, r.popup_x, r.popup_y, r.popup_w, r.popup_h, mn->w, mn->h, serial, pcb);
    }
    if (r.popup || r.redraw) mm_ws_popup_redraw(ws);
    if (r.oneshot_ms > 0) mm_ws_set_oneshot(ws, r.oneshot_ms);
    if (r.minimize) {
        g_iconized = 1;
        for (int i = 1; i < MM_WIN_COUNT; i++) if (mm_ws_win_is_open(ws, i)) { g_hidden |= 1 << i; mm_ws_win_close(ws, i); }
        if (mm_ws_win_is_open(ws, MM_WS_RECORDER_WIN)) { g_hidden |= 1 << MM_WS_RECORDER_WIN; mm_ws_win_close(ws, MM_WS_RECORDER_WIN); }
        if (g_media_open) { g_hidden |= 1 << MM_WS_MEDIA_WIN; mm_ws_win_close(ws, MM_WS_MEDIA_WIN); }
        mm_ws_minimize(ws, MM_WIN_MAIN);
        return;
    }
    if (r.begin_resize && ws) mm_ws_begin_resize(ws, r.win, serial, (unsigned)r.begin_resize);
    if (r.move && !rk_drag_begin(ws, r.win)) mm_ws_move(ws, r.win, serial);
    if (r.cursor >= 0) mm_ws_set_cursor(ws, (mm_cursor)r.cursor);
    if (r.resize && m->resizing) rk_resize_snap(ws, m);
    if (r.timer_ms >= 0) mm_ws_set_timer(ws, r.timer_ms);
    sync_windows(m, ws, r.resize);
    if (r.detach) mm_ws_move_on_map(ws, MM_WIN_EXPANSION, g_press_serial);
    if (!r.resize && r.redraw) mm_ws_redraw(ws);
}
static mm_balloon g_bal;
static int g_tip_pending, g_main_drawn;
static int g_bal_tab = -1, g_bal_prev_tab = -2, g_bal_prev_n, g_bal_x, g_bal_y, g_bal_parent;
static void balloon_close(mm_ws *ws)
{
    if (g_bal_tab >= 0 && mm_ws_win_is_open(ws, MM_WS_BALLOON_WIN)) mm_ws_win_close(ws, MM_WS_BALLOON_WIN);
    g_bal_tab = -1;
}
static void balloon_idle(void *u, mm_ws *ws);
static int splash_showing(void);
static void app_idle(void *u, mm_ws *ws)
{
    if (g_gs_pending && g_main_drawn) { g_gs_pending = 0; gs_open(ws, 1); }
    if (g_tip_pending && g_main_drawn && !g_modal && !splash_showing()) {
        g_tip_pending = 0;
        mm_modal_set_context(g_lib, g_data);
        open_modal(ws, 306);
    }
    balloon_idle(u, ws);
}
static void balloon_idle(void *u, mm_ws *ws)
{
    mm_mainwnd *m = u;
    if (!m) return;
    int tab = m->pl_tab, n = tab == m->play_list ? m->ntracks : m->alt.n;
    if (g_bal_prev_tab == -2) { g_bal_prev_tab = tab; g_bal_prev_n = n; return; }
    int trigger = tab != g_bal_prev_tab || (g_bal_prev_n > 0 && n == 0);
    g_bal_prev_tab = tab; g_bal_prev_n = n;
    int parent = m->pl_win, ok = n == 0 && tab != MM_PL_RADIO && m->pl_list.w > 0 && mm_ws_win_is_open(ws, parent)
                                 && (parent == MM_WIN_MAIN || parent == MM_WIN_PLAYLIST) && !g_iconized;
    if (!ok || (trigger && g_bal_tab >= 0 && g_bal_tab != tab)) balloon_close(ws);
    if (!ok) return;
    if (g_bal_tab < 0) {
        if (!trigger || mm_settings_get_int("MainApp", tab == MM_PL_CD ? "NoShowHelpForCDTab" : "NoShowHelpForFileTab", 0)) return;
        if (tab == MM_PL_CD) mm_balloon_layout(&g_bal, "Tip: How to play an audio CD ", "To listen to an audio CD, please insert your CD into the drive.");
        else mm_balloon_layout(&g_bal, "Tip: How to add tracks to your playlist ",
                               "Before you can play tracks, you need to drag tracks from your Music Library (or Windows Explorer) to this playlist window.");
        g_bal.hot = 0;
        g_bal_tab = tab; g_bal_x = g_bal_y = -100000; g_bal_parent = -1;
    }
    int x = m->pl_list.x + m->pl_list.w / 4 * (tab == MM_PL_CD ? 2 : 1), y = m->pl_list.y + m->pl_list.h / 4;
    if (parent != g_bal_parent || !mm_ws_win_is_open(ws, MM_WS_BALLOON_WIN)) {
        mm_ws_child_open(ws, MM_WS_BALLOON_WIN, parent, g_bal.w, g_bal.h, x, y);
        g_bal_parent = parent; g_bal_x = x; g_bal_y = y;
    } else if (x != g_bal_x || y != g_bal_y) {
        mm_ws_child_move(ws, MM_WS_BALLOON_WIN, x, y);
        g_bal_x = x; g_bal_y = y;
    }
}
static void balloon_pointer(mm_ws *ws, int kind, int x, int y)
{
    int r = mm_balloon_pointer(&g_bal, kind, x, y);
    if (r == 2) {
        mm_settings_set_int("MainApp", g_bal_tab == MM_PL_CD ? "NoShowHelpForCDTab" : "NoShowHelpForFileTab", 1);
        mm_settings_save();
        balloon_close(ws);
    } else if (r) mm_ws_redraw(ws);
}
static int g_mq_on;
static void marquee_tick(void *u, mm_ws *ws)
{
    (void)u;
    if (mm_marquee_tick()) { mm_ws_redraw_win(ws, MM_WIN_MAIN); return; }
    mm_ws_slot_timer(ws, MM_WS_SLOT_MARQUEE, 0, NULL);
    g_mq_on = 0;
}
static mm_canvas g_splash;
static int g_splash_ticks;
static void splash_close(mm_ws *ws)
{
    mm_ws_slot_timer(ws, MM_WS_SLOT_SPLASH, 0, NULL);
    if (mm_ws_win_is_open(ws, MM_WS_SPLASH_WIN)) mm_ws_win_close(ws, MM_WS_SPLASH_WIN);
    if (g_splash.px) mm_canvas_free(&g_splash);
    memset(&g_splash, 0, sizeof g_splash);
}
static void splash_tick(void *u, mm_ws *ws)
{
    (void)u;
    if (mm_ws_win_is_open(ws, 0) || ++g_splash_ticks > 100) { splash_close(ws); return; }
    mm_ws_slot_timer(ws, MM_WS_SLOT_SPLASH, 100, splash_tick);
}
static void splash_open(mm_ws *ws)
{
    char p[1100];
    snprintf(p, sizeof p, "%s/splash.bmp", g_data);
    if (mm_bmp_load(p, &g_splash)) { memset(&g_splash, 0, sizeof g_splash); return; }
    if (mm_ws_win_open(ws, MM_WS_SPLASH_WIN, g_splash.w, g_splash.h, "MusicFire Matchbox")) { splash_close(ws); return; }
    g_splash_ticks = 0;
    mm_ws_slot_timer(ws, MM_WS_SLOT_SPLASH, 3000, splash_tick);
}
static int splash_showing(void) { return g_splash.px != NULL; }
static void startup_sound(void)
{
    char p[1100];
    snprintf(p, sizeof p, "%s/mmjbstart.wav", g_data);
    mm_chime_play(p, mm_options_sound_device());
}
static void on_paint(void *u, int win, mm_canvas *c)
{
    if (win == MM_WS_SPLASH_WIN) { if (g_splash.px) mm_blit(c, 0, 0, &g_splash, 0, 0, g_splash.w, g_splash.h); return; }
    if (win == MM_WS_DIALOG_WIN) { if (g_opt) mm_dlg_render(mm_options_dialog(g_opt), c); return; }
    if (win == MM_WS_MODAL_WIN) { mm_dlg *d = g_child ? owner_dlg() : modal_dlg(); if (d) mm_dlg_render(d, c); return; }
    if (win == MM_WS_MODAL2_WIN) { if (g_child && modal_dlg()) mm_dlg_render(modal_dlg(), c); return; }
    if (win == MM_WS_PREVIEW_WIN) { preview_paint(c); return; }
    if (win == MM_WS_BALLOON_WIN) { mm_balloon_render(&g_bal, c); return; }
    if (win == MM_WS_MEDIA_WIN) { mm_mediawnd_render(&g_mwv, c, &g_media); return; }
    if (win == MM_WS_WELCOME_WIN) { mm_mediawnd_render_with(&g_gsv, c, gs_content, NULL); return; }
    if (win == MM_WS_EQ_WIN) { if (g_eq) mm_eqdlg_render(g_eq, c); return; }
    if (win == MM_WS_DSP_WIN) { if (g_dspui) mm_dlg_render(mm_dspui_dialog(g_dspui), c); return; }
    if (win == MM_WS_VIS_WIN) { if (g_vdlg) mm_dlg_render(mm_visdlg_dialog(g_vdlg), c); return; }
    if (win == MM_WIN_MAIN) g_main_drawn = 1;
    if (win == MM_WS_RECORDER_WIN) { if (g_rec) mm_recwnd_render(mm_recorder_view(g_rec), c); return; }
    mm_mainwnd_render_win(u, win, c);
    if (win == MM_WIN_MAIN && !g_mq_on && mm_marquee_active() && g_ws) {
        g_mq_on = 1;
        mm_ws_slot_timer(g_ws, MM_WS_SLOT_MARQUEE, 200, marquee_tick);
    }
}
static void on_key(void *u, mm_ws *ws, int win, unsigned code, unsigned mods, int ch)
{
    (void)u;
    if (win == MM_WS_SPLASH_WIN) return;
    if (win == MM_WS_DIALOG_WIN && g_opt) { dlg_result(ws, mm_dlg_key(mm_options_dialog(g_opt), code, mods, ch)); return; }
    if (win == modal_win() && modal_dlg()) { modal_result(ws, mm_dlg_key(modal_dlg(), code, mods, ch)); return; }
    if (win == MM_WS_MODAL_WIN || win == MM_WS_MODAL2_WIN) return;
    if (win == MM_WS_PREVIEW_WIN) { preview_key(ws, code); return; }
    if (win == MM_WS_EQ_WIN) { if (g_eq) eq_result(ws, mm_eqdlg_key(g_eq, code, mods, ch)); return; }
    if (win == MM_WS_DSP_WIN) { if (g_dspui) dspui_result(ws, mm_dlg_key(mm_dspui_dialog(g_dspui), code, mods, ch)); return; }
    if (win == MM_WS_VIS_WIN) { if (g_vdlg && !vis_any_modal()) visdlg_result(ws, mm_dlg_key(mm_visdlg_dialog(g_vdlg), code, mods, ch)); return; }
    if ((win == MM_WS_RECORDER_WIN || (g_rfocus && (win == MM_WIN_MAIN || win == MM_WIN_EXPANSION))) && g_rec && g_rec_open) {
        mm_recreq q;
        if (mm_recwnd_key(mm_recorder_view(g_rec), code, ch, &q)) { q.redraw = 1; rec_apply(ws, q, 0); }
        return;
    }
    if (g_mw && g_mw->grid_focus && (win == MM_WIN_MAIN || win == g_mw->folder_win)) {
        if (code == 111 ) { app_command(ws, 33238); return; }
        if ((mods & MM_MOD_CTRL) && code == 30 ) { app_command(ws, 32919); return; }
        int r = mm_libgrid_key(&g_lg, code, (int)mods);
        if (r == MM_LG_PLAY) { app_command(ws, 39010); return; }
        if (r == MM_LG_REDRAW) { mm_ws_redraw(ws); return; }
    }
    if (g_mw && (mods & MM_MOD_CTRL) && !(mods & MM_MOD_SHIFT) && !(mods & MM_MOD_ALT) && code == 20 ) {
        g_mw->on_top = !g_mw->on_top;
        on_top_apply(ws, g_mw, 1);
        return;
    }
    if (g_mw && (mods & MM_MOD_CTRL) && !(mods & MM_MOD_SHIFT) && code == 47 && (win == MM_WIN_MAIN || g_mw->pl_focus)) { app_command(ws, 32916); return; }
    if (g_mw && g_mw->pl_focus && (code == 111 || ((mods & MM_MOD_CTRL) && code == 30))) {
        apply(g_mw, ws, mm_mainwnd_pl_command(g_mw, code == 111 ? 33241 : 33259), 0);
        return;
    }
    if (g_mw && g_mw->pl_focus && !(mods & MM_MOD_CTRL)) {
        mm_req q = mm_mainwnd_pl_key(g_mw, code, mods);
        if (q.redraw || q.audio || q.radio_play) { apply(g_mw, ws, q, 0); return; }
    }
    if (g_mw) {
        int ctl = (mods & MM_MOD_CTRL) && !(mods & MM_MOD_SHIFT) && !(mods & MM_MOD_ALT);
        int alt = (mods & MM_MOD_ALT) && !(mods & MM_MOD_SHIFT) && !(mods & MM_MOD_CTRL);
        int id = ctl && code == 25 ? 32856 : ctl && code == 31 ? 32858 : ctl && code == 50 ? 32866 :
                 alt && code == 105 ? 32854 : alt && code == 106 ? 32859 : alt && code == 103 ? 32864 : alt && code == 108 ? 32865 :
                 !mods && (code == 119 || code == 57 ) ? 32857 : 0;
        if (id) {
            mm_req q = mm_mainwnd_exec(g_mw, id);
            apply(g_mw, ws, q, 0);
            return;
        }
    }
    if ((mods & MM_MOD_CTRL) && (mods & MM_MOD_SHIFT) && code == 31 ) dlg_open(ws, 135);
    if ((mods & MM_MOD_CTRL) && !(mods & MM_MOD_ALT) && code == 23 ) app_command(ws, (mods & MM_MOD_SHIFT) ? 33229 : 33243);
    if ((mods & MM_MOD_CTRL) && !(mods & MM_MOD_SHIFT) && code == 33 ) app_command(ws, 32928);
    if ((mods & MM_MOD_CTRL) && !(mods & MM_MOD_SHIFT) && code == 32 ) app_command(ws, 32902);
    if ((mods & MM_MOD_CTRL) && !(mods & MM_MOD_SHIFT) && code == 24 ) app_command(ws, 32797);
    if ((mods & MM_MOD_ALT) && (mods & MM_MOD_SHIFT) && (code == 105 || code == 106)) app_command(ws, code == 105 ? 32860 : 32861);
    if (g_mw && ws) {
        int alt = (mods & MM_MOD_ALT) && !(mods & (MM_MOD_CTRL | MM_MOD_SHIFT)), ctl = (mods & MM_MOD_CTRL) && !(mods & (MM_MOD_ALT | MM_MOD_SHIFT));
        if (alt && (code == 104 || code == 109)) { apply(g_mw, ws, mm_mainwnd_exec(g_mw, code == 104 ? 32791 : 32792), 0); return; }
        if (alt && (code == 24 || code == 35)) { apply(g_mw, ws, mm_mainwnd_bar_menu(g_mw, code == 24 ? 105 : 121), 0); return; }
        if (ctl && code >= 63 && code <= 65) { mm_mainwnd_focus_list(g_mw, code - 63); if (code == 64 && g_rec) mm_ws_redraw_win(ws, MM_WS_RECORDER_WIN); mm_ws_redraw(ws); return; }
        if ((!mods && code == 63) || (ctl && code == 19)) { mm_req q = { 0 }; q.skin_pick = -1; apply(g_mw, ws, q, 0); return; }
    }
}
static void on_pointer(void *u, mm_ws *ws, int win, mm_ptr_kind k, int x, int y, uint32_t serial)
{
    if (win == MM_WS_SPLASH_WIN) return;
    if (g_drag.on || g_rsz.on) {
        if (k == MM_PTR_MOTION) { if (g_drag.on) rk_drag_motion(ws); else rk_resize_motion(ws); }
        else if (k == MM_PTR_UP) { if (g_drag.on) rk_drag_end(ws); else { g_rsz.on = 0; rk_save_all(ws); } }
        return;
    }
    if (g_rack && (k == MM_PTR_DOWN || k == MM_PTR_RDOWN) && rk_is(win)) rk_restack(ws, win);
    if (win == MM_WS_WELCOME_WIN) { gs_pointer(ws, (int)k, x, y, serial); return; }
    if (k == MM_PTR_WHEEL) {
        int n = mm_ws_wheel(ws);
        if (win == MM_WS_DIALOG_WIN) { if (g_opt) dlg_result(ws, mm_dlg_wheel(mm_options_dialog(g_opt), x, y, n)); }
        else if (win == modal_win()) { if (modal_dlg()) modal_result(ws, mm_dlg_wheel(modal_dlg(), x, y, n)); }
        else if (win == MM_WS_EQ_WIN) { if (g_eq) eq_result(ws, mm_eqdlg_result(g_eq, mm_dlg_wheel(mm_eqdlg_dialog(g_eq), x, y, n))); }
        else if (win == MM_WS_DSP_WIN) { if (g_dspui) dspui_result(ws, mm_dlg_wheel(mm_dspui_dialog(g_dspui), x, y, n)); }
        else if (win == MM_WS_VIS_WIN) { if (g_vdlg && !vis_any_modal()) visdlg_result(ws, mm_dlg_wheel(mm_visdlg_dialog(g_vdlg), x, y, n)); }
        else if (win == MM_WIN_MAIN || win == MM_WIN_PLAYLIST || win == MM_WIN_EXPANSION || win == g_mw->folder_win)
            apply(u, ws, mm_mainwnd_wheel(u, win, x, y, n), 0);
        return;
    }
    if (win == MM_WS_DIALOG_WIN) { if (g_opt) dlg_result(ws, mm_dlg_pointer(mm_options_dialog(g_opt), (int)k, x, y)); return; }
    if (win == modal_win()) { if (modal_dlg()) { mm_dlg_set_mods(modal_dlg(), (int)mm_ws_modifiers(ws)); modal_result(ws, mm_dlg_pointer(modal_dlg(), (int)k, x, y)); } return; }
    if (win == MM_WS_MODAL_WIN || win == MM_WS_MODAL2_WIN) return;
    if (win == MM_WS_PREVIEW_WIN) { preview_pointer(ws, (int)k, x, y); return; }
    if (win == MM_WS_DSP_WIN) { if (g_dspui) dspui_result(ws, mm_dlg_pointer(mm_dspui_dialog(g_dspui), (int)k, x, y)); return; }
    if (win == MM_WS_EQ_WIN) {
        if (!g_eq) return;
        int hand = 0;
        int res = mm_eqdlg_pointer(g_eq, (int)k, x, y, &hand);
        if (k == MM_PTR_MOTION || k == MM_PTR_DOWN) mm_ws_set_cursor(ws, hand ? MM_CURSOR_HAND : MM_CURSOR_ARROW);
        eq_result(ws, res);
        return;
    }
    if (win == MM_WS_VIS_WIN) {
        if (!g_vdlg || vis_any_modal()) return;
        mm_dlg_set_mods(mm_visdlg_dialog(g_vdlg), (int)mm_ws_modifiers(ws));
        visdlg_result(ws, mm_dlg_pointer(mm_visdlg_dialog(g_vdlg), (int)k, x, y));
        return;
    }
    if (win == MM_WS_BALLOON_WIN) { balloon_pointer(ws, (int)k, x, y); return; }
    if (win == MM_WS_MEDIA_WIN) {
        int r = mm_mediawnd_pointer(&g_mwv, (int)k, x, y);
        if (k == MM_PTR_MOTION) mm_ws_set_cursor(ws, mm_cursor_for_edges(mm_mediawnd_edges(&g_mwv, x, y)));
        if (r == MM_MW_CLOSE) media_open(ws, 0);
        else if (r == MM_MW_MOVE) { if (!rk_drag_begin(ws, MM_WS_MEDIA_WIN)) mm_ws_move(ws, MM_WS_MEDIA_WIN, serial); }
        else if (r == MM_MW_RESIZE) { if (g_rack) rk_resize_begin(ws, MM_WS_MEDIA_WIN, g_mwv.resize_edges); else mm_ws_begin_resize(ws, MM_WS_MEDIA_WIN, serial, g_mwv.resize_edges); }
        else if (r == MM_MW_REDRAW) mm_ws_redraw(ws);
        return;
    }
    if (win == MM_WS_RECORDER_WIN) {
        if (!g_rec) return;
        if (g_rdarm) {
            if (k == MM_PTR_UP || k == MM_PTR_LEAVE) g_rdarm = 0;
            else if (k == MM_PTR_MOTION && (abs(x - g_rdx) >= 14 || abs(y - g_rdy) >= 14)) {
                g_rdarm = 0; g_rfocus = 0; g_rec_free = 1;
                mm_ws_win_close(ws, MM_WS_RECORDER_WIN);
                rec_map(ws);
                mm_ws_move_on_map(ws, MM_WS_RECORDER_WIN, g_press_serial);
            }
            return;
        }
        if (k == MM_PTR_DOWN) { g_press_serial = serial; g_rfocus = !g_rec_free; }
        mm_recreq q = mm_recwnd_pointer(mm_recorder_view(g_rec), (int)k, x, y);
        if (q.move && !g_rec_free) { q.move = 0; g_rdarm = 1; g_rdx = x; g_rdy = y; }
        rec_apply(ws, q, serial);
        return;
    }
    if (k == MM_PTR_DOWN) g_rfocus = 0;
    ((mm_mainwnd *)u)->mods = mm_ws_modifiers(ws);
    if (k == MM_PTR_DOWN) g_press_serial = serial;
    mm_req r = mm_mainwnd_pointer(u, win, (int)k, x, y);
    apply(u, ws, r, serial);
}
static void rec_show(mm_ws *ws, int show);
static void on_configure(void *u, mm_ws *ws, int win, int w, int h, int activated)
{
    mm_mainwnd *m = u;
    if (win == MM_WS_SPLASH_WIN) return;
    static int rk_active = -1;
    if (g_rack && rk_in_rack(win)) {
        if (activated && rk_active != win && !g_drag.on && !g_rsz.on) rk_restack(ws, win);
        if (activated) rk_active = win; else if (rk_active == win) rk_active = -1;
    }
    if (win == MM_WS_PREVIEW_WIN) {
        if (w > 0 && h > 0 && (w != g_pv.w || h != g_pv.h)) { g_pv.w = w; g_pv.h = h; mm_ws_resize(ws, win, w, h); mm_ws_redraw(ws); }
        return;
    }
    if (win == MM_WS_MEDIA_WIN) {
        if (w > 0 && h > 0 && (w != g_mwv.w || h != g_mwv.h)) { g_mwv.w = w; g_mwv.h = h; mm_ws_resize(ws, win, w, h); mm_ws_redraw(ws); }
        return;
    }
    if (win == MM_WS_WELCOME_WIN) {
        if (w > 0 && h > 0 && (w != g_gsv.w || h != g_gsv.h)) { g_gsv.w = w; g_gsv.h = h; mm_ws_resize(ws, win, w, h); mm_ws_redraw_win(ws, win); }
        return;
    }
    if (win == MM_WIN_MAIN && activated && g_iconized) {
        g_iconized = 0;
        sync_windows(m, ws, 1);
        if (g_hidden & (1 << MM_WS_RECORDER_WIN)) rec_map(ws);
        if (g_hidden & (1 << MM_WS_MEDIA_WIN)) { mm_ws_win_open(ws, MM_WS_MEDIA_WIN, g_mwv.w, g_mwv.h, "Media Window"); }
        g_hidden = 0;
        mm_ws_redraw(ws);
        return;
    }
    if ((win == MM_WIN_PLAYLIST || win == MM_WIN_EXPANSION) && w > 0 && h > 0 && mm_mainwnd_set_win_size(m, win, w, h)) {
        sync_windows(m, ws, 1);
        mm_ws_redraw(ws);
    }
}
static void on_timer(void *u, mm_ws *ws) { apply(u, ws, mm_mainwnd_tick(u), 0); }
static void on_close(void *u, mm_ws *ws, int win)
{
    (void)u;
    if (win == MM_WS_SPLASH_WIN) { splash_close(ws); return; }
    if (win == MM_WIN_MAIN) mm_ws_close(ws);
    if (win == MM_WS_DIALOG_WIN) dlg_close(ws);
    if (win == modal_win()) modal_result(ws, MM_DLGR_CANCEL);
    if (win == MM_WS_PREVIEW_WIN) preview_close(ws);
    if (win == MM_WS_EQ_WIN) eq_result(ws, MM_DLGR_CANCEL);
    if (win == MM_WS_DSP_WIN) dspui_result(ws, MM_DLGR_CANCEL);
    if (win == MM_WS_VIS_WIN && !vis_any_modal()) visdlg_close(ws);
    if (win == MM_WS_RECORDER_WIN) rec_close(ws);
    if (win == MM_WS_MEDIA_WIN) media_open(ws, 0);
    if (win == MM_WS_WELCOME_WIN) gs_open(ws, 0);
}
int main(int argc, char **argv)
{
    mm_ws_backend backend = MM_WS_AUTO;
    const char *files[512];
    int nfiles = 0;
    char theme_dir[1600];
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) { printf("%s %s\n", MMJB_PRODUCT, MMJB_VERSION); return 0; }
        const char *bv = !strncmp(argv[i], "--backend=", 10) ? argv[i] + 10 : !strcmp(argv[i], "--backend") && i + 1 < argc ? argv[i + 1] : NULL;
        if (bv) {
            if (mm_ws_backend_parse(bv, &backend)) { fprintf(stderr, "mfmb: --backend: auto, wayland or x11\n"); return 2; }
            if (bv != argv[i] + 10) i++;
            continue;
        }
        if ((argv[i][0] != '-' || !argv[i][1]) && nfiles < 512) {
            files[nfiles++] = argv[i];
        } else {
            fprintf(stderr, "usage: %s [--version] [--backend=auto|wayland|x11] [FILE...]\n", argv[0]);
            return 2;
        }
    }
    const char *data = find_data_dir();
    if (!data) {
        fprintf(stderr, "mfmb: data directory not found (Skins/); run 'make install'\n");
        return 1;
    }
    {
        char name[256];
        const char *saved = mm_settings_get_str("MMSkin", "CurrentTheme");
        if (saved && *saved) snprintf(name, sizeof name, "%s", saved);
        else default_theme(data, name, sizeof name);
        snprintf(theme_dir, sizeof theme_dir, "%s/Skins/%s", data, name);
    }
    mm_theme *theme = mm_theme_load(theme_dir);
    g_data = data;
    g_theme = theme;
    {
        const char *b = strrchr(theme_dir, '/');
        snprintf(g_skin, sizeof g_skin, "%s", b ? b + 1 : theme_dir);
    }
    if (!theme) {
        fprintf(stderr, "mfmb: no skin at '%s'\n", theme_dir);
        return 1;
    }
    if (mm_text_init()) { fprintf(stderr, "mfmb: font init failed\n"); return 1; }
    static mm_mainwnd mw;
    mm_canvas res[4] = { { 0 } };
    mw.folder_icon = load_res(data, 222, &res[0]);
    mw.folder_mask = load_res(data, 246, &res[1]);
    mw.folder_hot = load_res(data, 248, &res[2]);
    mw.folder_hot_mask = load_res(data, 247, &res[3]);
    static mm_canvas note[2];
    mw.note_icon = load_res(data, 278, &note[0]);
    {
        char dp[1300];
        snprintf(dp, sizeof dp, "%s/Dialogs.txt", data);
        if (mm_dlg_load(dp)) fprintf(stderr, "mfmb: note: %s missing (dialogs unavailable)\n", dp);
        snprintf(dp, sizeof dp, "%s/Dialogs-linux.txt", data);
        mm_dlg_load(dp);
        snprintf(dp, sizeof dp, "%s/Dialogs-mmdb.txt", data);
        mm_dlg_load(dp);
        mm_opt_dialog_fixups();
    }
    mw.note_mask = load_res(data, 309, &note[1]);
    {
        static mm_canvas bi, bc[3];
        char ip[1300];
        snprintf(ip, sizeof ip, "%s/Resources/mmjb_313.ico", data);
        if (!mm_ico_load(ip, 16, &bi)) g_bal.icon = &bi;
        for (int i = 0; i < 3; i++) g_bal.cls[i] = load_res(data, 316 + i, &bc[i]);
    }
    static mm_canvas cdi[2];
    mw.cd_icon = load_res(data, 282, &cdi[0]);
    mw.cd_mask = load_res(data, 283, &cdi[1]);
    mm_mainwnd_init(&mw, theme, 1);
    g_mw = &mw;
    mm_opt_migrate();
    mm_tags_init(data);
    mm_print_init(data);
    if (mm_jc_init(data)) fprintf(stderr, "mfmb: JewelCase/JewelCaseConfig.ini not found\n");
    g_lib = mm_lib_open();
    mm_libgrid_init(&g_lg, g_lib);
    static mm_canvas trk[2];
    g_lg.track_icon = load_res(data, 255, &trk[0]);
    g_lg.track_mask = load_res(data, 249, &trk[1]);
    static mm_canvas tree[8];
    g_lg.grp_img[0] = load_res(data, 256, &tree[0]); g_lg.grp_mask[0] = load_res(data, 250, &tree[1]);
    g_lg.grp_img[1] = load_res(data, 253, &tree[2]); g_lg.grp_mask[1] = load_res(data, 254, &tree[3]);
    g_lg.tree_img[0] = load_res(data, 251, &tree[4]); g_lg.tree_mask[0] = load_res(data, 252, &tree[5]);
    g_lg.tree_img[1] = load_res(data, 258, &tree[6]); g_lg.tree_mask[1] = load_res(data, 257, &tree[7]);
    mw.lg = &g_lg;
    libui_apply();
    mm_mainwnd_load_state(&mw);
    publish_skins(&mw);
    {
        int r = mm_instance_start(argc, argv, &g_ipc_fd);
        if (r == 0) { mm_text_shutdown(); mm_theme_free(g_theme); return 0; }
    }
    int rc = 0;
    {
        mm_ws_callbacks cb = { &mw, on_paint, on_pointer, on_timer, on_oneshot, on_close, on_key, on_configure, app_idle, on_moved };
        mw.compositor_resize = 1;
        mm_ws_set_caption_painter(mm_dlg_draw_caption);
        mm_ws *ws = mm_ws_open(backend, mw.w, mw.h, win_title[MM_WIN_MAIN], "mfmb", cb);
        if (ws) mm_trayctl_backend(mm_ws_backend_name(ws));
        if (ws && mm_ws_positions(ws)) {
            g_rack = 1;
            g_mw = &mw;
            mm_mainwnd_set_split(&mw, 1);
            mm_ws_resize(ws, MM_WIN_MAIN, mw.w, mw.h);
            for (int k = MM_WIN_PLAYLIST; k <= MM_WIN_EXPANSION; k++) mm_ws_set_owned(ws, k, 1);
            rk_before_open(ws, MM_WIN_MAIN, mw.w, mw.h);
        }
        if (ws) sync_windows(&mw, ws, 0);
        g_ws = ws; g_mw = &mw;
        if (ws && mw.on_top) on_top_apply(ws, &mw, 0);
        if (ws) splash_open(ws);
        if (ws && !nfiles) startup_sound();
        g_audio = mm_audio_new(mm_options_sound_device());
        if (ws && g_audio) mm_ws_watch_fd(ws, mm_audio_event_fd(g_audio), audio_event);
        g_eq = mm_eqdlg_new(g_data, eq_apply, NULL);
        mm_dsp_init(g_audio);
        if (ws) dspui_sync(ws);
        {
            const char *cw = mm_settings_get_str("MainApp", "LibColWidths");
            for (int i = 0; cw && i <= MM_NFIELDS; i++) {
                mw.colw[i] = atoi(cw);
                cw = strchr(cw, ',');
                if (cw) cw++;
            }
        }
        mm_media_init(&g_media);
        mw.draw_media = well_draw; mw.media_user = NULL;
        mw.draw_page = np_draw; mw.page_pointer = np_pointer; mw.page_user = NULL;
        if (ws) art_start(ws);
        if (ws) lyr_start(ws);
        if (ws) handle_args(&mw, ws, nfiles, (char **)files);
        if (ws && g_ipc_fd >= 0) mm_ws_slot_fd(ws, MM_WS_SLOT_IPC, g_ipc_fd, ipc_event);
        if (ws) sync_tray_icon(g_theme);
        if (ws && !mm_tray_configured()) { mm_tray_set_enabled(1); mm_tray_start(); }
        else if (ws) mm_tray_ensure();
        if (ws) cd_monitor(ws, 1);
        if (ws && mm_settings_get_int("MainApp", "ArtVisible", 0)) media_open(ws, 1);
        const char *rv = mm_settings_get_str("MainApp", "RecorderVisible");
        if (ws && rv && atoi(rv)) rec_show(ws, 1);
        if (ws && !nfiles && !mm_settings_get_int("Tip", "StartUp", 0)) g_tip_pending = 1;
        g_trackmark = mm_settings_get_str("MainApp", "Trackmarking") && mm_settings_get_int("MainApp", "Trackmarking", 0);
        if (ws && !mm_settings_get_int("MainApp", "WelcomeShown", 0)) {
            mm_settings_set_int("MainApp", "WelcomeShown", 1);
            mm_settings_save();
            g_gs_pending = 1;
        }
        if (!ws) rc = 1;
        else {
            mm_ws_run(ws);
            if (g_rec) { mm_recorder_free(g_rec); g_rec = NULL; }
            if (g_mon) { mm_cdmon_free(g_mon); g_mon = NULL; }
            modal_close_all(ws);
            visdlg_close(ws);
            vis_stop(ws);
            mm_eqdlg_free(g_eq); g_eq = NULL;
            dspui_close(ws);
            mm_audio_free(g_audio);
            mm_dsp_quit();
            g_audio = NULL;
            { int ox, oy;
                if (mm_ws_above_pos(ws, MM_WS_MAIN_WIN_IDX, &ox, &oy)) { mm_settings_set_int("MainApp", "OnTopX", ox); mm_settings_set_int("MainApp", "OnTopY", oy); }
            }
            mm_mainwnd_save_state(&mw);
            if (g_media_open) { int rc[4] = { 0, 0, g_mwv.w, g_mwv.h }; mm_settings_set_rect("Media Window", rc); }
            if (g_gs_open) { int rc[4] = { 0, 0, g_gsv.w, g_gsv.h }; mm_settings_set_rect("Getting Started", rc); }
            rk_save_all(ws);
            if (!g_rack && g_rec) { const mm_recwnd *v = mm_recorder_view(g_rec); int rc[4] = { 0, 0, v->w, v->h }; mm_settings_set_rect("MMJB Recorder", rc); }
            mm_art_stop();
            mm_wp_stop();
            mm_lyr_stop();
            mm_cupsgate_stop();
            mm_libui_set(mw.db_view, g_lg.cols, g_lg.ncols);
            if (mm_settings_save()) fprintf(stderr, "mfmb: could not save window state\n");
            mm_ws_destroy(ws);
        }
        mm_instance_stop();
    }
    for (int i = 0; i < 4; i++) mm_canvas_free(&res[i]);
    mm_text_shutdown();
    mm_theme_free(g_theme);
    return rc;
}
