#include "trayctl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
static char g_backend_arg[32];
void mm_trayctl_backend(const char *name)
{
    if (name) snprintf(g_backend_arg, sizeof g_backend_arg, "--backend=%s", name);
    else g_backend_arg[0] = 0;
}
static void cfg_dir(char *out, size_t n, const char *sub)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%.900s/%s", x, sub);
    else snprintf(out, n, "%.900s/.config/%s", h ? h : ".", sub);
}
static void mkdirs(char *p)
{
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}
void mm_app_dir(char *out, size_t n)
{
    char exe[1024];
    ssize_t l = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (l <= 0) { snprintf(out, n, "."); return; }
    exe[l] = 0;
    char *sl = strrchr(exe, '/');
    if (sl) *sl = 0;
    snprintf(out, n, "%s", exe);
}
static void ini_path(char *out, size_t n)
{
    char d[1000];
    cfg_dir(d, sizeof d, "mfmb");
    snprintf(out, n, "%s/tray.ini", d);
}
static int g_configured;
int mm_tray_configured(void) { mm_tray_enabled(); return g_configured; }
int mm_tray_enabled(void)
{
    char p[1100], line[1200], sec[64] = "";
    ini_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    int v = 1;
    g_configured = 0;
    if (!f) return v;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') { char *e = strchr(line, ']'); if (e) { *e = 0; snprintf(sec, sizeof sec, "%.63s", line + 1); } continue; }
        if (!strcmp(sec, "TrayApp") && !strncmp(line, "EnableMMTray=", 13)) { v = atoi(line + 13); g_configured = 1; }
    }
    fclose(f);
    return v;
}
static void autostart(int on)
{
    char d[1000], p[1100];
    cfg_dir(d, sizeof d, "autostart");
    snprintf(p, sizeof p, "%s/mfmb_tray.desktop", d);
    if (!on) { unlink(p); return; }
    mkdirs(d);
    char app[1024];
    mm_app_dir(app, sizeof app);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "[Desktop Entry]\nType=Application\nName=MusicFire Matchbox QuickPlay\n"
               "Comment=MusicFire Matchbox in the system tray\nExec=\"%s/mfmb_tray\"\nIcon=mfmb\n"
               "NoDisplay=true\nX-GNOME-Autostart-enabled=true\n", app);
    fclose(f);
}
void mm_tray_set_enabled(int on)
{
    char p[1100];
    ini_path(p, sizeof p);
    char *buf = NULL; size_t n = 0;
    FILE *f = fopen(p, "r");
    if (f) {
        fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
        buf = calloc((size_t)l + 1, 1);
        n = fread(buf, 1, (size_t)l, f);
        fclose(f);
    }
    char dir[1000];
    cfg_dir(dir, sizeof dir, "mfmb");
    mkdirs(dir);
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *o = fopen(tmp, "w");
    if (!o) { free(buf); return; }
    int in = 0, done = 0;
    char *s = buf;
    while (s && *s) {
        char *e = strchr(s, '\n');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (s[0] == '[') {
            if (in && !done) { fprintf(o, "EnableMMTray=%d\n", on); done = 1; }
            in = !strncmp(s, "[TrayApp]", 9);
        }
        if (!(in && !strncmp(s, "EnableMMTray=", 13))) fprintf(o, "%.*s\n", (int)l, s);
        else if (!done) { fprintf(o, "EnableMMTray=%d\n", on); done = 1; }
        s = e ? e + 1 : NULL;
    }
    (void)n;
    if (!done) fprintf(o, in ? "EnableMMTray=%d\n" : "[TrayApp]\nEnableMMTray=%d\n", on);
    fclose(o);
    rename(tmp, p);
    free(buf);
    autostart(on);
}
static void pid_path(char *out, size_t n)
{
    const char *r = getenv("XDG_RUNTIME_DIR");
    snprintf(out, n, "%.200s/mfmb_tray-%u.pid", r && *r ? r : "/tmp", (unsigned)getuid());
}
static int g_pidfd = -1;
int mm_tray_running(void)
{
    char p[300], b[32] = "";
    pid_path(p, sizeof p);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    int held = flock(fd, LOCK_SH | LOCK_NB) != 0;
    ssize_t r = read(fd, b, sizeof b - 1);
    close(fd);
    if (!held || r <= 0) return 0;
    b[r] = 0;
    return atoi(b);
}
void mm_tray_start(void)
{
    if (mm_tray_running()) return;
    char app[1024], exe[1100];
    mm_app_dir(app, sizeof app);
    snprintf(exe, sizeof exe, "%s/mfmb_tray", app);
    pid_t p = fork();
    if (p == 0) {
        setsid();
        if (fork() == 0) {
            execl(exe, "mfmb_tray", g_backend_arg[0] ? g_backend_arg : (char *)NULL, (char *)NULL);
            execlp("mfmb_tray", "mfmb_tray", g_backend_arg[0] ? g_backend_arg : (char *)NULL, (char *)NULL);
            fprintf(stderr, "mfmb: could not start the tray (%s, or mfmb_tray on PATH): %s\n", exe, strerror(errno));
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
void mm_tray_stop(void)
{
    int pid = mm_tray_running();
    if (pid > 0) kill(pid, SIGTERM);
}
static void closed_path(char *out, size_t n)
{
    const char *r = getenv("XDG_RUNTIME_DIR");
    snprintf(out, n, "%.200s/mfmb_tray-%u.closed", r && *r ? r : "/tmp", (unsigned)getuid());
}
void mm_tray_mark_closed(int closed)
{
    char p[300];
    closed_path(p, sizeof p);
    if (!closed) { unlink(p); return; }
    int fd = open(p, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (fd >= 0) close(fd);
}
int mm_tray_closed_this_session(void)
{
    char p[300];
    closed_path(p, sizeof p);
    return access(p, F_OK) == 0;
}
void mm_tray_ensure(void)
{
    if (!mm_tray_enabled()) { fprintf(stderr, "mfmb: QuickPlay is off (Options, General: QuickPlay); the tray is not started\n"); return; }
    int pid = mm_tray_running();
    if (pid) { fprintf(stderr, "mfmb: QuickPlay already runs (pid %d)\n", pid); return; }
    mm_tray_start();
}
int mm_tray_claim(void)
{
    char p[300];
    pid_path(p, sizeof p);
    g_pidfd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (g_pidfd < 0) return 1;
    if (flock(g_pidfd, LOCK_EX | LOCK_NB)) { close(g_pidfd); g_pidfd = -1; return 0; }
    if (ftruncate(g_pidfd, 0) == 0) dprintf(g_pidfd, "%d\n", (int)getpid());
    return 1;
}
void mm_tray_release(void)
{
    if (g_pidfd < 0) return;
    char p[300];
    pid_path(p, sizeof p);
    unlink(p);
    close(g_pidfd);
    g_pidfd = -1;
}
static void skin_icon_path(char *out, size_t n)
{
    char p[1100];
    ini_path(p, sizeof p);
    char *sl = strrchr(p, '/');
    if (sl) *sl = 0;
    snprintf(out, n, "%s/tray-skin-icon.argb", p);
}
int mm_tray_icon_valid(const unsigned char *d, long len)
{
    if (!d || len < 8 || len > 4L << 20) return 0;
    int k = 0;
    for (long off = 0; off < len; k++) {
        if (off + 8 > len) return 0;
        const unsigned char *p = d + off;
        long w = (long)((unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3]);
        long h = (long)((unsigned long)p[4] << 24 | (unsigned long)p[5] << 16 | (unsigned long)p[6] << 8 | p[7]);
        if (w < 1 || h < 1 || w > 256 || h > 256 || k >= 8) return 0;
        off += 8 + w * h * 4;
        if (off > len) return 0;
    }
    return k > 0;
}
static unsigned char *read_all(const char *p, long *len)
{
    *len = 0;
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    unsigned char *b = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (n > 0 && n <= 4L << 20 && fseek(f, 0, SEEK_SET) == 0 && (b = malloc((size_t)n))) {
            if (fread(b, 1, (size_t)n, f) == (size_t)n) *len = n;
            else { free(b); b = NULL; }
        }
    }
    fclose(f);
    return b;
}
unsigned char *mm_tray_skin_icon(long *len)
{
    char p[1200];
    skin_icon_path(p, sizeof p);
    unsigned char *b = read_all(p, len);
    if (b && !mm_tray_icon_valid(b, *len)) { free(b); b = NULL; *len = 0; }
    return b;
}
void mm_tray_set_skin_icon(const unsigned char *d, long len)
{
    if (d && !mm_tray_icon_valid(d, len)) d = NULL;
    char p[1200];
    skin_icon_path(p, sizeof p);
    long old_len;
    unsigned char *old = read_all(p, &old_len);
    int same = d ? old && old_len == len && !memcmp(old, d, (size_t)len) : !old;
    free(old);
    if (same) return;
    if (d) {
        char dir[1200], tmp[1300];
        snprintf(dir, sizeof dir, "%s", p);
        char *sl = strrchr(dir, '/');
        if (sl) { *sl = 0; mkdirs(dir); }
        snprintf(tmp, sizeof tmp, "%s.tmp", p);
        int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return;
        int ok = write(fd, d, (size_t)len) == (ssize_t)len;
        ok = close(fd) == 0 && ok;
        if (!ok || rename(tmp, p)) { unlink(tmp); return; }
    } else unlink(p);
    int pid = mm_tray_running();
    if (pid > 0) kill(pid, SIGUSR1);
}
