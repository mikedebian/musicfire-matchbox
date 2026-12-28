#ifndef MMJB_CHIME_H
#define MMJB_CHIME_H
#include <stddef.h>
typedef struct { int format, channels, rate, bits; unsigned char *data; size_t size; } mm_chime_wav;
int mm_chime_load(const char *path, mm_chime_wav *w);
int mm_chime_play(const char *path, const char *device);
enum { MM_DONE_USER, MM_DONE_THEME, MM_DONE_MADE };
int mm_chime_done_path(char *out, size_t n, const char *cfgdir);
#endif
