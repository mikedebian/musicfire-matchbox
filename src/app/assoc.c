#include "assoc.h"
#include "trayctl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <sys/stat.h>
#define APP_ID "mfmb"
#define APP_NAME "MusicFire Matchbox"
#define DESKTOP APP_ID ".desktop"
static const char *mimes[MM_AS_COUNT][7] = {
    { "audio/mpeg", "audio/x-mp3", "audio/mp3", NULL },
    { "audio/x-mpegurl", "audio/mpegurl", NULL },
    { "audio/x-ms-wma", "video/x-ms-asf", "audio/x-ms-asx", "video/x-ms-asx", NULL },
    { "x-content/audio-cdda", NULL },
    { "audio/x-scpls", NULL },
    { "audio/flac", "audio/x-flac", NULL },
    { "audio/x-vorbis+ogg", "audio/vorbis", "audio/x-vorbis", "audio/ogg", NULL },
    { "audio/x-opus+ogg", "audio/opus", NULL },
    { "video/mp4", "video/x-matroska", "video/matroska", "video/webm", "video/x-ms-wmv", "video/x-msvideo", NULL },
};
static const char *reg_keys[MM_AS_COUNT] = { "RegisterMP3", "RegisterM3U", "RegisterWMA", "RegisterCDPlayer", "RegisterPLS",
                                             "RegisterFLAC", "RegisterOGG", "RegisterOpus", "RegisterVideo" };
