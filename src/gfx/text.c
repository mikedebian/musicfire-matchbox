#include "text.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include <fontconfig/fontconfig.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
struct mm_font {
    char spec[200];
    FT_Face face;
    FT_Face face6;
    int px;
    int bitmap;
    int ansi;
    int embolden;
    short adv[256];
    struct glyph6 { unsigned char *bits; short w, rows, pitch, left, top; } *g6[256];
    struct mm_font *next;
};
static FT_Library ft;
static mm_font *fonts;
static int g_mode = MM_TEXT_CLEARTYPE;
static uint16_t g_lin16[256];
static uint8_t g_unlin[4096];
void mm_text_set_mode(int mode) { g_mode = mode; }
int mm_text_get_mode(void) { return g_mode; }
static void build_gamma(void)
{
    const double gam = 1.2;
    for (int i = 0; i < 256; i++) {
        g_lin16[i] = (uint16_t)(pow(i / 255.0, gam) * 4095.0 + 0.5);
    }
    for (int i = 0; i < 4096; i++)
        g_unlin[i] = (uint8_t)(pow(i / 4095.0, 1.0 / gam) * 255.0 + 0.5);
}
int mm_text_init(void)
{
    if (FT_Init_FreeType(&ft)) return -1;
    if (!FcInit()) return -1;
    build_gamma();
    return 0;
}
void mm_text_shutdown(void)
{
    while (fonts) {
        mm_font *n = fonts->next;
        FT_Done_Face(fonts->face);
        if (fonts->face6) FT_Done_Face(fonts->face6);
        for (int i = 0; i < 256; i++) if (fonts->g6[i]) { free(fonts->g6[i]->bits); free(fonts->g6[i]); }
        free(fonts);
        fonts = n;
    }
    if (ft) FT_Done_FreeType(ft);
    ft = NULL;
}
static char *find_font_file(const char *family, int bold, int italic, int *synth_b, int *synth_i, char *got, size_t gn,
                            int *index)
{
    FcPattern *p = FcPatternCreate();
    char list[160];
    snprintf(list, sizeof list, "%s", family);
    for (char *save = NULL, *t = strtok_r(list, "|", &save); t; t = strtok_r(NULL, "|", &save)) {
        while (isspace((unsigned char)*t)) t++;
        char *e = t + strlen(t); while (e > t && isspace((unsigned char)e[-1])) *--e = 0;
        if (!*t) continue;
        const char *n = !strcasecmp(t, "sans-serif") ? "sans-serif" : !strcasecmp(t, "serif") ? "serif"
                      : !strcasecmp(t, "monospace") ? "monospace" : t;
        FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)n);
    }
    FcPatternAddInteger(p, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    if (italic) FcPatternAddInteger(p, FC_SLANT, FC_SLANT_ITALIC);
    FcPatternAddBool(p, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    FcResult res;
    FcPattern *m = FcFontMatch(NULL, p, &res);
    char *out = NULL;
    FcChar8 *file, *fam;
    *synth_b = *synth_i = 0;
    if (got && gn) got[0] = 0;
    if (m && FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch) {
        out = strdup((const char *)file);
        FcPatternGetInteger(m, FC_INDEX, 0, index);
        int w = FC_WEIGHT_REGULAR, sl = FC_SLANT_ROMAN;
        FcPatternGetInteger(m, FC_WEIGHT, 0, &w);
        FcPatternGetInteger(m, FC_SLANT, 0, &sl);
        *synth_b = bold && w < FC_WEIGHT_DEMIBOLD;
        *synth_i = italic && sl == FC_SLANT_ROMAN;
        if (got && FcPatternGetString(m, FC_FAMILY, 0, &fam) == FcResultMatch) snprintf(got, gn, "%s", (const char *)fam);
    }
    if (m) FcPatternDestroy(m);
    FcPatternDestroy(p);
    return out;
}
static char *wine_sans_serif(int px, int *index)
{
    const char *xd = getenv("XDG_DATA_DIRS");
    char dirs[2048], path[2100];
    snprintf(dirs, sizeof dirs, "%s", xd && *xd ? xd : "/usr/local/share:/usr/share");
    for (char *save = NULL, *d = strtok_r(dirs, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
        snprintf(path, sizeof path, "%s/wine/fonts/sserife.fon", d);
        FT_Face face;
        if (FT_New_Face(ft, path, 0, &face)) continue;
        long n = face->num_faces;
        int best = -1, bd = 1 << 30;
        for (long i = 0; i < n; i++) {
            if (i && FT_New_Face(ft, path, i, &face)) continue;
            if (face->num_fixed_sizes > 0) {
                int dv = abs((int)(face->available_sizes[0].y_ppem >> 6) - px);
                if (dv < bd) { bd = dv; best = (int)i; }
            }
            FT_Done_Face(face);
        }
        if (best >= 0) { *index = best; return strdup(path); }
    }
    return NULL;
}
static unsigned to_cp1252(unsigned cp)
{
    static const unsigned short hi[32] = {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
        0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178 };
    if (cp < 0x80 || (cp >= 0xA0 && cp <= 0xFF)) return cp;
    for (unsigned i = 0; i < 32; i++) if (hi[i] && hi[i] == cp) return 0x80 + i;
    return '?';
}
static unsigned glyph_code(const mm_font *f, unsigned cp) { return f->ansi ? to_cp1252(cp) : cp; }
mm_font *mm_font_get(const char *spec)
{
    if (!spec || !*spec) spec = "Arial,9,FW_NORMAL";
    for (mm_font *f = fonts; f; f = f->next)
        if (!strcasecmp(f->spec, spec)) return f;
    char family[160] = "Arial", weight[32] = "FW_NORMAL";
    int pt = 9;
    char tmp[200];
    snprintf(tmp, sizeof tmp, "%s", spec);
    char *a = strtok(tmp, ","), *b = strtok(NULL, ","), *c = strtok(NULL, ","), *d = strtok(NULL, ",");
    if (a) snprintf(family, sizeof family, "%s", a);
    if (b) pt = atoi(b);
    int px_size = b && strstr(b, "px") ? atoi(b) : 0;
    int italic = d && strstr(d, "ITALIC") != NULL;
    if (c) { while (isspace((unsigned char)*c)) c++; snprintf(weight, sizeof weight, "%s", c); }
    int bold = !strncasecmp(weight, "FW_BOLD", 7) || !strncasecmp(weight, "FW_SEMIBOLD", 11)
               || !strncasecmp(weight, "FW_HEAVY", 8) || !strncasecmp(weight, "FW_BLACK", 8);
    int synth_b = 0, synth_i = 0;
    char got[64];
    int index = 0;
    char *file = !strcasecmp(family, "MS Sans Serif") ? wine_sans_serif(px_size > 0 ? px_size : (pt * 96 + 36) / 72, &index) : NULL;
    if (file) snprintf(got, sizeof got, "MS Sans Serif");
    else file = find_font_file(family, bold, italic, &synth_b, &synth_i, got, sizeof got, &index);
    if (!file) return NULL;
    mm_font *f = calloc(1, sizeof *f);
    if (FT_New_Face(ft, file, index, &f->face)) { free(file); free(f); return NULL; }
    if (FT_New_Face(ft, file, index, &f->face6)) f->face6 = NULL;
    if (!f->face->charmap && f->face->num_charmaps > 0) {
        FT_Set_Charmap(f->face, f->face->charmaps[0]);
        if (f->face6) FT_Set_Charmap(f->face6, f->face6->charmaps[0]);
        f->ansi = 1;
    }
    free(file);
    snprintf(f->spec, sizeof f->spec, "%s", spec);
    f->px = px_size > 0 ? px_size : (pt * 96 + 36) / 72;
    FT_Set_Pixel_Sizes(f->face, 0, f->px);
    if (f->face6) FT_Set_Pixel_Sizes(f->face6, (FT_UInt)(f->px * 6), (FT_UInt)f->px);
    if (!strcasecmp(family, "MS Sans Serif") && FT_HAS_FIXED_SIZES(f->face)) {
        f->bitmap = 1;
        if (f->face6) { FT_Done_Face(f->face6); f->face6 = NULL; }
        int want = (pt * 96 + 36) / 72 * 13 / 11, best = 0;
        for (int i = 1; i < f->face->num_fixed_sizes; i++)
            if (abs(f->face->available_sizes[i].height - want) < abs(f->face->available_sizes[best].height - want)) best = i;
        FT_Select_Size(f->face, best);
        f->embolden = bold && !(f->face->style_flags & FT_STYLE_FLAG_BOLD);
    } else {
        f->embolden = synth_b;
        if (synth_i) {
            FT_Matrix sh = { 0x10000, 0x3333, 0, 0x10000 }, sh6 = { 0x10000, 6 * 0x3333, 0, 0x10000 };
            FT_Set_Transform(f->face, &sh, NULL);
            if (f->face6) FT_Set_Transform(f->face6, &sh6, NULL);
        }
    }
    f->next = fonts; fonts = f;
    return f;
}
static unsigned next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = *p++;
    if (c >= 0xc0 && (*p & 0xc0) == 0x80) {
        if (c < 0xe0) { c = (c & 0x1f) << 6 | (*p++ & 0x3f); }
        else if (c < 0xf0 && (p[1] & 0xc0) == 0x80) { c = (c & 0x0f) << 12 | (p[0] & 0x3f) << 6 | (p[1] & 0x3f); p += 2; }
    }
    *s = (const char *)p;
    return c;
}
static int advance(mm_font *f, unsigned cp)
{
    if (cp < 256 && f->adv[cp]) return f->adv[cp] < 0 ? -1 : f->adv[cp] - 1;
    int a = FT_Load_Char(f->face, glyph_code(f, cp), FT_LOAD_DEFAULT | FT_LOAD_TARGET_MONO) ? -1
          : (int)(f->face->glyph->advance.x >> 6) + (f->embolden ? 1 : 0);
    if (cp < 256) f->adv[cp] = (short)(a < 0 ? -1 : a + 1);
    return a;
}
static const struct glyph6 *glyph6(mm_font *f, unsigned cp, struct glyph6 *tmp)
{
    if (cp < 256 && f->g6[cp]) return f->g6[cp]->bits || f->g6[cp]->w == 0 ? f->g6[cp] : NULL;
    if (FT_Load_Char(f->face6, glyph_code(f, cp), FT_LOAD_RENDER | FT_LOAD_TARGET_MONO)) return NULL;
    FT_GlyphSlot g = f->face6->glyph;
    FT_Bitmap *bm = &g->bitmap;
    struct glyph6 v = { NULL, (short)bm->width, (short)bm->rows, 0, (short)g->bitmap_left, (short)g->bitmap_top };
    v.pitch = (short)((bm->width + 7) / 8);
    size_t n = (size_t)v.pitch * bm->rows;
    unsigned char *bits = calloc(n ? n : 1, 1);
    if (!bits) return NULL;
    for (unsigned yy = 0; yy < bm->rows; yy++) {
        const unsigned char *row = bm->buffer + yy * bm->pitch;
        for (unsigned xx = 0; xx < bm->width; xx++) {
            int on = bm->pixel_mode == FT_PIXEL_MODE_MONO ? (row[xx >> 3] >> (7 - (xx & 7))) & 1 : row[xx] > 127;
            if (on) bits[yy * v.pitch + (xx >> 3)] |= (unsigned char)(0x80 >> (xx & 7));
        }
    }
    v.bits = bits;
    if (cp < 256) {
        struct glyph6 *c = malloc(sizeof *c);
        if (c) { *c = v; f->g6[cp] = c; return c; }
    }
    *tmp = v;
    return tmp;
}
void mm_text_metrics(mm_font *f, int *asc, int *desc)
{
    if (!f) { *asc = *desc = 0; return; }
    TT_OS2 *os2 = (TT_OS2 *)FT_Get_Sfnt_Table(f->face, FT_SFNT_OS2);
    int em = f->face->units_per_EM;
    if (os2 && em && os2->usWinAscent) {
        *asc = (int)((os2->usWinAscent * f->px + em / 2) / em);
        *desc = (int)((os2->usWinDescent * f->px + em / 2) / em);
    } else {
        FT_Size_Metrics *m = &f->face->size->metrics;
        *asc = (int)((m->ascender + 32) >> 6); *desc = (int)((-m->descender + 32) >> 6);
    }
}
void mm_text_draw_base(mm_canvas *cv, mm_font *f, const char *s, int x, int base, uint32_t color)
{
    if (!f) return;
    FT_Size_Metrics *m = &f->face->size->metrics;
    int A = (int)(m->ascender >> 6), D = (int)(-m->descender >> 6);
    mm_text_draw_ex(cv, f, s, (mm_rect){ x, base - A - 4, mm_text_width(f, s) + 4, A + D + 8 }, MM_ALIGN_LEFT, color, 0);
}
int mm_text_width(mm_font *f, const char *s)
{
    if (!f || !s) return 0;
    int w = 0;
    while (*s) {
        int a = advance(f, next_cp(&s));
        if (a > 0) w += a;
    }
    return w;
}
static inline int in_clip(mm_canvas *cv, mm_rect clip, int x, int y)
{
    return x >= clip.x && y >= clip.y && x < clip.x + clip.w && y < clip.y + clip.h &&
           x >= 0 && y >= 0 && x < cv->w && y < cv->h;
}
static void put_lcd(mm_canvas *cv, mm_rect clip, int x, int y, const int cov[3], uint32_t color)
{
    if (!in_clip(cv, clip, x, y) || (!cov[0] && !cov[1] && !cov[2])) return;
    uint32_t *d = &cv->px[y * cv->stride + x];
    uint32_t bg = *d, out = bg & 0xff000000u;
    for (int ch = 0; ch < 3; ch++) {
        int sh = 16 - 8 * ch;
        int b = (bg >> sh) & 0xff, fg = (color >> sh) & 0xff;
        int lb = g_lin16[b], lf = g_lin16[fg];
        int l = (lb * (6 - cov[ch]) + lf * cov[ch]) / 6;
        out |= (uint32_t)g_unlin[l] << sh;
    }
    *d = out;
}
static void put_gray(mm_canvas *cv, mm_rect clip, int x, int y, int a, uint32_t color)
{
    if (!in_clip(cv, clip, x, y) || !a) return;
    uint32_t *d = &cv->px[y * cv->stride + x];
    uint32_t bg = *d, out = bg & 0xff000000u;
    for (int ch = 0; ch < 3; ch++) {
        int sh = 16 - 8 * ch;
        int lb = g_lin16[(bg >> sh) & 0xff], lf = g_lin16[(color >> sh) & 0xff];
        out |= (uint32_t)g_unlin[(lb * (255 - a) + lf * a) / 255] << sh;
    }
    *d = out;
}
static void draw_cleartype(mm_canvas *cv, mm_font *f, const char *s, int x, int base,
                           mm_rect clip, uint32_t color)
{
    int tw = mm_text_width(f, s);
    FT_Size_Metrics *m = &f->face->size->metrics;
    int top = base - (int)((m->ascender + 63) >> 6) - 2;
    int rows = (int)((m->ascender - m->descender + 63) >> 6) + 6;
    int pad = 4;
    int wpx = tw + 2 * pad, ws = wpx * 6;
    uint8_t *smp = calloc((size_t)ws * rows, 1);
    if (!smp) return;
    int pen = 0;
    while (*s) {
        unsigned cp = next_cp(&s);
        int adv = advance(f, cp);
        if (adv < 0) continue;
        struct glyph6 tmp;
        const struct glyph6 *g = glyph6(f, cp, &tmp);
        if (g) {
            int sx0 = (pad + pen) * 6 + g->left;
            int sy0 = base - g->top - top;
            for (int yy = 0; yy < g->rows; yy++) {
                int sy = sy0 + yy;
                if (sy < 0 || sy >= rows) continue;
                const unsigned char *row = g->bits + yy * g->pitch;
                for (int xx = 0; xx < g->w; xx++) {
                    int sx = sx0 + xx;
                    if (sx < 0 || sx >= ws) continue;
                    if ((row[xx >> 3] >> (7 - (xx & 7))) & 1) {
                        smp[sy * ws + sx] = 1;
                        if (f->embolden && sx + 6 < ws) smp[sy * ws + sx + 6] = 1;
                    }
                }
            }
            if (g == &tmp) free(tmp.bits);
        }
        pen += adv;
    }
    for (int r = 0; r < rows; r++) {
        const uint8_t *sr = smp + r * ws;
        for (int p = 0; p < wpx; p++) {
            int cov[3];
            for (int ch = 0; ch < 3; ch++) {
                int j = 3 * p + ch, n = 0;
                for (int k = 2 * j - 2; k < 2 * j + 4; k++) if (k >= 0 && k < ws) n += sr[k];
                cov[ch] = n;
            }
            put_lcd(cv, clip, x - pad + p, top + r, cov, color);
        }
    }
    free(smp);
}
static void draw_run(mm_canvas *cv, mm_font *f, const char *s, int x, int base, mm_rect r,
                     uint32_t color, int underline_first);
void mm_text_draw_ex(mm_canvas *cv, mm_font *f, const char *s, mm_rect r, int align,
                     uint32_t color, int underline_first)
{
    if (!f || !s || !*s) return;
    int tw = mm_text_width(f, s);
    int x = r.x;
    if (align == MM_ALIGN_CENTER) x = r.x + (r.w - tw) / 2;
    else if (align == MM_ALIGN_RIGHT) x = r.x + r.w - tw;
    FT_Size_Metrics *m = &f->face->size->metrics;
    int asc = (int)(m->ascender >> 6), desc = (int)(-m->descender >> 6);
    int base = r.y + (r.h - (asc + desc) + 1) / 2 + asc;
    draw_run(cv, f, s, x, base, r, color, underline_first);
}
void mm_text_draw_clip(mm_canvas *cv, mm_font *f, const char *s, int x, int base, mm_rect clip, uint32_t color)
{
    if (!f || !s || !*s) return;
    draw_run(cv, f, s, x, base, clip, color, 0);
}
static void draw_run(mm_canvas *cv, mm_font *f, const char *s, int x, int base, mm_rect r,
                     uint32_t color, int underline_first)
{
    if (g_mode == MM_TEXT_CLEARTYPE && f->face6)
        draw_cleartype(cv, f, s, x, base, r, color);
    const char *p = s;
    int pen = x;
    while (*p) {
        unsigned cp = next_cp(&p);
        int adv = advance(f, cp);
        if (adv < 0) continue;
        if (g_mode != MM_TEXT_CLEARTYPE || !f->face6) {
            int gray = g_mode == MM_TEXT_GRAY && !f->bitmap;
            if (!FT_Load_Char(f->face, glyph_code(f, cp), FT_LOAD_RENDER |
                              (gray ? FT_LOAD_TARGET_NORMAL : FT_LOAD_TARGET_MONO))) {
                FT_GlyphSlot g = f->face->glyph;
                FT_Bitmap *bm = &g->bitmap;
                for (unsigned yy = 0; yy < bm->rows; yy++) {
                    const unsigned char *row = bm->buffer + yy * bm->pitch;
                    for (unsigned xx = 0; xx < bm->width; xx++) {
                        int a = bm->pixel_mode == FT_PIXEL_MODE_MONO
                                ? (((row[xx >> 3] >> (7 - (xx & 7))) & 1) ? 255 : 0) : row[xx];
                        if (!gray) a = a > 127 ? 255 : 0;
                        put_gray(cv, r, pen + g->bitmap_left + (int)xx,
                                 base - g->bitmap_top + (int)yy, a, color);
                        if (f->embolden && a) put_gray(cv, r, pen + g->bitmap_left + (int)xx + 1,
                                                       base - g->bitmap_top + (int)yy, a, color);
                    }
                }
            }
        }
        if (underline_first) {
            mm_rect u = { pen, base + 1, adv - 1, 1 };
            if (u.x < r.x) { u.w -= r.x - u.x; u.x = r.x; }
            if (u.y >= r.y && u.y < r.y + r.h) mm_fill(cv, u, color);
            underline_first = 0;
        }
        pen += adv;
    }
}
void mm_text_draw_scrolled(mm_canvas *cv, mm_font *f, const char *s, mm_rect r, int xoff, uint32_t color)
{
    if (!f || !s || !*s) return;
    FT_Size_Metrics *m = &f->face->size->metrics;
    int asc = (int)(m->ascender >> 6), desc = (int)(-m->descender >> 6);
    int base = r.y + (r.h - (asc + desc) + 1) / 2 + asc;
    draw_run(cv, f, s, r.x - xoff, base, r, color, 0);
}
void mm_text_draw(mm_canvas *cv, mm_font *f, const char *s, mm_rect r, int align, uint32_t color)
{
    mm_text_draw_ex(cv, f, s, r, align, color, 0);
}
