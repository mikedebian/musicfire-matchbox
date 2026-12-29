#ifndef MMJB_DEVICES_H
#define MMJB_DEVICES_H
#include <stddef.h>
#define MM_MAX_DEVICES 48
typedef struct { char name[128]; char desc[256]; } mm_device;
typedef struct { mm_device dev[MM_MAX_DEVICES]; int n; } mm_device_list;
int mm_alsa_devices(mm_device_list *l);
int mm_alsa_capture_devices(mm_device_list *l);
int mm_alsa_candidates(const char *preferred, char out[][128], int max);
int mm_alsa_select_input(const char *pcm, const char *input);
typedef enum {
    MM_DISC_NO_DRIVE, MM_DISC_NO_ACCESS, MM_DISC_EMPTY, MM_DISC_NOT_READY,
    MM_DISC_DATA, MM_DISC_AUDIO, MM_DISC_ERROR
} mm_disc_state;
int mm_cd_drives(mm_device_list *l);
mm_disc_state mm_cd_state(const char *dev);
int mm_cd_disc_ready(const char *dev);
const char *mm_disc_state_text(mm_disc_state s);
int mm_cd_default(char *out, size_t n, const char *saved);
#endif
