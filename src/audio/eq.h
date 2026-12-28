#ifndef MMJB_EQ_H
#define MMJB_EQ_H
#include <stdint.h>
#define MM_EQ_VALUES 11
typedef struct mm_eq mm_eq;
extern const double mm_eq_band_hz[10];
mm_eq *mm_eq_new(void);
void mm_eq_free(mm_eq *e);
void mm_eq_set(mm_eq *e, int enabled, const int v[MM_EQ_VALUES]);
void mm_eq_reset(mm_eq *e);
int mm_eq_process(mm_eq *e, int16_t *buf, long frames, int channels, int rate, int *peak);
double mm_eq_curve_db(const int v[MM_EQ_VALUES], double hz);
int mm_eq_limit_level(int v0, int peak);
#endif
