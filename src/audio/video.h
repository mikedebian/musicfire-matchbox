#ifndef MMJB_VIDEO_H
#define MMJB_VIDEO_H
#include "../gfx/canvas.h"
typedef struct mm_video mm_video;
mm_video *mm_video_open(const char *path);
void mm_video_close(mm_video *v);
void mm_video_set(mm_video *v, double t, int playing, int aw, int ah);
int mm_video_take(mm_video *v, mm_canvas *out);
#endif
