#define _GNU_SOURCE
#include "cdtoc.h"
#include "../audio/devices.h"
#include <cdio/cdio.h>
#include <cdio/cdtext.h>
#include <cdio/logging.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static void quiet_cdio(void)
{
    static int done;
    if (!done) { cdio_loglevel_default = CDIO_LOG_ERROR; done = 1; }
}
static void cp(char *dst, size_t n, const char *s)
{
    size_t l = s ? strnlen(s, n - 1) : 0;
    if (l) memcpy(dst, s, l);
    dst[l] = 0;
}
int mm_cd_read_toc(const char *dev, mm_cd_disc *d, char *err, size_t errn)
{
    quiet_cdio();
    memset(d, 0, sizeof *d);
    cp(d->dev, sizeof d->dev, dev);
    if (!dev || !*dev) { cp(err, errn, "No CD drive selected."); return -1; }
    if (!strncmp(dev, "/dev/", 5)) {
        mm_disc_state s = mm_cd_state(dev);
        switch (s) {
        case MM_DISC_NO_DRIVE: snprintf(err, errn, "%s: no such drive", dev); return -1;
        case MM_DISC_NO_ACCESS: snprintf(err, errn, "%s: permission denied (is your user in the 'optical' group?)", dev); return -1;
        case MM_DISC_EMPTY: cp(err, errn, "CD-ROM Drive is empty"); return -1;
        case MM_DISC_NOT_READY: cp(err, errn, "Reading CD-ROM Data..."); return 1;
        case MM_DISC_DATA: cp(err, errn, "Data CD detected..."); return -1;
        default: break;
        }
    }
    CdIo_t *p = cdio_open(dev, DRIVER_UNKNOWN);
    if (!p) { cp(err, errn, "No Audio CD in drive."); return -1; }
    track_t first = cdio_get_first_track_num(p), n = cdio_get_num_tracks(p);
    if (first == CDIO_INVALID_TRACK || n == CDIO_INVALID_TRACK || n == 0) {
        cdio_destroy(p);
        cp(err, errn, "No Audio CD in drive.");
        return -1;
    }
    int naudio = 0;
    for (track_t i = 0; i < n && d->ntracks < MM_CD_MAX_TRACKS; i++) {
        track_t tn = (track_t)(first + i);
        mm_cd_track *t = &d->t[d->ntracks++];
        t->num = tn;
        t->lsn = cdio_get_track_lsn(p, tn);
        lsn_t last = cdio_get_track_last_lsn(p, tn);
        t->sectors = last >= t->lsn ? last - t->lsn + 1 : 0;
        t->audio = cdio_get_track_format(p, tn) == TRACK_FORMAT_AUDIO;
        naudio += t->audio;
    }
    d->leadout = cdio_get_track_lsn(p, CDIO_CDROM_LEADOUT_TRACK);
    cdtext_t *ct = cdio_get_cdtext(p);
    if (ct) {
        const char *s;
        if ((s = cdtext_get_const(ct, CDTEXT_FIELD_PERFORMER, 0)) && *s) { cp(d->artist, sizeof d->artist, s); d->have_cdtext = 1; }
        if ((s = cdtext_get_const(ct, CDTEXT_FIELD_TITLE, 0)) && *s) { cp(d->album, sizeof d->album, s); d->have_cdtext = 1; }
        if ((s = cdtext_get_const(ct, CDTEXT_FIELD_GENRE, 0)) && *s) cp(d->genre, sizeof d->genre, s);
        for (int i = 0; i < d->ntracks; i++) {
            if ((s = cdtext_get_const(ct, CDTEXT_FIELD_TITLE, (track_t)d->t[i].num)) && *s) { cp(d->t[i].title, sizeof d->t[i].title, s); d->have_cdtext = 1; }
            if ((s = cdtext_get_const(ct, CDTEXT_FIELD_PERFORMER, (track_t)d->t[i].num)) && *s) cp(d->t[i].artist, sizeof d->t[i].artist, s);
        }
    }
    cdio_destroy(p);
    d->discid = mm_cd_discid(d);
    if (!naudio) { cp(err, errn, "Data CD detected..."); return -1; }
    return 0;
}
unsigned mm_cd_discid(const mm_cd_disc *d)
{
    if (d->ntracks == 0) return 0;
    unsigned sum = 0;
    for (int i = 0; i < d->ntracks; i++) {
        int s = (d->t[i].lsn + 150) / 75;
        while (s > 0) { sum += (unsigned)(s % 10); s /= 10; }
    }
    int total = (d->leadout + 150) / 75 - (d->t[0].lsn + 150) / 75;
    return ((sum % 0xff) << 24) | ((unsigned)total << 8) | (unsigned)d->ntracks;
}
int mm_cd_eject(const char *dev)
{
    quiet_cdio();
    if (!dev || strncmp(dev, "/dev/", 5)) return -1;
    return cdio_eject_media_drive(dev) == DRIVER_OP_SUCCESS ? 0 : -1;
}
void mm_cd_len_text(int sectors, char *out, size_t n)
{
    int s = (sectors + 37) / 75;
    snprintf(out, n, "%d:%02d", s / 60, s % 60);
}
void mm_cd_default_names(mm_cd_disc *d)
{
    if (!d->artist[0]) cp(d->artist, sizeof d->artist, "Unknown Artist");
    if (!d->album[0]) cp(d->album, sizeof d->album, "Unknown Album");
    for (int i = 0; i < d->ntracks; i++)
        if (!d->t[i].title[0]) snprintf(d->t[i].title, sizeof d->t[i].title, "Track %02d", d->t[i].num);
}
void mm_cddb_defaults(mm_cddb_cfg *c)
{
    memset(c, 0, sizeof *c);
    cp(c->server, sizeof c->server, "gnudb.gnudb.org");
    cp(c->path, sizeof c->path, "/~cddb/cddb.cgi");
    c->timeout_s = 30;
    cp(c->hello_user, sizeof c->hello_user, "mfmb");
}
static void urlenc(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 4 < n; s++) {
        unsigned char ch = (unsigned char)*s;
        if (isalnum(ch) || ch == '-' || ch == '.' || ch == '_' || ch == '~' || ch == '@') out[k++] = (char)ch;
        else if (ch == ' ') out[k++] = '+';
        else k += (size_t)snprintf(out + k, n - k, "%%%02X", ch);
    }
    out[k] = 0;
}
static char *http_get(const mm_cddb_cfg *c, const char *query, char *err, size_t errn)
{
    char host[128]; int port = 80;
    const char *h = c->proxy[0] ? c->proxy : c->server;
    cp(host, sizeof host, h);
    char *colon = strchr(host, ':');
    if (colon) { *colon = 0; port = atoi(colon + 1); }
    if (c->proxy[0] && c->proxy_port > 0) port = c->proxy_port;
    char ps[16]; snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = { 0 }, *ai = NULL;
    hints.ai_socktype = SOCK_STREAM;
    int g = getaddrinfo(host, ps, &hints, &ai);
    if (g) { snprintf(err, errn, "CDDB Lookup failed (%s: %s)", host, gai_strerror(g)); return NULL; }
    int fd = -1;
    int tmo = (c->timeout_s > 0 ? c->timeout_s : 30) * 1000;
    for (struct addrinfo *a = ai; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, a->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, a->ai_addr, a->ai_addrlen) < 0 && errno != EINPROGRESS) { close(fd); fd = -1; continue; }
        struct pollfd pf = { fd, POLLOUT, 0 };
        int e = 0; socklen_t el = sizeof e;
        if (poll(&pf, 1, tmo) <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &el) < 0 || e) { close(fd); fd = -1; }
    }
    freeaddrinfo(ai);
    if (fd < 0) { snprintf(err, errn, "CDDB Lookup failed (cannot connect to %s:%d)", host, port); return NULL; }
    char req[2048];
    if (c->proxy[0])
        snprintf(req, sizeof req, "GET http://%s%s?%s HTTP/1.0\r\nHost: %s\r\nUser-Agent: mfmb/6.0\r\n\r\n", c->server, c->path, query, c->server);
    else
        snprintf(req, sizeof req, "GET %s?%s HTTP/1.0\r\nHost: %s\r\nUser-Agent: mfmb/6.0\r\n\r\n", c->path, query, c->server);
    size_t off = 0, len = strlen(req);
    while (off < len) {
        struct pollfd pf = { fd, POLLOUT, 0 };
        if (poll(&pf, 1, tmo) <= 0) break;
        ssize_t w = write(fd, req + off, len - off);
        if (w <= 0) break;
        off += (size_t)w;
    }
    size_t cap = 8192, n = 0;
    char *buf = malloc(cap);
    for (;;) {
        struct pollfd pf = { fd, POLLIN, 0 };
        if (poll(&pf, 1, tmo) <= 0) { free(buf); close(fd); cp(err, errn, "CDDB Lookup failed (timeout)"); return NULL; }
        if (n + 4096 + 1 > cap) { cap *= 2; buf = realloc(buf, cap); }
        ssize_t r = read(fd, buf + n, 4096);
        if (r < 0 && errno == EAGAIN) continue;
        if (r <= 0) break;
        n += (size_t)r;
        if (n > (1u << 20)) break;
    }
    close(fd);
    buf[n] = 0;
    char *body = strstr(buf, "\r\n\r\n");
    if (!body || strncmp(buf, "HTTP/", 5) || !strstr(buf, " 200")) {
        snprintf(err, errn, "CDDB Lookup failed (server reply: %.60s)", buf);
        free(buf);
        return NULL;
    }
    memmove(buf, body + 4, strlen(body + 4) + 1);
    return buf;
}
static void cat_field(char *dst, size_t n, const char *val)
{
    size_t l = strlen(dst);
    snprintf(dst + l, n - l, "%s", val);
}
static void unescape(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *o++ = *s == 'n' ? ' ' : *s == 't' ? ' ' : *s;
        } else *o++ = *s;
    }
    *o = 0;
}
static int cddb_offsets(const char *x, int *off, int max)
{
    const char *p = strstr(x, "Track frame offsets");
    if (!p) return 0;
    int n = 0;
    p = strchr(p, '\n');
    while (p && n < max) {
        p++;
        if (*p != '#') break;
        const char *q = p + 1;
        while (*q == ' ' || *q == '\t') q++;
        if (*q < '0' || *q > '9') break;
        off[n++] = atoi(q);
        p = strchr(p, '\n');
    }
    return n;
}
int mm_cddb_fits(const char *xmcd, const mm_cd_disc *d)
{
    int off[MM_CD_MAX_TRACKS];
    int n = cddb_offsets(xmcd, off, MM_CD_MAX_TRACKS);
    if (!n) return 1;
    if (n != d->ntracks) return 0;
    int shift = off[0] - (d->t[0].lsn + 150);
    for (int i = 0; i < n; i++) {
        int e = off[i] - shift - (d->t[i].lsn + 150);
        if (e < -75 || e > 75) return 0;
    }
    return 1;
}
int mm_cddb_parse(const char *xmcd, mm_cd_disc *d)
{
    char dtitle[512] = "", tt[MM_CD_MAX_TRACKS][256];
    memset(tt, 0, sizeof tt);
    int got = 0;
    const char *p = xmcd;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        char line[1024];
        if (l >= sizeof line) l = sizeof line - 1;
        memcpy(line, p, l); line[l] = 0;
        if (l && line[l - 1] == '\r') line[l - 1] = 0;
        p = e ? e + 1 : p + strlen(p);
        if (line[0] == '#' || line[0] == '.') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1;
        unescape(v);
        if (!strcmp(line, "DTITLE")) { cat_field(dtitle, sizeof dtitle, v); got = 1; }
        else if (!strcmp(line, "DYEAR")) d->year = atoi(v);
        else if (!strcmp(line, "DGENRE")) { if (!d->genre[0]) cp(d->genre, sizeof d->genre, v); }
        else if (!strncmp(line, "TTITLE", 6)) {
            int i = atoi(line + 6);
            if (i >= 0 && i < MM_CD_MAX_TRACKS) cat_field(tt[i], sizeof tt[i], v);
        }
    }
    if (!got) return -1;
    char *sl = strstr(dtitle, " / ");
    if (sl) { *sl = 0; cp(d->artist, sizeof d->artist, dtitle); cp(d->album, sizeof d->album, sl + 3); }
    else { cp(d->artist, sizeof d->artist, dtitle); cp(d->album, sizeof d->album, dtitle); }
    for (int i = 0; i < d->ntracks && i < MM_CD_MAX_TRACKS; i++) {
        if (!tt[i][0]) continue;
        char *ts = strstr(tt[i], " / ");
        if (ts && !strcasecmp(d->artist, "Various") ) { *ts = 0; cp(d->t[i].artist, sizeof d->t[i].artist, tt[i]); cp(d->t[i].title, sizeof d->t[i].title, ts + 3); }
        else cp(d->t[i].title, sizeof d->t[i].title, tt[i]);
    }
    d->have_cddb = 1;
    return 0;
}
static void cache_path(char *out, size_t n, unsigned id, int mk)
{
    const char *x = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    char dir[1024];
    if (x && *x) snprintf(dir, sizeof dir, "%s/mfmb", x);
    else snprintf(dir, sizeof dir, "%s/.cache/mfmb", h ? h : ".");
    if (mk) { char up[1024]; snprintf(up, sizeof up, "%s", dir); char *s = strrchr(up, '/'); if (s) { *s = 0; mkdir(up, 0755); } mkdir(dir, 0755); }
    snprintf(out, n, "%s/cddb", dir);
    if (mk) mkdir(out, 0755);
    size_t l = strlen(out);
    snprintf(out + l, n - l, "/%08x", id);
}
int mm_cddb_cache_load(mm_cd_disc *d)
{
    char p[1100];
    cache_path(p, sizeof p, d->discid, 0);
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    char *buf = calloc(1, 65536);
    size_t n = fread(buf, 1, 65535, f);
    fclose(f);
    buf[n] = 0;
    int r = mm_cddb_fits(buf, d) ? mm_cddb_parse(buf, d) : -1;
    free(buf);
    return r;
}
void mm_cddb_cache_save(const mm_cd_disc *d, const char *xmcd)
{
    char p[1100];
    cache_path(p, sizeof p, d->discid, 1);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fputs(xmcd, f);
    fclose(f);
}
int mm_cddb_lookup(const mm_cddb_cfg *c, mm_cd_disc *d, char *err, size_t errn)
{
    if (d->ntracks == 0) { cp(err, errn, "No Audio CD in drive."); return -1; }
    char user[128], host[256];
    const char *at = strchr(c->hello_user, '@');
    if (at && at > c->hello_user && at[1]) {
        snprintf(user, sizeof user, "%.*s", (int)(at - c->hello_user), c->hello_user);
        snprintf(host, sizeof host, "%s", at + 1);
    } else {
        cp(err, errn, "CDDB Lookup failed (no e-mail address set)");
        return -2;
    }
    char hu[128], hh[300];
    urlenc(hu, sizeof hu, user); urlenc(hh, sizeof hh, host);
    char hello[600];
    snprintf(hello, sizeof hello, "&hello=%s+%s+MusicFireMatchbox+6.0&proto=6", hu, hh);
    char q[4096];
    int k = snprintf(q, sizeof q, "cmd=cddb+query+%08x+%d", d->discid, d->ntracks);
    for (int i = 0; i < d->ntracks && k < (int)sizeof q - 32; i++) k += snprintf(q + k, sizeof q - (size_t)k, "+%d", d->t[i].lsn + 150);
    snprintf(q + k, sizeof q - (size_t)k, "+%d%s", (d->leadout + 150) / 75, hello);
    char *r = http_get(c, q, err, errn);
    if (!r) return -2;
    int code = atoi(r);
    char said[120];
    snprintf(said, sizeof said, "%.*s", (int)strcspn(r, "\r\n"), r);
    char cat[8][64], id[8][16];
    int nc = 0;
    if (code == 200) { if (sscanf(r + 4, "%63s %15s", cat[0], id[0]) == 2) nc = 1; }
    else if (code == 210 || code == 211) {
        for (char *l = strchr(r, '\n'); l && nc < 8; l = strchr(l + 1, '\n'))
            if (l[1] != '.' && sscanf(l + 1, "%63s %15s", cat[nc], id[nc]) == 2) nc++;
    } else if (code == 202) { free(r); return 1; }
    free(r);
    if (!nc) { snprintf(err, errn, "CDDB Lookup failed (%s)", said[0] ? said : "no reply"); return -2; }
    for (int k = 0; k < nc; k++) {
        snprintf(q, sizeof q, "cmd=cddb+read+%s+%s%s", cat[k], id[k], hello);
        r = http_get(c, q, err, errn);
        if (!r) return -2;
        char *body = atoi(r) == 210 ? strchr(r, '\n') : NULL;
        if (body && mm_cddb_fits(body + 1, d) && mm_cddb_parse(body + 1, d) == 0) {
            cp(d->category, sizeof d->category, cat[k]);
            if (!d->genre[0]) cp(d->genre, sizeof d->genre, cat[k]);
            mm_cddb_cache_save(d, body + 1);
            free(r);
            return 0;
        }
        free(r);
    }
    return 1;
}
