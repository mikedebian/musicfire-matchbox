#define _GNU_SOURCE
#include "jcdlg.h"
#include "settings.h"
#include "tags.h"
#include "../gfx/image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SEC "Jewel Case Settings"
#define MAX_ART 81
enum { PG_FRONT = 1, PG_INSIDE, PG_BACK, PG_LABEL };
static const int page_btn[5] = { 0, 1521, 1010, 1011, 1012 };
static const char *page_bmp[5] = { NULL, "FrontCover", "InsideCover", "BackCover", "CdLabel" };
struct mm_jcdlg {
    mm_dlg *d;
    mm_printdlg *pr;
    mm_jc_track *t; int n;
    mm_canvas art[MAX_ART]; const mm_canvas *artp[MAX_ART]; int nart;
    char mmart[1200];
    char pic[5][1024];
    char msg[256];
};
static void radios(mm_dlg *d, int pg, const int *ids, int n, int on)
{
    for (int i = 0; i < n; i++) mm_dlg_set_check(d, pg, ids[i], ids[i] == on);
}
static int radio_of(mm_dlg *d, int pg, const int *ids, int n)
{
    for (int i = 0; i < n; i++) if (mm_dlg_check(d, pg, ids[i])) return i;
    return 0;
}
static const int fr[3] = { 1438, 1537, 1538 };
static const int in[3] = { 1522, 1523, 1524 };
static const int bk[2] = { 1439, 1532 };
static const int lb[2] = { 1543, 1544 };
static const int pic_edit[5] = { 0, 1539, 1525, 1533, 1545 };
static void enables(mm_jcdlg *j)
{
    mm_dlg *d = j->d;
    int f = radio_of(d, PG_FRONT, fr, 3);
    mm_dlg_enable(d, PG_FRONT, 1539, f == 0); mm_dlg_enable(d, PG_FRONT, 1091, f == 0);
    mm_dlg_enable(d, PG_FRONT, 1540, f == 1); mm_dlg_enable(d, PG_FRONT, 1541, f == 1); mm_dlg_enable(d, PG_FRONT, 1552, f == 1);
    int i = radio_of(d, PG_INSIDE, in, 3);
    mm_dlg_enable(d, PG_INSIDE, 1525, i == 0); mm_dlg_enable(d, PG_INSIDE, 1091, i == 0); mm_dlg_enable(d, PG_INSIDE, 1526, i == 0);
    int b = radio_of(d, PG_BACK, bk, 2);
    mm_dlg_enable(d, PG_BACK, 1533, b == 0); mm_dlg_enable(d, PG_BACK, 1091, b == 0); mm_dlg_enable(d, PG_BACK, 1534, b == 0);
    mm_dlg_enable(d, PG_BACK, 1368, mm_dlg_check(d, PG_BACK, 1535));
    int l = radio_of(d, PG_LABEL, lb, 2);
    mm_dlg_enable(d, PG_LABEL, 1545, l == 0); mm_dlg_enable(d, PG_LABEL, 1091, l == 0);
    mm_dlg_enable(d, PG_LABEL, 1548, l == 0); mm_dlg_enable(d, PG_LABEL, 1547, l == 0);
}
static void show_page(mm_jcdlg *j, int pg)
{
    mm_dlg_set_page(j->d, pg);
    for (int k = 1; k <= 4; k++) mm_dlg_set_check(j->d, 0, page_btn[k], k == pg);
}
static const char *sget(const char *key, const char *def)
{
    const char *v = mm_settings_get_str(SEC, key);
    return v ? v : def;
}
static void read_songs(mm_jcdlg *j, const char *const *paths, int n)
{
    j->t = calloc(n > 0 ? (size_t)n : 1, sizeof *j->t);
    for (int i = 0; i < n; i++) {
        mm_fileinfo fi;
        memset(&fi, 0, sizeof fi);
        mm_jc_track *t = &j->t[j->n++];
        if (!mm_tags_read(paths[i], &fi) && fi.t.title[0]) snprintf(t->title, sizeof t->title, "%s", fi.t.title);
        else {
            const char *b = strrchr(paths[i], '/');
            snprintf(t->title, sizeof t->title, "%s", b ? b + 1 : paths[i]);
            char *e = strrchr(t->title, '.');
            if (e) *e = 0;
        }
        int s = fi.ms > 0 ? (fi.ms + 500) / 1000 : 0;
        snprintf(t->time, sizeof t->time, "%d:%02d", s / 60, s % 60);
        if (j->nart >= MAX_ART) continue;
        mm_tagx x;
        memset(&x, 0, sizeof x);
        if (mm_tags_read_x(paths[i], &x) == 0 && x.art && x.artn && !mm_image_decode(x.art, x.artn, &j->art[j->nart])) {
            j->artp[j->nart] = &j->art[j->nart];
            j->nart++;
        }
        mm_tagx_free(&x);
    }
}
mm_jcdlg *mm_jcdlg_new(const char *const *paths, int n, const char *mmart)
{
    static const int pages[4] = { 259, 261, 260, 262 };
    mm_dlg *d = mm_dlg_embedded(1538, pages, 4, 1542);
    if (!d) return NULL;
    mm_jcdlg *j = calloc(1, sizeof *j);
    j->d = d;
    snprintf(j->mmart, sizeof j->mmart, "%s", mmart ? mmart : "");
    j->pr = mm_printdlg_on(d);
    read_songs(j, paths, n);
    mm_dlg_set_visible(d, 0, 1040, 0);
    mm_dlg_enable(d, 0, 1154, 0);
    mm_dlg_enable(d, 0, 1092, 0);
    for (int k = 1; k <= 4; k++) {
        char p[1200];
        snprintf(p, sizeof p, "%s/Images/%s.bmp", mm_jc_data_dir(), page_bmp[k]);
        mm_canvas c;
        if (!mm_image_load(p, &c)) { mm_dlg_set_image(d, 0, page_btn[k], &c); mm_canvas_free(&c); }
    }
    mm_dlg_combo_clear(d, 0, 1549);
    for (int k = 1; k <= mm_jc_layouts(); k++) mm_dlg_combo_add(d, 0, 1549, mm_jc_layout_name(k));
    int lay = mm_settings_get_int(SEC, "MediaLayout", mm_jc_default_layout());
    if (lay < 1 || lay > mm_jc_layouts()) lay = mm_jc_default_layout();
    mm_dlg_combo_set_sel(d, 0, 1549, lay - 1);
    radios(d, PG_FRONT, fr, 3, fr[mm_settings_get_int(SEC, "FrontCoverSetting", 0) % 3]);
    snprintf(j->pic[PG_FRONT], sizeof j->pic[0], "%s", sget("FrontCoverBitmap", ""));
    mm_dlg_set_check(d, PG_FRONT, 1540, mm_settings_get_int(SEC, "FrontCoverFillCollage", 1));
    mm_dlg_combo_clear(d, PG_FRONT, 1541);
    for (int k = 1; k <= 9; k++) { char s[16]; snprintf(s, sizeof s, "%d x %d", k, k); mm_dlg_combo_add(d, PG_FRONT, 1541, s); }
    int cl = mm_settings_get_int(SEC, "FrontCoverCollageLayout", 2);
    mm_dlg_combo_set_sel(d, PG_FRONT, 1541, (cl < 1 || cl > 9 ? 2 : cl) - 1);
    radios(d, PG_INSIDE, in, 3, in[mm_settings_get_int(SEC, "InsideCoverSetting", 0) % 3]);
    snprintf(j->pic[PG_INSIDE], sizeof j->pic[0], "%s", sget("InsideCoverBitmap", ""));
    mm_dlg_set_check(d, PG_INSIDE, 1526, mm_settings_get_int(SEC, "InsideCoverLighten", 1));
    mm_dlg_set_check(d, PG_INSIDE, 1528, mm_settings_get_int(SEC, "InsideCoverPrintTrackInfo", 0));
    radios(d, PG_BACK, bk, 2, bk[mm_settings_get_int(SEC, "BackCoverSetting", 0) % 2]);
    snprintf(j->pic[PG_BACK], sizeof j->pic[0], "%s", sget("BackCoverBitmap", ""));
    mm_dlg_set_check(d, PG_BACK, 1534, mm_settings_get_int(SEC, "BackCoverLighten", 1));
    mm_dlg_set_text(d, PG_BACK, 1520, sget("BackCoverSideTitle", "Side Title"));
    mm_dlg_set_text(d, PG_BACK, 1521, sget("BackCoverBackTitle", "Back/CD Title"));
    mm_dlg_set_check(d, PG_BACK, 1535, mm_settings_get_int(SEC, "BackCoverPersonalMessage", 0));
    mm_dlg_set_text(d, PG_BACK, 1368, sget("BackCoverPersonalMessageText", "Personal Message"));
    mm_dlg_set_check(d, PG_BACK, 1536, mm_settings_get_int(SEC, "BackCoverPrintTrackInfo", 1));
    radios(d, PG_LABEL, lb, 2, lb[mm_settings_get_int(SEC, "CdLabelSetting", 0) % 2]);
    snprintf(j->pic[PG_LABEL], sizeof j->pic[0], "%s", sget("CdLabelBitmap", ""));
    mm_dlg_set_check(d, PG_LABEL, 1548, mm_settings_get_int(SEC, "CdLabelTileImage", 0));
    mm_dlg_set_check(d, PG_LABEL, 1547, mm_settings_get_int(SEC, "CdLabelLightenBackground", 0));
    for (int k = 1; k <= 4; k++) mm_dlg_set_text(d, k, pic_edit[k], j->pic[k]);
    if (mm_dlg_check(d, PG_FRONT, 1537) && !j->nart) radios(d, PG_FRONT, fr, 3, fr[0]);
    enables(j);
    show_page(j, PG_FRONT);
    return j;
}
void mm_jcdlg_free(mm_jcdlg *j)
{
    if (!j) return;
    mm_printdlg_free(j->pr);
    for (int i = 0; i < j->nart; i++) mm_canvas_free(&j->art[i]);
    free(j->t);
    mm_dlg_free(j->d);
    free(j);
}
mm_dlg *mm_jcdlg_dialog(mm_jcdlg *j) { return j->d; }
mm_printdlg *mm_jcdlg_printer(mm_jcdlg *j) { return j->pr; }
const char *mm_jcdlg_message(mm_jcdlg *j) { return j->msg; }
void mm_jcdlg_set_picture(mm_jcdlg *j, const char *path)
{
    int pg = mm_dlg_page(j->d);
    if (pg < PG_FRONT || pg > PG_LABEL || !path) return;
    snprintf(j->pic[pg], sizeof j->pic[0], "%s", path);
    mm_dlg_set_text(j->d, pg, pic_edit[pg], path);
}
int mm_jcdlg_event(mm_jcdlg *j, int res)
{
    mm_dlg *d = j->d;
    int r = (res & MM_DLGR_REDRAW) ? MM_JD_REDRAW : 0;
    if (res & MM_DLGR_OK) return MM_JD_PRINT;
    if (res & MM_DLGR_CANCEL) return MM_JD_CLOSE;
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return r;
    int pg, id;
    mm_dlg_last_command(d, &pg, &id);
    if (pg == 0) {
        for (int k = 1; k <= 4; k++) if (id == page_btn[k]) { show_page(j, k); return MM_JD_REDRAW; }
        if (id == 1139) { mm_printdlg_printer_changed(j->pr); return MM_JD_REDRAW; }
        if (!(res & MM_DLGR_COMMAND)) return r;
        if (id == 1025) return mm_dlg_combo_sel(d, 0, 1139) >= 0 ? MM_JD_PROPS : r;
        if (id == 1517) return MM_JD_PREVIEW;
        if (id == 1435) { mm_jcdlg_save(j); return MM_JD_CLOSE; }
        return r;
    }
    if (!(res & MM_DLGR_COMMAND)) return r;
    if (id == 1091) return MM_JD_BROWSE;
    const int *grp = pg == PG_FRONT ? fr : pg == PG_INSIDE ? in : pg == PG_BACK ? bk : lb;
    int ng = pg == PG_FRONT || pg == PG_INSIDE ? 3 : 2;
    for (int i = 0; i < ng; i++) if (id == grp[i]) {
        radios(d, pg, grp, ng, id);
        if (pg == PG_FRONT && id == 1537 && !j->nart) {
            radios(d, pg, grp, ng, fr[0]);
            snprintf(j->msg, sizeof j->msg, "Collage option has been de-selected");
            enables(j);
            return MM_JD_REDRAW | MM_JD_MESSAGE;
        }
        enables(j);
        return MM_JD_REDRAW;
    }
    if (id == 1535) { enables(j); return MM_JD_REDRAW; }
    return r;
}
void mm_jcdlg_request(mm_jcdlg *j, mm_jc_req *q)
{
    mm_dlg *d = j->d;
    static char side[256], btitle[256], msg[1024];
    memset(q, 0, sizeof *q);
    q->layout = mm_dlg_combo_sel(d, 0, 1549) + 1;
    int f = radio_of(d, PG_FRONT, fr, 3);
    q->front = f == 0 ? MM_JC_PICTURE : f == 1 ? MM_JC_COLLAGE : MM_JC_BLANK;
    q->front_pic = j->pic[PG_FRONT];
    q->fill_collage = mm_dlg_check(d, PG_FRONT, 1540);
    q->collage_n = mm_dlg_combo_sel(d, PG_FRONT, 1541) + 1;
    q->art = j->artp; q->nart = j->nart;
    int i = radio_of(d, PG_INSIDE, in, 3);
    q->inside = i == 0 ? MM_JC_PICTURE : i == 1 ? MM_JC_BLANK : MM_JC_SAME_AS_BACK;
    q->inside_pic = j->pic[PG_INSIDE];
    q->inside_lighten = mm_dlg_check(d, PG_INSIDE, 1526);
    q->inside_tracks = mm_dlg_check(d, PG_INSIDE, 1528);
    q->back = radio_of(d, PG_BACK, bk, 2) == 0 ? MM_JC_PICTURE : MM_JC_BLANK;
    q->back_pic = j->pic[PG_BACK];
    q->back_lighten = mm_dlg_check(d, PG_BACK, 1534);
    q->back_tracks = mm_dlg_check(d, PG_BACK, 1536);
    snprintf(side, sizeof side, "%s", mm_dlg_text(d, PG_BACK, 1520));
    snprintf(btitle, sizeof btitle, "%s", mm_dlg_text(d, PG_BACK, 1521));
    snprintf(msg, sizeof msg, "%s", mm_dlg_text(d, PG_BACK, 1368));
    q->side_title = side; q->back_title = btitle;
    q->message = mm_dlg_check(d, PG_BACK, 1535); q->message_text = msg;
    q->label = radio_of(d, PG_LABEL, lb, 2) == 0 ? MM_JC_PICTURE : MM_JC_BLANK;
    q->label_pic = j->pic[PG_LABEL];
    q->label_tile = mm_dlg_check(d, PG_LABEL, 1548);
    q->label_lighten = mm_dlg_check(d, PG_LABEL, 1547);
    q->tracks = j->t; q->ntracks = j->n;
    q->mmart = j->mmart;
    mm_printdlg_paper(j->pr, &q->paper_w, &q->paper_h);
}
mm_jcdoc *mm_jcdlg_build(mm_jcdlg *j)
{
    mm_jc_req q;
    mm_jcdlg_request(j, &q);
    return mm_jc_prepare(&q);
}
void mm_jcdlg_save(mm_jcdlg *j)
{
    mm_jc_req q;
    mm_jcdlg_request(j, &q);
    mm_dlg *d = j->d;
    mm_settings_set_int(SEC, "MediaLayout", q.layout);
    mm_settings_set_int(SEC, "FrontCoverSetting", radio_of(d, PG_FRONT, fr, 3));
    mm_settings_set_str(SEC, "FrontCoverBitmap", j->pic[PG_FRONT]);
    mm_settings_set_int(SEC, "FrontCoverFillCollage", q.fill_collage);
    mm_settings_set_int(SEC, "FrontCoverCollageLayout", q.collage_n);
    mm_settings_set_int(SEC, "InsideCoverSetting", radio_of(d, PG_INSIDE, in, 3));
    mm_settings_set_str(SEC, "InsideCoverBitmap", j->pic[PG_INSIDE]);
    mm_settings_set_int(SEC, "InsideCoverLighten", q.inside_lighten);
    mm_settings_set_int(SEC, "InsideCoverPrintTrackInfo", q.inside_tracks);
    mm_settings_set_int(SEC, "BackCoverSetting", radio_of(d, PG_BACK, bk, 2));
    mm_settings_set_str(SEC, "BackCoverBitmap", j->pic[PG_BACK]);
    mm_settings_set_int(SEC, "BackCoverLighten", q.back_lighten);
    mm_settings_set_str(SEC, "BackCoverSideTitle", q.side_title);
    mm_settings_set_str(SEC, "BackCoverBackTitle", q.back_title);
    mm_settings_set_int(SEC, "BackCoverPersonalMessage", q.message);
    mm_settings_set_str(SEC, "BackCoverPersonalMessageText", q.message_text);
    mm_settings_set_int(SEC, "BackCoverPrintTrackInfo", q.back_tracks);
    mm_settings_set_int(SEC, "CdLabelSetting", radio_of(d, PG_LABEL, lb, 2));
    mm_settings_set_str(SEC, "CdLabelBitmap", j->pic[PG_LABEL]);
    mm_settings_set_int(SEC, "CdLabelTileImage", q.label_tile);
    mm_settings_set_int(SEC, "CdLabelLightenBackground", q.label_lighten);
    mm_settings_save();
}
