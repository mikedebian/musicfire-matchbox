#define _GNU_SOURCE
#include "encoder.h"
#include <FLAC/metadata.h>
#include <FLAC/stream_encoder.h>
#include <lame/lame.h>
#include <vorbis/vorbisenc.h>
#include <opus/opusenc.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
struct mm_encoder {
    mm_enc_opts o;
    mm_tags t;
    char path[1024];
    FILE *f;
    int rate, ch;
    long long frames;
    lame_global_flags *lame;
    unsigned char *mp3buf; size_t mp3cap;
    long id3v2_len;
    ogg_stream_state os; vorbis_info vi; vorbis_comment vc; vorbis_dsp_state vd; vorbis_block vb;
    int ogg_ok;
    FLAC__StreamEncoder *flac;
    FLAC__StreamMetadata *flac_meta;
    FLAC__int32 *fbuf; size_t fcap;
    AVFormatContext *fmt; AVCodecContext *cc; AVStream *st; SwrContext *swr;
    AVFrame *frame; AVPacket *pkt; int64_t pts;
    float *fifo[2]; int fifo_n, fifo_cap;
    OggOpusEnc *ope; OggOpusComments *opc;
};
const char *mm_enc_ext(mm_enc_fmt f)
{
    switch (f) { case MM_ENC_MP3: return "mp3"; case MM_ENC_OGG: return "ogg"; case MM_ENC_FLAC: return "flac";
                 case MM_ENC_WMA: return "wma"; case MM_ENC_OPUS: return "opus"; default: return "wav"; }
}
static void put_le(unsigned char *p, unsigned v, int n) { for (int i = 0; i < n; i++) p[i] = (unsigned char)(v >> (8 * i)); }
static size_t utf8_to_utf16le(const char *s, unsigned char *out, size_t cap)
{
    size_t k = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p && k + 4 <= cap) {
        unsigned cp = *p++;
        if (cp >= 0xf0 && p[0] && p[1] && p[2]) { cp = ((cp & 7) << 18) | ((p[0] & 63u) << 12) | ((p[1] & 63u) << 6) | (p[2] & 63u); p += 3; }
        else if (cp >= 0xe0 && p[0] && p[1]) { cp = ((cp & 15) << 12) | ((p[0] & 63u) << 6) | (p[1] & 63u); p += 2; }
        else if (cp >= 0xc0 && p[0]) { cp = ((cp & 31) << 6) | (p[0] & 63u); p += 1; }
        else if (cp >= 0x80) cp = '?';
        if (cp >= 0x10000) {
            cp -= 0x10000;
            unsigned hi = 0xd800 + (cp >> 10), lo = 0xdc00 + (cp & 0x3ff);
            out[k++] = (unsigned char)hi; out[k++] = (unsigned char)(hi >> 8);
            out[k++] = (unsigned char)lo; out[k++] = (unsigned char)(lo >> 8);
        } else { out[k++] = (unsigned char)cp; out[k++] = (unsigned char)(cp >> 8); }
    }
    return k;
}
static size_t id3_frame(unsigned char *b, size_t cap, const char *id, const char *val)
{
    if (!val || !*val || cap < 64) return 0;
    unsigned char txt[1024];
    size_t tl = utf8_to_utf16le(val, txt, sizeof txt - 2);
    size_t size = 1 + 2 + tl + 2;
    if (10 + size > cap) return 0;
    memcpy(b, id, 4);
    b[4] = (unsigned char)(size >> 24); b[5] = (unsigned char)(size >> 16); b[6] = (unsigned char)(size >> 8); b[7] = (unsigned char)size;
    b[8] = b[9] = 0;
    b[10] = 1; b[11] = 0xff; b[12] = 0xfe;
    memcpy(b + 13, txt, tl);
    b[13 + tl] = b[14 + tl] = 0;
    return 10 + size;
}
static long write_id3v2(FILE *f, const mm_tags *t)
{
    unsigned char b[8192];
    size_t n = 10;
    char trk[32] = "", yr[16] = "";
    if (t->track > 0) { if (t->ntracks > 0) snprintf(trk, sizeof trk, "%d/%d", t->track, t->ntracks); else snprintf(trk, sizeof trk, "%d", t->track); }
    if (t->year > 0) snprintf(yr, sizeof yr, "%d", t->year);
    n += id3_frame(b + n, sizeof b - n, "TIT2", t->title);
    n += id3_frame(b + n, sizeof b - n, "TPE1", t->artist);
    n += id3_frame(b + n, sizeof b - n, "TALB", t->album);
    n += id3_frame(b + n, sizeof b - n, "TRCK", trk);
    n += id3_frame(b + n, sizeof b - n, "TYER", yr);
    n += id3_frame(b + n, sizeof b - n, "TCON", t->genre);
    n += id3_frame(b + n, sizeof b - n, "TENC", "MusicFire Matchbox 6.0");
    size_t pad = 256;
    if (n + pad > sizeof b) pad = sizeof b - n;
    memset(b + n, 0, pad);
    n += pad;
    size_t body = n - 10;
    memcpy(b, "ID3", 3); b[3] = 3; b[4] = 0; b[5] = 0;
    b[6] = (unsigned char)((body >> 21) & 127); b[7] = (unsigned char)((body >> 14) & 127);
    b[8] = (unsigned char)((body >> 7) & 127); b[9] = (unsigned char)(body & 127);
    return fwrite(b, 1, n, f) == n ? (long)n : -1;
}
static void v1_field(unsigned char *dst, const char *s, size_t n)
{
    memset(dst, 0, n);
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && k < n; p++) {
        if (*p < 0x80) dst[k++] = *p;
        else if ((*p & 0xc0) == 0xc0) dst[k++] = '?';
    }
}
static void write_id3v1(FILE *f, const mm_tags *t)
{
    unsigned char b[128] = { 'T', 'A', 'G' };
    v1_field(b + 3, t->title, 30);
    v1_field(b + 33, t->artist, 30);
    v1_field(b + 63, t->album, 30);
    char y[16] = ""; if (t->year > 0) snprintf(y, sizeof y, "%04d", t->year % 10000);
    v1_field(b + 93, y, 4);
    v1_field(b + 97, "", 28);
    b[125] = 0; b[126] = (unsigned char)(t->track > 0 && t->track < 256 ? t->track : 0);
    b[127] = 255;
    fwrite(b, 1, 128, f);
}
static void add_vc(vorbis_comment *vc, const char *k, const char *v) { if (v && *v) vorbis_comment_add_tag(vc, k, v); }
static int ogg_flush(mm_encoder *e, int force)
{
    ogg_page og;
    while (force ? ogg_stream_flush(&e->os, &og) : ogg_stream_pageout(&e->os, &og)) {
        if (fwrite(og.header, 1, (size_t)og.header_len, e->f) != (size_t)og.header_len) return -1;
        if (fwrite(og.body, 1, (size_t)og.body_len, e->f) != (size_t)og.body_len) return -1;
    }
    return 0;
}
static FLAC__StreamEncoderWriteStatus flac_write(const FLAC__StreamEncoder *enc, const FLAC__byte buf[], size_t n, uint32_t samples, uint32_t frame, void *u)
{
    (void)enc; (void)samples; (void)frame;
    return fwrite(buf, 1, n, ((mm_encoder *)u)->f) == n ? FLAC__STREAM_ENCODER_WRITE_STATUS_OK : FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
}
static FLAC__StreamEncoderSeekStatus flac_seek(const FLAC__StreamEncoder *enc, FLAC__uint64 off, void *u)
{
    (void)enc;
    return fseeko(((mm_encoder *)u)->f, (off_t)off, SEEK_SET) ? FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR : FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}
