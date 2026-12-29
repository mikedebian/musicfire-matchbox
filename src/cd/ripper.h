#ifndef MMJB_RIPPER_H
#define MMJB_RIPPER_H
#include "cdtoc.h"
#include "encoder.h"
typedef struct {
    char dir[1024];
    int sub_artist, sub_album;
    char order[8];
    int use[4];
    char sep[16];
} mm_naming;
typedef struct {
    char dev[256];
    int speed;
    int paranoia;
    int analog;
    char analog_input[32];
    int clip, clip_start_s, clip_len_s;
    int fade_in_s, fade_out_s;
    int offset_s;
    int normalize_pct;
    int retries;
    char wm_title[256], wm_author[256], wm_desc[512], wm_rating[64], wm_copyright[256];
    mm_enc_opts enc;
    mm_naming naming;
    int source;
    char capture[128];
    int asd, asd_gap_ms, asd_level;
} mm_rip_cfg;
enum { MM_SRC_CD, MM_SRC_LINE, MM_SRC_MIC, MM_SRC_MIXER };
enum {
    MM_RIP_EV_TRACK_START,
    MM_RIP_EV_PROGRESS,
    MM_RIP_EV_TRACK_DONE,
    MM_RIP_EV_TRACK_FAIL,
    MM_RIP_EV_FINISHED,
    MM_RIP_EV_CANCELLED,
    MM_RIP_EV_TRACK_NEW,
    MM_RIP_EV_ANALOG_RETRY
};
typedef struct {
    int kind, track, pct, speed_x10;
    int peak_l, peak_r;
    long long frames;
    mm_enc_opts enc;
    char path[1024];
    char msg[256];
} mm_rip_event;
typedef struct mm_ripper mm_ripper;
mm_ripper *mm_rip_start(const mm_rip_cfg *c, const mm_cd_disc *d, const int *sel, char *err, size_t errn);
mm_ripper *mm_rip_start_capture(const mm_rip_cfg *c, const mm_cd_disc *d, char *err, size_t errn);
void mm_rip_capture_name(int source, int num, char *out, size_t n);
int mm_rip_fd(const mm_ripper *r);
int mm_rip_poll(mm_ripper *r, mm_rip_event *ev);
void mm_rip_stop(mm_ripper *r);
void mm_rip_cancel(mm_ripper *r);
void mm_rip_free(mm_ripper *r);
void mm_rip_set_encoder(mm_ripper *r, const mm_enc_opts *enc);
void mm_rip_path(const mm_naming *n, const mm_cd_disc *d, int i, const char *ext, char *out, size_t outn);
void mm_naming_defaults(mm_naming *n);
int mm_mkdirs_for(const char *path);
#endif
