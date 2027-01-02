#define _GNU_SOURCE
#include "decoder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <mpg123.h>
#include <sys/stat.h>
static void set_text(char *dst, size_t n, const char *src, size_t len)
{
    while (len && (src[len - 1] == ' ' || src[len - 1] == 0)) len--;
    if (len >= n) len = n - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}
static void latin1(char *dst, size_t n, const unsigned char *s, size_t len)
{
    size_t k = 0;
    for (size_t i = 0; i < len && s[i] && k + 3 < n; i++) {
        if (s[i] < 0x80) dst[k++] = (char)s[i];
        else { dst[k++] = (char)(0xc0 | s[i] >> 6); dst[k++] = (char)(0x80 | (s[i] & 0x3f)); }
    }
    dst[k] = 0;
    while (k && dst[k - 1] == ' ') dst[--k] = 0;
}
static void utf16(char *dst, size_t n, const unsigned char *s, size_t len, int be)
{
    size_t k = 0, i = 0;
    if (len >= 2 && s[0] == 0xff && s[1] == 0xfe) { be = 0; i = 2; }
    else if (len >= 2 && s[0] == 0xfe && s[1] == 0xff) { be = 1; i = 2; }
    for (; i + 1 < len && k + 4 < n; i += 2) {
        unsigned c = be ? (unsigned)(s[i] << 8 | s[i + 1]) : (unsigned)(s[i] | s[i + 1] << 8);
        if (!c) break;
        if (c < 0x80) dst[k++] = (char)c;
        else if (c < 0x800) { dst[k++] = (char)(0xc0 | c >> 6); dst[k++] = (char)(0x80 | (c & 0x3f)); }
        else { dst[k++] = (char)(0xe0 | c >> 12); dst[k++] = (char)(0x80 | (c >> 6 & 0x3f)); dst[k++] = (char)(0x80 | (c & 0x3f)); }
    }
    dst[k] = 0;
}
static void id3_text(char *dst, size_t n, const unsigned char *p, size_t len)
{
    if (!len) return;
    switch (p[0]) {
    case 0: latin1(dst, n, p + 1, len - 1); break;
    case 1: utf16(dst, n, p + 1, len - 1, 0); break;
    case 2: utf16(dst, n, p + 1, len - 1, 1); break;
    default: set_text(dst, n, (const char *)p + 1, len - 1); break;
    }
}
static void read_tags(mm_decoder *d, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return;
    unsigned char h[10];
    if (fread(h, 1, 10, f) == 10 && !memcmp(h, "ID3", 3) && h[3] >= 2 && h[3] <= 4) {
        int ver = h[3];
        long size = (long)(h[6] & 0x7f) << 21 | (h[7] & 0x7f) << 14 | (h[8] & 0x7f) << 7 | (h[9] & 0x7f);
        unsigned char *t = size > 0 && size < (1 << 24) ? malloc((size_t)size) : NULL;
        if (t && fread(t, 1, (size_t)size, f) == (size_t)size) {
            long i = 0;
            int idl = ver == 2 ? 3 : 4, hl = ver == 2 ? 6 : 10;
            while (i + hl <= size && t[i]) {
                long fl;
                if (ver == 2) fl = t[i + 3] << 16 | t[i + 4] << 8 | t[i + 5];
                else if (ver == 4) fl = (long)(t[i + 4] & 0x7f) << 21 | (t[i + 5] & 0x7f) << 14 | (t[i + 6] & 0x7f) << 7 | (t[i + 7] & 0x7f);
                else fl = (long)t[i + 4] << 24 | t[i + 5] << 16 | t[i + 6] << 8 | t[i + 7];
                if (fl <= 0 || i + hl + fl > size) break;
                const unsigned char *p = t + i + hl;
                if (!memcmp(t + i, ver == 2 ? "TT2" : "TIT2", (size_t)idl)) id3_text(d->title, sizeof d->title, p, (size_t)fl);
                else if (!memcmp(t + i, ver == 2 ? "TP1" : "TPE1", (size_t)idl)) id3_text(d->artist, sizeof d->artist, p, (size_t)fl);
                else if (!memcmp(t + i, ver == 2 ? "TAL" : "TALB", (size_t)idl)) id3_text(d->album, sizeof d->album, p, (size_t)fl);
                i += hl + fl;
            }
        }
        free(t);
    }
    if (!d->title[0] || !d->artist[0]) {
        unsigned char v1[128];
        if (fseek(f, -128, SEEK_END) == 0 && fread(v1, 1, 128, f) == 128 && !memcmp(v1, "TAG", 3)) {
            if (!d->title[0]) latin1(d->title, sizeof d->title, v1 + 3, 30);
            if (!d->artist[0]) latin1(d->artist, sizeof d->artist, v1 + 33, 30);
            if (!d->album[0]) latin1(d->album, sizeof d->album, v1 + 63, 30);
        }
    }
    fclose(f);
}
typedef struct { FILE *f; long data_off, data_len; int bits, block; long long pos; } wav_st;
static long wav_read(mm_decoder *d, int16_t *buf, long frames)
{
    wav_st *w = d->st;
    long long left = w->data_len / w->block - w->pos;
    if (frames > left) frames = (long)left;
    if (frames <= 0) return 0;
    unsigned char tmp[8192];
    long done = 0;
    while (done < frames) {
        long n = (long)(sizeof tmp / (size_t)w->block);
        if (n > frames - done) n = frames - done;
        size_t got = fread(tmp, (size_t)w->block, (size_t)n, w->f);
        if (!got) break;
        int bps = w->bits / 8;
        for (size_t i = 0; i < got * (size_t)d->channels; i++) {
            const unsigned char *s = tmp + i * (size_t)bps;
            int16_t v;
            if (bps == 1) v = (int16_t)((s[0] - 128) << 8);
            else v = (int16_t)(s[bps - 2] | s[bps - 1] << 8);
            buf[(size_t)done * (size_t)d->channels + i] = v;
        }
        done += (long)got;
        w->pos += (long long)got;
    }
    return done;
}
static int wav_seek(mm_decoder *d, long long frame)
{
    wav_st *w = d->st;
    if (frame < 0) frame = 0;
    if (frame > w->data_len / w->block) frame = w->data_len / w->block;
    if (fseek(w->f, w->data_off + (long)(frame * w->block), SEEK_SET)) return -1;
    w->pos = frame;
    return 0;
}
static void wav_close(mm_decoder *d) { wav_st *w = d->st; if (w) { fclose(w->f); free(w); } }
static unsigned rd32(const unsigned char *p) { return (unsigned)(p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24); }
static unsigned rd16(const unsigned char *p) { return (unsigned)(p[0] | p[1] << 8); }
mm_decoder *mm_dec_wav_open(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char h[12];
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); return NULL; }
    int fmt_ok = 0, ch = 0, rate = 0, bits = 0, block = 0, tag = 0;
    long data_off = -1, data_len = 0;
    unsigned char c[8];
    while (fread(c, 1, 8, f) == 8) {
        unsigned len = rd32(c + 4);
        long here = ftell(f);
        if (!memcmp(c, "fmt ", 4) && len >= 16) {
            unsigned char fm[40] = { 0 };
            if (fread(fm, 1, len < 40 ? len : 40, f) < 16) break;
            tag = (int)rd16(fm); ch = (int)rd16(fm + 2); rate = (int)rd32(fm + 4);
            block = (int)rd16(fm + 12); bits = (int)rd16(fm + 14);
            if (tag == 0xfffe && len >= 26) tag = (int)rd16(fm + 24);
            fmt_ok = 1;
        } else if (!memcmp(c, "data", 4)) {
            data_off = here; data_len = (long)len;
            break;
        }
        if (fseek(f, here + (long)len + (len & 1), SEEK_SET)) break;
    }
    if (!fmt_ok || data_off < 0 || tag != 1 || ch < 1 || ch > 8 || rate <= 0 ||
        (bits != 8 && bits != 16 && bits != 24 && bits != 32) || block != ch * bits / 8) { fclose(f); return NULL; }
    mm_decoder *d = calloc(1, sizeof *d);
    wav_st *w = calloc(1, sizeof *w);
    w->f = f; w->data_off = data_off; w->data_len = data_len; w->bits = bits; w->block = block;
    d->st = w; d->rate = rate; d->channels = ch;
    d->total_frames = data_len / block;
    d->kbps = rate * ch * bits / 1000;
    d->read = wav_read; d->seek = wav_seek; d->close = wav_close;
    fseek(f, data_off, SEEK_SET);
    return d;
}
static int has_id3v1(const char *path)
{
    char t[3] = { 0 };
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    int r = fseek(f, -128, SEEK_END) == 0 && fread(t, 1, 3, f) == 3 && !memcmp(t, "TAG", 3);
    fclose(f);
    return r;
}
static long mp3_read(mm_decoder *d, int16_t *buf, long frames)
{
    mpg123_handle *h = d->st;
    size_t want = (size_t)frames * (size_t)d->channels * sizeof *buf, got = 0;
    while (got < want) {
        size_t n = 0;
        int r = mpg123_read(h, (unsigned char *)buf + got, want - got, &n);
        got += n;
        if (r == MPG123_DONE) break;
        if (r != MPG123_OK && r != MPG123_NEW_FORMAT) { if (!got) return -1; break; }
        if (!n && r == MPG123_OK) break;
    }
    return (long)(got / (sizeof *buf * (size_t)d->channels));
}
static int mp3_seek(mm_decoder *d, long long frame)
{
    return mpg123_seek(d->st, (off_t)(frame < 0 ? 0 : frame), SEEK_SET) < 0 ? -1 : 0;
}
static void mp3_close(mm_decoder *d) { if (d->st) { mpg123_close(d->st); mpg123_delete(d->st); } }
mm_decoder *mm_dec_mp3_open(const char *path)
{
    mpg123_handle *h = mpg123_new(NULL, NULL);
    long rate = 0; int ch = 0, enc = 0;
    if (!h) return NULL;
    mpg123_param(h, MPG123_ADD_FLAGS, MPG123_QUIET, 0);
    mpg123_param(h, MPG123_PREFRAMES, 6, 0);
    if (mpg123_open(h, path) != MPG123_OK || mpg123_getformat(h, &rate, &ch, &enc) != MPG123_OK ||
        rate <= 0 || ch < 1 || ch > 2 || mpg123_format_none(h) != MPG123_OK ||
        mpg123_format(h, rate, ch, MPG123_ENC_SIGNED_16) != MPG123_OK || mpg123_scan(h) != MPG123_OK) {
        mpg123_close(h); mpg123_delete(h);
        return NULL;
    }
    struct mpg123_frameinfo fi;
    mm_decoder *d = calloc(1, sizeof *d);
    d->st = h;
    d->rate = (int)rate;
    d->channels = ch;
    off_t len = mpg123_length(h);
    d->total_frames = len > 0 ? (long long)len : -1;
    d->kbps = mpg123_info(h, &fi) == MPG123_OK ? fi.bitrate : 0;
    if (d->kbps && fi.vbr != MPG123_CBR && len > 0) {
        struct stat st;
        off_t start = mpg123_tell_stream(h);
        if (stat(path, &st) == 0 && start >= 0 && st.st_size > start) {
            off_t bytes = st.st_size - start - (has_id3v1(path) ? 128 : 0);
            d->kbps = (int)((double)bytes * 8.0 * rate / (double)len / 1000.0 + 0.5);
        }
    }
    d->read = mp3_read; d->seek = mp3_seek; d->close = mp3_close;
    return d;
}
static const char *const k_ext[] = { ".asf", ".wm", ".wmv", ".avi", ".mpeg", ".mpg", ".mpe", ".m1v", ".mpv2", ".mp2v", ".qt",
                                     ".mp4", ".m4v", ".mkv", ".webm", ".mov", ".ogv", ".3gp", NULL };
