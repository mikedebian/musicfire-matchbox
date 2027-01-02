#ifndef MMJB_RADIOPAGE_H
#define MMJB_RADIOPAGE_H
#include "../gfx/canvas.h"
#include "../skin/theme.h"
#include "../app/radiodir.h"
enum { MM_RV_HOME, MM_RV_LIST, MM_RV_BROWSE, MM_RV_FACETS, MM_RV_DETAIL };
enum {
    MM_RP_NONE = 0, MM_RP_REDRAW,
    MM_RP_PLAY,
    MM_RP_PLAY_CURRENT,
    MM_RP_SEND,
    MM_RP_EDIT,
    MM_RP_EDIT_ONE,
    MM_RP_SAVE,
    MM_RP_CREATE,
    MM_RP_SEARCH,
    MM_RP_OPEN,
    MM_RP_MORE,
    MM_RP_BANDWIDTH,
    MM_RP_HOMEPAGE,
    MM_RP_NO_STATION
};
typedef struct {
    int view;
    char title[160];
    int kind;
    char arg[256];
    int offset;
} mm_rview;
typedef struct {
    mm_rstation now;
    char track[320];
    int playing, connecting, failed;
    int low;
    mm_rstation *pop; int npop;
    mm_rstation *mine; int nmine;
    mm_rview v;
    mm_rview hist[32]; int nhist, hpos;
    mm_rstation *st; int nst, more;
    mm_rfacet *fa; int nfa;
    mm_rstation detail;
    mm_canvas detail_logo; int have_detail_logo;
    char status[240];
    int loading;
    int scroll, rows_shown;
    int hover;
    mm_rstation act_st; int act_index, act_view, act_kind; char act_arg[256], act_title[160];
    mm_canvas logo; int have_logo;
    mm_rect view;
} mm_radiopage;
void mm_radiopage_init(mm_radiopage *p, const char *html_help_dir);
void mm_radiopage_free(mm_radiopage *p);
void mm_radiopage_render(mm_radiopage *p, mm_theme *t, mm_canvas *c, mm_rect r);
int mm_radiopage_pointer(mm_radiopage *p, int kind, int x, int y, int wheel);
void mm_radiopage_go(mm_radiopage *p, const mm_rview *v);
int mm_radiopage_back(mm_radiopage *p);
int mm_radiopage_next(mm_radiopage *p);
void mm_radiopage_set_list(mm_radiopage *p, const mm_rresult *r, int limit);
void mm_radiopage_set_popular(mm_radiopage *p, const mm_rresult *r);
void mm_radiopage_set_detail_logo(mm_radiopage *p, const char *file);
#endif
