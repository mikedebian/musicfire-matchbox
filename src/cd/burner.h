#ifndef MMJB_BURNER_H
#define MMJB_BURNER_H
#include <stddef.h>
typedef struct { char addr[256]; char name[160]; } mm_burn_drive;
int mm_burn_scan(mm_burn_drive *out, int max);
int mm_burn_speeds(const char *addr, int *kbs, int max);
enum { MM_BURN_TEST = 0, MM_BURN_TEST_WRITE = 1, MM_BURN_WRITE = 2 };
typedef struct {
    int data;
    char **files; int n;
    int mode;
    int speed_kbs;
    int eject;
    int cache_mb;
    int gap2;
    int hdcache;
    char tmpdir[1024];
    char volid[33];
} mm_burn_job;
enum { MM_BURN_EV_PHASE, MM_BURN_EV_PROGRESS, MM_BURN_EV_DONE };
typedef struct {
    int kind;
    int testing;
    int track, ntracks;
    int permille;
    int ok;
    int cancelled;
    char text[300];
} mm_burn_event;
typedef struct mm_burner mm_burner;
mm_burner *mm_burn_start(const char *addr, const mm_burn_job *j);
int mm_burn_fd(const mm_burner *b);
int mm_burn_poll(mm_burner *b, mm_burn_event *ev);
void mm_burn_cancel(mm_burner *b);
void mm_burn_free(mm_burner *b);
long long mm_burn_audio_frames(const char *path);
#endif
