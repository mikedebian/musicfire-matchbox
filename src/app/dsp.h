#ifndef MMJB_DSP_H
#define MMJB_DSP_H
#include <stddef.h>
#include "../audio/audio.h"
#include "../audio/lv2host.h"
#define MM_DSP_CFG_DIR "mfmb"
void mm_dsp_init(mm_audio *a);
void mm_dsp_save(void);
void mm_dsp_quit(void);
const char *mm_dsp_current(void);
const char *mm_dsp_name(void);
int mm_dsp_enabled(void);
int mm_dsp_ui_shown(void);
void mm_dsp_set_enabled(int on);
void mm_dsp_set_ui_shown(int on);
int mm_dsp_select(const char *uri, char *msg, size_t n);
int mm_dsp_format(int rate, int channels, char *msg, size_t n);
int mm_dsp_audio_event(char *msg, size_t n);
const mm_lv2_entry *mm_dsp_entry(void);
float mm_dsp_value(int port);
void mm_dsp_set_value(int port, float v);
void mm_dsp_defaults(void);
int mm_dsp_live(float *vals, int n, int watch);
#endif
