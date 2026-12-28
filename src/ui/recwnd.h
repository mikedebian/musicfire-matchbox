#ifndef MMJB_RECWND_H
#define MMJB_RECWND_H
#include "../skin/theme.h"
#include "../cd/cdtoc.h"
enum { MM_RA_NONE, MM_RA_START, MM_RA_STOP, MM_RA_CANCEL, MM_RA_EJECT, MM_RA_ALL, MM_RA_NONE_SEL,
       MM_RA_REFRESH, MM_RA_TOGGLE, MM_RA_RENAME, MM_RA_CLOSE };
enum { MM_RT_IDLE, MM_RT_RECORDING, MM_RT_DONE, MM_RT_FAILED, MM_RT_QUEUED };
typedef struct {
    int act, arg;
    int redraw, move, resize;
    int cursor;
} mm_recreq;
typedef struct {
    mm_theme *theme;
    int w, h;
    int min_w;
    int rack_pw, rack_plw;
    const mm_cd_disc *disc;
    int sel[MM_CD_MAX_TRACKS], tstate[MM_CD_MAX_TRACKS], tpct[MM_CD_MAX_TRACKS];
    int recording;
    char artist[256], album[256], status[256], wave[128];
    int wave_pct;
    struct { short p0, p1; int peak; } wave_sl[512];
    int nwave, wave_prev;
    int first;
    int edit_row;
    char edit_text[256];
    long long click_ms; int click_row;
    char hover[32], press[32];
    int press_in;
    int sb_drag, sb_y0, sb_first0;
    int resizing, rs_x, rs_w;
    struct { mm_rect r; char id[24]; int act, arg; } els[48];
    int nels;
    mm_rect grid;
} mm_recwnd;
void mm_recwnd_init(mm_recwnd *r, mm_theme *t, int saved_w);
void mm_recwnd_set_rack(mm_recwnd *r, int player_w, int playlist_w);
void mm_recwnd_set_theme(mm_recwnd *r, mm_theme *t);
void mm_recwnd_render(mm_recwnd *r, mm_canvas *c);
mm_recreq mm_recwnd_pointer(mm_recwnd *r, int kind, int x, int y);
int mm_recwnd_key(mm_recwnd *r, unsigned code, int ch, mm_recreq *out);
int mm_recwnd_rows(const mm_recwnd *r);
#endif
