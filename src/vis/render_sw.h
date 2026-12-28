#ifndef MMJB_RENDER_SW_H
#define MMJB_RENDER_SW_H
#include <stddef.h>
#include <stdint.h>
void mm_vis_sw_blend(const uint32_t *prev, const uint32_t *cur, uint32_t *dst, size_t n, unsigned t);
#endif
