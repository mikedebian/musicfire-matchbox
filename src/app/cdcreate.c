#define _GNU_SOURCE
#include "cdcreate.h"
#include "settings.h"
#include "../cd/burner.h"
#include "../audio/decoder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#define CD_SECS (74 * 60)
#define CD_AUDIO ((long long)CD_SECS * 176400)
#define CD_DATA (650LL << 20)
#define GAP_BYTES (150LL * 2352)
typedef struct { char *path, *name; long long file, audio; int ok; } song;
struct mm_cdc {
    mm_dlg *d;
    song *s; int n;
    int expanded;
    mm_burn_drive drv[8]; int ndrv;
    int speeds[16], nspeeds;
    char tmpdir[1024];
    char msg[600];
    mm_burner *b;
    int beep, testing_only;
};
#define SETUP_ID(i) (1457 + (i))
static int data_mode(mm_cdc *c) { return mm_dlg_check(c->d, 0, 1464); }
static void size_text(char *o, size_t n, long long b)
{
    if (b < (1 << 20)) snprintf(o, n, "%lld kB", (b + 1023) >> 10);
    else snprintf(o, n, "%lld MB", (b + (1 << 19)) >> 20);
}
static void fill_list(mm_cdc *c)
{
    int keep_top = 0;
    (void)keep_top;
    unsigned char *chk = malloc((size_t)c->n + 1);
    int old = mm_dlg_list_count(c->d, 0, 1025);
    for (int i = 0; i < c->n; i++) chk[i] = i < old ? (unsigned char)mm_dlg_list_checked(c->d, 0, 1025, i) : 1;
    mm_dlg_list_clear(c->d, 0, 1025);
    for (int i = 0; i < c->n; i++) {
        char sz[32], row[1200];
        song *s = &c->s[i];
        long long b = data_mode(c) ? s->file : s->audio;
        if (b > 0) size_text(sz, sizeof sz, b); else snprintf(sz, sizeof sz, "?");
        snprintf(row, sizeof row, "%s\t%s", s->name, sz);
        mm_dlg_list_add(c->d, 0, 1025, row);
        mm_dlg_list_set_checked(c->d, 0, 1025, i, chk[i]);
    }
    free(chk);
}
static void space(mm_cdc *c)
{
    if (c->b) return;
    int data = data_mode(c), tracks = 0;
    long long used = 0;
    for (int i = 0; i < c->n; i++) {
        if (!mm_dlg_list_checked(c->d, 0, 1025, i)) continue;
        used += data ? c->s[i].file : c->s[i].audio;
        if (!data && tracks && mm_dlg_check(c->d, 0, 1037)) used += GAP_BYTES;
        tracks++;
    }
    long long cap = data ? CD_DATA : CD_AUDIO;
    int pct = (int)(used * 100 / cap), umb = (int)(used >> 20), cmb = (int)(cap >> 20);
    char t[160];
    if (used <= cap) snprintf(t, sizeof t, "%d %% (%d tracks, %d MB, %d MB left)", pct, tracks, umb, cmb - umb);
    else snprintf(t, sizeof t, "%d %% (%d tracks, %d MB, %d MB over)", pct, tracks, umb, umb - cmb);
    mm_dlg_set_text(c->d, 0, 1031, t);
    mm_dlg_set_progress(c->d, 0, 1031, (int)(used > cap ? 1000 : used * 1000 / cap));
    mm_dlg_set_progress_color(c->d, 0, 1031, used > cap ? 0xffe00000u : 0xff00e000u);
    mm_dlg_set_visible(c->d, 0, 1469, !data);
    mm_dlg_set_visible(c->d, 0, 1468, !data);
    long long left = (cap - used) / 176400;
    if (left < 0) left = 0;
    snprintf(t, sizeof t, "%02lld:%02lld", left / 60, left % 60);
    mm_dlg_set_text(c->d, 0, 1468, t);
}
static void enables(mm_cdc *c)
{
    int busy = c->b != NULL, data = data_mode(c), drive = c->ndrv > 0;
    static const int all[] = { 1463, 1464, 1425, 1024, 1026, 1152, 1029, 1025, 1457, 1458, 1459, 1032, 1034, 1036, 1038, 1039, 1037, 1467, 1010, 1043, 1435, 9 };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) mm_dlg_enable(c->d, 0, all[i], !busy);
    if (!busy) {
        mm_dlg_enable(c->d, 0, 1024, drive);
        mm_dlg_enable(c->d, 0, 1032, drive);
        for (int i = 0; i < 3; i++) mm_dlg_enable(c->d, 0, SETUP_ID(i), drive);
        int cache = mm_dlg_check(c->d, 0, 1038);
        mm_dlg_enable(c->d, 0, 1039, cache);
        mm_dlg_enable(c->d, 0, 1417, cache);
        mm_dlg_enable(c->d, 0, 1037, !data); mm_dlg_enable(c->d, 0, 1467, !data); mm_dlg_enable(c->d, 0, 1010, !data);
        int hd = !data && mm_dlg_check(c->d, 0, 1010);
        mm_dlg_enable(c->d, 0, 1043, hd); mm_dlg_enable(c->d, 0, 1042, hd); mm_dlg_enable(c->d, 0, 1481, !data);
    }
    mm_dlg_enable(c->d, 0, 1416, 0);
    mm_dlg_enable(c->d, 0, 1559, 0);
    mm_dlg_enable(c->d, 0, 1434, !busy);
    mm_dlg_set_text(c->d, 0, 1044, busy ? "Cancel" : "Create CD");
}
static void cache_label(mm_cdc *c)
{
    char t[16];
    snprintf(t, sizeof t, "%d MB", mm_dlg_track(c->d, 0, 1039));
    mm_dlg_set_text(c->d, 0, 1417, t);
}
static void speeds(mm_cdc *c)
{
    mm_dlg_combo_clear(c->d, 0, 1032);
    mm_dlg_combo_add(c->d, 0, 1032, "MAX");
    c->nspeeds = 0;
    int sel = mm_dlg_combo_sel(c->d, 0, 1024);
    if (sel >= 0 && sel < c->ndrv && strncmp(c->drv[sel].addr, "stdio:", 6))
        c->nspeeds = mm_burn_speeds(c->drv[sel].addr, c->speeds, 16);
    int want = mm_settings_get_int("CDCreate", "Speed", 0), pick = 0;
    for (int i = 0; i < c->nspeeds; i++) {
        char t[32];
        snprintf(t, sizeof t, "%dx", (c->speeds[i] * 10 + 882) / 1764);
        mm_dlg_combo_add(c->d, 0, 1032, t);
        if (c->speeds[i] == want) pick = i + 1;
    }
    mm_dlg_combo_set_sel(c->d, 0, 1032, pick);
}
static void song_init(song *s, const char *path, const char *name)
{
    memset(s, 0, sizeof *s);
    s->path = strdup(path);
    s->name = strdup(name && *name ? name : path);
    struct stat st;
    s->ok = !strstr(path, "://") && !stat(path, &st) && S_ISREG(st.st_mode) && mm_decoder_format_of(path);
    if (s->ok) {
        s->file = st.st_size;
        long long f = mm_burn_audio_frames(path);
        s->audio = f > 0 ? f * 4 : 0;
    }
}
void mm_cdc_add(mm_cdc *c, const char *path, const char *name)
{
    song s;
    song_init(&s, path, name);
    if (!s.ok) { free(s.path); free(s.name); return; }
    c->s = realloc(c->s, sizeof *c->s * (size_t)(c->n + 1));
    c->s[c->n++] = s;
    fill_list(c);
    space(c);
}
mm_cdc *mm_cdc_new(char *const *paths, char *const *names, int n)
{
    char data[200] = "Data (";
    const mm_dec_format *f = mm_decoder_formats();
    for (int i = 0; f[i].name; i++) snprintf(data + strlen(data), sizeof data - strlen(data), "%s%s", i ? ", " : "", f[i].short_name);
    strncat(data, ")", sizeof data - strlen(data) - 1);
    mm_dlg_tpl_move(208, 1464, 53, 22, 190, 10);
    mm_dlg *d = mm_dlg_new(208);
    if (!d) return NULL;
    mm_cdc *c = calloc(1, sizeof *c);
    c->d = d;
    mm_dlg_set_text(d, 0, 1464, data);
    static const char *cols[3] = { "x", "Song Name", "Size" };
    static const int cw[3] = { 18, 254, 70 };
    mm_dlg_list_set_columns(d, 0, 1025, cols, cw, 3, 1);
    int skipped = 0;
    for (int i = 0; i < n; i++) {
        song s;
        song_init(&s, paths[i], names ? names[i] : NULL);
        if (!s.ok) { free(s.path); free(s.name); skipped++; continue; }
        c->s = realloc(c->s, sizeof *c->s * (size_t)(c->n + 1));
        c->s[c->n++] = s;
    }
    if (skipped) snprintf(c->msg, sizeof c->msg, "%d playlist entr%s cannot go on a CD (a CD track, a stream or a missing file) and %s left out.",
                          skipped, skipped == 1 ? "y" : "ies", skipped == 1 ? "is" : "are");
    c->ndrv = mm_burn_scan(c->drv, 8);
    if (!c->ndrv) mm_dlg_combo_add(d, 0, 1024, "Not Available");
    for (int i = 0; i < c->ndrv; i++) mm_dlg_combo_add(d, 0, 1024, c->drv[i].name);
    mm_dlg_combo_set_sel(d, 0, 1024, 0);
    int data_on = mm_settings_get_int("CDCreate", "Data", 0);
    mm_dlg_set_check(d, 0, 1463, !data_on); mm_dlg_set_check(d, 0, 1464, data_on);
    int setup = mm_settings_get_int("CDCreate", "Setup", 1);
    for (int i = 0; i < 3; i++) mm_dlg_set_check(d, 0, SETUP_ID(i), i == setup);
    mm_dlg_set_check(d, 0, 1034, mm_settings_get_int("CDCreate", "Beep", 1));
    mm_dlg_set_check(d, 0, 1036, mm_settings_get_int("CDCreate", "Eject", 0));
    mm_dlg_set_check(d, 0, 1038, mm_settings_get_int("CDCreate", "Cache", 1));
    mm_dlg_combo_add(d, 0, 1416, "Low"); mm_dlg_combo_add(d, 0, 1416, "Normal"); mm_dlg_combo_add(d, 0, 1416, "High");
    mm_dlg_combo_set_sel(d, 0, 1416, 1);
    mm_dlg_set_track(d, 0, 1039, mm_settings_get_int("CDCreate", "CacheMB", 4), 1, 32);
    mm_dlg_set_check(d, 0, 1037, mm_settings_get_int("CDCreate", "Gap2", 0));
    int hd = mm_settings_get_int("CDCreate", "HDCache", 0);
    mm_dlg_set_check(d, 0, 1467, !hd); mm_dlg_set_check(d, 0, 1010, hd);
    const char *td = mm_settings_get_str("CDCreate", "TempDir"), *tmp = getenv("TMPDIR");
    snprintf(c->tmpdir, sizeof c->tmpdir, "%s", td && *td ? td : tmp && *tmp ? tmp : "/tmp");
    mm_dlg_set_text(d, 0, 1042, c->tmpdir);
    mm_dlg_set_text(d, 0, 1426, "");
    speeds(c);
    c->expanded = 0;
    mm_dlg_set_width_du(d, 253);
    mm_dlg_set_text(d, 0, 1425, "Options >>");
    cache_label(c);
    fill_list(c);
    space(c);
    enables(c);
    return c;
}
void mm_cdc_free(mm_cdc *c)
{
    if (!c) return;
    mm_burn_free(c->b);
    for (int i = 0; i < c->n; i++) { free(c->s[i].path); free(c->s[i].name); }
    free(c->s);
    mm_dlg_free(c->d);
    free(c);
}
mm_dlg *mm_cdc_dialog(mm_cdc *c) { return c->d; }
const char *mm_cdc_message(mm_cdc *c) { return c->msg; }
int mm_cdc_fd(mm_cdc *c) { return c->b ? mm_burn_fd(c->b) : -1; }
int mm_cdc_beep(mm_cdc *c) { return c->beep; }
void mm_cdc_set_tmpdir(mm_cdc *c, const char *dir)
{
    snprintf(c->tmpdir, sizeof c->tmpdir, "%s", dir);
    mm_dlg_set_text(c->d, 0, 1042, c->tmpdir);
}
static void save(mm_cdc *c)
{
    int setup = 1;
    for (int i = 0; i < 3; i++) if (mm_dlg_check(c->d, 0, SETUP_ID(i))) setup = i;
    int sp = mm_dlg_combo_sel(c->d, 0, 1032);
    mm_settings_set_int("CDCreate", "Data", data_mode(c));
    mm_settings_set_int("CDCreate", "Setup", setup);
    mm_settings_set_int("CDCreate", "Speed", sp > 0 && sp <= c->nspeeds ? c->speeds[sp - 1] : 0);
    mm_settings_set_int("CDCreate", "Beep", mm_dlg_check(c->d, 0, 1034));
    mm_settings_set_int("CDCreate", "Eject", mm_dlg_check(c->d, 0, 1036));
    mm_settings_set_int("CDCreate", "Cache", mm_dlg_check(c->d, 0, 1038));
    mm_settings_set_int("CDCreate", "CacheMB", mm_dlg_track(c->d, 0, 1039));
    mm_settings_set_int("CDCreate", "Gap2", mm_dlg_check(c->d, 0, 1037));
    mm_settings_set_int("CDCreate", "HDCache", mm_dlg_check(c->d, 0, 1010));
    mm_settings_set_str("CDCreate", "TempDir", c->tmpdir);
    mm_settings_save();
}
static int create(mm_cdc *c)
{
    int data = data_mode(c), tracks = 0;
    long long used = 0;
    for (int i = 0; i < c->n; i++) if (mm_dlg_list_checked(c->d, 0, 1025, i)) { tracks++; used += data ? c->s[i].file : c->s[i].audio + (tracks > 1 && mm_dlg_check(c->d, 0, 1037) ? GAP_BYTES : 0); }
    const char *m = NULL;
    if (!c->ndrv) m = "You can only create a CD if you have a CD-R drive";
    else if (!tracks) m = "You have not selected any files to be burned";
    else if (!data && tracks > 99) m = "You have selected too many tracks.\nYou can only have 99 tracks on an audio CD";
    else if (data && tracks > 255) m = "You have selected too many tracks.\nYou can only have 255 tracks on a data CD";
    else if (used > (data ? CD_DATA : CD_AUDIO)) m = "Trying to put too much data on the compact disc";
    if (!m && !data && mm_dlg_check(c->d, 0, 1010)) {
        struct statvfs sv;
        if (access(c->tmpdir, W_OK) || statvfs(c->tmpdir, &sv)) m = "The temporary directory you have selected is invalid.\nPlease change the directory and try again.";
        else {
            long long have = (long long)sv.f_bavail * (long long)sv.f_frsize;
            if (used > have) {
                int nm = (int)((used + (1 << 20) - 1) >> 20), hm = (int)(have >> 20);
                snprintf(c->msg, sizeof c->msg, "You do not have enough available disk space\nYou need %d MB, you have %d MB, you need to free up %d MB", nm, hm, nm - hm);
                return MM_CDC_MESSAGE;
            }
        }
    }
    if (m) { snprintf(c->msg, sizeof c->msg, "%s", m); return MM_CDC_MESSAGE; }
    snprintf(c->msg, sizeof c->msg, "Make sure you have a blank CD in the\nCD-R drive before continuing");
    return MM_CDC_ASK_BLANK;
}
int mm_cdc_start(mm_cdc *c)
{
    mm_burn_job j;
    memset(&j, 0, sizeof j);
    j.data = data_mode(c);
    j.files = calloc((size_t)c->n + 1, sizeof *j.files);
    for (int i = 0; i < c->n; i++) if (mm_dlg_list_checked(c->d, 0, 1025, i)) j.files[j.n++] = c->s[i].path;
    j.mode = MM_BURN_TEST_WRITE;
    for (int i = 0; i < 3; i++) if (mm_dlg_check(c->d, 0, SETUP_ID(i))) j.mode = i;
    int sp = mm_dlg_combo_sel(c->d, 0, 1032);
    j.speed_kbs = sp > 0 && sp <= c->nspeeds ? c->speeds[sp - 1] : 0;
    j.eject = mm_dlg_check(c->d, 0, 1036);
    j.cache_mb = mm_dlg_check(c->d, 0, 1038) ? mm_dlg_track(c->d, 0, 1039) : 0;
    j.gap2 = !j.data && mm_dlg_check(c->d, 0, 1037);
    j.hdcache = !j.data && mm_dlg_check(c->d, 0, 1010);
    snprintf(j.tmpdir, sizeof j.tmpdir, "%s", c->tmpdir);
    snprintf(j.volid, sizeof j.volid, "MFMB");
    int drv = mm_dlg_combo_sel(c->d, 0, 1024);
    if (drv < 0 || drv >= c->ndrv) drv = 0;
    save(c);
    c->testing_only = j.mode == MM_BURN_TEST;
    c->b = mm_burn_start(c->drv[drv].addr, &j);
    free(j.files);
    if (!c->b) { snprintf(c->msg, sizeof c->msg, "Burn did not start"); return MM_CDC_MESSAGE; }
    mm_dlg_set_text(c->d, 0, 1442, "Preparing CD-ROM Drive...");
    mm_dlg_set_progress(c->d, 0, 1031, 0);
    mm_dlg_set_progress_color(c->d, 0, 1031, 0xff00e000u);
    enables(c);
    return MM_CDC_WATCH | MM_CDC_REDRAW;
}
int mm_cdc_poll(mm_cdc *c)
{
    int r = 0;
    mm_burn_event e;
    while (c->b && mm_burn_poll(c->b, &e)) {
        char t[400];
        switch (e.kind) {
        case MM_BURN_EV_PHASE:
            mm_dlg_set_text(c->d, 0, 1442, e.testing ? "Testing Phase Progress:" : "Writing Phase Progress:");
            mm_dlg_set_text(c->d, 0, 1031, e.text);
            r |= MM_CDC_REDRAW;
            break;
        case MM_BURN_EV_PROGRESS:
            snprintf(t, sizeof t, "%s %d %%", e.testing ? "Testing" : "Writing", e.permille / 10);
            mm_dlg_set_progress(c->d, 0, 1031, e.permille);
            mm_dlg_set_text(c->d, 0, 1031, t);
            r |= MM_CDC_REDRAW;
            break;
        case MM_BURN_EV_DONE:
            if (e.cancelled) snprintf(c->msg, sizeof c->msg, "You have cancelled CD Creation.");
            else if (e.ok) snprintf(c->msg, sizeof c->msg, "%s", c->testing_only ? "CD Test Creation Successfully Completed!" : "CD Creation Successfully Completed!");
            else snprintf(c->msg, sizeof c->msg, "CD Creation was Unsuccessful!\n\n%s", e.text);
            c->beep = !e.cancelled && mm_dlg_check(c->d, 0, 1034);
            mm_burn_free(c->b); c->b = NULL;
            mm_dlg_set_text(c->d, 0, 1442, "CD-ROM Disc Space");
            enables(c);
            space(c);
            return r | MM_CDC_DONE | MM_CDC_MESSAGE | MM_CDC_REDRAW;
        }
    }
    return r;
}
int mm_cdc_event(mm_cdc *c, int res)
{
    int pg = 0, id = 0;
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) mm_dlg_last_command(c->d, &pg, &id);
    if (res & MM_DLGR_CANCEL) { if (c->b) { mm_burn_cancel(c->b); return MM_CDC_REDRAW; } return MM_CDC_CLOSE; }
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return res & MM_DLGR_REDRAW ? MM_CDC_REDRAW : 0;
    if (c->b) {
        if (id == 1044) { mm_burn_cancel(c->b); mm_dlg_set_text(c->d, 0, 1442, "Creation Process Cancelled"); }
        return MM_CDC_REDRAW;
    }
    switch (id) {
    case 1463: case 1464: fill_list(c); space(c); enables(c); return MM_CDC_REDRAW;
    case 1425:
        c->expanded = !c->expanded;
        mm_dlg_set_width_du(c->d, c->expanded ? 460 : 253);
        mm_dlg_set_text(c->d, 0, 1425, c->expanded ? "<< Options" : "Options >>");
        return MM_CDC_RESIZE | MM_CDC_REDRAW;
    case 1024: speeds(c); return MM_CDC_REDRAW;
    case 1025: space(c); return MM_CDC_REDRAW;
    case 1152: for (int i = 0; i < c->n; i++) mm_dlg_list_set_checked(c->d, 0, 1025, i, 1); space(c); return MM_CDC_REDRAW;
    case 1029: for (int i = 0; i < c->n; i++) mm_dlg_list_set_checked(c->d, 0, 1025, i, 0); space(c); return MM_CDC_REDRAW;
    case 1026: return MM_CDC_ADD_SONG;
    case 1037: space(c); return MM_CDC_REDRAW;
    case 1038: case 1467: case 1010: enables(c); return MM_CDC_REDRAW;
    case 1039: cache_label(c); return MM_CDC_REDRAW;
    case 1043: return MM_CDC_PICK_DIR;
    case 1044: return create(c);
    case 1434: return MM_CDC_PRINT_INSERT;
    case 1435: save(c); return MM_CDC_CLOSE;
    case 9: return MM_CDC_HELP;
    }
    return MM_CDC_REDRAW;
}
int mm_cdc_checked(mm_cdc *c, const char **paths, int max)
{
    int k = 0;
    for (int i = 0; i < c->n && k < max; i++) if (mm_dlg_list_checked(c->d, 0, 1025, i)) paths[k++] = c->s[i].path;
    return k;
}
