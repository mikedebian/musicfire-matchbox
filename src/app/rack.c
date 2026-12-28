#include "rack.h"
#include <stdlib.h>
static void to_ltrb(mm_rect r, int s[4]) { s[0] = r.x; s[1] = r.y; s[2] = r.x + r.w; s[3] = r.y + r.h; }
static mm_rect from_ltrb(const int s[4]) { return (mm_rect){ s[0], s[1], s[2] - s[0], s[3] - s[1] }; }
static int near(int v, int ref) { return v > ref - MM_RACK_SNAP && v < ref + MM_RACK_SNAP; }
static int overlap(int e, const int m[4], const int o[4])
{
    int a = (e + 1) % 4, b = (e + 3) % 4;
    int lo = m[a] < m[b] ? a : b, hi = lo == a ? b : a;
    return !(m[lo] > o[hi]) && !(m[hi] < o[lo]);
}
static void shift(int m[4], int e, int v)
{
    int o = (e + 2) % 4, size = m[o] - m[e];
    m[e] = v;
    m[o] = v + size;
}
int mm_rack_touching(mm_rect A, mm_rect B)
{
    int a[4], b[4];
    to_ltrb(A, a); to_ltrb(B, b);
    if ((a[1] == b[3] || a[3] == b[1]) && a[0] <= b[2] && a[2] >= b[0]) return 1;
    if ((a[0] == b[2] || a[2] == b[0]) && a[1] <= b[3] && a[3] >= b[1]) return 1;
    return 0;
}
int mm_rack_docked_under(mm_rect A, mm_rect B)
{
    return A.y == B.y + B.h && A.x <= B.x + B.w && A.x + A.w >= B.x;
}
unsigned mm_rack_group(const mm_rack_win *w, int n, int player)
{
    if (player < 0 || player >= n || !w[player].visible) return 0;
    unsigned g = 1u << player, grew = 1;
    while (grew) {
        grew = 0;
        for (int i = 0; i < n; i++) {
            if (!w[i].visible || (g >> i & 1)) continue;
            for (int k = 0; k < n; k++)
                if ((g >> k & 1) && mm_rack_touching(w[i].r, w[k].r)) { g |= 1u << i; grew = 1; break; }
        }
    }
    return g;
}
int mm_rack_snap_move(mm_rect *r, int self, const mm_rack_win *w, int n, const int *order, int norder, unsigned targets, int self_in_group)
{
    int caught = 0;
    for (int t = 0; t < norder; t++) {
        int k = order[t];
        if (k < 0 || k >= n || k == self || !w[k].visible || !(targets >> k & 1)) continue;
        int m[4], o[4], hit = 0;
        to_ltrb(*r, m); to_ltrb(w[k].r, o);
        for (int e = 0; e < 4 && !hit; e++)
            if (overlap(e, m, o) && near(m[e], o[(e + 2) % 4])) { shift(m, e, o[(e + 2) % 4]); hit = 1; }
        if (self_in_group)
            for (int e = 0; e < 4; e++)
                if (near(m[e], o[e])) shift(m, e, o[e]);
        caught |= hit;
        *r = from_ltrb(m);
    }
    return caught;
}
unsigned mm_rack_snap_size(mm_rect *r, unsigned edges, int self, const mm_rack_win *w, int n, unsigned targets)
{
    static const int bit[4] = { 4, 1, 8, 2 };
    unsigned done = 0;
    int m[4];
    to_ltrb(*r, m);
    for (int e = 0; e < 4; e++) {
        if (!(edges & (unsigned)bit[e])) continue;
        int best = 0, found = 0;
        for (int pass = 0; pass < 2 && !found; pass++)
            for (int k = 0; k < n; k++) {
                if (k == self || !w[k].visible || !(targets >> k & 1)) continue;
                int o[4];
                to_ltrb(w[k].r, o);
                int v = pass == 0 ? o[(e + 2) % 4] : o[e];
                if ((pass == 0 && !overlap(e, m, o)) || !near(m[e], v)) continue;
                if (!found || abs(m[e] - v) < abs(m[e] - best)) best = v;
                found = 1;
            }
        if (found && best != m[e]) { m[e] = best; done |= (unsigned)bit[e]; }
        else if (found) done |= (unsigned)bit[e];
    }
    *r = from_ltrb(m);
    return done;
}
int mm_rack_on_screen(mm_rect r, mm_rect a)
{
    int x0 = r.x > a.x ? r.x : a.x, y0 = r.y > a.y ? r.y : a.y;
    int x1 = r.x + r.w < a.x + a.w ? r.x + r.w : a.x + a.w, y1 = r.y + r.h < a.y + a.h ? r.y + r.h : a.y + a.h;
    int iw = x1 > x0 && y1 > y0 ? x1 - x0 : 0, ih = x1 > x0 && y1 > y0 ? y1 - y0 : 0;
    return iw >= r.w - r.w / 5 && ih >= r.h - r.h / 5;
}
unsigned mm_rack_beyond(const mm_rack_win *w, int n, int self, unsigned edge)
{
    unsigned g = 0, todo = 1u << self;
    while (todo) {
        int i = __builtin_ctz(todo);
        todo &= todo - 1;
        int a[4];
        to_ltrb(w[i].r, a);
        for (int k = 0; k < n; k++) {
            if (k == self || !w[k].visible || (g >> k & 1)) continue;
            int b[4];
            to_ltrb(w[k].r, b);
            int on = edge == 2 ? (b[1] == a[3] && b[0] <= a[2] && b[2] >= a[0])
                               : (b[0] == a[2] && b[1] <= a[3] && b[3] >= a[1]);
            if (on) { g |= 1u << k; todo |= 1u << k; }
        }
    }
    return g;
}
