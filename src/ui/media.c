#include "media.h"
#include <stdio.h>
#include <string.h>
static void update_mode(mm_media *m)
{
    m->mode = m->vis_wanted && m->vis ? MM_MEDIA_VIS : m->have_art ? MM_MEDIA_ART : MM_MEDIA_IDLE;
}
void mm_media_init(mm_media *m) { memset(m, 0, sizeof *m); }
static void drop_scaled(mm_media *m)
{
    if (m->sw) mm_canvas_free(&m->scaled);
    m->sw = m->sh = 0;
}
void mm_media_theme_changed(mm_media *m)
{
    if (m->iw) mm_canvas_free(&m->idle_s);
    m->iw = m->ih = 0; m->idle_src = NULL;
}
void mm_media_set_art(mm_media *m, mm_canvas *img, const char *album)
{
    drop_scaled(m);
    if (m->have_art) mm_canvas_free(&m->art);
    m->have_art = img != NULL;
    if (img) m->art = *img;
    snprintf(m->album, sizeof m->album, "%s", album ? album : "");
    update_mode(m);
}
void mm_media_set_vis(mm_media *m, mm_media_vis *v)
{
    if (m->vis && m->vis != v && m->vis->free) m->vis->free(m->vis);
    m->vis = v;
    update_mode(m);
}
static void draw_art(mm_media *m, mm_canvas *c, mm_rect r)
{
    int aw = m->art.w, ah = m->art.h;
    if (aw <= 0 || ah <= 0 || r.w <= 0 || r.h <= 0) return;
    int w = r.w, h = (int)((long long)ah * r.w / aw);
    if (h > r.h) { h = r.h; w = (int)((long long)aw * r.h / ah); }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (m->sw != w || m->sh != h) {
        drop_scaled(m);
        if (mm_canvas_scale(&m->art, w, h, &m->scaled)) return;
        m->sw = w; m->sh = h;
    }
    if (w < r.w || h < r.h) mm_fill(c, r, 0xff000000u);
    mm_blit(c, r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, &m->scaled, 0, 0, w, h);
}
void mm_media_video_off(mm_media *m)
{
    if (m->video.px) mm_canvas_free(&m->video);
    memset(&m->video, 0, sizeof m->video);
    m->have_video = 0;
}
static void draw_video(mm_media *m, mm_canvas *c, mm_rect r)
{
    int w = m->video.w < r.w ? m->video.w : r.w, h = m->video.h < r.h ? m->video.h : r.h;
    if (w < r.w || h < r.h) mm_fill(c, r, 0xff000000u);
    mm_blit(c, r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, &m->video, (m->video.w - w) / 2, (m->video.h - h) / 2, w, h);
}
void mm_media_render(mm_media *m, mm_canvas *c, mm_rect r, const mm_canvas *idle)
{
    if (m->have_video) { draw_video(m, c, r); return; }
    switch (m->mode) {
    case MM_MEDIA_VIS:
        if (m->vis && m->vis->render) { m->vis->render(m->vis, c, r); return; }
        __attribute__((fallthrough));
    case MM_MEDIA_ART:
        if (m->have_art) { draw_art(m, c, r); return; }
        __attribute__((fallthrough));
    case MM_MEDIA_IDLE:
        if (!idle) return;
        if (idle->w == r.w && idle->h == r.h) mm_blit(c, r.x, r.y, idle, 0, 0, r.w, r.h);
        else {
            if (m->idle_src != idle || m->iw != r.w || m->ih != r.h) {
                mm_media_theme_changed(m);
                if (mm_canvas_scale(idle, r.w, r.h, &m->idle_s)) return;
                m->idle_src = idle; m->iw = r.w; m->ih = r.h;
            }
            mm_blit(c, r.x, r.y, &m->idle_s, 0, 0, r.w, r.h);
        }
        return;
    }
}
