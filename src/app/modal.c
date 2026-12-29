#define _GNU_SOURCE
#include "modal.h"
#include "../version.h"
#include "options.h"
#include "settings.h"
#include "../cd/ripper.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#include "tags.h"
#include "dsp.h"
#include "../audio/lv2host.h"
#include "library.h"
#include "../ui/skinext.h"
#include "convert.h"
#include "../audio/decoder.h"
#include "../audio/devices.h"
#include <unistd.h>
#include "opendlg.h"
#include "instance.h"
#include "../gfx/bmp.h"
#include "../gfx/text.h"
#include <time.h>
#include <unistd.h>
struct mm_modal {
    int id;
    mm_dlg *dlg;
    FILE *tips;
    char roots[4][2][512]; int nroots;
    char mnt[24][512]; char mnt_rem[24]; int nmnt;
    char dir[1024];
    char **paths; int npaths, recursive;
    char src[1024], dst[1024];
    int cs, cd, cpos[8];
    mm_converter *conv; int conv_n, conv_done;
    long long *xcopy, *xwav;
    mm_opendlg *open;
    mm_device_list cap;
    int choice;
    char order[8];
    int use[4];
    char dsp_uri[512];
    char (*dsp_rows)[512]; int ndsp_rows, dsp_full;
};
static const int name_ids[4] = { 1101, 1102, 1103, 1035 };
static const char *part_label(char p)
{
    return p == 'A' ? "Artist" : p == 'L' ? "Album" : p == 'T' ? "Track Name" : "Track Number";
}
static int part_idx(char p) { return p == 'A' ? 0 : p == 'L' ? 1 : p == 'T' ? 2 : 3; }
void mm_rec_naming(mm_naming *n)
{
    mm_naming_defaults(n);
    const char *v = mm_opt_get(127, 1105);
    if (v && *v) snprintf(n->dir, sizeof n->dir, "%s", v);
    n->sub_artist = mm_opt_int(127, 1106);
    n->sub_album = mm_opt_int(127, 1107);
    const char *o = mm_settings_get_str("Settings", "127.order");
    if (o && strlen(o) == 4) snprintf(n->order, sizeof n->order, "%s", o);
    for (int i = 0; i < 4; i++) n->use[part_idx(n->order[i])] = mm_opt_int(127, name_ids[i]);
    v = mm_opt_get(127, 1104);
    snprintf(n->sep, sizeof n->sep, "%s", v ? v : "-");
}
static void dir_info(mm_modal *m)
{
    const char *dir = mm_dlg_text(m->dlg, 0, 1105);
    char probe[1024];
    snprintf(probe, sizeof probe, "%s", dir);
    struct statvfs sv;
    while (statvfs(probe, &sv) != 0) {
        char *s = strrchr(probe, '/');
        if (!s || s == probe) { snprintf(probe, sizeof probe, "/"); if (statvfs(probe, &sv)) return; break; }
        *s = 0;
    }
    char t[64];
    snprintf(t, sizeof t, "%llu MB", (unsigned long long)sv.f_bavail * sv.f_frsize / (1024 * 1024));
    mm_dlg_set_text(m->dlg, 0, 1137, t);
    snprintf(t, sizeof t, "%llu MB", (unsigned long long)sv.f_blocks * sv.f_frsize / (1024 * 1024));
    mm_dlg_set_text(m->dlg, 0, 1138, t);
    struct statfs sf;
    const char *type = "Hard Drive";
    if (statfs(probe, &sf) == 0) {
        switch ((unsigned long)sf.f_type) {
        case 0x6969: case 0xFF534D42: case 0xfe534d42: case 0x517B: case 0x65735546: type = "Network Drive"; break;
        case 0x4d44: case 0x2011BAB0: type = "Removable"; break;
        case 0x01021994: type = "RAM Disk"; break;
        default: break;
        }
    }
    mm_dlg_set_text(m->dlg, 0, 1140, type);
}
static void sample_path(mm_modal *m)
{
    mm_naming n;
    mm_naming_defaults(&n);
    snprintf(n.dir, sizeof n.dir, "%s", mm_dlg_text(m->dlg, 0, 1105));
    n.sub_artist = mm_dlg_check(m->dlg, 0, 1106);
    n.sub_album = mm_dlg_check(m->dlg, 0, 1107);
    snprintf(n.order, sizeof n.order, "%s", m->order);
    for (int i = 0; i < 4; i++) n.use[part_idx(m->order[i])] = mm_dlg_check(m->dlg, 0, name_ids[i]);
    snprintf(n.sep, sizeof n.sep, "%s", mm_dlg_text(m->dlg, 0, 1104));
    static mm_cd_disc d;
    memset(&d, 0, sizeof d);
    d.ntracks = 1;
    snprintf(d.artist, sizeof d.artist, "Artist");
    snprintf(d.album, sizeof d.album, "Album");
    snprintf(d.t[0].title, sizeof d.t[0].title, "Track Name");
    d.t[0].num = 1;
    char p[1400];
    mm_rip_path(&n, &d, 0, "mp3", p, sizeof p);
    mm_dlg_set_text(m->dlg, 0, 1108, p);
    dir_info(m);
}
static void relabel(mm_modal *m)
{
    for (int i = 0; i < 4; i++) mm_dlg_set_text(m->dlg, 0, name_ids[i], part_label(m->order[i]));
}
static void open127(mm_modal *m)
{
    const char *o = mm_settings_get_str("Settings", "127.order");
    snprintf(m->order, sizeof m->order, "%s", o && strlen(o) == 4 ? o : "ALTN");
    mm_opt_load_page(m->dlg, 0, 127);
    if (!mm_dlg_text(m->dlg, 0, 1105)[0]) { mm_naming n; mm_naming_defaults(&n); mm_dlg_set_text(m->dlg, 0, 1105, n.dir); }
    relabel(m);
    sample_path(m);
}
static int cmd127(mm_modal *m, int id)
{
    if (id == 1142) {
        int f = mm_dlg_focus(m->dlg), i = -1;
        for (int k = 0; k < 4; k++) if (name_ids[k] == f) i = k;
        int j = i + mm_dlg_last_scroll(m->dlg);
        if (i >= 0 && j >= 0 && j < 4) {
            char t = m->order[i]; m->order[i] = m->order[j]; m->order[j] = t;
            int ci = mm_dlg_check(m->dlg, 0, name_ids[i]), cj = mm_dlg_check(m->dlg, 0, name_ids[j]);
            mm_dlg_set_check(m->dlg, 0, name_ids[i], cj); mm_dlg_set_check(m->dlg, 0, name_ids[j], ci);
            relabel(m);
            mm_dlg_set_focus(m->dlg, 0, name_ids[j]);
        }
    }
    if (id == 1091) {
        mm_naming n; mm_naming_defaults(&n);
        mm_dlg_set_text(m->dlg, 0, 1105, n.dir);
    }
    sample_path(m);
    return 1;
}
static void open125(mm_modal *m)
{
    static const char *chans[] = { "Mono", "Stereo", NULL };
    static const char *proc[] = { "Normal", "High", "Very High", NULL };
    static const char *dae[] = { "MAX", "4", "3", "2", "1", NULL };
    for (int i = 0; chans[i]; i++) mm_dlg_combo_add(m->dlg, 0, 1114, chans[i]);
    for (int i = 0; proc[i]; i++) mm_dlg_combo_add(m->dlg, 0, 1118, proc[i]);
    for (int i = 0; dae[i]; i++) mm_dlg_combo_add(m->dlg, 0, 1116, dae[i]);
    mm_dlg_combo_set_sel(m->dlg, 0, 1114, 1);
    mm_dlg_combo_set_sel(m->dlg, 0, 1116, 0);
    mm_dlg_combo_add(m->dlg, 0, 1113, MM_OPT_SYSTEM_MANAGED);
    mm_dlg_combo_add(m->dlg, 0, 1117, MM_OPT_SYSTEM_MANAGED);
    mm_dlg_combo_set_sel(m->dlg, 0, 1113, 0);
    mm_dlg_combo_set_sel(m->dlg, 0, 1117, 0);
    static const int sys_edits[] = { 1026, 1028, 1031 };
    for (int i = 0; i < 3; i++) mm_dlg_set_text(m->dlg, 0, sys_edits[i], MM_OPT_SYSTEM_MANAGED);
    static const int sys_all[] = { 1113, 1117, 1119, 1026, 1028, 1031 };
    for (int i = 0; i < 6; i++) mm_dlg_enable(m->dlg, 0, sys_all[i], 0);
    mm_dlg_set_text(m->dlg, 0, 1329, "2000"); mm_dlg_set_text(m->dlg, 0, 1330, "10");
    mm_dlg_set_track(m->dlg, 0, 1562, 16, 4, 22);
    mm_opt_load_page(m->dlg, 0, 125);
    mm_alsa_capture_devices(&m->cap);
    const char *cur = mm_settings_get_str("Hardware", "CaptureDevice");
    int sel = 0, n = m->cap.n;
    for (int i = 1; cur && *cur && i < n; i++) if (!strcmp(m->cap.dev[i].name, cur)) sel = i;
    if (cur && *cur && !sel && n < MM_MAX_DEVICES) {
        snprintf(m->cap.dev[n].name, sizeof m->cap.dev[n].name, "%s", cur);
        snprintf(m->cap.dev[n].desc, sizeof m->cap.dev[n].desc, "%s", cur);
        sel = n; m->cap.n = ++n;
    }
    for (int i = 0; i < n; i++) mm_dlg_combo_add(m->dlg, 0, 9121, m->cap.dev[i].desc);
    mm_dlg_combo_set_sel(m->dlg, 0, 9121, sel);
}
static void ok125(mm_modal *m)
{
    int c = mm_dlg_combo_sel(m->dlg, 0, 9121);
    mm_settings_set_str("Hardware", "CaptureDevice", c > 0 && c < m->cap.n ? m->cap.dev[c].name : "");
}
static int cmd125(mm_modal *m, int id)
{
    (void)id;
    char t[32];
    snprintf(t, sizeof t, "%d kHz", mm_dlg_track(m->dlg, 0, 1562));
    mm_dlg_set_text(m->dlg, 0, 1563, t);
    mm_dlg_enable(m->dlg, 0, 1562, !mm_dlg_check(m->dlg, 0, 1561));
    static const int gap[] = { 1332, 1329, 1334, 1333, 1330, 1335 };
    for (int i = 0; i < 6; i++) mm_dlg_enable(m->dlg, 0, gap[i], mm_dlg_check(m->dlg, 0, 1331));
    return 1;
}
static void enable169(mm_modal *m)
{
    int act = mm_dlg_check(m->dlg, 0, 1323);
    static const int all[] = { 1315, 1316, 1317, 1311, 1310, 1328, 1308, 1309, 1312, 1313, 1318, 1319, 1320, 1321 };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) mm_dlg_enable(m->dlg, 0, all[i], act);
    if (!act) return;
    mm_dlg_enable(m->dlg, 0, 1308, mm_dlg_check(m->dlg, 0, 1316));
    mm_dlg_enable(m->dlg, 0, 1309, mm_dlg_check(m->dlg, 0, 1317));
    mm_dlg_enable(m->dlg, 0, 1313, mm_dlg_check(m->dlg, 0, 1311));
    mm_dlg_enable(m->dlg, 0, 1312, mm_dlg_check(m->dlg, 0, 1310));
}
static void open169(mm_modal *m)
{
    mm_dlg_set_check(m->dlg, 0, 1315, 1);
    mm_dlg_set_check(m->dlg, 0, 1328, 1);
    mm_opt_load_page(m->dlg, 0, 169);
    enable169(m);
}
static void open123(mm_modal *m)
{
    mm_dlg_set_text(m->dlg, 0, 1090, MMJB_PRODUCT "   " MMJB_VERSION);
    char exe[1024] = "", line[1100];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) exe[n] = 0;
    snprintf(line, sizeof line, "Running From: %s", exe);
    mm_dlg_set_text(m->dlg, 0, 1496, line);
    mm_dlg_set_text(m->dlg, 0, 1215, "(not required)");
    mm_dlg_set_text(m->dlg, 0, 1424, "Linux: ALSA, libcdio-paranoia, LAME, mpg123, libvorbis, libFLAC, FreeType, Wayland.");
    mm_dlg_set_visible(m->dlg, 0, 1581, 0);
}
static const char *type_names[] = {
    "All music files", "MP3 files (*.mp3)", "WAV files (*.wav)", "Windows Media files (*.wma)",
    "Ogg Vorbis files (*.ogg)", "FLAC files (*.flac)", "Opus files (*.opus)", NULL };
