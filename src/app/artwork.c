#define _GNU_SOURCE
#include "artwork.h"
#include "artcache.h"
#include "http.h"
#include "json.h"
#include "mbz.h"
#include "mbsched.h"
#include "../gfx/image.h"
#include "../version.h"
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/log.h>
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static mm_art_cfg g_cfg;
static pthread_t g_thr;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static int g_efd = -1, g_run;
static struct { int kind; unsigned id; char path[2048]; mm_cd_disc disc; } g_req;
static unsigned g_next_id;
static mm_art_result g_res; static int g_have_res;
static char g_ua[400]; static unsigned g_ua_hash;
static mm_art_stats g_stats;
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
void mm_art_make_user_agent(const char *contact, char *out, size_t n) { mm_mbs_make_user_agent(contact, out, n); }
void mm_art_set_contact(const char *contact)
{
    pthread_mutex_lock(&g_mx);
    mm_art_make_user_agent(contact, g_ua, sizeof g_ua);
    g_ua_hash = mm_ac_hash(g_ua);
    mm_mbs_set_user_agent(g_ua);
    pthread_mutex_unlock(&g_mx);
}
void mm_art_defaults(mm_art_cfg *c)
{
    memset(c, 0, sizeof *c);
    c->online = 1;
    snprintf(c->mb_url, sizeof c->mb_url, "https://musicbrainz.org/ws/2");
    snprintf(c->caa_url, sizeof c->caa_url, "https://coverartarchive.org");
    const char *x = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(c->cache_dir, sizeof c->cache_dir, "%.900s/mfmb/artwork", x);
    else snprintf(c->cache_dir, sizeof c->cache_dir, "%.900s/.cache/mfmb/artwork", h ? h : ".");
    c->timeout_s = 20;
    c->max_px = 600;
    c->rate_ms = 1100;
    c->settle_ms = 1000;
}
static int decode_pic(const void *data, size_t n, mm_canvas *out)
{
    mm_canvas c;
    if (mm_image_decode(data, n, &c)) return -1;
    int m = g_cfg.max_px > 0 ? g_cfg.max_px : 600;
    if (c.w > m || c.h > m) {
        int w = c.w >= c.h ? m : (int)((long long)c.w * m / c.h), h = c.h >= c.w ? m : (int)((long long)c.h * m / c.w);
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        mm_canvas s;
        if (!mm_canvas_scale(&c, w, h, &s)) { mm_canvas_free(&c); c = s; }
    }
    *out = c;
    return 0;
}
static int load_pic(const char *path, mm_canvas *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (40 << 20)) { fclose(f); return -1; }
    unsigned char *b = malloc((size_t)n);
    int r = -1;
    if (b && fread(b, 1, (size_t)n, f) == (size_t)n) r = decode_pic(b, (size_t)n, out);
    free(b);
    fclose(f);
    return r;
}
typedef struct {
    char album[256], album_artist[256], artist[256], mb_release[40], mb_group[40];
    int tracks;
} fmeta;
static const char *meta(AVFormatContext *fc, const char *const *keys)
{
    for (int k = 0; keys[k]; k++) {
        AVDictionaryEntry *e = av_dict_get(fc->metadata, keys[k], NULL, 0);
        if (e && e->value[0]) return e->value;
        for (unsigned s = 0; s < fc->nb_streams; s++) {
            e = av_dict_get(fc->streams[s]->metadata, keys[k], NULL, 0);
            if (e && e->value[0]) return e->value;
        }
    }
    return NULL;
}
static int probe_file(const char *path, fmeta *m, mm_canvas *pic, int *have_pic)
{
    memset(m, 0, sizeof *m);
    *have_pic = 0;
    AVFormatContext *fc = NULL;
    if (avformat_open_input(&fc, path, NULL, NULL) < 0) return -1;
    avformat_find_stream_info(fc, NULL);
    static const char *const k_album[] = { "album", NULL };
    static const char *const k_aa[] = { "album_artist", "albumartist", "album artist", "ALBUMARTIST", NULL };
    static const char *const k_artist[] = { "artist", NULL };
    static const char *const k_rel[] = { "MUSICBRAINZ_ALBUMID", "MusicBrainz Album Id", "MusicBrainz/Album Id", NULL };
    static const char *const k_rg[] = { "MUSICBRAINZ_RELEASEGROUPID", "MusicBrainz Release Group Id", "MusicBrainz/Release Group Id", NULL };
    static const char *const k_tt[] = { "TRACKTOTAL", "TOTALTRACKS", NULL };
    static const char *const k_tr[] = { "track", NULL };
    const char *v;
    if ((v = meta(fc, k_album))) snprintf(m->album, sizeof m->album, "%s", v);
    if ((v = meta(fc, k_aa))) snprintf(m->album_artist, sizeof m->album_artist, "%s", v);
    if ((v = meta(fc, k_artist))) snprintf(m->artist, sizeof m->artist, "%s", v);
    if ((v = meta(fc, k_rel)) && mm_mb_is_id(v)) snprintf(m->mb_release, sizeof m->mb_release, "%s", v);
    if ((v = meta(fc, k_rg)) && mm_mb_is_id(v)) snprintf(m->mb_group, sizeof m->mb_group, "%s", v);
    if ((v = meta(fc, k_tt))) m->tracks = atoi(v);
    else if ((v = meta(fc, k_tr)) && strchr(v, '/')) m->tracks = atoi(strchr(v, '/') + 1);
    int best = -1, best_front = 0;
    for (unsigned s = 0; s < fc->nb_streams; s++) {
        AVStream *st = fc->streams[s];
        if (!(st->disposition & AV_DISPOSITION_ATTACHED_PIC) || st->attached_pic.size <= 0) continue;
        AVDictionaryEntry *c = av_dict_get(st->metadata, "comment", NULL, 0);
        int front = c && strcasestr(c->value, "front");
        if (best < 0 || (front && !best_front)) { best = (int)s; best_front = front; }
    }
    if (best >= 0) {
        AVPacket *p = &fc->streams[best]->attached_pic;
        if (!decode_pic(p->data, (size_t)p->size, pic)) *have_pic = 1;
    }
    avformat_close_input(&fc);
    return 0;
}
int mm_art_file_recording_id(const char *path, char *out, size_t n)
{
    static const char *const k[] = { "MUSICBRAINZ_TRACKID", "MusicBrainz Track Id", "MusicBrainz/Track Id", NULL };
    if (n) out[0] = 0;
    AVFormatContext *fc = NULL;
    if (!path || avformat_open_input(&fc, path, NULL, NULL) < 0) return 0;
    const char *v = meta(fc, k);
    int got = v && mm_mb_is_id(v);
    if (got) snprintf(out, n, "%s", v);
    avformat_close_input(&fc);
    return got;
}
static int local_pic(const char *path, mm_canvas *out)
{
    char dir[2048];
    snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/');
    if (!sl) return -1;
    *sl = 0;
    static const char *names[] = { "cover", "folder", "front", "album", "albumart", "albumartlarge", "albumartsmall", "thumb", NULL };
    static const char *exts[] = { ".jpg", ".jpeg", ".png", ".webp", ".bmp", ".gif", NULL };
    DIR *d = opendir(dir);
    if (!d) return -1;
    char best[2600] = ""; int brank = 99; long bsize = -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || e->d_name[0] == '.') continue;
        int ext = 0;
        for (int i = 0; exts[i]; i++) if (!strcasecmp(dot, exts[i])) ext = 1;
        if (!ext) continue;
        size_t bl = (size_t)(dot - e->d_name);
        int rank = 99;
        for (int i = 0; names[i]; i++)
            if (strlen(names[i]) == bl && !strncasecmp(e->d_name, names[i], bl)) { rank = i; break; }
        if (rank == 99 && !strncasecmp(e->d_name, "AlbumArt_", 9)) rank = strcasestr(e->d_name, "_Large") ? 5 : 6;
        if (rank == 99) continue;
        char p[2600];
        snprintf(p, sizeof p, "%.2047s/%.500s", dir, e->d_name);
        struct stat st;
        if (stat(p, &st) || !S_ISREG(st.st_mode)) continue;
        if (rank < brank || (rank == brank && st.st_size > bsize)) { brank = rank; bsize = st.st_size; snprintf(best, sizeof best, "%s", p); }
    }
    closedir(d);
    return best[0] ? load_pic(best, out) : -1;
}
void mm_art_album_key(const char *path, char *out, size_t n)
{
    fmeta m;
    mm_canvas c;
    int hp = 0;
    out[0] = 0;
    if (probe_file(path, &m, &c, &hp)) return;
    if (hp) mm_canvas_free(&c);
    char a[300], b[300], dir[1024];
    mm_mb_norm(m.album_artist[0] ? m.album_artist : m.artist, a, sizeof a);
    mm_mb_norm(m.album, b, sizeof b);
    snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    if (b[0]) snprintf(out, n, "%s|%s|%s", dir, a, b);
}
static int superseded(unsigned id)
{
    pthread_mutex_lock(&g_mx);
    int r = !g_run || (g_req.kind && g_req.id != id);
    pthread_mutex_unlock(&g_mx);
    return r;
}
static int settle(unsigned id)
{
    if (g_cfg.settle_ms <= 0) return superseded(id);
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    long ns = dl.tv_nsec + (long)(g_cfg.settle_ms % 1000) * 1000000L;
    dl.tv_sec += g_cfg.settle_ms / 1000 + ns / 1000000000L;
    dl.tv_nsec = ns % 1000000000L;
    pthread_mutex_lock(&g_mx);
    while (g_run && !(g_req.kind && g_req.id != id))
        if (pthread_cond_timedwait(&g_cv, &g_mx, &dl) == ETIMEDOUT) break;
    int r = !g_run || (g_req.kind && g_req.id != id);
    pthread_mutex_unlock(&g_mx);
    return r;
}
static int before_net(unsigned req, int *settled)
{
    if (!*settled) { *settled = 1; return settle(req); }
    return superseded(req);
}
enum { Q_OK, Q_NOTFOUND, Q_HELD, Q_FAIL, Q_BAD, Q_REFUSED };
static int cancel_art(void *u) { return superseded(*(unsigned *)u); }
static unsigned g_cur;
static int g_deferred;
static const char *svc_label[MM_SVC_N] = { "MusicBrainz", "Cover Art Archive" };
static double g_last[MM_SVC_N];
static int request(int svc, const char *url, const char *accept, size_t max, mm_http_resp *out)
{
    memset(out, 0, sizeof *out);
    char ua[400];
    unsigned uah;
    pthread_mutex_lock(&g_mx);
    snprintf(ua, sizeof ua, "%s", g_ua); uah = g_ua_hash;
    pthread_mutex_unlock(&g_mx);
    long until = mm_ac_hold_until(svc, uah);
    if (until) {
        pthread_mutex_lock(&g_mx); g_stats.held++; pthread_mutex_unlock(&g_mx);
        g_deferred = 1;
        return Q_HELD;
    }
    int s;
    if (svc == MM_SVC_MB) {
        unsigned id = g_cur;
        int cls = mm_mbs_get(url, accept, max, 0, cancel_art, &id, out);
        if (cls == MM_MBS_HELD || cls == MM_MBS_CANCELLED) {
            pthread_mutex_lock(&g_mx); g_stats.held++; pthread_mutex_unlock(&g_mx);
            if (cls == MM_MBS_HELD) g_deferred = 1;
            return Q_HELD;
        }
        pthread_mutex_lock(&g_mx); g_stats.mb_requests++; pthread_mutex_unlock(&g_mx);
        if (cls == MM_MBS_TEMP && mm_mbs_is_overload(out)) {
            pthread_mutex_lock(&g_mx); g_stats.held++; pthread_mutex_unlock(&g_mx);
            g_deferred = 1;
            return Q_HELD;
        }
        s = out->status;
        if (cls == MM_MBS_CHALLENGE) {
            mm_ac_fail(svc, MM_FAIL_RATE, out->retry_after_s, uah);
            g_deferred = 1;
            return Q_FAIL;
        }
    } else {
        double wait = g_last[svc] + g_cfg.rate_ms / 1000.0 - now_s();
        if (wait > 0) usleep((useconds_t)(wait * 1e6));
        g_last[svc] = now_s();
        pthread_mutex_lock(&g_mx); g_stats.caa_requests++; pthread_mutex_unlock(&g_mx);
        mm_http_fetch(url, ua, accept, g_cfg.timeout_s, max, out);
        g_last[svc] = now_s();
        s = out->status;
    }
    if (!s) {
        if (mm_http_failure_blocked(out)) {
            static int said[MM_SVC_N];
            if (!said[svc]) { char d[200]; mm_http_describe_failure(out, svc_label[svc], d, sizeof d); fprintf(stderr, "mfmb: artwork: %s was not asked: %s\n", svc_label[svc], d); said[svc] = 1; }
        }
        mm_ac_fail(svc, out->err == MM_HTTP_E_TOOBIG ? MM_FAIL_MALFORMED : MM_FAIL_TRANSIENT, -1, uah); g_deferred = 1; return Q_FAIL;
    }
    if (s >= 200 && s < 300) return Q_OK;
    if (s == 404 || s == 410) { mm_ac_success(svc); return Q_NOTFOUND; }
    if (s == 429 || s == 503) { mm_ac_fail(svc, MM_FAIL_RATE, out->retry_after_s, uah); g_deferred = 1; return Q_FAIL; }
    if (s >= 500) { mm_ac_fail(svc, MM_FAIL_TRANSIENT, out->retry_after_s, uah); g_deferred = 1; return Q_FAIL; }
    if (s == 401 || s == 403 || s == 407) {
        mm_ac_fail(svc, MM_FAIL_REFUSED, out->retry_after_s, uah);
        fprintf(stderr, "mfmb: artwork: %s refused the request (HTTP %d); no further requests for 24 hours\n", svc_label[svc], s);
        return Q_REFUSED;
    }
    if (s >= 400) {
        fprintf(stderr, "mfmb: artwork: %s rejected a request as invalid (HTTP %d); it will not be repeated\n", svc_label[svc], s);
        return Q_BAD;
    }
    mm_ac_fail(svc, MM_FAIL_MALFORMED, out->retry_after_s, uah);
    return Q_FAIL;
}
static mm_json *mb_json(const mm_http_resp *r)
{
    mm_json *j = r->body ? mm_json_parse(r->body, r->n) : NULL;
    const mm_json *rels = j ? mm_json_get(j, "releases") : NULL;
    if (!rels || mm_json_len(rels) < 0) {
        mm_json_free(j);
        unsigned uah;
        pthread_mutex_lock(&g_mx); uah = g_ua_hash; pthread_mutex_unlock(&g_mx);
        mm_ac_fail(MM_SVC_MB, MM_FAIL_MALFORMED, -1, uah);
        mm_mbs_unusable();
        g_deferred = 1;
        return NULL;
    }
    mm_ac_success(MM_SVC_MB);
    return j;
}
static int load_cached(const char *file, mm_canvas *out)
{
    char p[1400];
    snprintf(p, sizeof p, "%s/%s", g_cfg.cache_dir, file);
    return load_pic(p, out);
}
static int caa_fetch(const char *kind, const char *mbid, mm_canvas *out)
{
    char url[512], obj[64];
    snprintf(url, sizeof url, "%s/%s/%s/front-500", g_cfg.caa_url, kind, mbid);
    snprintf(obj, sizeof obj, "%s:%s", kind, mbid);
    mm_http_resp r;
    int c = request(MM_SVC_CAA, url, "image/*", 20 << 20, &r);
    if (c == Q_NOTFOUND) { mm_ac_art_put(obj, MM_AO_NOART, NULL); mm_http_resp_free(&r); return 0; }
    if (c == Q_BAD) { mm_ac_art_put(obj, MM_AO_BAD, NULL); mm_http_resp_free(&r); return 0; }
    if (c != Q_OK) { mm_http_resp_free(&r); return -1; }
    const char *mime = r.body ? mm_image_mime(r.body, r.n) : NULL;
    mm_canvas img;
    if (!mime || decode_pic(r.body, r.n, &img)) {
        unsigned uah;
        pthread_mutex_lock(&g_mx); uah = g_ua_hash; pthread_mutex_unlock(&g_mx);
        mm_ac_fail(MM_SVC_CAA, MM_FAIL_MALFORMED, -1, uah);
        mm_http_resp_free(&r);
        return -1;
    }
    mm_ac_success(MM_SVC_CAA);
    char file[128], p[1400], tmp[1500];
    snprintf(file, sizeof file, "%s-%s.%s", kind, mbid, strstr(mime, "png") ? "png" : "jpg");
    mkdir(g_cfg.cache_dir, 0755);
    snprintf(p, sizeof p, "%s/%s", g_cfg.cache_dir, file);
    snprintf(tmp, sizeof tmp, "%s.part", p);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(r.body, 1, r.n, f) == r.n;
    if (f && fclose(f)) ok = 0;
    if (ok && !rename(tmp, p)) mm_ac_art_put(obj, MM_AO_IMG, file);
    else unlink(tmp);
    mm_http_resp_free(&r);
    *out = img;
    return 1;
}
static int art_of(const mm_ident *id, int group_first, unsigned req, int *settled, mm_canvas *out, mm_art_source *src)
{
    const char *kind[2] = { "release", "release-group" };
    const char *mbid[2] = { id->release, id->group };
    for (int i = 0; i < 2; i++) {
        int k = group_first ? 1 - i : i;
        if (!mbid[k][0]) continue;
        char obj[64];
        snprintf(obj, sizeof obj, "%s:%s", kind[k], mbid[k]);
        mm_artobj a;
        int st = mm_ac_art_get(obj, &a);
        if (st == MM_AO_IMG && !load_cached(a.file, out)) { *src = MM_ART_CACHED; return 1; }
        if (st == MM_AO_NOART || st == MM_AO_BAD) continue;
        if (k == 0 && st == MM_AO_NONE && id->front == 0) { mm_ac_art_put(obj, MM_AO_NOART, NULL); continue; }
        if (k == 1 && st == MM_AO_NONE) {
            char ro[64];
            mm_artobj ra;
            if (mm_ac_group_release_art(mbid[k], ro, sizeof ro) && mm_ac_art_get(ro, &ra) == MM_AO_IMG && !load_cached(ra.file, out)) {
                *src = MM_ART_CACHED;
                return 1;
            }
        }
        if (!g_cfg.online || before_net(req, settled)) return 0;
        int r = caa_fetch(kind[k], mbid[k], out);
        if (r == 1) { *src = MM_ART_ONLINE; return 1; }
        if (r < 0) return 0;
    }
    return 0;
}
static int online_file(const fmeta *m, unsigned req, int *settled, mm_canvas *out, mm_art_source *src)
{
    char key[300], na[256], nb[256];
    if (m->mb_release[0]) snprintf(key, sizeof key, "release:%s", m->mb_release);
    else if (m->mb_group[0]) snprintf(key, sizeof key, "group:%s", m->mb_group);
    else {
        mm_mb_norm(m->album_artist[0] ? m->album_artist : m->artist, na, sizeof na);
        mm_mb_norm(m->album, nb, sizeof nb);
        if (!nb[0]) return 0;
        snprintf(key, sizeof key, "q:%.120s|%.120s", na, nb);
    }
    mm_ident id;
    int st = mm_ac_ident_get(key, &id);
    if (st == MM_ID_UNKNOWN || st == MM_ID_BAD) return 0;
    if (st == MM_ID_NONE && (m->mb_release[0] || m->mb_group[0])) {
        mm_ac_ident_put(key, MM_ID_OK, m->mb_release, m->mb_group, -1);
        st = mm_ac_ident_get(key, &id);
    }
    if (st == MM_ID_NONE) {
        if (!g_cfg.online || before_net(req, settled)) return 0;
        char qa[600], qb[600], ea[1800], url[4200], q[1400];
        mm_mb_quote(m->album, qb, sizeof qb);
        mm_mb_quote(m->album_artist[0] ? m->album_artist : m->artist, qa, sizeof qa);
        if (qa[0]) snprintf(q, sizeof q, "release:\"%s\" AND artist:\"%s\"", qb, qa);
        else snprintf(q, sizeof q, "release:\"%s\"", qb);
        mm_url_escape(q, ea, sizeof ea);
        snprintf(url, sizeof url, "%s/release?query=%s&limit=15&fmt=json", g_cfg.mb_url, ea);
        mm_http_resp r;
        int c = request(MM_SVC_MB, url, "application/json", 4 << 20, &r);
        if (c == Q_BAD) { mm_ac_ident_put(key, MM_ID_BAD, NULL, NULL, -1); mm_http_resp_free(&r); return 0; }
        if (c == Q_NOTFOUND) { mm_ac_ident_put(key, MM_ID_UNKNOWN, NULL, NULL, -1); mm_http_resp_free(&r); return 0; }
        if (c != Q_OK) { mm_http_resp_free(&r); return 0; }
        mm_json *j = mb_json(&r);
        mm_http_resp_free(&r);
        if (!j) return 0;
        mm_mb_pick pk;
        int got = !mm_mb_pick_search(j, m->album, m->album_artist[0] ? m->album_artist : m->artist, m->tracks, &pk);
        mm_json_free(j);
        if (!got) { mm_ac_ident_put(key, MM_ID_UNKNOWN, NULL, NULL, -1); return 0; }
        mm_ac_ident_put(key, MM_ID_OK, pk.release, pk.group, -1);
        st = mm_ac_ident_get(key, &id);
        if (st != MM_ID_OK) return 0;
    }
    return art_of(&id, !m->mb_release[0], req, settled, out, src);
}
static int online_cd(const mm_cd_disc *d, unsigned req, int *settled, mm_canvas *out, mm_art_source *src)
{
    char discid[32], toc[1400], key[64];
    if (mm_mb_discid(d, discid, toc, sizeof toc)) return 0;
    snprintf(key, sizeof key, "disc:%s", discid);
    mm_ident id;
    int st = mm_ac_ident_get(key, &id);
    if (st == MM_ID_UNKNOWN || st == MM_ID_BAD) return 0;
    if (st == MM_ID_NONE) {
        if (!g_cfg.online) return 0;
        int a = 0, ntr = 0;
        while (a < d->ntracks && !d->t[a].audio) a++;
        for (int i = a; i < d->ntracks && d->t[i].audio; i++) ntr++;
        mm_mb_pick pk;
        int got = 0;
        for (int pass = 0; pass < 2 && !got; pass++) {
            char url[2048];
            if (pass == 0) snprintf(url, sizeof url, "%s/discid/%s?inc=release-groups&cdstubs=no&fmt=json", g_cfg.mb_url, discid);
            else snprintf(url, sizeof url, "%s/discid/-?toc=%s&inc=release-groups&cdstubs=no&fmt=json", g_cfg.mb_url, toc);
            if (before_net(req, settled)) return 0;
            mm_http_resp r;
            int c = request(MM_SVC_MB, url, "application/json", 4 << 20, &r);
            if (c == Q_BAD) { mm_ac_ident_put(key, MM_ID_BAD, NULL, NULL, -1); mm_http_resp_free(&r); return 0; }
            if (c == Q_NOTFOUND) { mm_http_resp_free(&r); continue; }
            if (c != Q_OK) { mm_http_resp_free(&r); return 0; }
            mm_json *j = mb_json(&r);
            mm_http_resp_free(&r);
            if (!j) return 0;
            got = !mm_mb_pick_disc(j, pass == 0 ? discid : NULL, ntr, &pk);
            mm_json_free(j);
        }
        if (!got) { mm_ac_ident_put(key, MM_ID_UNKNOWN, NULL, NULL, -1); return 0; }
        mm_ac_ident_put(key, MM_ID_OK, pk.release, pk.group, pk.front);
        if (mm_ac_ident_get(key, &id) != MM_ID_OK) return 0;
    }
    return art_of(&id, 0, req, settled, out, src);
}
static void deliver(unsigned id, mm_art_source src, mm_canvas *img, const char *album)
{
    pthread_mutex_lock(&g_mx);
    if (g_have_res && g_res.src != MM_ART_NONE) mm_canvas_free(&g_res.img);
    memset(&g_res, 0, sizeof g_res);
    g_res.id = id; g_res.src = src;
    if (src != MM_ART_NONE) g_res.img = *img;
    snprintf(g_res.album, sizeof g_res.album, "%s", album ? album : "");
    g_have_res = 1;
    g_stats.answers++;
    pthread_mutex_unlock(&g_mx);
    uint64_t one = 1;
    if (write(g_efd, &one, sizeof one) < 0) {}
}
static long retry_wait_s(void)
{
    unsigned uah = g_ua_hash;
    long w = (long)(mm_mbs_hold_left() + 0.999), now = mm_ac_now();
    for (int svc = 0; svc < MM_SVC_N; svc++) {
        long u = mm_ac_hold_until(svc, uah);
        if (u && u - now > w) w = u - now;
    }
    return w < 1 ? 1 : w;
}
static void *worker(void *arg)
{
    (void)arg;
    struct { int kind, tries; unsigned id; char path[2048]; mm_cd_disc disc; } again = { 0 };
    pthread_mutex_lock(&g_mx);
    while (g_run) {
        if (!g_req.kind && again.kind) {
            long w = retry_wait_s();
            struct timespec dl;
            clock_gettime(CLOCK_REALTIME, &dl);
            dl.tv_sec += w > 5 ? 5 : w;
            int timed = 0;
            while (g_run && !g_req.kind)
                if (pthread_cond_timedwait(&g_cv, &g_mx, &dl) == ETIMEDOUT) { timed = 1; break; }
            if (!g_run) break;
            if (timed && !g_req.kind && w > 5 && retry_wait_s() > 1) continue;
            if (!g_req.kind && g_next_id == again.id) {
                g_req.kind = again.kind; g_req.id = again.id;
                snprintf(g_req.path, sizeof g_req.path, "%s", again.path);
                g_req.disc = again.disc;
                g_stats.retries++;
            } else again.kind = 0;
            if (!g_req.kind) continue;
        }
        if (!g_req.kind) { pthread_cond_wait(&g_cv, &g_mx); continue; }
        int kind = g_req.kind;
        unsigned id = g_req.id;
        int retry = again.kind && again.id == id;
        if (!retry) { again.kind = 0; again.tries = 0; }
        char path[2048];
        snprintf(path, sizeof path, "%s", g_req.path);
        mm_cd_disc *disc = kind == 2 ? malloc(sizeof *disc) : NULL;
        if (disc) *disc = g_req.disc;
        g_req.kind = 0;
        g_cur = id;
        g_deferred = 0;
        pthread_mutex_unlock(&g_mx);
        mm_canvas img;
        mm_art_source src = MM_ART_NONE;
        char album[512] = "";
        int settled = retry;
        if (kind == 1) {
            fmeta m;
            int hp = 0;
            if (!probe_file(path, &m, &img, &hp)) {
                char a[300], b[300], dir[2048];
                mm_mb_norm(m.album_artist[0] ? m.album_artist : m.artist, a, sizeof a);
                mm_mb_norm(m.album, b, sizeof b);
                snprintf(dir, sizeof dir, "%s", path);
                char *sl = strrchr(dir, '/');
                if (sl) *sl = 0;
                snprintf(album, sizeof album, "%.300s|%.100s|%.100s", dir, a, b);
                if (hp) src = MM_ART_EMBEDDED;
                else if (!local_pic(path, &img)) src = MM_ART_LOCAL;
                else if (online_file(&m, id, &settled, &img, &src)) {}
                else src = MM_ART_NONE;
            } else if (!local_pic(path, &img)) src = MM_ART_LOCAL;
        } else if (kind == 2 && disc) {
            char id2[32];
            if (!mm_mb_discid(disc, id2, NULL, 0)) snprintf(album, sizeof album, "disc:%s", id2);
            if (!online_cd(disc, id, &settled, &img, &src)) src = MM_ART_NONE;
        }
        int deferred = g_deferred && src == MM_ART_NONE;
        if (superseded(id)) { if (src != MM_ART_NONE) mm_canvas_free(&img); }
        else if (!retry || src != MM_ART_NONE) deliver(id, src, &img, album);
        pthread_mutex_lock(&g_mx);
        if (deferred && g_run && !g_req.kind && (retry ? again.tries : 0) < 4) {
            if (!retry) {
                again.kind = kind; again.id = id; again.tries = 0;
                snprintf(again.path, sizeof again.path, "%s", path);
                if (disc) again.disc = *disc;
            }
            again.tries++;
        } else again.kind = 0;
        free(disc);
    }
    pthread_mutex_unlock(&g_mx);
    return NULL;
}
int mm_art_start(const mm_art_cfg *c, const char *contact)
{
    if (g_run) return g_efd;
    g_cfg = *c;
    av_log_set_level(AV_LOG_QUIET);
    mm_http_global_init();
    mm_ac_open(g_cfg.cache_dir, MMJB_VERSION);
    mm_mbs_cfg sc;
    mm_mbs_get_config(&sc);
    sc.spacing_ms = g_cfg.rate_ms;
    sc.timeout_s = g_cfg.timeout_s;
    mm_mbs_configure(&sc);
    mm_art_set_contact(contact);
    g_efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (g_efd < 0) return -1;
    g_run = 1;
    if (pthread_create(&g_thr, NULL, worker, NULL)) { g_run = 0; close(g_efd); g_efd = -1; return -1; }
    return g_efd;
}
void mm_art_stop(void)
{
    if (!g_run) return;
    pthread_mutex_lock(&g_mx);
    g_run = 0;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mx);
    pthread_detach(g_thr);
}
int mm_art_fd(void) { return g_efd; }
unsigned mm_art_request_file(const char *path)
{
    pthread_mutex_lock(&g_mx);
    g_req.kind = 1; g_req.id = ++g_next_id;
    snprintf(g_req.path, sizeof g_req.path, "%s", path);
    unsigned id = g_req.id;
    g_stats.requests++;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mx);
    return id;
}
unsigned mm_art_request_cd(const mm_cd_disc *d)
{
    pthread_mutex_lock(&g_mx);
    g_req.kind = 2; g_req.id = ++g_next_id;
    g_req.disc = *d;
    unsigned id = g_req.id;
    g_stats.requests++;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mx);
    return id;
}
int mm_art_take(mm_art_result *r)
{
    uint64_t v;
    if (g_efd >= 0 && read(g_efd, &v, sizeof v) < 0) {}
    pthread_mutex_lock(&g_mx);
    int have = g_have_res;
    if (have) { *r = g_res; g_have_res = 0; memset(&g_res, 0, sizeof g_res); }
    pthread_mutex_unlock(&g_mx);
    return have;
}
