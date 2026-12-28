#include "render_sw.h"
#if defined(__SSE2__)
#include <emmintrin.h>
#endif
void mm_vis_sw_blend(const uint32_t *prev, const uint32_t *cur, uint32_t *dst, size_t n, unsigned t)
{
    if (t > 256) t = 256;
    size_t i = 0;
#if defined(__SSE2__)
    __m128i z = _mm_setzero_si128(), wb = _mm_set1_epi16((short)t), wa = _mm_set1_epi16((short)(256 - t));
    for (; i + 4 <= n; i += 4) {
        __m128i x = _mm_loadu_si128((const __m128i *)(prev + i)), y = _mm_loadu_si128((const __m128i *)(cur + i));
        __m128i lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(x, z), wa), _mm_mullo_epi16(_mm_unpacklo_epi8(y, z), wb)), 8);
        __m128i hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(x, z), wa), _mm_mullo_epi16(_mm_unpackhi_epi8(y, z), wb)), 8);
        _mm_storeu_si128((__m128i *)(dst + i), _mm_packus_epi16(lo, hi));
    }
#endif
    for (; i < n; i++) {
        uint32_t a = prev[i], b = cur[i];
        uint32_t rb = (((a & 0xff00ff) * (256 - t) + (b & 0xff00ff) * t) >> 8) & 0xff00ff;
        uint32_t g = (((a & 0x00ff00) * (256 - t) + (b & 0x00ff00) * t) >> 8) & 0x00ff00;
        dst[i] = rb | g;
    }
}
