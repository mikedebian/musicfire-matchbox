#include "radiopage.h"
#include "../gfx/image.h"
#include "../gfx/text.h"
#include "../skin/ini.h"
#include "../platform/window.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define DW 475
#define TOP 80
enum { H_NONE, H_PLAY, H_SEND, H_EDIT, H_SAVE, H_HI, H_LOW, H_LINK0, H_LINK1, H_LINK2, H_CREATE,
       H_MORE, H_HOMEPAGE, H_DPLAY, H_DSAVE, H_DSEND,
       H_BROWSE0 = 100, H_POP = 200, H_MINE = 300, H_MINE_EDIT = 400, H_ROW = 1000, H_ROW_INFO = 20000, H_FACET = 40000 };
typedef struct { mm_rect r; int id; } hit;
static hit g_hits[600]; static int g_nhits;
static void add_hit(mm_rect r, int id) { if (g_nhits < (int)(sizeof g_hits / sizeof g_hits[0])) { g_hits[g_nhits].r = r; g_hits[g_nhits].id = id; g_nhits++; } }
typedef struct { uint32_t bg, fg, acc, acctext, line, dark, light, barfg; mm_font *f, *fb, *fs, *ft; int lh; } pal;
static uint32_t mix(uint32_t a, uint32_t b, int pct)
{
    int r = (int)((a >> 16 & 255) * (100 - pct) + (b >> 16 & 255) * pct) / 100;
    int g = (int)((a >> 8 & 255) * (100 - pct) + (b >> 8 & 255) * pct) / 100;
    int bl = (int)((a & 255) * (100 - pct) + (b & 255) * pct) / 100;
    return mm_rgb(r, g, bl);
}
static void font_spec(char *out, size_t n, const char *skin, int pt, int bold)
{
    char face[64] = "Arial";
    if (skin) { size_t k = strcspn(skin, ","); if (k > 0 && k < sizeof face) { memcpy(face, skin, k); face[k] = 0; } }
    snprintf(out, n, "%s,%d,%s", face, pt, bold ? "FW_BOLD" : "FW_NORMAL");
}
static int lum(uint32_t c) { return (int)(((c >> 16) & 255) * 299 + ((c >> 8) & 255) * 587 + (c & 255) * 114) / 1000; }
static int pic_color(mm_theme *t, const char *key, uint32_t *out, unsigned long long *acc)
{
    const char *f = mm_ini_get(mm_theme_ini(t), "MMJB_WideDefaults", key);
    const mm_canvas *b = f && *f ? mm_theme_bitmap(t, f) : NULL;
    if (!b || b->w <= 0 || b->h <= 0) return 0;
    unsigned long long r = 0, g = 0, bl = 0, n = 0;
    for (int y = 0; y < b->h; y++)
        for (int x = 0; x < b->w; x++) {
            uint32_t c = b->px[y * b->stride + x];
            if ((c & 0xffffff) == 0xff00ff) continue;
            r += c >> 16 & 255; g += c >> 8 & 255; bl += c & 255; n++;
        }
    if (!n) return 0;
    if (acc) { acc[0] += r; acc[1] += g; acc[2] += bl; acc[3] += n; }
    if (out) *out = mm_rgb((int)(r / n), (int)(g / n), (int)(bl / n));
    return 1;
}
static uint32_t readable(uint32_t want, uint32_t bg)
{
    int d = lum(want) - lum(bg);
    if (d < 0) d = -d;
    return d >= 90 ? want : lum(bg) > 128 ? mm_rgb(0, 0, 0) : mm_rgb(255, 255, 255);
}
static void palette(mm_theme *t, pal *p)
{
    const char *S = "MMJB_WideDefaults";
    unsigned long long a4[4] = { 0, 0, 0, 0 };
    pic_color(t, "TopBorderTile", NULL, a4); pic_color(t, "LeftBorderTile", NULL, a4); pic_color(t, "BottomBorderTile", NULL, a4);
    uint32_t frame = a4[3] ? mm_rgb((int)(a4[0] / a4[3]), (int)(a4[1] / a4[3]), (int)(a4[2] / a4[3]))
                           : mm_theme_color(t, S, "BackColor", mm_rgb(181, 181, 181));
    int light = lum(frame) > 110;
    p->bg = frame;
    p->acc = light ? mix(frame, mm_rgb(0, 0, 0), 22) : mix(frame, mm_rgb(255, 255, 255), 14);
    p->dark = mix(frame, mm_rgb(0, 0, 0), light ? 60 : 45);
    p->light = mix(frame, mm_rgb(255, 255, 255), light ? 45 : 30);
    p->line = mix(frame, mm_rgb(0, 0, 0), 55);
    p->fg = readable(mm_theme_color(t, S, "TextColor", mm_rgb(0, 0, 0)), p->bg);
    p->acctext = readable(mm_theme_color(t, S, "HighLightTextColor", mm_rgb(255, 255, 255)), p->acc);
    p->barfg = readable(p->fg, p->light);
    const char *fs = mm_ini_get(mm_theme_ini(t), S, "Font");
    char spec[96];
    font_spec(spec, sizeof spec, fs, 8, 0); p->f = mm_font_get(spec);
    font_spec(spec, sizeof spec, fs, 8, 1); p->fb = mm_font_get(spec);
    font_spec(spec, sizeof spec, fs, 7, 1); p->fs = mm_font_get(spec);
    font_spec(spec, sizeof spec, fs, 11, 0); p->ft = mm_font_get(spec);
    int a = 10, d = 3;
    mm_text_metrics(p->f, &a, &d);
    p->lh = a + d + 1;
    if (p->lh < 10) p->lh = 10;
}
static void rrect(mm_canvas *c, mm_rect r, int rad, uint32_t col)
{
    if (r.w <= 0 || r.h <= 0) return;
    if (rad * 2 > r.h) rad = r.h / 2;
    if (rad * 2 > r.w) rad = r.w / 2;
    for (int y = 0; y < r.h; y++) {
        int in = 0;
        int dy = y < rad ? rad - y : y >= r.h - rad ? y - (r.h - rad - 1) : 0;
        if (dy) { int k = rad * rad - dy * dy; int s = 0; while ((s + 1) * (s + 1) <= k) s++; in = rad - s; }
        mm_fill(c, (mm_rect){ r.x + in, r.y + y, r.w - 2 * in, 1 }, col);
    }
}
static void rframe(mm_canvas *c, mm_rect r, int rad, uint32_t fill, uint32_t line)
{
    rrect(c, r, rad, line);
    rrect(c, (mm_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, rad > 1 ? rad - 1 : rad, fill);
}
static void arch(mm_canvas *c, int cx, int base, int rx, int ry, uint32_t col)
{
    for (int y = 0; y < ry; y++) {
        double dy = (double)(ry - y) / ry;
        double k = 1 - dy * dy; if (k < 0) k = 0;
        int hw = 0; double s = rx * 1.0; double v = s * s * k; while ((hw + 1) * (double)(hw + 1) <= v) hw++;
        mm_fill(c, (mm_rect){ cx - hw, base - ry + y, 2 * hw, 1 }, col);
    }
}
static void text(mm_canvas *c, mm_font *f, const char *s, mm_rect r, int align, uint32_t col) { mm_text_draw(c, f, s, r, align, col); }
static void caps(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 1 < n; s++) out[k++] = (*s >= 'a' && *s <= 'z') ? (char)(*s - 32) : *s;
    out[k] = 0;
}
static void station_line(const mm_rstation *s, char *out, size_t n)
{
    char fmt[48] = "";
    if (s->codec[0] && s->bitrate > 0) snprintf(fmt, sizeof fmt, "%s %dK", s->codec, s->bitrate);
    else if (s->codec[0]) snprintf(fmt, sizeof fmt, "%s", s->codec);
    else if (s->bitrate > 0) snprintf(fmt, sizeof fmt, "%dK", s->bitrate);
    caps(out, n, fmt);
}
void mm_radiopage_init(mm_radiopage *p, const char *html_help_dir)
{
    memset(p, 0, sizeof *p);
    p->hover = -1;
    p->v.view = MM_RV_HOME;
    snprintf(p->v.title, sizeof p->v.title, "Popular Stations");
    p->hist[0] = p->v; p->nhist = 1; p->hpos = 0;
    char path[800];
    snprintf(path, sizeof path, "%s/Radio1.gif", html_help_dir);
    mm_canvas pic;
    if (mm_image_load(path, &pic) == 0) {
        mm_rect l = { 5, 3, 123, 32 };
        if (pic.w >= l.x + l.w && pic.h >= l.y + l.h && mm_canvas_init(&p->logo, l.w, l.h) == 0) {
            mm_blit(&p->logo, 0, 0, &pic, l.x, l.y, l.w, l.h);
            p->have_logo = 1;
        }
        mm_canvas_free(&pic);
    }
}
void mm_radiopage_free(mm_radiopage *p)
{
    if (p->have_logo) mm_canvas_free(&p->logo);
    if (p->have_detail_logo) mm_canvas_free(&p->detail_logo);
    free(p->pop); free(p->st); free(p->fa);
    memset(p, 0, sizeof *p);
}
static void draw_top(mm_radiopage *p, const pal *q, mm_canvas *c, mm_rect r)
{
    int W = r.w < DW ? DW : r.w;
    int cx = r.x + W / 2;
    int dx = cx - (r.x + 237);
    int rx = r.x + W;
    if (p->have_logo) {
        mm_rect lp = { r.x + 4, r.y + 2, p->logo.w + 2, p->logo.h + 2 };
        mm_fill(c, lp, q->line);
        mm_blit(c, lp.x + 1, lp.y + 1, &p->logo, 0, 0, p->logo.w, p->logo.h);
    }
    arch(c, cx, r.y + 78, 121, 76, q->line);
    arch(c, cx, r.y + 78, 118, 73, q->acc);
    mm_rect play = { r.x + 205 + dx, r.y, 65, 13 };
    rframe(c, play, 6, p->hover == H_PLAY ? q->dark : q->acc, q->line);
    text(c, q->fs, p->playing || p->connecting ? "STOP" : "PLAY", play, MM_ALIGN_CENTER, q->acctext);
    add_hit(play, H_PLAY);
    text(c, q->ft, "My Station", (mm_rect){ r.x + 160 + dx, r.y + 15, 154, 17 }, MM_ALIGN_CENTER, q->acctext);
    mm_rect disp = { r.x + 150 + dx, r.y + 35, 176, 31 };
    rframe(c, disp, 8, q->dark, q->line);
    char fmt[64] = "", st[sizeof p->now.name];
    if (p->now.uuid[0]) station_line(&p->now, fmt, sizeof fmt);
    text(c, q->fs, fmt, (mm_rect){ disp.x + 4, disp.y + 1, disp.w - 8, 9 }, MM_ALIGN_CENTER, mix(q->acctext, q->dark, 30));
    const char *mid = !p->now.uuid[0] ? "" : p->failed ? "STATION UNAVAILABLE" : p->connecting ? "CONNECTING..." :
                      p->playing ? (p->track[0] ? p->track : "NOW PLAYING...") : "STOPPED";
    text(c, q->f, mid, (mm_rect){ disp.x + 6, disp.y + 10, disp.w - 12, 10 }, MM_ALIGN_CENTER, mix(q->acctext, q->dark, 15));
    snprintf(st, sizeof st, "%s", p->now.uuid[0] ? p->now.name : "Choose a station below");
    text(c, q->fb, st, (mm_rect){ disp.x + 6, disp.y + 20, disp.w - 12, 11 }, MM_ALIGN_CENTER, q->acctext);
    int ws = mm_text_width(q->fs, "SEND TO FRIEND") + 14, we = mm_text_width(q->fs, "EDIT") + 24, wv = mm_text_width(q->fs, "SAVE STATION") + 14;
    int bx = cx - (ws + we + wv) / 2;
    mm_rect send = { bx, r.y + 67, ws, 12 }, edit = { bx + ws, r.y + 67, we, 12 }, save = { bx + ws + we, r.y + 67, wv, 12 };
    rframe(c, send, 6, p->hover == H_SEND ? q->dark : q->acc, q->line);
    text(c, q->fs, "SEND TO FRIEND", send, MM_ALIGN_CENTER, q->acctext);
    mm_fill(c, edit, q->line); mm_fill(c, (mm_rect){ edit.x, edit.y + 1, edit.w, edit.h - 2 }, p->hover == H_EDIT ? mix(q->light, q->acc, 20) : q->light);
    text(c, q->fs, "EDIT", edit, MM_ALIGN_CENTER, q->barfg);
    rframe(c, save, 6, p->hover == H_SAVE ? q->dark : q->acc, q->line);
    text(c, q->fs, "SAVE STATION", save, MM_ALIGN_CENTER, q->acctext);
    add_hit(send, H_SEND); add_hit(edit, H_EDIT); add_hit(save, H_SAVE);
    int hw = mm_text_width(q->fs, "HI"), lw = mm_text_width(q->fs, "LOW"), bw_bar = mm_text_width(q->fs, "|");
    int bww = 10 + mm_text_width(q->fs, "BANDWIDTH") + 6 + hw + bw_bar + 6 + lw + 14;
    if (bww > send.x - r.x - 2) bww = send.x - r.x - 2;
    mm_rect bw = { r.x, r.y + 66, bww, 13 };
    rframe(c, bw, 6, q->light, q->line);
    int x = bw.x + 10;
    text(c, q->fs, "BANDWIDTH", (mm_rect){ x, bw.y, 80, bw.h }, MM_ALIGN_LEFT, q->barfg);
    x += mm_text_width(q->fs, "BANDWIDTH") + 6;
    mm_rect hi = { x - 2, bw.y, hw + 4, bw.h }, lo = { x + hw + bw_bar + 6, bw.y, lw + 4, bw.h };
    int ad = lum(q->acc) - lum(q->light); if (ad < 0) ad = -ad;
    uint32_t on = ad >= 60 ? q->acc : q->barfg;
    text(c, q->fs, "HI", hi, MM_ALIGN_CENTER, !p->low ? on : mix(q->barfg, q->light, 45));
    text(c, q->fs, "|", (mm_rect){ x + hw + 2, bw.y, bw_bar + 2, bw.h }, MM_ALIGN_CENTER, q->barfg);
    text(c, q->fs, "LOW", lo, MM_ALIGN_CENTER, p->low ? on : mix(q->barfg, q->light, 45));
    add_hit(hi, H_HI); add_hit(lo, H_LOW);
    static const char *links[] = { "SEARCH STATIONS", "BROWSE STATIONS", "RECENTLY ADDED" };
    for (int i = 0; i < 3; i++) {
        int w = mm_text_width(q->fs, links[i]);
        mm_rect lr = { rx - 8 - w, r.y + 6 + 11 * i, w, 11 };
        text(c, q->fs, links[i], lr, MM_ALIGN_RIGHT, p->hover == H_LINK0 + i ? q->acc : q->fg);
        add_hit(lr, H_LINK0 + i);
    }
    int cw = mm_text_width(q->fs, "CREATE NEW STATION") + 28;
    mm_rect cr = { rx - cw, r.y + 66, cw, 13 };
    rframe(c, cr, 6, p->hover == H_CREATE ? mix(q->light, q->acc, 20) : q->light, q->line);
    text(c, q->fs, "CREATE NEW STATION", (mm_rect){ cr.x + 8, cr.y, cr.w - 22, cr.h }, MM_ALIGN_LEFT, q->barfg);
    for (int i = 0; i < 4; i++) mm_fill(c, (mm_rect){ cr.x + cr.w - 12 + i, cr.y + 3 + i, 1, 7 - 2 * i }, q->barfg);
    add_hit(cr, H_CREATE);
}
static void panel(mm_canvas *c, const pal *q, mm_rect r, const char *title, const char *right)
{
    rframe(c, r, 5, q->acc, q->line);
    char t[200];
    caps(t, sizeof t, title);
    text(c, q->fb, t, (mm_rect){ r.x + 12, r.y + 3, r.w - 24, 12 }, MM_ALIGN_LEFT, q->acctext);
    if (right && right[0]) text(c, q->f, right, (mm_rect){ r.x + 12, r.y + 3, r.w - 24, 12 }, MM_ALIGN_RIGHT, mix(q->acctext, q->acc, 25));
}
static void bullet(mm_canvas *c, int x, int y, uint32_t col) { rrect(c, (mm_rect){ x, y, 7, 7 }, 3, col); }
static void draw_home(mm_radiopage *p, const pal *q, mm_canvas *c, mm_rect r)
{
    int cw = r.w * 126 / DW; if (cw < 120) cw = 120;
    mm_rect pop = { r.x, r.y, r.w - cw - 3, r.h }, mine = { r.x + r.w - cw, r.y, cw, r.h };
    panel(c, q, pop, "Popular Stations", p->loading && !p->npop ? "Loading..." : p->npop ? "" : p->status);
    int colx[3] = { 14, pop.w * 136 / 346, pop.w * 243 / 346 }, rows = 6;
    int need = (p->npop + 2) / 3; if (need > rows) rows = need;
    for (int i = 0; i < p->npop; i++) {
        int col = i / rows, row = i % rows;
        if (col > 2) break;
        int y = pop.y + 20 + row * q->lh;
        if (y + q->lh > pop.y + pop.h - 2) continue;
        int x = pop.x + colx[col];
        int w = (col < 2 ? colx[col + 1] : pop.w - 6) - colx[col] - 4;
        mm_rect rr = { x, y, w, q->lh };
        if (p->now.uuid[0] && !strcmp(p->now.uuid, p->pop[i].uuid)) bullet(c, x - 9, y + (q->lh - 7) / 2, q->acctext);
        text(c, p->hover == H_POP + i ? q->fb : q->f, p->pop[i].name, rr, MM_ALIGN_LEFT, q->acctext);
        add_hit(rr, H_POP + i);
    }
    panel(c, q, mine, "Custom Stations", "");
    if (!p->nmine) {
        text(c, q->f, "Save Station adds the", (mm_rect){ mine.x + 14, mine.y + 20, mine.w - 20, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 30));
        text(c, q->f, "station playing here.", (mm_rect){ mine.x + 14, mine.y + 20 + q->lh, mine.w - 20, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 30));
    }
    for (int i = 0; i < p->nmine; i++) {
        int y = mine.y + 20 + i * q->lh;
        if (y + q->lh > mine.y + mine.h - 2) break;
        int ew = mm_text_width(q->f, "Edit") + 4;
        mm_rect nr = { mine.x + 14, y, mine.w - 22 - ew, q->lh }, er = { mine.x + mine.w - 8 - ew, y, ew, q->lh };
        if (p->now.uuid[0] && !strcmp(p->now.uuid, p->mine[i].uuid)) bullet(c, mine.x + 5, y + (q->lh - 7) / 2, q->acctext);
        text(c, q->fb, p->mine[i].name, nr, MM_ALIGN_LEFT, p->hover == H_MINE + i ? mix(q->acctext, q->acc, 25) : q->acctext);
        text(c, q->f, "Edit", er, MM_ALIGN_RIGHT, p->hover == H_MINE_EDIT + i ? mix(q->acctext, q->acc, 30) : q->acctext);
        add_hit(nr, H_MINE + i); add_hit(er, H_MINE_EDIT + i);
    }
}
static void scrollbar(mm_canvas *c, const pal *q, mm_rect area, int first, int shown, int total)
{
    if (total <= shown || shown <= 0) return;
    mm_rect tr = { area.x + area.w - 5, area.y, 3, area.h };
    mm_fill(c, tr, q->dark);
    int th = area.h * shown / total; if (th < 8) th = 8;
    int ty = area.y + (area.h - th) * first / (total - shown > 0 ? total - shown : 1);
    mm_fill(c, (mm_rect){ tr.x, ty, 3, th }, q->acctext);
}
static void draw_list(mm_radiopage *p, const pal *q, mm_canvas *c, mm_rect r)
{
    char right[260];
    if (p->loading && !p->nst) snprintf(right, sizeof right, "Loading...");
    else if (p->status[0]) snprintf(right, sizeof right, "%s", p->status);
    else snprintf(right, sizeof right, "%d station%s", p->nst, p->nst == 1 ? "" : "s");
    panel(c, q, r, p->v.title, right);
    mm_rect body = { r.x + 6, r.y + 18, r.w - 12, r.h - 22 };
    int rows = body.h / q->lh; if (rows < 1) rows = 1;
    int total = p->nst + (p->more ? 1 : 0);
    if (p->scroll > total - rows) p->scroll = total - rows;
    if (p->scroll < 0) p->scroll = 0;
    p->rows_shown = rows;
    int cname = body.w * 46 / 100, ccc = body.w * 8 / 100, cfmt = body.w * 14 / 100;
    int iw = mm_text_width(q->f, "Details") + 6;
    for (int k = 0; k < rows && p->scroll + k < total; k++) {
        int i = p->scroll + k, y = body.y + k * q->lh;
        if (i == p->nst) {
            mm_rect mr = { body.x + 8, y, body.w - 16, q->lh };
            text(c, q->fb, p->loading ? "Loading..." : "More stations...", mr, MM_ALIGN_LEFT, p->hover == H_MORE ? mix(q->acctext, q->acc, 25) : q->acctext);
            add_hit(mr, H_MORE);
            continue;
        }
        const mm_rstation *s = &p->st[i];
        if (p->hover == H_ROW + i) mm_fill(c, (mm_rect){ body.x, y, body.w - 6, q->lh }, q->dark);
        if (p->now.uuid[0] && !strcmp(p->now.uuid, s->uuid)) bullet(c, body.x, y + (q->lh - 7) / 2, q->acctext);
        int x = body.x + 10;
        char fmt[48], tags[256];
        station_line(s, fmt, sizeof fmt);
        snprintf(tags, sizeof tags, "%s", s->tags);
        for (char *t = tags; *t; t++) if (*t == ',') *t = ' ';
        mm_rect rr = { body.x, y, body.w - iw - 8, q->lh };
        text(c, q->f, s->name[0] ? s->name : "(no name)", (mm_rect){ x, y, cname - 12, q->lh }, MM_ALIGN_LEFT, q->acctext);
        text(c, q->f, s->cc, (mm_rect){ x + cname, y, ccc, q->lh }, MM_ALIGN_LEFT, q->acctext);
        text(c, q->f, fmt, (mm_rect){ x + cname + ccc, y, cfmt, q->lh }, MM_ALIGN_LEFT, q->acctext);
        text(c, q->f, tags, (mm_rect){ x + cname + ccc + cfmt, y, rr.w - (cname + ccc + cfmt) - 12, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 30));
        mm_rect ir = { body.x + body.w - iw - 8, y, iw, q->lh };
        text(c, q->f, "Details", ir, MM_ALIGN_RIGHT, p->hover == H_ROW_INFO + i ? mix(q->acctext, q->acc, 30) : q->acctext);
        add_hit(rr, H_ROW + i); add_hit(ir, H_ROW_INFO + i);
    }
    scrollbar(c, q, body, p->scroll, rows, total);
}
static const char *browse_items[] = { "Top Stations", "Popular Stations", "Recently Added", "Genres", "Countries", "Languages" };
static void draw_browse(mm_radiopage *p, const pal *q, mm_canvas *c, mm_rect r)
{
    panel(c, q, r, "Browse Stations", "");
    text(c, q->fb, "STATIONS", (mm_rect){ r.x + 14, r.y + 20, 150, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 25));
    text(c, q->fb, "BROWSE BY", (mm_rect){ r.x + r.w / 2, r.y + 20, 150, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 25));
    static const char *hint[] = { "the most voted", "the most played today", "new and changed",
                                  "rock, jazz, news ...", "where they broadcast", "what they speak" };
    for (int i = 0; i < 6; i++) {
        int col = i / 3, row = i % 3;
        mm_rect ir = { r.x + 14 + col * (r.w / 2 - 14), r.y + 22 + (row + 1) * (q->lh + 3), r.w / 2 - 28, q->lh };
        text(c, p->hover == H_BROWSE0 + i ? q->fb : q->f, browse_items[i], ir, MM_ALIGN_LEFT, q->acctext);
        int w = mm_text_width(q->fb, browse_items[i]);
        text(c, q->f, hint[i], (mm_rect){ ir.x + w + 10, ir.y, ir.w - w - 10, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 40));
        add_hit((mm_rect){ ir.x, ir.y, w + 4, q->lh }, H_BROWSE0 + i);
    }
}
static void draw_facets(mm_radiopage *p, const pal *q, mm_canvas *c, mm_rect r)
{
    panel(c, q, r, p->v.title, p->loading && !p->nfa ? "Loading..." : p->status[0] ? p->status : "");
    mm_rect body = { r.x + 6, r.y + 18, r.w - 12, r.h - 22 };
    int rows = body.h / q->lh; if (rows < 1) rows = 1;
    int cols = body.w / 170; if (cols < 1) cols = 1; if (cols > 4) cols = 4;
    int per = rows * cols;
    int total_rows = (p->nfa + cols - 1) / cols;
    if (p->scroll > total_rows - rows) p->scroll = total_rows - rows;
    if (p->scroll < 0) p->scroll = 0;
    p->rows_shown = rows;
    int cw = (body.w - 8) / cols;
    for (int k = 0; k < per; k++) {
        int row = k % rows, col = k / rows;
        int i = (p->scroll + row) * cols + col;
        if (i >= p->nfa) continue;
        mm_rect ir = { body.x + 8 + col * cw, body.y + row * q->lh, cw - 8, q->lh };
        char t[140];
        snprintf(t, sizeof t, "%s", p->fa[i].name);
        if (t[0] >= 'a' && t[0] <= 'z') t[0] = (char)(t[0] - 32);
        char n[24]; snprintf(n, sizeof n, "%d", p->fa[i].count);
        int nw = mm_text_width(q->f, n);
        text(c, p->hover == H_FACET + i ? q->fb : q->f, t, (mm_rect){ ir.x, ir.y, ir.w - nw - 6, ir.h }, MM_ALIGN_LEFT, q->acctext);
        text(c, q->f, n, ir, MM_ALIGN_RIGHT, mix(q->acctext, q->acc, 40));
        add_hit(ir, H_FACET + i);
    }
    scrollbar(c, q, body, p->scroll, rows, total_rows);
}
static void field(mm_canvas *c, const pal *q, int x, int *y, int w, const char *label, const char *v, int hitid)
{
    if (!v || !v[0]) return;
    text(c, q->fb, label, (mm_rect){ x, *y, 80, q->lh }, MM_ALIGN_LEFT, mix(q->acctext, q->acc, 25));
    mm_rect vr = { x + 84, *y, w - 84, q->lh };
    text(c, q->f, v, vr, MM_ALIGN_LEFT, q->acctext);
    if (hitid) add_hit(vr, hitid);
    *y += q->lh + 2;
}
static void draw_detail(mm_radiopage *p, const pal *q, mm_canvas *c, mm_rect r)
{
    const mm_rstation *s = &p->detail;
    panel(c, q, r, s->name[0] ? s->name : "Station", "");
    int x = r.x + 14, y = r.y + 22;
    if (p->have_detail_logo) {
        mm_canvas sc;
        int lw = p->detail_logo.w, lh = p->detail_logo.h, m = 64;
        if (lw > m || lh > m) { if (lw >= lh) { lh = lh * m / lw; lw = m; } else { lw = lw * m / lh; lh = m; } }
        if (lw > 0 && lh > 0 && mm_canvas_scale(&p->detail_logo, lw, lh, &sc) == 0) {
            mm_blit(c, x, y, &sc, 0, 0, sc.w, sc.h);
            mm_canvas_free(&sc);
        }
        x += 76;
    }
    int w = r.w - (x - r.x) - 14;
    char fmt[64], tags[256], cc[96];
    station_line(s, fmt, sizeof fmt);
    if (s->hls) snprintf(fmt + strlen(fmt), sizeof fmt - strlen(fmt), "%sHLS", fmt[0] ? ", " : "");
    {
        size_t k = 0;
        for (const char *g = s->tags; *g && k + 3 < sizeof tags; g++) { tags[k++] = *g; if (*g == ',') tags[k++] = ' '; }
        tags[k] = 0;
    }
    snprintf(cc, sizeof cc, "%s%s%s%s", s->country, s->country[0] && s->cc[0] ? " (" : s->cc, s->country[0] && s->cc[0] ? s->cc : "", s->country[0] && s->cc[0] ? ")" : "");
    field(c, q, x, &y, w, "Country", cc, 0);
    field(c, q, x, &y, w, "Language", s->language, 0);
    field(c, q, x, &y, w, "Genre", tags, 0);
    field(c, q, x, &y, w, "Format", fmt, 0);
    field(c, q, x, &y, w, "Homepage", s->homepage, H_HOMEPAGE);
    field(c, q, x, &y, w, "Stream", s->url, 0);
    if (!s->ok) field(c, q, x, &y, w, "Check", "the directory's last check could not reach this station", 0);
    static const char *acts[] = { "PLAY", "SAVE STATION", "SEND TO FRIEND" };
    int ax = x;
    y += 4;
    for (int i = 0; i < 3; i++) {
        int aw = mm_text_width(q->fs, acts[i]) + 18;
        mm_rect ar = { ax, y, aw, 13 };
        if (y + 13 > r.y + r.h - 2) break;
        rframe(c, ar, 6, p->hover == H_DPLAY + i ? q->dark : q->light, q->line);
        text(c, q->fs, acts[i], ar, MM_ALIGN_CENTER, p->hover == H_DPLAY + i ? q->acctext : q->barfg);
        add_hit(ar, H_DPLAY + i);
        ax += aw + 6;
    }
}
void mm_radiopage_render(mm_radiopage *p, mm_theme *t, mm_canvas *c, mm_rect r)
{
    pal q;
    palette(t, &q);
    g_nhits = 0;
    p->view = r;
    mm_fill(c, r, q.bg);
    mm_rect in = { r.x + 4, r.y + 4, r.w - 8, r.h - 8 };
    if (in.w < 40 || in.h < 40) return;
    draw_top(p, &q, c, in);
    mm_rect low = { in.x, in.y + TOP, in.w, in.h - TOP };
    if (low.h < 30) return;
    switch (p->v.view) {
    case MM_RV_HOME: draw_home(p, &q, c, low); break;
    case MM_RV_LIST: draw_list(p, &q, c, low); break;
    case MM_RV_BROWSE: draw_browse(p, &q, c, low); break;
    case MM_RV_FACETS: draw_facets(p, &q, c, low); break;
    case MM_RV_DETAIL: draw_detail(p, &q, c, low); break;
    }
}
static int hit_at(int x, int y)
{
    for (int i = g_nhits - 1; i >= 0; i--) {
        mm_rect r = g_hits[i].r;
        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) return g_hits[i].id;
    }
    return H_NONE;
}
static int open_view(mm_radiopage *p, int view, int kind, const char *arg, const char *title)
{
    p->act_view = view; p->act_kind = kind;
    snprintf(p->act_arg, sizeof p->act_arg, "%s", arg ? arg : "");
    snprintf(p->act_title, sizeof p->act_title, "%s", title);
    return MM_RP_OPEN;
}
static const mm_rstation *selected(const mm_radiopage *p)
{
    if (p->v.view == MM_RV_DETAIL && p->detail.uuid[0]) return &p->detail;
    return p->now.uuid[0] ? &p->now : NULL;
}
int mm_radiopage_pointer(mm_radiopage *p, int kind, int x, int y, int wheel)
{
    int h = hit_at(x, y);
    if (kind == MM_PTR_LEAVE) h = H_NONE;
    if (kind == MM_PTR_WHEEL) {
        if (p->v.view != MM_RV_LIST && p->v.view != MM_RV_FACETS) return MM_RP_NONE;
        int old = p->scroll;
        p->scroll += wheel * 3;
        if (p->scroll < 0) p->scroll = 0;
        return p->scroll != old ? MM_RP_REDRAW : MM_RP_NONE;
    }
    if (kind == MM_PTR_MOTION || kind == MM_PTR_LEAVE) {
        if (h == p->hover) return MM_RP_NONE;
        p->hover = h;
        return MM_RP_REDRAW;
    }
    if (kind != MM_PTR_DOWN) return MM_RP_NONE;
    const mm_rstation *sel = selected(p);
    switch (h) {
    case H_PLAY: return MM_RP_PLAY_CURRENT;
    case H_SEND: case H_DSEND: if (h == H_DSEND) sel = &p->detail; if (!sel) return MM_RP_NO_STATION; p->act_st = *sel; return MM_RP_SEND;
    case H_SAVE: case H_DSAVE: if (h == H_DSAVE) sel = &p->detail; if (!sel) return MM_RP_NO_STATION; p->act_st = *sel; return MM_RP_SAVE;
    case H_DPLAY: p->act_st = p->detail; return MM_RP_PLAY;
    case H_EDIT: return MM_RP_EDIT;
    case H_CREATE: return MM_RP_CREATE;
    case H_HI: if (!p->low) return MM_RP_NONE; p->low = 0; p->act_index = 0; return MM_RP_BANDWIDTH;
    case H_LOW: if (p->low) return MM_RP_NONE; p->low = 1; p->act_index = 1; return MM_RP_BANDWIDTH;
    case H_LINK0: return MM_RP_SEARCH;
    case H_LINK1: return open_view(p, MM_RV_BROWSE, -1, "", "Browse Stations");
    case H_LINK2: return open_view(p, MM_RV_LIST, MM_RB_RECENT, "", "Recently Added");
    case H_MORE: return p->loading ? MM_RP_NONE : MM_RP_MORE;
    case H_HOMEPAGE: if (!p->detail.homepage[0]) return MM_RP_NONE; p->act_st = p->detail; return MM_RP_HOMEPAGE;
    }
    if (h >= H_FACET) {
        int i = h - H_FACET;
        if (i >= p->nfa) return MM_RP_NONE;
        int k = p->v.kind == MM_RB_COUNTRIES ? MM_RB_COUNTRY : p->v.kind == MM_RB_LANGUAGES ? MM_RB_LANGUAGE : MM_RB_TAG;
        char t[140]; snprintf(t, sizeof t, "%s", p->fa[i].name);
        if (t[0] >= 'a' && t[0] <= 'z') t[0] = (char)(t[0] - 32);
        return open_view(p, MM_RV_LIST, k, k == MM_RB_COUNTRY ? p->fa[i].code : p->fa[i].name, t);
    }
    if (h >= H_ROW_INFO) {
        int i = h - H_ROW_INFO;
        if (i >= p->nst) return MM_RP_NONE;
        p->act_st = p->st[i];
        return open_view(p, MM_RV_DETAIL, -1, p->st[i].uuid, p->st[i].name);
    }
    if (h >= H_ROW) { int i = h - H_ROW; if (i >= p->nst) return MM_RP_NONE; p->act_st = p->st[i]; return MM_RP_PLAY; }
    if (h >= H_MINE_EDIT) { p->act_index = h - H_MINE_EDIT; return MM_RP_EDIT_ONE; }
    if (h >= H_MINE) { int i = h - H_MINE; if (i >= p->nmine) return MM_RP_NONE; p->act_st = p->mine[i]; return MM_RP_PLAY; }
    if (h >= H_POP) { int i = h - H_POP; if (i >= p->npop) return MM_RP_NONE; p->act_st = p->pop[i]; return MM_RP_PLAY; }
    if (h >= H_BROWSE0) {
        switch (h - H_BROWSE0) {
        case 0: return open_view(p, MM_RV_LIST, MM_RB_VOTES, "", "Top Stations");
        case 1: return open_view(p, MM_RV_LIST, MM_RB_TOP, "", "Popular Stations");
        case 2: return open_view(p, MM_RV_LIST, MM_RB_RECENT, "", "Recently Added");
        case 3: return open_view(p, MM_RV_FACETS, MM_RB_TAGS, "", "Genres");
        case 4: return open_view(p, MM_RV_FACETS, MM_RB_COUNTRIES, "", "Countries");
        case 5: return open_view(p, MM_RV_FACETS, MM_RB_LANGUAGES, "", "Languages");
        }
    }
    return MM_RP_NONE;
}
void mm_radiopage_go(mm_radiopage *p, const mm_rview *v)
{
    p->v = *v;
    if (p->hpos + 1 >= (int)(sizeof p->hist / sizeof p->hist[0])) {
        memmove(p->hist, p->hist + 1, sizeof p->hist - sizeof p->hist[0]);
        p->hpos--;
    }
    p->hist[++p->hpos] = *v;
    p->nhist = p->hpos + 1;
    p->scroll = 0; p->status[0] = 0; p->hover = -1;
}
int mm_radiopage_back(mm_radiopage *p)
{
    if (p->hpos <= 0) return 0;
    p->v = p->hist[--p->hpos];
    p->scroll = 0; p->status[0] = 0;
    return 1;
}
int mm_radiopage_next(mm_radiopage *p)
{
    if (p->hpos + 1 >= p->nhist) return 0;
    p->v = p->hist[++p->hpos];
    p->scroll = 0; p->status[0] = 0;
    return 1;
}
void mm_radiopage_set_list(mm_radiopage *p, const mm_rresult *r, int limit)
{
    p->loading = 0;
    p->status[0] = 0;
    if (r->err) { snprintf(p->status, sizeof p->status, "%s", r->msg[0] ? r->msg : "The station directory could not be reached."); return; }
    if (r->stale) snprintf(p->status, sizeof p->status, "The directory could not be reached: an older copy.");
    if (r->fa || r->kind == MM_RB_TAGS || r->kind == MM_RB_COUNTRIES || r->kind == MM_RB_LANGUAGES) {
        free(p->fa); p->fa = NULL; p->nfa = 0;
        if (r->nfa) { p->fa = malloc((size_t)r->nfa * sizeof *p->fa); if (p->fa) { memcpy(p->fa, r->fa, (size_t)r->nfa * sizeof *p->fa); p->nfa = r->nfa; } }
        return;
    }
    int keep = p->v.offset > 0 ? p->nst : 0;
    mm_rstation *n = realloc(keep ? p->st : NULL, (size_t)(keep + r->nst + 1) * sizeof *n);
    if (!keep) { free(p->st); p->st = NULL; p->nst = 0; }
    if (!n) return;
    p->st = n;
    memcpy(p->st + keep, r->st, (size_t)r->nst * sizeof *p->st);
    p->nst = keep + r->nst;
    p->more = limit > 0 && r->nst >= limit;
}
void mm_radiopage_set_popular(mm_radiopage *p, const mm_rresult *r)
{
    p->loading = 0;
    if (r->err) { snprintf(p->status, sizeof p->status, "%s", r->msg[0] ? r->msg : "The station directory could not be reached."); return; }
    free(p->pop); p->pop = NULL; p->npop = 0;
    if (!r->nst) return;
    p->pop = malloc((size_t)r->nst * sizeof *p->pop);
    if (!p->pop) return;
    memcpy(p->pop, r->st, (size_t)r->nst * sizeof *p->pop);
    p->npop = r->nst;
    p->status[0] = 0;
    if (r->stale) snprintf(p->status, sizeof p->status, "An older copy");
}
void mm_radiopage_set_detail_logo(mm_radiopage *p, const char *file)
{
    if (p->have_detail_logo) { mm_canvas_free(&p->detail_logo); p->have_detail_logo = 0; }
    if (file && file[0] && mm_image_load(file, &p->detail_logo) == 0) p->have_detail_logo = 1;
}
