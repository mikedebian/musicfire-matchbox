#define _GNU_SOURCE
#include "tags.h"
#include <FLAC/metadata.h>
#include <ogg/ogg.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
static const unsigned char asf_header[16] = { 0x30, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11, 0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C };
mm_tagfmt mm_tag_format(const char *path)
{
    unsigned char h[64] = { 0 };
    FILE *f = fopen(path, "rb");
    if (!f) return MM_FMT_UNKNOWN;
    size_t n = fread(h, 1, sizeof h, f);
    mm_tagfmt r = MM_FMT_UNKNOWN;
    if (n >= 4 && !memcmp(h, "fLaC", 4)) r = MM_FMT_FLAC;
    else if (n >= 36 && !memcmp(h, "OggS", 4)) {
        int segs = h[26];
        size_t at = 27 + (size_t)segs;
        if (at + 8 <= n && !memcmp(h + at, "OpusHead", 8)) r = MM_FMT_OPUS;
        else if (at + 7 <= n && h[at] == 1 && !memcmp(h + at + 1, "vorbis", 6)) r = MM_FMT_OGG_VORBIS;
        else if (at + 5 <= n && !memcmp(h + at, "\x7f" "FLAC", 5)) r = MM_FMT_UNKNOWN;
    } else if (n >= 16 && !memcmp(h, asf_header, 16)) r = MM_FMT_ASF;
    else if (n >= 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) r = MM_FMT_WAV;
    else if (n >= 3 && !memcmp(h, "ID3", 3)) r = MM_FMT_MP3;
    else if (n >= 2 && h[0] == 0xff && (h[1] & 0xe0) == 0xe0) r = MM_FMT_MP3;
    else {
        const char *e = strrchr(path, '.');
        if (e && (!strcasecmp(e, ".mp3") || !strcasecmp(e, ".mp2"))) r = MM_FMT_MP3;
    }
    fclose(f);
    return r;
}
const char *mm_tagfmt_name(mm_tagfmt f)
{
    switch (f) {
    case MM_FMT_MP3: return "MP3 (ID3)";
    case MM_FMT_FLAC: return "FLAC (Vorbis comments)";
    case MM_FMT_OGG_VORBIS: return "Ogg Vorbis (Vorbis comments)";
    case MM_FMT_OPUS: return "Opus (Vorbis comments)";
    case MM_FMT_ASF: return "Windows Media (ASF attributes)";
    case MM_FMT_WAV: return "WAV (RIFF INFO)";
    default: return "unknown";
    }
}
unsigned mm_tag_fields_supported(mm_tagfmt f)
{
    if (f == MM_FMT_WAV) return MM_TF_TITLE | MM_TF_ARTIST | MM_TF_ALBUM | MM_TF_AARTIST | MM_TF_GENRE | MM_TF_YEAR | MM_TF_TRACK;
    return f == MM_FMT_UNKNOWN ? 0 : MM_TF_ALL;
}
int mm_tag_extras_supported(mm_tagfmt f)
{
    if (f == MM_FMT_WAV) return MM_TX_NOTES;
    return f == MM_FMT_UNKNOWN ? 0 : MM_TX_LYRICS | MM_TX_NOTES | MM_TX_BIO | MM_TX_ART;
}
unsigned mm_tag_changes(const mm_tag *a, const mm_tag *b)
{
    unsigned m = 0;
    if (strcmp(a->title, b->title)) m |= MM_TF_TITLE;
    if (strcmp(a->artist, b->artist)) m |= MM_TF_ARTIST;
    if (strcmp(a->album, b->album)) m |= MM_TF_ALBUM;
    if (strcmp(a->album_artist, b->album_artist)) m |= MM_TF_AARTIST;
    if (strcmp(a->genre, b->genre)) m |= MM_TF_GENRE;
    if (a->year != b->year) m |= MM_TF_YEAR;
    if (a->track != b->track) m |= MM_TF_TRACK;
    if (strcmp(a->mood, b->mood)) m |= MM_TF_MOOD;
    if (strcmp(a->pref, b->pref)) m |= MM_TF_PREF;
    if (strcmp(a->situation, b->situation)) m |= MM_TF_SITUATION;
    if (strcmp(a->tempo, b->tempo)) m |= MM_TF_TEMPO;
    if (strcmp(a->commercial, b->commercial)) m |= MM_TF_COMMERCIAL;
    if (strcmp(a->artist_url, b->artist_url)) m |= MM_TF_ARTISTURL;
    if (strcmp(a->file_url, b->file_url)) m |= MM_TF_FILEURL;
    return m;
}
typedef struct { char **e; size_t *len; int n; } vclist;
static void vc_free(vclist *l) { for (int i = 0; i < l->n; i++) free(l->e[i]); free(l->e); free(l->len); memset(l, 0, sizeof *l); }
static int vc_add_raw(vclist *l, const char *p, size_t n)
{
    char **e = realloc(l->e, (size_t)(l->n + 1) * sizeof *e);
    size_t *ln = realloc(l->len, (size_t)(l->n + 1) * sizeof *ln);
    if (!e || !ln) { free(e == l->e ? NULL : e); return -1; }
    l->e = e; l->len = ln;
    char *c = malloc(n + 1);
    if (!c) return -1;
    memcpy(c, p, n); c[n] = 0;
    l->e[l->n] = c; l->len[l->n++] = n;
    return 0;
}
static int key_is(const char *entry, size_t n, const char *key)
{
    size_t k = strlen(key);
    return n > k && entry[k] == '=' && !strncasecmp(entry, key, k);
}
static const char *vc_get(const vclist *l, const char *key)
{
    for (int i = 0; i < l->n; i++) if (key_is(l->e[i], l->len[i], key)) return l->e[i] + strlen(key) + 1;
    return NULL;
}
static void vc_remove(vclist *l, const char *key)
{
    int w = 0;
    for (int i = 0; i < l->n; i++) {
        if (key_is(l->e[i], l->len[i], key)) { free(l->e[i]); continue; }
        l->e[w] = l->e[i]; l->len[w++] = l->len[i];
    }
    l->n = w;
}
static void vc_set(vclist *l, const char *key, const char *val)
{
    vc_remove(l, key);
    if (!val || !*val) return;
    size_t n = strlen(key) + 1 + strlen(val);
    char *b = malloc(n + 1);
    if (!b) return;
    snprintf(b, n + 1, "%s=%s", key, val);
    vc_add_raw(l, b, n);
    free(b);
}
static void track_text(char *out, size_t n, const char *old, int track)
{
    const char *sl = old ? strchr(old, '/') : NULL;
    if (track <= 0) out[0] = 0;
    else if (sl) snprintf(out, n, "%d%s", track, sl);
    else snprintf(out, n, "%d", track);
}
static void year_text(char *out, size_t n, const char *old, int year)
{
    (void)old;
    if (year <= 0) out[0] = 0; else snprintf(out, n, "%d", year);
}
static void apply_vorbis(vclist *l, const mm_tag *t, unsigned ch, const mm_tagx *x, int xw)
{
    char b[64];
    if (ch & MM_TF_TITLE) vc_set(l, "TITLE", t->title);
    if (ch & MM_TF_ARTIST) vc_set(l, "ARTIST", t->artist);
    if (ch & MM_TF_ALBUM) vc_set(l, "ALBUM", t->album);
    if (ch & MM_TF_AARTIST) { vc_remove(l, "ALBUM ARTIST"); vc_remove(l, "ALBUM_ARTIST"); vc_set(l, "ALBUMARTIST", t->album_artist); }
    if (ch & MM_TF_GENRE) vc_set(l, "GENRE", t->genre);
    if (ch & MM_TF_YEAR) { year_text(b, sizeof b, vc_get(l, "DATE"), t->year); vc_remove(l, "YEAR"); vc_set(l, "DATE", b); }
    if (ch & MM_TF_TRACK) { track_text(b, sizeof b, vc_get(l, "TRACKNUMBER"), t->track); vc_set(l, "TRACKNUMBER", b); }
    if (ch & MM_TF_MOOD) vc_set(l, "MUSICMATCH_MOOD", t->mood);
    if (ch & MM_TF_PREF) vc_set(l, "MUSICMATCH_PREFERENCE", t->pref);
    if (ch & MM_TF_SITUATION) vc_set(l, "MUSICMATCH_SITUATION", t->situation);
    if (ch & MM_TF_TEMPO) vc_set(l, "MUSICMATCH_TEMPO", t->tempo);
    if (ch & MM_TF_COMMERCIAL) vc_set(l, "MUSICMATCH_BUYCDURL", t->commercial);
    if (ch & MM_TF_ARTISTURL) vc_set(l, "MUSICMATCH_ARTISTURL", t->artist_url);
    if (ch & MM_TF_FILEURL) vc_set(l, "MUSICMATCH_AUDIOFILEURL", t->file_url);
    if (x && (xw & MM_TX_LYRICS)) { vc_remove(l, "UNSYNCEDLYRICS"); vc_set(l, "LYRICS", x->lyrics); }
    if (x && (xw & MM_TX_NOTES)) { vc_remove(l, "DESCRIPTION"); vc_set(l, "COMMENT", x->notes); }
    if (x && (xw & MM_TX_BIO)) vc_set(l, "MUSICMATCH_BIO", x->bio);
}
static void be32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static unsigned char *flac_picture(const mm_tagx *x, size_t *n)
{
    const char *mime = x->art_mime[0] ? x->art_mime : "image/jpeg";
    size_t ml = strlen(mime);
    *n = 32 + ml + x->artn;
    unsigned char *b = calloc(1, *n);
    if (!b) return NULL;
    be32(b, 3);
    be32(b + 4, (uint32_t)ml); memcpy(b + 8, mime, ml);
    size_t at = 8 + ml;
    be32(b + at, 0); at += 4;
    at += 16;
    be32(b + at, (uint32_t)x->artn); at += 4;
    memcpy(b + at, x->art, x->artn);
    return b;
}
static const char b64c[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static char *b64(const unsigned char *p, size_t n)
{
    char *o = malloc(4 * ((n + 2) / 3) + 1), *q = o;
    if (!o) return NULL;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        *q++ = b64c[v >> 18 & 63]; *q++ = b64c[v >> 12 & 63];
        *q++ = i + 1 < n ? b64c[v >> 6 & 63] : '='; *q++ = i + 2 < n ? b64c[v & 63] : '=';
    }
    *q = 0;
    return o;
}
static int b64v(int c) { const char *s = c ? strchr(b64c, c) : NULL; return s ? (int)(s - b64c) : -1; }
static int b64_pic_type(const char *s)
{
    unsigned char h[4]; int k = 0; uint32_t acc = 0; int bits = 0;
    for (; *s && k < 4; s++) {
        int v = b64v((unsigned char)*s);
        if (v < 0) continue;
        acc = acc << 6 | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; h[k++] = (unsigned char)(acc >> bits); }
    }
    return k == 4 ? (int)rd32(h) : -1;
}
static int replaces(int type, int have_front) { return have_front ? type == 3 : type == 0 || type < 0; }
static void apply_vorbis_picture(vclist *l, const mm_tagx *x)
{
    int have_front = 0;
    for (int i = 0; i < l->n; i++)
        if (key_is(l->e[i], l->len[i], "METADATA_BLOCK_PICTURE") && b64_pic_type(l->e[i] + 23) == 3) have_front = 1;
    int w = 0;
    for (int i = 0; i < l->n; i++) {
        if ((key_is(l->e[i], l->len[i], "METADATA_BLOCK_PICTURE") && replaces(b64_pic_type(l->e[i] + 23), have_front)) ||
            key_is(l->e[i], l->len[i], "COVERART") || key_is(l->e[i], l->len[i], "COVERARTMIME")) { free(l->e[i]); continue; }
        l->e[w] = l->e[i]; l->len[w++] = l->len[i];
    }
    l->n = w;
    if (!x->art || !x->artn) return;
    size_t n;
    unsigned char *p = flac_picture(x, &n);
    char *e = p ? b64(p, n) : NULL;
    free(p);
    if (e) { vc_set(l, "METADATA_BLOCK_PICTURE", e); free(e); }
}
static int write_flac(const char *path, const mm_tag *t, unsigned ch, const mm_tagx *x, int xw, char *err, size_t errn)
{
    FLAC__Metadata_Chain *c = FLAC__metadata_chain_new();
    if (!c) { snprintf(err, errn, "out of memory"); return -1; }
    if (!FLAC__metadata_chain_read(c, path)) {
        snprintf(err, errn, "%s", FLAC__Metadata_ChainStatusString[FLAC__metadata_chain_status(c)]);
        FLAC__metadata_chain_delete(c);
        return -1;
    }
    FLAC__Metadata_Iterator *it = FLAC__metadata_iterator_new();
    FLAC__metadata_iterator_init(it, c);
    FLAC__StreamMetadata *vc = NULL;
    int have_front = 0;
    do {
        FLAC__StreamMetadata *b = FLAC__metadata_iterator_get_block(it);
        if (b->type == FLAC__METADATA_TYPE_VORBIS_COMMENT && !vc) vc = b;
        if (b->type == FLAC__METADATA_TYPE_PICTURE && b->data.picture.type == FLAC__STREAM_METADATA_PICTURE_TYPE_FRONT_COVER) have_front = 1;
    } while (FLAC__metadata_iterator_next(it));
    int ok = 1;
    if (!vc) {
        vc = FLAC__metadata_object_new(FLAC__METADATA_TYPE_VORBIS_COMMENT);
        FLAC__metadata_iterator_init(it, c);
        if (!vc || !FLAC__metadata_iterator_insert_block_after(it, vc)) ok = 0;
    }
    if (ok) {
        vclist l = { 0 };
        for (FLAC__uint32 i = 0; i < vc->data.vorbis_comment.num_comments; i++)
            vc_add_raw(&l, (const char *)vc->data.vorbis_comment.comments[i].entry, vc->data.vorbis_comment.comments[i].length);
        apply_vorbis(&l, t, ch, x, xw);
        ok = FLAC__metadata_object_vorbiscomment_resize_comments(vc, 0);
        for (int i = 0; ok && i < l.n; i++) {
            FLAC__StreamMetadata_VorbisComment_Entry e = { (FLAC__uint32)l.len[i], (FLAC__byte *)l.e[i] };
            ok = FLAC__metadata_object_vorbiscomment_append_comment(vc, e, true);
        }
        vc_free(&l);
    }
    if (ok && x && (xw & MM_TX_ART)) {
        FLAC__metadata_iterator_init(it, c);
        int more = 1;
        while (more) {
            FLAC__StreamMetadata *b = FLAC__metadata_iterator_get_block(it);
            if (b->type == FLAC__METADATA_TYPE_PICTURE && replaces((int)b->data.picture.type, have_front)) {
                FLAC__metadata_iterator_delete_block(it, true);
            }
            more = FLAC__metadata_iterator_next(it);
        }
        if (x->art && x->artn) {
            FLAC__StreamMetadata *p = FLAC__metadata_object_new(FLAC__METADATA_TYPE_PICTURE);
            ok = p && FLAC__metadata_object_picture_set_mime_type(p, (char *)(x->art_mime[0] ? x->art_mime : "image/jpeg"), true) &&
                 FLAC__metadata_object_picture_set_description(p, (FLAC__byte *)"", true) &&
                 FLAC__metadata_object_picture_set_data(p, (FLAC__byte *)x->art, (FLAC__uint32)x->artn, true);
            if (ok) {
                p->data.picture.type = FLAC__STREAM_METADATA_PICTURE_TYPE_FRONT_COVER;
                FLAC__metadata_iterator_init(it, c);
                while (FLAC__metadata_iterator_next(it)) {}
                while (FLAC__metadata_iterator_get_block_type(it) == FLAC__METADATA_TYPE_PADDING && FLAC__metadata_iterator_prev(it)) {}
                ok = FLAC__metadata_iterator_insert_block_after(it, p);
            } else if (p) FLAC__metadata_object_delete(p);
        }
    }
    FLAC__metadata_iterator_delete(it);
    if (ok) {
        FLAC__metadata_chain_sort_padding(c);
        if (!FLAC__metadata_chain_write(c, true, true)) {
            snprintf(err, errn, "%s", FLAC__Metadata_ChainStatusString[FLAC__metadata_chain_status(c)]);
            ok = 0;
        }
    } else snprintf(err, errn, "the FLAC metadata could not be changed");
    FLAC__metadata_chain_delete(c);
    return ok ? 0 : -1;
}
typedef struct { unsigned char *p; size_t n; } blob;
static int comment_packet_parse(mm_tagfmt fmt, const blob *pk, vclist *l, blob *vendor, blob *tail)
{
    size_t at = fmt == MM_FMT_OPUS ? 8 : 7;
    const unsigned char *p = pk->p;
    size_t n = pk->n;
    if (n < at + 8) return -1;
    if (fmt == MM_FMT_OPUS ? memcmp(p, "OpusTags", 8) : (p[0] != 3 || memcmp(p + 1, "vorbis", 6))) return -1;
    uint32_t vl = (uint32_t)p[at] | (uint32_t)p[at + 1] << 8 | (uint32_t)p[at + 2] << 16 | (uint32_t)p[at + 3] << 24;
    at += 4;
    if (vl > n - at) return -1;
    vendor->p = (unsigned char *)p + at; vendor->n = vl;
    at += vl;
    if (at + 4 > n) return -1;
    uint32_t cnt = (uint32_t)p[at] | (uint32_t)p[at + 1] << 8 | (uint32_t)p[at + 2] << 16 | (uint32_t)p[at + 3] << 24;
    at += 4;
    for (uint32_t i = 0; i < cnt; i++) {
        if (at + 4 > n) return -1;
        uint32_t cl = (uint32_t)p[at] | (uint32_t)p[at + 1] << 8 | (uint32_t)p[at + 2] << 16 | (uint32_t)p[at + 3] << 24;
        at += 4;
        if (cl > n - at) return -1;
        vc_add_raw(l, (const char *)p + at, cl);
        at += cl;
    }
    tail->p = (unsigned char *)p + at; tail->n = n - at;
    if (fmt == MM_FMT_OPUS && tail->n && !(tail->p[0] & 1)) tail->n = 0;
    if (fmt == MM_FMT_OGG_VORBIS) tail->n = 0;
    return 0;
}
static unsigned char *comment_packet_build(mm_tagfmt fmt, const vclist *l, const blob *vendor, const blob *tail, size_t *n)
{
    size_t sz = (fmt == MM_FMT_OPUS ? 8 : 7) + 4 + vendor->n + 4 + tail->n + 1;
    for (int i = 0; i < l->n; i++) sz += 4 + l->len[i];
    unsigned char *b = malloc(sz), *q = b;
    if (!b) return NULL;
    if (fmt == MM_FMT_OPUS) { memcpy(q, "OpusTags", 8); q += 8; } else { *q++ = 3; memcpy(q, "vorbis", 6); q += 6; }
#define LE32(v) do { uint32_t _v = (uint32_t)(v); *q++ = (unsigned char)_v; *q++ = (unsigned char)(_v >> 8); *q++ = (unsigned char)(_v >> 16); *q++ = (unsigned char)(_v >> 24); } while (0)
    LE32(vendor->n); memcpy(q, vendor->p, vendor->n); q += vendor->n;
    LE32(l->n);
    for (int i = 0; i < l->n; i++) { LE32(l->len[i]); memcpy(q, l->e[i], l->len[i]); q += l->len[i]; }
#undef LE32
    if (fmt == MM_FMT_OGG_VORBIS) *q++ = 1;
    else if (tail->n) { memcpy(q, tail->p, tail->n); q += tail->n; }
    *n = (size_t)(q - b);
    return b;
}
static int write_page(FILE *o, const ogg_page *pg)
{
    return fwrite(pg->header, 1, (size_t)pg->header_len, o) == (size_t)pg->header_len &&
           fwrite(pg->body, 1, (size_t)pg->body_len, o) == (size_t)pg->body_len ? 0 : -1;
}
static int replace_file(const char *path, const char *tmp, char *err, size_t errn)
{
    struct stat st;
    if (stat(path, &st) == 0) chmod(tmp, st.st_mode & 07777);
    if (rename(tmp, path)) { snprintf(err, errn, "%s", strerror(errno)); unlink(tmp); return -1; }
    return 0;
}
static int write_ogg(const char *path, mm_tagfmt fmt, const mm_tag *t, unsigned ch, const mm_tagx *x, int xw, char *err, size_t errn)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errn, "%s", strerror(errno)); return -1; }
    int nhdr = fmt == MM_FMT_OPUS ? 2 : 3;
    ogg_sync_state oy; ogg_stream_state os; ogg_page og; ogg_packet op;
    ogg_sync_init(&oy);
    int serial = -1, inited = 0, got = 0, hdr_pages = 0, rc = -1;
    blob hp[3] = { { 0 } };
    long last_seq = -1;
    while (got < nhdr) {
        int r = ogg_sync_pageout(&oy, &og);
        if (r == 0) {
            char *b = ogg_sync_buffer(&oy, 65536);
            size_t k = fread(b, 1, 65536, f);
            if (!k) break;
            ogg_sync_wrote(&oy, (long)k);
            continue;
        }
        if (r < 0) { snprintf(err, errn, "damaged Ogg stream"); goto out; }
        if (!inited) { serial = ogg_page_serialno(&og); ogg_stream_init(&os, serial); inited = 1; }
        if (ogg_page_serialno(&og) != serial) { snprintf(err, errn, "several streams in one Ogg file: not written"); goto out; }
        if (ogg_page_pageno(&og) != hdr_pages) { snprintf(err, errn, "Ogg pages out of sequence"); goto out; }
        hdr_pages++;
        last_seq = ogg_page_pageno(&og);
        ogg_stream_pagein(&os, &og);
        while (got < nhdr && ogg_stream_packetout(&os, &op) == 1) {
            hp[got].p = malloc((size_t)op.bytes); hp[got].n = (size_t)op.bytes;
            if (!hp[got].p) goto out;
            memcpy(hp[got].p, op.packet, (size_t)op.bytes);
            got++;
        }
        if (got == nhdr) {
            if (ogg_stream_packetpeek(&os, NULL) == 1 || (og.header[26] && og.header[27 + og.header[26] - 1] == 255)) {
                snprintf(err, errn, "audio data shares a page with the headers: not written");
                goto out;
            }
        }
    }
    if (got < nhdr) { snprintf(err, errn, "not a complete Ogg %s stream", fmt == MM_FMT_OPUS ? "Opus" : "Vorbis"); goto out; }
    {
        vclist l = { 0 };
        blob vendor, tail;
        if (comment_packet_parse(fmt, &hp[1], &l, &vendor, &tail)) { vc_free(&l); snprintf(err, errn, "unreadable comment header"); goto out; }
        apply_vorbis(&l, t, ch, x, xw);
        if (x && (xw & MM_TX_ART)) apply_vorbis_picture(&l, x);
        size_t cn;
        unsigned char *cp = comment_packet_build(fmt, &l, &vendor, &tail, &cn);
        vc_free(&l);
        if (!cp) goto out;
        char tmp[1100];
        snprintf(tmp, sizeof tmp, "%s.mfmb-tag", path);
        FILE *o = fopen(tmp, "wb");
        if (!o) { free(cp); snprintf(err, errn, "%s", strerror(errno)); goto out; }
        ogg_stream_state ns;
        ogg_stream_init(&ns, serial);
        int ok = 1, new_pages = 0;
        for (int i = 0; i < nhdr; i++) {
            ogg_packet p = { 0 };
            p.packet = i == 1 ? cp : hp[i].p;
            p.bytes = (long)(i == 1 ? cn : hp[i].n);
            p.b_o_s = i == 0; p.packetno = i; p.granulepos = 0;
            ogg_stream_packetin(&ns, &p);
            if (i == 0 || i == nhdr - 1)
                while (ogg_stream_flush(&ns, &og)) { if (write_page(o, &og)) ok = 0; new_pages++; }
        }
        ogg_stream_clear(&ns);
        free(cp);
        long delta = (long)new_pages - hdr_pages;
        for (;;) {
            int r = ogg_sync_pageout(&oy, &og);
            if (r == 0) {
                char *b = ogg_sync_buffer(&oy, 65536);
                size_t k = fread(b, 1, 65536, f);
                if (!k) break;
                ogg_sync_wrote(&oy, (long)k);
                continue;
            }
            if (r < 0) { ok = 0; snprintf(err, errn, "damaged Ogg stream"); break; }
            if (ogg_page_serialno(&og) != serial) { ok = 0; snprintf(err, errn, "several streams in one Ogg file: not written"); break; }
            long seq = ogg_page_pageno(&og) + delta;
            og.header[18] = (unsigned char)seq; og.header[19] = (unsigned char)(seq >> 8);
            og.header[20] = (unsigned char)(seq >> 16); og.header[21] = (unsigned char)(seq >> 24);
            ogg_page_checksum_set(&og);
            if (write_page(o, &og)) { ok = 0; break; }
        }
        (void)last_seq;
        if (fclose(o)) ok = 0;
        if (!ok) { if (!err[0]) snprintf(err, errn, "write failed"); unlink(tmp); goto out; }
        if (replace_file(path, tmp, err, errn)) goto out;
        rc = 0;
    }