static const char *type_ext[] = { NULL, ".mp3", ".wav", ".wma", ".ogg", ".flac", ".opus" };
static int has_subdirs(const char *path)
{
    DIR *dd = opendir(path);
    if (!dd) return 0;
    struct dirent *e;
    int any = 0;
    while (!any && (e = readdir(dd))) {
        if (e->d_name[0] == '.') continue;
        if (e->d_type == DT_DIR) any = 1;
        else if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) {
            char p[1400]; struct stat st;
            snprintf(p, sizeof p, "%s/%s", path, e->d_name);
            if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) any = 1;
        }
    }
    closedir(dd);
    return any;
}
static int cmp_names(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static int list_dir(const char *path, int dirs, char ***out)
{
    DIR *dd = opendir(path);
    int n = 0;
    *out = NULL;
    if (!dd) return 0;
    struct dirent *e;
    while ((e = readdir(dd))) {
        if (e->d_name[0] == '.') continue;
        char p[1400]; struct stat st;
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        if (stat(p, &st)) continue;
        if (dirs ? !S_ISDIR(st.st_mode) : !S_ISREG(st.st_mode)) continue;
        *out = realloc(*out, (size_t)(n + 1) * sizeof **out);
        (*out)[n++] = strdup(e->d_name);
    }
    closedir(dd);
    qsort(*out, (size_t)n, sizeof **out, cmp_names);
    return n;
}
static void node_path(mm_modal *m, int tree, int node, char *out, size_t n)
{
    int chain[64], k = 0;
    for (int x = node; x >= 0 && k < 64; x = mm_dlg_tree_parent(m->dlg, 0, tree, x)) chain[k++] = x;
    const char *root = mm_dlg_tree_label(m->dlg, 0, tree, chain[k - 1]);
    out[0] = 0;
    for (int r = 0; r < m->nroots; r++) if (!strcmp(m->roots[r][0], root)) snprintf(out, n, "%s", m->roots[r][1]);
    for (int i = k - 2; i >= 0; i--) {
        size_t l = strlen(out);
        snprintf(out + l, n - l, "%s%s", l && out[l - 1] == '/' ? "" : "/", mm_dlg_tree_label(m->dlg, 0, tree, chain[i]));
    }
}
static void expand_node(mm_modal *m, int tree, int node)
{
    char p[1100];
    node_path(m, tree, node, p, sizeof p);
    char **names;
    int n = list_dir(p, 1, &names);
    int last = node;
    for (int i = 0; i < n; i++) {
        char sub[1400];
        snprintf(sub, sizeof sub, "%s/%s", p, names[i]);
        last = mm_dlg_tree_add(m->dlg, 0, tree, node, names[i], has_subdirs(sub));
        free(names[i]);
    }
    (void)last;
    free(names);
    mm_dlg_tree_set_expanded(m->dlg, 0, tree, node, 1);
}
static void fill_files(mm_modal *m)
{
    int sel = mm_dlg_tree_selected(m->dlg, 0, 1080);
    mm_dlg_list_clear(m->dlg, 0, 1082);
    if (sel < 0) return;
    node_path(m, 1080, sel, m->dir, sizeof m->dir);
    mm_dlg_set_text(m->dlg, 0, 1081, m->dir);
    int ty = mm_dlg_combo_sel(m->dlg, 0, 1083);
    char **names;
    int n = list_dir(m->dir, 0, &names);
    for (int i = 0; i < n; i++) {
        const char *e = strrchr(names[i], '.');
        int ok = ty > 0 ? e && !strcasecmp(e, type_ext[ty]) : mm_lib_is_audio_file(names[i]);
        if (ok) mm_dlg_list_add(m->dlg, 0, 1082, names[i]);
        free(names[i]);
    }
    free(names);
    mm_dlg_set_text(m->dlg, 0, 1234, ""); mm_dlg_set_text(m->dlg, 0, 1235, ""); mm_dlg_set_text(m->dlg, 0, 1236, "");
}
static void reveal(mm_modal *m, int tree, const char *dir)
{
    int best = -1; size_t bl = 0;
    for (int r = 0; r < m->nroots; r++) {
        size_t l = strlen(m->roots[r][1]);
        if (!strncmp(dir, m->roots[r][1], l) && (dir[l] == '/' || dir[l] == 0 || l == 1) && l >= bl) { best = r; bl = l; }
    }
    if (best < 0) return;
    int node = -1;
    for (int i = 0; i < mm_dlg_list_count(m->dlg, 0, tree) + 64; i++)
        if (!strcmp(mm_dlg_tree_label(m->dlg, 0, tree, i), m->roots[best][0]) && mm_dlg_tree_parent(m->dlg, 0, tree, i) < 0) { node = i; break; }
    if (node < 0) return;
    const char *rest = dir + bl;
    char part[256];
    while (1) {
        if (!mm_dlg_tree_expanded(m->dlg, 0, tree, node)) expand_node(m, tree, node);
        while (*rest == '/') rest++;
        if (!*rest) break;
        size_t l = strcspn(rest, "/");
        if (l >= sizeof part) break;
        memcpy(part, rest, l); part[l] = 0;
        rest += l;
        int found = -1;
        for (int i = node + 1; ; i++) {
            const char *lb = mm_dlg_tree_label(m->dlg, 0, tree, i);
            if (!lb[0]) break;
            if (mm_dlg_tree_parent(m->dlg, 0, tree, i) == node && !strcmp(lb, part)) { found = i; break; }
        }
        if (found < 0) break;
        node = found;
    }
    mm_dlg_tree_select(m->dlg, 0, tree, node);
}
static void set_roots(mm_modal *m)
{
    const char *home = getenv("HOME");
    m->nroots = 0;
    if (home) { snprintf(m->roots[m->nroots][0], 512, "Home"); snprintf(m->roots[m->nroots][1], 512, "%s", home); m->nroots++; }
    const char *user = getenv("USER");
    char media[600];
    snprintf(media, sizeof media, "/run/media/%s", user ? user : "");
    if (user && has_subdirs(media)) { snprintf(m->roots[m->nroots][0], 512, "Removable media"); snprintf(m->roots[m->nroots][1], 512, "%.500s", media); m->nroots++; }
    snprintf(m->roots[m->nroots][0], 512, "File System"); snprintf(m->roots[m->nroots][1], 512, "/"); m->nroots++;
}
static void open106(mm_modal *m)
{
    set_roots(m);
    for (int r = 0; r < m->nroots; r++) mm_dlg_tree_add(m->dlg, 0, 1080, -1, m->roots[r][0], 1);
    for (int i = 0; type_names[i]; i++) mm_dlg_combo_add(m->dlg, 0, 1083, type_names[i]);
    mm_dlg_combo_set_sel(m->dlg, 0, 1083, 0);
    mm_dlg_set_check(m->dlg, 0, 1025, mm_opt_int(106, 1025));
    const char *last = mm_settings_get_str("Settings", "106.dir");
    mm_naming nm; mm_naming_defaults(&nm);
    reveal(m, 1080, last && *last ? last : nm.dir);
    if (mm_dlg_tree_selected(m->dlg, 0, 1080) < 0) mm_dlg_tree_select(m->dlg, 0, 1080, 0);
    fill_files(m);
}
static int cmd106(mm_modal *m, int id)
{
    int node;
    if (id == 1080) {
        if (mm_dlg_tree_event(m->dlg, &node)) {
            if (mm_dlg_tree_expanded(m->dlg, 0, 1080, node)) mm_dlg_tree_collapse(m->dlg, 0, 1080, node);
            else expand_node(m, 1080, node);
            mm_dlg_tree_select(m->dlg, 0, 1080, node);
        }
        fill_files(m);
    }
    if (id == 1083) fill_files(m);
    if (id == 1287) mm_dlg_list_select_all(m->dlg, 0, 1082, 1);
    if (id == 1082) {
        int i = mm_dlg_list_current(m->dlg, 0, 1082);
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", m->dir, mm_dlg_list_text(m->dlg, 0, 1082, i));
        mm_fileinfo fi;
        if (mm_tags_read(p, &fi) == 0) {
            mm_dlg_set_text(m->dlg, 0, 1234, fi.t.artist);
            mm_dlg_set_text(m->dlg, 0, 1235, fi.t.album);
            mm_dlg_set_text(m->dlg, 0, 1236, fi.t.title);
        }
    }
    return 1;
}
static void ok106(mm_modal *m)
{
    m->recursive = mm_dlg_check(m->dlg, 0, 1025);
    int n = mm_dlg_list_count(m->dlg, 0, 1082), any = 0;
    for (int i = 0; i < n; i++) any |= mm_dlg_list_selected(m->dlg, 0, 1082, i);
    m->paths = calloc((size_t)(n + 1), sizeof *m->paths);
    m->npaths = 0;
    if (!any && m->recursive) {
        m->paths[m->npaths++] = strdup(m->dir);
    } else {
        for (int i = 0; i < n; i++) {
            if (!mm_dlg_list_selected(m->dlg, 0, 1082, i)) continue;
            char p[1400];
            snprintf(p, sizeof p, "%s/%s", m->dir, mm_dlg_list_text(m->dlg, 0, 1082, i));
            m->paths[m->npaths++] = strdup(p);
        }
        if (m->recursive) {
            char **names;
            int nd = list_dir(m->dir, 1, &names);
            m->paths = realloc(m->paths, (size_t)(m->npaths + nd + 1) * sizeof *m->paths);
            for (int i = 0; i < nd; i++) {
                char p[1400];
                snprintf(p, sizeof p, "%s/%s", m->dir, names[i]);
                m->paths[m->npaths++] = strdup(p);
                free(names[i]);
            }
            free(names);
        }
    }
    mm_settings_set_str("Settings", "106.dir", m->dir);
    mm_settings_set_str("Settings", "106.1025", m->recursive ? "1" : "0");
}
static const char *const all_folders = "All folders";
static int removable(const char *dev)
{
    char rp[4096], p[4200];
    if (!realpath(dev, rp)) return 0;
    const char *b = strrchr(rp, '/');
    b = b ? b + 1 : rp;
    if (!strncmp(b, "sr", 2) || !strncmp(b, "loop", 4)) return 1;
    for (int up = 0; up < 2; up++) {
        snprintf(p, sizeof p, "/sys/class/block/%s/%sremovable", b, up ? "../" : "");
        FILE *f = fopen(p, "r");
        if (f) { int c = fgetc(f); fclose(f); return c == '1'; }
    }
    return 0;
}
static void unoct(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0')); s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}
static void mounts(mm_modal *m)
{
    static const char *const net[] = { "nfs", "nfs4", "cifs", "smb3", "smbfs", "fuse.sshfs", "9p", "afs", "ncpfs", NULL };
    static const char *const skip[] = { "iso9660", "udf", "squashfs", NULL };
    dev_t seen[24];
    FILE *f = fopen("/proc/self/mounts", "r");
    char src[512], dir[512], type[64];
    while (f && m->nmnt < 24 && fscanf(f, "%511s %511s %63s %*[^\n]", src, dir, type) == 3) {
        int rem = 0, k;
        for (k = 0; net[k]; k++) if (!strcmp(type, net[k])) rem = 1;
        if (!rem) {
            if (strncmp(src, "/dev/", 5)) continue;
            for (k = 0; skip[k] && strcmp(type, skip[k]); k++) {}
            if (skip[k] || removable(src)) continue;
        }
        unoct(dir);
        struct stat st;
        if (stat(dir, &st)) continue;
        for (k = 0; k < m->nmnt && seen[k] != st.st_dev; k++) {}
        if (k < m->nmnt) continue;
        seen[m->nmnt] = st.st_dev;
        m->mnt_rem[m->nmnt] = (char)rem;
        snprintf(m->mnt[m->nmnt++], 512, "%s", dir);
    }
    if (f) fclose(f);
}
static int mount_of(const mm_modal *m, const char *p)
{
    int best = -1; size_t bl = 0;
    for (int i = 0; i < m->nmnt; i++) {
        size_t l = strlen(m->mnt[i]);
        if (!strncmp(p, m->mnt[i], l) && (p[l] == '/' || !p[l] || l == 1) && l >= bl) { best = i; bl = l; }
    }
    return best;
}
static void open182(mm_modal *m)
{
    mounts(m);
    mm_dlg_combo_add(m->dlg, 0, 1225, "Local hard drives");
    mm_dlg_combo_add(m->dlg, 0, 1225, "All drives");
    for (int i = 0; i < m->nmnt; i++) mm_dlg_combo_add(m->dlg, 0, 1225, m->mnt[i]);
    mm_dlg_combo_set_sel(m->dlg, 0, 1225, 0);
    mm_dlg_set_text(m->dlg, 0, 1356, all_folders);
    mm_dlg_set_check(m->dlg, 0, 1025, 1);
    mm_dlg_set_check(m->dlg, 0, 1027, 1);
    for (int i = 9181; i <= 9183; i++) mm_dlg_set_check(m->dlg, 0, i, 1);
    mm_dlg_set_visible(m->dlg, 0, 1557, 0);
    mm_dlg_set_visible(m->dlg, 0, 1001, 0);
}
static int cmd182(mm_modal *m, int id)
{
    if (id == 1056) return 3;
    if (id == 1225) {
        const char *t = mm_dlg_text(m->dlg, 0, 1356);
        int s = mm_dlg_combo_sel(m->dlg, 0, 1225);
        if (t && strcmp(t, all_folders) && (s < 2 || mount_of(m, t) != s - 2)) mm_dlg_set_text(m->dlg, 0, 1356, all_folders);
    }
    return 1;
}
void mm_modal_scan_folder(mm_modal *m, const char *path)
{
    mm_dlg_set_text(m->dlg, 0, 1356, path);
    int k = mount_of(m, path);
    if (k >= 0) mm_dlg_combo_set_sel(m->dlg, 0, 1225, k + 2);
}
static void scan_add(mm_modal *m, const char *p, int *cap)
{
    if (m->npaths == *cap) { *cap = *cap ? *cap * 2 : 256; m->paths = realloc(m->paths, (size_t)*cap * sizeof *m->paths); }
    m->paths[m->npaths++] = strdup(p);
}
static void scan_dir(mm_modal *m, const char *dir, dev_t dev, const char *const *ext, int *cap, int depth)
{
    char low[1100];
    snprintf(low, sizeof low, "%s", dir);
    for (char *c = low; *c; c++) *c = (char)tolower((unsigned char)*c);
    int files = !strstr(low, "temporary internet files");
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1100]; struct stat st;
        snprintf(p, sizeof p, "%s%s%s", dir, dir[strlen(dir) - 1] == '/' ? "" : "/", e->d_name);
        if (lstat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (st.st_dev == dev && depth < 64) scan_dir(m, p, dev, ext, cap, depth + 1); continue; }
        if (!files || !S_ISREG(st.st_mode) || e->d_name[0] == '.') continue;
        const char *x = strrchr(e->d_name, '.');
        for (int k = 0; x && ext[k]; k++) if (!strcasecmp(x, ext[k])) { scan_add(m, p, cap); break; }
    }
    closedir(d);
}
static void ok182(mm_modal *m)
{
    int s = mm_dlg_combo_sel(m->dlg, 0, 1225), cap = 0;
    static const int ids[] = { 1025, 1025, 1027, 9181, 9182, 9183 };
    static const char *const all[] = { ".mp2", ".mp3", ".wma", ".ogg", ".flac", ".opus" };
    const char *ext[7]; int ne = 0;
    for (int k = 0; k < 6; k++) if (mm_dlg_check(m->dlg, 0, ids[k])) ext[ne++] = all[k];
    ext[ne] = NULL;
    const char *t = mm_dlg_text(m->dlg, 0, 1356);
    m->npaths = 0;
    for (int i = 0; i < m->nmnt; i++) {
        if (s >= 2 ? i != s - 2 : s == 0 && m->mnt_rem[i]) continue;
        const char *root = t && strcmp(t, all_folders) ? t : m->mnt[i];
        struct stat st;
        if (!stat(root, &st)) scan_dir(m, root, st.st_dev, ext, &cap, 0);
    }
}
int mm_modal_paths(mm_modal *m, char ***paths, int *recursive)
{
    *paths = m->paths; *recursive = m->recursive;
    return m->npaths;
}
enum { DT_WAV, DT_WMA, DT_MP3CBR, DT_MP3VBR, DT_FLAC, DT_OGG, DT_OPUS, DT_N };
static const char *dt_name[DT_N] = { "WAV", "WMA", "MP3 CBR", "MP3 VBR", "FLAC", "Ogg Vorbis", "Opus" };
static const struct { const char *name, *ext[3]; int dst[DT_N + 1]; } st_tab[] = {
    { "WAV", { ".wav" }, { DT_MP3CBR, DT_MP3VBR, DT_WMA, DT_FLAC, DT_OGG, DT_OPUS, -1 } },
    { "MP3", { ".mp3", ".mp2" }, { DT_WAV, DT_WMA, DT_MP3CBR, DT_MP3VBR, DT_FLAC, DT_OGG, DT_OPUS, -1 } },
    { "WMA", { ".wma" }, { DT_WMA, DT_WAV, DT_MP3CBR, DT_MP3VBR, DT_FLAC, DT_OGG, DT_OPUS, -1 } },
    { "FLAC", { ".flac" }, { DT_WAV, DT_MP3CBR, DT_MP3VBR, DT_WMA, DT_FLAC, DT_OGG, DT_OPUS, -1 } },
    { "Ogg Vorbis", { ".ogg", ".oga" }, { DT_WAV, DT_MP3CBR, DT_MP3VBR, DT_WMA, DT_FLAC, DT_OGG, DT_OPUS, -1 } },
    { "Opus", { ".opus" }, { DT_WAV, DT_MP3CBR, DT_MP3VBR, DT_WMA, DT_FLAC, DT_OGG, DT_OPUS, -1 } },
};
#define NST (int)(sizeof st_tab / sizeof st_tab[0])
static const int mp3_kbps[] = { 8, 16, 18, 20, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
static const int wma_kbps[] = { 32, 36, 40, 44, 48, 64, 80, 96, 128, 160 };
static const int opus_kbps[] = { 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 160, 192, 256 };
static const struct { int rate, bits, ch; const char *label; } wav_pre[] = {
    { 0, 16, 0, "16 bit" }, { 8000, 8, 1, "8k 8 bit M" }, { 11025, 8, 1, "11k 8 bit M" },
    { 22050, 16, 1, "22k 16 bit M" }, { 22050, 16, 2, "22k 16 bit S" }, { 32000, 16, 2, "32k 16 bit S" },
    { 44100, 16, 2, "44k 16 bit S" }, { 48000, 16, 2, "48k 16 bit S" } };
#define NA(a) (int)(sizeof a / sizeof a[0])
static void dt_range(int dt, int *lo, int *hi, int *def)
{
    switch (dt) {
    case DT_MP3CBR: *lo = 0; *hi = NA(mp3_kbps) - 1; *def = 11; break;
    case DT_MP3VBR: *lo = 1; *hi = 100; *def = 50; break;
    case DT_WMA: *lo = 0; *hi = NA(wma_kbps) - 1; *def = NA(wma_kbps) - 1; break;
    case DT_WAV: *lo = 0; *hi = NA(wav_pre) - 1; *def = 0; break;
    case DT_FLAC: *lo = 0; *hi = 8; *def = 5; break;
    case DT_OGG: *lo = 0; *hi = 11; *def = 6; break;
    default: *lo = 0; *hi = NA(opus_kbps) - 1; *def = 9; break;
    }
}
static void dt_label(int dt, int pos, char *b, size_t n)
{
    switch (dt) {
    case DT_MP3CBR: snprintf(b, n, "%d kbps", mp3_kbps[pos]); break;
    case DT_MP3VBR: snprintf(b, n, "%d%%", pos); break;
    case DT_WMA: snprintf(b, n, "%d kbps", wma_kbps[pos]); break;
    case DT_WAV: snprintf(b, n, "%s", wav_pre[pos].label); break;
    case DT_FLAC: snprintf(b, n, "Level %d", pos); break;
    case DT_OGG: snprintf(b, n, "Quality %d", pos - 1); break;
    default: snprintf(b, n, "%d kbps", opus_kbps[pos]); break;
    }
}
static void dt_out(int dt, int pos, mm_conv_out *o)
{
    memset(o, 0, sizeof *o);
    switch (dt) {
    case DT_MP3CBR: o->enc.fmt = MM_ENC_MP3; o->enc.kbps = mp3_kbps[pos]; break;
    case DT_MP3VBR: o->enc.fmt = MM_ENC_MP3; o->enc.vbr = 1; o->enc.quality = pos; break;
    case DT_WMA: o->enc.fmt = MM_ENC_WMA; o->enc.kbps = wma_kbps[pos]; break;
    case DT_WAV: o->enc.fmt = MM_ENC_WAV; o->enc.wav_bits = wav_pre[pos].bits; o->wav_rate = wav_pre[pos].rate; o->wav_ch = wav_pre[pos].ch; break;
    case DT_FLAC: o->enc.fmt = MM_ENC_FLAC; o->enc.flac_level = pos; break;
    case DT_OGG: o->enc.fmt = MM_ENC_OGG; o->enc.vbr = 1; o->enc.vorbis_q = pos - 1; break;
    default: o->enc.fmt = MM_ENC_OPUS; o->enc.kbps = opus_kbps[pos]; break;
    }
    o->enc.mp3_level = mm_opt_int(125, 1118);
}
static int cur_dt(mm_modal *m) { return st_tab[m->cs].dst[m->cd]; }
static void conv_slider(mm_modal *m)
{
    int dt = cur_dt(m), lo, hi, def;
    dt_range(dt, &lo, &hi, &def);
    if (m->cpos[dt] < lo || m->cpos[dt] > hi) m->cpos[dt] = def;
    mm_dlg_set_track(m->dlg, 0, 1299, m->cpos[dt], lo, hi);
    char b[64];
    dt_label(dt, m->cpos[dt], b, sizeof b);
    mm_dlg_set_text(m->dlg, 0, 1300, b);
}
static void conv_names(mm_modal *m)
{
    mm_dlg_list_clear(m->dlg, 0, 1147);
    mm_conv_out o; dt_out(cur_dt(m), 0, &o);
    int n = mm_dlg_list_count(m->dlg, 0, 1145);
    for (int i = 0; i < n; i++) {
        if (!mm_dlg_list_selected(m->dlg, 0, 1145, i)) continue;
        char p[1100], q[1100];
        snprintf(p, sizeof p, "%s", mm_dlg_list_text(m->dlg, 0, 1145, i));
        mm_conv_out_name(p, ".", o.enc.fmt, q, sizeof q);
        mm_dlg_list_add(m->dlg, 0, 1147, q + 2);
    }
}
static void conv_files(mm_modal *m)
{
    mm_dlg_list_clear(m->dlg, 0, 1145);
    char **names;
    int n = list_dir(m->src, 0, &names);
    for (int i = 0; i < n; i++) {
        const char *e = strrchr(names[i], '.');
        int ok = 0;
        for (int k = 0; k < 3 && st_tab[m->cs].ext[k]; k++) if (e && !strcasecmp(e, st_tab[m->cs].ext[k])) ok = 1;
        if (ok) mm_dlg_list_add(m->dlg, 0, 1145, names[i]);
        free(names[i]);
    }
    free(names);
    mm_dlg_set_text(m->dlg, 0, 1150, m->src);
    mm_dlg_set_text(m->dlg, 0, 1151, m->dst);
    conv_names(m);
}
static void conv_dsttypes(mm_modal *m)
{
    mm_dlg_combo_clear(m->dlg, 0, 1149);
    int n = 0;
    while (st_tab[m->cs].dst[n] >= 0) mm_dlg_combo_add(m->dlg, 0, 1149, dt_name[st_tab[m->cs].dst[n++]]);
    if (m->cd >= n) m->cd = 0;
    mm_dlg_combo_set_sel(m->dlg, 0, 1149, m->cd);
    conv_slider(m);
}
static void open128(mm_modal *m)
{
    set_roots(m);
    for (int r = 0; r < m->nroots; r++) {
        mm_dlg_tree_add(m->dlg, 0, 1144, -1, m->roots[r][0], 1);
        mm_dlg_tree_add(m->dlg, 0, 1146, -1, m->roots[r][0], 1);
    }
    mm_naming nm; mm_naming_defaults(&nm);
    const char *a = mm_settings_get_str("FileConv", "SourceDir"), *b = mm_settings_get_str("FileConv", "DestDir");
    snprintf(m->src, sizeof m->src, "%s", a && *a ? a : nm.dir);
    snprintf(m->dst, sizeof m->dst, "%s", b && *b ? b : nm.dir);
    reveal(m, 1144, m->src); reveal(m, 1146, m->dst);
    for (int i = 0; i < NST; i++) mm_dlg_combo_add(m->dlg, 0, 1148, st_tab[i].name);
    m->cs = mm_settings_get_int("FileConv", "SourceType", 0);
    m->cd = mm_settings_get_int("FileConv", "DestType", 0);
    if (m->cs < 0 || m->cs >= NST) m->cs = 0;
    for (int i = 0; i < DT_N; i++) m->cpos[i] = -1000;
    char k[32];
    for (int i = 0; i < DT_N; i++) { snprintf(k, sizeof k, "Quality%d", i); m->cpos[i] = mm_settings_get_int("FileConv", k, -1000); }
    mm_dlg_combo_set_sel(m->dlg, 0, 1148, m->cs);
    conv_dsttypes(m);
    conv_files(m);
}
static void conv_tree(mm_modal *m, int tree)
{
    int node;
    if (mm_dlg_tree_event(m->dlg, &node)) {
        if (mm_dlg_tree_expanded(m->dlg, 0, tree, node)) mm_dlg_tree_collapse(m->dlg, 0, tree, node);
        else expand_node(m, tree, node);
        mm_dlg_tree_select(m->dlg, 0, tree, node);
    }
    int sel = mm_dlg_tree_selected(m->dlg, 0, tree);
    if (sel >= 0) node_path(m, tree, sel, tree == 1144 ? m->src : m->dst, sizeof m->src);
}
static int cmd128(mm_modal *m, int id)
{
    if (m->conv && id != 2) return 0;
    switch (id) {
    case 1144: case 1146: conv_tree(m, id); conv_files(m); break;
    case 1145: conv_names(m); break;
    case 1148: m->cs = mm_dlg_combo_sel(m->dlg, 0, 1148); conv_dsttypes(m); conv_files(m); break;
    case 1149: m->cd = mm_dlg_combo_sel(m->dlg, 0, 1149); conv_slider(m); conv_names(m); break;
    case 1299: m->cpos[cur_dt(m)] = mm_dlg_track(m->dlg, 0, 1299); conv_slider(m); break;
    case 1152: mm_dlg_list_select_all(m->dlg, 0, 1145, 1); conv_names(m); break;
    case 1059: mm_dlg_list_select_all(m->dlg, 0, 1145, 0); conv_names(m); break;
    case 1153: {
        int n = mm_dlg_list_count(m->dlg, 0, 1145), k = 0;
        char **p = calloc((size_t)n + 1, sizeof *p);
        for (int i = 0; i < n; i++) {
            if (!mm_dlg_list_selected(m->dlg, 0, 1145, i)) continue;
            char b[1400];
            snprintf(b, sizeof b, "%s/%s", m->src, mm_dlg_list_text(m->dlg, 0, 1145, i));
            p[k++] = strdup(b);
        }
        mm_conv_out o;
        dt_out(cur_dt(m), m->cpos[cur_dt(m)], &o);
        if (k) {
            mkdir(m->dst, 0755);
            m->conv = mm_conv_start(p, k, m->dst, &o);
            m->conv_n = k; m->conv_done = 0;
            mm_dlg_enable(m->dlg, 0, 1153, 0);
        }
        for (int i = 0; i < k; i++) free(p[i]);
        free(p);
        mm_settings_set_str("FileConv", "SourceDir", m->src);
        mm_settings_set_str("FileConv", "DestDir", m->dst);
        mm_settings_set_int("FileConv", "SourceType", m->cs);
        mm_settings_set_int("FileConv", "DestType", m->cd);
        char kk[32];
        for (int i = 0; i < DT_N; i++) if (m->cpos[i] > -1000) { snprintf(kk, sizeof kk, "Quality%d", i); mm_settings_set_int("FileConv", kk, m->cpos[i]); }
        break;
    }
    }
    return 1;
}
static void x_files(mm_modal *m);
int mm_modal_conv_fd(const mm_modal *m) { return m && m->conv ? mm_conv_fd(m->conv) : -1; }
int mm_modal_conv_events(mm_modal *m, char *msg, size_t mn)
{
    int r = 0;
    mm_conv_event ev;
    while (m->conv && mm_conv_poll(m->conv, &ev)) {
        char b[1200];
        switch (ev.kind) {
        case MM_CONV_EV_START: case MM_CONV_EV_PROGRESS: if (m->id == 137) {
            snprintf(b, sizeof b, "Export Playlist Tracks - %d of %d: %d%%", ev.file + 1, m->conv_n, ev.pct);
            mm_dlg_set_title(m->dlg, b);
            r |= 1;
            break;
        } else {
            const char *f = strrchr(ev.path, '/');
            if (ev.kind == MM_CONV_EV_START) snprintf(b, sizeof b, "Converting %s.  Please wait...", f ? f + 1 : ev.path);
            else snprintf(b, sizeof b, "Converting %d of %d: %d%%", ev.file + 1, m->conv_n, ev.pct);
            mm_dlg_set_text(m->dlg, 0, 1151, b);
            r |= 1;
            break;
        }
        case MM_CONV_EV_DONE: m->conv_done++; r |= 1; break;
        case MM_CONV_EV_FAIL:
            snprintf(msg, mn, "%s\n%s\nCancelling Conversion Operation!", ev.msg, ev.path);
            r |= 4;
            break;
        case MM_CONV_EV_FINISHED:
            mm_conv_free(m->conv); m->conv = NULL;
            if (m->id == 137) {
                mm_dlg_set_title(m->dlg, "Export Playlist Tracks");
                for (int i = 0; i < 4; i++) mm_dlg_enable(m->dlg, 0, (int[]){ 1198, 1336, 1337, 1341 }[i], 1);
                x_files(m);
                r |= 3;
                break;
            }
            mm_dlg_set_text(m->dlg, 0, 1151, m->dst);
            mm_dlg_enable(m->dlg, 0, 1153, 1);
            r |= 3;
            break;
        }
    }
    return r;
}
static int x_wav(mm_modal *m) { return mm_dlg_check(m->dlg, 0, 1336); }
static void x_space(mm_modal *m)
{
    char b[64];
    struct statvfs sv;
    if (!statvfs(m->dst, &sv)) snprintf(b, sizeof b, "%llu MB", (unsigned long long)sv.f_bavail * sv.f_frsize >> 20);
    else snprintf(b, sizeof b, "?");
    mm_dlg_set_text(m->dlg, 0, 1201, b);
    long long need = 0;
    for (int i = 0; i < m->npaths; i++) need += x_wav(m) ? m->xwav[i] : m->xcopy[i];
    snprintf(b, sizeof b, "%lld MB", (need + (1 << 20) - 1) >> 20);
    mm_dlg_set_text(m->dlg, 0, 1197, b);
}
static void x_files(mm_modal *m)
{
    mm_dlg_list_clear(m->dlg, 0, 1199);
    char **names;
    int n = list_dir(m->dst, 0, &names);
    for (int i = 0; i < n; i++) { mm_dlg_list_add(m->dlg, 0, 1199, names[i]); free(names[i]); }
    free(names);
    x_space(m);
}
void mm_modal_set_export(mm_modal *m, char *const *paths, int n)
{
    if (!m || m->id != 137) return;
    m->paths = calloc((size_t)n + 1, sizeof *m->paths);
    m->xcopy = calloc((size_t)n + 1, sizeof *m->xcopy);
    m->xwav = calloc((size_t)n + 1, sizeof *m->xwav);
    m->npaths = 0;
    for (int i = 0; i < n; i++) {
        struct stat st;
        if (strstr(paths[i], "://") || stat(paths[i], &st) || !S_ISREG(st.st_mode)) continue;
        int k = m->npaths++;
        m->paths[k] = strdup(paths[i]);
        m->xcopy[k] = st.st_size;
        mm_decoder *d = mm_decoder_open(paths[i]);
        m->xwav[k] = d && d->total_frames > 0 && d->rate > 0 ? d->total_frames * 44100 / d->rate * 4 + 44 : st.st_size;
        mm_decoder_close(d);
    }
    x_space(m);
}
static void open137(mm_modal *m)
{
    set_roots(m);
    for (int r = 0; r < m->nroots; r++) mm_dlg_tree_add(m->dlg, 0, 1200, -1, m->roots[r][0], 1);
    const char *last = mm_settings_get_str("Export", "Dir");
    mm_naming nm; mm_naming_defaults(&nm);
    snprintf(m->dst, sizeof m->dst, "%s", last && *last ? last : nm.dir);
    reveal(m, 1200, m->dst);
    if (mm_dlg_tree_selected(m->dlg, 0, 1200) < 0) mm_dlg_tree_select(m->dlg, 0, 1200, 0);
    int copy = mm_settings_get_int("Export", "CopyAsIs", 0);
    mm_dlg_set_check(m->dlg, 0, 1336, !copy);
    mm_dlg_set_check(m->dlg, 0, 1337, copy);
    int sel = mm_dlg_tree_selected(m->dlg, 0, 1200);
    if (sel >= 0) node_path(m, 1200, sel, m->dst, sizeof m->dst);
    x_files(m);
}
int mm_modal_x_delete(mm_modal *m)
{
    int n = mm_dlg_list_count(m->dlg, 0, 1199), del = 0;
    for (int i = 0; i < n; i++) {
        if (!mm_dlg_list_selected(m->dlg, 0, 1199, i)) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", m->dst, mm_dlg_list_text(m->dlg, 0, 1199, i));
        if (!unlink(p)) del++;
    }
    x_files(m);
    return del;
}
int mm_modal_x_has_selection(mm_modal *m)
{
    int n = mm_dlg_list_count(m->dlg, 0, 1199);
    for (int i = 0; i < n; i++) if (mm_dlg_list_selected(m->dlg, 0, 1199, i)) return 1;
    return 0;
}
const char *mm_modal_x_start(mm_modal *m)
{
    static char msg[300];
    if (m->conv) return NULL;
    if (!m->npaths) return "The playlist has no music files to export.";
    if (access(m->dst, W_OK))
        return "Cannot write to the selected destination folder.\nIt may be a read only media or you may not have write access to the folder.\nPlease select a different destination.";
    long long need = 0;
    for (int i = 0; i < m->npaths; i++) need += x_wav(m) ? m->xwav[i] : m->xcopy[i];
    struct statvfs sv;
    long long have = !statvfs(m->dst, &sv) ? (long long)sv.f_bavail * (long long)sv.f_frsize : 0;
    int nmb = (int)((need + (1 << 20) - 1) >> 20), hmb = (int)(have >> 20);
    if (need > have) {
        snprintf(msg, sizeof msg, "You do not have enough available disk space\nYou need %d MB, you have %d MB, you need to free up %d MB", nmb, hmb, nmb - hmb);
        return msg;
    }
    mm_conv_out o;
    memset(&o, 0, sizeof o);
    if (x_wav(m)) { o.enc.fmt = MM_ENC_WAV; o.enc.wav_bits = 16; o.wav_rate = 44100; o.wav_ch = 2; }
    else o.copy = 1;
    m->conv = mm_conv_start(m->paths, m->npaths, m->dst, &o);
    if (!m->conv) return "Unable to start the export.";
    m->conv_n = m->npaths; m->conv_done = 0;
    for (int i = 0; i < 4; i++) mm_dlg_enable(m->dlg, 0, (int[]){ 1198, 1336, 1337, 1341 }[i], 0);
    mm_settings_set_str("Export", "Dir", m->dst);
    mm_settings_set_int("Export", "CopyAsIs", !x_wav(m));
    mm_settings_save();
    return NULL;
}
static int cmd137(mm_modal *m, int id)
{
    if (m->conv) return 0;
    int node;
    switch (id) {
    case 1200:
        if (mm_dlg_tree_event(m->dlg, &node)) {
            if (mm_dlg_tree_expanded(m->dlg, 0, 1200, node)) mm_dlg_tree_collapse(m->dlg, 0, 1200, node);
            else expand_node(m, 1200, node);
            mm_dlg_tree_select(m->dlg, 0, 1200, node);
        }
        if ((node = mm_dlg_tree_selected(m->dlg, 0, 1200)) >= 0) node_path(m, 1200, node, m->dst, sizeof m->dst);
        x_files(m);
        return 1;
    case 1336: case 1337: x_space(m); return 1;
    case 1341: return mm_modal_x_has_selection(m) ? 3 : 1;
    case 1198: return 5;
    }
    return 1;
}
void mm_modal_mismatch(mm_modal *m, const mm_fileinfo *fi)
{
    const mm_tag *t[2] = { &fi->v1, &fi->v2 };
    static const int base[2] = { 1342, 1349 };
    for (int k = 0; k < 2; k++) {
        char b[32];
        mm_dlg_set_text(m->dlg, 0, base[k] + 0, t[k]->title);
        mm_dlg_set_text(m->dlg, 0, base[k] + 1, t[k]->artist);
        mm_dlg_set_text(m->dlg, 0, base[k] + 2, t[k]->album);
        snprintf(b, sizeof b, t[k]->year ? "%d" : "", t[k]->year);
        mm_dlg_set_text(m->dlg, 0, base[k] + 3, b);
        mm_dlg_set_text(m->dlg, 0, base[k] + 4, "");
        mm_dlg_set_text(m->dlg, 0, base[k] + 5, t[k]->genre);
        snprintf(b, sizeof b, t[k]->track ? "%d" : "", t[k]->track);
        mm_dlg_set_text(m->dlg, 0, base[k] + 6, b);
    }
    mm_dlg_set_check(m->dlg, 0, mm_opt_int(130, 1009) ? 1009 : 1093, 1);
}
int mm_modal_mismatch_choice(mm_modal *m)
{
    int v1 = mm_dlg_check(m->dlg, 0, 1009);
    if (mm_dlg_check(m->dlg, 0, 1585)) {
        mm_settings_set_str("Settings", "130.1589", "0");
        mm_settings_set_str("Settings", "130.1009", v1 ? "1" : "0");
        mm_settings_set_str("Settings", "130.1093", v1 ? "0" : "1");
        mm_settings_save();
    }
    return v1 ? 1 : 2;
}
void mm_modal_progress(mm_modal *m, const char *text, int permille)
{
    mm_dlg_set_text(m->dlg, 0, 1164, text);
    mm_dlg_set_progress(m->dlg, 0, 1163, permille);
}
static void open_mmdb129(mm_modal *m)
{
    mm_dlg_set_title(m->dlg, "Updating your music library files.  Please wait...");
    mm_dlg_set_progress(m->dlg, 0, 1000, 0);
}
void mm_modal_mmdb_progress(mm_modal *m, int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    mm_dlg_set_progress(m->dlg, 0, 1000, percent * 10);
}
static void open150(mm_modal *m)
{
    mm_opt_load_page(m->dlg, 0, 150);
    mm_dlg_set_visible(m->dlg, 0, 1255, 0);
}
static int cmd150(mm_modal *m, int id)
{
    if (id == 1268) mm_dlg_set_text(m->dlg, 0, 1254, "");
    if (id == 1269) mm_dlg_set_text(m->dlg, 0, 1011, "");
    return 1;
}
static int cmp_str(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
void mm_modal_pl_refresh(mm_modal *m)
{
    char dir[1100];
    mm_playlists_dir(dir, sizeof dir);
    mm_dlg_list_clear(m->dlg, 0, 1373);
    DIR *dd = opendir(dir);
    if (!dd) return;
    char **nm = NULL; int n = 0;
    struct dirent *e;
    while ((e = readdir(dd))) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] == '.' || l < 5 || strcasecmp(e->d_name + l - 4, ".m3u")) continue;
        if (!strcasecmp(e->d_name, "DefaultPlayList.m3u")) continue;
        nm = realloc(nm, (size_t)(n + 1) * sizeof *nm);
        nm[n++] = strndup(e->d_name, l - 4);
    }
    closedir(dd);
    qsort(nm, (size_t)n, sizeof *nm, cmp_str);
    for (int i = 0; i < n; i++) { mm_dlg_list_add(m->dlg, 0, 1373, nm[i]); free(nm[i]); }
    free(nm);
}
static void open122(mm_modal *m)
{
    mm_dlg_set_text(m->dlg, 0, 1088, "What should the playlist be called?");
    mm_dlg_set_visible(m->dlg, 0, 1373, 1);
    mm_modal_pl_refresh(m);
    mm_dlg_set_focus(m->dlg, 0, 1089);
}
static int cmd122(mm_modal *m, int id)
{
    if (id == 1373) {
        int i = mm_dlg_list_current(m->dlg, 0, 1373);
        if (i >= 0 && i < mm_dlg_list_count(m->dlg, 0, 1373)) mm_dlg_set_text(m->dlg, 0, 1089, mm_dlg_list_text(m->dlg, 0, 1373, i));
        return 1;
    }
    if (id == 3) return 3;
    return 0;
}
int mm_modal_pl_selected(mm_modal *m)
{
    int n = mm_dlg_list_count(m->dlg, 0, 1373), k = 0;
    for (int i = 0; i < n; i++) k += mm_dlg_list_selected(m->dlg, 0, 1373, i) != 0;
    return k;
}
int mm_modal_pl_delete(mm_modal *m)
{
    char dir[1100], p[1400];
    mm_playlists_dir(dir, sizeof dir);
    int k = 0;
    for (int i = mm_dlg_list_count(m->dlg, 0, 1373) - 1; i >= 0; i--) {
        if (!mm_dlg_list_selected(m->dlg, 0, 1373, i)) continue;
        snprintf(p, sizeof p, "%s/%s.m3u", dir, mm_dlg_list_text(m->dlg, 0, 1373, i));
        if (unlink(p)) perror(p); else k++;
        mm_dlg_list_remove(m->dlg, 0, 1373, i);
    }
    return k;
}
int mm_modal_pl_path(mm_modal *m, char *out, size_t n, char *name, size_t nn)
{
    const char *t = mm_dlg_text(m->dlg, 0, 1089);
    while (*t == ' ') t++;
    char b[512];
    snprintf(b, sizeof b, "%s", t);
    size_t l = strlen(b);
    while (l && b[l - 1] == ' ') b[--l] = 0;
    for (char *s = b; *s; s++) if (*s == '/') *s = '_';
    if (!l || !strcmp(b, ".") || !strcmp(b, "..")) return 0;
    if (l > 4 && !strcasecmp(b + l - 4, ".m3u")) b[l - 4] = 0;
    if (!strcasecmp(b, "DefaultPlayList")) return -1;
    char dir[1100];
    mm_playlists_dir(dir, sizeof dir);
    snprintf(out, n, "%s/%s.m3u", dir, b);
    snprintf(name, nn, "%s", b);
    return 1;
}
static int g_bypass_key;
void mm_modal_bypass_start(int key) { g_bypass_key = key; }
int mm_modal_bypassed(int key)
{
    char k[32]; snprintf(k, sizeof k, "%d", key);
    return mm_settings_get_int("Bypass", k, 0);
}
static void ok146(mm_modal *m)
{
    if (!g_bypass_key) return;
    char k[32]; snprintf(k, sizeof k, "%d", g_bypass_key);
    mm_settings_set_int("Bypass", k, mm_dlg_check(m->dlg, 0, 1233));
    mm_settings_save();
}
static const char *g_ctx_data;
static void tip_next(mm_modal *m)
{
    char buf[1100];
    if (!m->tips) return;
    for (int pass = 0; pass < 2; pass++) {
        while (fgets(buf, sizeof buf, m->tips)) {
            if (buf[0] == ' ' || buf[0] == '\t' || buf[0] == '\n' || buf[0] == '\r' || buf[0] == ';') continue;
            size_t l = strlen(buf);
            while (l && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
            mm_dlg_set_text(m->dlg, 0, 1594, buf);
            return;
        }
        fseek(m->tips, 0, SEEK_SET);
    }
}
static void open306(mm_modal *m)
{
    mm_dlg_set_check(m->dlg, 0, 1591, mm_settings_get_int("Tip", "StartUp", 0) == 0);
    char p[1300];
    snprintf(p, sizeof p, "%s/HTML_HELP/tips.txt", g_ctx_data ? g_ctx_data : "data");
    int w, h;
    mm_dlg_ctl_size(m->dlg, 0, 1593, &w, &h);
    mm_canvas pic;
    if (w > 0 && h > 0 && !mm_canvas_init(&pic, w, h)) {
        mm_fill(&pic, (mm_rect){ 0, 0, w, h }, 0xffffffffu);
        mm_canvas bulb;
        char bp[1300];
        snprintf(bp, sizeof bp, "%s/Resources/mmjb_308.bmp", g_ctx_data ? g_ctx_data : "data");
        int bw = 0, bh = 16;
        if (!mm_bmp_load(bp, &bulb)) { mm_blit(&pic, 0, 0, &bulb, 0, 0, bulb.w, bulb.h); bw = bulb.w; bh = bulb.h; mm_canvas_free(&bulb); }
        mm_text_draw(&pic, mm_font_get("MS Sans Serif,10,FW_BOLD"), "Did you know...", (mm_rect){ bw, 0, w - bw, bh }, MM_ALIGN_LEFT, 0xff000000u);
        mm_dlg_set_image(m->dlg, 0, 1593, &pic);
        mm_canvas_free(&pic);
    }
    m->tips = fopen(p, "r");
    if (!m->tips) {
        char t[1400];
        snprintf(t, sizeof t, "Tips file does not exist in the at:\n%s", p);
        mm_dlg_set_text(m->dlg, 0, 1594, t);
        mm_dlg_enable(m->dlg, 0, 1592, 0);
        return;
    }
    struct stat st;
    long pos = mm_settings_get_int("Tip", "FilePos", 0);
    if (!fstat(fileno(m->tips), &st)) {
        char ts[64];
        snprintf(ts, sizeof ts, "%s", ctime(&st.st_mtime));
        size_t l = strlen(ts);
        while (l && (ts[l - 1] == '\n' || ts[l - 1] == ' ')) ts[--l] = 0;
        const char *old = mm_settings_get_str("Tip", "TimeStamp");
        if (!old || strcmp(old, ts)) { pos = 0; mm_settings_set_str("Tip", "TimeStamp", ts); }
    }
    if (fseek(m->tips, pos, SEEK_SET)) { mm_dlg_set_text(m->dlg, 0, 1594, "Could not read the tips file."); return; }
    tip_next(m);
}
static void close306(mm_modal *m)
{
    if (m->tips) {
        mm_settings_set_int("Tip", "FilePos", (int)ftell(m->tips));
        fclose(m->tips); m->tips = NULL;
    }
    mm_settings_set_int("Tip", "StartUp", !mm_dlg_check(m->dlg, 0, 1591));
    mm_settings_save();
}
static char **g_skin_names; static int g_nskins, g_skin_cur = -1, g_skin_def = -1;
void mm_modal_set_skins(char **names, int n, int cur, int def)
{
    g_skin_names = names; g_nskins = n; g_skin_cur = cur; g_skin_def = def;
}
static void open129(mm_modal *m)
{
    mm_dlg_set_text(m->dlg, 0, 1186, "Select a skin:");
    for (int i = 0; i < g_nskins; i++) {
        char t[300];
        snprintf(t, sizeof t, "%s%s", g_skin_names[i], i == g_skin_def ? " (default)" : "");
        mm_dlg_list_add(m->dlg, 0, 1024, t);
    }
    if (g_skin_cur >= 0 && g_skin_cur < g_nskins) {
        mm_dlg_list_set_selected(m->dlg, 0, 1024, g_skin_cur, 1);
        mm_dlg_list_set_current(m->dlg, 0, 1024, g_skin_cur);
    }
    mm_dlg_set_focus(m->dlg, 0, 1024);
}
int mm_modal_skin_selected(mm_modal *m)
{
    int n = mm_dlg_list_count(m->dlg, 0, 1024);
    for (int i = 0; i < n; i++) if (mm_dlg_list_selected(m->dlg, 0, 1024, i)) return i;
    return -1;
}
static int cmd129(mm_modal *m, int id)
{
    if (id == 1286) return 4;
    if (id == 1024 && mm_dlg_list_dblclick(m->dlg)) return 4;
    return 1;
}
static void fill297(mm_modal *m)
{
    const char *cur = mm_dsp_current();
    char keep[512];
    int row = -1, n0 = mm_dlg_list_count(m->dlg, 0, 1373);
    for (int i = 0; i < n0; i++) if (mm_dlg_list_selected(m->dlg, 0, 1373, i)) row = i;
    snprintf(keep, sizeof keep, "%s", !m->dsp_full ? (cur ? cur : MM_LV2_NONE)
             : row > 0 && row < m->ndsp_rows ? m->dsp_rows[row] : row == 0 ? MM_LV2_NONE : cur ? cur : MM_LV2_NONE);
    m->dsp_full = mm_lv2_count() > 0 || (mm_lv2_scanned() && !mm_lv2_scan_busy());
    mm_dlg_list_clear(m->dlg, 0, 1373);
    free(m->dsp_rows); m->dsp_rows = NULL; m->ndsp_rows = 0;
    int n = mm_lv2_count();
    m->dsp_rows = calloc((size_t)n + 1, sizeof *m->dsp_rows);
    snprintf(m->dsp_rows[m->ndsp_rows++], 512, "%s", MM_LV2_NONE);
    mm_dlg_list_add(m->dlg, 0, 1373, "(No Effects)");
    int sel = 0;
    for (int i = 0; i < n; i++) {
        const mm_lv2_entry *e = mm_lv2_entry_at(i);
        if (!e || !e->ok) continue;
        if (!strcmp(e->uri, keep)) sel = m->ndsp_rows;
        snprintf(m->dsp_rows[m->ndsp_rows++], 512, "%s", e->uri);
        mm_dlg_list_add(m->dlg, 0, 1373, e->name);
    }
    if (!sel && strcmp(keep, MM_LV2_NONE) && cur && !strcmp(keep, cur) && mm_lv2_scanned()) {
        char t[600]; snprintf(t, sizeof t, "%s (not found)", mm_dsp_name()[0] ? mm_dsp_name() : cur);
        char (*r)[512] = realloc(m->dsp_rows, (size_t)(m->ndsp_rows + 1) * sizeof *m->dsp_rows);
        if (r) { m->dsp_rows = r; sel = m->ndsp_rows; snprintf(m->dsp_rows[m->ndsp_rows++], 512, "%s", cur); mm_dlg_list_add(m->dlg, 0, 1373, t); }
    }
    mm_dlg_list_set_selected(m->dlg, 0, 1373, sel, 1);
    mm_dlg_list_set_current(m->dlg, 0, 1373, sel);
    int busy = mm_lv2_scan_busy();
    mm_dlg_set_text(m->dlg, 0, 9310, busy ? "Searching..." : "Rescan");
    mm_dlg_enable(m->dlg, 0, 9310, !busy && mm_lv2_available());
}
static void open297(mm_modal *m)
{
    mm_dlg_set_visible(m->dlg, 0, 2, 0);
    fill297(m);
    mm_dlg_set_focus(m->dlg, 0, 1373);
}
void mm_modal_dsp_scanned(mm_modal *m) { if (m && m->id == 297) fill297(m); }
const char *mm_modal_dsp_choice(mm_modal *m) { return m && m->id == 297 ? m->dsp_uri : NULL; }
static int cmd297(mm_modal *m, int id)
{
    (void)m;
    if (id == 9310) return 5;
    return 1;
}
static void ok297(mm_modal *m)
{
    int n = mm_dlg_list_count(m->dlg, 0, 1373), row = 0;
    for (int i = 0; i < n; i++) if (mm_dlg_list_selected(m->dlg, 0, 1373, i)) row = i;
    snprintf(m->dsp_uri, sizeof m->dsp_uri, "%s", row < m->ndsp_rows ? m->dsp_rows[row] : MM_LV2_NONE);
}
static const mm_library *g_ctx_lib;
static int g_open_pc;
void mm_modal_set_context(const mm_library *lib, const char *data_dir) { g_ctx_lib = lib; g_ctx_data = data_dir; }
void mm_modal_open_start(int my_computer) { g_open_pc = my_computer; }
int mm_modal_open_result(mm_modal *m, mm_open_item **items, int *clear, const char **msg)
{
    *items = NULL; *clear = 0; *msg = NULL;
    return m->open ? mm_open_result(m->open, items, clear, msg) : 0;
}
static void open244(mm_modal *m)
{
    set_roots(m);
    for (int r = 0; r < m->nroots; r++) mm_dlg_tree_add(m->dlg, 0, 1506, -1, m->roots[r][0], 1);
    const char *home = getenv("HOME");
    if (home) reveal(m, 1506, home);
    int sel = mm_dlg_tree_selected(m->dlg, 0, 1506);
    if (sel >= 0) { node_path(m, 1506, sel, m->dir, sizeof m->dir); mm_dlg_set_text(m->dlg, 0, 1507, m->dir); }
}
static int cmd244(mm_modal *m, int id)
{
    int node;
    if (id == 1506) {
        if (mm_dlg_tree_event(m->dlg, &node)) {
            if (mm_dlg_tree_expanded(m->dlg, 0, 1506, node)) mm_dlg_tree_collapse(m->dlg, 0, 1506, node);
            else expand_node(m, 1506, node);
            mm_dlg_tree_select(m->dlg, 0, 1506, node);
        }
        int sel = mm_dlg_tree_selected(m->dlg, 0, 1506);
        if (sel >= 0) { node_path(m, 1506, sel, m->dir, sizeof m->dir); mm_dlg_set_text(m->dlg, 0, 1507, m->dir); }
    }
    if (id == 1508) {
        const char *t = mm_dlg_text(m->dlg, 0, 1507);
        if (t && *t) reveal(m, 1506, t);
        mm_dlg_set_focus(m->dlg, 0, 1506);
    }
    return 1;
}
const char *mm_modal_dir(mm_modal *m) { return m->dir; }
static void text_size_apply(mm_modal *m)
{
    int s = mm_dlg_combo_sel(m->dlg, 0, 1297);
    char v[16];
    snprintf(v, sizeof v, "%d", s > 0 ? s + 5 : 0);
    mm_settings_set_str("MainApp", "FontSize", v);
    mm_settings_save();
}
mm_modal *mm_modal_open(int id)
{
    if (id != 127 && id != 125 && id != 169 && id != 123 && id != 150 && id != 106 && id != 128 && id != 181 && id != 166 && id != 175 && id != 171 && id != 176
        && id != 205 && id != 172 && id != 138 && id != 226 && id != 229 && id != 298 && id != 122 && id != 146 && id != 306 && id != 129 && id != 9140 && id != 244 && id != 137 && id != 297
        && id != 182 && id != 161 && id != 238 && id != 239 && id != 9400 && id != MM_MODAL_MMDB_PROGRESS) return NULL;
    static int moved, nologo;
    if ((id == 238 || id == 239) && !nologo) {
        nologo = 1;
        mm_dlg_tpl_set(238, -1, "#245", 0, 0, 0, 0, "");
        mm_dlg_tpl_set(239, -1, "#245", 0, 0, 0, 0, "");
    }
    if (id == 182 && !moved) {
        moved = 1;
        mm_dlg_tpl_move(182, 1, 195, 115, 50, 14);
        mm_dlg_tpl_move(182, 2, 250, 115, 50, 14);
        mm_dlg_tpl_size(182, 309, 131);
        mm_dlg_tpl_add(182, "ctl \"Button\" 9181 196 73 32 10 50010003 \"&Ogg\"");
        mm_dlg_tpl_add(182, "ctl \"Button\" 9182 230 73 34 10 50010003 \"&FLAC\"");
        mm_dlg_tpl_add(182, "ctl \"Button\" 9183 266 73 34 10 50010003 \"O&pus\"");
    }
    mm_dlg *d = mm_dlg_new(id);
    if (!d) return NULL;
    mm_modal *m = calloc(1, sizeof *m);
    m->id = id; m->dlg = d;
    switch (id) {
    case 127: open127(m); break;
    case 125: open125(m); cmd125(m, 0); break;
    case 169: open169(m); break;
    case 123: open123(m); break;
    case 150: open150(m); break;
    case 106: open106(m); break;
    case 128: open128(m); break;
    case 137: open137(m); break;
    case 122: open122(m); break;
    case 306: open306(m); break;
    case 129: open129(m); break;
    case 244: open244(m); break;
    case 297: open297(m); break;
    case 182: open182(m); break;
    case 238: mm_dlg_set_visible(d, 0, 1585, 0); mm_dlg_set_check(d, 0, 1586, 1); break;
    case 239: mm_dlg_set_visible(d, 0, 2, 0); mm_dlg_set_text(d, 0, 1472, "MusicMatch Update in progress..."); break;
    case 9400: mm_dlg_enable(d, 0, 2, 0); break;
    case 161: {
        static const char *const sz[] = { "Skin Default", "6 point (Small)", "7 point", "8 point", "9 point (Medium)", "10 point", "11 point", "12 point (Large)" };
        for (int i = 0; i < 8; i++) mm_dlg_combo_add(d, 0, 1297, sz[i]);
        int n = mm_text_size();
        mm_dlg_combo_set_sel(d, 0, 1297, n ? (n - 5) % 8 : 0);
        break;
    }
    case MM_MODAL_MMDB_PROGRESS: open_mmdb129(m); break;
    case 181: m->open = mm_open_new(d, g_ctx_lib, g_ctx_data, g_open_pc); break;
    case 176: mm_dlg_set_check(d, 0, 1345, 1); mm_dlg_set_focus(d, 0, 1342); break;
    }
    return m;
}
int mm_modal_id(const mm_modal *m) { return m->id; }
const char *mm_modal_open_notice(mm_modal *m) { return m && m->open ? mm_open_notice(m->open) : NULL; }
mm_dlg *mm_modal_dialog(mm_modal *m) { return m->dlg; }
int mm_modal_command(mm_modal *m, int id)
{
    switch (m->id) {
    case 127: return cmd127(m, id);
    case 125: return cmd125(m, id);
    case 169: enable169(m); return 1;
    case 150: return cmd150(m, id);
    case 106: return cmd106(m, id);
    case 128: return cmd128(m, id);
    case 137: return cmd137(m, id);
    case 122: return cmd122(m, id);
    case 306: if (id == 1592) tip_next(m); return 1;
    case 129: return cmd129(m, id);
    case 244: return cmd244(m, id);
    case 297: return cmd297(m, id);
    case 182: return cmd182(m, id);
    case 161: if (id == 1298) { text_size_apply(m); return 3; } return 1;
    case 181: return m->open ? mm_open_command(m->open, id) : 0;
    default: return 0;
    }
}
void mm_modal_ok(mm_modal *m)
{
    if (m->id == 106) { ok106(m); return; }
    if (m->id == 182) { ok182(m); return; }
    if (m->id == 238 || m->id == 239 || m->id == 9400) return;
    if (m->id == 161) { text_size_apply(m); return; }
    if (m->id == 146) { ok146(m); return; }
    if (m->id == 122) return;
    if (m->id == 306) return;
    if (m->id == 129) return;
    if (m->id == MM_MODAL_MMDB_PROGRESS) return;
    if (m->id == 297) { ok297(m); return; }
    if (m->id == 244) { snprintf(m->dir, sizeof m->dir, "%s", mm_dlg_text(m->dlg, 0, 1507) ? mm_dlg_text(m->dlg, 0, 1507) : ""); return; }
    if (m->id == 128 || m->id == 181 || m->id == 137) return;
    if (m->id == 123 || m->id == 166 || m->id == 175 || m->id == 171 || m->id == 176 || m->id == 205 || m->id == 172
        || m->id == 138 || m->id == 226 || m->id == 229 || m->id == 298) return;
    mm_opt_save_page(m->dlg, 0, m->id);
    if (m->id == 125) ok125(m);
    if (m->id == 127) mm_settings_set_str("Settings", "127.order", m->order);
    mm_settings_save();
}
void mm_modal_free(mm_modal *m)
{
    if (!m) return;
    if (m->id == 306) close306(m);
    for (int i = 0; i < m->npaths; i++) free(m->paths[i]);
    free(m->paths);
    free(m->xcopy); free(m->xwav);
    free(m->dsp_rows);
    mm_conv_free(m->conv);
    mm_open_free(m->open);
    mm_dlg_free(m->dlg);
    free(m);
}
