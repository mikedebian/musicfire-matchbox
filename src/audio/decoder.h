#ifndef MMJB_DECODER_H
#define MMJB_DECODER_H
#include <stdint.h>
#include <stddef.h>
typedef struct mm_decoder mm_decoder;
struct mm_decoder {
    int rate, channels;
    long long total_frames;
    int kbps;
    char title[256], artist[256], album[256];
    long (*read)(mm_decoder *d, int16_t *buf, long frames);
    int (*seek)(mm_decoder *d, long long frame);
    void (*close)(mm_decoder *d);
    void (*interrupt)(mm_decoder *d, int on);
    unsigned (*stream_meta)(mm_decoder *d, char *name, size_t nn, char *title, size_t tn);
    void *st;
};
mm_decoder *mm_decoder_open(const char *path);
mm_decoder *mm_decoder_open_cancel(const char *path, const volatile int *cancel);
int mm_decoder_is_stream(const char *path);
void mm_decoder_close(mm_decoder *d);
mm_decoder *mm_dec_wav_open(const char *path);
mm_decoder *mm_dec_mp3_open(const char *path);
mm_decoder *mm_dec_ogg_open(const char *path);
mm_decoder *mm_dec_flac_open(const char *path);
mm_decoder *mm_dec_ffmpeg_open(const char *path);
mm_decoder *mm_dec_ffmpeg_open_net(const char *path, const volatile int *cancel);
mm_decoder *mm_dec_cdda_open(const char *path);
int mm_cdda_parse(const char *path, char *dev, size_t n, int *track);
typedef struct { const char *name, *short_name; const char *ext[4]; } mm_dec_format;
const mm_dec_format *mm_decoder_formats(void);
const mm_dec_format *mm_decoder_format_of(const char *path);
int mm_decoder_is_video(const char *path);
#endif
