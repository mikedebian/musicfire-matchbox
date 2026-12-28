#define _GNU_SOURCE
#include "cdmon.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
struct mm_cdmon {
    char dev[256];
    mm_disc_state state;
    int have_state;
    mm_cd_disc disc;
    int have_disc, gen;
    char status[256];
    int cddb_on;
    mm_cddb_cfg cddb;
    pthread_t th; int th_live;
    pthread_mutex_t mu;
    int pipe[2];
    int busy, force_cddb, stage_ready, req_gen;
    mm_cd_disc wdisc;
    int wrc, wstage;
    char werr[256];
};
mm_cdmon *mm_cdmon_new(void)
{
    mm_cdmon *m = calloc(1, sizeof *m);
    pthread_mutex_init(&m->mu, NULL);
    if (pipe2(m->pipe, O_NONBLOCK | O_CLOEXEC)) m->pipe[0] = m->pipe[1] = -1;
    mm_cddb_defaults(&m->cddb);
    snprintf(m->status, sizeof m->status, "Ready.");
    return m;
}
static void join(mm_cdmon *m)
{
    if (m->th_live) { pthread_join(m->th, NULL); m->th_live = 0; }
}
void mm_cdmon_free(mm_cdmon *m)
{
    if (!m) return;
    join(m);
    if (m->pipe[0] >= 0) { close(m->pipe[0]); close(m->pipe[1]); }
    pthread_mutex_destroy(&m->mu);
    free(m);
}
const char *mm_cdmon_device(const mm_cdmon *m) { return m->dev; }
const mm_cd_disc *mm_cdmon_disc(const mm_cdmon *m) { return m->have_disc ? &m->disc : NULL; }
int mm_cdmon_generation(const mm_cdmon *m) { return m->gen; }
const char *mm_cdmon_status(const mm_cdmon *m) { return m->status; }
int mm_cdmon_fd(const mm_cdmon *m) { return m->pipe[0]; }
void mm_cdmon_set_cddb(mm_cdmon *m, int enabled, const mm_cddb_cfg *cfg)
{
    m->cddb_on = enabled;
    if (cfg) m->cddb = *cfg;
}
static void post(mm_cdmon *m, int stage, const mm_cd_disc *d, int rc, const char *err)
{
    pthread_mutex_lock(&m->mu);
    m->wdisc = *d; m->wrc = rc; m->wstage = stage;
    snprintf(m->werr, sizeof m->werr, "%s", err ? err : "");
    m->stage_ready = 1;
    pthread_mutex_unlock(&m->mu);
    char b = 1;
    ssize_t w = write(m->pipe[1], &b, 1);
    (void)w;
}
static void *scan(void *u)
{
    mm_cdmon *m = u;
    static mm_cd_disc d;
    char err[256] = "";
    int rc = mm_cd_read_toc(m->dev, &d, err, sizeof err);
    if (rc) { post(m, 1, &d, rc, err); return NULL; }
    post(m, 1, &d, 0, "");
    int cached = mm_cddb_cache_load(&d) == 0;
    if (!cached && (m->cddb_on || m->force_cddb)) {
        post(m, 1, &d, 0, "Accessing cddb...");
        int r = mm_cddb_lookup(&m->cddb, &d, err, sizeof err);
        if (r < 0) { post(m, 2, &d, 0, d.have_cdtext ? "" : err); return NULL; }
        if (r > 0 && !d.have_cdtext) { post(m, 2, &d, 0, "CDDB Lookup failed"); return NULL; }
    } else if (cached && m->force_cddb) {
        int r = mm_cddb_lookup(&m->cddb, &d, err, sizeof err);
        if (r < 0) { post(m, 2, &d, 0, err); return NULL; }
    }
    post(m, 2, &d, 0, "");
    return NULL;
}
static void start_scan(mm_cdmon *m, int force)
{
    join(m);
    m->force_cddb = force;
    m->busy = 1;
    snprintf(m->status, sizeof m->status, "Scanning Drive Data...");
    if (pthread_create(&m->th, NULL, scan, m) == 0) m->th_live = 1;
    else m->busy = 0;
}
void mm_cdmon_set_device(mm_cdmon *m, const char *dev)
{
    if (!dev) dev = "";
    if (!strcmp(m->dev, dev)) return;
    join(m);
    snprintf(m->dev, sizeof m->dev, "%s", dev);
    m->have_state = 0;
    if (m->have_disc) { m->have_disc = 0; m->gen++; }
    mm_cdmon_poll(m);
}
static int file_dev(const char *d) { return strncmp(d, "/dev/", 5) != 0; }
int mm_cdmon_poll(mm_cdmon *m)
{
    if (m->busy) return 0;
    mm_disc_state s;
    if (!m->dev[0]) s = MM_DISC_NO_DRIVE;
    else if (file_dev(m->dev)) s = access(m->dev, R_OK) ? MM_DISC_NO_DRIVE : MM_DISC_AUDIO;
    else {
        if (m->have_state && m->state == MM_DISC_AUDIO && mm_cd_disc_ready(m->dev)) return 0;
        s = mm_cd_state(m->dev);
    }
    if (m->have_state && s == m->state) return 0;
    int was = m->have_state ? (int)m->state : -1;
    m->state = s; m->have_state = 1;
    if (s == MM_DISC_AUDIO) {
        if (was != MM_DISC_AUDIO) start_scan(m, 0);
        return 1;
    }
    if (m->have_disc) { m->have_disc = 0; m->gen++; }
    switch (s) {
    case MM_DISC_NO_DRIVE: snprintf(m->status, sizeof m->status, m->dev[0] ? "%.200s: no such drive" : "No CD drive selected.", m->dev); break;
    case MM_DISC_NO_ACCESS: snprintf(m->status, sizeof m->status, "%.200s: permission denied", m->dev); break;
    case MM_DISC_EMPTY: snprintf(m->status, sizeof m->status, "CD-ROM Drive is empty"); break;
    case MM_DISC_NOT_READY: snprintf(m->status, sizeof m->status, "Reading CD-ROM Data..."); m->have_state = 0; break;
    case MM_DISC_DATA: snprintf(m->status, sizeof m->status, "Data CD detected..."); break;
    default: snprintf(m->status, sizeof m->status, "No Audio CD in drive."); break;
    }
    return 1;
}
void mm_cdmon_rescan(mm_cdmon *m, int force_cddb)
{
    if (m->busy) return;
    if (m->state != MM_DISC_AUDIO) { m->have_state = 0; mm_cdmon_poll(m); return; }
    start_scan(m, force_cddb);
}
int mm_cdmon_collect(mm_cdmon *m)
{
    char b[64];
    while (read(m->pipe[0], b, sizeof b) > 0) {}
    pthread_mutex_lock(&m->mu);
    int ready = m->stage_ready, stage = m->wstage, rc = m->wrc;
    mm_cd_disc d = m->wdisc;
    char err[256]; snprintf(err, sizeof err, "%s", m->werr);
    m->stage_ready = 0;
    pthread_mutex_unlock(&m->mu);
    if (!ready) return 0;
    if (rc) {
        m->busy = 0; join(m);
        if (m->have_disc) { m->have_disc = 0; m->gen++; }
        snprintf(m->status, sizeof m->status, "%s", err);
        if (rc > 0) m->have_state = 0;
        return 1;
    }
    mm_cd_default_names(&d);
    int newdisc = !m->have_disc || m->disc.discid != d.discid || m->disc.ntracks != d.ntracks;
    m->disc = d; m->have_disc = 1;
    if (newdisc) m->gen++;
    if (stage == 2) {
        m->busy = 0; join(m);
        snprintf(m->status, sizeof m->status, "%s", err[0] ? err : "Ready.");
    } else {
        snprintf(m->status, sizeof m->status, "%s", err[0] ? err : "Accessing local CD info...");
    }
    return 1;
}
static void save_local(mm_cdmon *m)
{
    mm_cd_disc *d = &m->disc;
    size_t cap = 16384, k = 0;
    char *b = malloc(cap);
    k += (size_t)snprintf(b + k, cap - k, "# xmcd\n#\n# Track frame offsets:\n");
    for (int i = 0; i < d->ntracks && k < cap; i++) k += (size_t)snprintf(b + k, cap - k, "#\t%d\n", d->t[i].lsn + 150);
    if (k < cap) k += (size_t)snprintf(b + k, cap - k, "#\n# Disc length: %d seconds\n#\nDISCID=%08x\nDTITLE=%s / %s\nDYEAR=%d\nDGENRE=%s\n",
                                       (d->leadout + 150) / 75, d->discid, d->artist, d->album, d->year > 0 ? d->year : 0, d->genre);
    for (int i = 0; i < d->ntracks && k < cap; i++) k += (size_t)snprintf(b + k, cap - k, "TTITLE%d=%s\n", i, d->t[i].title);
    if (k < cap) snprintf(b + k, cap - k, "EXTD=\nPLAYORDER=\n");
    mm_cddb_cache_save(d, b);
    free(b);
}
void mm_cdmon_rename(mm_cdmon *m, int track, const char *title)
{
    if (!m->have_disc || track < 0 || track >= m->disc.ntracks || !title[0]) return;
    snprintf(m->disc.t[track].title, sizeof m->disc.t[track].title, "%s", title);
    save_local(m);
}
