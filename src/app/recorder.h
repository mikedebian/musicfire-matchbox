#ifndef MMJB_RECORDER_H
#define MMJB_RECORDER_H
#include "../ui/recwnd.h"
#include "../cd/cdmon.h"
#include "../cd/ripper.h"
typedef struct {
    void *user;
    void (*track_done)(void *user, const char *path, const mm_cd_disc *d, int track);
    void (*session)(void *user, int active);
    void (*message)(void *user, const char *title, const char *text);
} mm_recorder_cb;
typedef struct mm_recorder mm_recorder;
mm_recorder *mm_recorder_new(mm_theme *t, mm_cdmon *mon, mm_recorder_cb cb);
void mm_recorder_free(mm_recorder *r);
mm_recwnd *mm_recorder_view(mm_recorder *r);
void mm_recorder_set_theme(mm_recorder *r, mm_theme *t);
int mm_recorder_sync(mm_recorder *r);
int mm_recorder_action(mm_recorder *r, int act, int arg);
int mm_recorder_command(mm_recorder *r, int cmd);
int mm_recorder_mb_seed(mm_recorder *r, const char *path);
int mm_recorder_fd(const mm_recorder *r);
int mm_recorder_events(mm_recorder *r);
int mm_recorder_active(const mm_recorder *r);
int mm_recorder_tick(mm_recorder *r);
int mm_recorder_settings_changed(mm_recorder *r);
void mm_rec_config(mm_rip_cfg *c, const char *dev);
void mm_rec_quality_text(const mm_rip_cfg *c, char *out, size_t n);
void mm_rec_enc_text(const mm_enc_opts *e, char *out, size_t n);
#define MM_REC_CFG_DIR "mfmb"
void mm_rec_done_sound(void);
int mm_rec_source(void);
int mm_rec_bandwidth_hz(int let_encoder, int khz);
#endif
