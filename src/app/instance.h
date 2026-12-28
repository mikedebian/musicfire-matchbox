#ifndef MMJB_INSTANCE_H
#define MMJB_INSTANCE_H
#include <stddef.h>
int mm_instance_start(int argc, char **argv, int *fd);
char **mm_instance_accept(int fd, int *argc);
void mm_instance_free_args(char **a);
void mm_instance_stop(void);
typedef void (*mm_plfile_fn)(void *user, const char *path, const char *title, int secs);
int mm_plfile_read(const char *path, mm_plfile_fn fn, void *user);
typedef struct { const char *path, *title, *artist; int secs; } mm_plentry;
void mm_playlists_dir(char *out, size_t n);
void mm_mkdirs(const char *dir);
int mm_plfile_write(const char *path, const mm_plentry *e, int n);
#endif
