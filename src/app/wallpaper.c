#include "wallpaper.h"
#include "../gfx/image.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
int mm_wp_split_args(const char *s, char **argv, int max, char *buf, size_t n)
{
    int c = 0;
    size_t o = 0;
    if (!s) return 0;
    while (*s) {
        while (*s == ' ' || *s == '\t' || *s == '\n') s++;
        if (!*s) break;
        if (c >= max || o >= n) return c;
        argv[c++] = buf + o;
        while (*s && *s != ' ' && *s != '\t' && *s != '\n') {
            if (*s == '\'') {
                for (s++; *s && *s != '\''; s++) if (o + 1 < n) buf[o++] = *s;
                if (!*s) return -1;
                s++;
            } else if (*s == '"') {
                for (s++; *s && *s != '"'; s++) {
                    if (*s == '\\' && (s[1] == '"' || s[1] == '\\')) s++;
                    if (o + 1 < n) buf[o++] = *s;
                }
                if (!*s) return -1;
                s++;
            } else {
                if (*s == '\\' && s[1]) s++;
                if (o + 1 < n) buf[o++] = *s;
                s++;
            }
        }
        if (o < n) buf[o++] = 0; else buf[n - 1] = 0;
    }
    return c;
}
static void quote_one(const char *a, char *out, size_t n)
{
    size_t o = strlen(out);
    int plain = *a != 0;
    for (const char *p = a; *p; p++)
        if (!(('a' <= *p && *p <= 'z') || ('A' <= *p && *p <= 'Z') || ('0' <= *p && *p <= '9') || strchr("-_./=:,+@%", *p))) { plain = 0; break; }
    if (o && o + 1 < n) out[o++] = ' ';
    if (plain) { for (; *a && o + 1 < n; a++) out[o++] = *a; }
    else {
        if (o + 1 < n) out[o++] = '\'';
        for (; *a && o + 4 < n; a++) {
            if (*a == '\'') { memcpy(out + o, "'\\''", 4); o += 4; }
            else out[o++] = *a;
        }
        if (o + 1 < n) out[o++] = '\'';
    }
    out[o < n ? o : n - 1] = 0;
}
void mm_wp_command_text(const char *exe, const char *args, const char *image, char *out, size_t n)
{
    if (!n) return;
    out[0] = 0;
    quote_one(exe ? exe : "", out, n);
    char *av[64], buf[4096];
    int c = mm_wp_split_args(args, av, 64, buf, sizeof buf);
    for (int i = 0; i < c; i++) quote_one(av[i], out, n);
    if (image) quote_one(image, out, n);
}
static int cache_dir(char *out, size_t n)
{
    const char *x = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    if (x && *x == '/') snprintf(out, n, "%.900s/" MM_WP_DIR, x);
    else snprintf(out, n, "%.900s/.cache/" MM_WP_DIR, h && *h ? h : "/tmp");
    mkdir(out, 0700);
    size_t l = strlen(out);
    snprintf(out + l, n - l, "/wallpaper");
    if (mkdir(out, 0700) && errno != EEXIST) return -1;
    return 0;
}
int mm_wp_write_art(const mm_canvas *art, char *path, size_t n)
{
    static int turn;
    char dir[1024];
    if (!art || !art->px || art->w <= 0 || art->h <= 0 || cache_dir(dir, sizeof dir)) return -1;
    size_t len;
    unsigned char *png = mm_image_png(art, &len);
    if (!png) return -1;
    turn ^= 1;
    char tmp[1100];
    snprintf(path, n, "%s/album-art-%c.png", dir, turn ? 'a' : 'b');
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(png, 1, len, f) == len;
    if (f && fclose(f)) ok = 0;
    free(png);
    if (!ok || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}
static struct { pid_t pid; int pidfd, test; char errfile[1100]; } g_cur = { 0, -1, 0, "" };
static pid_t g_ending[8];
static void collect_ending(void)
{
    for (int i = 0; i < 8; i++)
        if (g_ending[i] > 0 && waitpid(g_ending[i], NULL, WNOHANG) != 0) g_ending[i] = 0;
}
static void end_pid(pid_t p)
{
    if (p <= 0) return;
    if (waitpid(p, NULL, WNOHANG) != 0) return;
    kill(p, SIGTERM);
    for (int i = 0; i < 8; i++) if (g_ending[i] <= 0) { g_ending[i] = p; return; }
}
int mm_wp_run(const char *exe, const char *args, const char *image, int test, char *err, size_t n)
{
    collect_ending();
    if (!exe || !*exe) { snprintf(err, n, "No wallpaper application is set."); return -1; }
    if (strchr(exe, '/') && access(exe, X_OK)) { snprintf(err, n, "%s: %s", exe, strerror(errno)); return -1; }
    char *av[66], buf[4096];
    int c = mm_wp_split_args(args, av + 1, 63, buf, sizeof buf);
    if (c < 0) { snprintf(err, n, "The arguments have a quote that is not closed."); return -1; }
    av[0] = (char *)exe;
    av[1 + c] = (char *)image;
    av[2 + c] = NULL;
    char dir[1024];
    if (cache_dir(dir, sizeof dir)) snprintf(dir, sizeof dir, "/tmp");
    char errfile[1100];
    snprintf(errfile, sizeof errfile, "%s/program-output.txt", dir);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, errfile, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setpgroup(&at, 0);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
    pid_t p = 0;
    int r = strchr(exe, '/') ? posix_spawn(&p, exe, &fa, &at, av, environ) : posix_spawnp(&p, exe, &fa, &at, av, environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (r) { snprintf(err, n, "%s could not be started: %s", exe, strerror(r)); return -1; }
    if (g_cur.pid > 0) end_pid(g_cur.pid);
    if (g_cur.pidfd >= 0) close(g_cur.pidfd);
    g_cur.pid = p;
    g_cur.test = test;
    snprintf(g_cur.errfile, sizeof g_cur.errfile, "%s", errfile);
#ifdef SYS_pidfd_open
    g_cur.pidfd = (int)syscall(SYS_pidfd_open, p, 0);
#else
    g_cur.pidfd = -1;
#endif
    return g_cur.pidfd >= 0 ? g_cur.pidfd : -2;
}
int mm_wp_reap(char *msg, size_t n, int *fd_closed)
{
    *fd_closed = 0;
    if (n) msg[0] = 0;
    collect_ending();
    if (g_cur.pid <= 0) return 0;
    int st = 0;
    if (waitpid(g_cur.pid, &st, WNOHANG) != g_cur.pid) return 0;
    if (g_cur.pidfd >= 0) { close(g_cur.pidfd); g_cur.pidfd = -1; *fd_closed = 1; }
    g_cur.pid = 0;
    int bad = !WIFEXITED(st) || WEXITSTATUS(st) != 0;
    char out[600] = "";
    if (bad) {
        FILE *f = fopen(g_cur.errfile, "r");
        if (f) { size_t k = fread(out, 1, sizeof out - 1, f); out[k] = 0; fclose(f); }
        size_t l = strlen(out);
        while (l && (out[l - 1] == '\n' || out[l - 1] == ' ')) out[--l] = 0;
    }
    if (bad && !g_cur.test) fprintf(stderr, "wallpaper: the program failed (%s %d)%s%s\n", WIFEXITED(st) ? "status" : "signal",
                                    WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st), out[0] ? ": " : "", out);
    if (!g_cur.test) return 0;
    if (bad) {
        if (WIFEXITED(st)) snprintf(msg, n, "The wallpaper application ended with status %d.%s%s", WEXITSTATUS(st), out[0] ? "\n\n" : "", out);
        else snprintf(msg, n, "The wallpaper application was stopped by signal %d.%s%s", WTERMSIG(st), out[0] ? "\n\n" : "", out);
    }
    return 1;
}
static uint64_t g_last_art;
int mm_wp_art_changed(const mm_canvas *art)
{
    uint64_t h = 1469598103934665603ull;
    if (art && art->px)
        for (int y = 0; y < art->h; y++)
            for (int x = 0; x < art->w; x++) { h ^= art->px[(size_t)y * (size_t)art->stride + (size_t)x]; h *= 1099511628211ull; }
    h ^= (uint64_t)(art ? art->w : 0) << 32 ^ (uint64_t)(art ? art->h : 0);
    if (h == g_last_art) return 0;
    g_last_art = h;
    return 1;
}
void mm_wp_stop(void)
{
    if (g_cur.pid > 0) end_pid(g_cur.pid);
    if (g_cur.pidfd >= 0) close(g_cur.pidfd);
    g_cur.pid = 0;
    g_cur.pidfd = -1;
    g_last_art = 0;
    collect_ending();
}
