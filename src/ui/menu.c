#include "menu.h"
#include "../gfx/text.h"
#include <stdio.h>
#include <string.h>
#define PAD 3
#define ITEM_H 22
#define SEP_H 8
#define SHADOW 4
#define TEXT_X 35
static mm_font *menu_font(void) { return mm_font_get("Segoe UI,9,FW_NORMAL"); }
static int item_h(const mm_menu_item *it) { return it->flags & MM_MI_SEPARATOR ? SEP_H : ITEM_H; }
void mm_menu_from_def(mm_menu *mn, const mm_menu_def *d, size_t n)
{
    mn->n = 0;
    for (size_t i = 0; i < n && mn->n < (int)(sizeof mn->items / sizeof mn->items[0]); i++) {
        mm_menu_item *it = &mn->items[mn->n++];
        memset(it, 0, sizeof *it);
        it->id = d[i].id;
        it->sub = d[i].sub; it->nsub = d[i].nsub;
        it->flags = (d[i].flags & MM_MD_SEPARATOR ? MM_MI_SEPARATOR : 0) |
                    (d[i].flags & MM_MD_GRAYED ? MM_MI_GRAYED : 0) |
                    (d[i].flags & MM_MD_CHECKED ? MM_MI_CHECKED : 0);
        if (!d[i].text) continue;
        const char *t = d[i].text, *tab = strchr(t, '\t');
        size_t k = 0;
        for (const char *p = t; *p && p != tab && k + 1 < sizeof it->text; p++) {
            if (*p == '&') { if (p[1] == '&') it->text[k++] = *++p; continue; }
            it->text[k++] = *p;
        }
        it->text[k] = 0;
        if (tab) snprintf(it->accel, sizeof it->accel, "%s", tab + 1);
    }
}
void mm_menu_layout(mm_menu *mn)
{
    int tw = 0, aw = 0, h = 2 * PAD;
    for (int i = 0; i < mn->n; i++) {
        h += item_h(&mn->items[i]);
        if (!(mn->items[i].flags & MM_MI_SEPARATOR)) {
            int w = mm_text_width(menu_font(), mn->items[i].text);
            if (w > tw) tw = w;
            if (mn->items[i].accel[0]) {
                w = mm_text_width(menu_font(), mn->items[i].accel);
                if (w > aw) aw = w;
            }
        }
    }
    int bw = TEXT_X + tw + 52 + (aw ? 32 + aw : 0);
    mn->w = bw + SHADOW;
    mn->h = h + SHADOW;
    mn->hover = -1;
    mn->child = -1;
}
int mm_menu_item_y(const mm_menu *mn, int i)
{
    int y = PAD;
    for (int k = 0; k < i && k < mn->n; k++) y += item_h(&mn->items[k]);
    return y;
}
static void px(mm_canvas *c, int x, int y, uint32_t v) { mm_fill(c, (mm_rect){ x, y, 1, 1 }, v); }
static void tick(mm_canvas *c, int x, int y, uint32_t col)
{
    static const char *g[] = {
        "       #",
        "      ##",
        "     ## ",
        "#   ##  ",
        "## ##   ",
        " ###    ",
        "  #     " };
    for (int r = 0; r < 7; r++)
        for (int k = 0; g[r][k]; k++)
            if (g[r][k] == '#') px(c, x + k, y + r, col);
}
void mm_menu_render(const mm_menu *mn, mm_canvas *c)
{
    int bw = mn->w - SHADOW, bh = mn->h - SHADOW;
    mm_fill(c, (mm_rect){ 0, 0, c->w, c->h }, 0);
    static const int sa[SHADOW] = { 110, 70, 35, 12 };
    for (int i = 0; i < SHADOW; i++) {
        uint32_t s = (uint32_t)sa[i] << 24;
        mm_fill(c, (mm_rect){ bw + i, SHADOW, 1, bh - SHADOW + i }, s);
        mm_fill(c, (mm_rect){ SHADOW, bh + i, bw - SHADOW + i + 1, 1 }, s);
    }
    mm_fill(c, (mm_rect){ 0, 0, bw, bh }, mm_rgb(151, 151, 151));
    mm_fill(c, (mm_rect){ 1, 1, bw - 2, bh - 2 }, mm_rgb(240, 240, 240));
    mm_fill(c, (mm_rect){ 29, PAD, 1, bh - 2 * PAD }, mm_rgb(233, 233, 233));
    mm_fill(c, (mm_rect){ 30, PAD, 1, bh - 2 * PAD }, mm_rgb(255, 255, 255));
    int y = PAD;
    for (int i = 0; i < mn->n; i++) {
        const mm_menu_item *it = &mn->items[i];
        int h = item_h(it);
        if (it->flags & MM_MI_SEPARATOR) {
            mm_fill(c, (mm_rect){ 32, y + 5, bw - 4 - 32, 1 }, mm_rgb(220, 220, 220));
            mm_fill(c, (mm_rect){ 32, y + 6, bw - 4 - 32, 1 }, mm_rgb(255, 255, 255));
        } else {
            if ((i == mn->hover || i == mn->child) && !(it->flags & MM_MI_GRAYED)) {
                mm_fill(c, (mm_rect){ 2, y, bw - 4, h }, mm_rgb(198, 220, 245));
                mm_fill(c, (mm_rect){ 3, y + 1, bw - 6, h - 2 }, mm_rgb(229, 239, 251));
            }
            if (it->flags & MM_MI_CHECKED) {
                mm_fill(c, (mm_rect){ 3, y, 22, 22 }, mm_rgb(210, 214, 217));
                mm_fill(c, (mm_rect){ 4, y + 1, 20, 20 }, mm_rgb(231, 238, 255));
                if (it->flags & MM_MI_RADIO) {
                    static const unsigned char dot[6] = { 0x1e, 0x3f, 0x3f, 0x3f, 0x3f, 0x1e };
                    for (int r = 0; r < 6; r++)
                        for (int b = 0; b < 6; b++)
                            if (dot[r] >> b & 1) mm_fill(c, (mm_rect){ 11 + b, y + 8 + r, 1, 1 }, mm_rgb(26, 21, 123));
                } else tick(c, 9, y + 7, mm_rgb(26, 21, 123));
            }
            uint32_t fg = it->flags & MM_MI_GRAYED ? mm_rgb(109, 109, 109) : mm_rgb(0, 0, 0);
            mm_text_draw(c, menu_font(), it->text, (mm_rect){ TEXT_X, y, bw - TEXT_X - 4, h }, MM_ALIGN_LEFT, fg);
            if (it->accel[0])
                mm_text_draw(c, menu_font(), it->accel, (mm_rect){ TEXT_X, y, bw - TEXT_X - 29, h },
                             MM_ALIGN_RIGHT, fg);
            if (it->sub) {
                for (int r = 0; r < 7; r++) {
                    int len = r < 4 ? r + 1 : 7 - r;
                    mm_fill(c, (mm_rect){ bw - 17, y + 8 + r, len, 1 }, fg);
                }
            }
        }
        y += h;
    }
}
int mm_menu_hit(const mm_menu *mn, int x, int y)
{
    int bw = mn->w - SHADOW;
    if (x < 1 || x >= bw - 1) return -1;
    int yy = PAD;
    for (int i = 0; i < mn->n; i++) {
        int h = item_h(&mn->items[i]);
        if (y >= yy && y < yy + h) return mn->items[i].flags & MM_MI_SEPARATOR ? -1 : i;
        yy += h;
    }
    return -1;
}
