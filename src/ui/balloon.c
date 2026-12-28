#include "balloon.h"
#include "../gfx/text.h"
#include <string.h>
#define INFOBK 0xffffffe1u
#define INFOTEXT 0xff000000u
#define LH 13
static mm_font *font(int bold) { return mm_font_get(bold ? "MS Sans Serif,8,FW_BOLD" : "MS Sans Serif,8,FW_NORMAL"); }
static int wrap(const char *s, int w, int *maxw, void (*fn)(void *, const char *, int), void *u)
{
    mm_font *f = font(0);
    char line[512];
    int n = 0;
    *maxw = 0;
    while (*s) {
        size_t len = strcspn(s, "\n"), take = len;
        if (len > sizeof line - 1) len = take = sizeof line - 1;
        memcpy(line, s, len); line[len] = 0;
        if (mm_text_width(f, line) > w) {
            size_t sp = 0, k;
            for (k = 1; k <= len; k++) {
                memcpy(line, s, k); line[k] = 0;
                if (mm_text_width(f, line) > w) break;
                if (s[k] == ' ') sp = k;
            }
            take = sp ? sp : k > 1 ? k - 1 : 1;
        }
        memcpy(line, s, take); line[take] = 0;
        int lw = mm_text_width(f, line);
        if (lw > *maxw) *maxw = lw;
        if (fn) fn(u, line, n);
        n++;
        s += take;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return n;
}
void mm_balloon_layout(mm_balloon *b, const char *title, const char *text)
{
    b->title = title; b->text = text;
    int tw = mm_text_width(font(1), title), cw;
    int head = 24 + tw, width = 80;
    if (width < head) width = head;
    int lines = wrap(text, width, &cw, NULL, NULL);
    int th = 16 + 6;
    int textw = width + 2, texth = th + lines * LH + 2;
    b->w = textw + 4 + 20;
    int body = texth + 2 + 26;
    b->tail = b->w < 30 ? 0 : body / 3 < 20 ? body / 3 : 20;
    b->h = body + b->tail;
    int cw11 = b->cls[0] ? b->cls[0]->w : 11, ch11 = b->cls[0] ? b->cls[0]->h : 11;
    b->close = (mm_rect){ b->w - 12 - cw11 + 5, b->tail + 14 - 13 + 4, cw11, ch11 };
}
static int corner_in(int x, int y, int cx, int cy, double r)
{
    double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
    return dx * dx + dy * dy <= r * r;
}
static int inside(const mm_balloon *b, int x, int y)
{
    int t = b->tail, w = b->w, h = b->h;
    double r = 6.5;
    if (y >= t && y < h && x >= 0 && x < w) {
        int cx = x < 7 ? 7 : x >= w - 7 ? w - 7 : -1, cy = y < t + 7 ? t + 7 : y >= h - 7 ? h - 7 : -1;
        if (cx < 0 || cy < 0) return 1;
        return corner_in(x, y, cx, cy, r);
    }
    if (t > 0 && y >= 0 && y < t + 3) {
        double ax = 0, ay = 0, bx = 16, by = t + 2, qx = 17 + t, qy = t + 2, px = x + 0.5, py = y + 0.5;
        double d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
        double d2 = (px - qx) * (by - qy) - (bx - qx) * (py - qy);
        double d3 = (px - ax) * (qy - ay) - (qx - ax) * (py - ay);
        int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
        return !(neg && pos);
    }
    return 0;
}
struct linectx { mm_canvas *c; int x, y, w; };
static void draw_line(void *u, const char *line, int i)
{
    struct linectx *l = u;
    mm_text_draw(l->c, font(0), line, (mm_rect){ l->x, l->y + i * LH, l->w, LH }, MM_ALIGN_LEFT, INFOTEXT);
}
void mm_balloon_render(const mm_balloon *b, mm_canvas *c)
{
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            uint32_t p = 0;
            if (inside(b, x, y)) {
                int edge = !inside(b, x - 1, y) || !inside(b, x + 1, y) || !inside(b, x, y - 1) || !inside(b, x, y + 1);
                p = edge ? INFOTEXT : INFOBK;
            }
            c->px[y * c->stride + x] = p;
        }
    int tx = 12, ty = b->tail + 14, tw = b->w - 24;
    if (b->icon) mm_draw_masked(c, tx, ty, b->icon, NULL);
    mm_text_draw(c, font(1), b->title, (mm_rect){ tx + 24, ty, tw - 24, 16 }, MM_ALIGN_LEFT, INFOTEXT);
    int mw;
    struct linectx l = { c, tx, ty + 22, tw };
    wrap(b->text, tw, &mw, draw_line, &l);
    const mm_canvas *n = b->cls[0], *hot = b->cls[2];
    if (b->hot && hot) mm_blit(c, b->close.x, b->close.y, hot, 0, 0, hot->w, hot->h);
    else if (n)
        for (int y = 0; y < n->h; y++)
            for (int x = 0; x < n->w; x++)
                if (!(n->px[y * n->stride + x] & 0xffffff)) {
                    int dx = b->close.x + x, dy = b->close.y + y;
                    if (dx >= 0 && dy >= 0 && dx < c->w && dy < c->h) c->px[dy * c->stride + dx] = INFOTEXT;
                }
}
int mm_balloon_pointer(mm_balloon *b, int kind, int x, int y)
{
    int in = x >= b->close.x && y >= b->close.y && x < b->close.x + b->close.w && y < b->close.y + b->close.h;
    if (kind == 3 ) in = 0;
    if (kind == 1 && in) return 2;
    if (in != b->hot) { b->hot = in; return 1; }
    return 0;
}
