#define _GNU_SOURCE
#include "portdev.h"
#include "pd_sys.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <gpod/itdb.h>
#include <limits.h>
#include <mntent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
typedef struct {
    Itdb_iTunesDB *db;
    char dbpath[PATH_MAX];
    struct stat dbst;
    GPtrArray *copied;
    GPtrArray *doomed;
    int dirty, backed_up;
} ipod;
static void gerr(char *b, size_t n, const char *what, GError *e)
{
    snprintf(b, n, "%s (%s).", what, e && e->message ? e->message : "unknown error");
}
static int apple_below(const char *fsname, char *why, size_t n)
{
    int vid = 0, pid = 0, fw = 0;
    int bus = mm_pd_sys_blockdev(fsname, &vid, &pid, &fw);
    if (bus == 1) {
        if (vid == 0x05ac) return 1;
        snprintf(why, n, "not an iPod: the disk is USB device %04x:%04x", vid, pid);
        return 0;
    }
    if (bus == 2) {
        if (fw == 0x000a27) return 1;
        snprintf(why, n, "not an iPod: FireWire vendor %06x", fw);
        return 0;
    }
    snprintf(why, n, "%.150s is not a USB or FireWire disk, so it could not be confirmed as an iPod", fsname);
    return -1;
}
static int generation_writable(const Itdb_IpodInfo *i)
{
    if (!i) return 0;
    switch (i->ipod_generation) {
    case ITDB_IPOD_GENERATION_FIRST: case ITDB_IPOD_GENERATION_SECOND: case ITDB_IPOD_GENERATION_THIRD:
    case ITDB_IPOD_GENERATION_FOURTH: case ITDB_IPOD_GENERATION_PHOTO:
    case ITDB_IPOD_GENERATION_MINI_1: case ITDB_IPOD_GENERATION_MINI_2:
    case ITDB_IPOD_GENERATION_SHUFFLE_1: case ITDB_IPOD_GENERATION_SHUFFLE_2:
    case ITDB_IPOD_GENERATION_NANO_1: case ITDB_IPOD_GENERATION_NANO_2:
    case ITDB_IPOD_GENERATION_VIDEO_1: case ITDB_IPOD_GENERATION_VIDEO_2:
        return 1;
    default:
        return 0;
    }
}
static int same_file(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino && a->st_size == b->st_size &&
           a->st_mtim.tv_sec == b->st_mtim.tv_sec && a->st_mtim.tv_nsec == b->st_mtim.tv_nsec;
}
static int ipod_scan(mm_pd_dev *out, int max)
{
    FILE *f = setmntent("/proc/self/mounts", "r");
    if (!f) return 0;
    int n = 0;
    dev_t sdev[MM_PD_MAXDEV]; ino_t sino[MM_PD_MAXDEV];
    struct mntent *e;
    while (n < max && n < MM_PD_MAXDEV && (e = getmntent(f))) {
        gchar *dbp = itdb_get_itunesdb_path(e->mnt_dir);
        if (!dbp) continue;
        g_free(dbp);
        struct stat st;
        if (stat(e->mnt_dir, &st)) continue;
        int dup = 0;
        for (int i = 0; i < n; i++) if (sdev[i] == st.st_dev && sino[i] == st.st_ino) dup = 1;
        if (dup) continue;
        sdev[n] = st.st_dev; sino[n] = st.st_ino;
        mm_pd_dev *d = &out[n];
        memset(d, 0, sizeof *d);
        snprintf(d->id, sizeof d->id, "%s", e->mnt_dir);
        snprintf(d->src, sizeof d->src, "%s", e->mnt_fsname);
        Itdb_iTunesDB *it = itdb_parse(e->mnt_dir, NULL);
        Itdb_Playlist *mpl = it ? itdb_playlist_mpl(it) : NULL;
        snprintf(d->name, sizeof d->name, "%s", mpl && mpl->name && *mpl->name ? mpl->name : "iPod");
        if (it) itdb_free(it);
        n++;
    }
    endmntent(f);
    return n;
}
static int journal_add(mm_pd_dev *d, ipod *s, const char *file);
static void journal_work_off(mm_pd_dev *d, ipod *s);
static void ipod_free(ipod *s)
{
    if (!s) return;
    if (s->db) itdb_free(s->db);
    if (s->copied) g_ptr_array_free(s->copied, TRUE);
    if (s->doomed) g_ptr_array_free(s->doomed, TRUE);
    free(s);
}
static int reload(mm_pd_dev *d, ipod *s)
{
    if (s->db) itdb_free(s->db);
    s->db = NULL;
    s->dirty = 0;
    if (stat(s->dbpath, &s->dbst)) memset(&s->dbst, 0, sizeof s->dbst);
    GError *err = NULL;
    s->db = itdb_parse(d->id, &err);
    if (!s->db) gerr(d->err, sizeof d->err, "The iPod's database could not be read", err);
    if (err) g_error_free(err);
    return s->db ? 0 : -1;
}
static int ipod_open(mm_pd_dev *d)
{
    const char *fsname = d->src;
    d->why[0] = d->err[0] = 0;
    d->readonly = 0;
    ipod *s = calloc(1, sizeof *s);
    if (!s) return -1;
    gchar *dbp = itdb_get_itunesdb_path(d->id);
    if (!dbp) { free(s); snprintf(d->why, sizeof d->why, "The iPod's database is not there any more."); return -1; }
    snprintf(s->dbpath, sizeof s->dbpath, "%s", dbp);
    g_free(dbp);
    s->copied = g_ptr_array_new_with_free_func(g_free);
    s->doomed = g_ptr_array_new_with_free_func(g_free);
    if (reload(d, s)) {
        snprintf(d->why, sizeof d->why, "%.220s Nothing on it was changed.", d->err);
        ipod_free(s);
        return -1;
    }
    d->h = s;
    struct statvfs vf;
    gchar *itunes = itdb_get_itunes_dir(d->id), *music = itdb_get_music_dir(d->id);
    const Itdb_IpodInfo *info = s->db->device ? itdb_device_get_ipod_info(s->db->device) : NULL;
    char why[256] = "";
    if (!statvfs(d->id, &vf) && (vf.f_flag & ST_RDONLY)) snprintf(why, sizeof why, "the iPod is mounted read-only");
    else if (!itunes || access(itunes, W_OK) || !music || access(music, W_OK))
        snprintf(why, sizeof why, "no permission to write to the iPod's folders");
    else if (apple_below(fsname, why, sizeof why) != 1) ;
    else if (!info || info->ipod_generation == ITDB_IPOD_GENERATION_UNKNOWN)
        snprintf(why, sizeof why, "the iPod model is not known (iPod_Control/Device/SysInfo)");
    else if (!generation_writable(info))
        snprintf(why, sizeof why, "this iPod (%s) needs a database checksum, which is not supported",
                 itdb_info_get_ipod_generation_string(info->ipod_generation));
    g_free(itunes); g_free(music);
    if (why[0]) { d->readonly = 1; snprintf(d->why, sizeof d->why, "Read-only: %.230s.", why); }
    else journal_work_off(d, s);
    return 0;
}
static void ipod_close(mm_pd_dev *d)
{
    ipod_free(d->h);
    d->h = NULL;
}
static const char *ipod_formats(const mm_pd_dev *d) { (void)d; return "mp3,wav"; }
static int ipod_limited(const mm_pd_dev *d, int *k) { (void)d; (void)k; return 0; }
static int ipod_does_format(const mm_pd_dev *d) { (void)d; return 0; }
static Itdb_iTunesDB *db_of(mm_pd_dev *d) { ipod *s = d->h; return s ? s->db : NULL; }
static Itdb_Playlist *pl_of(Itdb_iTunesDB *db, const mm_pd_node *n)
{
    Itdb_Playlist *p = n && db ? g_list_nth_data(db->playlists, (guint)n->handle) : NULL;
    if (!p) return NULL;
    if (itdb_playlist_is_mpl(p)) return n->parent < 0 ? p : NULL;
    return n->parent >= 0 && p->name && !strcmp(p->name, n->label) ? p : NULL;
}
static int ipod_tree(mm_pd_dev *d, mm_pd_node *out, int max)
{
    Itdb_iTunesDB *db = db_of(d);
    if (!db || max < 1) return 0;
    int n = 0, i = 0;
    for (GList *l = db->playlists; l && !n; l = l->next, i++) {
        Itdb_Playlist *p = l->data;
        if (!itdb_playlist_is_mpl(p)) continue;
        mm_pd_node *r = &out[0];
        memset(r, 0, sizeof *r);
        snprintf(r->label, sizeof r->label, "%s", p->name && *p->name ? p->name : "iPod");
        r->parent = -1; r->unit = 0; r->songs = 1; r->subfolders = 1; r->handle = i;
        n = 1;
    }
    if (!n) return 0;
    i = 0;
    for (GList *l = db->playlists; l && n < max; l = l->next, i++) {
        Itdb_Playlist *p = l->data;
        if (itdb_playlist_is_mpl(p) || itdb_playlist_is_podcasts(p) || p->is_spl) continue;
        mm_pd_node *c = &out[n++];
        memset(c, 0, sizeof *c);
        snprintf(c->label, sizeof c->label, "%s", p->name ? p->name : "");
        c->parent = 0; c->unit = 0; c->songs = 1; c->subfolders = 0; c->handle = i;
    }
    return n;
}
static void track_label(const Itdb_Track *t, char *b, size_t n)
{
    if (t->title && *t->title) snprintf(b, n, "%s", t->title);
    else if (t->ipod_path) { const char *s = strrchr(t->ipod_path, ':'); snprintf(b, n, "%s", s ? s + 1 : t->ipod_path); }
    else snprintf(b, n, "?");
}
static int ipod_list(mm_pd_dev *d, const mm_pd_node *nd, mm_pd_file *out, int max)
{
    Itdb_Playlist *p = pl_of(db_of(d), nd);
    if (!p) return 0;
    int n = 0;
    for (GList *l = p->members; l && n < max; l = l->next) {
        Itdb_Track *t = l->data;
        mm_pd_file *f = &out[n];
        memset(f, 0, sizeof *f);
        track_label(t, f->name, sizeof f->name);
        f->size = t->size;
        f->handle = n++;
    }
    return n;
}
static int ipod_space(mm_pd_dev *d, const mm_pd_node *u, long long *total, long long *fr)
{
    (void)u;
    struct statvfs s;
    if (statvfs(d->id, &s)) return -1;
    *total = (long long)s.f_blocks * (long long)s.f_frsize;
    *fr = (long long)s.f_bavail * (long long)s.f_frsize;
    return 0;
}
static int may_write(mm_pd_dev *d, ipod *s)
{
    if (!s || !s->db) { snprintf(d->err, sizeof d->err, "The iPod is not open."); return 0; }
    if (d->readonly) { snprintf(d->err, sizeof d->err, "%s", d->why); return 0; }
    struct stat now;
    if (stat(s->dbpath, &now)) {
        snprintf(d->err, sizeof d->err, "The iPod is gone (%s).", strerror(errno));
        return 0;
    }
    if (!same_file(&now, &s->dbst)) {
        snprintf(d->err, sizeof d->err, "Another program changed the iPod's database; nothing was changed. Refresh to read it again.");
        return 0;
    }
    return 1;
}
static gchar *dup_or_null(const char *s) { return s && *s ? g_strdup(s) : NULL; }
static int copy_new(const char *src, const char *dst, long long size, const volatile int *cancel,
                    mm_pd_progress cb, void *u, char *err, size_t en)
{
    int in = open(src, O_RDONLY | O_CLOEXEC), out, rc = -1;
    char buf[65536];
    long long done = 0;
    if (in < 0) { snprintf(err, en, "%.200s: %s", src, strerror(errno)); return -1; }
    out = open(dst, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (out < 0) { snprintf(err, en, "Could not create a file on the iPod (%s).", strerror(errno)); close(in); return -1; }
    for (;;) {
        if (cancel && *cancel) { rc = 1; break; }
        ssize_t r = read(in, buf, sizeof buf);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { snprintf(err, en, "%.200s: %s", src, strerror(errno)); break; }
        if (r == 0) {
            if (fsync(out)) snprintf(err, en, "Writing to the iPod failed (%s).", strerror(errno));
            else rc = 0;
            break;
        }
        ssize_t o = 0;
        while (o < r) {
            ssize_t w = write(out, buf + o, (size_t)(r - o));
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) break;
            o += w;
        }
        if (o < r) { snprintf(err, en, "Writing to the iPod failed (%s).", errno ? strerror(errno) : "no space"); break; }
        done += r;
        if (cb) cb(u, done, size);
    }
    close(in);
    if (close(out) && rc == 0) { snprintf(err, en, "Writing to the iPod failed (%s).", strerror(errno)); rc = -1; }
    if (rc) unlink(dst);
    return rc;
}
static int ipod_download(mm_pd_dev *d, const mm_pd_node *nd, const char *src, const mm_pd_meta *m,
                         const volatile int *cancel, mm_pd_progress cb, void *u)
{
    ipod *s = d->h;
    if (!may_write(d, s)) return -1;
    Itdb_iTunesDB *db = s->db;
    Itdb_Playlist *mpl = itdb_playlist_mpl(db), *p = pl_of(db, nd);
    if (!mpl || !p) { snprintf(d->err, sizeof d->err, "The playlist is not there any more (Refresh)."); return -1; }
    if (cancel && *cancel) return -1;
    struct stat st;
    if (stat(src, &st)) { snprintf(d->err, sizeof d->err, "%.200s: %s", src, strerror(errno)); return -1; }
    const char *dot = strrchr(src, '.');
    int wav = dot && !strcasecmp(dot, ".wav");
    Itdb_Track *t = itdb_track_new();
    t->title = dup_or_null(m->title);
    if (!t->title) { const char *b = strrchr(src, '/'); t->title = g_strdup(b ? b + 1 : src); }
    t->artist = dup_or_null(m->artist);
    t->album = dup_or_null(m->album);
    t->genre = dup_or_null(m->genre);
    t->filetype = g_strdup(wav ? "WAV audio file" : "MPEG audio file");
    t->track_nr = m->track; t->year = m->year;
    t->tracklen = m->secs * 1000; t->bitrate = m->kbps;
    t->size = (guint32)st.st_size;
    t->mediatype = ITDB_MEDIATYPE_AUDIO;
    t->time_added = t->time_modified = time(NULL);
    itdb_track_add(db, t, -1);
    GError *err = NULL;
    gchar *dst = itdb_cp_get_dest_filename(t, NULL, src, &err);
    if (!dst) {
        gerr(d->err, sizeof d->err, "No place for the song on the iPod", err);
        if (err) g_error_free(err);
        itdb_track_remove(t);
        return -1;
    }
    if (journal_add(d, s, dst)) {
        snprintf(d->err, sizeof d->err, "The transfer journal could not be written on this computer; nothing was sent.");
        itdb_track_remove(t); g_free(dst);
        return -1;
    }
    int rc = copy_new(src, dst, st.st_size, cancel, cb, u, d->err, sizeof d->err);
    if (rc == 0 && !itdb_cp_finalize(t, NULL, dst, &err)) {
        gerr(d->err, sizeof d->err, "The song could not be entered", err);
        if (err) g_error_free(err);
        unlink(dst);
        rc = -1;
    }
    if (rc) { itdb_track_remove(t); g_free(dst); return -1; }
    g_ptr_array_add(s->copied, dst);
    itdb_playlist_add_track(mpl, t, -1);
    if (p != mpl) itdb_playlist_add_track(p, t, -1);
    s->dirty = 1;
    return 0;
}
static int ipod_remove(mm_pd_dev *d, const mm_pd_node *nd, const mm_pd_file *f)
{
    ipod *s = d->h;
    if (!may_write(d, s)) return -1;
    Itdb_Playlist *p = pl_of(s->db, nd);
    if (!p) { snprintf(d->err, sizeof d->err, "The playlist is not there any more; nothing was deleted (Refresh)."); return -1; }
    if (f->is_dir) {
        if (itdb_playlist_is_mpl(p)) return -1;
        itdb_playlist_remove(p);
        s->dirty = 1;
        return 0;
    }
    Itdb_Track *t = g_list_nth_data(p->members, (guint)f->handle);
    char lab[256] = "";
    if (t) track_label(t, lab, sizeof lab);
    if (!t || strcmp(lab, f->name) || (long long)t->size != f->size) {
        snprintf(d->err, sizeof d->err, "\"%.150s\" is not where it was; nothing was deleted (Refresh).", f->name);
        return -1;
    }
    if (!itdb_playlist_is_mpl(p)) { itdb_playlist_remove_track(p, t); s->dirty = 1; return 0; }
    gchar *path = itdb_filename_on_ipod(t);
    for (GList *l = s->db->playlists; l; l = l->next)
        if (itdb_playlist_contains_track(l->data, t)) itdb_playlist_remove_track(l->data, t);
    itdb_track_remove(t);
    if (path) g_ptr_array_add(s->doomed, path);
    s->dirty = 1;
    return 0;
}
static void state_dir(mm_pd_dev *d, ipod *s, char *dir, size_t n)
{
    const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    char name[160];
    size_t k = 0;
    gchar *guid = s->db && s->db->device ? itdb_device_get_sysinfo(s->db->device, "FirewireGuid") : NULL;
    char key[200];
    snprintf(key, sizeof key, "%.120s%s%.40s", d->name, guid ? "-" : "", guid ? guid : "");
    g_free(guid);
    for (const char *c = key; *c && k + 1 < sizeof name; c++) name[k++] = (*c == '/' || *c == '.' || (unsigned char)*c < 32) ? '_' : *c;
    name[k] = 0;
    if (!k) snprintf(name, sizeof name, "iPod");
    if (x && *x) snprintf(dir, n, "%.1000s/mfmb/ipod-backup/%s", x, name);
    else snprintf(dir, n, "%.900s/.local/share/mfmb/ipod-backup/%s", h ? h : ".", name);
    for (char *c = dir + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(dir, 0700); *c = '/'; }
    mkdir(dir, 0700);
}
static void journal_path(mm_pd_dev *d, ipod *s, char *p, size_t n)
{
    char dir[PATH_MAX];
    state_dir(d, s, dir, sizeof dir);
    snprintf(p, n, "%.4000s/pending", dir);
}
static int journal_add(mm_pd_dev *d, ipod *s, const char *file)
{
    char p[PATH_MAX];
    size_t ml = strlen(d->id);
    if (strncmp(file, d->id, ml) || file[ml] != '/') return -1;
    journal_path(d, s, p, sizeof p);
    int fd = open(p, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    char line[PATH_MAX + 2];
    int l = snprintf(line, sizeof line, "%s\n", file + ml);
    int ok = write(fd, line, (size_t)l) == l && !fsync(fd);
    close(fd);
    return ok ? 0 : -1;
}
static void reconcile(ipod *s, GPtrArray *list);
static void journal_work_off(mm_pd_dev *d, ipod *s)
{
    char p[PATH_MAX];
    journal_path(d, s, p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return;
    GPtrArray *l = g_ptr_array_new_with_free_func(g_free);
    char line[PATH_MAX];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        if (line[0] != '/' || strstr(line, "/../") || strstr(line, "/./")) continue;
        g_ptr_array_add(l, g_strconcat(d->id, line, NULL));
    }
    fclose(f);
    reconcile(s, l);
    g_ptr_array_free(l, TRUE);
    unlink(p);
}
static void journal_clear(mm_pd_dev *d, ipod *s)
{
    char p[PATH_MAX];
    journal_path(d, s, p, sizeof p);
    unlink(p);
}
static int backup(mm_pd_dev *d, ipod *s)
{
    char dir[PATH_MAX], p[PATH_MAX + 300];
    state_dir(d, s, dir, sizeof dir);
    char stamp[32];
    time_t now = time(NULL);
    struct tm tm;
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime_r(&now, &tm));
    char err[256];
    int rc = -1;
    for (int i = 0; i < 100 && rc; i++) {
        snprintf(p, sizeof p, i ? "%s/iTunesDB-%s-%d" : "%s/iTunesDB-%s", dir, stamp, i);
        rc = copy_new(s->dbpath, p, 0, NULL, NULL, NULL, err, sizeof err);
        if (rc && errno != EEXIST) break;
    }
    if (rc) { snprintf(d->err, sizeof d->err, "The iPod's database could not be backed up to %.150s; nothing was written.", dir); return -1; }
    s->backed_up = 1;
    DIR *dd = opendir(dir);
    if (!dd) return 0;
    char *names[256]; int n = 0;
    struct dirent *e;
    while ((e = readdir(dd)) && n < 256) if (!strncmp(e->d_name, "iTunesDB-", 9)) names[n++] = strdup(e->d_name);
    closedir(dd);
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++)
        if (names[i] && names[j] && strcmp(names[i], names[j]) > 0) { char *t = names[i]; names[i] = names[j]; names[j] = t; }
    for (int i = 0; i < n; i++) { if (names[i] && i < n - 5) { snprintf(p, sizeof p, "%s/%s", dir, names[i]); unlink(p); } free(names[i]); }
    return 0;
}
static void reconcile(ipod *s, GPtrArray *list)
{
    if (!s->db) { g_ptr_array_set_size(list, 0); return; }
    GHashTable *named = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (GList *l = s->db->tracks; l; l = l->next) {
        gchar *fp = itdb_filename_on_ipod(l->data);
        char r[PATH_MAX];
        if (fp && realpath(fp, r)) g_hash_table_add(named, g_strdup(r));
        g_free(fp);
    }
    for (guint i = 0; i < list->len; i++) {
        char r[PATH_MAX];
        if (realpath(g_ptr_array_index(list, i), r) && !g_hash_table_contains(named, r)) unlink(r);
    }
    g_hash_table_destroy(named);
    g_ptr_array_set_size(list, 0);
}
static int ipod_commit(mm_pd_dev *d)
{
    ipod *s = d->h;
    if (!s || !s->db) return -1;
    if (!s->dirty) return 0;
    int rc = 0;
    struct stat now;
    if (d->readonly) { snprintf(d->err, sizeof d->err, "%s", d->why); rc = -1; }
    else if (stat(s->dbpath, &now)) {
        snprintf(d->err, sizeof d->err, "The iPod is gone (%s); its database was not written. Plug it in again and open it: the songs copied now will be taken back.", strerror(errno));
        rc = -1;
    } else if (!same_file(&now, &s->dbst)) {
        snprintf(d->err, sizeof d->err, "Another program changed the iPod's database; the changes made now were not written.");
        rc = -1;
    } else if (!s->backed_up && backup(d, s)) rc = -1;
    else {
        GError *err = NULL;
        if (!itdb_write(s->db, &err)) { gerr(d->err, sizeof d->err, "The iPod's database could not be written", err); rc = -1; }
        if (err) g_error_free(err);
    }
    char keep[256];
    snprintf(keep, sizeof keep, "%s", d->err);
    int readable = !reload(d, s);
    if (!readable) rc = -1;
    if (rc && keep[0]) snprintf(d->err, sizeof d->err, "%s", keep);
    reconcile(s, s->copied);
    reconcile(s, s->doomed);
    if (readable) journal_clear(d, s);
    int fd = open(d->id, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) { syncfs(fd); close(fd); }
    return rc;
}
static int ipod_mkdir(mm_pd_dev *d, const mm_pd_node *nd, const char *name)
{
    (void)nd;
    ipod *s = d->h;
    if (!name || !*name || !may_write(d, s)) return -1;
    Itdb_Playlist *p = itdb_playlist_new(name, FALSE);
    if (!p) return -1;
    itdb_playlist_add(s->db, p, -1);
    s->dirty = 1;
    return ipod_commit(d);
}
const mm_pd_backend mm_pd_ipod = {
    "iPod", ipod_scan, ipod_open, ipod_close, ipod_formats, ipod_limited, ipod_does_format,
    ipod_tree, ipod_list, ipod_space, ipod_download, ipod_remove, ipod_mkdir, NULL, ipod_commit
};
