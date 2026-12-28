#define _GNU_SOURCE
#include "devdlg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define APP "MusicFire Matchbox"
enum { C_DEVICE = 1026, C_FILES = 1381, C_FILES_ALL = 1384, C_REFRESH = 1024, C_FORMAT = 1008, C_NEW = 1020,
       C_DEL = 1010, C_TREE = 1022, C_DEVFILES = 1006, C_DEV_ALL = 1057, C_SITE = 1414, C_DOWNLOAD = 1004,
       C_DONE = 1, C_PROGRESS = 1028, C_STATUS = 1027, C_REQUIRED = 1380, C_FREE = 1383, C_RATE = 1462 };
enum { ASK_NONE, ASK_DEL_FOLDER, ASK_FORMAT };
struct mm_devdlg {
    mm_dlg *d;
    const mm_pd_backend *be;
    int n;
    char **paths, **names;
    mm_pd_meta *meta;
    long long *size;
    mm_pd_dev dev[MM_PD_MAXDEV];
    int ndev, cur;
    mm_pd_node node[MM_PD_MAXNODE];
    int nnode;
    mm_pd_file *files;
    int nfiles;
    int rate_kbps[8], nrate;
    mm_pd_job *job;
    int job_kind, ask, failed;
    char title[128], text[400];
};
static void status(mm_devdlg *q, const char *s) { mm_dlg_set_text(q->d, 0, C_STATUS, s); }
static int mounted_kind(const mm_devdlg *q) { return q->be && q->be->name && !strcmp(q->be->name, "iPod"); }
#define IPOD_STATUS "iPod not detected! Mount it, then reopen this window."
#define IPOD_HELP "Player not detected!\n\nNo mounted iPod was found. Connect the iPod and open it in your file manager, " \
                    "or mount it from a terminal:\n\n    udisksctl mount -b /dev/sdX2\n\n(lsblk shows which device it is.) " \
                    "After it is mounted, retry Send to Device."
