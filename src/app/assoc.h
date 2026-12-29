#ifndef MMJB_ASSOC_H
#define MMJB_ASSOC_H
enum { MM_AS_MP3, MM_AS_M3U, MM_AS_WMA, MM_AS_CD, MM_AS_PLS, MM_AS_FLAC, MM_AS_OGG, MM_AS_OPUS, MM_AS_VIDEO, MM_AS_COUNT };
int mm_assoc_get(int type);
int mm_assoc_set(int type, int on);
int mm_assoc_wanted(int type);
void mm_assoc_set_wanted(int type, int on);
#endif
