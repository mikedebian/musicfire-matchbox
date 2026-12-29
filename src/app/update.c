#define _GNU_SOURCE
#include "update.h"
#include "http.h"
#include "../version.h"
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#define REPO "https://github.com/mikedebian/musicfire-matchbox"
#define RAW "https://raw.githubusercontent.com/mikedebian/musicfire-matchbox/main/src/version.h"
int mm_update_local_rev(void) { return MMJB_NATIVE_REVISION; }
int mm_update_remote_rev(int *rev)
{
    mm_http_resp r;
    if (mm_http_global_init() || mm_http_fetch(RAW, MMJB_PRODUCT "/" MMJB_VERSION, NULL, 15, 1 << 16, &r)) return -1;
    const char *k = r.status == 200 && r.body ? strstr(r.body, "#define MMJB_NATIVE_REVISION") : NULL;
    *rev = k ? atoi(k + 28) : 0;
    mm_http_resp_free(&r);
    return *rev > 0 ? 0 : -1;
}
static int is_dir(const char *p) { struct stat st; return !stat(p, &st) && S_ISDIR(st.st_mode); }
int mm_update_where(mm_update_place *w)
{
    char exe[PATH_MAX], p[PATH_MAX + 32];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return -1;
    exe[n] = 0;
    char *sl = strrchr(exe, '/');
    if (!sl) return -1;
    *sl = 0;
    memset(w, 0, sizeof *w);
    snprintf(p, sizeof p, "%s/.git", exe);
    if (is_dir(p)) { w->folder = 1; snprintf(w->dir, sizeof w->dir, "%s", exe); return 0; }
    sl = strrchr(exe, '/');
    if (!sl || strcmp(sl, "/bin")) return -1;
    *sl = 0;
    snprintf(p, sizeof p, "%s/share/mfmb", exe);
    if (!is_dir(p)) return -1;
    snprintf(w->prefix, sizeof w->prefix, "%s", *exe ? exe : "/");
    const char *c = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    if (c && *c) snprintf(w->dir, sizeof w->dir, "%s/mfmb-update", c);
    else snprintf(w->dir, sizeof w->dir, "%s/.cache/mfmb-update", h ? h : "/tmp");
    return 0;
}
int mm_update_originals_ok(const char *dir)
{
    DIR *d = dir && *dir ? opendir(dir) : NULL;
    if (!d) return 0;
    struct dirent *e;
    int ok = 0;
    while (!ok && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        ok = strcasestr(e->d_name, "mmatch60") && n > 4 && !strcasecmp(e->d_name + n - 4, ".exe");
    }
    closedir(d);
    return ok;
}
static pid_t g_pid;
static int g_fd = -1;
static const char k_folder[] =
    "set -ex\ncd \"$1\"\n"
    "if [ -n \"$(git status --porcelain --untracked-files=no)\" ]; then set +x; echo 'This folder has changes of its own: nothing was updated.'; exit 3; fi\n"
    "git pull --ff-only\n./configure\nmake -j\"$(nproc)\"\n";
static const char k_installed[] =
    "set -ex\nrm -rf \"$1\"\ngit clone --depth 1 \"$4\" \"$1\"\ncd \"$1\"\n"
    "for f in \"$2\"/*; do ln -s \"$f\" original/; done\n"
    "./configure --prefix=\"$3\"\nmake -j\"$(nproc)\"\n"
    "pkexec \"$(command -v make)\" -C \"$1\" install || { set +x; echo \"Installing needs administrator rights. To finish, run: sudo make -C '$1' install\"; exit 4; }\n"
    "cd /\nrm -rf \"$1\"\n";
int mm_update_start(const mm_update_place *w, const char *originals)
{
    int p[2];
    if (g_pid > 0 || pipe(p)) return -1;
    pid_t c = fork();
    if (c < 0) { close(p[0]); close(p[1]); return -1; }
    if (c == 0) {
        setsid();
        dup2(p[1], 1); dup2(p[1], 2);
        close(p[0]); close(p[1]);
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) { dup2(nul, 0); close(nul); }
        if (w->folder) execl("/bin/sh", "sh", "-c", k_folder, "sh", w->dir, (char *)NULL);
        else execl("/bin/sh", "sh", "-c", k_installed, "sh", w->dir, originals, w->prefix, REPO, (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    g_pid = c; g_fd = p[0];
    return 0;
}
int mm_update_poll(char *buf, size_t n, int *status)
{
    size_t got = 0;
    ssize_t k;
    while (g_fd >= 0 && got + 1 < n && (k = read(g_fd, buf + got, n - 1 - got)) > 0) got += (size_t)k;
    buf[got] = 0;
    if (g_pid <= 0) return -1;
    int st;
    if (waitpid(g_pid, &st, WNOHANG) != g_pid) return 0;
    while (g_fd >= 0 && got + 1 < n && (k = read(g_fd, buf + got, n - 1 - got)) > 0) got += (size_t)k;
    buf[got] = 0;
    close(g_fd); g_fd = -1; g_pid = 0;
    *status = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
    return 1;
}
void mm_update_stop(void)
{
    if (g_pid > 0) { kill(-g_pid, SIGTERM); waitpid(g_pid, NULL, 0); g_pid = 0; }
    if (g_fd >= 0) { close(g_fd); g_fd = -1; }
}