out:
    for (int i = 0; i < 3; i++) free(hp[i].p);
    if (inited) ogg_stream_clear(&os);
    ogg_sync_clear(&oy);
    fclose(f);
    return rc;
}
static const unsigned char g_cdo[16] = { 0x33, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11, 0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C };
static const unsigned char g_ecdo[16] = { 0x40, 0xA4, 0xD0, 0xD2, 0x07, 0xE3, 0xD2, 0x11, 0x97, 0xF0, 0x00, 0xA0, 0xC9, 0x5E, 0xA8, 0x50 };
static const unsigned char g_fprop[16] = { 0xA1, 0xDC, 0xAB, 0x8C, 0x47, 0xA9, 0xCF, 0x11, 0x8E, 0xE4, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65 };
static const unsigned char g_hext[16] = { 0xB5, 0x03, 0xBF, 0x5F, 0x2E, 0xA9, 0xCF, 0x11, 0x8E, 0xE3, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65 };
static const unsigned char g_meta[16] = { 0xEA, 0xCB, 0xF8, 0xC5, 0xAF, 0x5B, 0x77, 0x48, 0x84, 0x67, 0xAA, 0x8C, 0x44, 0xFA, 0x4C, 0xCA };
static const unsigned char g_mlib[16] = { 0x94, 0x1C, 0x23, 0x44, 0x98, 0x94, 0xD1, 0x49, 0xA1, 0x41, 0x1D, 0x13, 0x4E, 0x45, 0x70, 0x54 };
static uint64_t le64(const unsigned char *p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
static uint32_t le32r(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static unsigned le16r(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
typedef struct { unsigned char *b; size_t n, cap; } buf;
static int bput(buf *o, const void *p, size_t k)
{
    if (o->n + k > o->cap) { size_t nc = (o->n + k) * 2 + 256; unsigned char *nb = realloc(o->b, nc); if (!nb) return -1; o->b = nb; o->cap = nc; }
    memcpy(o->b + o->n, p, k); o->n += k;
    return 0;
}
static void bu16(buf *o, unsigned v) { unsigned char b[2] = { (unsigned char)v, (unsigned char)(v >> 8) }; bput(o, b, 2); }
static void bu32(buf *o, uint32_t v) { unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) }; bput(o, b, 4); }
static void bu64(buf *o, uint64_t v) { for (int i = 0; i < 8; i++) { unsigned char c = (unsigned char)(v >> (8 * i)); bput(o, &c, 1); } }
static size_t u16(buf *o, const char *s)
{
    size_t at = o->n;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned c = *p++;
        if (c >= 0xf0 && p[0] && p[1] && p[2]) { c = ((c & 7) << 18) | ((p[0] & 63u) << 12) | ((p[1] & 63u) << 6) | (p[2] & 63u); p += 3; }
        else if (c >= 0xe0 && p[0] && p[1]) { c = ((c & 15) << 12) | ((p[0] & 63u) << 6) | (p[1] & 63u); p += 2; }
        else if (c >= 0xc0 && p[0]) { c = ((c & 31) << 6) | (p[0] & 63u); p += 1; }
        if (c >= 0x10000) { c -= 0x10000; bu16(o, 0xd800 + (c >> 10)); bu16(o, 0xdc00 + (c & 0x3ff)); }
        else bu16(o, c);
    }
    bu16(o, 0);
    return o->n - at;
}
static char *u8(const unsigned char *p, size_t n)
{
    char *o = malloc(n * 2 + 1), *q = o;
    if (!o) return NULL;
    for (size_t i = 0; i + 1 < n; i += 2) {
        unsigned c = le16r(p + i);
        if (!c) break;
        if (c >= 0xd800 && c < 0xdc00 && i + 3 < n) { unsigned d = le16r(p + i + 2); if (d >= 0xdc00 && d < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00); i += 2; } }
        if (c < 0x80) *q++ = (char)c;
        else if (c < 0x800) { *q++ = (char)(0xc0 | c >> 6); *q++ = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { *q++ = (char)(0xe0 | c >> 12); *q++ = (char)(0x80 | (c >> 6 & 63)); *q++ = (char)(0x80 | (c & 63)); }
        else { *q++ = (char)(0xf0 | c >> 18); *q++ = (char)(0x80 | (c >> 12 & 63)); *q++ = (char)(0x80 | (c >> 6 & 63)); *q++ = (char)(0x80 | (c & 63)); }
    }
    *q = 0;
    return o;
}
typedef struct { char *name; unsigned type; unsigned char *val; size_t n; } asf_attr;
typedef struct { asf_attr *a; int n; } asf_attrs;
static void attrs_free(asf_attrs *s) { for (int i = 0; i < s->n; i++) { free(s->a[i].name); free(s->a[i].val); } free(s->a); memset(s, 0, sizeof *s); }
static void attr_del(asf_attrs *s, const char *name)
{
    int w = 0;
    for (int i = 0; i < s->n; i++) {
        if (!strcasecmp(s->a[i].name, name)) { free(s->a[i].name); free(s->a[i].val); continue; }
        s->a[w++] = s->a[i];
    }
    s->n = w;
}
static void attr_add(asf_attrs *s, const char *name, unsigned type, const unsigned char *val, size_t n)
{
    asf_attr *na = realloc(s->a, (size_t)(s->n + 1) * sizeof *na);
    if (!na) return;
    s->a = na;
    asf_attr *a = &s->a[s->n];
    a->name = strdup(name); a->type = type; a->val = malloc(n ? n : 1); a->n = n;
    if (!a->name || !a->val) { free(a->name); free(a->val); return; }
    memcpy(a->val, val, n);
    s->n++;
}
static void attr_str(asf_attrs *s, const char *name, const char *v)
{
    attr_del(s, name);
    if (!v || !*v) return;
    buf b = { 0 };
    u16(&b, v);
    attr_add(s, name, 0, b.b, b.n);
    free(b.b);
}
static char *attr_text(const asf_attrs *s, const char *name)
{
    for (int i = 0; i < s->n; i++) if (!strcasecmp(s->a[i].name, name) && s->a[i].type == 0) return u8(s->a[i].val, s->a[i].n);
    return NULL;
}
static int wm_pic_type(const asf_attr *a) { return a->type == 1 && a->n >= 5 ? a->val[0] : -1; }
static int write_asf(const char *path, const mm_tag *t, unsigned ch, const mm_tagx *x, int xw, char *err, size_t errn)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errn, "%s", strerror(errno)); return -1; }
    unsigned char hh[30];
    if (fread(hh, 1, 30, f) != 30 || memcmp(hh, asf_header, 16)) { fclose(f); snprintf(err, errn, "not an ASF file"); return -1; }
    uint64_t hsize = le64(hh + 16);
    uint32_t nobj = le32r(hh + 24);
    if (hsize < 30 || hsize > (64u << 20)) { fclose(f); snprintf(err, errn, "unusual ASF header"); return -1; }
    unsigned char *h = malloc((size_t)hsize);
    if (!h) { fclose(f); return -1; }
    memcpy(h, hh, 30);
    if (fread(h + 30, 1, (size_t)hsize - 30, f) != hsize - 30) { free(h); fclose(f); snprintf(err, errn, "truncated ASF header"); return -1; }
    char *cd[5] = { 0 };
    asf_attrs ex = { 0 };
    int have_cdo = 0, rc = -1;
    size_t at = 30;
    for (uint32_t i = 0; i < nobj && at + 24 <= hsize; i++) {
        uint64_t sz = le64(h + at + 16);
        if (sz < 24 || at + sz > hsize) break;
        const unsigned char *d = h + at + 24;
        size_t dn = (size_t)sz - 24;
        if (!memcmp(h + at, g_cdo, 16) && dn >= 10) {
            have_cdo = 1;
            size_t off = 10;
            for (int k = 0; k < 5; k++) {
                unsigned l = le16r(d + 2 * k);
                if (off + l > dn) break;
                cd[k] = u8(d + off, l);
                off += l;
            }
        } else if (!memcmp(h + at, g_ecdo, 16) && dn >= 2) {
            unsigned cnt = le16r(d);
            size_t off = 2;
            for (unsigned k = 0; k < cnt && off + 2 <= dn; k++) {
                unsigned nl = le16r(d + off); off += 2;
                if (off + nl + 4 > dn) break;
                char *name = u8(d + off, nl); off += nl;
                unsigned type = le16r(d + off), vl = le16r(d + off + 2); off += 4;
                if (off + vl > dn) { free(name); break; }
                if (name) attr_add(&ex, name, type, d + off, vl);
                free(name);
                off += vl;
            }
        }
        at += (size_t)sz;
    }
    (void)have_cdo;
    static const struct { unsigned m; const char *n; } alias[] = {
        { MM_TF_TITLE, "Title" }, { MM_TF_ARTIST, "Author" }, { MM_TF_ARTIST, "artist" }, { MM_TF_ALBUM, "album" },
        { MM_TF_AARTIST, "album_artist" }, { MM_TF_GENRE, "genre" }, { MM_TF_YEAR, "date" }, { MM_TF_YEAR, "year" },
        { MM_TF_TRACK, "track" } };
    for (size_t i = 0; i < sizeof alias / sizeof alias[0]; i++) if (ch & alias[i].m) attr_del(&ex, alias[i].n);
    if (x && (xw & MM_TX_NOTES)) { attr_del(&ex, "Description"); attr_del(&ex, "comment"); }
    char b[64];
    if (ch & MM_TF_TITLE) { free(cd[0]); cd[0] = strdup(t->title); }
    if (ch & MM_TF_ARTIST) { free(cd[1]); cd[1] = strdup(t->artist); }
    if (ch & MM_TF_ALBUM) attr_str(&ex, "WM/AlbumTitle", t->album);
    if (ch & MM_TF_AARTIST) attr_str(&ex, "WM/AlbumArtist", t->album_artist);
    if (ch & MM_TF_GENRE) { attr_del(&ex, "WM/GenreID"); attr_str(&ex, "WM/Genre", t->genre); }
    if (ch & MM_TF_YEAR) { if (t->year > 0) snprintf(b, sizeof b, "%d", t->year); else b[0] = 0; attr_str(&ex, "WM/Year", b); }
    if (ch & MM_TF_TRACK) {
        char *old = attr_text(&ex, "WM/TrackNumber");
        track_text(b, sizeof b, old, t->track);
        free(old);
        attr_del(&ex, "WM/Track");
        attr_str(&ex, "WM/TrackNumber", b);
    }
    if (ch & MM_TF_MOOD) attr_str(&ex, "MusicMatch_Mood", t->mood);
    if (ch & MM_TF_PREF) attr_str(&ex, "MusicMatch_Preference", t->pref);
    if (ch & MM_TF_SITUATION) attr_str(&ex, "MusicMatch_Situation", t->situation);
    if (ch & MM_TF_TEMPO) attr_str(&ex, "MusicMatch_Tempo", t->tempo);
    if (ch & MM_TF_COMMERCIAL) attr_str(&ex, "MusicMatch_BuyCDURL", t->commercial);
    if (ch & MM_TF_ARTISTURL) attr_str(&ex, "MusicMatch_ArtistURL", t->artist_url);
    if (ch & MM_TF_FILEURL) attr_str(&ex, "MusicMatch_AudioFileURL", t->file_url);
    if (x && (xw & MM_TX_LYRICS)) attr_str(&ex, "WM/Lyrics", x->lyrics);
    if (x && (xw & MM_TX_NOTES)) { free(cd[3]); cd[3] = strdup(x->notes ? x->notes : ""); }
    if (x && (xw & MM_TX_BIO)) attr_str(&ex, "MusicMatch_Bio", x->bio);
    if (x && (xw & MM_TX_ART)) {
        int have_front = 0;
        for (int i = 0; i < ex.n; i++) if (!strcasecmp(ex.a[i].name, "WM/Picture") && wm_pic_type(&ex.a[i]) == 3) have_front = 1;
        int w = 0;
        for (int i = 0; i < ex.n; i++) {
            if (!strcasecmp(ex.a[i].name, "WM/Picture") && replaces(wm_pic_type(&ex.a[i]), have_front)) { free(ex.a[i].name); free(ex.a[i].val); continue; }
            ex.a[w++] = ex.a[i];
        }
        ex.n = w;
        if (x->art && x->artn && x->artn < 65000) {
            buf p = { 0 };
            unsigned char ty = 3;
            bput(&p, &ty, 1);
            bu32(&p, (uint32_t)x->artn);
            u16(&p, x->art_mime[0] ? x->art_mime : "image/jpeg");
            u16(&p, "");
            bput(&p, x->art, x->artn);
            attr_add(&ex, "WM/Picture", 1, p.b, p.n);
            free(p.b);
        } else if (x->art && x->artn) { snprintf(err, errn, "the picture is too large for a Windows Media file (64 KB at most)"); goto out; }
    }
    for (int i = 0; i < ex.n; i++) if (ex.a[i].n > 65535) { snprintf(err, errn, "an attribute is too large"); goto out; }
    {
        const char *touched[64]; int nt = 0;
        static const struct { unsigned m; const char *n; } names[] = {
            { MM_TF_ALBUM, "WM/AlbumTitle" }, { MM_TF_AARTIST, "WM/AlbumArtist" }, { MM_TF_GENRE, "WM/Genre" }, { MM_TF_GENRE, "WM/GenreID" },
            { MM_TF_YEAR, "WM/Year" }, { MM_TF_TRACK, "WM/TrackNumber" }, { MM_TF_TRACK, "WM/Track" },
            { MM_TF_MOOD, "MusicMatch_Mood" }, { MM_TF_PREF, "MusicMatch_Preference" }, { MM_TF_SITUATION, "MusicMatch_Situation" },
            { MM_TF_TEMPO, "MusicMatch_Tempo" }, { MM_TF_COMMERCIAL, "MusicMatch_BuyCDURL" }, { MM_TF_ARTISTURL, "MusicMatch_ArtistURL" },
            { MM_TF_FILEURL, "MusicMatch_AudioFileURL" } };
        for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) if (ch & names[i].m) touched[nt++] = names[i].n;
        for (size_t i = 0; i < sizeof alias / sizeof alias[0] && nt < 36; i++) if (ch & alias[i].m) touched[nt++] = alias[i].n;
        if (x && (xw & MM_TX_LYRICS)) touched[nt++] = "WM/Lyrics";
        if (x && (xw & MM_TX_BIO)) touched[nt++] = "MusicMatch_Bio";
        if (x && (xw & MM_TX_ART)) touched[nt++] = "WM/Picture";
        buf o = { 0 };
        bput(&o, h, 30);
        uint32_t count = 0;
        int wrote_cdo = 0, wrote_ecdo = 0;
        size_t fprop_at = 0;
        at = 30;
        for (uint32_t i = 0; i < nobj && at + 24 <= hsize; i++) {
            uint64_t sz = le64(h + at + 16);
            if (sz < 24 || at + sz > hsize) break;
            const unsigned char *obj = h + at;
            if (!memcmp(obj, g_cdo, 16) || !memcmp(obj, g_ecdo, 16)) { at += (size_t)sz; continue; }
            if (!memcmp(obj, g_fprop, 16)) fprop_at = o.n;
            if (!memcmp(obj, g_hext, 16) && sz >= 46) {
                size_t start = o.n;
                bput(&o, obj, 46);
                size_t p = 46;
                while (p + 24 <= sz) {
                    uint64_t es = le64(obj + p + 16);
                    if (es < 24 || p + es > sz) break;
                    const unsigned char *eo = obj + p;
                    if (!memcmp(eo, g_meta, 16) || !memcmp(eo, g_mlib, 16)) {
                        size_t es0 = o.n;
                        bput(&o, eo, 26);
                        unsigned cnt = le16r(eo + 24), kept = 0;
                        size_t q = 26;
                        for (unsigned k = 0; k < cnt && q + 12 <= es; k++) {
                            unsigned nl = le16r(eo + q + 4);
                            uint32_t dl = le32r(eo + q + 8);
                            if (q + 12 + nl + dl > es) break;
                            char *name = u8(eo + q + 12, nl);
                            int drop = 0;
                            for (int z = 0; name && z < nt; z++) if (!strcasecmp(name, touched[z]) && !le16r(eo + q + 2)) drop = 1;
                            free(name);
                            if (!drop) { bput(&o, eo + q, 12 + nl + dl); kept++; }
                            q += 12 + nl + dl;
                        }
                        uint64_t nsz = o.n - es0;
                        for (int z = 0; z < 8; z++) o.b[es0 + 16 + z] = (unsigned char)(nsz >> (8 * z));
                        o.b[es0 + 24] = (unsigned char)kept; o.b[es0 + 25] = (unsigned char)(kept >> 8);
                    } else bput(&o, eo, (size_t)es);
                    p += (size_t)es;
                }
                uint64_t nsz = o.n - start;
                for (int z = 0; z < 8; z++) o.b[start + 16 + z] = (unsigned char)(nsz >> (8 * z));
                uint32_t ds = (uint32_t)(nsz - 46);
                o.b[start + 42] = (unsigned char)ds; o.b[start + 43] = (unsigned char)(ds >> 8); o.b[start + 44] = (unsigned char)(ds >> 16); o.b[start + 45] = (unsigned char)(ds >> 24);
                count++;
                at += (size_t)sz;
                continue;
            }
            bput(&o, obj, (size_t)sz);
            count++;
            at += (size_t)sz;
            if (!memcmp(obj, g_fprop, 16)) {
                buf c = { 0 };
                size_t l[5];
                buf s = { 0 };
                for (int k = 0; k < 5; k++) l[k] = cd[k] && *cd[k] ? u16(&s, cd[k]) : 0;
                for (int k = 0; k < 5; k++) bu16(&c, (unsigned)l[k]);
                if (s.n) bput(&c, s.b, s.n);
                free(s.b);
                if (c.n > 10 || have_cdo) {
                    bput(&o, g_cdo, 16); bu64(&o, 24 + c.n); bput(&o, c.b, c.n);
                    count++; wrote_cdo = 1;
                }
                free(c.b);
                if (ex.n) {
                    buf e = { 0 };
                    bu16(&e, (unsigned)ex.n);
                    for (int k = 0; k < ex.n; k++) {
                        buf nm = { 0 };
                        u16(&nm, ex.a[k].name);
                        bu16(&e, (unsigned)nm.n); bput(&e, nm.b, nm.n); free(nm.b);
                        bu16(&e, ex.a[k].type); bu16(&e, (unsigned)ex.a[k].n); bput(&e, ex.a[k].val, ex.a[k].n);
                    }
                    bput(&o, g_ecdo, 16); bu64(&o, 24 + e.n); bput(&o, e.b, e.n);
                    free(e.b);
                    count++; wrote_ecdo = 1;
                }
            }
        }
        (void)wrote_cdo; (void)wrote_ecdo;
        if (at != hsize || !fprop_at) { free(o.b); snprintf(err, errn, "unusual ASF header: not written"); goto out; }
        fseeko(f, 0, SEEK_END);
        uint64_t old_file = (uint64_t)ftello(f);
        uint64_t nh = o.n, nf = old_file - hsize + nh;
        for (int z = 0; z < 8; z++) o.b[16 + z] = (unsigned char)(nh >> (8 * z));
        o.b[24] = (unsigned char)count; o.b[25] = (unsigned char)(count >> 8); o.b[26] = (unsigned char)(count >> 16); o.b[27] = (unsigned char)(count >> 24);
        for (int z = 0; z < 8; z++) o.b[fprop_at + 40 + z] = (unsigned char)(nf >> (8 * z));
        char tmp[1100];
        snprintf(tmp, sizeof tmp, "%s.mfmb-tag", path);
        FILE *w = fopen(tmp, "wb");
        int ok = w && fwrite(o.b, 1, o.n, w) == o.n;
        free(o.b);
        fseeko(f, (off_t)hsize, SEEK_SET);
        char cb[65536];
        size_t k;
        while (ok && (k = fread(cb, 1, sizeof cb, f)) > 0) if (fwrite(cb, 1, k, w) != k) ok = 0;
        if (w && fclose(w)) ok = 0;
        if (!ok) { unlink(tmp); snprintf(err, errn, "write failed"); goto out; }
        if (replace_file(path, tmp, err, errn)) goto out;
        rc = 0;
    }
