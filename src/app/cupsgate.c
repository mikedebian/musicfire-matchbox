#define _GNU_SOURCE
#include "cupsgate.h"
#include "cupsapi.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <systemd/sd-bus.h>
#include <unistd.h>
extern char **environ;
static const char *SD = "org.freedesktop.systemd1";
static const char *SDP = "/org/freedesktop/systemd1";
static const char *SDM = "org.freedesktop.systemd1.Manager";
static int unit_props(sd_bus *b, const char *unit, char *load, char *active, char *file)
{
    snprintf(load, 24, "%s", "");
    snprintf(active, 24, "%s", "");
    snprintf(file, 24, "%s", "");
    sd_bus_error e = SD_BUS_ERROR_NULL;
    sd_bus_message *m = NULL;
    const char *path;
    int r = sd_bus_call_method(b, SD, SDP, SDM, "LoadUnit", &e, &m, "s", unit);
    if (r < 0) { sd_bus_error_free(&e); return -1; }
    if (sd_bus_message_read(m, "o", &path) < 0) { sd_bus_message_unref(m); return -1; }
    char p[256];
    snprintf(p, sizeof p, "%s", path);
    sd_bus_message_unref(m);
    static const char *names[3] = { "LoadState", "ActiveState", "UnitFileState" };
    char *outs[3] = { load, active, file };
    for (int i = 0; i < 3; i++) {
        char *v = NULL;
        if (sd_bus_get_property_string(b, SD, p, "org.freedesktop.systemd1.Unit", names[i], &e, &v) >= 0 && v) snprintf(outs[i], 24, "%s", v);
        free(v);
        sd_bus_error_free(&e);
    }
    return 0;
}
static int have_cupsd(void)
{
    static const char *p[] = { "/usr/sbin/cupsd", "/usr/bin/cupsd", "/usr/local/sbin/cupsd", "/sbin/cupsd", NULL };
    for (int i = 0; p[i]; i++) if (access(p[i], X_OK) == 0) return 1;
    return 0;
}
void mm_cupsgate_probe(mm_cupsstate *s)
{
    memset(s, 0, sizeof *s);
    s->nprinters = -1;
    sd_bus *b = NULL;
    if (sd_bus_open_system(&b) >= 0) {
        if (!unit_props(b, "cups.service", s->svc_load, s->svc_active, s->svc_file) &&
            !unit_props(b, "cups.socket", s->sock_load, s->sock_active, s->sock_file)) s->systemd = 1;
        sd_bus_flush_close_unref(b);
    }
    s->cupsd = have_cupsd();
    s->libcups = !mm_cups_load();
    if (s->libcups) {
        snprintf(s->server, sizeof s->server, "%s", mm_cups_server());
        s->local = mm_cups_server_is_local();
        if (!mm_cups_reachable(5000)) {
            char **n; int def;
            int k = mm_cups_printers(&n, &def);
            if (k >= 0) { s->reachable = 1; s->nprinters = k; mm_cups_free_list(n, k); }
        }
    }
}
static int is(const char *a, const char *b) { return !strcmp(a, b); }
static int exists(const char *load) { return *load && !is(load, "not-found"); }
static int up(const char *active) { return is(active, "active") || is(active, "activating") || is(active, "reloading"); }
static int enabled(const char *f) { return !strncmp(f, "enabled", 7) || is(f, "static") || is(f, "linked") || is(f, "linked-runtime") || is(f, "alias"); }
int mm_cupsgate_verdict(const mm_cupsstate *s)
{
    if (s->reachable) return s->nprinters > 0 ? MM_CG_READY : MM_CG_NO_PRINTER;
    if (s->libcups && !s->local) return MM_CG_REMOTE_DOWN;
    int installed = s->cupsd || (s->systemd && (exists(s->svc_load) || exists(s->sock_load)));
    if (!installed || !s->libcups) return MM_CG_NOT_INSTALLED;
    if (!s->systemd || (!exists(s->svc_load) && !exists(s->sock_load))) return MM_CG_NO_SYSTEMD;
    if (is(s->svc_active, "failed") || is(s->sock_active, "failed")) return MM_CG_FAILED;
    if (up(s->svc_active) || up(s->sock_active)) return MM_CG_NO_ANSWER;
    return MM_CG_INACTIVE;
}
const char *mm_cupsgate_unit(const mm_cupsstate *s)
{
    int svc = exists(s->svc_load), sock = exists(s->sock_load);
    if (sock && !svc) return "cups.socket";
    if (!sock) return "cups.service";
    if (is(s->sock_active, "failed") && !is(s->svc_active, "failed")) return "cups.socket";
    if (enabled(s->sock_file) && !enabled(s->svc_file)) return "cups.socket";
    return "cups.service";
}
typedef struct { const char *job; char result[32]; int done; } jobwait;
static int on_job_removed(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    jobwait *w = u;
    uint32_t id; const char *path, *unit, *result;
    if (sd_bus_message_read(m, "uoss", &id, &path, &unit, &result) < 0) return 0;
    if (w->job && !strcmp(path, w->job)) { snprintf(w->result, sizeof w->result, "%s", result); w->done = 1; }
    return 0;
}
static pid_t tty_agent(void)
{
    if (!isatty(0) || access("/usr/bin/pkttyagent", X_OK)) return 0;
    int fd[2];
    if (pipe(fd)) return 0;
    char pid[32], nfd[16];
    snprintf(pid, sizeof pid, "%d", (int)getpid());
    snprintf(nfd, sizeof nfd, "%d", fd[1]);
    char *argv[] = { "/usr/bin/pkttyagent", "--process", pid, "--notify-fd", nfd, "--fallback", NULL };
    pid_t p;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    int r = posix_spawn(&p, argv[0], &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (r) { close(fd[0]); return 0; }
    char c;
    struct pollfd q = { fd[0], POLLIN, 0 };
    if (poll(&q, 1, 10000) > 0) { ssize_t k = read(fd[0], &c, 1); (void)k; }
    close(fd[0]);
    return p;
}
static void start_unit(const char *unit, mm_cg_result *o)
{
    snprintf(o->unit, sizeof o->unit, "%s", unit);
    sd_bus *b = NULL;
    if (sd_bus_open_system(&b) < 0) { snprintf(o->msg, sizeof o->msg, "The system bus is not available."); return; }
    jobwait w = { NULL, "", 0 };
    sd_bus_slot *slot = NULL;
    sd_bus_match_signal(b, &slot, SD, SDP, SDM, "JobRemoved", on_job_removed, &w);
    sd_bus_call_method(b, SD, SDP, SDM, "Subscribe", NULL, NULL, "");
    pid_t agent = 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        sd_bus_message *m = NULL, *rep = NULL;
        sd_bus_error e = SD_BUS_ERROR_NULL;
        sd_bus_message_new_method_call(b, &m, SD, SDP, SDM, "StartUnit");
        sd_bus_message_append(m, "ss", unit, "replace");
        sd_bus_message_set_allow_interactive_authorization(m, 1);
        int r = sd_bus_call(b, m, (uint64_t)15 * 60 * 1000000, &e, &rep);
        sd_bus_message_unref(m);
        if (r >= 0) {
            const char *job;
            if (sd_bus_message_read(rep, "o", &job) >= 0) w.job = strdup(job);
            sd_bus_message_unref(rep);
            o->auth = MM_CG_AUTH_OK;
            break;
        }
        if (sd_bus_error_has_name(&e, SD_BUS_ERROR_INTERACTIVE_AUTHORIZATION_REQUIRED)) {
            o->auth = MM_CG_AUTH_NO_AGENT;
            sd_bus_error_free(&e);
            if (!attempt && (agent = tty_agent())) continue;
            snprintf(o->msg, sizeof o->msg, "No authentication agent is running in this desktop session, so the password could not be asked for.");
        } else if (sd_bus_error_has_name(&e, SD_BUS_ERROR_ACCESS_DENIED) || sd_bus_error_has_name(&e, "org.freedesktop.PolicyKit1.Error.NotAuthorized") ||
                   sd_bus_error_has_name(&e, "org.freedesktop.PolicyKit1.Error.Cancelled")) {
            o->auth = MM_CG_AUTH_DENIED;
            snprintf(o->msg, sizeof o->msg, "Permission to start CUPS was not given.");
            sd_bus_error_free(&e);
        } else {
            snprintf(o->msg, sizeof o->msg, "%s could not be started: %s", unit, e.message ? e.message : "unknown error");
            sd_bus_error_free(&e);
        }
        break;
    }
    if (agent) { kill(agent, SIGTERM); waitpid(agent, NULL, 0); }
    if (w.job) {
        while (!w.done) {
            int r = sd_bus_process(b, NULL);
            if (r < 0) break;
            if (r > 0) continue;
            if (sd_bus_wait(b, UINT64_MAX) < 0) break;
        }
        if (w.done && !strcmp(w.result, "done")) o->ok = 1;
        else snprintf(o->msg, sizeof o->msg, "%s did not start (%s). \"systemctl status %s\" shows why.", unit, w.done ? w.result : "no answer from systemd", unit);
        free((char *)w.job);
    }
    sd_bus_slot_unref(slot);
    sd_bus_flush_close_unref(b);
}
static int web_check(int *disabled)
{
    *disabled = 0;
    struct addrinfo hints = { 0 }, *ai = NULL;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo("localhost", "631", &hints, &ai)) return -1;
    int ok = -1;
    for (struct addrinfo *a = ai; a && ok < 0; a = a->ai_next) {
        int s = socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (s < 0) continue;
        if (connect(s, a->ai_addr, a->ai_addrlen) < 0 && errno != EINPROGRESS) { close(s); continue; }
        struct pollfd p = { s, POLLOUT, 0 };
        int err = 0; socklen_t el = sizeof err;
        if (poll(&p, 1, 3000) <= 0 || getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &el) || err) { close(s); continue; }
        static const char req[] = "GET /admin HTTP/1.0\r\nHost: localhost:631\r\nUser-Agent: MusicFireMatchbox\r\n\r\n";
        if (send(s, req, sizeof req - 1, MSG_NOSIGNAL) != (ssize_t)(sizeof req - 1)) { close(s); continue; }
        char buf[8192]; size_t k = 0;
        p.events = POLLIN;
        while (k + 1 < sizeof buf && poll(&p, 1, 5000) > 0) {
            ssize_t g = recv(s, buf + k, sizeof buf - 1 - k, 0);
            if (g <= 0) break;
            k += (size_t)g;
        }
        buf[k] = 0;
        close(s);
        if (!strncmp(buf, "HTTP/1.", 7)) {
            int code = atoi(buf + 9);
            if (strstr(buf, "Web Interface is Disabled")) *disabled = 1;
            ok = ((code >= 200 && code < 400) || code == 401 || code == 403) && !*disabled ? 0 : -1;
            if (*disabled) break;
        }
    }
    freeaddrinfo(ai);
    return ok;
}
static pthread_t g_th;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static int g_efd = -1, g_quit, g_job = -1, g_running;
static unsigned g_tok, g_job_tok;
static mm_cg_result g_out[8]; static int g_nout;
static void *worker(void *u)
{
    (void)u;
    pthread_mutex_lock(&g_mx);
    for (;;) {
        while (g_job < 0 && !g_quit) pthread_cond_wait(&g_cv, &g_mx);
        if (g_quit) break;
        int job = g_job; unsigned tok = g_job_tok;
        g_job = -1;
        pthread_mutex_unlock(&g_mx);
        mm_cg_result o;
        memset(&o, 0, sizeof o);
        o.token = tok; o.job = job;
        if (job == MM_CG_JOB_WEB) {
            o.ok = web_check(&o.web_disabled) == 0;
            mm_cupsgate_probe(&o.st);
        } else if (job == MM_CG_JOB_START) {
            mm_cupsstate before;
            mm_cupsgate_probe(&before);
            if (before.reachable) { o.ok = 1; o.st = before; }
            else {
                start_unit(mm_cupsgate_unit(&before), &o);
                mm_cupsgate_probe(&o.st);
                if (o.ok && !o.st.reachable) {
                    o.ok = 0;
                    snprintf(o.msg, sizeof o.msg, "%s was started, but CUPS does not answer.", o.unit);
                }
            }
        } else mm_cupsgate_probe(&o.st);
        pthread_mutex_lock(&g_mx);
        if (g_nout < 8) g_out[g_nout++] = o;
        uint64_t one = 1;
        ssize_t w = write(g_efd, &one, sizeof one); (void)w;
    }
    pthread_mutex_unlock(&g_mx);
    return NULL;
}
int mm_cupsgate_init(void)
{
    if (g_running) return g_efd;
    g_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (g_efd < 0) return -1;
    g_quit = 0;
    if (pthread_create(&g_th, NULL, worker, NULL)) { close(g_efd); g_efd = -1; return -1; }
    g_running = 1;
    return g_efd;
}
void mm_cupsgate_stop(void)
{
    if (!g_running) return;
    pthread_mutex_lock(&g_mx);
    g_quit = 1;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mx);
    pthread_detach(g_th);
    g_running = 0;
}
static unsigned post(int job)
{
    pthread_mutex_lock(&g_mx);
    g_job = job;
    g_job_tok = ++g_tok;
    unsigned t = g_tok;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mx);
    return t;
}
unsigned mm_cupsgate_check(void) { return post(MM_CG_JOB_CHECK); }
unsigned mm_cupsgate_start(void) { return post(MM_CG_JOB_START); }
unsigned mm_cupsgate_web(void) { return post(MM_CG_JOB_WEB); }
int mm_cupsgate_take(mm_cg_result *r)
{
    uint64_t v;
    ssize_t k = read(g_efd, &v, sizeof v); (void)k;
    pthread_mutex_lock(&g_mx);
    int got = 0;
    if (g_nout) { *r = g_out[0]; memmove(g_out, g_out + 1, (size_t)(g_nout - 1) * sizeof *g_out); g_nout--; got = 1; }
    if (g_nout) { uint64_t one = 1; ssize_t w = write(g_efd, &one, sizeof one); (void)w; }
    pthread_mutex_unlock(&g_mx);
    return got;
}
