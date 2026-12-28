#include "songdetect.h"
#include <string.h>
void mm_songdet_init(mm_songdet *s, int active, int gap_ms, int level_pct)
{
    memset(s, 0, sizeof *s);
    s->active = active != 0;
    if (gap_ms < 0) gap_ms = 0;
    if (level_pct < 0) level_pct = 0;
    if (level_pct > 100) level_pct = 100;
    s->threshold = level_pct * 0x7fff / 100;
    s->gap_frames = (long long)gap_ms * MM_SD_RATE / 1000;
    mm_songdet_new_song(s);
}
void mm_songdet_new_song(mm_songdet *s)
{
    s->waiting = s->active;
    s->written = 0;
}
int mm_songdet_buffer(mm_songdet *s, const int16_t *pcm, int frames)
{
    int silent = 0;
    for (int i = 0; i < frames; i++) {
        int l = pcm[2 * i], r = pcm[2 * i + 1];
        if (l < 0) l = -l;
        if (r < 0) r = -r;
        if (l < s->threshold && r < s->threshold) { silent++; s->run++; }
        else s->run = 0;
    }
    if (!s->active) s->waiting = 0;
    if (s->waiting && silent < (int)(frames * 0.98)) s->waiting = 0;
    if (s->waiting) return MM_SD_DROP;
    s->written += frames;
    if (s->active && s->written > 0 && s->run > s->gap_frames) return MM_SD_WRITE_END;
    return MM_SD_WRITE;
}
