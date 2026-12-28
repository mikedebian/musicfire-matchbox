#ifndef MMJB_ENCODER_H
#define MMJB_ENCODER_H
#include <stddef.h>
#include <stdint.h>
typedef enum { MM_ENC_WAV, MM_ENC_MP3, MM_ENC_OGG, MM_ENC_FLAC, MM_ENC_WMA, MM_ENC_OPUS } mm_enc_fmt;
typedef struct {
    mm_enc_fmt fmt;
    int kbps;
    int vbr;
    int quality;
    int hq;
    int flac_level;
    int vorbis_q;
    int mono;
    int wav_bits;
    int mp3_level;
    int lowpass_hz;
} mm_enc_opts;
typedef struct {
    char title[256], artist[256], album[256], genre[64];
    int year, track, ntracks;
    char copyright[256], comment[512], rating[64];
} mm_tags;
typedef struct mm_encoder mm_encoder;
const char *mm_enc_ext(mm_enc_fmt f);
mm_encoder *mm_enc_open(const char *path, const mm_enc_opts *o, const mm_tags *t,
                        int rate, int channels, char *err, size_t errn);
int mm_enc_write(mm_encoder *e, const int16_t *pcm, long frames);
int mm_enc_close(mm_encoder *e);
void mm_enc_abort(mm_encoder *e);
#endif