out:
    for (int k = 0; k < 5; k++) free(cd[k]);
    attrs_free(&ex);
    free(h);
    fclose(f);
    return rc;
}
typedef struct { char id[5]; unsigned char *p; size_t n; } rchunk;
static int write_wav(const char *path, const mm_tag *t, unsigned ch, const mm_tagx *x, int xw, char *err, size_t errn)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errn, "%s", strerror(errno)); return -1; }
    fseeko(f, 0, SEEK_END);
    off_t fsz = ftello(f);
    fseeko(f, 0, SEEK_SET);
    unsigned char rh[12];
    if (fread(rh, 1, 12, f) != 12 || memcmp(rh, "RIFF", 4) || memcmp(rh + 8, "WAVE", 4)) { fclose(f); snprintf(err, errn, "not a WAV file"); return -1; }
    if (fsz > 0xFFFFFFF0LL) { fclose(f); snprintf(err, errn, "WAV file over 4 GB: not written"); return -1; }
    rchunk *cs = NULL; int nc = 0, rc = -1;
    off_t data_off = -1; uint32_t data_len = 0;
    off_t pos = 12;
    vclist info = { 0 };
    int had_info = 0, id3_at = -1;
    while (pos + 8 <= fsz) {
        unsigned char chh[8];
        fseeko(f, pos, SEEK_SET);
        if (fread(chh, 1, 8, f) != 8) break;
        uint32_t len = le32r(chh + 4);
        off_t next = pos + 8 + len + (len & 1);
        if (pos + 8 + (off_t)len > fsz) { snprintf(err, errn, "damaged WAV file (a chunk runs past the end)"); goto out; }
        if (!memcmp(chh, "data", 4)) { data_off = pos + 8; data_len = len; }
        else if (!memcmp(chh, "LIST", 4) && len >= 4 && len < (64u << 20)) {
            unsigned char *b = malloc(len);
            if (!b || fread(b, 1, len, f) != len) { free(b); goto out; }
            if (!memcmp(b, "INFO", 4) && !had_info) {
                had_info = 1;
                for (size_t q = 4; q + 8 <= len;) {
                    uint32_t sl = le32r(b + q + 4);
                    if (q + 8 + sl > len) break;
                    char e[8];
                    memcpy(e, b + q, 4); e[4] = '=';
                    size_t vl = strnlen((const char *)b + q + 8, sl);
                    char *v = malloc(5 + vl + 1);
                    if (v) { memcpy(v, e, 5); memcpy(v + 5, b + q + 8, vl); vc_add_raw(&info, v, 5 + vl); free(v); }
                    q += 8 + sl + (sl & 1);
                }
                free(b);
                cs = realloc(cs, (size_t)(nc + 1) * sizeof *cs);
                memset(&cs[nc], 0, sizeof *cs); memcpy(cs[nc].id, "INFO", 5);
                nc++;
            } else {
                cs = realloc(cs, (size_t)(nc + 1) * sizeof *cs);
                memcpy(cs[nc].id, "LIST", 5); cs[nc].p = b; cs[nc].n = len; nc++;
            }
            pos = next;
            continue;
        } else if (len < (64u << 20)) {
            unsigned char *b = malloc(len ? len : 1);
            if (!b || fread(b, 1, len, f) != len) { free(b); goto out; }
            cs = realloc(cs, (size_t)(nc + 1) * sizeof *cs);
            memcpy(cs[nc].id, chh, 4); cs[nc].id[4] = 0; cs[nc].p = b; cs[nc].n = len;
            if (!strcmp(cs[nc].id, "id3 ") || !strcmp(cs[nc].id, "ID3 ")) id3_at = nc;
            nc++;
            pos = next;
            continue;
        } else { snprintf(err, errn, "unusual WAV chunk: not written"); goto out; }
        if (!memcmp(chh, "data", 4)) {
            cs = realloc(cs, (size_t)(nc + 1) * sizeof *cs);
            memset(&cs[nc], 0, sizeof *cs); memcpy(cs[nc].id, "data", 5); nc++;
        }
        pos = next;
    }
    if (data_off < 0) { snprintf(err, errn, "no audio in this WAV file"); goto out; }
    {
        char b[64];
        if (ch & MM_TF_TITLE) vc_set(&info, "INAM", t->title);
        if (ch & MM_TF_ARTIST) vc_set(&info, "IART", t->artist);
        if (ch & MM_TF_ALBUM) vc_set(&info, "IPRD", t->album);
        if (ch & MM_TF_AARTIST) vc_set(&info, "IAAR", t->album_artist);
        if (ch & MM_TF_GENRE) vc_set(&info, "IGNR", t->genre);
        if (ch & MM_TF_YEAR) { year_text(b, sizeof b, vc_get(&info, "ICRD"), t->year); vc_set(&info, "ICRD", b); }
        if (ch & MM_TF_TRACK) { track_text(b, sizeof b, vc_get(&info, "ITRK"), t->track); vc_remove(&info, "IPRT"); vc_set(&info, "ITRK", b); }
        if (x && (xw & MM_TX_NOTES)) vc_set(&info, "ICMT", x->notes);
        if (id3_at >= 0) {
            size_t nn;
            unsigned char *nb = mm_id3v2_update(cs[id3_at].p, cs[id3_at].n, t, ch, x, xw & MM_TX_NOTES, &nn);
            if (nb) { free(cs[id3_at].p); cs[id3_at].p = nb; cs[id3_at].n = nn; }
        }
        buf ib = { 0 };
        if (info.n) {
            bput(&ib, "INFO", 4);
            for (int i = 0; i < info.n; i++) {
                const char *v = info.e[i] + 5;
                uint32_t sl = (uint32_t)strlen(v) + 1;
                bput(&ib, info.e[i], 4); bu32(&ib, sl); bput(&ib, v, sl);
                if (sl & 1) { unsigned char z = 0; bput(&ib, &z, 1); }
            }
        }
        char tmp[1100];
        snprintf(tmp, sizeof tmp, "%s.mfmb-tag", path);
        FILE *o = fopen(tmp, "wb");
        int ok = o != NULL;
        if (ok) ok = fwrite("RIFF\0\0\0\0WAVE", 1, 12, o) == 12;
        int info_written = 0;
        for (int i = 0; ok && i < nc; i++) {
            unsigned char z = 0;
            if (!strcmp(cs[i].id, "INFO")) {
                if (ib.n) { unsigned char hd[8] = { 'L', 'I', 'S', 'T' }; be32(hd + 4, 0); hd[4] = (unsigned char)ib.n; hd[5] = (unsigned char)(ib.n >> 8); hd[6] = (unsigned char)(ib.n >> 16); hd[7] = (unsigned char)(ib.n >> 24);
                    ok = fwrite(hd, 1, 8, o) == 8 && fwrite(ib.b, 1, ib.n, o) == ib.n; if (ib.n & 1) ok = ok && fwrite(&z, 1, 1, o) == 1; }
                info_written = 1;
                continue;
            }
            if (!strcmp(cs[i].id, "data")) {
                if (!had_info && !info_written && ib.n) {
                    unsigned char hd[8] = { 'L', 'I', 'S', 'T', (unsigned char)ib.n, (unsigned char)(ib.n >> 8), (unsigned char)(ib.n >> 16), (unsigned char)(ib.n >> 24) };
                    ok = fwrite(hd, 1, 8, o) == 8 && fwrite(ib.b, 1, ib.n, o) == ib.n; if (ib.n & 1) ok = ok && fwrite(&z, 1, 1, o) == 1;
                    info_written = 1;
                }
                unsigned char hd[8] = { 'd', 'a', 't', 'a', (unsigned char)data_len, (unsigned char)(data_len >> 8), (unsigned char)(data_len >> 16), (unsigned char)(data_len >> 24) };
                ok = ok && fwrite(hd, 1, 8, o) == 8;
                fseeko(f, data_off, SEEK_SET);
                char cb[65536];
                uint32_t left = data_len;
                while (ok && left) {
                    size_t k = fread(cb, 1, left < sizeof cb ? left : sizeof cb, f);
                    if (!k) { ok = 0; break; }
                    ok = fwrite(cb, 1, k, o) == k;
                    left -= (uint32_t)k;
                }
                if (data_len & 1) ok = ok && fwrite(&z, 1, 1, o) == 1;
                continue;
            }
            unsigned char hd[8];
            memcpy(hd, cs[i].id, 4);
            hd[4] = (unsigned char)cs[i].n; hd[5] = (unsigned char)(cs[i].n >> 8); hd[6] = (unsigned char)(cs[i].n >> 16); hd[7] = (unsigned char)(cs[i].n >> 24);
            ok = fwrite(hd, 1, 8, o) == 8 && fwrite(cs[i].p, 1, cs[i].n, o) == cs[i].n;
            if (cs[i].n & 1) ok = ok && fwrite(&z, 1, 1, o) == 1;
        }
        free(ib.b);
        if (ok) {
            off_t end = ftello(o);
            uint32_t rl = (uint32_t)(end - 8);
            unsigned char l4[4] = { (unsigned char)rl, (unsigned char)(rl >> 8), (unsigned char)(rl >> 16), (unsigned char)(rl >> 24) };
            ok = fseeko(o, 4, SEEK_SET) == 0 && fwrite(l4, 1, 4, o) == 4;
        }
        if (o && fclose(o)) ok = 0;
        if (!ok) { unlink(tmp); snprintf(err, errn, "write failed"); goto out; }
        if (replace_file(path, tmp, err, errn)) goto out;
        rc = 0;
    }
