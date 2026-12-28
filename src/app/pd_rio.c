#define _GNU_SOURCE
#include "portdev.h"
#include "pd_sys.h"
#include <rio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RIO_VID 0x045a
static const int rio_pids[] = { 0x5001, 0x5002, 0x5003, 0x5005, 0x5006, 0x5007, 0x5008, 0x5009,
                                0x500d, 0x500e, 0x500f, 0x503f, 0x5010, 0x5202, 0x5220 };
#define NPIDS ((int)(sizeof rio_pids / sizeof rio_pids[0]))
static const char *rio_model(int pid, int *type)
{
    switch (pid) {
    case 0x5001: *type = RIO600; return "Rio 600 Digital Music Player";
    case 0x5003: *type = PSAPLAY; return "nike psa[play digital audio player";
    default: return NULL;
    }
}
static int rio_scan(mm_pd_dev *out, int max)
{
    mm_pd_usbdev u[16];
    int n = mm_pd_sys_usb(RIO_VID, rio_pids, NPIDS, u, 16), k = 0;
    for (int i = 0; i < n && k < max; i++) {
        int type = 0;
        const char *m = rio_model(u[i].pid, &type);
        if (!m) continue;
        mm_pd_dev *d = &out[k++];
        memset(d, 0, sizeof *d);
        snprintf(d->name, sizeof d->name, "%s", m);
        snprintf(d->id, sizeof d->id, "%d %d %s", i, type, u[i].node);
        if (!u[i].access)
            snprintf(d->why, sizeof d->why, "No permission to use the %s (%s): install contrib/udev/70-portable-players.rules (README).",
                     u[i].pid == 0x5001 ? "Rio 600" : "psa[play", u[i].node);
    }
    return k;
}
static int rio_open(mm_pd_dev *d)
{
    int num = -1, type = -1;
    char node[64] = "";
    d->readonly = 0;
    if (d->why[0]) return -1;
    if (sscanf(d->id, "%d %d %63s", &num, &type, node) < 2) return -1;
    rios_t *r = calloc(1, sizeof *r);
    if (!r) return -1;
    if (open_rio(r, num, 0, 1) != 0) {
        free(r);
        snprintf(d->why, sizeof d->why, "The %s could not be opened: another program may be using it, or it was unplugged.",
                 type == RIO600 ? "Rio 600" : "psa[play");
        return -1;
    }
    if (return_type_rio(r) != type) {
        close_rio(r); free(r);
        snprintf(d->why, sizeof d->why, "The player found is not the one listed: Refresh.");
        return -1;
    }
    d->h = r;
    return 0;
}
static void rio_close(mm_pd_dev *d)
{
    if (d->h) { close_rio(d->h); free(d->h); }
    d->h = NULL;
}
static const char *rio_formats(const mm_pd_dev *d) { (void)d; return "mp3"; }
static int rio_limited(const mm_pd_dev *d, int *k) { (void)d; (void)k; return 0; }
static int rio_does_format(const mm_pd_dev *d) { (void)d; return 1; }
static int rio_tree(mm_pd_dev *d, mm_pd_node *out, int max)
{
    rios_t *r = d->h;
    if (!r) return 0;
    int units = r->info.total_memory_units, n = 0;
    if (units < 1) units = 1;
    for (int i = 0; i < units && i < MAX_MEM_UNITS && n < max; i++) {
        mm_pd_node *u = &out[n];
        memset(u, 0, sizeof *u);
        const char *nm = r->info.memory[i].name;
        if (nm[0]) snprintf(u->label, sizeof u->label, "%.31s", nm);
        else snprintf(u->label, sizeof u->label, i ? "External" : "Internal");
        u->parent = -1; u->unit = n; u->songs = 1; u->subfolders = 0; u->handle = i;
        n++;
    }
    return n;
}
static void file_label(const flist_rio_t *f, char *b, size_t n) { snprintf(b, n, "%.63s", f->title[0] ? f->title : f->name); }
static int rio_list(mm_pd_dev *d, const mm_pd_node *nd, mm_pd_file *out, int max)
{
    rios_t *r = d->h;
    flist_rio_t *fl = NULL;
    if (!r || return_flist_rio(r, (u_int8_t)nd->handle, RIO_FILETYPE_ALL, &fl) != 0) return 0;
    int n = 0;
    for (flist_rio_t *f = fl; f && n < max; f = f->next) {
        mm_pd_file *o = &out[n++];
        memset(o, 0, sizeof *o);
        file_label(f, o->name, sizeof o->name);
        o->size = f->size;
        o->handle = (int)f->num;
    }
    free_flist_rio(fl);
    return n;
}
static int rio_space(mm_pd_dev *d, const mm_pd_node *u, long long *total, long long *fr)
{
    rios_t *r = d->h;
    if (!r) return -1;
    int t = return_total_mem_rio(r, (u_int8_t)u->handle), f = return_free_mem_rio(r, (u_int8_t)u->handle);
    if (t < 0 || f < 0) return -1;
    *total = (long long)t * 1024; *fr = (long long)f * 1024;
    return 0;
}
struct prog { rios_t *r; const volatile int *cancel; mm_pd_progress cb; void *u; };
static void rio_progress(int x, int X, void *p)
{
    struct prog *g = p;
    if (g->cancel && *g->cancel) g->r->abort = 1;
    if (g->cb) g->cb(g->u, x, X);
}
static void no_format(const char *s, char *out, size_t n)
{
    size_t o = 0;
    for (; s && *s && o + 3 < n && o < 62; s++) {
        if (*s == '%') { out[o++] = '%'; out[o++] = '%'; }
        else out[o++] = *s;
    }
    out[o] = 0;
}
static int rio_download(mm_pd_dev *d, const mm_pd_node *nd, const char *src, const mm_pd_meta *m,
                        const volatile int *cancel, mm_pd_progress cb, void *u)
{
    rios_t *r = d->h;
    if (!r || (cancel && *cancel)) return -1;
    char a[130], t[130], al[130], path[1400];
    no_format(m->artist, a, sizeof a); no_format(m->title, t, sizeof t); no_format(m->album, al, sizeof al);
    snprintf(path, sizeof path, "%s", src);
    struct prog g = { r, cancel, cb, u };
    set_progress_rio(r, rio_progress, &g);
    int rc = add_song_rio(r, (u_int8_t)nd->handle, path, a[0] ? a : NULL, t[0] ? t : NULL, al[0] ? al : NULL);
    set_progress_rio(r, NULL, NULL);
    if (rc && !(cancel && *cancel))
        snprintf(d->err, sizeof d->err, "The transfer to the player failed (error %d): was it unplugged, or is it full?", rc);
    return rc == 0 ? 0 : -1;
}
static int rio_remove(mm_pd_dev *d, const mm_pd_node *nd, const mm_pd_file *f)
{
    rios_t *r = d->h;
    if (!r || f->is_dir) return -1;
    flist_rio_t *fl = NULL;
    int found = 0;
    if (return_flist_rio(r, (u_int8_t)nd->handle, RIO_FILETYPE_ALL, &fl) == 0)
        for (flist_rio_t *e = fl; e; e = e->next) {
            char lab[256];
            file_label(e, lab, sizeof lab);
            if ((int)e->num == f->handle && !strcmp(lab, f->name) && (long long)e->size == f->size) found++;
        }
    free_flist_rio(fl);
    if (found != 1) {
        snprintf(d->err, sizeof d->err, "\"%.150s\" is not where it was on the player; nothing was deleted (Refresh).", f->name);
        return -1;
    }
    if (delete_file_rio(r, (u_int8_t)nd->handle, (u_int32_t)f->handle) != 0) {
        snprintf(d->err, sizeof d->err, "The player did not delete \"%.150s\".", f->name);
        return -1;
    }
    return 0;
}
static int rio_format(mm_pd_dev *d, const mm_pd_node *unit)
{
    rios_t *r = d->h;
    if (r && format_mem_rio(r, (u_int8_t)unit->handle) == 0) return 0;
    snprintf(d->err, sizeof d->err, "The player's memory could not be formatted.");
    return -1;
}
static int rio_commit(mm_pd_dev *d)
{
    if (d->h && update_info_rio(d->h) == 0) return 0;
    snprintf(d->err, sizeof d->err, "The player's contents could not be read back.");
    return -1;
}
const mm_pd_backend mm_pd_rio = {
    "Rio", rio_scan, rio_open, rio_close, rio_formats, rio_limited, rio_does_format,
    rio_tree, rio_list, rio_space, rio_download, rio_remove, NULL, rio_format, rio_commit
};
