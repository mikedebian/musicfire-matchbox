#include "mbz.h"
#include <libavutil/sha.h>
#include <libavutil/base64.h>
#include <libavutil/mem.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int mm_mb_discid_raw(int first, int last, int leadout, const int *offsets, char id[32])
{
    struct AVSHA *sha = av_sha_alloc();
    if (!sha) return -1;
    av_sha_init(sha, 160);
    char b[16];
    snprintf(b, sizeof b, "%02X", first); av_sha_update(sha, (const uint8_t *)b, 2);
    snprintf(b, sizeof b, "%02X", last); av_sha_update(sha, (const uint8_t *)b, 2);
    snprintf(b, sizeof b, "%08X", leadout); av_sha_update(sha, (const uint8_t *)b, 8);
    for (int i = 1; i <= 99; i++) {
        int off = i >= first && i <= last ? offsets[i - first] : 0;
        snprintf(b, sizeof b, "%08X", off);
        av_sha_update(sha, (const uint8_t *)b, 8);
    }
    uint8_t dg[20];
    av_sha_final(sha, dg);
    av_free(sha);
    char e[40];
    if (!av_base64_encode(e, sizeof e, dg, 20)) return -1;
    for (char *p = e; *p; p++) *p = *p == '+' ? '.' : *p == '/' ? '_' : *p == '=' ? '-' : *p;
    snprintf(id, 32, "%.31s", e);
    return 0;
}
int mm_mb_discid(const mm_cd_disc *d, char id[32], char *toc, size_t tocn)
{
    if (!d || d->ntracks <= 0) return -1;
    int a = 0;
    while (a < d->ntracks && !d->t[a].audio) a++;
    if (a >= d->ntracks) return -1;
    int z = a;
    while (z + 1 < d->ntracks && d->t[z + 1].audio) z++;
    int leadout = z + 1 < d->ntracks ? d->t[z + 1].lsn - 11400 : d->leadout;
    int offs[99], n = 0;
    for (int i = a; i <= z && n < 99; i++) offs[n++] = d->t[i].lsn + 150;
    int first = d->t[a].num, last = d->t[a].num + n - 1;
    if (mm_mb_discid_raw(first, last, leadout + 150, offs, id)) return -1;
    if (toc && tocn) {
        size_t o = (size_t)snprintf(toc, tocn, "%d+%d+%d", first, last, leadout + 150);
        for (int i = 0; i < n && o < tocn; i++) o += (size_t)snprintf(toc + o, tocn - o, "+%d", offs[i]);
    }
    return 0;
}
int mm_mb_is_id(const char *s)
{
    if (!s || strlen(s) != 36) return 0;
    for (int i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (s[i] != '-') return 0; }
        else if (!isxdigit((unsigned char)s[i])) return 0;
    }
    return 1;
}
static void copy_id(char dst[40], const char *s) { snprintf(dst, 40, "%s", s && mm_mb_is_id(s) ? s : ""); }
int mm_mb_pick_disc(const mm_json *resp, const char *discid, int ntracks, mm_mb_pick *out)
{
    memset(out, 0, sizeof *out);
    const mm_json *rels = mm_json_get(resp, "releases");
    int best = -1, bs = -1;
    for (int i = 0; i < mm_json_len(rels); i++) {
        const mm_json *r = mm_json_at(rels, i);
        const mm_json *media = mm_json_get(r, "media");
        int has_disc = 0, count_here = 0, count_any = 0;
        for (int k = 0; k < mm_json_len(media); k++) {
            const mm_json *md = mm_json_at(media, k);
            int tc = (int)mm_json_num(md, "track-count", -1);
            const mm_json *discs = mm_json_get(md, "discs");
            int here = 0;
            for (int q = 0; q < mm_json_len(discs); q++) {
                const char *id = mm_json_str(mm_json_at(discs, q), "id");
                if (discid && id && !strcmp(id, discid)) here = 1;
            }
            if (here) { has_disc = 1; if (tc == ntracks) count_here = 1; }
            if (tc == ntracks) count_any = 1;
        }
        int count_ok = has_disc ? count_here : count_any;
        if (!count_ok) continue;
        int s = has_disc ? 100 : 0;
        if (mm_json_bool(mm_json_get(r, "cover-art-archive"), "front")) s += 30;
        const char *st = mm_json_str(r, "status");
        if (st && !strcmp(st, "Official")) s += 10;
        if (s > bs) { bs = s; best = i; }
    }
    if (best < 0) return -1;
    const mm_json *r = mm_json_at(rels, best);
    copy_id(out->release, mm_json_str(r, "id"));
    copy_id(out->group, mm_json_str(mm_json_get(r, "release-group"), "id"));
    const mm_json *caa = mm_json_get(r, "cover-art-archive");
    out->front = caa && mm_json_get(caa, "front") ? mm_json_bool(caa, "front") : -1;
    out->score = bs;
    return out->release[0] ? 0 : -1;
}
static void credit(const mm_json *r, char *out, size_t n)
{
    const mm_json *ac = mm_json_get(r, "artist-credit");
    size_t o = 0;
    out[0] = 0;
    for (int i = 0; i < mm_json_len(ac) && o < n; i++) {
        const mm_json *c = mm_json_at(ac, i);
        const char *nm = mm_json_str(c, "name"), *jp = mm_json_str(c, "joinphrase");
        o += (size_t)snprintf(out + o, n - o, "%s%s", nm ? nm : "", jp ? jp : "");
    }
}
int mm_mb_pick_search(const mm_json *resp, const char *album, const char *artist, int ntracks, mm_mb_pick *out)
{
    memset(out, 0, sizeof *out);
    char na[512], nr[512];
    mm_mb_norm(album, na, sizeof na);
    mm_mb_norm(artist ? artist : "", nr, sizeof nr);
    if (!na[0]) return -1;
    const mm_json *rels = mm_json_get(resp, "releases");
    int best = -1, bs = -1;
    for (int i = 0; i < mm_json_len(rels); i++) {
        const mm_json *r = mm_json_at(rels, i);
        int sc = (int)mm_json_num(r, "score", 0);
        char t[512], a[512], ac[512];
        mm_mb_norm(mm_json_str(r, "title") ? mm_json_str(r, "title") : "", t, sizeof t);
        credit(r, ac, sizeof ac);
        mm_mb_norm(ac, a, sizeof a);
        if (strcmp(t, na)) continue;
        if (nr[0] && strcmp(a, nr) && !strstr(a, nr) && !strstr(nr, a)) continue;
        int s = sc;
        if (ntracks > 0 && (int)mm_json_num(r, "track-count", -1) == ntracks) s += 20;
        const char *st = mm_json_str(r, "status");
        if (st && !strcmp(st, "Official")) s += 10;
        const char *pt = mm_json_str(mm_json_get(r, "release-group"), "primary-type");
        if (pt && !strcmp(pt, "Album")) s += 5;
        if (s > bs) { bs = s; best = i; }
    }
    if (best < 0 || bs < 70) return -1;
    const mm_json *r = mm_json_at(rels, best);
    copy_id(out->release, mm_json_str(r, "id"));
    copy_id(out->group, mm_json_str(mm_json_get(r, "release-group"), "id"));
    out->front = -1;
    out->score = bs;
    return out->release[0] || out->group[0] ? 0 : -1;
}
static const char *fold2(unsigned c)
{
    static const struct { unsigned c; const char *s; } t[] = {
        { 0xc0, "a" }, { 0xc1, "a" }, { 0xc2, "a" }, { 0xc3, "a" }, { 0xc4, "a" }, { 0xc5, "a" }, { 0xc6, "ae" }, { 0xc7, "c" },
        { 0xc8, "e" }, { 0xc9, "e" }, { 0xca, "e" }, { 0xcb, "e" }, { 0xcc, "i" }, { 0xcd, "i" }, { 0xce, "i" }, { 0xcf, "i" },
        { 0xd1, "n" }, { 0xd2, "o" }, { 0xd3, "o" }, { 0xd4, "o" }, { 0xd5, "o" }, { 0xd6, "o" }, { 0xd8, "o" },
        { 0xd9, "u" }, { 0xda, "u" }, { 0xdb, "u" }, { 0xdc, "u" }, { 0xdd, "y" }, { 0xdf, "ss" },
        { 0x2018, "" }, { 0x2019, "" }, { 0x201c, "" }, { 0x201d, "" }, { 0x2010, " " }, { 0x2013, " " }, { 0x2014, " " },
    };
    if (c >= 0xe0 && c <= 0xfe && c != 0xf7) c -= 0x20;
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (t[i].c == c) return t[i].s;
    return NULL;
}
void mm_mb_norm(const char *in, char *out, size_t n)
{
    size_t o = 0;
    int sp = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (*p && o + 8 < n) {
        unsigned c = *p;
        int len = 1;
        if (c >= 0xc0 && c < 0xe0 && (p[1] & 0xc0) == 0x80) { c = (c & 31) << 6 | (p[1] & 63); len = 2; }
        else if (c >= 0xe0 && c < 0xf0 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) { c = (c & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63); len = 3; }
        const char *f = c >= 0x80 ? fold2(c) : NULL;
        if (f) {
            for (; *f; f++) { if (*f == ' ') sp = 1; else { if (sp && o) out[o++] = ' '; sp = 0; out[o++] = *f; } }
        } else if (c < 0x80) {
            if (isalnum((int)c)) { if (sp && o) out[o++] = ' '; sp = 0; out[o++] = (char)tolower((int)c); }
            else if (c == '&') { if (o) out[o++] = ' '; memcpy(out + o, "and", 3); o += 3; sp = 1; }
            else if (c != '\'') sp = 1;
        } else {
            if (sp && o) out[o++] = ' ';
            sp = 0;
            memcpy(out + o, p, (size_t)len); o += (size_t)len;
        }
        p += len;
    }
    out[o] = 0;
}
void mm_mb_quote(const char *in, char *out, size_t n)
{
    size_t o = 0;
    for (const char *p = in; *p && o + 3 < n; p++) {
        if (*p == '"' || *p == '\\') out[o++] = '\\';
        out[o++] = *p;
    }
    out[o] = 0;
}
