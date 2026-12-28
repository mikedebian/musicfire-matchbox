#ifndef MMJB_LV2HOST_H
#define MMJB_LV2HOST_H
#include <stdint.h>
#include <stddef.h>
#define MM_LV2_NONE "<none>"
enum { MM_LV2_SLIDER, MM_LV2_TOGGLE, MM_LV2_ENUM, MM_LV2_TRIGGER };
typedef struct { float value; char label[96]; } mm_lv2_point;
typedef struct mm_lv2_control_s {
    int index;
    int output;
    int kind;
    int integer, logarithmic;
    float min, max, def;
    char symbol[64], name[128], unit[24];
    char render[32];
    mm_lv2_point *points; int npoints;
} mm_lv2_control;
typedef struct {
    char uri[512], name[256], author[128];
    char bundle[512];
    int ins, outs;
    int ok;
    char why[160];
    mm_lv2_control *ctl; int nctl;
    int described;
} mm_lv2_entry;
void mm_lv2_search_path(char *out, size_t n);
int mm_lv2_scan(void);
int mm_lv2_scanned(void);
int mm_lv2_scan_start(void);
int mm_lv2_scan_busy(void);
int mm_lv2_scan_finish(void);
int mm_lv2_count(void);
const mm_lv2_entry *mm_lv2_entry_at(int i);
int mm_lv2_find(const char *uri);
const mm_lv2_entry *mm_lv2_describe(int i);
int mm_lv2_available(void);
int mm_lv2_gen(void);
void *mm_lv2_hold(void);
void mm_lv2_release(void *held);
typedef struct mm_lv2_inst mm_lv2_inst;
mm_lv2_inst *mm_lv2_new(const char *uri, int rate, int channels, char *err, size_t errn);
void mm_lv2_free(mm_lv2_inst *in);
int mm_lv2_rate(const mm_lv2_inst *in);
int mm_lv2_channels(const mm_lv2_inst *in);
const char *mm_lv2_uri(const mm_lv2_inst *in);
int mm_lv2_nports(const mm_lv2_inst *in);
void mm_lv2_set(mm_lv2_inst *in, int port, float v);
float mm_lv2_get(const mm_lv2_inst *in, int port);
void mm_lv2_run(mm_lv2_inst *in, int16_t *buf, long frames, int channels);
void mm_lv2_reset(mm_lv2_inst *in);
int mm_lv2_bad(const mm_lv2_inst *in);
void mm_lv2_format(const mm_lv2_control *c, float v, char *out, size_t n);
float mm_lv2_from_pos(const mm_lv2_control *c, int pos, int steps);
int mm_lv2_to_pos(const mm_lv2_control *c, float v, int steps);
float mm_lv2_clamp(const mm_lv2_control *c, float v);
#endif
