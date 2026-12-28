#define _GNU_SOURCE
#include "smokehd.h"
#include <linux/futex.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#define MAXT 8
#define CHUNK 64
#define PAD 16
#define QN 32
#define NBUF 4
typedef void (*task_fn)(mm_smokehd *h, int id, int n);
typedef struct { mm_smokehd *h; int id; } harg;
struct mm_smokehd {
    int w, h;
    int bw, bh, mx, my;
    double kx, ky;
    int nbx, nby;
    int native;
    int brx, bry; unsigned bfx, bfy;
    double g;
    uint32_t *buf, *snap;
    uint32_t *cur, *prev, *out;
    uint32_t *pool[NBUF];
    double stamp[NBUF];
    int icur, iprev;
    int fifo[2], nfifo;
    int32_t tapx, tapy;
    int navgx, navgy;
    double ux, uy;
    int32_t *map;
    int32_t *mapx, *mapy;
    int map_rot, map_zoom, map_ok, map_nsub;
    int16_t *share; size_t nshare;
    int dmax, share_ns, share_dmax, share_ok;
    int tdmax[MAXT];
    int knsub;
    pthread_t th;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int quit, running;
    mm_smokehd_step *jobs;
    int qhead, qn, qsubs;
    _Atomic long completed;
    double step_ms;
    _Atomic long cpu_us;
    int nmax, nuse[2], nlast;
    double ema[2][MAXT + 1];
    struct { int trial, n; double end, lock, changed; } pol[2];
    pthread_t helper[MAXT];
    harg args[MAXT];
    _Atomic unsigned gen;
    _Atomic int left;
    task_fn task;
    int task_n;
    const mm_smokehd_step *s;
    int q[6];
    _Atomic int *prog;
    _Atomic int *wait;
};
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static long thread_cpu_us(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1000000L + t.tv_nsec / 1000; }
static void fwait(_Atomic int *a, int v) { syscall(SYS_futex, (int *)a, FUTEX_WAIT_PRIVATE, v, NULL, NULL, 0); }
static void fwake(_Atomic int *a) { syscall(SYS_futex, (int *)a, FUTEX_WAKE_PRIVATE, 1 << 30, NULL, NULL, 0); }
static void fwaitu(_Atomic unsigned *a, unsigned v) { syscall(SYS_futex, (int *)a, FUTEX_WAIT_PRIVATE, (int)v, NULL, NULL, 0); }
static void fwakeu(_Atomic unsigned *a) { syscall(SYS_futex, (int *)a, FUTEX_WAKE_PRIVATE, 1 << 30, NULL, NULL, 0); }
static void lower_priority(void) { setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10); }
static void run_task(mm_smokehd *h, task_fn f, int n)
{
    if (n <= 1) { f(h, 0, 1); return; }
    h->task = f; h->task_n = n;
    atomic_store(&h->left, n - 1);
    atomic_fetch_add(&h->gen, 1);
    fwakeu(&h->gen);
    f(h, 0, n);
    int l;
    while ((l = atomic_load(&h->left)) > 0) fwait(&h->left, l);
}
static void *helper_main(void *p)
{
    harg *a = p;
    mm_smokehd *h = a->h;
    lower_priority();
    unsigned seen = 0;
    for (;;) {
        unsigned g;
        while ((g = atomic_load(&h->gen)) == seen) fwaitu(&h->gen, seen);
        seen = g;
        if (h->quit) break;
        if (a->id < h->task_n) {
            long c0 = thread_cpu_us();
            h->task(h, a->id, h->task_n);
            atomic_fetch_add(&h->cpu_us, thread_cpu_us() - c0);
            if (atomic_fetch_sub(&h->left, 1) == 1) fwake(&h->left);
        }
    }
    return NULL;
}
static inline int VX(const mm_smokehd *h, double xo) { return h->mx + (int)floor((xo - 44) * h->kx); }
static inline int VY(const mm_smokehd *h, double yo) { return h->my + (int)floor((yo - 44) * h->ky); }
static void fill_or(mm_smokehd *h, int x0, int y0, int x1, int y1, uint32_t c)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > h->bw) x1 = h->bw;
    if (y1 > h->bh) y1 = h->bh;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) h->buf[(size_t)y * h->bw + x] |= c;
}
static void sources(mm_smokehd *h, const mm_smokehd_step *s)
{
    if (s->dots) {
        for (int x = 0; x < h->w; x++) {
            double xo = x / h->kx;
            int k0 = (int)xo, k1 = k0 + 1 < 200 ? k0 + 1 : 199;
            if (k0 > 199) k0 = 199;
            double f = xo - k0;
            double a = (s->spec0[k0 * 576 / 200] >> 1) * (1 - f) + (s->spec0[k1 * 576 / 200] >> 1) * f;
            for (int line = 0; line < 2; line++) {
                double r = (line ? 177 : 110) + a;
                int y0 = h->my + (int)floor((r - 44) * h->ky), y1 = h->my + (int)floor((r - 43) * h->ky);
                if (y1 <= y0) y1 = y0 + 1;
                fill_or(h, h->mx + x, y0, h->mx + x + 1, y1, s->dot_color);
            }
        }
        return;
    }
    if (h->native) {
        for (int i = 0; i < s->ndisc; i++) {
            double cx = s->disc[i].cx, cy = s->disc[i].cy, rx = s->disc[i].rx, ry = s->disc[i].ry;
            int y0 = VY(h, cy - ry > 44 ? cy - ry : 44), y1 = VY(h, cy + ry < 244 ? cy + ry : 244) + 1;
            for (int y = y0; y < y1; y++) {
                double yo = (y - h->my + 0.5) / h->ky + 44, dy = (yo - cy) / ry;
                if (yo < 44 || yo >= 244 || dy * dy >= 1) continue;
                double half = rx * sqrt(1 - dy * dy);
                int x0 = (int)ceil((cx - half - 44) * h->kx - 0.5) + h->mx, x1 = (int)floor((cx + half - 44) * h->kx - 0.5) + h->mx + 1;
                fill_or(h, x0, y, x1, y + 1, s->disc[i].color);
            }
        }
        return;
    }
    for (int i = 0; i < s->nspan; i++) {
        const mm_smokehd_span *p = &s->span[i];
        int y0 = VY(h, p->row), y1 = VY(h, p->row + 1);
        if (y1 <= y0) y1 = y0 + 1;
        fill_or(h, VX(h, p->x0), y0, VX(h, p->x1), y1, p->color);
    }
}
static inline uint32_t blur4(const uint32_t *c, size_t s, long a, long b, long d)
{
    uint32_t t = ((c[s] & 0xfcfcfc) + (c[s + a] & 0xfcfcfc) + (c[s + b] & 0xfcfcfc) + (c[s + d] & 0xfcfcfc)) >> 2;
    return t - ((t & 0xc0c0c0) >> 6);
}
static inline uint32_t lerp8(uint32_t a, uint32_t b, unsigned w)
{
    uint32_t rb = (((a & 0xff00ff) * (256 - w) + (b & 0xff00ff) * w + 0x800080) >> 8) & 0xff00ff;
    uint32_t g = (((a & 0x00ff00) * (256 - w) + (b & 0x00ff00) * w + 0x008000) >> 8) & 0x00ff00;
    return rb | g;
}
static inline uint32_t bil(const uint32_t *c, int bw, int32_t fx, int32_t fy)
{
    const uint32_t *p = c + (size_t)(fy >> 8) * bw + (fx >> 8);
    unsigned wx = fx & 255, wy = fy & 255;
    if (!wx && !wy) return p[0] & 0xfcfcfc;
    return lerp8(lerp8(p[0] & 0xfcfcfc, p[1] & 0xfcfcfc, wx), lerp8(p[bw] & 0xfcfcfc, p[bw + 1] & 0xfcfcfc, wx), wy);
}
static inline uint32_t blur4s(const uint32_t *c, int bw, int32_t fx, int32_t fy, int32_t ax, int32_t ay)
{
    uint32_t s0 = bil(c, bw, fx, fy), s1 = bil(c, bw, fx, fy + ay), s2 = bil(c, bw, fx + ax, fy + ay), s3 = bil(c, bw, fx + ax, fy);
    uint32_t rb = (s0 & 0xff00ff) + (s1 & 0xff00ff) + (s2 & 0xff00ff) + (s3 & 0xff00ff);
    uint32_t g = (s0 >> 8 & 0xff) + (s1 >> 8 & 0xff) + (s2 >> 8 & 0xff) + (s3 >> 8 & 0xff);
    uint32_t t = ((rb >> 2) & 0xff00ff) | ((g >> 2) & 0xff) << 8;
    return t - ((t & 0xc0c0c0) >> 6);
}
static inline uint32_t bilr(const uint32_t *c, int bw, int32_t fx, int32_t fy)
{
    const uint32_t *p = c + (size_t)(fy >> 8) * bw + (fx >> 8);
    unsigned wx = fx & 255, wy = fy & 255;
    if (!wx && !wy) return p[0];
    return lerp8(lerp8(p[0], p[1], wx), lerp8(p[bw], p[bw + 1], wx), wy);
}
static inline uint32_t blur4m(const uint32_t *c, int bw, int32_t fx, int32_t fy, int32_t ax, int32_t ay)
{
    uint32_t s0 = bilr(c, bw, fx, fy), s1 = bilr(c, bw, fx, fy + ay), s2 = bilr(c, bw, fx + ax, fy + ay), s3 = bilr(c, bw, fx + ax, fy);
    uint32_t rb = (s0 & 0xff00ff) + (s1 & 0xff00ff) + (s2 & 0xff00ff) + (s3 & 0xff00ff) + 0x020002;
    uint32_t g = (s0 >> 8 & 0xff) + (s1 >> 8 & 0xff) + (s2 >> 8 & 0xff) + (s3 >> 8 & 0xff) + 2;
    return ((rb >> 2) & 0xff00ff) | ((g >> 2) & 0xff) << 8;
}
#define B4(c,bw,fx,fy,ax,ay) (last ? blur4s(c, bw, fx, fy, ax, ay) : blur4m(c, bw, fx, fy, ax, ay))
static inline uint32_t pick(const uint32_t *c, int bw, int32_t fx, int32_t fy, int32_t ax, int32_t ay, int avg, int last)
{
    const uint32_t *p = c + (size_t)((fy + 128) >> 8) * bw + ((fx + 128) >> 8);
    long a = (ay >> 8) * (long)bw, d = ax >> 8;
    if (avg == 3 && last) return blur4(c, (size_t)(p - c), a, a + d, d);
    uint32_t s0, s1, s2, s3;
    if (avg == 3) { s0 = p[0]; s1 = p[a]; s2 = p[a + d]; s3 = p[d]; }
    else if (avg == 1) { s0 = s1 = p[0]; s2 = s3 = p[d]; }
    else if (avg == 2) { s0 = s3 = p[0]; s1 = s2 = p[a]; }
    else s0 = s1 = s2 = s3 = p[0];
    if (last) { s0 &= 0xfcfcfc; s1 &= 0xfcfcfc; s2 &= 0xfcfcfc; s3 &= 0xfcfcfc; }
    uint32_t rb = (s0 & 0xff00ff) + (s1 & 0xff00ff) + (s2 & 0xff00ff) + (s3 & 0xff00ff) + (last ? 0 : 0x020002);
    uint32_t g = (s0 >> 8 & 0xff) + (s1 >> 8 & 0xff) + (s2 >> 8 & 0xff) + (s3 >> 8 & 0xff) + (last ? 0 : 2);
    uint32_t t = ((rb >> 2) & 0xff00ff) | ((g >> 2) & 0xff) << 8;
    return last ? t - ((t & 0xc0c0c0) >> 6) : t;
}
static inline __attribute__((always_inline)) uint32_t pickw(const uint32_t *c, const uint32_t *p, long a, long d, int avg, int last)
{
    if (avg == 3 && last) return blur4(c, (size_t)(p - c), a, a + d, d);
    uint32_t s0, s1, s2, s3;
    if (avg == 3) { s0 = p[0]; s1 = p[a]; s2 = p[a + d]; s3 = p[d]; }
    else if (avg == 1) { s0 = s1 = p[0]; s2 = s3 = p[d]; }
    else if (avg == 2) { s0 = s3 = p[0]; s1 = s2 = p[a]; }
    else { if (!last) return p[0]; s0 = s1 = s2 = s3 = p[0]; }
    if (last) { s0 &= 0xfcfcfc; s1 &= 0xfcfcfc; s2 &= 0xfcfcfc; s3 &= 0xfcfcfc; }
    uint32_t rb = (s0 & 0xff00ff) + (s1 & 0xff00ff) + (s2 & 0xff00ff) + (s3 & 0xff00ff) + (last ? 0 : 0x020002);
    uint32_t g = (s0 >> 8 & 0xff) + (s1 >> 8 & 0xff) + (s2 >> 8 & 0xff) + (s3 >> 8 & 0xff) + (last ? 0 : 2);
    uint32_t t = ((rb >> 2) & 0xff00ff) | ((g >> 2) & 0xff) << 8;
    return last ? t - ((t & 0xc0c0c0) >> 6) : t;
}
static void task_snap(mm_smokehd *h, int id, int n)
{
    size_t a = (size_t)h->bh * id / n, b = (size_t)h->bh * (id + 1) / n;
    memcpy(h->snap + a * h->bw, h->buf + a * h->bw, (b - a) * h->bw * sizeof(uint32_t));
}
static void task_shift(mm_smokehd *h, int id, int n)
{
    static const int sh[4][2] = { { 2, 1 }, { -2, 1 }, { 1, -2 }, { -1, -2 } };
    int t = h->s->transform, side = t == 1 || t == 2 ? 1 : -1;
    int y0 = h->h * id / n, y1 = h->h * (id + 1) / n;
    if (h->native && h->s->nsub > 1) {
        int j = h->s->sub, ns = h->s->nsub, last = j == ns - 1;
        double Dx = sh[t][0] * h->kx + side * 0.5 * (h->kx - h->navgx), Dy = sh[t][1] * h->ky + 0.5 * (h->ky - h->navgy);
        long sx = lrint((j + 1) * Dx / ns) - lrint(j * Dx / ns), sy = lrint((j + 1) * Dy / ns) - lrint(j * Dy / ns);
        int avg = (((j + 1) * h->navgx) / ns - (j * h->navgx) / ns) | (((j + 1) * h->navgy) / ns - (j * h->navgy) / ns) << 1;
        for (int y = y0; y < y1; y++) {
            size_t e = (size_t)(h->my + y) * h->bw + h->mx;
            for (int x = 0; x < h->w; x++, e++)
                h->buf[e] = pick(h->snap, h->bw, (int32_t)((h->mx + x + sx) << 8), (int32_t)((h->my + y + sy) << 8), side * 256, 256, avg, last);
        }
        return;
    }
    if (h->native) {
        double r = 1.0 / h->s->nsub;
        int last = h->s->sub == h->s->nsub - 1;
        int32_t fox = (int32_t)lrint((sh[t][0] * h->kx * r + side * 0.5 * (h->kx * r - h->tapx / 256.0)) * 256), foy = (int32_t)lrint((sh[t][1] * h->ky * r + 0.5 * (h->ky * r - h->tapy / 256.0)) * 256);
        int32_t ax = side * h->tapx, ay = h->tapy;
        for (int y = y0; y < y1; y++) {
            size_t e = (size_t)(h->my + y) * h->bw + h->mx;
            int32_t fy = ((h->my + y) << 8) + foy;
            for (int x = 0; x < h->w; x++, e++) h->buf[e] = B4(h->snap, h->bw, ((h->mx + x) << 8) + fox, fy, ax, ay);
        }
        return;
    }
    {
        int32_t fox = (int32_t)lrint(sh[t][0] * h->kx * 256), foy = (int32_t)lrint(sh[t][1] * h->ky * 256);
        int32_t ax = (int32_t)lrint(side * h->kx * 256), ay = (int32_t)lrint(h->ky * 256);
        for (int y = y0; y < y1; y++) {
            size_t e = (size_t)(h->my + y) * h->bw + h->mx;
            int32_t fy = ((h->my + y) << 8) + foy;
            for (int x = 0; x < h->w; x++, e++) h->buf[e] = blur4s(h->snap, h->bw, ((h->mx + x) << 8) + fox, fy, ax, ay);
        }
    }
}
static void task_map(mm_smokehd *h, int id, int n)
{
    int rot = h->s->rot, z = h->s->zoom;
    if (h->native) {
        int wp = h->s->nsub > 1;
        double r = wp ? 1.0 : 1.0 / h->s->nsub, sc = pow(sqrt(60.0 * 60 + (double)rot * rot) / z, r), th = atan2(rot, 60) * r;
        double offx = wp ? h->kx - h->navgx : h->kx * r - h->tapx / 256.0, offy = wp ? h->ky - h->navgy : h->ky * r - h->tapy / 256.0;
        double ca = sc * cos(th), sa = sc * sin(th);
        long dm = 0;
        for (int y = h->h * id / n; y < h->h * (id + 1) / n; y++) {
            double w = (y + 0.5) / h->ky - 100, nr = w < 0 ? 1 : -1;
            for (int x = 0; x < h->w; x++) {
                double u = (x + 0.5) / h->kx - 100, nc = u < 0 ? 1 : -1;
                double qu = ca * u - sa * w, qw = sa * u + ca * w;
                qu -= qu > 0 ? 0.5 * r : qu < 0 ? -0.5 * r : 0;
                qw -= qw > 0 ? 0.5 * r : qw < 0 ? -0.5 * r : 0;
                double fx = h->mx + (qu + 100) * h->kx - 0.5 + nc * 0.5 * offx;
                double fy = h->my + (qw + 100) * h->ky - 0.5 + nr * 0.5 * offy;
                int32_t ix = (int32_t)lrint(fx * 256), iy = (int32_t)lrint(fy * 256);
                h->mapx[(size_t)y * h->w + x] = ix;
                h->mapy[(size_t)y * h->w + x] = iy;
                long ax = labs(ix - ((long)(h->mx + x) << 8)), ay = labs(iy - ((long)(h->my + y) << 8));
                if (ax > dm) dm = ax;
                if (ay > dm) dm = ay;
            }
        }
        h->tdmax[id] = (int)dm;
        return;
    }
    for (int y = h->h * id / n; y < h->h * (id + 1) / n; y++) {
        int yo = (int)((y + 0.5) / h->ky); if (yo > 199) yo = 199;
        int w = yo - 100;
        for (int x = 0; x < h->w; x++) {
            int xo = (int)((x + 0.5) / h->kx); if (xo > 199) xo = 199;
            int u = xo - 100;
            int dy = (60 * w + rot * u) / z - w, dx = (60 * u - rot * w) / z - u;
            h->map[(size_t)y * h->w + x] = (int32_t)((h->my + y + (int)lrint(dy * h->ky)) * h->bw + h->mx + x + (int)lrint(dx * h->kx));
            h->mapx[(size_t)y * h->w + x] = (int32_t)lrint((h->mx + x + dx * h->kx) * 256);
            h->mapy[(size_t)y * h->w + x] = (int32_t)lrint((h->my + y + dy * h->ky) * 256);
        }
    }
}
static void task_share(mm_smokehd *h, int id, int n)
{
    int ns = h->share_ns, D = h->share_dmax;
    size_t m = (size_t)2 * D + 1, all = m * (size_t)ns;
    for (size_t e = all * id / n; e < all * (id + 1) / n; e++) {
        int j = (int)(e / m);
        long dd = (long)(e % m) - D;
        h->share[e] = (int16_t)(lrint((double)(j + 1) * dd / ns / 256) - lrint((double)j * dd / ns / 256));
    }
}
static void task_quad(mm_smokehd *h, int id, int n)
{
    int x0 = h->q[0], x1 = h->q[1], y0 = h->q[2], y1 = h->q[3], nr = h->q[4], nc = h->q[5];
    int dx = x1 >= x0 ? 1 : -1, dy = y1 >= y0 ? 1 : -1, nx = abs(x1 - x0) + 1, ny = abs(y1 - y0) + 1;
    int wp = h->native && h->s->nsub > 1;
    int lag = wp ? (int)(h->dmax / 256 / h->s->nsub) + 4 + CHUNK : (int)ceil(26 * h->kx) + CHUNK;
    uint32_t *buf = h->buf;
    for (int j = id; j < ny; j += n) {
        int y = y0 + j * dy;
        size_t rowe = (size_t)(h->my + y) * h->bw + h->mx;
        for (int i = 0; i < nx; i += CHUNK) {
            if (j > 0 && n > 1) {
                int need = i + lag < nx ? i + lag : nx, p, spins = 0;
                while ((p = atomic_load_explicit(&h->prog[(j - 1) * PAD], memory_order_acquire)) < need) {
                    if (++spins < 64) { __builtin_ia32_pause(); continue; }
                    atomic_store(&h->wait[(j - 1) * PAD], 1);
                    if (atomic_load_explicit(&h->prog[(j - 1) * PAD], memory_order_acquire) == p) fwait(&h->prog[(j - 1) * PAD], p);
                }
                if (spins >= 64) atomic_store(&h->wait[(j - 1) * PAD], 0);
            }
            int iend = i + CHUNK < nx ? i + CHUNK : nx;
            if (wp) {
                const int32_t *mxp = h->mapx + (size_t)y * h->w, *myp = h->mapy + (size_t)y * h->w;
                int j = h->s->sub, ns = h->s->nsub, last = j == ns - 1;
                const int16_t *T = h->share_ok ? h->share + (size_t)j * (2 * (size_t)h->share_dmax + 1) + h->share_dmax : NULL;
                int avg = (((j + 1) * h->navgx) / ns - (j * h->navgx) / ns) | (((j + 1) * h->navgy) / ns - (j * h->navgy) / ns) << 1;
                long ra = (long)nr * h->bw, rd = nc;
                const uint32_t *row = buf + (size_t)(h->my + y) * h->bw + h->mx;
                if (!T) {
                    for (int k = i; k < iend; k++) {
                        int x = x0 + k * dx;
                        long ddx = mxp[x] - ((long)(h->mx + x) << 8), ddy = myp[x] - ((long)(h->my + y) << 8);
                        long sx = lrint((double)(j + 1) * ddx / ns / 256) - lrint((double)j * ddx / ns / 256);
                        long sy = lrint((double)(j + 1) * ddy / ns / 256) - lrint((double)j * ddy / ns / 256);
                        buf[rowe + x] = pickw(buf, row + sy * h->bw + x + sx, ra, rd, avg, last);
                    }
                } else {
#define QLOOP(AVG,LAST) for (int k = i; k < iend; k++) { \
                        int x = x0 + k * dx; \
                        long sx = T[mxp[x] - ((long)(h->mx + x) << 8)], sy = T[myp[x] - ((long)(h->my + y) << 8)]; \
                        buf[rowe + x] = pickw(buf, row + sy * h->bw + x + sx, ra, rd, AVG, LAST); }
                    switch (avg * 2 + last) {
                    case 0: QLOOP(0, 0); break; case 1: QLOOP(0, 1); break;
                    case 2: QLOOP(1, 0); break; case 3: QLOOP(1, 1); break;
                    case 4: QLOOP(2, 0); break; case 5: QLOOP(2, 1); break;
                    case 6: QLOOP(3, 0); break; default: QLOOP(3, 1); break;
                    }
#undef QLOOP
                }
            } else {
                const int32_t *mxp = h->mapx + (size_t)y * h->w, *myp = h->mapy + (size_t)y * h->w;
                int32_t ax = h->native ? nc * h->tapx : (int32_t)lrint(nc * h->kx * 256), ay = h->native ? nr * h->tapy : (int32_t)lrint(nr * h->ky * 256);
                int last = h->s->sub == h->s->nsub - 1;
                for (int k = i; k < iend; k++) {
                    int x = x0 + k * dx;
                    buf[rowe + x] = B4(buf, h->bw, mxp[x], myp[x], ax, ay);
                }
            }
            if (n > 1) {
                atomic_store(&h->prog[j * PAD], iend);
                if (atomic_load(&h->wait[j * PAD])) fwake(&h->prog[j * PAD]);
            }
        }
    }
}
static void quad(mm_smokehd *h, int n, int x0, int x1, int y0, int y1, int nr, int nc)
{
    int hx = (int)lrint(100 * h->kx), hy = (int)lrint(100 * h->ky);
    int X[4] = { 0, hx - 1, hx, h->w - 1 }, Y[4] = { 0, hy - 1, hy, h->h - 1 };
#define IX(v) ((v) == 0 ? 0 : (v) == 99 ? 1 : (v) == 100 ? 2 : 3)
    h->q[0] = X[IX(x0)]; h->q[1] = X[IX(x1)]; h->q[2] = Y[IX(y0)]; h->q[3] = Y[IX(y1)]; h->q[4] = nr; h->q[5] = nc;
#undef IX
    int ny = abs(h->q[3] - h->q[2]) + 1;
    for (int j = 0; j < ny; j++) { atomic_store(&h->prog[j * PAD], 0); atomic_store(&h->wait[j * PAD], 0); }
    run_task(h, task_quad, n);
}
static void kernel(double v, int *r, unsigned *fw)
{
    int n = 0;
    if (v <= 0) { *r = 0; *fw = 0; return; }
    while ((n + 1) * (n + 2) / 3.0 <= v) n++;
    double S = n * (n + 1) * (2.0 * n + 1) / 3, f = (v * (2 * n + 1) - S) / (2 * ((n + 1.0) * (n + 1) - v));
    *r = n; *fw = (unsigned)lrint((f < 0 ? 0 : f > 1 ? 1 : f) * 256);
}
static inline void acc_add(unsigned *a, uint32_t p, int sign) { a[0] += sign * (p >> 16 & 255); a[1] += sign * (p >> 8 & 255); a[2] += sign * (p & 255); }
static void task_blur_h(mm_smokehd *h, int id, int n)
{
    int r = h->brx; unsigned fw = h->bfx;
    unsigned Wt = 256u * (2 * r + 1) + 2 * fw;
    for (int y = h->h * id / n; y < h->h * (id + 1) / n; y++) {
        const uint32_t *p = h->buf + (size_t)(h->my + y) * h->bw + h->mx;
        uint32_t *q = h->snap + (size_t)(h->my + y) * h->bw + h->mx;
        unsigned s[3] = { 0, 0, 0 };
        for (int i = -r; i <= r; i++) acc_add(s, p[i], 1);
        for (int x = 0; x < h->w; x++) {
            uint32_t a = p[x - r - 1], b = p[x + r + 1];
            unsigned R = 256 * s[0] + fw * ((a >> 16 & 255) + (b >> 16 & 255)), G = 256 * s[1] + fw * ((a >> 8 & 255) + (b >> 8 & 255)), B = 256 * s[2] + fw * ((a & 255) + (b & 255));
            q[x] = (R + Wt / 2) / Wt << 16 | (G + Wt / 2) / Wt << 8 | (B + Wt / 2) / Wt;
            acc_add(s, b, 1); acc_add(s, p[x - r], -1);
        }
    }
}
static void task_blur_v(mm_smokehd *h, int id, int n)
{
    int r = h->bry; unsigned fw = h->bfy;
    unsigned Wt = 256u * (2 * r + 1) + 2 * fw;
    int x0 = h->w * id / n, x1 = h->w * (id + 1) / n, nx = x1 - x0;
    unsigned *s = calloc((size_t)nx * 3, sizeof *s);
    if (!s) return;
    long bw = h->bw;
    const uint32_t *col0 = h->snap + (size_t)h->my * bw + h->mx + x0;
    for (int i = -r; i <= r; i++) for (int x = 0; x < nx; x++) acc_add(s + 3 * x, col0[i * bw + x], 1);
    for (int y = 0; y < h->h; y++) {
        const uint32_t *A = col0 + (long)(y - r - 1) * bw, *B = col0 + (long)(y + r + 1) * bw, *D = col0 + (long)(y - r) * bw;
        uint32_t *q = h->buf + (size_t)(h->my + y) * bw + h->mx + x0;
        for (int x = 0; x < nx; x++) {
            uint32_t a = A[x], b = B[x];
            unsigned *t = s + 3 * x;
            unsigned R = 256 * t[0] + fw * ((a >> 16 & 255) + (b >> 16 & 255)), G = 256 * t[1] + fw * ((a >> 8 & 255) + (b >> 8 & 255)), Bl = 256 * t[2] + fw * ((a & 255) + (b & 255));
            q[x] = (R + Wt / 2) / Wt << 16 | (G + Wt / 2) / Wt << 8 | (Bl + Wt / 2) / Wt;
            acc_add(t, b, 1); acc_add(t, D[x], -1);
        }
    }
    free(s);
}
static void task_out(mm_smokehd *h, int id, int n)
{
    for (int y = h->h * id / n; y < h->h * (id + 1) / n; y++)
        memcpy(h->out + (size_t)y * h->w, h->buf + (size_t)(h->my + y) * h->bw + h->mx, (size_t)h->w * 4);
}
static void run_one(mm_smokehd *h, const mm_smokehd_step *s, int want_out)
{
    double t0 = now_ms();
    long c0 = thread_cpu_us();
    h->s = s;
    int ph = s->transform >= 4;
    int n = h->nuse[ph], nw = n < 4 ? n : 4;
    if (h->native && s->nsub > 1) nw = n;
    h->nlast = n;
    mm_smokehd_step fix;
    if (s->nsub < 1) { fix = *s; fix.nsub = 1; fix.sub = 0; fix.period_ms = 50; s = &fix; h->s = s; }
    if (s->sub == 0) sources(h, s);
    if (h->native && h->knsub != s->nsub) {
        double r = 1.0 / s->nsub, vx = r * pow(h->kx, 2 * h->g), vy = r * pow(h->ky, 2 * h->g);
        h->tapx = h->tapy = 256;
        h->ux = vx / 4; h->uy = vy / 4;
        h->navgx = vx >= 1 ? s->nsub : (int)lrint(s->nsub * vx);
        h->navgy = vy >= 1 ? s->nsub : (int)lrint(s->nsub * vy);
        kernel((vx - 1) / 4, &h->brx, &h->bfx);
        kernel((vy - 1) / 4, &h->bry, &h->bfy);
        h->knsub = s->nsub;
        h->map_ok = 0;
    }
    if (s->transform < 4) {
        run_task(h, task_snap, n);
        run_task(h, task_shift, n);
    } else {
        if (!h->map_ok || h->map_rot != s->rot || h->map_zoom != s->zoom || h->map_nsub != s->nsub) {
            for (int i = 0; i < MAXT; i++) h->tdmax[i] = 0;
            run_task(h, task_map, n);
            h->map_ok = 1; h->map_rot = s->rot; h->map_zoom = s->zoom; h->map_nsub = s->nsub;
            h->dmax = 0;
            for (int i = 0; i < MAXT; i++) if (h->tdmax[i] > h->dmax) h->dmax = h->tdmax[i];
            h->share_ok = 0;
        }
        if (h->native && s->nsub > 1 && (!h->share_ok || h->share_ns != s->nsub || h->share_dmax < h->dmax)) {
            size_t need = (size_t)(2 * (size_t)h->dmax + 1) * s->nsub;
            if (need > h->nshare) { free(h->share); h->share = malloc(need * sizeof *h->share); h->nshare = h->share ? need : 0; }
            h->share_ns = s->nsub; h->share_dmax = h->dmax;
            if (h->share) { run_task(h, task_share, n); h->share_ok = 1; }
        }
        if (s->order == 0) {
            quad(h, nw, 100, 199, 0, 99, 1, -1); quad(h, nw, 199, 100, 100, 199, -1, -1);
            quad(h, nw, 99, 0, 199, 100, -1, 1); quad(h, nw, 0, 99, 99, 0, 1, 1);
        } else {
            quad(h, nw, 199, 100, 99, 0, 1, -1); quad(h, nw, 99, 0, 0, 99, 1, 1);
            quad(h, nw, 0, 99, 100, 199, -1, 1); quad(h, nw, 100, 199, 199, 100, -1, -1);
        }
    }
    if (h->native && (h->brx || h->bfx || h->bry || h->bfy)) { run_task(h, task_blur_h, n); run_task(h, task_blur_v, n); }
    if (want_out && h->out) run_task(h, task_out, n);
    h->step_ms = now_ms() - t0;
    atomic_fetch_add(&h->cpu_us, thread_cpu_us() - c0);
    double now = now_ms();
    int k = n;
    double *e = h->ema[ph];
    e[k] = e[k] > 0 ? e[k] * 0.8 + h->step_ms * 0.2 : h->step_ms;
    {
        __typeof__(h->pol[0]) *P = &h->pol[ph];
        if (P->trial) {
            P->n++;
            if (now >= P->end && P->n >= 4) {
                if (e[k] > 0.85 * e[k - 1]) { h->nuse[ph]--; P->lock = now + 10000; }
                P->trial = 0; P->changed = now;
            }
        } else if (e[k] > 0.7 * s->period_ms && k < h->nmax && now >= P->lock && now - P->changed > 200) {
            h->nuse[ph]++; e[k + 1] = 0; P->trial = 1; P->n = 0; P->end = now + 250; P->changed = now;
        } else if (k > 1 && e[k] * k / (k - 1) < 0.5 * s->period_ms && now - P->changed > 1000) {
            h->nuse[ph]--; P->changed = now;
        }
    }
}
static double mono_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int pick_out(mm_smokehd *h)
{
    for (int i = 0; i < NBUF; i++) {
        if (i == h->icur || i == h->iprev) continue;
        int used = 0;
        for (int f = 0; f < h->nfifo; f++) if (h->fifo[f] == i) used = 1;
        if (!used) return i;
    }
    int i = h->fifo[0];
    h->fifo[0] = h->fifo[1]; h->nfifo--;
    return i;
}
static void *worker(void *p)
{
    mm_smokehd *h = p;
    lower_priority();
    pthread_mutex_lock(&h->mu);
    for (;;) {
        while (!h->quit) {
            if (!h->qn) { pthread_cond_wait(&h->cv, &h->mu); continue; }
            double due = h->jobs[h->qhead].due;
            if (due <= 0 || due <= mono_s()) break;
            struct timespec ts = { (time_t)due, (long)((due - (time_t)due) * 1e9) };
            pthread_cond_timedwait(&h->cv, &h->mu, &ts);
        }
        if (h->quit) break;
        mm_smokehd_step job = h->jobs[h->qhead];
        int c = job.count < 1 ? 1 : job.count;
        h->qhead = (h->qhead + 1) % QN; h->qn--; h->qsubs -= c;
        h->running = 1;
        double t0 = now_ms();
        for (int i = 0; i < c; i++) {
            mm_smokehd_step one = job;
            one.sub = job.sub + i;
            int o = (c - 1 - i) + h->qsubs <= 1 ? pick_out(h) : -1;
            pthread_mutex_unlock(&h->mu);
            h->out = o >= 0 ? h->pool[o] : NULL;
            run_one(h, &one, o >= 0);
            pthread_mutex_lock(&h->mu);
            if (o >= 0) {
                if (h->nfifo == 2) { h->fifo[0] = h->fifo[1]; h->nfifo = 1; }
                h->fifo[h->nfifo++] = o;
                h->stamp[o] = job.stamp + i * job.period_ms / 1000.0;
            }
            atomic_fetch_add(&h->completed, 1);
            pthread_cond_broadcast(&h->cv);
        }
        h->step_ms = (now_ms() - t0) / c;
        h->running = 0;
        pthread_cond_broadcast(&h->cv);
    }
    pthread_mutex_unlock(&h->mu);
    return NULL;
}
mm_smokehd *mm_smokehd_new(void)
{
    mm_smokehd *h = calloc(1, sizeof *h);
    if (!h) return NULL;
    pthread_mutex_init(&h->mu, NULL);
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&h->cv, &ca);
    pthread_condattr_destroy(&ca);
    h->jobs = calloc(QN, sizeof *h->jobs);
    h->icur = 0; h->iprev = 1;
    long np = sysconf(_SC_NPROCESSORS_ONLN);
    h->nmax = np - 2 < 1 ? 1 : np - 2 > MAXT ? MAXT : (int)(np - 2);
    for (int i = 1; i < h->nmax; i++) {
        h->args[i] = (harg){ h, i };
        if (pthread_create(&h->helper[i], NULL, helper_main, &h->args[i])) { h->nmax = i; break; }
    }
    h->nuse[0] = h->nuse[1] = h->nlast = 1;
    if (pthread_create(&h->th, NULL, worker, h)) {
        h->quit = 1; atomic_fetch_add(&h->gen, 1); fwakeu(&h->gen);
        for (int i = 1; i < h->nmax; i++) pthread_join(h->helper[i], NULL);
        free(h->jobs); free(h); return NULL;
    }
    return h;
}
static void bufs_free(mm_smokehd *h)
{
    for (int i = 0; i < NBUF; i++) { free(h->pool[i]); h->pool[i] = NULL; }
    free(h->buf); free(h->snap); free(h->map); free(h->mapx); free(h->mapy); free((void *)h->prog); free((void *)h->wait);
    h->buf = h->snap = h->cur = h->prev = h->out = NULL; h->map = h->mapx = h->mapy = NULL; h->prog = h->wait = NULL;
}
void mm_smokehd_free(mm_smokehd *h)
{
    if (!h) return;
    pthread_mutex_lock(&h->mu);
    h->quit = 1;
    pthread_cond_broadcast(&h->cv);
    pthread_mutex_unlock(&h->mu);
    pthread_join(h->th, NULL);
    atomic_fetch_add(&h->gen, 1);
    fwakeu(&h->gen);
    for (int i = 1; i < h->nmax; i++) pthread_join(h->helper[i], NULL);
    bufs_free(h);
    free(h->jobs); free(h->share);
    pthread_mutex_destroy(&h->mu);
    pthread_cond_destroy(&h->cv);
    free(h);
}
void mm_smokehd_wait(mm_smokehd *h)
{
    pthread_mutex_lock(&h->mu);
    while (h->qn || h->running) pthread_cond_wait(&h->cv, &h->mu);
    pthread_mutex_unlock(&h->mu);
}
void mm_smokehd_drop(mm_smokehd *h)
{
    pthread_mutex_lock(&h->mu);
    h->qn = 0; h->qsubs = 0;
    while (h->running) pthread_cond_wait(&h->cv, &h->mu);
    pthread_mutex_unlock(&h->mu);
}
static inline uint32_t lerp32(uint32_t a, uint32_t b, unsigned w)
{
    uint32_t rb = (((a & 0xff00ff) * (256 - w) + (b & 0xff00ff) * w) >> 8) & 0xff00ff;
    uint32_t g = (((a & 0x00ff00) * (256 - w) + (b & 0x00ff00) * w) >> 8) & 0x00ff00;
    return rb | g;
}
static void resample(const uint32_t *in, int iw, int ih, uint32_t *o, int w, int hh)
{
    for (int y = 0; y < hh; y++)
        for (int x = 0; x < w; x++) {
            double sx = (x + 0.5) * iw / w - 0.5, sy = (y + 0.5) * ih / hh - 0.5;
            if (sx < 0) sx = 0;
            if (sy < 0) sy = 0;
            int x0 = (int)sx, y0 = (int)sy, x1 = x0 + 1 < iw ? x0 + 1 : x0, y1 = y0 + 1 < ih ? y0 + 1 : y0;
            unsigned wx = (unsigned)((sx - x0) * 256), wy = (unsigned)((sy - y0) * 256);
            o[(size_t)y * w + x] = lerp32(lerp32(in[(size_t)y0 * iw + x0], in[(size_t)y0 * iw + x1], wx),
                                          lerp32(in[(size_t)y1 * iw + x0], in[(size_t)y1 * iw + x1], wx), wy);
        }
}
int mm_smokehd_resize(mm_smokehd *h, int w, int hh, const uint32_t *init, int iw, int ih)
{
    if (w < 1 || hh < 1) return -1;
    mm_smokehd_drop(h);
    pthread_mutex_lock(&h->mu);
    h->nfifo = 0;
    for (int i = 0; i < NBUF; i++) h->stamp[i] = 0;
    pthread_mutex_unlock(&h->mu);
    if (w == h->w && hh == h->h && !init) return 0;
    double kx = w / 200.0, ky = hh / 200.0;
    int mx = (int)ceil(44 * kx), my = (int)ceil(44 * ky);
    int bw = w + 2 * mx + 1, bh = hh + 2 * my + 1;
    size_t nb = (size_t)bw * bh, nv = (size_t)w * hh;
    uint32_t *buf = calloc(nb, 4), *snap = calloc(nb, 4), *cur = calloc(nv, 4), *prev = calloc(nv, 4), *out = calloc(nv, 4), *out2 = calloc(nv, 4);
    int32_t *map = calloc(nv, 4), *mapx = calloc(nv, 4), *mapy = calloc(nv, 4);
    _Atomic int *prog = calloc((size_t)bh * PAD, sizeof *prog), *wt = calloc((size_t)bh * PAD, sizeof *wt);
    if (!buf || !snap || !cur || !prev || !out || !out2 || !map || !mapx || !mapy || !prog || !wt) {
        free(out2); free(buf); free(snap); free(cur); free(prev); free(out); free(map); free(mapx); free(mapy); free((void *)prog); free((void *)wt);
        return -1;
    }
    if (init) resample(init, iw, ih, cur, w, hh);
    else if (h->cur) resample(h->cur, h->w, h->h, cur, w, hh);
    memcpy(prev, cur, nv * 4);
    for (int y = 0; y < hh; y++) memcpy(buf + (size_t)(my + y) * bw + mx, cur + (size_t)y * w, (size_t)w * 4);
    bufs_free(h);
    h->pool[0] = cur; h->pool[1] = prev; h->pool[2] = out; h->pool[3] = out2;
    h->icur = 0; h->iprev = 1;
    h->buf = buf; h->snap = snap; h->cur = cur; h->prev = prev; h->out = NULL; h->map = map; h->mapx = mapx; h->mapy = mapy; h->prog = prog; h->wait = wt;
    h->w = w; h->h = hh; h->bw = bw; h->bh = bh; h->mx = mx; h->my = my; h->kx = kx; h->ky = ky;
    h->nbx = kx < 1 ? 1 : (int)lrint(kx); h->nby = ky < 1 ? 1 : (int)lrint(ky);
    h->native = !(w == 200 && hh == 200);
    double g = 0.5;
    h->g = g; h->knsub = 1; h->tapx = h->tapy = 256;
    kernel((pow(kx, 2 * g) - 1) / 4, &h->brx, &h->bfx);
    kernel((pow(ky, 2 * g) - 1) / 4, &h->bry, &h->bfy);
    h->map_ok = 0;
    return 0;
}
int mm_smokehd_start(mm_smokehd *h, const mm_smokehd_step *s)
{
    if (!h->cur) return 0;
    pthread_mutex_lock(&h->mu);
    if (h->qn >= QN) { pthread_mutex_unlock(&h->mu); return 0; }
    h->jobs[(h->qhead + h->qn) % QN] = *s;
    h->qn++; h->qsubs += s->count < 1 ? 1 : s->count;
    pthread_cond_signal(&h->cv);
    pthread_mutex_unlock(&h->mu);
    return 1;
}
int mm_smokehd_room(mm_smokehd *h)
{
    pthread_mutex_lock(&h->mu);
    int r = QN - h->qn;
    pthread_mutex_unlock(&h->mu);
    return r;
}
static void take(mm_smokehd *h, int prev, int cur)
{
    h->iprev = prev; h->icur = cur;
    h->prev = h->pool[prev]; h->cur = h->pool[cur];
}
int mm_smokehd_collect(mm_smokehd *h)
{
    pthread_mutex_lock(&h->mu);
    int n = h->nfifo;
    if (n) take(h, n == 2 ? h->fifo[0] : h->icur, h->fifo[n - 1]);
    h->nfifo = 0;
    pthread_mutex_unlock(&h->mu);
    return n > 0;
}
int mm_smokehd_advance(mm_smokehd *h, double t)
{
    int n = 0;
    pthread_mutex_lock(&h->mu);
    while (h->nfifo && h->stamp[h->icur] <= t) {
        take(h, h->icur, h->fifo[0]);
        h->fifo[0] = h->fifo[1]; h->nfifo--; n++;
    }
    pthread_mutex_unlock(&h->mu);
    return n;
}
void mm_smokehd_stamps(mm_smokehd *h, double *prev, double *cur, double *latest)
{
    pthread_mutex_lock(&h->mu);
    if (prev) *prev = h->stamp[h->iprev];
    if (cur) *cur = h->stamp[h->icur];
    if (latest) *latest = h->nfifo ? h->stamp[h->fifo[h->nfifo - 1]] : h->stamp[h->icur];
    pthread_mutex_unlock(&h->mu);
}
long mm_smokehd_completed(mm_smokehd *h) { return atomic_load(&h->completed); }
const uint32_t *mm_smokehd_cur(mm_smokehd *h, int *w, int *hh) { if (w) *w = h->w; if (hh) *hh = h->h; return h->cur; }
const uint32_t *mm_smokehd_prev(mm_smokehd *h) { return h->prev; }
double mm_smokehd_step_ms(mm_smokehd *h) { return h->step_ms; }