static void cfg(char *out, size_t n, const char *file)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%.900s/%s", x, file);
    else snprintf(out, n, "%.900s/.config/%s", h ? h : ".", file);
}
static void data_home(char *out, size_t n)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%.900s", x);
    else snprintf(out, n, "%.900s/.local/share", h ? h : ".");
}
static char *slurp(const char *p)
{
    FILE *f = fopen(p, "r");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    if (l < 0) { fclose(f); return NULL; }
    char *b = calloc((size_t)l + 2, 1);
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { }
    fclose(f);
    return b;
}
static const char *ini_val(const char *txt, const char *sec, const char *key)
{
    static char v[1024];
    int in = 0;
    size_t kl = strlen(key), sl = strlen(sec);
    for (const char *s = txt; s && *s;) {
        const char *e = strchr(s, '\n');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l && s[l - 1] == '\r') l--;
        if (s[0] == '[') in = l == sl + 2 && !strncmp(s + 1, sec, sl);
        else if (in && l > kl && !strncmp(s, key, kl) && s[kl] == '=') {
            snprintf(v, sizeof v, "%.*s", (int)(l - kl - 1), s + kl + 1);
            return v;
        }
        s = e ? e + 1 : NULL;
    }
    return NULL;
}
static int ini_put(const char *path, const char *sec, const char *key, const char *val)
{
    char *txt = slurp(path);
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *o = fopen(tmp, "w");
    if (!o) { free(txt); return -1; }
    int in = 0, done = !val, blanks = 0;
    size_t kl = strlen(key), sl = strlen(sec);
    for (const char *s = txt; s && *s;) {
        const char *e = strchr(s, '\n');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l == 0) { blanks++; s = e ? e + 1 : NULL; continue; }
        if (s[0] == '[') {
            if (in && !done) { fprintf(o, "%s=%s\n", key, val); done = 1; }
            in = l >= sl + 2 && !strncmp(s + 1, sec, sl) && s[sl + 1] == ']';
        }
        for (; blanks; blanks--) fputc('\n', o);
        if (in && l > kl && !strncmp(s, key, kl) && s[kl] == '=') {
            if (!done) { fprintf(o, "%s=%s\n", key, val); done = 1; }
        } else fprintf(o, "%.*s\n", (int)l, s);
        s = e ? e + 1 : NULL;
    }
    if (!done) {
        if (in) fprintf(o, "%s=%s\n", key, val);
        else fprintf(o, "%s[%s]\n%s=%s\n", txt && *txt ? "\n" : "", sec, key, val);
    }
    int bad = ferror(o);
    if (fclose(o) || bad) { unlink(tmp); free(txt); return -1; }
    free(txt);
    return rename(tmp, path);
}
static int desktops(char out[][64], int max)
{
    const char *d = getenv("XDG_CURRENT_DESKTOP");
    int n = 0;
    while (d && *d && n < max) {
        const char *e = strchr(d, ':');
        size_t l = e ? (size_t)(e - d) : strlen(d);
        if (l && l < 64) {
            int ok = 1;
            for (size_t i = 0; i < l; i++) {
                out[n][i] = (char)tolower((unsigned char)d[i]);
                if (out[n][i] == '/') ok = 0;
            }
            out[n][l] = 0;
            if (ok) n++;
        }
        d = e ? e + 1 : NULL;
    }
    return n;
}
static int lookup_files(char out[][1100], int max)
{
    char ds[8][64];
    int nd = desktops(ds, 8), n = 0;
    static char dirs[34][1000];
    int ndir = 0;
    char buf[2048];
    cfg(dirs[ndir], sizeof dirs[0], "");
    size_t l0 = strlen(dirs[ndir]);
    if (l0 && dirs[ndir][l0 - 1] == '/') dirs[ndir][l0 - 1] = 0;
    ndir++;
    const char *cd = getenv("XDG_CONFIG_DIRS");
    snprintf(buf, sizeof buf, "%s", cd && *cd ? cd : "/etc/xdg");
    for (char *s = strtok(buf, ":"); s && ndir < 16; s = strtok(NULL, ":")) if (*s == '/') snprintf(dirs[ndir++], sizeof dirs[0], "%.900s", s);
    char dh[1000];
    data_home(dh, sizeof dh);
    snprintf(dirs[ndir++], sizeof dirs[0], "%.900s/applications", dh);
    const char *dd = getenv("XDG_DATA_DIRS");
    snprintf(buf, sizeof buf, "%s", dd && *dd ? dd : "/usr/local/share:/usr/share");
    for (char *s = strtok(buf, ":"); s && ndir < 34; s = strtok(NULL, ":")) if (*s == '/') snprintf(dirs[ndir++], sizeof dirs[0], "%.900s/applications", s);
    for (int i = 0; i < ndir; i++) {
        for (int k = 0; k < nd && n < max; k++) snprintf(out[n++], 1100, "%.900s/%.64s-mimeapps.list", dirs[i], ds[k]);
        if (n < max) snprintf(out[n++], 1100, "%.900s/mimeapps.list", dirs[i]);
    }
    return n;
}
static int installed(const char *id)
{
    char dh[1000], p[1400], sub[256];
    data_home(dh, sizeof dh);
    const char *dd = getenv("XDG_DATA_DIRS");
    char buf[2048];
    snprintf(buf, sizeof buf, "%.900s:%.1000s", dh, dd && *dd ? dd : "/usr/local/share:/usr/share");
    for (char *s = strtok(buf, ":"); s; s = strtok(NULL, ":")) {
        snprintf(p, sizeof p, "%.1000s/applications/%.200s", s, id);
        if (access(p, R_OK) == 0) return 1;
        snprintf(sub, sizeof sub, "%s", id);
        for (char *c = sub; *c; c++) if (*c == '-') {
            *c = '/';
            snprintf(p, sizeof p, "%.1000s/applications/%.200s", s, sub);
            if (access(p, R_OK) == 0) return 1;
        }
    }
    return 0;
}
static void default_for(const char *mime, char *out, size_t n)
{
    static char files[48][1100];
    int nf = lookup_files(files, 48);
    out[0] = 0;
    for (int i = 0; i < nf; i++) {
        char *txt = slurp(files[i]);
        if (!txt) continue;
        const char *v = ini_val(txt, "Default Applications", mime);
        char list[1024];
        snprintf(list, sizeof list, "%s", v ? v : "");
        free(txt);
        if (!v) continue;
        for (char *s = strtok(list, ";"); s; s = strtok(NULL, ";")) {
            while (*s == ' ') s++;
            if (*s && installed(s)) { snprintf(out, n, "%s", s); return; }
        }
    }
}
int mm_assoc_get(int t)
{
    if (t < 0 || t >= MM_AS_COUNT) return 0;
    for (int i = 0; mimes[t][i]; i++) {
        char d[256];
        default_for(mimes[t][i], d, sizeof d);
        if (strcmp(d, DESKTOP)) return 0;
    }
    return 1;
}
#define MIME_LIST "audio/mpeg;audio/x-mp3;audio/mp3;audio/x-mpegurl;audio/mpegurl;audio/x-ms-wma;video/x-ms-asf;" \
                  "audio/x-ms-asx;video/x-ms-asx;audio/x-scpls;x-content/audio-cdda;audio/flac;audio/x-flac;" \
                  "audio/x-vorbis+ogg;audio/vorbis;audio/x-vorbis;audio/ogg;audio/x-opus+ogg;audio/opus;audio/x-wav;" \
                  "video/mp4;video/x-matroska;video/matroska;video/webm;video/x-ms-wmv;video/x-msvideo;"
