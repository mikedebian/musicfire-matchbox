#ifndef MMJB_UPDATE_H
#define MMJB_UPDATE_H
#include <stddef.h>
typedef struct {
    int folder;
    char dir[4096];
    char prefix[4096];
} mm_update_place;
int mm_update_local_rev(void);
int mm_update_remote_rev(int *rev);
int mm_update_where(mm_update_place *w);
int mm_update_originals_ok(const char *dir);
int mm_update_start(const mm_update_place *w, const char *originals);
int mm_update_poll(char *buf, size_t n, int *status);
void mm_update_stop(void);
#endif
