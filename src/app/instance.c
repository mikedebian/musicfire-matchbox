#define _GNU_SOURCE
#include "instance.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
static char g_sock[108], g_lock[300];
static int g_lockfd = -1, g_listen = -1;
static void paths(void)
{
    const char *r = getenv("XDG_RUNTIME_DIR");
    char dir[200];
    if (r && *r) snprintf(dir, sizeof dir, "%.150s", r);
    else snprintf(dir, sizeof dir, "/tmp");
    snprintf(g_sock, sizeof g_sock, "%.80s/mfmb-%u.sock", dir, (unsigned)getuid());
    snprintf(g_lock, sizeof g_lock, "%.250s/mfmb-%u.lock", dir, (unsigned)getuid());
}
static int send_args(int argc, char **argv)
{
    for (int tries = 0; tries < 20; tries++) {
        int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (s < 0) return -1;
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        snprintf(a.sun_path, sizeof a.sun_path, "%s", g_sock);
        if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) {
            char cwd[4096];
            if (!getcwd(cwd, sizeof cwd)) cwd[0] = 0;
            int ok = write(s, cwd, strlen(cwd) + 1) > 0;
            for (int i = 1; ok && i < argc; i++) ok = write(s, argv[i], strlen(argv[i]) + 1) > 0;
            close(s);
            return ok ? 0 : -1;
        }
        close(s);
        struct timespec ts = { 0, 100 * 1000000L };
        nanosleep(&ts, NULL);
    }
    return -1;
}
int mm_instance_start(int argc, char **argv, int *fd)
{
    paths();
    g_lockfd = open(g_lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (g_lockfd < 0) return -1;
    if (flock(g_lockfd, LOCK_EX | LOCK_NB)) {
        close(g_lockfd); g_lockfd = -1;
        if (send_args(argc, argv) == 0) return 0;
        fprintf(stderr, "mfmb: another MusicFire Matchbox runs but does not answer\n");
        return 0;
    }
    unlink(g_sock);
    g_listen = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", g_sock);
    if (g_listen < 0 || bind(g_listen, (struct sockaddr *)&a, sizeof a) || listen(g_listen, 8)) {
        if (g_listen >= 0) close(g_listen);
        g_listen = -1;
        return -1;
    }
    *fd = g_listen;
    return 1;
}
char **mm_instance_accept(int fd, int *argc)
{
    int c = accept4(fd, NULL, NULL, SOCK_CLOEXEC);
    if (c < 0) return NULL;
    struct timeval tv = { 2, 0 };
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char *buf = NULL; size_t n = 0, cap = 0;
    for (;;) {
        if (n + 4096 > cap) { cap = cap ? cap * 2 : 8192; buf = realloc(buf, cap); }
        ssize_t r = read(c, buf + n, cap - n - 1);
        if (r <= 0) break;
        n += (size_t)r;
        if (n > (1u << 22)) break;
    }
    close(c);
    if (!buf) return NULL;
    buf[n] = 0;
    int k = 0;
    for (size_t i = 0; i < n; i++) if (!buf[i]) k++;
    char **a = calloc((size_t)k + 2, sizeof *a);
    const char *cwd = buf;
    int m = 0;
    for (size_t i = strlen(buf) + 1; i < n; i += strlen(buf + i) + 1) {
        const char *s = buf + i;
        if (s[0] != '/' && s[0] != '-' && !strstr(s, "://") && cwd[0]) {
            size_t l = strlen(cwd) + strlen(s) + 2;
            a[m] = malloc(l);
            snprintf(a[m], l, "%s/%s", cwd, s);
        } else a[m] = strdup(s);
        m++;
    }
    free(buf);
    *argc = m;
    return a;
}
void mm_instance_free_args(char **a)
{
    for (int i = 0; a && a[i]; i++) free(a[i]);
    free(a);
}
void mm_instance_stop(void)
{
    if (g_listen >= 0) { close(g_listen); unlink(g_sock); g_listen = -1; }
    if (g_lockfd >= 0) { close(g_lockfd); g_lockfd = -1; }
}
static void resolve(const char *list, const char *entry, char *out, size_t n)
{
    if (entry[0] == '/' || strstr(entry, "://")) { snprintf(out, n, "%s", entry); return; }
    char e[4096];
    snprintf(e, sizeof e, "%s", entry);
    for (char *p = e; *p; p++) if (*p == '\\') *p = '/';
    const char *sl = strrchr(list, '/');
    if (sl) snprintf(out, n, "%.*s/%.2000s", (int)(sl - list) > 2000 ? 2000 : (int)(sl - list), list, e);
    else snprintf(out, n, "%s", e);
}
int mm_plfile_read(const char *path, mm_plfile_fn fn, void *user)
{
    const char *ext = strrchr(path, '.');
    int m3u = ext && (!strcasecmp(ext, ".m3u") || !strcasecmp(ext, ".m3u8"));
    int pls = ext && !strcasecmp(ext, ".pls");
    if (!m3u && !pls) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[4096], title[1024] = "", full[4096];
    int secs = -1;
    struct { char file[2048], title[512]; int len; } *pe = NULL;
    int npe = 0;
    while (fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        char *s = line;
        if (!strncmp(s, "\xef\xbb\xbf", 3)) s += 3;
        if (!*s) continue;
        if (m3u) {
            if (!strncmp(s, "#EXTINF:", 8)) {
                secs = atoi(s + 8);
                const char *c = strchr(s, ',');
                snprintf(title, sizeof title, "%s", c ? c + 1 : "");
                continue;
            }
            if (*s == '#') continue;
            resolve(path, s, full, sizeof full);
            fn(user, full, title, secs);
            title[0] = 0; secs = -1;
        } else {
            int k; char key[16];
            if (sscanf(s, "%15[A-Za-z]%d=", key, &k) != 2 || k < 1 || k > 100000) continue;
            const char *v = strchr(s, '=') + 1;
            if (k > npe) { pe = realloc(pe, (size_t)k * sizeof *pe); memset(pe + npe, 0, (size_t)(k - npe) * sizeof *pe); npe = k; }
            if (!strcasecmp(key, "File")) snprintf(pe[k - 1].file, sizeof pe[k - 1].file, "%s", v);
            else if (!strcasecmp(key, "Title")) snprintf(pe[k - 1].title, sizeof pe[k - 1].title, "%s", v);
            else if (!strcasecmp(key, "Length")) pe[k - 1].len = atoi(v);
        }
    }
    fclose(f);
    for (int i = 0; i < npe; i++) {
        if (!pe[i].file[0]) continue;
        resolve(path, pe[i].file, full, sizeof full);
        fn(user, full, pe[i].title, pe[i].len);
    }
    free(pe);
    return 0;
}
void mm_playlists_dir(char *out, size_t n)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%.1000s/mfmb/Playlists", x);
    else snprintf(out, n, "%.1000s/.local/share/mfmb/Playlists", h ? h : ".");
}
void mm_mkdirs(const char *dir)
{
    char p[1200];
    snprintf(p, sizeof p, "%s", dir);
    for (char *s = p + 1; *s; s++)
        if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}
int mm_plfile_write(const char *path, const mm_plentry *e, int n)
{
    char dir[1200], tmp[1300];
    snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/');
    if (sl) { *sl = 0; mm_mkdirs(dir); }
    snprintf(tmp, sizeof tmp, "%s.tmp%d", path, (int)getpid());
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    fputs("#EXTM3U\n", f);
    for (int i = 0; i < n; i++) {
        const char *t = e[i].title ? e[i].title : "", *a = e[i].artist ? e[i].artist : "";
        if (*t || *a) {
            fprintf(f, "#EXTINF:%d,", e[i].secs > 0 ? e[i].secs : -1);
            if (*a && *t) fprintf(f, "%s - %s\n", a, t);
            else fprintf(f, "%s\n", *t ? t : a);
        }
        fprintf(f, "%s\n", e[i].path);
    }
    int err = ferror(f);
    if (fflush(f) || fsync(fileno(f))) err = 1;
    if (fclose(f) || err) { int k = errno; unlink(tmp); errno = k ? k : EIO; return -1; }
    if (rename(tmp, path)) { int k = errno; unlink(tmp); errno = k; return -1; }
    return 0;
}