static int msg(mm_devdlg *q, const char *title, const char *text)
{
    snprintf(q->title, sizeof q->title, "%s", title);
    snprintf(q->text, sizeof q->text, "%s", text);
    return MM_DD_MESSAGE | MM_DD_REDRAW;
}
static mm_pd_dev *cur_dev(mm_devdlg *q) { return q->cur >= 0 && q->cur < q->ndev ? &q->dev[q->cur] : NULL; }
static int cur_node(mm_devdlg *q)
{
    int s = mm_dlg_tree_selected(q->d, 0, C_TREE);
    return s >= 0 && s < q->nnode ? s : q->nnode > 0 ? 0 : -1;
}
static void mb(char *b, size_t n, long long bytes, const char *fmt) { snprintf(b, n, fmt, (double)bytes / (1024.0 * 1024.0)); }
static int rate_limit(mm_devdlg *q)
{
    int s = mm_dlg_combo_sel(q->d, 0, C_RATE);
    return s >= 0 && s < q->nrate ? q->rate_kbps[s] : 0;
}
static long long required(mm_devdlg *q)
{
    mm_pd_dev *dv = cur_dev(q);
    const char *fmts = dv ? dv->be->formats(dv) : "";
    int lim = rate_limit(q);
    long long sum = 0;
    for (int i = 0; i < q->n; i++) {
        if (!mm_dlg_list_selected(q->d, 0, C_FILES, i)) continue;
        int k = 0, r = mm_pd_needs_resample(fmts, q->paths[i], q->meta[i].kbps, lim, &k);
        sum += mm_pd_size_after(q->size[i], q->meta[i].kbps, k, r);
    }
    return sum;
}
static void memory(mm_devdlg *q)
{
    char b[64];
    mb(b, sizeof b, required(q), "%.2f MB");
    mm_dlg_set_text(q->d, 0, C_REQUIRED, b);
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    long long total = 0, fr = 0;
    if (dv && nd >= 0 && !dv->be->space(dv, &q->node[q->node[nd].unit], &total, &fr)) {
        mb(b, sizeof b, fr, "%5.2fMB");
        mm_dlg_set_text(q->d, 0, C_FREE, b);
        char s[128];
        snprintf(s, sizeof s, "Memory - Total: %5.2fMB  Free: %5.2fMB",
                 (double)total / (1024.0 * 1024.0), (double)fr / (1024.0 * 1024.0));
        status(q, dv->readonly ? dv->why : s);
    } else mm_dlg_set_text(q->d, 0, C_FREE, "");
}
static void dev_files(mm_devdlg *q)
{
    mm_dlg_list_clear(q->d, 0, C_DEVFILES);
    q->nfiles = 0;
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    if (!dv || nd < 0) return;
    q->nfiles = dv->be->list(dv, &q->node[nd], q->files, MM_PD_MAXFILE);
    for (int i = 0; i < q->nfiles; i++) {
        char row[400];
        snprintf(row, sizeof row, "%s\t%.2f", q->files[i].name, (double)q->files[i].size / (1024.0 * 1024.0));
        mm_dlg_list_add(q->d, 0, C_DEVFILES, row);
    }
}
static void tree(mm_devdlg *q)
{
    mm_dlg_tree_clear(q->d, 0, C_TREE);
    q->nnode = 0;
    mm_pd_dev *dv = cur_dev(q);
    if (!dv) return;
    q->nnode = dv->be->tree(dv, q->node, MM_PD_MAXNODE);
    for (int i = 0; i < q->nnode; i++) {
        int kids = 0;
        for (int j = i + 1; j < q->nnode; j++) if (q->node[j].parent == i) kids = 1;
        mm_dlg_tree_add(q->d, 0, C_TREE, q->node[i].parent, q->node[i].label, kids);
        if (kids) mm_dlg_tree_set_expanded(q->d, 0, C_TREE, i, 1);
    }
    if (q->nnode) mm_dlg_tree_select(q->d, 0, C_TREE, 0);
}
static void rates(mm_devdlg *q)
{
    mm_dlg_combo_clear(q->d, 0, C_RATE);
    mm_pd_dev *dv = cur_dev(q);
    int max = 0, lim = dv ? dv->be->bitrate_limited(dv, &max) : 0;
    const char *lab[8];
    q->nrate = mm_pd_rate_choices(lim, max, lab, q->rate_kbps, 8);
    for (int i = 0; i < q->nrate; i++) mm_dlg_combo_add(q->d, 0, C_RATE, lab[i]);
    mm_dlg_combo_set_sel(q->d, 0, C_RATE, 0);
}
static void enables(mm_devdlg *q)
{
    mm_pd_dev *dv = cur_dev(q);
    int busy = q->job != NULL, on = dv && !busy, nd = cur_node(q);
    mm_dlg_enable(q->d, 0, C_DEVICE, !busy && q->ndev > 0);
    mm_dlg_enable(q->d, 0, C_FILES, !busy);
    mm_dlg_enable(q->d, 0, C_FILES_ALL, !busy && q->n > 0);
    mm_dlg_enable(q->d, 0, C_RATE, !busy);
    mm_dlg_enable(q->d, 0, C_TREE, on);
    mm_dlg_enable(q->d, 0, C_DEVFILES, on);
    mm_dlg_enable(q->d, 0, C_DEV_ALL, on && q->nfiles > 0);
    int rw = on && !dv->readonly;
    mm_dlg_enable(q->d, 0, C_FORMAT, rw && dv->be->format && dv->be->does_format(dv));
    mm_dlg_enable(q->d, 0, C_NEW, rw && nd >= 0);
    mm_dlg_enable(q->d, 0, C_DEL, rw && nd >= 0);
    mm_dlg_enable(q->d, 0, C_DOWNLOAD, rw && nd >= 0 && q->n > 0);
    mm_dlg_enable(q->d, 0, C_REFRESH, !busy);
    mm_dlg_set_visible(q->d, 0, C_PROGRESS, busy);
}
static void open_dev(mm_devdlg *q, int i)
{
    mm_pd_dev *dv = cur_dev(q);
    if (dv && dv->be->close) dv->be->close(dv);
    q->cur = -1;
    const char *fail = NULL;
    if (i >= 0 && i < q->ndev) {
        if (!q->dev[i].be->open(&q->dev[i])) q->cur = i;
        else if (q->dev[i].why[0]) fail = q->dev[i].why;
    }
    rates(q);
    tree(q);
    dev_files(q);
    if (q->cur >= 0) memory(q);
    else {
        mm_dlg_set_text(q->d, 0, C_FREE, "");
        status(q, fail ? fail : mounted_kind(q) ? IPOD_STATUS : "Player not detected!");
        char b[64]; mb(b, sizeof b, required(q), "%.2f MB");
        mm_dlg_set_text(q->d, 0, C_REQUIRED, b);
    }
    enables(q);
}
static void scan(mm_devdlg *q)
{
    mm_pd_dev *dv = cur_dev(q);
    if (dv && dv->be->close) dv->be->close(dv);
    q->cur = -1;
    status(q, "Inquiring the portable device status.  Please wait...");
    q->ndev = q->be ? q->be->scan(q->dev, MM_PD_MAXDEV) : 0;
    mm_dlg_combo_clear(q->d, 0, C_DEVICE);
    for (int i = 0; i < q->ndev; i++) { q->dev[i].be = q->be; mm_dlg_combo_add(q->d, 0, C_DEVICE, q->dev[i].name); }
    mm_dlg_combo_set_sel(q->d, 0, C_DEVICE, q->ndev ? 0 : -1);
    mm_dlg_set_visible(q->d, 0, C_DEVICE, q->ndev > 1);
    mm_dlg_set_visible(q->d, 0, 1025, q->ndev > 1);
    open_dev(q, q->ndev ? 0 : -1);
}
mm_devdlg *mm_devdlg_new(int iface, char *const *paths, char *const *names, const mm_pd_meta *meta, int n)
{
    const mm_pd_backend *be = mm_pd_get(iface);
    mm_dlg *d = be ? mm_dlg_new(206) : NULL;
    if (!d) return NULL;
    mm_devdlg *q = calloc(1, sizeof *q);
    if (!q) { mm_dlg_free(d); return NULL; }
    q->d = d; q->be = be; q->cur = -1;
    q->files = calloc(MM_PD_MAXFILE, sizeof *q->files);
    q->paths = calloc((size_t)n + 1, sizeof *q->paths);
    q->names = calloc((size_t)n + 1, sizeof *q->names);
    q->meta = calloc((size_t)n + 1, sizeof *q->meta);
    q->size = calloc((size_t)n + 1, sizeof *q->size);
    if (!q->files || !q->paths || !q->names || !q->meta || !q->size) { mm_devdlg_free(q); return NULL; }
    static const char *const cols[] = { "File Name", "Size (MB)" };
    static const int cw[] = { 230, 70 };
    mm_dlg_list_set_columns(d, 0, C_FILES, cols, cw, 2, 0);
    mm_dlg_list_set_columns(d, 0, C_DEVFILES, cols, cw, 2, 0);
    for (int i = 0; i < n; i++) {
        q->paths[i] = strdup(paths[i]);
        q->names[i] = strdup(names && names[i] ? names[i] : paths[i]);
        if (meta) q->meta[i] = meta[i];
        struct stat st;
        q->size[i] = stat(paths[i], &st) ? 0 : (long long)st.st_size;
        q->n = i + 1;
        if (!q->paths[i] || !q->names[i]) { mm_devdlg_free(q); return NULL; }
        char row[400];
        snprintf(row, sizeof row, "%s\t%.2f", q->names[i], (double)q->size[i] / (1024.0 * 1024.0));
        mm_dlg_list_add(d, 0, C_FILES, row);
    }
    mm_dlg_list_select_all(d, 0, C_FILES, 1);
    status(q, "Initializing the portable device manager.  Please wait...");
    scan(q);
    return q;
}
void mm_devdlg_free(mm_devdlg *q)
{
    if (!q) return;
    mm_pd_job_free(q->job);
    mm_pd_dev *dv = cur_dev(q);
    if (dv && dv->be->close) dv->be->close(dv);
    for (int i = 0; i < q->n; i++) { free(q->paths[i]); free(q->names[i]); }
    free(q->paths); free(q->names); free(q->meta); free(q->size); free(q->files);
    mm_dlg_free(q->d);
    free(q);
}
mm_dlg *mm_devdlg_dialog(mm_devdlg *q) { return q ? q->d : NULL; }
int mm_devdlg_fd(mm_devdlg *q) { return q && q->job ? mm_pd_job_fd(q->job) : -1; }
const char *mm_devdlg_title(mm_devdlg *q) { return q->title; }
const char *mm_devdlg_text(mm_devdlg *q) { return q->text; }
static int started(mm_devdlg *q, mm_pd_job *j, int kind)
{
    if (!j) return msg(q, "Operation error", "Error during operation!");
    q->job = j; q->job_kind = kind; q->failed = 0;
    mm_dlg_set_progress(q->d, 0, C_PROGRESS, 0);
    enables(q);
    return MM_DD_WATCH | MM_DD_REDRAW;
}
int mm_devdlg_opened(mm_devdlg *q)
{
    if (!q || q->ndev > 0 || !mounted_kind(q)) return 0;
    return msg(q, APP, IPOD_HELP);
}
static int download(mm_devdlg *q)
{
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    if (!dv || nd < 0) return msg(q, APP, "Player not detected!");
    if (dv->readonly) return msg(q, "Download Problem", dv->why);
    if (!q->node[nd].songs) return msg(q, "Download Problem", "Current folder doesn't support songs!");
    char **p = calloc((size_t)q->n + 1, sizeof *p);
    mm_pd_meta *m = calloc((size_t)q->n + 1, sizeof *m);
    int k = 0;
    for (int i = 0; p && m && i < q->n; i++)
        if (mm_dlg_list_selected(q->d, 0, C_FILES, i)) { p[k] = q->paths[i]; m[k] = q->meta[i]; k++; }
    int f = MM_DD_REDRAW;
    long long total = 0, fr = 0;
    if (!k) ;
    else if (!dv->be->space(dv, &q->node[q->node[nd].unit], &total, &fr) && required(q) > fr)
        f = msg(q, "Download Problem", "Not enough room in current memory\n unit for selected songs!");
    else f = started(q, mm_pd_job_download(dv, &q->node[nd], p, m, k, rate_limit(q)), MM_PD_ST_WRITE);
    free(p); free(m);
    return f;
}
static int del(mm_devdlg *q)
{
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    if (!dv || nd < 0) return MM_DD_REDRAW;
    mm_pd_file *sel = calloc((size_t)q->nfiles + 1, sizeof *sel);
    int k = 0;
    for (int i = 0; sel && i < q->nfiles; i++) if (mm_dlg_list_selected(q->d, 0, C_DEVFILES, i)) sel[k++] = q->files[i];
    int f;
    if (k) f = started(q, mm_pd_job_delete(dv, &q->node[nd], sel, k), MM_PD_ST_DELETE);
    else if (q->node[nd].parent >= 0) {
        q->ask = ASK_DEL_FOLDER;
        snprintf(q->title, sizeof q->title, "Folder Delete Warning");
        snprintf(q->text, sizeof q->text, "This will destroy the selected folder and all its files...");
        f = MM_DD_ASK | MM_DD_REDRAW;
    } else f = msg(q, APP, "You must select a file to delete!");
    free(sel);
    return f;
}
int mm_devdlg_answer(mm_devdlg *q, int ok)
{
    int ask = q->ask;
    q->ask = ASK_NONE;
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    if (!ok || !dv || nd < 0) return MM_DD_REDRAW;
    if (ask == ASK_FORMAT) return started(q, mm_pd_job_format(dv, &q->node[q->node[nd].unit]), MM_PD_ST_FORMAT);
    if (ask == ASK_DEL_FOLDER) {
        mm_pd_file f;
        memset(&f, 0, sizeof f);
        f.is_dir = 1; f.handle = q->node[nd].handle;
        snprintf(f.name, sizeof f.name, "%s", q->node[nd].label);
        return started(q, mm_pd_job_delete(dv, &q->node[nd], &f, 1), MM_PD_ST_DELETE);
    }
    return MM_DD_REDRAW;
}
int mm_devdlg_mkdir(mm_devdlg *q, const char *name)
{
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    if (!name || !*name) return MM_DD_REDRAW;
    if (dv) dv->err[0] = 0;
    if (!dv || nd < 0 || !dv->be->mkdir || dv->be->mkdir(dv, &q->node[nd], name)) {
        char t[400];
        snprintf(t, sizeof t, "Folder not created!%s%s", dv && dv->err[0] ? "\n\n" : "", dv ? dv->err : "");
        tree(q); dev_files(q); if (cur_dev(q)) memory(q); enables(q);
        return msg(q, "Create Folder Problem", t);
    }
    tree(q); dev_files(q); memory(q); enables(q);
    return MM_DD_REDRAW;
}
int mm_devdlg_event(mm_devdlg *q, int res)
{
    int pg = 0, id = 0;
    if (res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED)) mm_dlg_last_command(q->d, &pg, &id);
    if (res & MM_DLGR_CANCEL) id = C_DONE;
    else if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED | MM_DLGR_OK))) return res & MM_DLGR_REDRAW ? MM_DD_REDRAW : 0;
    if (res & MM_DLGR_OK) id = C_DONE;
    if (q->job) {
        if (id == C_DONE) { mm_pd_job_cancel(q->job); return MM_DD_REDRAW; }
        return MM_DD_REDRAW;
    }
    mm_pd_dev *dv = cur_dev(q);
    int nd = cur_node(q);
    switch (id) {
    case C_DONE: return MM_DD_CLOSE;
    case C_DEVICE:
        if (res & MM_DLGR_CHANGED) open_dev(q, mm_dlg_combo_sel(q->d, 0, C_DEVICE));
        return MM_DD_REDRAW;
    case C_REFRESH: scan(q); return MM_DD_REDRAW;
    case C_TREE: dev_files(q); memory(q); enables(q); return MM_DD_REDRAW;
    case C_FILES: case C_RATE: memory(q); enables(q); return MM_DD_REDRAW;
    case C_FILES_ALL: mm_dlg_list_select_all(q->d, 0, C_FILES, 1); memory(q); return MM_DD_REDRAW;
    case C_DEV_ALL: mm_dlg_list_select_all(q->d, 0, C_DEVFILES, 1); return MM_DD_REDRAW;
    case C_DOWNLOAD: return download(q);
    case C_DEL: return del(q);
    case C_NEW:
        if (!dv || nd < 0 || !q->node[nd].subfolders || !dv->be->mkdir)
            return msg(q, "Create Folder Problem", "Current folder doesn't support subfolders!");
        return MM_DD_NEW_FOLDER;
    case C_FORMAT:
        if (!dv || nd < 0) return MM_DD_REDRAW;
        q->ask = ASK_FORMAT;
        snprintf(q->title, sizeof q->title, "Format Warning");
        snprintf(q->text, sizeof q->text, "This will destroy all files in the selected storage unit...");
        return MM_DD_ASK | MM_DD_REDRAW;
    }
    return MM_DD_REDRAW;
}
int mm_devdlg_poll(mm_devdlg *q)
{
    if (!q || !q->job) return MM_DD_DONE;
    mm_pd_event ev;
    int f = 0;
    while (mm_pd_job_poll(q->job, &ev)) {
        char b[400];
        switch (ev.kind) {
        case MM_PD_EV_STATUS:
            if (ev.state == MM_PD_ST_RESAMPLE) snprintf(b, sizeof b, "Resampling... %s", ev.name);
            else if (ev.state == MM_PD_ST_WRITE) snprintf(b, sizeof b, "Writing... %s", ev.name);
            else if (ev.state == MM_PD_ST_DELETE) snprintf(b, sizeof b, "Deleting files...");
            else snprintf(b, sizeof b, "Formatting...");
            status(q, b);
            mm_dlg_set_progress(q->d, 0, C_PROGRESS, 0);
            f |= MM_DD_REDRAW;
            break;
        case MM_PD_EV_PROGRESS: case MM_PD_EV_FILE_DONE:
            mm_dlg_set_progress(q->d, 0, C_PROGRESS, ev.pct * 10);
            f |= MM_DD_REDRAW;
            break;
        case MM_PD_EV_ERROR: q->failed++; break;
        case MM_PD_EV_FINISHED: {
            int rc = ev.rc;
            mm_pd_job_free(q->job);
            q->job = NULL;
            int nd = cur_node(q);
            tree(q);
            if (nd >= 0 && nd < q->nnode) mm_dlg_tree_select(q->d, 0, C_TREE, nd);
            dev_files(q);
            if (cur_dev(q)) memory(q);
            enables(q);
            f |= MM_DD_DONE | MM_DD_REDRAW;
            mm_pd_dev *dv = cur_dev(q);
            if (rc < 0 || q->failed) {
                char t[400];
                snprintf(t, sizeof t, "Error during operation!%s%s", dv && dv->err[0] ? "\n\n" : "", dv ? dv->err : "");
                f |= msg(q, "Operation error", t);
            }
            return f;
        }
        }
    }
    return f;
}
