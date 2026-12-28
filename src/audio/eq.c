#include "eq.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define TAPS 2048
#define NFFT 4096
#define NDES 8192
#define HIST (TAPS - 1)
#define MAXBLK (NFFT - HIST)
const double mm_eq_band_hz[10] = {
    3 * 44100.0 / 2048, 7 * 44100.0 / 2048, 14 * 44100.0 / 2048, 28 * 44100.0 / 2048, 46 * 44100.0 / 2048,
    93 * 44100.0 / 2048, 186 * 44100.0 / 2048, 372 * 44100.0 / 2048, 557 * 44100.0 / 2048, 836 * 44100.0 / 2048 };
typedef struct { int n; int *rev; float *c, *s; double *dc, *ds; } fft_t;
struct mm_eq {
    fft_t f4, f8;
    int want_on, want_v[MM_EQ_VALUES], dirty;
    int rate;
    int ident;
    float *hr, *hi;
    float *nr, *ni;
    float *hist[2];
    int hist_ch;
    float *xr, *xi, *yr, *yi;
    float tr[MAXBLK], ti[MAXBLK];
    double *dr, *di;
};
static int fft_init(fft_t *f, int n)
{
    f->n = n;
    f->rev = malloc(sizeof(int) * (size_t)n);
    f->c = malloc(sizeof(float) * (size_t)n / 2);
    f->s = malloc(sizeof(float) * (size_t)n / 2);
    if (!f->rev || !f->c || !f->s) return -1;
    int bits = 0;
    while ((1 << bits) < n) bits++;
    for (int i = 0; i < n; i++) {
        int r = 0;
        for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        f->rev[i] = r;
    }
    f->dc = malloc(sizeof(double) * (size_t)n / 2);
    f->ds = malloc(sizeof(double) * (size_t)n / 2);
    if (!f->dc || !f->ds) return -1;
    for (int i = 0; i < n / 2; i++) {
        f->dc[i] = cos(2 * M_PI * i / n); f->ds[i] = sin(2 * M_PI * i / n);
        f->c[i] = (float)f->dc[i]; f->s[i] = (float)f->ds[i];
    }
    return 0;
}
static void fft_free(fft_t *f) { free(f->rev); free(f->c); free(f->s); free(f->dc); free(f->ds); }
static void fft_run(const fft_t *f, float *re, float *im, int inv)
{
    int n = f->n;
    for (int i = 0; i < n; i++) {
        int j = f->rev[i];
        if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        int half = len >> 1, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < half; k++) {
                float wr = f->c[k * step], wi = inv ? f->s[k * step] : -f->s[k * step];
                int a = i + k, b = a + half;
                float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
    }
}
static void fftd_run(const fft_t *f, double *re, double *im, int inv)
{
    int n = f->n;
    for (int i = 0; i < n; i++) {
        int j = f->rev[i];
        if (j > i) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        int half = len >> 1, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < half; k++) {
                double wr = f->dc[k * step], wi = inv ? f->ds[k * step] : -f->ds[k * step];
                int a = i + k, b = a + half;
                double tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
    }
}
double mm_eq_curve_db(const int v[MM_EQ_VALUES], double hz)
{
    double pre = v[0] - 50, x;
    if (hz <= mm_eq_band_hz[0]) x = v[1];
    else if (hz >= mm_eq_band_hz[9]) x = v[10];
    else {
        int k = 0;
        while (k < 8 && hz > mm_eq_band_hz[k + 1]) k++;
        double t = (hz - mm_eq_band_hz[k]) / (mm_eq_band_hz[k + 1] - mm_eq_band_hz[k]);
        x = v[k + 1] + t * (v[k + 2] - v[k + 1]);
    }
    return 0.4 * (x + pre - 50);
}
int mm_eq_limit_level(int v0, int peak)
{
    if (peak <= 0) return 100;
    double t = 21.715 * log((double)peak) - 225.7;
    int l = v0 - (int)t;
    return l < 0 ? 0 : l > 100 ? 100 : l;
}
static int flat(int on, const int v[MM_EQ_VALUES])
{
    if (!on) return 1;
    for (int i = 0; i < MM_EQ_VALUES; i++) if (v[i] != 50) return 0;
    return 1;
}
static void design(mm_eq *e, const int v[MM_EQ_VALUES], int rate)
{
    double *re = e->dr, *im = e->di;
    for (int k = 0; k <= NDES / 2; k++) {
        double db = mm_eq_curve_db(v, (double)k * rate / NDES);
        re[k] = db * M_LN10 / 20.0; im[k] = 0;
        if (k && k < NDES / 2) { re[NDES - k] = re[k]; im[NDES - k] = 0; }
    }
    fftd_run(&e->f8, re, im, 1);
    for (int n = 0; n < NDES; n++) {
        double c = re[n] / NDES;
        re[n] = n == 0 || n == NDES / 2 ? c : n < NDES / 2 ? 2 * c : 0;
        im[n] = 0;
    }
    fftd_run(&e->f8, re, im, 0);
    for (int k = 0; k < NDES; k++) {
        double m = exp(re[k]);
        double ph = im[k];
        re[k] = m * cos(ph); im[k] = m * sin(ph);
    }
    fftd_run(&e->f8, re, im, 1);
    for (int n = 0; n < NFFT; n++) {
        double h = n < TAPS ? re[n] / NDES : 0;
        int t0 = TAPS - TAPS / 8;
        if (n >= t0 && n < TAPS) h *= 0.5 * (1 + cos(M_PI * (n - t0) / (TAPS - t0)));
        e->nr[n] = (float)h; e->ni[n] = 0;
    }
    fft_run(&e->f4, e->nr, e->ni, 0);
}
mm_eq *mm_eq_new(void)
{
    mm_eq *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    int bad = fft_init(&e->f4, NFFT) | fft_init(&e->f8, NDES);
    size_t fs = sizeof(float) * NFFT;
    e->hr = calloc(1, fs); e->hi = calloc(1, fs); e->nr = calloc(1, fs); e->ni = calloc(1, fs);
    e->xr = malloc(fs); e->xi = malloc(fs); e->yr = malloc(fs); e->yi = malloc(fs);
    e->hist[0] = calloc(HIST, sizeof(float)); e->hist[1] = calloc(HIST, sizeof(float));
    e->dr = malloc(sizeof(double) * NDES); e->di = malloc(sizeof(double) * NDES);
    if (bad || !e->hr || !e->hi || !e->nr || !e->ni || !e->xr || !e->xi || !e->yr || !e->yi ||
        !e->hist[0] || !e->hist[1] || !e->dr || !e->di) { mm_eq_free(e); return NULL; }
    for (int i = 0; i < MM_EQ_VALUES; i++) e->want_v[i] = 50;
    e->ident = 1;
    return e;
}
void mm_eq_free(mm_eq *e)
{
    if (!e) return;
    fft_free(&e->f4); fft_free(&e->f8);
    free(e->hr); free(e->hi); free(e->nr); free(e->ni);
    free(e->xr); free(e->xi); free(e->yr); free(e->yi);
    free(e->hist[0]); free(e->hist[1]); free(e->dr); free(e->di);
    free(e);
}
void mm_eq_set(mm_eq *e, int enabled, const int v[MM_EQ_VALUES])
{
    e->want_on = enabled != 0;
    for (int i = 0; i < MM_EQ_VALUES; i++) e->want_v[i] = v[i] < 0 ? 0 : v[i] > 100 ? 100 : v[i];
    e->dirty = 1;
}
void mm_eq_reset(mm_eq *e)
{
    memset(e->hist[0], 0, sizeof(float) * HIST);
    memset(e->hist[1], 0, sizeof(float) * HIST);
}
static void keep_history(mm_eq *e, const int16_t *buf, long n, int ch)
{
    for (int c = 0; c < ch && c < 2; c++) {
        float *h = e->hist[c];
        if (n >= HIST) {
            for (long i = 0; i < HIST; i++) h[i] = buf[(n - HIST + i) * ch + c];
        } else {
            memmove(h, h + n, sizeof(float) * (size_t)(HIST - n));
            for (long i = 0; i < n; i++) h[HIST - n + i] = buf[i * ch + c];
        }
    }
}
static void filter(mm_eq *e, const float *hr, const float *hi)
{
    for (int k = 0; k < NFFT; k++) {
        float a = e->xr[k], b = e->xi[k];
        e->yr[k] = a * hr[k] - b * hi[k];
        e->yi[k] = a * hi[k] + b * hr[k];
    }
    fft_run(&e->f4, e->yr, e->yi, 1);
}
static int process_block(mm_eq *e, int16_t *buf, long frames, int channels, int rate, int *peak)
{
    int pk = 0;
    if (channels != e->hist_ch) { mm_eq_reset(e); e->hist_ch = channels; }
    int fade = 0, to_ident = 0;
    if (e->dirty || rate != e->rate) {
        e->dirty = 0;
        int id = flat(e->want_on, e->want_v);
        if (id) to_ident = 1;
        else design(e, e->want_v, rate);
        if (!(id && e->ident)) fade = 1;
        e->rate = rate;
        if (!fade) e->ident = id;
    }
    if (e->ident && !fade) {
        for (long i = 0; i < frames * channels; i++) { int a = abs(buf[i]); if (a > pk) pk = a; }
        keep_history(e, buf, frames, channels);
        if (peak) *peak = pk;
        return 0;
    }
    for (int i = 0; i < HIST; i++) { e->xr[i] = e->hist[0][i]; e->xi[i] = channels == 2 ? e->hist[1][i] : 0; }
    for (long i = 0; i < frames; i++) {
        e->xr[HIST + i] = buf[i * channels];
        e->xi[HIST + i] = channels == 2 ? buf[i * channels + 1] : 0;
    }
    for (long i = HIST + frames; i < NFFT; i++) e->xr[i] = e->xi[i] = 0;
    keep_history(e, buf, frames, channels);
    fft_run(&e->f4, e->xr, e->xi, 0);
    const float sc = 1.0f / NFFT;
    float *outr = NULL, *outi = NULL;
    if (fade && !e->ident) {
        filter(e, e->hr, e->hi);
        for (long i = 0; i < frames; i++) { e->tr[i] = e->yr[HIST + i] * sc; e->ti[i] = e->yi[HIST + i] * sc; }
        outr = e->tr; outi = e->ti;
    }
    if (fade && to_ident) {
        for (long i = 0; i < frames; i++) { e->yr[HIST + i] = buf[i * channels] / sc; e->yi[HIST + i] = (channels == 2 ? buf[i * channels + 1] : 0) / sc; }
    } else {
        if (fade) { memcpy(e->hr, e->nr, sizeof(float) * NFFT); memcpy(e->hi, e->ni, sizeof(float) * NFFT); }
        filter(e, e->hr, e->hi);
    }
    for (long i = 0; i < frames; i++) {
        float l = e->yr[HIST + i] * sc, r = e->yi[HIST + i] * sc;
        if (fade) {
            float t = (float)(i + 1) / (float)frames;
            float ol = outr ? outr[i] : buf[i * channels], orr = outr ? outi[i] : (channels == 2 ? buf[i * channels + 1] : 0);
            l = ol + (l - ol) * t; r = orr + (r - orr) * t;
        }
        long li = lrintf(l), ri = lrintf(r);
        if (labs(li) > pk) pk = (int)labs(li);
        buf[i * channels] = (int16_t)(li > 32767 ? 32767 : li < -32768 ? -32768 : li);
        if (channels == 2) {
            if (labs(ri) > pk) pk = (int)labs(ri);
            buf[i * channels + 1] = (int16_t)(ri > 32767 ? 32767 : ri < -32768 ? -32768 : ri);
        }
    }
    if (fade) e->ident = to_ident;
    if (peak) *peak = pk;
    return 1;
}
int mm_eq_process(mm_eq *e, int16_t *buf, long frames, int channels, int rate, int *peak)
{
    if (peak) *peak = 0;
    if (!e || frames <= 0 || channels < 1 || channels > 2 || rate <= 0) return 0;
    int any = 0;
    for (long done = 0; done < frames; ) {
        long n = frames - done > 2048 ? 2048 : frames - done;
        int pk = 0;
        any |= process_block(e, buf + done * channels, n, channels, rate, &pk);
        if (peak && pk > *peak) *peak = pk;
        done += n;
    }
    return any;
}
