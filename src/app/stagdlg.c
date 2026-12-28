#define _GNU_SOURCE
#include "stagdlg.h"
#include "mbsched.h"
#include "http.h"
#include "json.h"
#include "tags.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>
enum { ID_GROUP = 9201, ID_MATCH = 9202, ID_LOOKUP = 9203, ID_LIST = 9204, ID_ALL = 9205, ID_CLEAR = 9206, ID_STATUS = 9208 };
#define MAX_TRIES 8
#define MAX_WAIT_S 900
#define CANDIDATES MM_ST_CANDIDATES
typedef struct {
    int state; char why[240];
    mm_st_release *rel; int nrel; int fresh;
    double *score; int **assign; int *order; int nord; int chosen;
    mm_st_change *ch; int nch;
} grp;
typedef struct { char *url, *body; size_t n; } cached;
struct mm_stagdlg {
    mm_dlg *d;
    mm_st_file *f; int n;
    mm_st_group *g; int ng; grp *gr;
    char base[512];
    mm_stag_writer w; void *u;
    pthread_t thr; pthread_mutex_t mx; pthread_cond_t cv; int run, started, efd;
    int *queue; int nq, running;
    cached *cache; int ncache;
    int cur;
    char msg[1200];
};
static void post(mm_stagdlg *q) { uint64_t one = 1; if (write(q->efd, &one, sizeof one) < 0) {} }
static void set_state(mm_stagdlg *q, int g, int st, const char *why)
{
    pthread_mutex_lock(&q->mx);
    q->gr[g].state = st;
    snprintf(q->gr[g].why, sizeof q->gr[g].why, "%s", why ? why : "");
    pthread_mutex_unlock(&q->mx);
    post(q);
}
static int stopping(void *u) { mm_stagdlg *q = u; pthread_mutex_lock(&q->mx); int r = !q->run; pthread_mutex_unlock(&q->mx); return r; }
static int fetch(mm_stagdlg *q, int g, const char *url, char **body, size_t *bn, char *why, size_t wn)
{
    for (int i = 0; i < q->ncache; i++) if (!strcmp(q->cache[i].url, url)) { *body = q->cache[i].body; *bn = q->cache[i].n; return 0; }
    time_t t0 = time(NULL);
    for (int attempt = 1, busy = 0;;) {
        mm_http_resp r;
        long left = MAX_WAIT_S - (long)(time(NULL) - t0);
        int cls = mm_mbs_get(url, "application/json", 8u << 20, (int)(left > 0 ? left : 0), stopping, q, &r);
        int ov = cls == MM_MBS_TEMP && mm_mbs_is_overload(&r);
        if (cls == MM_MBS_OK) {
            mm_json *j = r.body ? mm_json_parse(r.body, r.n) : NULL;
            int okj = j && j->type == MM_JOBJ;
            mm_json_free(j);
            if (!okj) { mm_mbs_unusable(); mm_http_resp_free(&r); snprintf(why, wn, "MusicBrainz's answer is not the data asked for"); return -1; }
            cached *nc = realloc(q->cache, (size_t)(q->ncache + 1) * sizeof *nc);
            if (nc) {
                q->cache = nc;
                nc[q->ncache].url = strdup(url); nc[q->ncache].body = r.body; nc[q->ncache].n = r.n;
                if (nc[q->ncache].url) { r.body = NULL; *body = nc[q->ncache].body; *bn = nc[q->ncache].n; q->ncache++; mm_http_resp_free(&r); return 0; }
            }
            mm_http_resp_free(&r);
            snprintf(why, wn, "out of memory");
            return -1;
        }
        int st = r.status;
        mm_http_resp_free(&r);
        if (cls == MM_MBS_NOTFOUND) return 1;
        if (cls == MM_MBS_CANCELLED) return -2;
        char prob[200];
        mm_mbs_last_problem(prob, sizeof prob);
        if (cls == MM_MBS_BAD || cls == MM_MBS_REFUSED) { snprintf(why, wn, "MusicBrainz refused the request (%s)", prob); (void)st; return -1; }
        if (cls == MM_MBS_BLOCKED) { snprintf(why, wn, "MusicBrainz was not asked: %s", prob); return -1; }
        double hold = mm_mbs_hold_left();
        if (cls == MM_MBS_HELD) {
            char hw[200]; int asked = 0;
            int hk = mm_mbs_hold_reason(hw, sizeof hw, &asked);
            snprintf(why, wn, "%.150s; %s about %.0f minutes", hw[0] ? hw : "an earlier failure",
                     hk == MM_MBS_TEMP && asked ? "MusicBrainz asked to wait" : "the next try is in", hold / 60 + 0.5);
            return -1;
        }
        char w[300];
        if (ov) {
            if (++busy >= MM_MBS_OVERLOAD_TRIES || (long)(time(NULL) - t0) + hold > MAX_WAIT_S) {
                snprintf(why, wn, "MusicBrainz stayed overloaded (%d refusals in %ld s); try again later", busy, (long)(time(NULL) - t0));
                return -1;
            }
            snprintf(w, sizeof w, "MusicBrainz is overloaded right now (not a limit on you); trying again in about %.0f s", hold < 1 ? 1.0 : hold + 0.5);
            set_state(q, g, MM_STG_ASKING, w);
            continue;
        }
        const char *what = cls == MM_MBS_UNREACHED ? "MusicBrainz could not be reached" : "MusicBrainz is busy or failing";
        if (attempt >= MAX_TRIES || (long)(time(NULL) - t0) + hold > MAX_WAIT_S) {
            snprintf(why, wn, "%s (%s)", what, prob);
            return -1;
        }
        snprintf(w, sizeof w, "%s (%.160s); trying again in about %.0f s (attempt %d of %d)", what, prob, hold + 0.5, attempt + 1, MAX_TRIES);
        set_state(q, g, MM_STG_ASKING, w);
        attempt++;
    }
}
typedef struct { mm_stagdlg *q; int g; char *why; size_t wn; } fetch_ctx;
static int fetch_cb(void *u, const char *url, char **body, size_t *n)
{
    fetch_ctx *c = u;
    return fetch(c->q, c->g, url, body, n, c->why, c->wn);
}
static void lookup(mm_stagdlg *q, int g)
{
    const mm_st_group *G = &q->g[g];
    char url[4400], why[240] = "", ids[8][40];
    char *b; size_t bn;
    set_state(q, g, MM_STG_ASKING, "Asking MusicBrainz...");
    fetch_ctx fc = { q, g, why, sizeof why };
    int nid = mm_st_find_releases(q->base, G, q->f, fetch_cb, &fc, ids, CANDIDATES);
    int r = 0;
    if (nid < 0) { set_state(q, g, nid == -2 ? MM_STG_WAIT : MM_STG_FAILED, why); return; }
    if (!nid) { set_state(q, g, MM_STG_NONE, "MusicBrainz knows no album like this"); return; }
    mm_st_release *rel = calloc((size_t)nid, sizeof *rel);
    int nrel = 0;
    for (int i = 0; rel && i < nid; i++) {
        char p[200];
        snprintf(p, sizeof p, "Reading release %d of %d...", i + 1, nid);
        set_state(q, g, MM_STG_ASKING, p);
        mm_st_release_url(q->base, ids[i], url, sizeof url);
        r = fetch(q, g, url, &b, &bn, why, sizeof why);
        if (r == -2) break;
        if (r) continue;
        mm_json *j = mm_json_parse(b, bn);
        if (!mm_st_parse_release(j, &rel[nrel])) nrel++;
        mm_json_free(j);
    }
    if (r == -2 || !nrel) {
        for (int i = 0; i < nrel; i++) mm_st_release_free(&rel[i]);
        free(rel);
        set_state(q, g, r == -2 ? MM_STG_WAIT : r < 0 ? MM_STG_FAILED : MM_STG_NONE, r < 0 && r != -2 ? why : "MusicBrainz knows no album like this");
        return;
    }
    pthread_mutex_lock(&q->mx);
    q->gr[g].rel = rel; q->gr[g].nrel = nrel; q->gr[g].fresh = 1;
    q->gr[g].state = MM_STG_FOUND; q->gr[g].why[0] = 0;
    pthread_mutex_unlock(&q->mx);
    post(q);
}
static void *worker(void *a)
{
    mm_stagdlg *q = a;
    pthread_mutex_lock(&q->mx);
    while (q->run) {
        if (!q->nq) { pthread_cond_wait(&q->cv, &q->mx); continue; }
        int g = q->queue[0];
        memmove(q->queue, q->queue + 1, (size_t)--q->nq * sizeof *q->queue);
        q->running = 1;
        pthread_mutex_unlock(&q->mx);
        lookup(q, g);
        pthread_mutex_lock(&q->mx);
        q->running = 0;
    }
    pthread_mutex_unlock(&q->mx);
    return NULL;
}
static void enqueue(mm_stagdlg *q, int g)
{
    pthread_mutex_lock(&q->mx);
    int there = 0;
    for (int i = 0; i < q->nq; i++) there |= q->queue[i] == g;
    if (!there) { q->queue[q->nq++] = g; q->gr[g].state = MM_STG_WAIT; snprintf(q->gr[g].why, sizeof q->gr[g].why, "Waiting to ask MusicBrainz"); }
    pthread_cond_signal(&q->cv);
    pthread_mutex_unlock(&q->mx);
}
int mm_stag_write(const char *path, const mm_st_file *v, unsigned fields, int id3v1, int id3v2, char *err, size_t errn)
{
    if (access(path, F_OK)) { snprintf(err, errn, "the file is no longer there"); return -1; }
    if (access(path, W_OK)) { snprintf(err, errn, "the file is read-only"); return -1; }
    mm_fileinfo fi;
    if (mm_tags_read(path, &fi)) { snprintf(err, errn, "its tags cannot be read"); return -1; }
    mm_tag t = fi.t;
    unsigned ch = 0;
    if (fields & (1u << MM_STF_TITLE)) { snprintf(t.title, sizeof t.title, "%s", v->title); ch |= MM_TF_TITLE; }
    if (fields & (1u << MM_STF_ARTIST)) { snprintf(t.artist, sizeof t.artist, "%s", v->artist); ch |= MM_TF_ARTIST; }
    if (fields & (1u << MM_STF_ALBUM)) { snprintf(t.album, sizeof t.album, "%s", v->album); ch |= MM_TF_ALBUM; }
    if (fields & (1u << MM_STF_GENRE)) { snprintf(t.genre, sizeof t.genre, "%s", v->genre); ch |= MM_TF_GENRE; }
    if (fields & (1u << MM_STF_TRACK)) { t.track = v->track; ch |= MM_TF_TRACK; }
    if (fields & (1u << MM_STF_YEAR)) { t.year = v->year; ch |= MM_TF_YEAR; }
    mm_tagfmt fmt = mm_tag_format(path);
    unsigned sup = mm_tag_fields_supported(fmt);
    if (!(ch & sup)) { snprintf(err, errn, "%s files cannot hold these fields", mm_tagfmt_name(fmt)); return -1; }
    ch &= sup;
    mm_tagx x;
    memset(&x, 0, sizeof x);
    return mm_tags_update(path, &t, ch, &x, 0, id3v1 || !id3v2, id3v2, err, errn) ? -1 : 0;
}
static void free_match(grp *G)
{
    for (int i = 0; G->assign && i < G->nord; i++) free(G->assign[i]);
    free(G->assign); free(G->score); free(G->order); free(G->ch);
    G->assign = NULL; G->score = NULL; G->order = NULL; G->ch = NULL; G->nord = G->nch = 0;
}
static void make_changes(mm_stagdlg *q, int g)
{
    grp *G = &q->gr[g];
    free(G->ch); G->ch = NULL; G->nch = 0;
    if (G->chosen < 0 || G->chosen >= G->nord) return;
    int i = G->order[G->chosen];
    G->nch = mm_st_changes(q->f, &q->g[g], &G->rel[i], G->assign[i], G->score[i], &G->ch);
}
static void take_result(mm_stagdlg *q, int g)
{
    grp *G = &q->gr[g];
    free_match(G);
    G->score = calloc((size_t)G->nrel + 1, sizeof *G->score);
    G->assign = calloc((size_t)G->nrel + 1, sizeof *G->assign);
    G->order = calloc((size_t)G->nrel + 1, sizeof *G->order);
    if (!G->score || !G->assign || !G->order) { free_match(G); return; }
    G->nord = G->nrel;
    for (int i = 0; i < G->nrel; i++) {
        G->assign[i] = calloc((size_t)q->g[g].nf + 1, sizeof **G->assign);
        G->score[i] = G->assign[i] ? mm_st_match(q->f, &q->g[g], &G->rel[i], G->assign[i]) : 0;
        G->order[i] = i;
    }
    for (int i = 1; i < G->nord; i++)
        for (int k = i; k > 0 && G->score[G->order[k]] > G->score[G->order[k - 1]]; k--) { int t = G->order[k]; G->order[k] = G->order[k - 1]; G->order[k - 1] = t; }
    G->chosen = 0;
    make_changes(q, g);
}
static const char *base_name(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static void show_list(mm_stagdlg *q)
{
    mm_dlg_list_clear(q->d, 0, ID_LIST);
    grp *G = q->ng ? &q->gr[q->cur] : NULL;
    for (int i = 0; G && i < G->nch; i++) {
        mm_st_change *c = &G->ch[i];
        char row[1000];
        snprintf(row, sizeof row, "%.300s\t%s\t%.255s -> %.255s", base_name(q->f[c->file].path), mm_st_field_name(c->field),
                 c->missing ? "(empty)" : c->cur, c->val);
        mm_dlg_list_add(q->d, 0, ID_LIST, row);
        mm_dlg_list_set_checked(q->d, 0, ID_LIST, i, c->check);
    }
}
static void show_matches(mm_stagdlg *q)
{
    mm_dlg_combo_clear(q->d, 0, ID_MATCH);
    grp *G = q->ng ? &q->gr[q->cur] : NULL;
    for (int i = 0; G && i < G->nord; i++) {
        const mm_st_release *r = &G->rel[G->order[i]];
        char e[600], yr[16] = "";
        if (r->year) snprintf(yr, sizeof yr, "%d, ", r->year);
        snprintf(e, sizeof e, "%s - %s (%s%d tracks%s%s) - %d%%", r->artist, r->title, yr, r->nt, r->country[0] ? ", " : "", r->country,
                 (int)(G->score[G->order[i]] * 100 + 0.5));
        mm_dlg_combo_add(q->d, 0, ID_MATCH, e);
    }
    if (G && G->nord) mm_dlg_combo_set_sel(q->d, 0, ID_MATCH, G->chosen);
}
static void show_groups(mm_stagdlg *q)
{
    int sel = q->cur;
    mm_dlg_combo_clear(q->d, 0, ID_GROUP);
    pthread_mutex_lock(&q->mx);
    for (int g = 0; g < q->ng; g++) {
        static const char *const st[] = { "waiting", "looking up", "", "no match", "failed" };
        char e[600];
        const grp *G = &q->gr[g];
        if (G->state == MM_STG_FOUND && G->nord) snprintf(e, sizeof e, "%s - %d%%%s", q->g[g].label, (int)(G->score[G->order[G->chosen]] * 100 + 0.5),
                                                          G->score[G->order[G->chosen]] < MM_ST_SURE ? " (not sure)" : "");
        else snprintf(e, sizeof e, "%s - %s", q->g[g].label, st[G->state]);
        mm_dlg_combo_add(q->d, 0, ID_GROUP, e);
    }
    pthread_mutex_unlock(&q->mx);
    mm_dlg_combo_set_sel(q->d, 0, ID_GROUP, sel);
}
static void show_status(mm_stagdlg *q)
{
    char s[1200];
    int done = 0, failed = 0, busy;
    pthread_mutex_lock(&q->mx);
    for (int g = 0; g < q->ng; g++) { done += q->gr[g].state >= MM_STG_FOUND; failed += q->gr[g].state == MM_STG_FAILED; }
    busy = q->nq || q->running;
    const grp *G = q->ng ? &q->gr[q->cur] : NULL;
    char why[240] = "";
    if (G) snprintf(why, sizeof why, "%s", G->why);
    int st = G ? G->state : MM_STG_NONE;
    double sc = G && st == MM_STG_FOUND && G->nord ? G->score[G->order[G->chosen]] : 0;
    pthread_mutex_unlock(&q->mx);
    int k = snprintf(s, sizeof s, "%d of %d album%s looked up on MusicBrainz%s.", done, q->ng, q->ng == 1 ? "" : "s", busy ? "; still asking" : "");
    if (failed) k += snprintf(s + k, sizeof s - (size_t)k, " %d could not be looked up; nothing of %s was changed (Look Up tries again).", failed, failed == 1 ? "it" : "them");
    if (st == MM_STG_FOUND && sc < MM_ST_SURE)
        k += snprintf(s + k, sizeof s - (size_t)k, "\nThis match is not sure: nothing is checked; check what is right, or choose another match.");
    if (why[0]) snprintf(s + k, sizeof s - (size_t)k, "\nThis album: %s.", why);
    mm_dlg_set_text(q->d, 0, ID_STATUS, s);
}
static void show_all(mm_stagdlg *q) { show_groups(q); show_matches(q); show_list(q); show_status(q); }
mm_stagdlg *mm_stagdlg_new(const mm_st_file *f, int n, const char *base, mm_stag_writer w, void *u)
{
    mm_dlg *d = mm_dlg_new(9200);
    if (!d) return NULL;
    mm_stagdlg *q = calloc(1, sizeof *q);
    if (!q) { mm_dlg_free(d); return NULL; }
    q->d = d; q->w = w; q->u = u; q->efd = -1;
    snprintf(q->base, sizeof q->base, "%s", base);
    pthread_mutex_init(&q->mx, NULL);
    pthread_cond_init(&q->cv, NULL);
    q->f = calloc((size_t)n + 1, sizeof *q->f);
    if (!q->f) { mm_stagdlg_free(q); return NULL; }
    memcpy(q->f, f, (size_t)n * sizeof *f);
    q->n = n;
    q->ng = mm_st_group_files(q->f, n, &q->g);
    q->gr = calloc((size_t)q->ng + 1, sizeof *q->gr);
    q->queue = calloc((size_t)q->ng + 1, sizeof *q->queue);
    q->efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (!q->gr || !q->queue || q->efd < 0) { mm_stagdlg_free(q); return NULL; }
    static const char *const cols[4] = { "", "Track", "Field", "Change" };
    static const int widths[4] = { 20, 190, 60, 400 };
    mm_dlg_list_set_columns(d, 0, ID_LIST, cols, widths, 4, 1);
    q->run = 1;
    if (pthread_create(&q->thr, NULL, worker, q)) { q->run = 0; mm_stagdlg_free(q); return NULL; }
    q->started = 1;
    for (int g = 0; g < q->ng; g++) enqueue(q, g);
    show_all(q);
    return q;
}
void mm_stagdlg_free(mm_stagdlg *q)
{
    if (!q) return;
    if (q->started) {
        pthread_mutex_lock(&q->mx); q->run = 0; pthread_cond_broadcast(&q->cv); pthread_mutex_unlock(&q->mx);
        pthread_join(q->thr, NULL);
    }
    for (int g = 0; q->gr && g < q->ng; g++) {
        free_match(&q->gr[g]);
        for (int i = 0; i < q->gr[g].nrel; i++) mm_st_release_free(&q->gr[g].rel[i]);
        free(q->gr[g].rel);
    }
    for (int i = 0; i < q->ncache; i++) { free(q->cache[i].url); free(q->cache[i].body); }
    free(q->cache);
    mm_st_groups_free(q->g, q->ng);
    free(q->gr); free(q->queue); free(q->f);
    if (q->efd >= 0) close(q->efd);
    mm_dlg_free(q->d);
    pthread_mutex_destroy(&q->mx); pthread_cond_destroy(&q->cv);
    free(q);
}
mm_dlg *mm_stagdlg_dialog(mm_stagdlg *q) { return q ? q->d : NULL; }
int mm_stagdlg_fd(mm_stagdlg *q) { return q ? q->efd : -1; }
const char *mm_stagdlg_message(const mm_stagdlg *q) { return q->msg; }
int mm_stagdlg_poll(mm_stagdlg *q)
{
    uint64_t v;
    if (read(q->efd, &v, sizeof v) < 0) {}
    for (int g = 0; g < q->ng; g++) {
        pthread_mutex_lock(&q->mx);
        int fresh = q->gr[g].fresh;
        q->gr[g].fresh = 0;
        pthread_mutex_unlock(&q->mx);
        if (fresh) take_result(q, g);
    }
    show_all(q);
    return MM_STG_REDRAW;
}
static void read_checks(mm_stagdlg *q)
{
    grp *G = q->ng ? &q->gr[q->cur] : NULL;
    for (int i = 0; G && i < G->nch && i < mm_dlg_list_count(q->d, 0, ID_LIST); i++) G->ch[i].check = mm_dlg_list_checked(q->d, 0, ID_LIST, i);
}
static int apply(mm_stagdlg *q)
{
    read_checks(q);
    int wrote = 0, failed = 0, any = 0;
    size_t k = 0;
    q->msg[0] = 0;
    for (int fi = 0; fi < q->n; fi++) {
        mm_st_file v = q->f[fi];
        unsigned fields = 0;
        for (int g = 0; g < q->ng; g++) {
            grp *G = &q->gr[g];
            for (int i = 0; i < G->nch; i++) {
                mm_st_change *c = &G->ch[i];
                if (c->file != fi || !c->check) continue;
                switch (c->field) {
                case MM_STF_TITLE: snprintf(v.title, sizeof v.title, "%s", c->val); break;
                case MM_STF_ARTIST: snprintf(v.artist, sizeof v.artist, "%s", c->val); break;
                case MM_STF_ALBUM: snprintf(v.album, sizeof v.album, "%s", c->val); break;
                case MM_STF_TRACK: v.track = atoi(c->val); break;
                case MM_STF_YEAR: v.year = atoi(c->val); break;
                case MM_STF_GENRE: snprintf(v.genre, sizeof v.genre, "%.63s", c->val); break;
                }
                fields |= 1u << c->field;
            }
        }
        if (!fields) continue;
        any = 1;
        char err[300] = "";
        if (q->w && !q->w(q->u, v.path, &v, fields, err, sizeof err)) { q->f[fi] = v; wrote++; }
        else {
            failed++;
            if (k < sizeof q->msg - 200) k += (size_t)snprintf(q->msg + k, sizeof q->msg - k, "%s%s: %s", k ? "\n" : "", base_name(v.path), err[0] ? err : "not written");
        }
    }
    for (int g = 0; g < q->ng; g++) {
        grp *G = &q->gr[g];
        if (!G->nord) continue;
        int chosen = G->chosen;
        for (int i = 0; i < G->nord; i++) G->score[i] = mm_st_match(q->f, &q->g[g], &G->rel[i], G->assign[i]);
        G->chosen = chosen;
        make_changes(q, g);
    }
    show_all(q);
    char head[200];
    if (!any) snprintf(head, sizeof head, "Nothing is checked: nothing was written.");
    else if (!failed) snprintf(head, sizeof head, "The tags of %d file%s were written.", wrote, wrote == 1 ? "" : "s");
    else snprintf(head, sizeof head, "%d file%s written, %d not (their tags are as they were):", wrote, wrote == 1 ? "" : "s", failed);
    char all[1400];
    snprintf(all, sizeof all, "%s%s%s", head, q->msg[0] ? "\n" : "", q->msg);
    snprintf(q->msg, sizeof q->msg, "%.1199s", all);
    return MM_STG_MESSAGE | MM_STG_REDRAW;
}
int mm_stagdlg_event(mm_stagdlg *q, int res)
{
    q->msg[0] = 0;
    if (res & MM_DLGR_CANCEL) return MM_STG_CLOSE;
    if (res & MM_DLGR_OK) return apply(q);
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return res & MM_DLGR_REDRAW ? MM_STG_REDRAW : 0;
    int pg, id;
    mm_dlg_last_command(q->d, &pg, &id);
    if (id == ID_LIST) { read_checks(q); return MM_STG_REDRAW; }
    if (id == ID_GROUP) {
        read_checks(q);
        int s = mm_dlg_combo_sel(q->d, 0, ID_GROUP);
        if (s >= 0 && s < q->ng && s != q->cur) { q->cur = s; show_all(q); }
        return MM_STG_REDRAW;
    }
    if (id == ID_MATCH && q->ng) {
        grp *G = &q->gr[q->cur];
        int s = mm_dlg_combo_sel(q->d, 0, ID_MATCH);
        if (s >= 0 && s < G->nord && s != G->chosen) { G->chosen = s; make_changes(q, q->cur); show_all(q); }
        return MM_STG_REDRAW;
    }
    if ((id == ID_ALL || id == ID_CLEAR) && q->ng) {
        grp *G = &q->gr[q->cur];
        for (int i = 0; i < G->nch; i++) G->ch[i].check = id == ID_ALL;
        show_list(q);
        return MM_STG_REDRAW;
    }
    if (id == ID_LOOKUP && q->ng) {
        pthread_mutex_lock(&q->mx);
        int busy = q->gr[q->cur].state == MM_STG_ASKING || q->gr[q->cur].state == MM_STG_WAIT;
        pthread_mutex_unlock(&q->mx);
        if (!busy) enqueue(q, q->cur);
        show_all(q);
        return MM_STG_REDRAW;
    }
    return MM_STG_REDRAW;
}
