#ifndef MMJB_MEDIA_H
#define MMJB_MEDIA_H
#include "../gfx/canvas.h"
typedef enum { MM_MEDIA_IDLE = 0, MM_MEDIA_ART, MM_MEDIA_VIS } mm_media_mode;
typedef struct mm_media_vis {
    const char *name;
    void (*render)(struct mm_media_vis *v, mm_canvas *c, mm_rect r);
    void (*free)(struct mm_media_vis *v);
    void *state;
} mm_media_vis;
typedef struct {
    mm_media_mode mode;
    mm_canvas art; int have_art;
    char album[512];
    mm_canvas scaled; int sw, sh;
    mm_canvas idle_s; const mm_canvas *idle_src; int iw, ih;
    mm_media_vis *vis;
    int vis_wanted;
    mm_canvas video; int have_video;
} mm_media;
void mm_media_init(mm_media *m);
void mm_media_set_art(mm_media *m, mm_canvas *img, const char *album);
void mm_media_set_vis(mm_media *m, mm_media_vis *v);
void mm_media_theme_changed(mm_media *m);
void mm_media_render(mm_media *m, mm_canvas *c, mm_rect r, const mm_canvas *idle);
void mm_media_video_off(mm_media *m);
#endif
