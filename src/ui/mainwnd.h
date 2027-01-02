#ifndef MMJB_MAINWND_H
#define MMJB_MAINWND_H
#include "../skin/theme.h"
#include "menu.h"
#include "libgrid.h"
#include "../app/tags.h"
typedef enum { MM_MODE_FULL, MM_MODE_SMALL } mm_mode;
enum { MM_PAGE_LIBRARY, MM_PAGE_RADIO, MM_PAGE_GUIDE, MM_PAGE_NOWPLAYING };
enum { MM_CMD_NP_ONLINE = 0x7f01, MM_CMD_NP_BUYCD = 0x7f02, MM_CMD_SUPPORT_MB = 0x7f03, MM_CMD_SUPERTAG = 0x7f04,
       MM_CMD_RADIO_BACK = 0x7f10, MM_CMD_RADIO_NEXT, MM_CMD_RADIO_STOP, MM_CMD_RADIO_REFRESH, MM_CMD_RADIO_HOME, MM_CMD_RADIO_BUYCD };
typedef enum {
    MM_ACT_NONE, MM_ACT_CLOSE, MM_ACT_MINIMIZE, MM_ACT_SMALL, MM_ACT_FULL,
    MM_ACT_PAGE, MM_ACT_COLLAPSE, MM_ACT_SORT, MM_ACT_PL_COLLAPSE, MM_ACT_PL_EXPAND, MM_ACT_FOLDER_MENU, MM_ACT_MENU,
    MM_ACT_PL_UNDOCK, MM_ACT_PL_DOCK, MM_ACT_EXP_DOCKTOGGLE, MM_ACT_MEDIA_LEFT, MM_ACT_MEDIA_RIGHT, MM_ACT_REPEAT,
    MM_ACT_PLAY, MM_ACT_PAUSE, MM_ACT_STOP, MM_ACT_PREV, MM_ACT_NEXT, MM_ACT_APP_CMD,
    MM_ACT_PL_TAB, MM_ACT_SHUFFLE, MM_ACT_CMD
} mm_action;
typedef enum { MM_EL_BUTTON, MM_EL_TEXT, MM_EL_HEADER, MM_EL_GRIP_V, MM_EL_GRIP_VH, MM_EL_GRIP_H, MM_EL_SLIDER, MM_EL_GRID, MM_EL_PLIST, MM_EL_PAGE } mm_el_kind;
enum { MM_WIN_MAIN = 0, MM_WIN_PLAYLIST = 1, MM_WIN_EXPANSION = 2, MM_WIN_COUNT = 3 };
enum { MM_AUD_NONE, MM_AUD_PLAY, MM_AUD_PAUSE, MM_AUD_RESUME, MM_AUD_STOP, MM_AUD_SEEK, MM_AUD_VOLUME };
enum { MM_PL_FILES = 0, MM_PL_RADIO = 1, MM_PL_CD = 2 };
typedef struct {
    char path[1024];
    char title[256], artist[256];
    int ms;
    int kbps;
    unsigned char sel;
} mm_track;
typedef struct { char title[256], artist[256], station[160], when[8]; } mm_radio_row;
enum { MM_SL_VOLUME, MM_SL_PROGRESS, MM_SL_SMALL_VOLUME, MM_SL_SMALL_PROGRESS, MM_SL_COUNT };
typedef struct {
    int level;
    int valid;
    int state;
    int armed;
    mm_rect knob;
    int win;
} mm_slider;
typedef struct {
    mm_rect r;
    int win;
    char id[40];
    mm_el_kind kind;
    mm_action act;
    int arg;
} mm_el;
typedef struct {
    int redraw, resize, move, close, minimize;
    int win;
    int timer_ms;
    int popup;
    int popup_x, popup_y, popup_w, popup_h;
    int popup_close;
    int oneshot_ms;
    int cursor;
    int skin_step;
    int media_step;
    int skin_pick;
    int audio;
    int audio_arg;
    int first_play;
    int dialog;
    int app_cmd;
    int cols_changed;
    int begin_resize;
    int detach;
    int idle;
    int radio_play;
} mm_req;
typedef struct {
    mm_theme *theme;
    const mm_canvas *folder_icon, *folder_mask, *folder_hot, *folder_hot_mask;
    mm_mode mode;
    int w, h;
    mm_rect player, playlist, expansion;
    int win_w[MM_WIN_COUNT], win_h[MM_WIN_COUNT], win_vis[MM_WIN_COUNT];
    int pl_docked, exp_docked;
    int pl_fw, pl_fh;
    int pl_fsized;
    int compositor_resize;
    int split;
    int pl_dock_x, pl_dock_y;
    int gl_dx;
    int exp_visible, exp_anim;
    int exp_w, exp_h, exp_target_h;
    int exp_min_w, exp_min_h, exp_step, exp_timer;
    int page;
    int sort_col, sort_desc;
    int pl_size;
    int pl_w;
    int pl_anim;
    int pl_step, pl_timer;
    int pl_full_w, pl_min_w;
    int pl_drag_min_w;
    int pl_fmin_w, pl_fmin_h;
    mm_menu menus[4];
    int nmenus, menu_res;
    int menu_pend_level, menu_pend_item;
    int db_view;
    int folder_hot_on;
    mm_rect folder_zone;
    double volume;
    mm_slider sl[MM_SL_COUNT];
    int sl_active;
    unsigned mods;
    char skins[64][64];
    int nskins, cur_skin;
    char drives[MM_MENU_DRIVE_MAX][96];
    int ndrives, cur_drive;
    int on_top;
    int repeat;
    mm_track *tracks; int ntracks, cap_tracks;
    int cur_track;
    int playing;
    int paused;
    int prog_drag;
    char lcd_title[256], lcd_artist[256], lcd_time[64], lcd_rate[32];
    long long click_ms; int click_row;
    long long art_click_ms; int art_click_x, art_click_y;
    int det_arm, det_x, det_y;
    mm_rect pl_list; int pl_win, pl_vis, pl_sb;
    int pl_sbdrag, pl_sby0, pl_sbf0, pl_anchor, pl_seen_cur, pl_focus;
    mm_liststyle ls_db, ls_pl;
    int pl_sbhover, pl_sbpress;
    int sbw;
    int pl_first;
    int pl_cursor;
    int vol_changed;
    int sl_pending_up;
    const mm_canvas *note_icon, *note_mask;
    const mm_canvas *cd_icon, *cd_mask;
    int recorder_visible;
    struct mm_libgrid *lg;
    void (*draw_media)(void *user, mm_canvas *c, mm_rect r, const mm_canvas *idle);
    void *media_user;
    int media_visible;
    void (*draw_page)(void *user, mm_canvas *c, mm_rect r);
    int (*page_pointer)(void *user, int kind, int x, int y, int wheel);
    void *page_user;
    int np_online;
    const mm_radio_row *radio_rows; int nradio_rows;
    int radio_first, radio_sel, radio_follow;
    mm_rect page_rect; int page_win, page_ox, page_oy, page_drag;
    int vis_running;
    int grid_focus;
    int pl_tab, play_list;
    struct { mm_track *t; int n, cap, cur, first; } alt;
    char cd_status[256];
    int repeat_cd;
    char hover[40], press[40];
    int press_inside;
    int resizing, rs_x, rs_y, rs_w, rs_h, rs_kind, rs_win;
    int folder_win;
    int colw[MM_NFIELDS + 1];
    int col_div[MM_LG_MAXCOLS + 1], col_div_n, col_slot[MM_LG_MAXCOLS + 1], col_x0[MM_LG_MAXCOLS + 1];
    mm_rect col_hdr;
    int col_drag;
    int menu_win;
    char menu_heading[48];
    mm_el els[160];
    int nels;
} mm_mainwnd;
int mm_mainwnd_init(mm_mainwnd *m, mm_theme *t, int show_expansion);
void mm_mainwnd_restyle(mm_mainwnd *m);
mm_req mm_mainwnd_bar_menu(mm_mainwnd *m, int res);
void mm_mainwnd_focus_list(mm_mainwnd *m, int which);
void mm_mainwnd_change_theme(mm_mainwnd *m, mm_theme *t);
int mm_mainwnd_add_track(mm_mainwnd *m, const char *path, const char *title, const char *artist, int ms, int kbps);
void mm_mainwnd_show_files(mm_mainwnd *m);
mm_req mm_mainwnd_button(mm_mainwnd *m, int act);
int mm_mainwnd_set_win_size(mm_mainwnd *m, int win, int w, int h);
int mm_mainwnd_set_part_size(mm_mainwnd *m, int win, int w, int h);
void mm_mainwnd_set_exp_docked(mm_mainwnd *m, int docked);
void mm_mainwnd_set_split(mm_mainwnd *m, int on);
void mm_mainwnd_min_size(const mm_mainwnd *m, int win, int *w, int *h);
void mm_mainwnd_set_cd(mm_mainwnd *m, const mm_track *tracks, int n, const char *status);
void mm_mainwnd_track_started(mm_mainwnd *m, int idx);
void mm_mainwnd_preview_started(mm_mainwnd *m, const char *title, const char *artist, int kbps);
void mm_mainwnd_track_stopped(mm_mainwnd *m);
void mm_mainwnd_track_paused(mm_mainwnd *m, int paused);
void mm_mainwnd_track_position(mm_mainwnd *m, int elapsed_ms, int total_ms, double frac, int kbps);
int mm_mainwnd_next_index(const mm_mainwnd *m, int dir);
mm_req mm_mainwnd_pointer(mm_mainwnd *m, int win, int kind, int x, int y);
void mm_mainwnd_render_win(mm_mainwnd *m, int win, mm_canvas *c);
void mm_mainwnd_save_state(mm_mainwnd *m);
void mm_mainwnd_load_state(mm_mainwnd *m);
int mm_mainwnd_art_rect(mm_mainwnd *m, mm_rect *r);
mm_req mm_mainwnd_tick(mm_mainwnd *m);
mm_req mm_mainwnd_exec(mm_mainwnd *m, int id);
void mm_mainwnd_menu_render(mm_mainwnd *m, int level, mm_canvas *c);
mm_req mm_mainwnd_menu_pointer(mm_mainwnd *m, int level, int kind, int x, int y);
mm_req mm_mainwnd_menu_timer(mm_mainwnd *m);
mm_req mm_mainwnd_wheel(mm_mainwnd *m, int win, int x, int y, int notches);
mm_req mm_mainwnd_pl_command(mm_mainwnd *m, int id);
mm_req mm_mainwnd_pl_key(mm_mainwnd *m, unsigned code, unsigned mods);
const mm_track *mm_mainwnd_files(const mm_mainwnd *m, int *n);
void mm_mainwnd_menu_dismissed(mm_mainwnd *m);
void mm_mainwnd_set_mode(mm_mainwnd *m, mm_mode mode);
void mm_mainwnd_set_page(mm_mainwnd *m, int page, int animate);
void mm_build_region(mm_theme *t, const char *sec, int w, int h,
                       const mm_canvas *ur, const mm_canvas *lr, int square, mm_poly *p);
void mm_frame_draw_ov(mm_canvas *c, mm_rect r, const mm_canvas *const tiles[9], int ov);
#endif
