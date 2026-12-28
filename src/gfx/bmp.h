#ifndef MMJB_BMP_H
#define MMJB_BMP_H
#include "canvas.h"
#include <stddef.h>
int mm_bmp_decode(const unsigned char *data, size_t len, mm_canvas *out);
int mm_bmp_load(const char *path, mm_canvas *out);
int mm_ico_load(const char *path, int size, mm_canvas *out);
#endif
