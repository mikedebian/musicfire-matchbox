#define _GNU_SOURCE
#include "options.h"
#include "settings.h"
#include "../audio/devices.h"
#include "../ui/dialog.h"
#include "tags.h"
#include "library.h"
#include "assoc.h"
#include "trayctl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const int page_ids[] = { 135, 103, 148, 130, 136 };
#define NPAGES (int)(sizeof page_ids / sizeof page_ids[0])
static const struct { int dlg, ctl; const char *val; } defaults[] = {
    { 103, 1154, "5" }, { 103, 1155, "5" }, { 103, 1497, "1" },
    { 148, 1123, "1" }, { 148, 1092, "1" }, { 148, 1110, "1" },
    { 136, 1188, "1" }, { 136, 1393, "30" },
    { 135, 1340, "0" }, { 135, 1341, "1" }, { 135, 1342, "1" }, { 135, 1343, "1" }, { 135, 1348, "0" },
    { 135, 1430, "1" }, { 135, 1203, "0" },
    { 130, 1217, "1" }, { 130, 1216, "1" }, { 130, 1589, "1" }, { 130, 1027, "1" }, { 130, 1029, "1" },
    { 130, 1032, "1" },
    { 148, 1165, "50" }, { 148, 1166, "13" }, { 148, 1167, "16" },
    { 148, 1118, "0" }, { 148, 1120, "0" },
    { 148, 9142, "5" }, { 148, 9145, "5" }, { 148, 9147, "9" },
    { 136, 9131, "gnudb.gnudb.org" },
    { 127, 1106, "1" }, { 127, 1107, "1" }, { 127, 1103, "1" }, { 127, 1035, "1" }, { 127, 1104, "-" },
    { 125, 1014, "0" }, { 125, 1017, "0" }, { 125, 1023, "0" }, { 125, 1020, "0" },
    { 125, 1114, "1" }, { 125, 1118, "0" }, { 125, 1561, "0" }, { 125, 1562, "16" },
    { 125, 1331, "0" }, { 125, 1329, "2000" }, { 125, 1330, "10" },
};
const int mm_rec_mp3_kbps[19] = { 8, 16, 18, 20, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
const int mm_rec_wma_kbps[18] = { 5, 6, 8, 10, 12, 16, 20, 22, 32, 36, 40, 44, 48, 64, 80, 96, 128, 160 };
const int mm_rec_opus_kbps[14] = { 16, 24, 32, 40, 48, 56, 64, 80, 96, 128, 160, 192, 256, 320 };
static int view_ids[8] = { MM_F_ALBUM, MM_F_ARTIST, MM_F_GENRE, MM_F_MOOD, MM_F_PREF, MM_F_TEMPO, MM_F_YEAR, MM_F_TITLE };
static int col_ids[MM_NFIELDS];
static int cmp_field(const void *a, const void *b) { return strcmp(mm_field_name(*(const int *)a), mm_field_name(*(const int *)b)); }
static const int col_check[6] = { 1027, 1029, 1032, 1033, 1034, 1068 };
struct mm_options {
    mm_dlg *dlg;
    char warning[160];
    mm_device_list snd, cd;
    mm_options_apply_fn apply;
    void *user;
};
static const char *def_of(int dlg, int ctl)
{
    for (size_t i = 0; i < sizeof defaults / sizeof defaults[0]; i++)
        if (defaults[i].dlg == dlg && defaults[i].ctl == ctl) return defaults[i].val;
    return NULL;
}
static const char *get(int dlg, int ctl)
{
    char k[32];
    snprintf(k, sizeof k, "%d.%d", dlg, ctl);
    const char *v = mm_settings_get_str("Settings", k);
    return v ? v : def_of(dlg, ctl);
}
const char *mm_opt_get(int dlg, int ctl) { return get(dlg, ctl); }
int mm_opt_int(int dlg, int ctl) { const char *v = get(dlg, ctl); return v ? atoi(v) : 0; }
static void put(int dlg, int ctl, const char *v)
{
    char k[32];
    snprintf(k, sizeof k, "%d.%d", dlg, ctl);
    mm_settings_set_str("Settings", k, v);
}
int mm_opt_system_managed(int dl, int id)
{
    return dl == 125 && (id == 1113 || id == 1117 || id == 1026 || id == 1028 || id == 1031);
}
static void migrate_9002(void)
{
    static const struct { int dlg, ctl; } moved[] = {
        { 148, 9141 }, { 148, 9142 }, { 148, 9144 }, { 148, 9145 }, { 148, 9146 }, { 148, 9147 },
        { 136, 9131 }, { 136, 9132 } };
    const char *use = mm_settings_get_str("Settings", "9002.9140");
    int own = use && !atoi(use);
    for (size_t i = 0; i < sizeof moved / sizeof *moved; i++) {
        char from[32], to[32];
        snprintf(from, sizeof from, "9002.%d", moved[i].ctl);
        snprintf(to, sizeof to, "%d.%d", moved[i].dlg, moved[i].ctl);
        const char *v = mm_settings_get_str("Settings", from);
        if (!v) continue;
        int radio = moved[i].ctl == 9141 || moved[i].ctl == 9144 || moved[i].ctl == 9146;
        if (!mm_settings_get_str("Settings", to)) mm_settings_set_str("Settings", to, radio && !own ? "0" : v);
        mm_settings_remove("Settings", from);
    }
    mm_settings_remove("Settings", "9002.9140");
}
void mm_opt_migrate(void)
{
    migrate_9002();
    const char *list = mm_settings_get_str("Settings", "DaeSpeedList");
    if (list && !strcmp(list, "original")) return;
    const char *v = get(125, 1116);
    if (v && mm_settings_get_str("Settings", "125.1116")) {
        static const int to[7] = { 0, 1, 1, 1, 1, 3, 4 };
        int i = atoi(v);
        char t[8];
        snprintf(t, sizeof t, "%d", i >= 0 && i <= 6 ? to[i] : 0);
        put(125, 1116, t);
    }
    mm_settings_set_str("Settings", "DaeSpeedList", "original");
}
void mm_opt_load_page(mm_dlg *d, int p, int dl)
{
    for (int id = 1; id < 10000; id++) {
        if (!mm_dlg_has(d, p, id) || mm_opt_system_managed(dl, id)) continue;
        const char *v = get(dl, id);
        if (!v) continue;
        switch (mm_dlg_kind(d, p, id)) {
        case MM_DK_CHECK: case MM_DK_RADIO: mm_dlg_set_check(d, p, id, atoi(v) != 0); break;
        case MM_DK_EDIT: mm_dlg_set_text(d, p, id, v); break;
        case MM_DK_COMBO: mm_dlg_combo_set_sel(d, p, id, atoi(v)); break;
        case MM_DK_TRACK: { int lo = 0, hi = 100; mm_opt_track_range(dl, id, &lo, &hi); mm_dlg_set_track(d, p, id, atoi(v), lo, hi); break; }
        default: break;
        }
    }
}
void mm_opt_save_page(mm_dlg *d, int p, int dl)
{
    char v[600];
    for (int id = 1; id < 10000; id++) {
        if (!mm_dlg_has(d, p, id) || mm_opt_system_managed(dl, id)) continue;
        switch (mm_dlg_kind(d, p, id)) {
        case MM_DK_CHECK: case MM_DK_RADIO: snprintf(v, sizeof v, "%d", mm_dlg_check(d, p, id)); break;
        case MM_DK_EDIT: snprintf(v, sizeof v, "%s", mm_dlg_text(d, p, id)); break;
        case MM_DK_COMBO: snprintf(v, sizeof v, "%d", mm_dlg_combo_sel(d, p, id)); break;
        case MM_DK_TRACK: snprintf(v, sizeof v, "%d", mm_dlg_track(d, p, id)); break;
        default: continue;
        }
        put(dl, id, v);
    }
}
void mm_opt_track_range(int dl, int id, int *lo, int *hi)
{
    *lo = 0; *hi = 100;
    if (dl == 148 || dl == 190) {
        if (id == 1165) { *lo = 1; *hi = 100; }
        if (id == 1166) { *lo = 0; *hi = 18; }
        if (id == 1167) { *lo = 0; *hi = 17; }
    }
    if (dl == 125 && id == 1562) { *lo = 4; *hi = 22; }
    if (dl == 148 && id == 9142) { *lo = 0; *hi = 10; }
    if (dl == 148 && id == 9147) { *lo = 0; *hi = 13; }
}
const char *mm_options_sound_device(void)
{
    const char *v = mm_settings_get_str("Hardware", "SoundOutput");
    return v ? v : "";
}
const char *mm_options_cd_device(void)
{
    static char dev[256];
    mm_cd_default(dev, sizeof dev, mm_settings_get_str("Hardware", "CDDrive"));
    return dev;
}
static int page_of(int dlg) { for (int i = 0; i < NPAGES; i++) if (page_ids[i] == dlg) return i; return -1; }
static void fill_sound(mm_options *o, int page, int id)
{
    mm_dlg_combo_clear(o->dlg, page, id);
    const char *cur = mm_options_sound_device();
    int sel = 0;
    for (int i = 0; i < o->snd.n; i++) {
        mm_dlg_combo_add(o->dlg, page, id, i == 0 ? "Automatic (default output, then each card)" : o->snd.dev[i].desc);
        if (i > 0 && !strcmp(o->snd.dev[i].name, cur)) sel = i;
    }
    mm_dlg_combo_set_sel(o->dlg, page, id, sel);
}
static const char *const rec_inputs[3] = { "Line In", "Mic In", "System Mixer" };
static int cd_rows(const mm_options *o) { return o->cd.n ? o->cd.n : 1; }
static void fill_cd(mm_options *o, int page, int id)
{
    mm_dlg_combo_clear(o->dlg, page, id);
    const char *cur = mm_options_cd_device();
    int sel = -1;
    for (int i = 0; i < o->cd.n; i++) {
        mm_dlg_combo_add(o->dlg, page, id, o->cd.dev[i].desc);
        if (!strcmp(o->cd.dev[i].name, cur)) sel = i;
    }
    if (o->cd.n == 0) mm_dlg_combo_add(o->dlg, page, id, "(no CD drive found)");
    if (id == 1135) {
        const char *src = mm_settings_get_str("Hardware", "RecordSource");
        for (int k = 0; k < 3; k++) {
            mm_dlg_combo_add(o->dlg, page, id, rec_inputs[k]);
            if (src && !strcmp(src, rec_inputs[k])) sel = cd_rows(o) + k;
        }
    }
    mm_dlg_combo_set_sel(o->dlg, page, id, sel < 0 ? 0 : sel);
}
static void refresh_hw(mm_options *o)
{
    mm_alsa_devices(&o->snd);
    mm_cd_drives(&o->cd);
    fill_sound(o, page_of(103), 1600);
    fill_cd(o, page_of(148), 1135);
}
static void rec_labels(mm_options *o)
{
    int p = page_of(148);
    char t[32];
    snprintf(t, sizeof t, "%d %%", mm_dlg_track(o->dlg, p, 1165));
    mm_dlg_set_text(o->dlg, p, 1139, t);
    int i = mm_dlg_track(o->dlg, p, 1166);
    snprintf(t, sizeof t, "%d kbps", mm_rec_mp3_kbps[i < 0 ? 0 : i > 18 ? 18 : i]);
    mm_dlg_set_text(o->dlg, p, 1141, t);
    i = mm_dlg_track(o->dlg, p, 1167);
    snprintf(t, sizeof t, "%d kbps", mm_rec_wma_kbps[i < 0 ? 0 : i > 17 ? 17 : i]);
    mm_dlg_set_text(o->dlg, p, 1143, t);
    mm_dlg_enable(o->dlg, p, 1110, mm_dlg_check(o->dlg, p, 1092));
    int clip = mm_dlg_check(o->dlg, p, 1219);
    mm_dlg_enable(o->dlg, p, 1118, clip); mm_dlg_enable(o->dlg, p, 1120, clip);
    mm_dlg_enable(o->dlg, p, 1221, clip); mm_dlg_enable(o->dlg, p, 1222, clip);
    mm_dlg_enable(o->dlg, p, 1223, clip); mm_dlg_enable(o->dlg, p, 1224, clip);
    snprintf(t, sizeof t, "q%d", mm_dlg_track(o->dlg, p, 9142));
    mm_dlg_set_text(o->dlg, p, 9143, t);
    i = mm_dlg_track(o->dlg, p, 9147);
    snprintf(t, sizeof t, "%d kbps", mm_rec_opus_kbps[i < 0 ? 0 : i > 13 ? 13 : i]);
    mm_dlg_set_text(o->dlg, p, 9148, t);
}
static const int rec_radios[] = { 1122, 1123, 1246, 1124, 1125, 1247, 1127, 1248, 1129, 1130, 1131 };
static const int fmt_radios[] = { 9141, 9144, 9146 };
static void exclusive(mm_options *o, int dl, int id)
{
    if (dl != 148) return;
    int p = page_of(148), ours = 0, theirs = 0;
    for (size_t k = 0; k < sizeof fmt_radios / sizeof *fmt_radios; k++) ours |= fmt_radios[k] == id;
    for (size_t k = 0; k < sizeof rec_radios / sizeof *rec_radios; k++) theirs |= rec_radios[k] == id;
    if (!mm_dlg_check(o->dlg, p, id) || !(ours || theirs)) return;
    const int *off = ours ? rec_radios : fmt_radios;
    size_t n = ours ? sizeof rec_radios / sizeof *rec_radios : sizeof fmt_radios / sizeof *fmt_radios;
    for (size_t k = 0; k < n; k++) mm_dlg_set_check(o->dlg, p, off[k], 0);
}
static const int gen_assoc[MM_AS_COUNT] = { 1243, 1245, 1347, 1244, 1390, 9150, 9151, 9152, 9153 };
static void general_page_types(void)
{
    static int done;
    if (done) return;
    done = 1;
    mm_dlg_tpl_move(135, 1390, 133, 15, 66, 10);
    mm_dlg_tpl_move(135, 1244, 133, 25, 66, 11);
    mm_dlg_tpl_move(135, 1246, 133, 36, 66, 11);
    mm_dlg_tpl_add(135, "ctl \"Button\" 9150 205 15 66 10 50010003 \"FLAC\"");
    mm_dlg_tpl_add(135, "ctl \"Button\" 9151 205 26 66 10 50010003 \"Ogg Vorbis\"");
    mm_dlg_tpl_add(135, "ctl \"Button\" 9152 205 37 66 10 50010003 \"Opus\"");
    mm_dlg_tpl_add(135, "ctl \"Button\" 9153 205 48 66 10 50010003 \"Video Files\"");
    mm_dlg_tpl_set(135, -1, "Use MusicMatch", 9, 4, 267, 57, NULL);
    static const struct { int id, x, y, w, h; } k[] = { { 1340, 15, 66, 92, 10 }, { 1341, 133, 66, 79, 10 }, { 1342, 15, 97, 94, 10 },
        { 1343, 15, 108, 84, 10 }, { 1348, 134, 108, 103, 10 }, { 1431, 15, 140, 200, 12 }, { 1430, 15, 172, 208, 12 }, { 1203, 15, 184, 218, 14 } };
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) mm_dlg_tpl_move(135, k[i].id, k[i].x, k[i].y + 10, k[i].w, k[i].h);
    static const struct { const char *t; int x, y, w, h; } g[] = { { "When double", 9, 54, 267, 27 }, { "When downloading", 9, 84, 267, 41 },
        { "QuickPlay", 9, 129, 267, 27 }, { "Permission", 9, 161, 268, 49 }, { "* For details", 27, 198, 235, 8 } };
    for (size_t i = 0; i < sizeof g / sizeof *g; i++) mm_dlg_tpl_set(135, -1, g[i].t, g[i].x, g[i].y + 10, g[i].w, g[i].h, NULL);
}
static void player_page_wallpaper(void)
{
    mm_dlg_tpl_set(103, -1, "MusicMatch Wallpaper", 7, 165, 269, 77, NULL);
    mm_dlg_tpl_set(103, -1, "You can set your desktop wallpaper", 16, 176, 255, 8,
                   "The album art file is added as the last argument of the application.");
    mm_dlg_tpl_set(103, 1603, NULL, 16, 187, 200, 10, "Use album art as desktop wallpaper");
    mm_dlg_tpl_add(103, "ctl \"Static\" 9164 16 201 42 8 50020000 \"Application:\"");
    mm_dlg_tpl_add(103, "ctl \"Edit\" 9160 60 199 211 12 50810080 \"\"");
    mm_dlg_tpl_add(103, "ctl \"Static\" 9165 16 215 42 8 50020000 \"Arguments:\"");
    mm_dlg_tpl_add(103, "ctl \"Edit\" 9161 60 213 211 12 50810080 \"\"");
    mm_dlg_tpl_add(103, "ctl \"Button\" 9162 60 227 120 13 50010000 \"Locate Wallpaper Application...\"");
    mm_dlg_tpl_add(103, "ctl \"Button\" 9163 214 227 57 13 50010000 \"Test Command\"");
}
static void wp_enable(mm_options *o)
{
    int p = page_of(103);
    if (p < 0) return;
    int on = mm_dlg_check(o->dlg, p, 1603);
    static const int ids[] = { 9160, 9161, 9162, 9163, 9164, 9165 };
    for (size_t i = 0; i < sizeof ids / sizeof *ids; i++) mm_dlg_enable(o->dlg, p, ids[i], on);
}
void mm_options_wp_fields(mm_options *o, char *exe, size_t en, char *args, size_t an)
{
    int p = page_of(103);
    const char *e = p >= 0 ? mm_dlg_text(o->dlg, p, 9160) : NULL, *a = p >= 0 ? mm_dlg_text(o->dlg, p, 9161) : NULL;
    snprintf(exe, en, "%s", e ? e : "");
    snprintf(args, an, "%s", a ? a : "");
}
void mm_options_wp_set_exe(mm_options *o, const char *path)
{
    int p = page_of(103);
    if (p < 0) return;
    mm_dlg_set_text(o->dlg, p, 9160, path);
    mm_dlg_set_dirty(o->dlg, 1);
}
void mm_opt_dialog_fixups(void)
{
    static int done;
    if (done) return;
    done = 1;
    mm_dlg_tpl_add(297, "ctl \"Button\" 9310 7 175 50 14 50010000 \"&Rescan\"");
    mm_dlg_tpl_move(125, 1119, 137, 11, 48, 12);
    mm_dlg_tpl_move(125, 1113, 188, 11, 72, 84);
    mm_dlg_tpl_move(125, 1117, 184, 68, 74, 46);
    mm_dlg_tpl_move(125, 1026, 189, 87, 69, 12);
    mm_dlg_tpl_move(125, 1028, 189, 106, 69, 12);
    mm_dlg_tpl_set(125, -1, "Max Mismatches", 144, 127, 54, 8, NULL);
    mm_dlg_tpl_move(125, 1031, 199, 125, 59, 12);
    mm_dlg_tpl_add(125, "ctl \"Button\" -1 140 218 120 27 50000007 \"Recording Input\"");
    mm_dlg_tpl_add(125, "ctl \"ComboBox\" 9121 146 228 108 100 50210003 \"\"");
    mm_dlg_tpl_size(148, 279, 282);
    mm_dlg_tpl_move(148, 1301, 7, 7, 165, 252);
    mm_dlg_tpl_set(148, -1, "Recording Source", 7, 266, 58, 8, NULL);
    mm_dlg_tpl_move(148, 1135, 72, 264, 101, 106);
    static const char *const rec148[] = {
        "ctl \"Button\" -1 12 211 155 45 50000007 \"Other Formats\"",
        "ctl \"Button\" 9141 17 223 55 10 50020009 \"Ogg Vorbis\"",
        "ctl \"Button\" 9144 17 234 47 10 50000009 \"FLAC\"",
        "ctl \"Button\" 9146 17 245 47 10 50000009 \"Opus\"",
        "ctl \"msctls_trackbar32\" 9142 86 223 43 10 50030014 \"\"",
        "ctl \"Static\" 9143 131 224 32 8 50020002 \"\"",
        "ctl \"ComboBox\" 9145 86 233 43 100 50210003 \"\"",
        "ctl \"msctls_trackbar32\" 9147 86 245 43 10 50010014 \"\"",
        "ctl \"Static\" 9148 131 246 32 8 50020002 \"\"",
    };
    for (size_t i = 0; i < sizeof rec148 / sizeof *rec148; i++) mm_dlg_tpl_add(148, rec148[i]);
    static const char *const cddb136[] = {
        "ctl \"Button\" -1 5 127 256 88 50000007 \"CD Lookup Server\"",
        "ctl \"Static\" -1 13 142 70 8 50020000 \"CDDB server:\"",
        "ctl \"Edit\" 9131 90 140 163 12 50810080 \"\"",
        "ctl \"Static\" -1 13 160 70 8 50020000 \"Your e-mail:\"",
        "ctl \"Edit\" 9132 90 158 163 12 50810080 \"\"",
        "ctl \"Static\" -1 13 178 240 30 50020000 \"freedb-compatible servers (e.g. gnudb.gnudb.org) ask for an e-mail address in each query; album art lookups at MusicBrainz send it as contact.\"",
    };
    for (size_t i = 0; i < sizeof cddb136 / sizeof *cddb136; i++) mm_dlg_tpl_add(136, cddb136[i]);
}
static void gen_page_load(mm_options *o)
{
    int p = page_of(135);
    if (p < 0) return;
    for (int t = 0; t < MM_AS_COUNT; t++) mm_dlg_set_check(o->dlg, p, gen_assoc[t], mm_assoc_get(t));
    mm_dlg_set_check(o->dlg, p, 1431, mm_tray_enabled());
    static const int gone[] = { 1246, 1342, 1343, 1348, 1430, 1203 };
    for (size_t i = 0; i < sizeof gone / sizeof *gone; i++) mm_dlg_enable(o->dlg, p, gone[i], 0);
    mm_dlg_set_check(o->dlg, p, 1246, 0);
}
static void gen_page_save(mm_options *o)
{
    int p = page_of(135);
    if (p < 0) return;
    for (int t = 0; t < MM_AS_COUNT; t++) {
        int on = mm_dlg_check(o->dlg, p, gen_assoc[t]);
        if (on != mm_assoc_get(t) && mm_assoc_set(t, on))
            snprintf(o->warning, sizeof o->warning, "The file associations could not be written (~/.config/mimeapps.list).");
        mm_assoc_set_wanted(t, on);
    }
    int tray = mm_dlg_check(o->dlg, p, 1431);
    if (tray != mm_tray_enabled() || tray != (mm_tray_running() != 0)) {
        mm_tray_set_enabled(tray);
        if (tray) mm_tray_start(); else mm_tray_stop();
    }
}
static void lib_enable(mm_options *o)
{
    int p = page_of(130), prompt = mm_dlg_check(o->dlg, p, 1589);
    mm_dlg_enable(o->dlg, p, 1009, !prompt);
    mm_dlg_enable(o->dlg, p, 1093, !prompt);
}
static void lib_page_load(mm_options *o)
{
    int p = page_of(130), view, cols[8];
    int n = mm_libui_get(&view, cols, 6);
    for (int i = 0; i < 8; i++) if (view_ids[i] == view) mm_dlg_combo_set_sel(o->dlg, p, 1225, i);
    for (int k = 0; k < 6; k++) {
        mm_dlg_set_check(o->dlg, p, col_check[k], k < n);
        mm_dlg_combo_set_sel(o->dlg, p, 1226 + k, -1);
        for (int i = 0; k < n && i < MM_NFIELDS; i++) if (col_ids[i] == cols[k]) mm_dlg_combo_set_sel(o->dlg, p, 1226 + k, i);
    }
    if (!mm_dlg_check(o->dlg, p, 1009) && !mm_dlg_check(o->dlg, p, 1093)) mm_dlg_set_check(o->dlg, p, 1093, 1);
    lib_enable(o);
}
static void lib_page_save(mm_options *o)
{
    int p = page_of(130), cols[6], n = 0;
    int vs = mm_dlg_combo_sel(o->dlg, p, 1225);
    int view = view_ids[vs < 0 ? 0 : vs];
    for (int k = 0; k < 6; k++) {
        int s = mm_dlg_combo_sel(o->dlg, p, 1226 + k);
        if (!mm_dlg_check(o->dlg, p, col_check[k]) || s < 0) continue;
        cols[n++] = col_ids[s];
    }
    int all[7] = { view }, m = 1, dup = 0;
    for (int i = 0; i < n; i++) {
        int seen = 0;
        for (int j = 0; j < m; j++) seen |= all[j] == cols[i];
        if (seen) dup = 1; else all[m++] = cols[i];
    }
    if (dup) snprintf(o->warning, sizeof o->warning, "Duplicate columns were detected in the settings.");
    mm_libui_set(view, all + 1, m - 1);
}
mm_options *mm_options_open(int start_dialog, mm_options_apply_fn apply, void *user)
{
    mm_options *o = calloc(1, sizeof *o);
    o->apply = apply; o->user = user;
    general_page_types();
    { static int wp_done; if (!wp_done) { wp_done = 1; player_page_wallpaper(); } }
    o->dlg = mm_sheet_new("Settings", page_ids, NPAGES);
    for (int p = 0; p < NPAGES; p++) {
        int dl = page_ids[p];
        if (dl == 130) {
            qsort(view_ids, 8, sizeof *view_ids, cmp_field);
            for (int i = 0; i < MM_NFIELDS; i++) col_ids[i] = mm_field_ids[i];
            qsort(col_ids, MM_NFIELDS, sizeof *col_ids, cmp_field);
            for (int i = 0; i < 8; i++) mm_dlg_combo_add(o->dlg, p, 1225, mm_field_name(view_ids[i]));
            for (int id = 1226; id <= 1231; id++)
                for (int i = 0; i < MM_NFIELDS; i++) mm_dlg_combo_add(o->dlg, p, id, mm_field_name(col_ids[i]));
        }
        if (dl == 103) { mm_dlg_combo_add(o->dlg, p, 1604, "Tile"); mm_dlg_combo_add(o->dlg, p, 1604, "Center");
                         mm_dlg_combo_add(o->dlg, p, 1604, "Stretch"); mm_dlg_set_visible(o->dlg, p, 1604, 0); }
        if (dl == 148) {
            for (int id = 1165; id <= 1167; id++) { int lo, hi; mm_opt_track_range(148, id, &lo, &hi); mm_dlg_set_track(o->dlg, p, id, lo, lo, hi); }
            int creative = mm_settings_get_str("CreativeDac", "Env_Audio_Installed") && atoi(mm_settings_get_str("CreativeDac", "Env_Audio_Installed"));
            int spdif = mm_settings_get_str("MainApp", "SPDIF") && atoi(mm_settings_get_str("MainApp", "SPDIF"));
            mm_dlg_set_visible(o->dlg, p, 1396, creative);
            mm_dlg_set_visible(o->dlg, p, 1095, spdif);
            if (!spdif) mm_dlg_grow(o->dlg, p, 1394, creative ? -23 : -40);
            else if (!creative) mm_dlg_grow(o->dlg, p, 1394, -22);
            if (creative) { mm_dlg_combo_add(o->dlg, p, 1396, "Max"); for (int x = 32; x >= 1; x /= 2) { char s[16]; snprintf(s, sizeof s, "%dx", x); mm_dlg_combo_add(o->dlg, p, 1396, s); } }
            for (int id = 9142; id <= 9147; id += 5) { int lo, hi; mm_opt_track_range(148, id, &lo, &hi); mm_dlg_set_track(o->dlg, p, id, lo, lo, hi); }
            for (int l = 0; l <= 8; l++) { char s[16]; snprintf(s, sizeof s, l == 0 ? "0 (fast)" : l == 8 ? "8 (best)" : "%d", l); mm_dlg_combo_add(o->dlg, p, 9145, s); }
        }
    }
    refresh_hw(o);
    for (int p = 0; p < NPAGES; p++) mm_opt_load_page(o->dlg, p, page_ids[p]);
    lib_page_load(o);
    gen_page_load(o);
    wp_enable(o);
    fill_sound(o, page_of(103), 1600);
    fill_cd(o, page_of(148), 1135);
    rec_labels(o);
    int sp = page_of(start_dialog);
    if (sp >= 0) mm_dlg_set_page(o->dlg, sp);
    mm_dlg_set_dirty(o->dlg, 0);
    return o;
}
mm_dlg *mm_options_dialog(mm_options *o) { return o->dlg; }
const char *mm_options_warning(mm_options *o) { return o->warning[0] ? o->warning : NULL; }
void mm_options_show(mm_options *o, int dlg) { int p = page_of(dlg); if (p >= 0) mm_dlg_set_page(o->dlg, p); }
void mm_options_save(mm_options *o)
{
    for (int p = 0; p < NPAGES; p++) mm_opt_save_page(o->dlg, p, page_ids[p]);
    o->warning[0] = 0;
    lib_page_save(o);
    gen_page_save(o);
    int s = mm_dlg_combo_sel(o->dlg, page_of(103), 1600), c = mm_dlg_combo_sel(o->dlg, page_of(148), 1135);
    mm_settings_set_str("Hardware", "SoundOutput", s > 0 && s < o->snd.n ? o->snd.dev[s].name : "");
    if (c >= 0 && c < o->cd.n) mm_settings_set_str("Hardware", "CDDrive", o->cd.dev[c].name);
    int rs = c - cd_rows(o);
    mm_settings_set_str("Hardware", "RecordSource", rs >= 0 && rs < 3 ? rec_inputs[rs] : "");
    mm_settings_save();
    mm_dlg_set_dirty(o->dlg, 0);
    if (o->apply) o->apply(o->user);
}
int mm_options_command(mm_options *o, int page, int id)
{
    int dl = page_ids[page];
    if (dl == 148 && id == 1136) return 127;
    else if (dl == 148 && id == 1112) return 125;
    else if (dl == 148 && id == 1324) return 169;
    else if (dl == 148 && id == 1250) return 150;
    else if (dl == 103 && id == 9162) return MM_OPT_WP_LOCATE;
    else if (dl == 103 && id == 9163) return MM_OPT_WP_TEST;
    if (dl == 103 && id == 1603) wp_enable(o);
    exclusive(o, dl, id);
    if (dl == 130) lib_enable(o);
    if (dl == 148) rec_labels(o);
    return 0;
}
void mm_options_free(mm_options *o)
{
    if (!o) return;
    mm_dlg_free(o->dlg);
    free(o);
}
