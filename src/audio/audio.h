#ifndef MMJB_AUDIO_H
#define MMJB_AUDIO_H
#include <stdint.h>
#include <stddef.h>
typedef struct mm_audio mm_audio;
typedef enum { MM_AUDIO_STOPPED, MM_AUDIO_PLAYING, MM_AUDIO_PAUSED } mm_audio_state;
typedef enum { MM_AUDIO_EV_NONE, MM_AUDIO_EV_END, MM_AUDIO_EV_ERROR, MM_AUDIO_EV_EQLEVEL, MM_AUDIO_EV_DSP, MM_AUDIO_EV_OPENED } mm_audio_event;
typedef struct {
    char title[256], artist[256], album[256];
    int kbps, rate, channels;
    double duration;
} mm_audio_info;
mm_audio *mm_audio_new(const char *device);
void mm_audio_set_device(mm_audio *a, const char *device);
void mm_audio_free(mm_audio *a);
int mm_audio_open(mm_audio *a, const char *path, mm_audio_info *info);
unsigned mm_audio_open_async(mm_audio *a, const char *path);
int mm_audio_open_result(mm_audio *a, unsigned gen, mm_audio_info *info);
int mm_audio_opening(mm_audio *a);
unsigned mm_audio_stream_meta(mm_audio *a, char *name, size_t nn, char *title, size_t tn);
int mm_audio_play(mm_audio *a);
void mm_audio_pause(mm_audio *a, int pause);
void mm_audio_stop(mm_audio *a);
int mm_audio_seek(mm_audio *a, double seconds);
void mm_audio_set_volume(mm_audio *a, double v);
double mm_audio_position(mm_audio *a);
double mm_audio_duration(mm_audio *a);
const char *mm_audio_error(mm_audio *a);
void mm_audio_set_eq(mm_audio *a, int on, const int v[11]);
int mm_audio_eq_level(mm_audio *a);
int mm_audio_vis_pcm(mm_audio *a, int16_t *dst, int frames, int *rate);
unsigned mm_audio_vis_gen(mm_audio *a);
struct mm_lv2_inst;
void mm_audio_set_dsp(mm_audio *a, struct mm_lv2_inst *in);
struct mm_lv2_inst *mm_audio_dsp(mm_audio *a);
void mm_audio_dsp_enable(mm_audio *a, int on);
void mm_audio_dsp_control(mm_audio *a, int port, float v);
int mm_audio_dsp_values(mm_audio *a, float *out, int n, int watch);
struct mm_lv2_inst *mm_audio_dsp_reclaim(mm_audio *a);
int mm_audio_dsp_wanted(mm_audio *a, int *rate, int *channels, int *bad);
int mm_audio_event_fd(mm_audio *a);
mm_audio_event mm_audio_take_event(mm_audio *a);
#endif
