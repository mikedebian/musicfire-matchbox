#define _GNU_SOURCE
#include "tags.h"
#include "../skin/ini.h"
#include <libavformat/avformat.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
const int mm_field_ids[MM_NFIELDS] = {
    MM_F_TITLE, MM_F_ALBUM, MM_F_ARTIST, MM_F_TRACKNO, MM_F_MODE, MM_F_GENRE, MM_F_MOOD, MM_F_PREF,
    MM_F_SITUATION, MM_F_TEMPO, MM_F_FILENAME, MM_F_TIME, MM_F_YEAR, MM_F_COMMERCIAL, MM_F_ARTISTURL,
    MM_F_FILEURL, MM_F_BITRATE };
static const char *field_names[MM_NFIELDS] = {
    "Track Title", "Album", "Artist", "Track #", "Mode", "Genre", "Mood", "Preference", "Situation", "Tempo",
    "File Name", "Time", "Recording Year", "Commercial info", "Artist Web Page", "Audio File Web Page", "Bitrate" };
const char *mm_field_name(int id)
{
    for (int i = 0; i < MM_NFIELDS; i++) if (mm_field_ids[i] == id) return field_names[i];
    return "";
}
static mm_ini *g_params;
void mm_tags_init(const char *data_dir)
{
    char p[1100];
    snprintf(p, sizeof p, "%s/DbParams.ini", data_dir);
    if (!g_params) g_params = mm_ini_load(p);
}
const char *mm_genre_name(int n)
{
    char k[16];
    snprintf(k, sizeof k, "%d", n);
    const char *v = g_params ? mm_ini_get(g_params, "Genre", k) : NULL;
    return v ? v : "";
}
const char *mm_param_item(const char *list, int i)
{
    if (!g_params || i < 0 || i >= mm_ini_int(g_params, list, "count", 0)) return NULL;
    char k[16];
    snprintf(k, sizeof k, "%d", i);
    const char *v = mm_ini_get(g_params, list, k);
    return v ? v : "";
}
int mm_genre_index(const char *name)
{
    int cnt = g_params ? mm_ini_int(g_params, "Genre", "count", 0) : 0;
    for (int i = 0; i < cnt; i++) if (!strcasecmp(mm_genre_name(i), name)) return i;
    return -1;
}
static void cp(char *d, size_t n, const char *s)
{
    size_t l = s ? strnlen(s, n - 1) : 0;
    if (l) memcpy(d, s, l);
    d[l] = 0;
    while (l && (d[l - 1] == ' ' || d[l - 1] == '\r' || d[l - 1] == '\n')) d[--l] = 0;
}
static void genre_text(char *d, size_t n, const char *s)
{
    if (s[0] == '(' && isdigit((unsigned char)s[1])) {
        int g = atoi(s + 1);
        const char *e = strchr(s, ')');
        if (e && e[1]) { cp(d, n, e + 1); return; }
        cp(d, n, mm_genre_name(g));
        return;
    }
    if (isdigit((unsigned char)s[0]) && strspn(s, "0123456789") == strlen(s)) { cp(d, n, mm_genre_name(atoi(s))); return; }
    cp(d, n, s);
}
static void latin1_to_utf8(char *d, size_t n, const unsigned char *s, size_t len)
{
    size_t k = 0;
    for (size_t i = 0; i < len && s[i] && k + 3 < n; i++) {
        if (s[i] < 0x80) d[k++] = (char)s[i];
        else { d[k++] = (char)(0xc0 | (s[i] >> 6)); d[k++] = (char)(0x80 | (s[i] & 0x3f)); }
    }
    d[k] = 0;
    while (k && d[k - 1] == ' ') d[--k] = 0;
}
static int read_v1(FILE *f, mm_tag *t)
{
    unsigned char b[128];
    if (fseeko(f, -128, SEEK_END) || fread(b, 1, 128, f) != 128 || memcmp(b, "TAG", 3)) return 0;
    latin1_to_utf8(t->title, sizeof t->title, b + 3, 30);
    latin1_to_utf8(t->artist, sizeof t->artist, b + 33, 30);
    latin1_to_utf8(t->album, sizeof t->album, b + 63, 30);
    char y[8]; latin1_to_utf8(y, sizeof y, b + 93, 4); t->year = atoi(y);
    if (b[125] == 0 && b[126]) t->track = b[126];
    if (b[127] != 255) cp(t->genre, sizeof t->genre, mm_genre_name(b[127]));
    return 1;
}
static size_t utf16_to_utf8(char *d, size_t n, const unsigned char *s, size_t len, int be)
{
    size_t k = 0, i = 0;
    while (i + 1 < len && k + 5 < n) {
        unsigned c = be ? (unsigned)(s[i] << 8 | s[i + 1]) : (unsigned)(s[i] | s[i + 1] << 8);
        i += 2;
        if (!c) break;
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < len) {
            unsigned c2 = be ? (unsigned)(s[i] << 8 | s[i + 1]) : (unsigned)(s[i] | s[i + 1] << 8);
            i += 2;
            c = 0x10000 + ((c - 0xd800) << 10) + (c2 - 0xdc00);
        }
        if (c < 0x80) d[k++] = (char)c;
        else if (c < 0x800) { d[k++] = (char)(0xc0 | c >> 6); d[k++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { d[k++] = (char)(0xe0 | c >> 12); d[k++] = (char)(0x80 | (c >> 6 & 63)); d[k++] = (char)(0x80 | (c & 63)); }
        else { d[k++] = (char)(0xf0 | c >> 18); d[k++] = (char)(0x80 | (c >> 12 & 63)); d[k++] = (char)(0x80 | (c >> 6 & 63)); d[k++] = (char)(0x80 | (c & 63)); }
    }
    d[k] = 0;
    return i;
}
static size_t id3_str(char *d, size_t n, const unsigned char *p, size_t len)
{
    if (!len) { d[0] = 0; return 0; }
    int enc = p[0];
    p++; len--;
    if (enc == 1 || enc == 2) {
        int be = enc == 2;
        size_t off = 0;
        if (enc == 1 && len >= 2) { be = p[0] == 0xfe; off = 2; }
        return 1 + off + utf16_to_utf8(d, n, p + off, len - off, be);
    }
    size_t l = strnlen((const char *)p, len);
    if (enc == 3) { cp(d, n, ""); size_t c = l < n - 1 ? l : n - 1; memcpy(d, p, c); d[c] = 0; }
    else latin1_to_utf8(d, n, p, l);
    return 1 + l + (l < len);
}
static size_t enc_str(int enc, const unsigned char *p, size_t len, char *out, size_t n);
static void v2_frame(mm_tag *t, const char *id, const unsigned char *p, size_t len)
{
    char v[512];
    if (!strcmp(id, "TIT2") || !strcmp(id, "TT2")) { id3_str(v, sizeof v, p, len); cp(t->title, sizeof t->title, v); }
    else if (!strcmp(id, "TPE1") || !strcmp(id, "TP1")) { id3_str(v, sizeof v, p, len); cp(t->artist, sizeof t->artist, v); }
    else if (!strcmp(id, "TALB") || !strcmp(id, "TAL")) { id3_str(v, sizeof v, p, len); cp(t->album, sizeof t->album, v); }
    else if (!strcmp(id, "TPE2") || !strcmp(id, "TP2")) { id3_str(v, sizeof v, p, len); cp(t->album_artist, sizeof t->album_artist, v); }
    else if (!strcmp(id, "TRCK") || !strcmp(id, "TRK")) { id3_str(v, sizeof v, p, len); t->track = atoi(v); }
    else if (!strcmp(id, "TYER") || !strcmp(id, "TYE") || !strcmp(id, "TDRC")) { id3_str(v, sizeof v, p, len); if (atoi(v)) t->year = atoi(v); }
    else if (!strcmp(id, "TCON") || !strcmp(id, "TCO")) { id3_str(v, sizeof v, p, len); genre_text(t->genre, sizeof t->genre, v); }
    else if (!strcmp(id, "TXXX") || !strcmp(id, "TXX")) {
        char desc[128];
        size_t used = id3_str(desc, sizeof desc, p, len);
        if (used >= len) return;
        unsigned char tmp[1024];
        size_t vl = len - used; if (vl > sizeof tmp - 1) vl = sizeof tmp - 1;
        tmp[0] = p[0]; memcpy(tmp + 1, p + used, vl);
        id3_str(v, sizeof v, tmp, vl + 1);
        if (!strcasecmp(desc, "MusicMatch_Mood")) cp(t->mood, sizeof t->mood, v);
        else if (!strcasecmp(desc, "MusicMatch_Preference")) cp(t->pref, sizeof t->pref, v);
        else if (!strcasecmp(desc, "MusicMatch_Situation")) cp(t->situation, sizeof t->situation, v);
        else if (!strcasecmp(desc, "MusicMatch_Tempo")) cp(t->tempo, sizeof t->tempo, v);
    }
    else if (!strcmp(id, "COMM") || !strcmp(id, "COM")) {
        if (len < 5) return;
        char desc[128];
        int enc = p[0];
        size_t u = enc_str(enc, p + 4, len - 4, desc, sizeof desc);
        if (strncasecmp(desc, "MusicMatch_", 11)) return;
        enc_str(enc, p + 4 + u, len - 4 - u, v, sizeof v);
        if (!strcasecmp(desc, "MusicMatch_Mood")) cp(t->mood, sizeof t->mood, v);
        else if (!strcasecmp(desc, "MusicMatch_Preference")) cp(t->pref, sizeof t->pref, v);
        else if (!strcasecmp(desc, "MusicMatch_Situation")) cp(t->situation, sizeof t->situation, v);
        else if (!strcasecmp(desc, "MusicMatch_Tempo")) cp(t->tempo, sizeof t->tempo, v);
    }
    else if (!strcmp(id, "WCOM") || !strcmp(id, "WCM")) { size_t l = strnlen((const char *)p, len); char u[300]; latin1_to_utf8(u, sizeof u, p, l); cp(t->commercial, sizeof t->commercial, u); }
    else if (!strcmp(id, "WOAR") || !strcmp(id, "WAR")) { size_t l = strnlen((const char *)p, len); char u[300]; latin1_to_utf8(u, sizeof u, p, l); cp(t->artist_url, sizeof t->artist_url, u); }
    else if (!strcmp(id, "WOAF") || !strcmp(id, "WAF")) { size_t l = strnlen((const char *)p, len); char u[300]; latin1_to_utf8(u, sizeof u, p, l); cp(t->file_url, sizeof t->file_url, u); }
}
typedef struct { char id[5]; unsigned char *p; size_t n; } rawf;
typedef struct { int ver; rawf *f; int n; unsigned char *buf; } v2tag;
static void v2_free(v2tag *v) { free(v->f); free(v->buf); memset(v, 0, sizeof *v); }
static int v2_load(FILE *f, v2tag *v)
{
    memset(v, 0, sizeof *v);
    unsigned char h[10];
    if (fseeko(f, 0, SEEK_SET) || fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) return 0;
    int ver = h[3];
    size_t size = ((size_t)(h[6] & 127) << 21) | ((size_t)(h[7] & 127) << 14) | ((size_t)(h[8] & 127) << 7) | (h[9] & 127);
    if (size > (16u << 20) || ver < 2 || ver > 4) return 0;
    unsigned char *b = malloc(size + 1);
    if (!b || fread(b, 1, size, f) != size) { free(b); return 0; }
    if ((h[5] & 0x80) && ver < 4) {
        size_t o = 0;
        for (size_t i = 0; i < size; i++) { b[o++] = b[i]; if (b[i] == 0xff && i + 1 < size && b[i + 1] == 0) i++; }
        size = o;
    }
    size_t i = 0;
    if ((h[5] & 0x40) && ver >= 3 && size >= 4) {
        size_t el = ver == 4 ? (((size_t)(b[0] & 127) << 21) | ((size_t)(b[1] & 127) << 14) | ((size_t)(b[2] & 127) << 7) | (b[3] & 127))
                             : ((size_t)b[0] << 24 | (size_t)b[1] << 16 | (size_t)b[2] << 8 | b[3]) + 4;
        i = el;
    }
    v->ver = ver; v->buf = b;
    int idl = ver == 2 ? 3 : 4, hl = ver == 2 ? 6 : 10;
    while (i + (size_t)hl <= size && b[i]) {
        rawf r = { { 0 }, NULL, 0 };
        memcpy(r.id, b + i, (size_t)idl);
        size_t fl;
        if (ver == 2) fl = (size_t)b[i + 3] << 16 | (size_t)b[i + 4] << 8 | b[i + 5];
        else if (ver == 4) fl = ((size_t)(b[i + 4] & 127) << 21) | ((size_t)(b[i + 5] & 127) << 14) | ((size_t)(b[i + 6] & 127) << 7) | (b[i + 7] & 127);
        else fl = (size_t)b[i + 4] << 24 | (size_t)b[i + 5] << 16 | (size_t)b[i + 6] << 8 | b[i + 7];
        unsigned fmt = ver >= 3 ? b[i + 9] : 0;
        i += (size_t)hl;
        if (fl > size - i) break;
        r.p = b + i; r.n = fl;
        if (ver == 4 && (fmt & 1) && fl >= 4) { r.p += 4; r.n -= 4; }
        if (ver == 4 && (fmt & 2)) {
            size_t o = 0;
            for (size_t k = 0; k < r.n; k++) { r.p[o++] = r.p[k]; if (r.p[k] == 0xff && k + 1 < r.n && r.p[k + 1] == 0) k++; }
            r.n = o;
        }
        if (!(ver == 3 && (fmt & 0xc0)) && !(ver == 4 && (fmt & 0x0c))) {
            v->f = realloc(v->f, (size_t)(v->n + 1) * sizeof *v->f);
            v->f[v->n++] = r;
        }
        i += fl;
    }
    return 1;
}
static int read_v2(FILE *f, mm_tag *t)
{
    v2tag v;
    if (!v2_load(f, &v)) return 0;
    for (int k = 0; k < v.n; k++) v2_frame(t, v.f[k].id, v.f[k].p, v.f[k].n);
    v2_free(&v);
    return 1;
}
static size_t enc_str(int enc, const unsigned char *p, size_t len, char *out, size_t n)
{
    unsigned char tmp[4096 + 2];
    size_t used;
    if (enc == 1 || enc == 2) {
        size_t k = 0;
        while (k + 1 < len && (p[k] || p[k + 1])) k += 2;
        used = k + 2 > len ? len : k + 2;
        if (k > sizeof tmp - 3) k = sizeof tmp - 3;
        tmp[0] = (unsigned char)enc; memcpy(tmp + 1, p, k); tmp[k + 1] = 0; tmp[k + 2] = 0;
        id3_str(out, n, tmp, k + 3);
    } else {
        size_t k = strnlen((const char *)p, len);
        used = k < len ? k + 1 : len;
        if (k > sizeof tmp - 2) k = sizeof tmp - 2;
        tmp[0] = (unsigned char)enc; memcpy(tmp + 1, p, k); tmp[k + 1] = 0;
        id3_str(out, n, tmp, k + 2);
    }
    return used;
}
static int comm_parse(const rawf *r, char *desc, size_t dn, char **text)
{
    if (r->n < 5) return -1;
    int enc = r->p[0];
    size_t u = enc_str(enc, r->p + 4, r->n - 4, desc, dn);
    size_t rest = r->n - 4 - u;
    size_t cap = rest * 3 / 2 + 8;
    *text = malloc(cap);
    unsigned char *tmp = malloc(rest + 3);
    tmp[0] = (unsigned char)enc; memcpy(tmp + 1, r->p + 4 + u, rest); tmp[rest + 1] = 0; tmp[rest + 2] = 0;
    if (enc == 0) { latin1_to_utf8(*text, cap, tmp + 1, strnlen((char *)tmp + 1, rest)); }
    else if (enc == 3) { size_t l = strnlen((char *)tmp + 1, rest); memcpy(*text, tmp + 1, l < cap - 1 ? l : cap - 1); (*text)[l < cap - 1 ? l : cap - 1] = 0; }
    else id3_str(*text, cap, tmp, rest + 3);
    free(tmp);
    return 0;
}
static int has_old_tag(FILE *f)
{
    unsigned char b[512];
    off_t sz;
    if (fseeko(f, 0, SEEK_END)) return 0;
    sz = ftello(f);
    if (sz < 600) return 0;
    if (fseeko(f, sz - 512 - 128, SEEK_SET) || fread(b, 1, 512, f) != 512) return 0;
    return memmem(b, 512, "Brava Software Inc.", 19) != NULL || memmem(b, 512, "18273645", 8) != NULL;
}
static void meta(char *d, size_t n, AVDictionary *m, const char *k)
{
    AVDictionaryEntry *e = av_dict_get(m, k, NULL, AV_DICT_IGNORE_SUFFIX * 0);
    if (e && e->value && !d[0]) cp(d, n, e->value);
}
static void ff_info(const char *path, mm_fileinfo *fi, int want_tags)
{
    AVFormatContext *fmt = NULL;
    av_log_set_level(AV_LOG_QUIET);
    if (avformat_open_input(&fmt, path, NULL, NULL) < 0) return;
    if (avformat_find_stream_info(fmt, NULL) >= 0) {
        if (fmt->duration > 0) fi->ms = (int)(fmt->duration / 1000);
        if (fmt->bit_rate > 0) fi->kbps = (int)(fmt->bit_rate / 1000);
        int si = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
        if (si >= 0) {
            AVCodecParameters *cp_ = fmt->streams[si]->codecpar;
            if (cp_->bit_rate > 0) fi->kbps = (int)(cp_->bit_rate / 1000);
            snprintf(fi->t.mode, sizeof fi->t.mode, "%s", cp_->ch_layout.nb_channels == 1 ? "Mono" : "Stereo");
        }
        if (want_tags) {
            for (int pass = 0; pass < 2; pass++) {
                AVDictionary *m = pass == 0 ? fmt->metadata : si >= 0 ? fmt->streams[si]->metadata : NULL;
                if (!m) continue;
                meta(fi->t.title, sizeof fi->t.title, m, "title");
                meta(fi->t.artist, sizeof fi->t.artist, m, "artist");
                meta(fi->t.artist, sizeof fi->t.artist, m, "author");
                meta(fi->t.album, sizeof fi->t.album, m, "album");
                meta(fi->t.album_artist, sizeof fi->t.album_artist, m, "album_artist");
                meta(fi->t.album_artist, sizeof fi->t.album_artist, m, "ALBUMARTIST");
                meta(fi->t.album_artist, sizeof fi->t.album_artist, m, "ALBUM ARTIST");
                meta(fi->t.album_artist, sizeof fi->t.album_artist, m, "IAAR");
                meta(fi->t.commercial, sizeof fi->t.commercial, m, "MusicMatch_BuyCDURL");
                meta(fi->t.artist_url, sizeof fi->t.artist_url, m, "MusicMatch_ArtistURL");
                meta(fi->t.file_url, sizeof fi->t.file_url, m, "MusicMatch_AudioFileURL");
                char g[64] = ""; meta(g, sizeof g, m, "genre");
                if (g[0] && !fi->t.genre[0]) genre_text(fi->t.genre, sizeof fi->t.genre, g);
                AVDictionaryEntry *e;
                if (!fi->t.track && (e = av_dict_get(m, "track", NULL, 0))) fi->t.track = atoi(e->value);
                if (!fi->t.year && (e = av_dict_get(m, "date", NULL, 0))) fi->t.year = atoi(e->value);
                if (!fi->t.year && (e = av_dict_get(m, "year", NULL, 0))) fi->t.year = atoi(e->value);
                if (!fi->t.year && (e = av_dict_get(m, "WM/Year", NULL, 0))) fi->t.year = atoi(e->value);
                meta(fi->t.mood, sizeof fi->t.mood, m, "MusicMatch_Mood");
                meta(fi->t.pref, sizeof fi->t.pref, m, "MusicMatch_Preference");
                meta(fi->t.situation, sizeof fi->t.situation, m, "MusicMatch_Situation");
                meta(fi->t.tempo, sizeof fi->t.tempo, m, "MusicMatch_Tempo");
            }
        }
    }
    avformat_close_input(&fmt);
}
int mm_tags_read(const char *path, mm_fileinfo *fi)
{
    memset(fi, 0, sizeof *fi);
    const char *ext = strrchr(path, '.');
    int mp3 = ext && (!strcasecmp(ext, ".mp3") || !strcasecmp(ext, ".mp2") || !strcasecmp(ext, ".mpa"));
    if (mp3) {
        FILE *f = fopen(path, "rb");
        if (!f) return -1;
        fi->has_v2 = read_v2(f, &fi->v2);
        fi->has_v1 = read_v1(f, &fi->v1);
        fi->has_old = has_old_tag(f);
        fclose(f);
        fi->t = fi->has_v2 ? fi->v2 : fi->v1;
        if (fi->has_v2 && fi->has_v1) {
            if (!fi->t.title[0]) cp(fi->t.title, sizeof fi->t.title, fi->v1.title);
            if (!fi->t.artist[0]) cp(fi->t.artist, sizeof fi->t.artist, fi->v1.artist);
            if (!fi->t.album[0]) cp(fi->t.album, sizeof fi->t.album, fi->v1.album);
            if (!fi->t.genre[0]) cp(fi->t.genre, sizeof fi->t.genre, fi->v1.genre);
            if (!fi->t.year) fi->t.year = fi->v1.year;
            if (!fi->t.track) fi->t.track = fi->v1.track;
        }
    }
    ff_info(path, fi, !mp3);
    if (access(path, R_OK)) return -1;
    return 0;
}
int mm_tags_mismatch(const mm_fileinfo *fi)
{
    if (!fi->has_v1 || !fi->has_v2) return 0;
    const mm_tag *a = &fi->v1, *b = &fi->v2;
    return strncmp(a->title, b->title, 30) || strncmp(a->artist, b->artist, 30) || strncmp(a->album, b->album, 30) ||
           (a->year && b->year && a->year != b->year) || (a->track && b->track && a->track != b->track) ||
           (a->genre[0] && b->genre[0] && strcasecmp(a->genre, b->genre));
}
void mm_tag_field(const mm_tag *t, int field, char *out, size_t n)
{
    out[0] = 0;
    switch (field) {
    case MM_F_TITLE: cp(out, n, t->title); break;
    case MM_F_ALBUM: cp(out, n, t->album); break;
    case MM_F_ARTIST: cp(out, n, t->artist); break;
    case MM_F_TRACKNO: if (t->track > 0) snprintf(out, n, "%d", t->track); break;
    case MM_F_MODE: cp(out, n, t->mode); break;
    case MM_F_GENRE: cp(out, n, t->genre); break;
    case MM_F_MOOD: cp(out, n, t->mood); break;
    case MM_F_PREF: cp(out, n, t->pref); break;
    case MM_F_SITUATION: cp(out, n, t->situation); break;
    case MM_F_TEMPO: cp(out, n, t->tempo); break;
    case MM_F_YEAR: if (t->year > 0) snprintf(out, n, "%d", t->year); break;
    case MM_F_COMMERCIAL: cp(out, n, t->commercial); break;
    case MM_F_ARTISTURL: cp(out, n, t->artist_url); break;
    case MM_F_FILEURL: cp(out, n, t->file_url); break;
    default: break;
    }
}
typedef struct { unsigned char *b; size_t n, cap; int ver; } fbuf;
static void fb_need(fbuf *f, size_t k) { if (f->n + k > f->cap) { f->cap = (f->n + k) * 2 + 1024; f->b = realloc(f->b, f->cap); } }
static void fb_put(fbuf *f, const void *p, size_t k) { fb_need(f, k); memcpy(f->b + f->n, p, k); f->n += k; }
static void fb_byte(fbuf *f, int c) { unsigned char x = (unsigned char)c; fb_put(f, &x, 1); }
static size_t fb_begin(fbuf *f, const char *id) { size_t at = f->n; fb_put(f, id, 4); fb_put(f, "\0\0\0\0\0\0", 6); return at; }
static void fb_end(fbuf *f, size_t at)
{
    size_t k = f->n - at - 10;
    unsigned char *h = f->b + at + 4;
    if (f->ver == 4) { h[0] = (unsigned char)(k >> 21 & 127); h[1] = (unsigned char)(k >> 14 & 127); h[2] = (unsigned char)(k >> 7 & 127); h[3] = (unsigned char)(k & 127); }
    else { h[0] = (unsigned char)(k >> 24); h[1] = (unsigned char)(k >> 16); h[2] = (unsigned char)(k >> 8); h[3] = (unsigned char)k; }
}
static void fb_u16(fbuf *f, const char *val, int bom, int term)
{
    if (bom) { fb_byte(f, 0xff); fb_byte(f, 0xfe); }
    const unsigned char *s = (const unsigned char *)val;
    while (*s) {
        unsigned c = *s++;
        if (c >= 0xf0 && s[0] && s[1] && s[2]) { c = ((c & 7) << 18) | ((s[0] & 63u) << 12) | ((s[1] & 63u) << 6) | (s[2] & 63u); s += 3; }
        else if (c >= 0xe0 && s[0] && s[1]) { c = ((c & 15) << 12) | ((s[0] & 63u) << 6) | (s[1] & 63u); s += 2; }
        else if (c >= 0xc0 && s[0]) { c = ((c & 31) << 6) | (s[0] & 63u); s += 1; }
        if (c >= 0x10000) { c -= 0x10000; unsigned hi = 0xd800 + (c >> 10), lo = 0xdc00 + (c & 0x3ff); fb_byte(f, (int)(hi & 255)); fb_byte(f, (int)(hi >> 8)); fb_byte(f, (int)(lo & 255)); fb_byte(f, (int)(lo >> 8)); }
        else { fb_byte(f, (int)(c & 255)); fb_byte(f, (int)(c >> 8)); }
    }
    if (term) { fb_byte(f, 0); fb_byte(f, 0); }
}
static int ascii_only(const char *s) { for (; *s; s++) if ((unsigned char)*s >= 0x80) return 0; return 1; }
static void frame_text(fbuf *f, const char *id, const char *val)
{
    if (!val || !*val) return;
    size_t at = fb_begin(f, id);
    fb_byte(f, 1);
    fb_u16(f, val, 1, 1);
    fb_end(f, at);
}
static void frame_comm(fbuf *f, const char *id, const char *desc, const char *val)
{
    if (!val || !*val) return;
    int u = !(ascii_only(desc) && ascii_only(val));
    size_t at = fb_begin(f, id);
    fb_byte(f, u);
    fb_put(f, "eng", 3);
    if (u) { fb_u16(f, desc, 1, 1); fb_u16(f, val, 1, 0); }
    else { fb_put(f, desc, strlen(desc) + 1); fb_put(f, val, strlen(val)); }
    fb_end(f, at);
}
static void frame_url(fbuf *f, const char *id, const char *val)
{
    if (!val || !*val) return;
    size_t at = fb_begin(f, id);
    fb_put(f, val, strlen(val));
    fb_end(f, at);
}
static void frame_apic(fbuf *f, const char *mime, const unsigned char *data, size_t n)
{
    if (!data || !n) return;
    size_t at = fb_begin(f, "APIC");
    fb_byte(f, 0);
    fb_put(f, mime && *mime ? mime : "image/jpeg", strlen(mime && *mime ? mime : "image/jpeg") + 1);
    fb_byte(f, 3);
    fb_byte(f, 0);
    fb_put(f, data, n);
    fb_end(f, at);
}
static int frame_desc_is(const rawf *r, const char *d, int txxx)
{
    char desc[128];
    if (txxx) { if (r->n < 2) return 0; enc_str(r->p[0], r->p + 1, r->n - 1, desc, sizeof desc); }
    else { if (r->n < 5) return 0; enc_str(r->p[0], r->p + 4, r->n - 4, desc, sizeof desc); }
    if (!d) return !strncasecmp(desc, "MusicMatch_", 11) && strcasecmp(desc, "MusicMatch_Bio");
    return !strcasecmp(desc, d);
}
static unsigned frame_field(const rawf *r)
{
    static const struct { const char *id; unsigned f; } map[] = {
        { "TIT2", MM_TF_TITLE }, { "TPE1", MM_TF_ARTIST }, { "TALB", MM_TF_ALBUM }, { "TPE2", MM_TF_AARTIST },
        { "TRCK", MM_TF_TRACK }, { "TYER", MM_TF_YEAR }, { "TDRC", MM_TF_YEAR }, { "TCON", MM_TF_GENRE },
        { "WCOM", MM_TF_COMMERCIAL }, { "WOAR", MM_TF_ARTISTURL }, { "WOAF", MM_TF_FILEURL } };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) if (!strcmp(r->id, map[i].id)) return map[i].f;
    int txxx = !strcmp(r->id, "TXXX");
    if (txxx || !strcmp(r->id, "COMM")) {
        if (frame_desc_is(r, "MusicMatch_Mood", txxx)) return MM_TF_MOOD;
        if (frame_desc_is(r, "MusicMatch_Preference", txxx)) return MM_TF_PREF;
        if (frame_desc_is(r, "MusicMatch_Situation", txxx)) return MM_TF_SITUATION;
        if (frame_desc_is(r, "MusicMatch_Tempo", txxx)) return MM_TF_TEMPO;
    }
    return 0;
}
static int apic_type(const rawf *r)
{
    if (r->n < 4) return -1;
    size_t ml = strnlen((const char *)r->p + 1, r->n - 1);
    return 1 + ml + 1 < r->n ? r->p[1 + ml + 1] : -1;
}
static int owned(const rawf *r, unsigned fields, int xwhich, int have_front)
{
    unsigned ff = frame_field(r);
    if (ff && (fields & ff)) return 1;
    if ((xwhich & MM_TX_LYRICS) && !strcmp(r->id, "USLT")) return 1;
    if ((xwhich & MM_TX_NOTES) && !strcmp(r->id, "COMM") && frame_desc_is(r, "", 0)) return 1;
    if ((xwhich & MM_TX_BIO) && !strcmp(r->id, "COMM") && frame_desc_is(r, "MusicMatch_Bio", 0)) return 1;
    if ((xwhich & MM_TX_ART) && !strcmp(r->id, "APIC")) {
        int t = apic_type(r);
        return have_front ? t == 3 : (t == 0 || t < 0);
    }
    return 0;
}
static void basic_frames(fbuf *f, const mm_tag *s, unsigned fields, const char *old_trck)
{
    char trk[32] = "", yr[16] = "";
    const char *sl = old_trck ? strchr(old_trck, '/') : NULL;
    if (s->track > 0) snprintf(trk, sizeof trk, "%d%s", s->track, sl ? sl : "");
    if (s->year > 0) snprintf(yr, sizeof yr, "%d", s->year);
    if (fields & MM_TF_TITLE) frame_text(f, "TIT2", s->title);
    if (fields & MM_TF_ARTIST) frame_text(f, "TPE1", s->artist);
    if (fields & MM_TF_ALBUM) frame_text(f, "TALB", s->album);
    if (fields & MM_TF_AARTIST) frame_text(f, "TPE2", s->album_artist);
    if (fields & MM_TF_TRACK) frame_text(f, "TRCK", trk);
    if (fields & MM_TF_YEAR) frame_text(f, f->ver == 4 ? "TDRC" : "TYER", yr);
    if (fields & MM_TF_GENRE) frame_text(f, "TCON", s->genre);
    if (fields & MM_TF_MOOD) frame_comm(f, "COMM", "MusicMatch_Mood", s->mood);
    if (fields & MM_TF_PREF) frame_comm(f, "COMM", "MusicMatch_Preference", s->pref);
    if (fields & MM_TF_SITUATION) frame_comm(f, "COMM", "MusicMatch_Situation", s->situation);
    if (fields & MM_TF_TEMPO) frame_comm(f, "COMM", "MusicMatch_Tempo", s->tempo);
    if (fields & MM_TF_COMMERCIAL) frame_url(f, "WCOM", s->commercial);
    if (fields & MM_TF_ARTISTURL) frame_url(f, "WOAR", s->artist_url);
    if (fields & MM_TF_FILEURL) frame_url(f, "WOAF", s->file_url);
}
static void extra_frames(fbuf *f, const mm_tagx *x, int which)
{
    if (which & MM_TX_LYRICS) frame_comm(f, "USLT", "", x->lyrics);
    if (which & MM_TX_NOTES) frame_comm(f, "COMM", "", x->notes);
    if (which & MM_TX_BIO) frame_comm(f, "COMM", "MusicMatch_Bio", x->bio);
    if (which & MM_TX_ART) frame_apic(f, x->art_mime, x->art, x->artn);
}
static unsigned char *build_v2_mem(const unsigned char *old, size_t oldn, unsigned fields, const mm_tag *basic,
                                   const mm_tagx *x, int xwhich, size_t *len)
{
    v2tag v;
    int have = 0;
    if (old && oldn >= 10) {
        FILE *m = fmemopen((void *)old, oldn, "rb");
        if (m) { have = v2_load(m, &v); fclose(m); }
    }
    fbuf f = { NULL, 0, 0, have && v.ver == 4 ? 4 : 3 };
    fb_put(&f, "ID3\3\0\0\0\0\0\0", 10);
    if (f.ver == 4) f.b[3] = 4;
    char old_trck[64] = "";
    int have_front = 0;
    if (have && v.ver >= 3)
        for (int k = 0; k < v.n; k++) {
            if (!strcmp(v.f[k].id, "TRCK")) id3_str(old_trck, sizeof old_trck, v.f[k].p, v.f[k].n);
            if (!strcmp(v.f[k].id, "APIC") && apic_type(&v.f[k]) == 3) have_front = 1;
        }
    if (basic) basic_frames(&f, basic, fields, old_trck);
    if (x) extra_frames(&f, x, xwhich);
    if (have && v.ver >= 3)
        for (int k = 0; k < v.n; k++) {
            if (owned(&v.f[k], basic ? fields : 0, x ? xwhich : 0, have_front)) continue;
            size_t at = fb_begin(&f, v.f[k].id);
            fb_put(&f, v.f[k].p, v.f[k].n);
            fb_end(&f, at);
        }
    if (have) v2_free(&v);
    fb_need(&f, 512); memset(f.b + f.n, 0, 512); f.n += 512;
    size_t body = f.n - 10;
    f.b[6] = (unsigned char)((body >> 21) & 127); f.b[7] = (unsigned char)((body >> 14) & 127);
    f.b[8] = (unsigned char)((body >> 7) & 127); f.b[9] = (unsigned char)(body & 127);
    *len = f.n;
    return f.b;
}
static unsigned char *v2_bytes(FILE *f, size_t *n)
{
    unsigned char h[10];
    *n = 0;
    if (!f || fseeko(f, 0, SEEK_SET) || fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) return NULL;
    size_t sz = 10 + (size_t)(((h[6] & 127) << 21) | ((h[7] & 127) << 14) | ((h[8] & 127) << 7) | (h[9] & 127)) + ((h[5] & 0x10) ? 10 : 0);
    unsigned char *b = malloc(sz);
    if (!b) return NULL;
    memcpy(b, h, 10);
    if (fread(b + 10, 1, sz - 10, f) != sz - 10) { free(b); return NULL; }
    *n = sz;
    return b;
}
static unsigned char *build_v2(FILE *old, unsigned fields, const mm_tag *basic, const mm_tagx *x, int xwhich, size_t *len)
{
    size_t on;
    unsigned char *ob = v2_bytes(old, &on);
    unsigned char *r = build_v2_mem(ob, on, fields, basic, x, xwhich, len);
    free(ob);
    return r;
}
unsigned char *mm_id3v2_update(const unsigned char *old, size_t oldn, const mm_tag *t, unsigned fields,
                               const mm_tagx *x, int xwhich, size_t *len)
{
    return build_v2_mem(old, oldn, fields, t, x, xwhich, len);
}
static int audio_span(FILE *f, off_t *start, off_t *end)
{
    unsigned char h[10];
    if (fseeko(f, 0, SEEK_END)) return -1;
    *end = ftello(f);
    *start = 0;
    if (fseeko(f, 0, SEEK_SET) == 0 && fread(h, 1, 10, f) == 10 && !memcmp(h, "ID3", 3))
        *start = 10 + (off_t)(((h[6] & 127) << 21) | ((h[7] & 127) << 14) | ((h[8] & 127) << 7) | (h[9] & 127)) + ((h[5] & 0x10) ? 10 : 0);
    unsigned char t[3];
    if (*end >= 128 && fseeko(f, *end - 128, SEEK_SET) == 0 && fread(t, 1, 3, f) == 3 && !memcmp(t, "TAG", 3)) *end -= 128;
    return *start <= *end ? 0 : -1;
}
static int rewrite(const char *path, const unsigned char *v2, size_t v2n, const unsigned char *v1, char *err, size_t errn)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errn, "%s: %s", path, strerror(errno)); return -1; }
    off_t a, e;
    if (audio_span(f, &a, &e)) { fclose(f); snprintf(err, errn, "%s: not an MP3 file", path); return -1; }
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.mfmb-tag", path);
    FILE *o = fopen(tmp, "wb");
    if (!o) { fclose(f); snprintf(err, errn, "%s: %s", tmp, strerror(errno)); return -1; }
    int ok = 1;
    if (v2n && fwrite(v2, 1, v2n, o) != v2n) ok = 0;
    fseeko(f, a, SEEK_SET);
    char buf[65536];
    off_t left = e - a;
    while (ok && left > 0) {
        size_t r = fread(buf, 1, left < (off_t)sizeof buf ? (size_t)left : sizeof buf, f);
        if (!r) { ok = 0; break; }
        if (fwrite(buf, 1, r, o) != r) ok = 0;
        left -= (off_t)r;
    }
    if (ok && v1 && fwrite(v1, 1, 128, o) != 128) ok = 0;
    fclose(f);
    if (fclose(o) || !ok) { unlink(tmp); snprintf(err, errn, "%s: write failed", path); return -1; }
    struct stat st;
    if (stat(path, &st) == 0) chmod(tmp, st.st_mode & 07777);
    if (rename(tmp, path)) { unlink(tmp); snprintf(err, errn, "%s: %s", path, strerror(errno)); return -1; }
    return 0;
}
static void v1_put(unsigned char *d, const char *s, size_t n)
{
    memset(d, 0, n);
    size_t k = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p && k < n) {
        unsigned c = *p++;
        if (c >= 0xc0 && (c & 0xe0) == 0xc0 && *p) { c = ((c & 31) << 6) | (*p++ & 63u); }
        else if (c >= 0xe0) { while ((*p & 0xc0) == 0x80) p++; c = '?'; }
        d[k++] = (unsigned char)(c < 256 ? c : '?');
    }
}
static void v1_build(unsigned char *t1, const mm_tag *s)
{
    memset(t1, 0, 128);
    memcpy(t1, "TAG", 3);
    v1_put(t1 + 3, s->title, 30); v1_put(t1 + 33, s->artist, 30); v1_put(t1 + 63, s->album, 30);
    char y[8] = ""; if (s->year > 0) snprintf(y, sizeof y, "%04d", s->year % 10000);
    v1_put(t1 + 93, y, 4);
    t1[125] = 0; t1[126] = (unsigned char)(s->track > 0 && s->track < 256 ? s->track : 0);
    int g = mm_genre_index(s->genre);
    t1[127] = (unsigned char)(g >= 0 && g < 255 ? g : 255);
}
int mm_tags_write_mp3(const char *path, const mm_tag *t, int v1, int v2, char *err, size_t errn)
{
    mm_fileinfo old;
    mm_tags_read(path, &old);
    unsigned char *b = NULL; size_t n = 0;
    if (v2 || old.has_v2) {
        FILE *of = fopen(path, "rb");
        b = build_v2(of, v2 ? MM_TF_ALL : 0, v2 ? t : NULL, NULL, 0, &n);
        if (of) fclose(of);
    }
    unsigned char t1[128], *pv1 = NULL;
    if (v1 || old.has_v1) { v1_build(t1, v1 ? t : &old.v1); pv1 = t1; }
    int r = rewrite(path, b, n, pv1, err, errn);
    free(b);
    return r;
}
int mm_tags_remove_mp3(const char *path, int v1, int v2)
{
    mm_fileinfo old;
    if (mm_tags_read(path, &old)) return -1;
    char err[256];
    unsigned char *b = NULL, t1[128], *pv1 = NULL;
    size_t n = 0;
    if (!v2 && old.has_v2) { FILE *of = fopen(path, "rb"); b = build_v2(of, 0, NULL, NULL, 0, &n); if (of) fclose(of); }
    if (!v1 && old.has_v1) { v1_build(t1, &old.v1); pv1 = t1; }
    int r = rewrite(path, b, n, pv1, err, sizeof err);
    free(b);
    return r;
}
static int is_mp3_name(const char *path)
{
    const char *e = strrchr(path, '.');
    return e && !strcasecmp(e, ".mp3");
}
static char *ff_text(AVFormatContext *fc, const char *const *keys)
{
    for (int k = 0; keys[k]; k++)
        for (int pass = -1; pass < (int)fc->nb_streams; pass++) {
            AVDictionary *m = pass < 0 ? fc->metadata : fc->streams[pass]->metadata;
            AVDictionaryEntry *e = m ? av_dict_get(m, keys[k], NULL, 0) : NULL;
            if (e && e->value && e->value[0]) return strdup(e->value);
        }
    return NULL;
}
static int read_x_ff(const char *path, mm_tagx *x)
{
    AVFormatContext *fc = NULL;
    av_log_set_level(AV_LOG_QUIET);
    if (avformat_open_input(&fc, path, NULL, NULL) < 0) return -1;
    avformat_find_stream_info(fc, NULL);
    static const char *const k_lyr[] = { "LYRICS", "WM/Lyrics", "UNSYNCEDLYRICS", NULL };
    static const char *const k_not[] = { "comment", "DESCRIPTION", NULL };
    static const char *const k_bio[] = { "MusicMatch_Bio", NULL };
    x->lyrics = ff_text(fc, k_lyr);
    x->notes = ff_text(fc, k_not);
    x->bio = ff_text(fc, k_bio);
    int best = -1, bf = 0;
    for (unsigned i = 0; i < fc->nb_streams; i++) {
        AVStream *st = fc->streams[i];
        if (!(st->disposition & AV_DISPOSITION_ATTACHED_PIC) || st->attached_pic.size <= 0) continue;
        AVDictionaryEntry *c = av_dict_get(st->metadata, "comment", NULL, 0);
        int front = c && strcasestr(c->value, "front");
        if (best < 0 || (front && !bf)) { best = (int)i; bf = front; }
    }
    if (best >= 0) {
        AVStream *st = fc->streams[best];
        x->artn = (size_t)st->attached_pic.size;
        x->art = malloc(x->artn);
        if (x->art) memcpy(x->art, st->attached_pic.data, x->artn); else x->artn = 0;
        const char *mime = st->codecpar->codec_id == AV_CODEC_ID_PNG ? "image/png" : st->codecpar->codec_id == AV_CODEC_ID_GIF ? "image/gif"
                         : st->codecpar->codec_id == AV_CODEC_ID_BMP ? "image/bmp" : "image/jpeg";
        snprintf(x->art_mime, sizeof x->art_mime, "%s", mime);
    }
    avformat_close_input(&fc);
    return 0;
}
int mm_tags_read_x(const char *path, mm_tagx *x)
{
    memset(x, 0, sizeof *x);
    if (!is_mp3_name(path) && mm_tag_format(path) != MM_FMT_MP3) return read_x_ff(path, x);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    v2tag v;
    if (!v2_load(f, &v)) { fclose(f); return 0; }
    fclose(f);
    for (int k = 0; k < v.n; k++) {
        rawf *r = &v.f[k];
        char desc[128], *text = NULL;
        if (!strcmp(r->id, "USLT") && !x->lyrics && !comm_parse(r, desc, sizeof desc, &text)) { x->lyrics = text; continue; }
        if (!strcmp(r->id, "COMM") && !comm_parse(r, desc, sizeof desc, &text)) {
            if (!desc[0] && !x->notes) { x->notes = text; continue; }
            if (!strcasecmp(desc, "MusicMatch_Bio") && !x->bio) { x->bio = text; continue; }
            free(text);
            continue;
        }
        if (!strcmp(r->id, "APIC") && r->n > 4 && (!x->art || (apic_type(r) == 3 && !x->art_front))) {
            size_t i = 1, ml = strnlen((char *)r->p + 1, r->n - 1);
            char mime[32];
            snprintf(mime, sizeof mime, "%.*s", (int)ml, (char *)r->p + 1);
            i += ml + 1;
            if (i + 1 >= r->n) continue;
            int type = r->p[i];
            i++;
            char d[256];
            i += enc_str(r->p[0], r->p + i, r->n - i, d, sizeof d);
            if (i >= r->n) continue;
            free(x->art);
            x->artn = r->n - i;
            x->art = malloc(x->artn);
            memcpy(x->art, r->p + i, x->artn);
            snprintf(x->art_mime, sizeof x->art_mime, "%s", mime);
            x->art_front = type == 3;
        }
    }
    v2_free(&v);
    return 0;
}
void mm_tagx_free(mm_tagx *x)
{
    free(x->lyrics); free(x->notes); free(x->bio); free(x->art);
    memset(x, 0, sizeof *x);
}
int mm_tags_write_mp3_fields(const char *path, const mm_tag *t, unsigned fields, const mm_tagx *x, int xwhich,
                             int v1, int v2, char *err, size_t errn)
{
    mm_fileinfo old;
    mm_tags_read(path, &old);
    unsigned char *b = NULL;
    size_t n = 0;
    if (v2 || old.has_v2) {
        FILE *of = fopen(path, "rb");
        b = build_v2(of, v2 ? fields : 0, v2 ? t : NULL, v2 ? x : NULL, v2 ? xwhich : 0, &n);
        if (of) fclose(of);
    }
    unsigned char t1[128], *pv1 = NULL;
    if (t && v1) { v1_build(t1, t); pv1 = t1; }
    else if (old.has_v1) { v1_build(t1, &old.v1); pv1 = t1; }
    int r = rewrite(path, b, n, pv1, err, errn);
    free(b);
    return r;
}
