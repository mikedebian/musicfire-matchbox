#ifndef MMJB_WALLPAPER_H
#define MMJB_WALLPAPER_H
#include "../gfx/canvas.h"
#include <stddef.h>
#define MM_WP_DIR "mfmb"
int mm_wp_split_args(const char *s, char **argv, int max, char *buf, size_t n);
void mm_wp_command_text(const char *exe, const char *args, const char *image, char *out, size_t n);
int mm_wp_write_art(const mm_canvas *art, char *path, size_t n);
int mm_wp_run(const char *exe, const char *args, const char *image, int test, char *err, size_t n);
int mm_wp_reap(char *msg, size_t n, int *fd_closed);
int mm_wp_art_changed(const mm_canvas *art);
void mm_wp_stop(void);
#endif