static void ensure_desktop(void)
{
    const char *sys[] = { "/usr/share/applications/" DESKTOP, "/usr/local/share/applications/" DESKTOP };
    for (int i = 0; i < 2; i++) if (access(sys[i], R_OK) == 0) return;
    char d[1000], p[1100];
    data_home(d, sizeof d);
    strncat(d, "/applications", sizeof d - strlen(d) - 1);
    for (char *s = d + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(d, 0755); *s = '/'; }
    mkdir(d, 0755);
    snprintf(p, sizeof p, "%s/" DESKTOP, d);
    char app[1024], want[4096];
    mm_app_dir(app, sizeof app);
    snprintf(want, sizeof want, "[Desktop Entry]\nType=Application\nName=" APP_NAME "\nComment=Play and record music\n"
             "Exec=\"%s/" APP_ID "\" %%F\nIcon=" APP_ID "\nTerminal=false\nCategories=AudioVideo;Audio;Player;Recorder;\n"
             "MimeType=" MIME_LIST "\n", app);
    char *have = slurp(p);
    int same = have && !strcmp(have, want);
    free(have);
    if (same) return;
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fputs(want, f);
    if (fclose(f) == 0) rename(tmp, p); else unlink(tmp);
}
static void list_with(const char *in, const char *id, int add, char *out, size_t n)
{
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", in ? in : "");
    out[0] = 0;
    if (add) snprintf(out, n, "%s;", id);
    for (char *s = strtok(buf, ";"); s; s = strtok(NULL, ";")) {
        if (!*s || !strcmp(s, id)) continue;
        size_t l = strlen(out);
        snprintf(out + l, n - l, "%s;", s);
    }
}
static int user_files(char out[][1100], int max)
{
    char ds[8][64];
    int nd = desktops(ds, 8), n = 0;
    for (int k = 0; k < nd && n < max - 1; k++) {
        char f[96];
        snprintf(f, sizeof f, "%.64s-mimeapps.list", ds[k]);
        cfg(out[n++], 1100, f);
    }
    cfg(out[n++], 1100, "mimeapps.list");
    return n;
}
int mm_assoc_set(int t, int on)
{
    if (t < 0 || t >= MM_AS_COUNT) return -1;
    char d[1000];
    cfg(d, sizeof d, "");
    mkdir(d, 0755);
    if (on) ensure_desktop();
    char tp[1100];
    cfg(d, sizeof d, APP_ID);
    mkdir(d, 0755);
    cfg(tp, sizeof tp, APP_ID "/tray.ini");
    char uf[9][1100];
    int nu = user_files(uf, 9), r = 0;
    for (int i = 0; mimes[t][i]; i++) {
        const char *m = mimes[t][i];
        for (int f = 0; f < nu; f++) {
            int is_main = f == nu - 1;
            char *txt = slurp(uf[f]);
            if (!txt && !is_main) continue;
            const char *v = txt ? ini_val(txt, "Default Applications", m) : NULL;
            char old[1024], rem[1024], add[1024];
            snprintf(old, sizeof old, "%s", v ? v : "");
            v = txt ? ini_val(txt, "Removed Associations", m) : NULL;
            snprintf(rem, sizeof rem, "%s", v ? v : "");
            v = txt ? ini_val(txt, "Added Associations", m) : NULL;
            snprintf(add, sizeof add, "%s", v ? v : "");
            int named = txt && ini_val(txt, "Default Applications", m);
            free(txt);
            if (!named && !is_main) continue;
            char first[256];
            snprintf(first, sizeof first, "%.255s", old);
            char *sc = strchr(first, ';');
            if (sc) *sc = 0;
            int ours = !strcmp(first, DESKTOP);
            char key[400];
            if (is_main) snprintf(key, sizeof key, "%s", m);
            else snprintf(key, sizeof key, "%.120s:%.200s", strrchr(uf[f], '/') + 1, m);
            if (on) {
                char nl[1100];
                if (!ours) {
                    if (old[0]) ini_put(tp, "PreviousHandlers", key, old);
                    r |= ini_put(uf[f], "Default Applications", m, DESKTOP);
                }
                list_with(add, DESKTOP, 1, nl, sizeof nl);
                if (strcmp(nl, add)) r |= ini_put(uf[f], "Added Associations", m, nl);
                if (rem[0]) {
                    list_with(rem, DESKTOP, 0, nl, sizeof nl);
                    if (strcmp(nl, rem)) r |= ini_put(uf[f], "Removed Associations", m, nl[0] ? nl : NULL);
                }
            } else {
                char nl[1100];
                if (add[0]) {
                    list_with(add, DESKTOP, 0, nl, sizeof nl);
                    if (strcmp(nl, add)) r |= ini_put(uf[f], "Added Associations", m, nl[0] ? nl : NULL);
                }
            }
            if (!on && ours) {
                char *tt = slurp(tp);
                const char *prev = tt ? ini_val(tt, "PreviousHandlers", key) : NULL;
                char pv[1024];
                snprintf(pv, sizeof pv, "%s", prev ? prev : "");
                free(tt);
                r |= ini_put(uf[f], "Default Applications", m, pv[0] ? pv : NULL);
                if (pv[0]) ini_put(tp, "PreviousHandlers", key, NULL);
            }
        }
    }
    return r;
}
static void tray_ini(char *p, size_t n) { cfg(p, n, APP_ID "/tray.ini"); }
int mm_assoc_wanted(int t)
{
    char p[1100];
    tray_ini(p, sizeof p);
    char *txt = slurp(p);
    const char *v = txt ? ini_val(txt, "MainApp", reg_keys[t]) : NULL;
    int on = v ? atoi(v) : 0;
    free(txt);
    return on;
}
void mm_assoc_set_wanted(int t, int on)
{
    char p[1100], d[1000];
    cfg(d, sizeof d, APP_ID);
    mkdir(d, 0755);
    tray_ini(p, sizeof p);
    ini_put(p, "MainApp", reg_keys[t], on ? "1" : "0");
}
