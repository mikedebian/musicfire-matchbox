#ifndef MMJB_SONGDETECT_H
#define MMJB_SONGDETECT_H
#include <stdint.h>
#define MM_SD_RATE 44100
#define MM_SD_FRAMES 4096
typedef struct {
    int active;
    int threshold;
    long long gap_frames;
    int waiting;
    long long run;
    long long written;
} mm_songdet;
enum { MM_SD_DROP, MM_SD_WRITE, MM_SD_WRITE_END };
void mm_songdet_init(mm_songdet *s, int active, int gap_ms, int level_pct);
void mm_songdet_new_song(mm_songdet *s);
int mm_songdet_buffer(mm_songdet *s, const int16_t *pcm, int frames);
#endif
