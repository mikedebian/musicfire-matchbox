#ifndef MMJB_MMVISUAL_H
#define MMJB_MMVISUAL_H
#include <stdint.h>
#include "../gfx/canvas.h"
enum { MM_VIS_SPECTROMETER = 0, MM_VIS_STEREO, MM_VIS_COLORS, MM_VIS_STARS, MM_VIS_MODULES };
extern const char *const mm_vis_module_name[MM_VIS_MODULES];
#define MM_VIS_DESCRIPTION "MusicMatch Visualization V1.0"
#define MM_VIS_STEP_HZ 20
typedef struct mm_vis mm_vis;
mm_vis *mm_vis_new(int module, const char *skin);
void mm_vis_free(mm_vis *v);
int mm_vis_module(const mm_vis *v);
void mm_vis_analyse(const int16_t *pcm2048, uint8_t spec[2][576]);
void mm_vis_update(mm_vis *v, const uint8_t spec[2][576], double dt);
void mm_vis_render(mm_vis *v, mm_canvas *c, mm_rect r);
void mm_vis_set_size(mm_vis *v, int w, int h);
void mm_vis_set_cap(mm_vis *v, long pixels);
void mm_vis_set_simrate(mm_vis *v, int hz);
enum { MM_VISF_DRAW = 1, MM_VISF_SMOKE = 2 };
typedef struct { int kind; const uint32_t *prev, *cur; int w, h; unsigned t; } mm_vis_present_t;
int mm_vis_get_frame(mm_vis *v, mm_vis_present_t *f);
int mm_vis_band(const uint8_t spec[2][576], int b, int *left, int *right);
void mm_vis_reset(mm_vis *v);
#endif