static FLAC__StreamEncoderTellStatus flac_tell(const FLAC__StreamEncoder *enc, FLAC__uint64 *off, void *u)
{
    (void)enc;
    off_t p = ftello(((mm_encoder *)u)->f);
    if (p < 0) return FLAC__STREAM_ENCODER_TELL_STATUS_ERROR;
    *off = (FLAC__uint64)p;
    return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}
static void flac_vc(FLAC__StreamMetadata *m, const char *k, const char *v)
{
    if (!v || !*v) return;
    FLAC__StreamMetadata_VorbisComment_Entry en;
    if (FLAC__metadata_object_vorbiscomment_entry_from_name_value_pair(&en, k, v))
        FLAC__metadata_object_vorbiscomment_append_comment(m, en, false);
}
static void wma_profile(int kbps, int *rate, int *ch)
{
    if (kbps >= 48) { *rate = 44100; *ch = 2; }
    else if (kbps >= 40) { *rate = 32000; *ch = 2; }
    else if (kbps >= 32) { *rate = 22050; *ch = 2; }
    else { *rate = 22050; *ch = 1; }
}
static int wma_encode_frame(mm_encoder *e, AVFrame *fr)
{
    int r = avcodec_send_frame(e->cc, fr);
    if (r < 0) return -1;
    while ((r = avcodec_receive_packet(e->cc, e->pkt)) == 0) {
        av_packet_rescale_ts(e->pkt, e->cc->time_base, e->st->time_base);
        e->pkt->stream_index = e->st->index;
        if (av_interleaved_write_frame(e->fmt, e->pkt) < 0) return -1;
    }
    return r == AVERROR(EAGAIN) || r == AVERROR_EOF ? 0 : -1;
}
static int wma_push(mm_encoder *e, const int16_t *pcm, long frames, int flush)
{
    int och = e->cc->ch_layout.nb_channels;
    int out_max = (int)swr_get_out_samples(e->swr, (int)frames) + 64;
    if (e->fifo_n + out_max > e->fifo_cap) {
        e->fifo_cap = e->fifo_n + out_max + 4096;
        for (int c = 0; c < och; c++) e->fifo[c] = realloc(e->fifo[c], (size_t)e->fifo_cap * sizeof(float));
    }
    uint8_t *outp[2] = { (uint8_t *)(e->fifo[0] + e->fifo_n), och > 1 ? (uint8_t *)(e->fifo[1] + e->fifo_n) : NULL };
    const uint8_t *inp[1] = { (const uint8_t *)pcm };
    int got = swr_convert(e->swr, outp, out_max, pcm ? inp : NULL, pcm ? (int)frames : 0);
    if (got < 0) return -1;
    e->fifo_n += got;
    int fs = e->cc->frame_size;
    while (e->fifo_n >= fs || (flush && e->fifo_n > 0)) {
        int n = e->fifo_n >= fs ? fs : e->fifo_n;
        av_frame_make_writable(e->frame);
        e->frame->nb_samples = fs;
        for (int c = 0; c < och; c++) {
            float *d = (float *)e->frame->data[c];
            memcpy(d, e->fifo[c], (size_t)n * sizeof(float));
            if (n < fs) memset(d + n, 0, (size_t)(fs - n) * sizeof(float));
            memmove(e->fifo[c], e->fifo[c] + n, (size_t)(e->fifo_n - n) * sizeof(float));
        }
        e->fifo_n -= n;
        e->frame->pts = e->pts; e->pts += fs;
        if (wma_encode_frame(e, e->frame)) return -1;
    }
    return 0;
}
static int wma_open(mm_encoder *e, const char *path, const mm_tags *t, int rate, int ch, char *err, size_t errn)
{
    int kbps = e->o.kbps > 0 ? e->o.kbps : 128;
    if (kbps < 24) {
        snprintf(err, errn, "Windows Media at %d kbps: the Linux WMA encoder (FFmpeg) supports 24 kbps and more. "
                            "Choose a higher rate on the Recorder page.", kbps);
        return -1;
    }
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_WMAV2);
    if (!codec) { snprintf(err, errn, "Windows Media: FFmpeg has no WMA encoder"); return -1; }
    av_log_set_level(AV_LOG_ERROR);
    if (avformat_alloc_output_context2(&e->fmt, NULL, "asf", path) < 0 || !e->fmt) { snprintf(err, errn, "Windows Media: no ASF muxer"); return -1; }
    e->st = avformat_new_stream(e->fmt, NULL);
    e->cc = avcodec_alloc_context3(codec);
    int orate, och;
    wma_profile(kbps, &orate, &och);
    e->cc->sample_rate = orate;
    av_channel_layout_default(&e->cc->ch_layout, och);
    e->cc->sample_fmt = AV_SAMPLE_FMT_FLTP;
    e->cc->bit_rate = kbps * 1000;
    e->cc->time_base = (AVRational){ 1, orate };
    if (e->fmt->oformat->flags & AVFMT_GLOBALHEADER) e->cc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(e->cc, codec, NULL) < 0) { snprintf(err, errn, "Windows Media: the encoder refused %d kbps", kbps); return -1; }
    avcodec_parameters_from_context(e->st->codecpar, e->cc);
    e->st->time_base = e->cc->time_base;
    char trk[16] = "", yr[16] = "";
    if (t->track > 0) snprintf(trk, sizeof trk, "%d", t->track);
    if (t->year > 0) snprintf(yr, sizeof yr, "%d", t->year);
    if (t->title[0]) av_dict_set(&e->fmt->metadata, "title", t->title, 0);
    if (t->artist[0]) av_dict_set(&e->fmt->metadata, "artist", t->artist, 0);
    if (t->album[0]) av_dict_set(&e->fmt->metadata, "album", t->album, 0);
    if (t->genre[0]) av_dict_set(&e->fmt->metadata, "genre", t->genre, 0);
    if (trk[0]) av_dict_set(&e->fmt->metadata, "track", trk, 0);
    if (yr[0]) av_dict_set(&e->fmt->metadata, "date", yr, 0);
    if (t->copyright[0]) av_dict_set(&e->fmt->metadata, "copyright", t->copyright, 0);
    if (t->comment[0]) av_dict_set(&e->fmt->metadata, "comment", t->comment, 0);
    if (t->rating[0]) av_dict_set(&e->fmt->metadata, "rating", t->rating, 0);
    if (avio_open(&e->fmt->pb, path, AVIO_FLAG_WRITE) < 0) { snprintf(err, errn, "cannot create %s", path); return -1; }
    if (avformat_write_header(e->fmt, NULL) < 0) { snprintf(err, errn, "Windows Media: cannot write the ASF header"); return -1; }
    AVChannelLayout in_l; av_channel_layout_default(&in_l, ch);
    if (swr_alloc_set_opts2(&e->swr, &e->cc->ch_layout, AV_SAMPLE_FMT_FLTP, orate, &in_l, AV_SAMPLE_FMT_S16, rate, 0, NULL) < 0 || swr_init(e->swr) < 0) {
        snprintf(err, errn, "Windows Media: resampler init failed"); return -1;
    }
    e->frame = av_frame_alloc();
    e->frame->format = AV_SAMPLE_FMT_FLTP;
    av_channel_layout_copy(&e->frame->ch_layout, &e->cc->ch_layout);
    e->frame->sample_rate = orate;
    e->frame->nb_samples = e->cc->frame_size;
    if (av_frame_get_buffer(e->frame, 0) < 0) { snprintf(err, errn, "Windows Media: out of memory"); return -1; }
    e->pkt = av_packet_alloc();
    return 0;
}
static void wma_release(mm_encoder *e)
{
    if (e->fmt && e->fmt->pb) avio_closep(&e->fmt->pb);
    if (e->fmt) avformat_free_context(e->fmt);
    e->fmt = NULL;
    avcodec_free_context(&e->cc);
    swr_free(&e->swr);
    av_frame_free(&e->frame);
    av_packet_free(&e->pkt);
    free(e->fifo[0]); free(e->fifo[1]);
}
mm_encoder *mm_enc_open(const char *path, const mm_enc_opts *o, const mm_tags *t, int rate, int ch, char *err, size_t errn)
{
    mm_encoder *e = calloc(1, sizeof *e);
    e->o = *o; e->t = *t; e->rate = rate; e->ch = ch;
    snprintf(e->path, sizeof e->path, "%s", path);
    if (o->fmt == MM_ENC_WMA) {
        if (wma_open(e, path, t, rate, ch, err, errn)) { mm_enc_abort(e); return NULL; }
        return e;
    }
    if (o->fmt == MM_ENC_OPUS) {
        int oe = 0;
        e->opc = ope_comments_create();
        if (t->title[0]) ope_comments_add(e->opc, "TITLE", t->title);
        if (t->artist[0]) ope_comments_add(e->opc, "ARTIST", t->artist);
        if (t->album[0]) ope_comments_add(e->opc, "ALBUM", t->album);
        if (t->genre[0]) ope_comments_add(e->opc, "GENRE", t->genre);
        char b[16];
        if (t->track > 0) { snprintf(b, sizeof b, "%d", t->track); ope_comments_add(e->opc, "TRACKNUMBER", b); }
        if (t->year > 0) { snprintf(b, sizeof b, "%d", t->year); ope_comments_add(e->opc, "DATE", b); }
        e->ope = ope_encoder_create_file(path, e->opc, rate, ch, 0, &oe);
        if (!e->ope) { snprintf(err, errn, "Opus: cannot create %s (%s)", path, ope_strerror(oe)); mm_enc_abort(e); return NULL; }
        ope_encoder_ctl(e->ope, OPUS_SET_BITRATE(o->kbps > 0 ? o->kbps * 1000 : 128000));
        ope_encoder_ctl(e->ope, OPUS_SET_VBR(1));
        return e;
    }
    e->f = fopen(path, "wb");
    if (!e->f) { snprintf(err, errn, "cannot create %s: %m", path); free(e); return NULL; }
    char trk[32] = "", yr[16] = "";
    if (t->track > 0) snprintf(trk, sizeof trk, "%d", t->track);
    if (t->year > 0) snprintf(yr, sizeof yr, "%d", t->year);
    switch (o->fmt) {
    case MM_ENC_WAV: {
        unsigned char h[44] = { 0 };
        memcpy(h, "RIFF", 4); memcpy(h + 8, "WAVEfmt ", 8);
        put_le(h + 16, 16, 4); put_le(h + 20, 1, 2); put_le(h + 22, (unsigned)ch, 2);
        int by = o->wav_bits == 8 ? 1 : 2;
        put_le(h + 24, (unsigned)rate, 4); put_le(h + 28, (unsigned)(rate * ch * by), 4);
        put_le(h + 32, (unsigned)(ch * by), 2); put_le(h + 34, (unsigned)(8 * by), 2);
        memcpy(h + 36, "data", 4);
        if (fwrite(h, 1, 44, e->f) != 44) goto io;
        break;
    }
    case MM_ENC_MP3: {
        e->lame = lame_init();
        if (!e->lame) goto fail;
        lame_set_in_samplerate(e->lame, rate);
        lame_set_num_channels(e->lame, ch);
        lame_set_write_id3tag_automatic(e->lame, 0);
        lame_set_bWriteVbrTag(e->lame, 1);
        {
            static const int lq[3] = { 3, 2, 0 };
            int q = lq[o->mp3_level < 0 ? 0 : o->mp3_level > 2 ? 2 : o->mp3_level];
            if (o->hq && q > 2) q = 2;
            lame_set_quality(e->lame, q);
        }
        if (o->mono) lame_set_mode(e->lame, MONO);
        if (o->lowpass_hz > 0) {
            lame_set_lowpassfreq(e->lame, o->lowpass_hz);
            lame_set_out_samplerate(e->lame, rate);
        }
        if (o->vbr) {
            lame_set_VBR(e->lame, vbr_default);
            int q = o->quality < 1 ? 1 : o->quality > 100 ? 100 : o->quality;
            lame_set_VBR_quality(e->lame, 9.0f - (float)(q - 1) * 9.0f / 99.0f);
        } else {
            lame_set_VBR(e->lame, vbr_off);
            lame_set_brate(e->lame, o->kbps > 0 ? o->kbps : 128);
        }
        if (lame_init_params(e->lame) < 0) { snprintf(err, errn, "MP3 encoder: unsupported settings (%d kbps)", o->kbps); goto fail; }
        e->id3v2_len = write_id3v2(e->f, t);
        if (e->id3v2_len < 0) goto io;
        break;
    }
    case MM_ENC_OGG: {
        vorbis_info_init(&e->vi);
        int r;
        if (o->vbr) r = vorbis_encode_init_vbr(&e->vi, ch, rate, (float)o->vorbis_q / 10.0f);
        else r = vorbis_encode_init(&e->vi, ch, rate, -1, (o->kbps > 0 ? o->kbps : 128) * 1000, -1);
        if (r) { vorbis_info_clear(&e->vi); snprintf(err, errn, "Ogg Vorbis encoder: unsupported settings (%d kbps)", o->kbps); goto fail; }
        vorbis_comment_init(&e->vc);
        add_vc(&e->vc, "TITLE", t->title); add_vc(&e->vc, "ARTIST", t->artist); add_vc(&e->vc, "ALBUM", t->album);
        add_vc(&e->vc, "TRACKNUMBER", trk); add_vc(&e->vc, "DATE", yr); add_vc(&e->vc, "GENRE", t->genre);
        vorbis_analysis_init(&e->vd, &e->vi);
        vorbis_block_init(&e->vd, &e->vb);
        srand((unsigned)time(NULL) ^ (unsigned)getpid());
        ogg_stream_init(&e->os, rand());
        ogg_packet hd, hc, hcode;
        vorbis_analysis_headerout(&e->vd, &e->vc, &hd, &hc, &hcode);
        ogg_stream_packetin(&e->os, &hd); ogg_stream_packetin(&e->os, &hc); ogg_stream_packetin(&e->os, &hcode);
        e->ogg_ok = 1;
        if (ogg_flush(e, 1)) goto io;
        break;
    }
    case MM_ENC_WMA: case MM_ENC_OPUS: break;
    case MM_ENC_FLAC: {
        e->flac = FLAC__stream_encoder_new();
        if (!e->flac) goto fail;
        FLAC__stream_encoder_set_channels(e->flac, (uint32_t)ch);
        FLAC__stream_encoder_set_bits_per_sample(e->flac, 16);
        FLAC__stream_encoder_set_sample_rate(e->flac, (uint32_t)rate);
        FLAC__stream_encoder_set_compression_level(e->flac, (uint32_t)(o->flac_level >= 0 && o->flac_level <= 8 ? o->flac_level : 5));
        e->flac_meta = FLAC__metadata_object_new(FLAC__METADATA_TYPE_VORBIS_COMMENT);
        flac_vc(e->flac_meta, "TITLE", t->title); flac_vc(e->flac_meta, "ARTIST", t->artist); flac_vc(e->flac_meta, "ALBUM", t->album);
        flac_vc(e->flac_meta, "TRACKNUMBER", trk); flac_vc(e->flac_meta, "DATE", yr); flac_vc(e->flac_meta, "GENRE", t->genre);
        FLAC__stream_encoder_set_metadata(e->flac, &e->flac_meta, 1);
        if (FLAC__stream_encoder_init_stream(e->flac, flac_write, flac_seek, flac_tell, NULL, e) != FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
            snprintf(err, errn, "FLAC encoder: init failed"); goto fail;
        }
        break;
    }
    }
    return e;
io:
    snprintf(err, errn, "cannot write %s: %m", path);
fail:
    if (!err[0]) snprintf(err, errn, "encoder init failed");
    mm_enc_abort(e);
    return NULL;
}
int mm_enc_write(mm_encoder *e, const int16_t *pcm, long frames)
{
    if (frames <= 0) return 0;
    e->frames += frames;
    switch (e->o.fmt) {
    case MM_ENC_WAV: {
        size_t n = (size_t)frames * (size_t)e->ch;
        if (e->o.wav_bits == 8) {
            unsigned char b[4096];
            for (size_t i = 0; i < n;) {
                size_t k = 0;
                for (; k < sizeof b && i < n; k++, i++) {
                    int v = (pcm[i] + 32768 + 128) >> 8;
                    b[k] = (unsigned char)(v > 255 ? 255 : v);
                }
                if (fwrite(b, 1, k, e->f) != k) return -1;
            }
            return 0;
        }
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        for (size_t i = 0; i < n; i++) { unsigned char b[2]; put_le(b, (unsigned)(uint16_t)pcm[i], 2); if (fwrite(b, 1, 2, e->f) != 2) return -1; }
        return 0;
#else
        return fwrite(pcm, 2, n, e->f) == n ? 0 : -1;
#endif
    }
    case MM_ENC_MP3: {
        size_t need = (size_t)(1.25 * (double)frames + 7200);
        if (need > e->mp3cap) { e->mp3cap = need; e->mp3buf = realloc(e->mp3buf, need); }
        int n = e->ch == 2 ? lame_encode_buffer_interleaved(e->lame, (short *)pcm, (int)frames, e->mp3buf, (int)e->mp3cap)
                           : lame_encode_buffer(e->lame, pcm, pcm, (int)frames, e->mp3buf, (int)e->mp3cap);
        if (n < 0) return -1;
        return fwrite(e->mp3buf, 1, (size_t)n, e->f) == (size_t)n ? 0 : -1;
    }
    case MM_ENC_OGG: {
        float **b = vorbis_analysis_buffer(&e->vd, (int)frames);
        for (long i = 0; i < frames; i++)
            for (int c = 0; c < e->ch; c++) b[c][i] = pcm[i * e->ch + c] / 32768.0f;
        vorbis_analysis_wrote(&e->vd, (int)frames);
        ogg_packet op;
        while (vorbis_analysis_blockout(&e->vd, &e->vb) == 1) {
            vorbis_analysis(&e->vb, NULL);
            vorbis_bitrate_addblock(&e->vb);
            while (vorbis_bitrate_flushpacket(&e->vd, &op)) ogg_stream_packetin(&e->os, &op);
        }
        return ogg_flush(e, 0);
    }
    case MM_ENC_WMA: return wma_push(e, pcm, frames, 0);
    case MM_ENC_OPUS: return ope_encoder_write(e->ope, pcm, (int)frames) == OPE_OK ? 0 : -1;
    case MM_ENC_FLAC: {
        size_t n = (size_t)frames * (size_t)e->ch;
        if (n > e->fcap) { e->fcap = n; e->fbuf = realloc(e->fbuf, n * sizeof *e->fbuf); }
        for (size_t i = 0; i < n; i++) e->fbuf[i] = pcm[i];
        return FLAC__stream_encoder_process_interleaved(e->flac, e->fbuf, (uint32_t)frames) ? 0 : -1;
    }
    }
    return -1;
}
static void release(mm_encoder *e)
{
    wma_release(e);
    if (e->ope) ope_encoder_destroy(e->ope);
    if (e->opc) ope_comments_destroy(e->opc);
    if (e->lame) lame_close(e->lame);
    if (e->ogg_ok) {
        ogg_stream_clear(&e->os); vorbis_block_clear(&e->vb); vorbis_dsp_clear(&e->vd);
        vorbis_comment_clear(&e->vc); vorbis_info_clear(&e->vi);
    }
    if (e->flac) FLAC__stream_encoder_delete(e->flac);
    if (e->flac_meta) FLAC__metadata_object_delete(e->flac_meta);
    free(e->mp3buf); free(e->fbuf);
    if (e->f) fclose(e->f);
    free(e);
}
int mm_enc_close(mm_encoder *e)
{
    int rc = 0;
    switch (e->o.fmt) {
    case MM_ENC_WAV: {
        unsigned data = (unsigned)(e->frames * e->ch * (e->o.wav_bits == 8 ? 1 : 2));
        unsigned char b[4];
        if ((data & 1) && fputc(0, e->f) == EOF) rc = -1;
        put_le(b, data + 36 + (data & 1), 4); if (fseek(e->f, 4, SEEK_SET) || fwrite(b, 1, 4, e->f) != 4) rc = -1;
        put_le(b, data, 4); if (fseek(e->f, 40, SEEK_SET) || fwrite(b, 1, 4, e->f) != 4) rc = -1;
        break;
    }
    case MM_ENC_MP3: {
        unsigned char tail[7200];
        int n = lame_encode_flush(e->lame, tail, sizeof tail);
        if (n > 0 && fwrite(tail, 1, (size_t)n, e->f) != (size_t)n) rc = -1;
        write_id3v1(e->f, &e->t);
        unsigned char tag[2880];
        size_t tl = lame_get_lametag_frame(e->lame, tag, sizeof tag);
        if (tl > 0 && tl <= sizeof tag) {
            if (fseek(e->f, e->id3v2_len, SEEK_SET) || fwrite(tag, 1, tl, e->f) != tl) rc = -1;
        }
        break;
    }
    case MM_ENC_OGG: {
        vorbis_analysis_wrote(&e->vd, 0);
        ogg_packet op;
        while (vorbis_analysis_blockout(&e->vd, &e->vb) == 1) {
            vorbis_analysis(&e->vb, NULL);
            vorbis_bitrate_addblock(&e->vb);
            while (vorbis_bitrate_flushpacket(&e->vd, &op)) ogg_stream_packetin(&e->os, &op);
        }
        if (ogg_flush(e, 1)) rc = -1;
        break;
    }
    case MM_ENC_FLAC:
        if (!FLAC__stream_encoder_finish(e->flac)) rc = -1;
        break;
    case MM_ENC_WMA:
        if (wma_push(e, NULL, 0, 1) || wma_encode_frame(e, NULL) || av_write_trailer(e->fmt) < 0) rc = -1;
        break;
    case MM_ENC_OPUS:
        if (ope_encoder_drain(e->ope) != OPE_OK) rc = -1;
        break;
    }
    if (e->f && fflush(e->f)) rc = -1;
    release(e);
    return rc;
}
void mm_enc_abort(mm_encoder *e)
{
    if (!e) return;
    if (e->flac) FLAC__stream_encoder_finish(e->flac);
    char p[1024];
    snprintf(p, sizeof p, "%s", e->path);
    release(e);
    unlink(p);
}