int mm_decoder_is_video(const char *path)
{
    const char *e = strrchr(path, '.');
    if (!e || strchr(e, '/')) return 0;
    for (int i = 0; k_ext[i]; i++) if (!strcasecmp(e, k_ext[i])) return 1;
    return 0;
}
static const mm_dec_format g_formats[] = {
    { "MP3", "MP3", { ".mp3", ".mp2", ".mp1", ".mpa" } },
    { "WMA", "WMA", { ".wma", ".asf" } },
    { "WAV", "WAV", { ".wav" } },
    { "FLAC", "FLAC", { ".flac" } },
    { "Ogg Vorbis", "Ogg", { ".ogg" } },
    { "Opus", "Opus", { ".opus" } },
    { NULL, NULL, { NULL } }
};
const mm_dec_format *mm_decoder_formats(void) { return g_formats; }
const mm_dec_format *mm_decoder_format_of(const char *path)
{
    const char *ext = strrchr(path, '.');
    if (!ext || strchr(ext, '/')) return NULL;
    for (const mm_dec_format *f = g_formats; f->name; f++)
        for (int i = 0; i < 4 && f->ext[i]; i++) if (!strcasecmp(ext, f->ext[i])) return f;
    return NULL;
}
int mm_decoder_is_stream(const char *path)
{
    return path && (!strncmp(path, "http://", 7) || !strncmp(path, "https://", 8));
}
mm_decoder *mm_decoder_open(const char *path) { return mm_decoder_open_cancel(path, NULL); }
mm_decoder *mm_decoder_open_cancel(const char *path, const volatile int *cancel)
{
    const char *ext = strrchr(path, '.');
    mm_decoder *d = NULL;
    if (!strncmp(path, "cdda://", 7)) return mm_dec_cdda_open(path);
    if (mm_decoder_is_stream(path)) return mm_dec_ffmpeg_open_net(path, cancel);
    if (!d) d = mm_dec_wav_open(path);
    if (!d && ext && (!strcasecmp(ext, ".mp3") || !strcasecmp(ext, ".mp2") || !strcasecmp(ext, ".mpa") ||
                      !strcasecmp(ext, ".mp1")))
        d = mm_dec_mp3_open(path);
    if (!d && ext && !strcasecmp(ext, ".ogg")) d = mm_dec_ogg_open(path);
    if (!d && ext && !strcasecmp(ext, ".flac")) d = mm_dec_flac_open(path);
    if (!d && ext && (!strcasecmp(ext, ".wma") || !strcasecmp(ext, ".asf") || !strcasecmp(ext, ".opus") || mm_decoder_is_video(path)))
        d = mm_dec_ffmpeg_open(path);
    if (!d) return NULL;
    if (!d->title[0] && !d->artist[0]) read_tags(d, path);
    return d;
}
void mm_decoder_close(mm_decoder *d)
{
    if (!d) return;
    if (d->close) d->close(d);
    free(d);
}