out:
    for (int i = 0; i < nc; i++) free(cs[i].p);
    free(cs);
    vc_free(&info);
    fclose(f);
    return rc;
}
int mm_tags_update(const char *path, const mm_tag *t, unsigned changed, const mm_tagx *x, int xwhich,
                   int id3v1, int id3v2, char *err, size_t errn)
{
    err[0] = 0;
    mm_tagfmt fmt = mm_tag_format(path);
    if (fmt == MM_FMT_UNKNOWN) { snprintf(err, errn, "this file type cannot be tagged"); return -1; }
    unsigned unsupported = changed & ~mm_tag_fields_supported(fmt);
    if (unsupported) { snprintf(err, errn, "%s has no place for some of these fields", mm_tagfmt_name(fmt)); return -1; }
    if (x && (xwhich & ~mm_tag_extras_supported(fmt))) { snprintf(err, errn, "%s has no place for lyrics, a biography or art", mm_tagfmt_name(fmt)); return -1; }
    if (!changed && !xwhich) return 0;
    int r;
    switch (fmt) {
    case MM_FMT_MP3: r = mm_tags_write_mp3_fields(path, t, changed, x, xwhich, id3v1, id3v2, err, errn); break;
    case MM_FMT_FLAC: r = write_flac(path, t, changed, x, xwhich, err, errn); break;
    case MM_FMT_OGG_VORBIS: case MM_FMT_OPUS: r = write_ogg(path, fmt, t, changed, x, xwhich, err, errn); break;
    case MM_FMT_ASF: r = write_asf(path, t, changed, x, xwhich, err, errn); break;
    case MM_FMT_WAV: r = write_wav(path, t, changed, x, xwhich, err, errn); break;
    default: r = -1;
    }
    if (r) return r;
    mm_fileinfo fi;
    if (mm_tags_read(path, &fi)) { snprintf(err, errn, "the file cannot be read after writing"); return -1; }
    const mm_tag *g = fmt == MM_FMT_MP3 && !id3v2 ? &fi.v1 : &fi.t;
    mm_tag want = *t;
    if (fmt == MM_FMT_MP3 && !id3v2) {
        changed &= MM_TF_TITLE | MM_TF_ARTIST | MM_TF_ALBUM | MM_TF_YEAR | MM_TF_TRACK | MM_TF_GENRE;
        memcpy(&want, g, sizeof want);
    }
    unsigned bad = mm_tag_changes(g, &want) & changed;
    if (bad) { snprintf(err, errn, "the file does not read back as written (fields %#x)", bad); return -1; }
    if (x && xwhich) {
        mm_tagx rx;
        mm_tags_read_x(path, &rx);
        int xb = 0;
#define SAME(a,b) (!strcmp((a) ? (a) : "", (b) ? (b) : ""))
        if ((xwhich & MM_TX_LYRICS) && !SAME(rx.lyrics, x->lyrics)) xb |= MM_TX_LYRICS;
        if ((xwhich & MM_TX_NOTES) && !SAME(rx.notes, x->notes)) xb |= MM_TX_NOTES;
        if ((xwhich & MM_TX_BIO) && !SAME(rx.bio, x->bio)) xb |= MM_TX_BIO;
#undef SAME
        if ((xwhich & MM_TX_ART) && (rx.artn != x->artn || (x->artn && memcmp(rx.art, x->art, x->artn)))) xb |= MM_TX_ART;
        mm_tagx_free(&rx);
        if (xb) { snprintf(err, errn, "the file does not read back as written (extras %#x)", xb); return -1; }
    }
    return 0;
}
