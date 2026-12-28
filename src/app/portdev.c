#define _GNU_SOURCE
#include "portdev.h"
#include "convert.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#ifdef MMJB_HAVE_GPOD
extern const mm_pd_backend mm_pd_ipod;
#endif
#ifdef MMJB_HAVE_RIOUTIL
extern const mm_pd_backend mm_pd_rio;
#endif
static const mm_pd_backend *g_builtin[] = {
#ifdef MMJB_HAVE_RIOUTIL
    &mm_pd_rio,
#endif
#ifdef MMJB_HAVE_GPOD
    &mm_pd_ipod,
#endif
    NULL
};
static const mm_pd_backend *g_extra[4];
static int g_nextra;
int mm_pd_count(void)
{
    int n = 0;
    while (g_builtin[n]) n++;
    return n + g_nextra;
}
const mm_pd_backend *mm_pd_get(int i)
{
    int nb = 0;
    while (g_builtin[nb]) nb++;
    if (i < 0) return NULL;
    if (i < nb) return g_builtin[i];
    return i - nb < g_nextra ? g_extra[i - nb] : NULL;
}
int mm_pd_format_ok(const char *formats, const char *ext)
{
    if (!formats || !ext || !*ext) return 0;
    size_t el = strlen(ext);
    for (const char *p = formats; *p; ) {
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == el && !strncasecmp(p, ext, l)) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}
static const char *const rate_label[] = { "None", "128kbs", "96kbs", "64kbs", "32kbs" };
static const int rate_kbps[] = { 0, 128, 96, 64, 32 };
int mm_pd_rate_choices(int limited, int max_kbps, const char **labels, int *kbps, int max)
{
    int n = 0;
    for (int i = 0; i < 5 && n < max; i++) {
        if (limited && (rate_kbps[i] > max_kbps || rate_kbps[i] == 0)) continue;
        labels[n] = rate_label[i]; kbps[n] = rate_kbps[i]; n++;
    }
    return n;
}
static const char *ext_of(const char *path)
{
    const char *s = strrchr(path, '/'), *d = strrchr(path, '.');
    return d && (!s || d > s) ? d + 1 : "";
}
int mm_pd_needs_resample(const char *formats, const char *path, int song_kbps, int limit_kbps, int *kbps)
{
    int ok = mm_pd_format_ok(formats, ext_of(path));
    if (ok && (limit_kbps <= 0 || (song_kbps > 0 && song_kbps <= limit_kbps))) return 0;
    if (ok && song_kbps <= 0) return 0;
    if (kbps) *kbps = limit_kbps > 0 ? limit_kbps : 128;
    return 1;
}
long long mm_pd_size_after(long long size, int song_kbps, int out_kbps, int resample)
{
    if (!resample || song_kbps <= 0 || out_kbps <= 0) return size;
    return size * out_kbps / song_kbps;
}
enum { JOB_DOWNLOAD, JOB_DELETE, JOB_FORMAT };
struct mm_pd_job {
    int kind;
    mm_pd_dev *dev;
    mm_pd_node node;
    char **paths;
    mm_pd_meta *meta;
    mm_pd_file *files;
    int count, limit;
    int evfd[2], cancelfd[2];
    volatile int cancel;
    pthread_t th;
    int started, finished;
    int cur_file, last_pct;
};
static void emit(mm_pd_job *j, int kind, int file, int state, int pct, int rc, const char *name)
{
    mm_pd_event ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = kind; ev.file = file; ev.state = state; ev.pct = pct; ev.rc = rc;
    if (name) snprintf(ev.name, sizeof ev.name, "%s", name);
    ssize_t w;
    do w = write(j->evfd[1], &ev, sizeof ev); while (w < 0 && errno == EINTR);
}
static void on_progress(void *u, long long done, long long total)
{
    mm_pd_job *j = u;
    int pct = total > 0 ? (int)(done * 100 / total) : 0;
    pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    if (pct == j->last_pct) return;
    j->last_pct = pct;
    emit(j, MM_PD_EV_PROGRESS, j->cur_file, MM_PD_ST_WRITE, pct, 0, NULL);
}
static const char *base_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static int resample(mm_pd_job *j, int i, const char *src, int kbps, const char *dir, char *out, size_t n)
{
    mm_conv_out o;
    memset(&o, 0, sizeof o);
    o.enc.fmt = MM_ENC_MP3;
    o.enc.kbps = kbps;
    o.enc.quality = 100;
    char *one[1] = { (char *)src };
    mm_converter *c = mm_conv_start(one, 1, dir, &o);
    if (!c) return -1;
    int rc = -1, fin = 0;
    out[0] = 0;
    while (!fin) {
        struct pollfd p[2] = { { mm_conv_fd(c), POLLIN, 0 }, { j->cancelfd[0], POLLIN, 0 } };
        if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; break; }
        if (p[1].revents) { rc = 1; break; }
        mm_conv_event ev;
        while (mm_conv_poll(c, &ev)) {
            if (ev.kind == MM_CONV_EV_START) snprintf(out, n, "%s", ev.path);
            else if (ev.kind == MM_CONV_EV_PROGRESS) emit(j, MM_PD_EV_PROGRESS, i, MM_PD_ST_RESAMPLE, ev.pct, 0, NULL);
            else if (ev.kind == MM_CONV_EV_DONE) rc = 0;
            else if (ev.kind == MM_CONV_EV_FAIL) rc = -1;
            else if (ev.kind == MM_CONV_EV_FINISHED) fin = 1;
        }
    }
    mm_conv_free(c);
    if (rc && out[0]) unlink(out);
    return rc;
}
static void *job_main(void *arg)
{
    mm_pd_job *j = arg;
    mm_pd_dev *d = j->dev;
    int failed = 0, done = 0;
    d->err[0] = 0;
    if (d->readonly) {
        snprintf(d->err, sizeof d->err, "%s", d->why);
        emit(j, MM_PD_EV_ERROR, 0, 0, 0, -1, NULL);
        emit(j, MM_PD_EV_FINISHED, 0, 0, 100, -1, NULL);
        return NULL;
    }
    if (j->kind == JOB_DOWNLOAD) {
        char tmpl[1100];
        const char *t = getenv("TMPDIR");
        snprintf(tmpl, sizeof tmpl, "%s/mmjb-pd-XXXXXX", t && *t ? t : "/tmp");
        int have_tmp = mkdtemp(tmpl) != NULL;
        for (int i = 0; i < j->count && !j->cancel; i++) {
            const char *src = j->paths[i];
            char conv[1400] = "";
            int kbps = 0;
            j->cur_file = i; j->last_pct = -1;
            if (mm_pd_needs_resample(d->be->formats(d), src, j->meta[i].kbps, j->limit, &kbps)) {
                emit(j, MM_PD_EV_STATUS, i, MM_PD_ST_RESAMPLE, 0, 0, base_of(src));
                int r = have_tmp ? resample(j, i, src, kbps, tmpl, conv, sizeof conv) : -1;
                if (r == 1) break;
                if (r) {
                    failed++;
                    snprintf(d->err, sizeof d->err, "\"%.200s\" could not be converted to MP3; it was not sent.", base_of(src));
                    emit(j, MM_PD_EV_ERROR, i, MM_PD_ST_RESAMPLE, 0, -1, base_of(src));
                    continue;
                }
                src = conv;
            }
            emit(j, MM_PD_EV_STATUS, i, MM_PD_ST_WRITE, 0, 0, base_of(j->paths[i]));
            mm_pd_meta m = j->meta[i];
            if (conv[0]) m.kbps = kbps;
            int rc = d->be->download(d, &j->node, src, &m, &j->cancel, on_progress, j);
            if (conv[0]) unlink(conv);
            if (rc && j->cancel) break;
            if (rc) { failed++; emit(j, MM_PD_EV_ERROR, i, MM_PD_ST_WRITE, 0, rc, base_of(j->paths[i])); }
            else { done++; emit(j, MM_PD_EV_FILE_DONE, i, MM_PD_ST_WRITE, 100, 0, base_of(j->paths[i])); }
        }
        if (have_tmp) rmdir(tmpl);
    } else if (j->kind == JOB_DELETE) {
        for (int i = 0; i < j->count && !j->cancel; i++) {
            emit(j, MM_PD_EV_STATUS, i, MM_PD_ST_DELETE, 0, 0, j->files[i].name);
            int rc = d->be->remove(d, &j->node, &j->files[i]);
            if (rc) { failed++; emit(j, MM_PD_EV_ERROR, i, MM_PD_ST_DELETE, 0, rc, j->files[i].name); }
            else { done++; emit(j, MM_PD_EV_FILE_DONE, i, MM_PD_ST_DELETE, (i + 1) * 100 / j->count, 0, j->files[i].name); }
        }
    } else {
        emit(j, MM_PD_EV_STATUS, 0, MM_PD_ST_FORMAT, 0, 0, j->node.label);
        int rc = d->be->format(d, &j->node);
        if (rc) { failed++; emit(j, MM_PD_EV_ERROR, 0, MM_PD_ST_FORMAT, 0, rc, j->node.label); }
        else done++;
    }
    if (done && d->be->commit && d->be->commit(d)) failed++;
    emit(j, MM_PD_EV_FINISHED, done, 0, 100, failed ? -1 : j->cancel ? 1 : 0, NULL);
    return NULL;
}
static mm_pd_job *job_new(int kind, mm_pd_dev *d, const mm_pd_node *n)
{
    if (!d || !d->be || !n) return NULL;
    mm_pd_job *j = calloc(1, sizeof *j);
    if (!j) return NULL;
    j->kind = kind; j->dev = d; j->node = *n;
    j->evfd[0] = j->evfd[1] = j->cancelfd[0] = j->cancelfd[1] = -1;
    if (pipe2(j->evfd, O_CLOEXEC) || pipe2(j->cancelfd, O_CLOEXEC)) { mm_pd_job_free(j); return NULL; }
    fcntl(j->evfd[0], F_SETFL, O_NONBLOCK);
    return j;
}
static mm_pd_job *job_run(mm_pd_job *j)
{
    if (!j) return NULL;
    if (pthread_create(&j->th, NULL, job_main, j)) { mm_pd_job_free(j); return NULL; }
    j->started = 1;
    return j;
}
mm_pd_job *mm_pd_job_download(mm_pd_dev *d, const mm_pd_node *n, char *const *paths, const mm_pd_meta *meta,
                              int count, int limit_kbps)
{
    if (!d || !d->be || !d->be->download || count <= 0) return NULL;
    mm_pd_job *j = job_new(JOB_DOWNLOAD, d, n);
    if (!j) return NULL;
    j->paths = calloc((size_t)count, sizeof *j->paths);
    j->meta = calloc((size_t)count, sizeof *j->meta);
    if (!j->paths || !j->meta) { mm_pd_job_free(j); return NULL; }
    for (int i = 0; i < count; i++) {
        j->paths[i] = strdup(paths[i]);
        if (!j->paths[i]) { j->count = i; mm_pd_job_free(j); return NULL; }
        if (meta) j->meta[i] = meta[i];
    }
    j->count = count; j->limit = limit_kbps;
    return job_run(j);
}
mm_pd_job *mm_pd_job_delete(mm_pd_dev *d, const mm_pd_node *n, const mm_pd_file *files, int count)
{
    if (!d || !d->be || !d->be->remove || count <= 0) return NULL;
    mm_pd_job *j = job_new(JOB_DELETE, d, n);
    if (!j) return NULL;
    j->files = malloc((size_t)count * sizeof *j->files);
    if (!j->files) { mm_pd_job_free(j); return NULL; }
    memcpy(j->files, files, (size_t)count * sizeof *files);
    j->count = count;
    return job_run(j);
}
mm_pd_job *mm_pd_job_format(mm_pd_dev *d, const mm_pd_node *unit)
{
    if (!d || !d->be || !d->be->format) return NULL;
    return job_run(job_new(JOB_FORMAT, d, unit));
}
int mm_pd_job_fd(const mm_pd_job *j) { return j ? j->evfd[0] : -1; }
int mm_pd_job_poll(mm_pd_job *j, mm_pd_event *ev)
{
    if (!j) return 0;
    ssize_t r;
    do r = read(j->evfd[0], ev, sizeof *ev); while (r < 0 && errno == EINTR);
    if (r != (ssize_t)sizeof *ev) return 0;
    if (ev->kind == MM_PD_EV_FINISHED) j->finished = 1;
    return 1;
}
void mm_pd_job_cancel(mm_pd_job *j)
{
    if (!j || j->cancel) return;
    j->cancel = 1;
    char c = 1;
    ssize_t w = write(j->cancelfd[1], &c, 1);
    (void)w;
}
void mm_pd_job_free(mm_pd_job *j)
{
    if (!j) return;
    if (j->started) {
        mm_pd_job_cancel(j);
        fcntl(j->evfd[0], F_SETFL, 0);
        mm_pd_event ev;
        while (!j->finished && mm_pd_job_poll(j, &ev)) {}
        pthread_join(j->th, NULL);
    }
    for (int i = 0; i < 2; i++) {
        if (j->evfd[i] >= 0) close(j->evfd[i]);
        if (j->cancelfd[i] >= 0) close(j->cancelfd[i]);
    }
    if (j->paths) for (int i = 0; i < j->count; i++) free(j->paths[i]);
    free(j->paths); free(j->meta); free(j->files);
    free(j);
}
