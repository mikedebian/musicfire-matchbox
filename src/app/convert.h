#ifndef MMJB_CONVERT_H
#define MMJB_CONVERT_H
#include "../cd/encoder.h"
typedef struct {
    mm_enc_opts enc;
    int wav_rate, wav_ch, wav_bits;
    int copy;
} mm_conv_out;
enum { MM_CONV_EV_START, MM_CONV_EV_PROGRESS, MM_CONV_EV_DONE, MM_CONV_EV_FAIL, MM_CONV_EV_FINISHED };
typedef struct {
    int kind, file, pct;
    char path[1024];
    char msg[256];
} mm_conv_event;
typedef struct mm_converter mm_converter;
void mm_conv_out_name(const char *src, const char *dir, mm_enc_fmt f, char *out, size_t n);
mm_converter *mm_conv_start(char *const *src, int n, const char *dir, const mm_conv_out *o);
int mm_conv_fd(const mm_converter *c);
int mm_conv_poll(mm_converter *c, mm_conv_event *ev);
void mm_conv_free(mm_converter *c);
#endif
