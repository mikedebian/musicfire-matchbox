#include "theme.h"
#include "builtin.h"
#include "../gfx/bmp.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static const struct { const char *ctl, *bmp; int rows; } ctl_bmp[] = {
    { "Init", "xpand.bmp", 0 },
    { "PL_PlayButton", "plrbtns1.bmp", 4 },
    { "PL_RecordButton", "plrbtns1.bmp", 4 },
    { "PL_PauseButton", "plrbtns1.bmp", 4 },
    { "PL_StopButton", "plrbtns1.bmp", 4 },
    { "PL_PrevButton", "plrbtns1.bmp", 4 },
    { "PL_NextButton", "plrbtns1.bmp", 4 },
    { "PL_TextButton", "plrbtns2.bmp", 4 },
    { "PL_DatabaseButton", "plrbtns2.bmp", 4 },
    { "PL_IMusicButton", "plpbtns4.bmp", 3 },
    { "GL_MinButton", "glpbtns1.bmp", 3 },
    { "GL_MaxButton", "glpbtns1.bmp", 3 },
    { "GL_CloseButton", "glpbtns1.bmp", 3 },
    { "GL_IconizeButton", "glpbtns1.bmp", 3 },
    { "PL_MMLogoButton", "mmlogobtn.bmp", 3 },
    { "PL_Volume", "plvol01.bmp", 1 },
    { "PL_Progress", "plprog.bmp", 1 },
    { "GL_GenericCheckbox", "lcd.bmp", 4 },
    { "PL_VolumeKnob", "plsl1.bmp", 3 },
    { "PL_ProgressKnob", "plsl2.bmp", 3 },
    { "PLSML_PlayButton", "tinybtns.bmp", 4 },
    { "PLSML_RecordButton", "tinybtns.bmp", 4 },
    { "PLSML_PauseButton", "tinybtns.bmp", 4 },
    { "PLSML_StopButton", "tinybtns.bmp", 4 },
    { "PLSML_PrevButton", "tinybtns.bmp", 4 },
    { "PLSML_NextButton", "tinybtns.bmp", 4 },
    { "PLSML_Volume", "smlvsld.bmp", 1 },
    { "PLSML_Progress", "smlpsld.bmp", 1 },
    { "PLSML_VolumeKnob", "smlvknb.bmp", 3 },
    { "PLSML_ProgressKnob", "smlpknb.bmp", 3 },
    { "PLSML_NormalModeButton", "smlminmx.bmp", 3 },
    { "PLSML_CloseButton", "smlminmx.bmp", 3 },
    { "PLSML_IconizeButton", "smlminmx.bmp", 3 },
    { "PL_TunerButton", "plpbtuner.bmp", 4 },
    { "PL_OEMButton", "plpboem.bmp", 3 },
    { "PL_MusicLibraryButton", "plmltab.bmp", 4 },
    { "PL_RadioButton", "plradiotab.bmp", 4 },
    { "PL_GuideButton", "plguidetab.bmp", 4 },
    { "PL_TrackInfoButton", "plnptab.bmp", 4 },
    { "PL_InfoButton", "plinfobtn.bmp", 3 },
    { "PL_FlyoutButton", "plflyoutbtn.bmp", 3 },
    { "PL_MediaRightButton", "plmrbtn.bmp", 3 },
    { "PL_MediaLeftButton", "plmlbtn.bmp", 3 },
    { "PL_MediaMiddleButton", "plmmbtn.bmp", 3 },
    { "PL_DetachButton", "pldetachbtn.bmp", 3 },
    { "GL_Close2Button", "glclose.bmp", 3 },
    { "L_Close2Button", "lclose.bmp", 0 },
    { "Close2Button", "lose.bmp", 0 },
    { "DB_AddButton", "dbpbtns1.bmp", 3 },
    { "DB_DeleteButton", "dbpbtns1.bmp", 3 },
    { "DB_TagButton", "dbpbtns1.bmp", 3 },
    { "DB_GetMusicButton", "dbpbtns1.bmp", 3 },
    { "DB_OptionButton", "glpbtns1.bmp", 3 },
    { "DB_VScroll", "dbsl01.bmp", 1 },
    { "DB_HScroll", "dbsl02.bmp", 1 },
    { "DB_HScrollKnob", "dbslknb1.bmp", 1 },
    { "DB_VScrollKnob", "plsl2.bmp", 1 },
    { "DB_FindButton", "dbpbfind.bmp", 3 },
    { "DB_AutoDJButton", "dbpbautodj.bmp", 3 },
    { "REC_StartButton", "rcrbtns2.bmp", 4 },
    { "REC_StopButton", "rcrbtns2.bmp", 4 },
    { "REC_PauseButton", "rcrbtns2.bmp", 4 },
    { "REC_CancelButton", "rcrbtns2.bmp", 4 },
    { "REC_EjectButton", "rcrbtns2.bmp", 4 },
    { "REC_AllButton", "rcpbtns2.bmp", 3 },
    { "REC_NoneButton", "rcpbtns2.bmp", 3 },
    { "REC_RefreshButton", "rcpbtns2.bmp", 3 },
    { "REC_VScroll", "dbsl01.bmp", 1 },
    { "REC_VScrollKnob", "plsl2.bmp", 1 },
    { "PLS_DockButton", "pl_attach.bmp", 3 },
    { "PLS_UndockButton", "pl_detach.bmp", 3 },
    { "PLS_ExpandButton", "pl_expand.bmp", 3 },
    { "PLS_CollapseButton", "pl_collapse.bmp", 3 },
    { "PLS_OpenButton", "pl_open.bmp", 3 },
    { "PLS_SaveButton", "pl_save.bmp", 3 },
    { "PLS_ClearButton", "pl_clear.bmp", 3 },
    { "PLS_CDRButton", "pl_cdburn.bmp", 3 },
    { "PLS_ShuffleButton", "pl_shuffle.bmp", 3 },
    { "PLS_RepeatButton", "pl_repeat.bmp", 4 },
    { "PLS_CDDriveButton", "pl_cddrive.bmp", 3 },
    { "PLS_ShuffleButtonCD", "pl_shuffle.bmp", 3 },
    { "PLS_RepeatButtonCD", "pl_repeat.bmp", 4 },
    { "PLS_TabFilesButton", "pl_filetab.bmp", 4 },
    { "PLS_TabRadioButton", "pl_radiotab.bmp", 4 },
    { "PLS_TabCDButton", "pl_cdtab.bmp", 4 },
    { "TI_LyricsButton", "tbrbtns1.bmp", 4 },
    { "TI_NotesButton", "tbrbtns1.bmp", 4 },
    { "TI_BiosButton", "tbrbtns1.bmp", 4 },
    { "TI_BuyCDButton", "tbpbtns1.bmp", 3 },
    { "TI_TagButton", "dbpbtns1.bmp", 3 },
    { "TI_OnlineButton", "tbrbtns1.bmp", 4 },
    { "GL_GenericButton", "genbtn.bmp", 3 },
    { "BR_BackButton", "g_backbtn.bmp", 3 },
    { "BR_NextButton", "g_forwardbtn.bmp", 3 },
    { "BR_StopButton", "g_stopbtn.bmp", 3 },
    { "BR_RefreshButton", "g_refreshbtn.bmp", 3 },
    { "BR_HomeButton", "g_homebtn.bmp", 3 },
    { "BR_SearchButton", "g_searchbtn.bmp", 3 },
    { "BR_BuyCDButton", "g_buycdbtn.bmp", 3 },
    { "R_BuyCDButton", "_buycdbtn.bmp", 0 },
    { "BuyCDButton", "uycdbtn.bmp", 0 },
    { "CDButton", "dbtn.bmp", 0 },
    { "DButton", "btn.bmp", 0 },
    { "Button", "tn.bmp", 0 },
    { "EXP_CollapseButton", "expcollapse.bmp", 3 },
    { "EXP_UndockButton", "expdock.bmp", 3 },
    { "EXP_MusicLibraryButton", "expmltab.bmp", 4 },
    { "EXP_RadioButton", "expradiotab.bmp", 4 },
    { "EXP_GuideButton", "expguidetab.bmp", 4 },
    { "EXP_TrackInfoButton", "expnptab.bmp", 4 },
    { "EXP_ExpandButton", "expexpand.bmp", 3 },
    { "XP_ExpandButton", "xpexpand.bmp", 0 },
    { "P_ExpandButton", "pexpand.bmp", 0 },
    { "ExpandButton", "xpand.bmp", 0 },
    { "RADIO_EmailButton", "r_emailbtn.bmp", 3 },
    { "RADIO_BuyCDButton", "r_buycdbtn.bmp", 3 },
    { "RADIO_BackButton", "r_backbtn.bmp", 3 },
    { "RADIO_NextButton", "r_forwardbtn.bmp", 3 },
    { "ADIO_NextButton", "_forwardbtn.bmp", 0 },
    { "DIO_NextButton", "forwardbtn.bmp", 0 },
    { "IO_NextButton", "orwardbtn.bmp", 0 },
    { "O_NextButton", "rwardbtn.bmp", 0 },
    { "NextButton", "ardbtn.bmp", 0 },
    { "MMJBPlayer", "mmplbk.bmp", 1 },
    { "MMJBPlayerBig", "mmplbk3.bmp", 1 },
    { "MMJBPlayerSmall", "mmplbk.bmp", 1 },
    { "MMJBRecorder", "mmrecbk.bmp", 1 },
    { "MMJBDatabase", "mmdbbk.bmp", 1 },
    { "MMJBTrackInfo", "mmtbbk.bmp", 1 },
    { "MMJBPlaylist", "mmlsbk.bmp", 1 },
    { "MJBPlaylist", "mlsbk.bmp", 0 },
    { "JBPlaylist", "lsbk.bmp", 0 },
    { "BPlaylist", "sbk.bmp", 0 },
    { "Playlist", "bk.bmp", 0 },
    { NULL, NULL, 0 }
};
typedef struct bmpent { char *name; mm_canvas c; int ok; struct bmpent *next; } bmpent;
struct mm_theme { char *dir; mm_ini *ini; bmpent *cache; const mm_builtin_skin *bi; };
const char *mm_theme_control_bitmap(const char *ctl)
{
    for (int i = 0; ctl_bmp[i].ctl; i++)
        if (!strcasecmp(ctl_bmp[i].ctl, ctl)) return ctl_bmp[i].bmp;
    return NULL;
}
int mm_theme_control_rows(const char *ctl)
{
    for (int i = 0; ctl_bmp[i].ctl; i++)
        if (!strcasecmp(ctl_bmp[i].ctl, ctl)) return ctl_bmp[i].rows;
    return 1;
}
static char *resolve_ci(const char *dir, const char *name)
{
    DIR *d = opendir(dir);
    if (!d) return NULL;
    struct dirent *de;
    char *out = NULL;
    while ((de = readdir(d))) {
        if (!strcasecmp(de->d_name, name)) {
            size_t n = strlen(dir) + strlen(de->d_name) + 2;
            out = malloc(n);
            snprintf(out, n, "%s/%s", dir, de->d_name);
            break;
        }
    }
    closedir(d);
    return out;
}
mm_theme *mm_theme_load(const char *dir)
{
    struct stat st;
    if (stat(dir, &st) || !S_ISDIR(st.st_mode)) {
        const char *b = strrchr(dir, '/');
        const mm_builtin_skin *bi = mm_builtin_find(b ? b + 1 : dir);
        const mm_builtin_file *f = mm_builtin_file_find(bi, "mmtheme.ini");
        if (!f) return NULL;
        mm_theme *t = calloc(1, sizeof *t);
        t->dir = strdup(dir);
        t->bi = bi;
        t->ini = mm_ini_parse((const char *)f->start, (size_t)(f->end - f->start));
        if (!t->ini) { mm_theme_free(t); return NULL; }
        return t;
    }
    char *ip = resolve_ci(dir, "mmtheme.ini");
    if (!ip) return NULL;
    mm_theme *t = calloc(1, sizeof *t);
    t->dir = strdup(dir);
    t->ini = mm_ini_load(ip);
    free(ip);
    if (!t->ini) { mm_theme_free(t); return NULL; }
    return t;
}
int mm_theme_file(const mm_theme *t, const char *file, char *out, size_t n)
{
    if (!t || !file) return -1;
    if (!t->bi) {
        char *p = resolve_ci(t->dir, file);
        if (!p) return -1;
        snprintf(out, n, "%s", p);
        free(p);
        return 0;
    }
    const mm_builtin_file *f = mm_builtin_file_find(t->bi, file);
    if (!f) return -1;
    const char *rd = getenv("XDG_RUNTIME_DIR");
    char d[1024];
    if (rd && *rd) snprintf(d, sizeof d, "%s/builtin-skins", rd);
    else snprintf(d, sizeof d, "/tmp/builtin-skins-%u", (unsigned)getuid());
    char sd[1400];
    snprintf(sd, sizeof sd, "%s/%s", d, t->bi->name);
    const char *lv[2] = { d, sd };
    for (int i = 0; i < 2; i++) {
        struct stat ds;
        if (mkdir(lv[i], 0700) && errno != EEXIST) return -1;
        if (lstat(lv[i], &ds) || !S_ISDIR(ds.st_mode) || ds.st_uid != getuid() || (ds.st_mode & 022)) return -1;
    }
    snprintf(out, n, "%s/%s", sd, f->name);
    size_t len = (size_t)(f->end - f->start);
    struct stat st;
    if (!lstat(out, &st) && S_ISREG(st.st_mode) && (size_t)st.st_size == len) return 0;
    char tmp[1500];
    snprintf(tmp, sizeof tmp, "%s.%d", out, (int)getpid());
    FILE *w = fopen(tmp, "wb");
    if (!w) return -1;
    int ok = fwrite(f->start, 1, len, w) == len;
    if (fclose(w) || !ok || rename(tmp, out)) { unlink(tmp); return -1; }
    return 0;
}
void mm_theme_free(mm_theme *t)
{
    if (!t) return;
    while (t->cache) { bmpent *n = t->cache->next; mm_canvas_free(&t->cache->c); free(t->cache->name); free(t->cache); t->cache = n; }
    mm_ini_free(t->ini);
    free(t->dir);
    free(t);
}
const mm_ini *mm_theme_ini(const mm_theme *t) { return t->ini; }
const mm_canvas *mm_theme_bitmap(mm_theme *t, const char *file)
{
    if (!file || !*file) return NULL;
    for (bmpent *e = t->cache; e; e = e->next)
        if (!strcasecmp(e->name, file)) return e->ok ? &e->c : NULL;
    bmpent *e = calloc(1, sizeof *e);
    e->name = strdup(file);
    if (t->bi) {
        const mm_builtin_file *f = mm_builtin_file_find(t->bi, file);
        e->ok = f && mm_bmp_decode(f->start, (size_t)(f->end - f->start), &e->c) == 0;
    } else {
        char *p = resolve_ci(t->dir, file);
        e->ok = p && mm_bmp_load(p, &e->c) == 0;
        free(p);
    }
    if (!e->ok) fprintf(stderr, "mfmb: theme bitmap '%s' not found/unsupported\n", file);
    e->next = t->cache; t->cache = e;
    return e->ok ? &e->c : NULL;
}
uint32_t mm_theme_color(const mm_theme *t, const char *sec, const char *key, uint32_t def)
{
    int v[3];
    if (mm_ini_ints(t->ini, sec, key, v, 3) == 3 ||
        mm_ini_ints(t->ini, "MMJB_WideDefaults", key, v, 3) == 3)
        return mm_rgb(v[0], v[1], v[2]);
    return def;
}
int mm_theme_ui_int(const mm_theme *t, const char *sec, const char *key)
{
    const char *v = mm_ini_get(t->ini, sec, key);
    int r = v ? atoi(v) : MM_THEME_NOINT;
    if (r == MM_THEME_NOINT) { v = mm_ini_get(t->ini, "MMJB_WideDefaults", key); r = v ? atoi(v) : MM_THEME_NOINT; }
    return r;
}
int mm_theme_dim(const mm_theme *t, const char *sec, mm_rect *out)
{
    int v[4];
    if (mm_ini_ints(t->ini, sec, "Dimension", v, 4) != 4) return 0;
    *out = mm_rect_ltrb(v[0], v[1], v[2], v[3]);
    return out->w > 0 && out->h > 0;
}
int mm_theme_corner(const mm_theme *t, const char *sec, const char *key, int *pts, int max_pts)
{
    const char *v = mm_ini_get(t->ini, sec, key);
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", (v && *v) ? v : "1,-1,-1");
    char *save = NULL, *tok = strtok_r(buf, " ,", &save);
    if (!tok) return 0;
    int n = atoi(tok);
    if (n <= 0 || n > max_pts) return 0;
    for (int i = 0; i < n; i++) {
        char *x = strtok_r(NULL, " ,", &save);
        char *y = x ? strtok_r(NULL, " ,", &save) : NULL;
        if (!x) return 0;
        pts[i * 2] = atoi(x);
        pts[i * 2 + 1] = y ? atoi(y) : 0;
    }
    return n;
}
static int hexval(int ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}
int mm_theme_small_region(mm_theme *t, const mm_canvas *bkg, mm_rects *out)
{
    const mm_ini *ini = t->ini;
    int dlen = mm_ini_int(ini, "MMJBPlayerSmall", "DLen", 0);
    const char *hex = mm_ini_get(ini, "MMJBPlayerSmall", "Data");
    if (dlen >= 32 && hex && (int)strlen(hex) >= 2 * (dlen + 1)) {
        unsigned char *b = malloc((size_t)dlen + 1);
        int ok = 1;
        unsigned sum = 0;
        for (int i = 0; i <= dlen && ok; i++) {
            int hi = hexval(hex[2 * i]), lo = hexval(hex[2 * i + 1]);
            if (hi < 0 || lo < 0) ok = 0; else b[i] = (unsigned char)(hi << 4 | lo);
            if (ok && i < dlen) sum += b[i];
        }
        if (ok && (sum & 0xff) == b[dlen]) {
            unsigned n = b[8] | b[9] << 8 | b[10] << 16 | (unsigned)b[11] << 24;
            for (unsigned i = 0; i < n && 32 + 16 * (i + 1) <= (unsigned)dlen; i++) {
                const unsigned char *p = b + 32 + 16 * i;
                int v[4];
                for (int k = 0; k < 4; k++)
                    v[k] = (int)(p[4 * k] | p[4 * k + 1] << 8 | p[4 * k + 2] << 16 | (unsigned)p[4 * k + 3] << 24);
                mm_rects_add(out, mm_rect_ltrb(v[0], v[1], v[2], v[3]));
            }
            free(b);
            if (out->n) return out->n;
        } else free(b);
    }
    if (!bkg) return 0;
    const uint32_t key = 0xff00ff;
    for (int y = 1; y < bkg->h; y++) {
        const uint32_t *row = bkg->px + (size_t)y * bkg->stride;
        int x = 0;
        while (x < bkg->w) {
            while (x < bkg->w && (row[x] & 0xffffff) == key) x++;
            int x0 = x;
            while (x < bkg->w && (row[x] & 0xffffff) != key) x++;
            if (x > x0) mm_rects_add(out, (mm_rect){ x0, y, x - x0, 1 });
        }
    }
    return out->n;
}
