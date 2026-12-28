#ifndef MMJB_IMAGE_H
#define MMJB_IMAGE_H
#include "canvas.h"
#include <stddef.h>
int mm_image_decode(const void *data, size_t n, mm_canvas *out);
int mm_image_load(const char *path, mm_canvas *out);
int mm_image_load_anim(const char *path, mm_canvas **frames, int **delays, int *n);
const char *mm_image_mime(const void *data, size_t n);
unsigned char *mm_image_png(const mm_canvas *c, size_t *n);
unsigned char *mm_image_jpeg(const mm_canvas *c, size_t *n);
#endif
