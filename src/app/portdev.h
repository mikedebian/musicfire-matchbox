#ifndef MMJB_PORTDEV_H
#define MMJB_PORTDEV_H
#include <stddef.h>
#define MM_PD_MAXDEV 8
#define MM_PD_MAXNODE 64
#define MM_PD_MAXFILE 2048
typedef struct {
    char label[128];
    int parent;
    int unit;
    int songs;
    int subfolders;
    int handle;
} mm_pd_node;
typedef struct {
    char name[256];
    long long size;
    int is_dir;
    int handle;
} mm_pd_file;
typedef struct {
    char title[256], artist[256], album[256], genre[64];
    int track, year, secs, kbps;
} mm_pd_meta;
struct mm_pd_backend;
typedef struct {
    const struct mm_pd_backend *be;
    char name[128];
    char id[512];
    char src[256];
    void *h;
    int readonly;
    char why[256];
    char err[256];
} mm_pd_dev;
typedef void (*mm_pd_progress)(void *u, long long done, long long total);
typedef struct mm_pd_backend {
    const char *name;
    int (*scan)(mm_pd_dev *out, int max);
    int (*open)(mm_pd_dev *d);
    void (*close)(mm_pd_dev *d);
    const char *(*formats)(const mm_pd_dev *d);
    int (*bitrate_limited)(const mm_pd_dev *d, int *max_kbps);
    int (*does_format)(const mm_pd_dev *d);
    int (*tree)(mm_pd_dev *d, mm_pd_node *out, int max);
    int (*list)(mm_pd_dev *d, const mm_pd_node *n, mm_pd_file *out, int max);
    int (*space)(mm_pd_dev *d, const mm_pd_node *unit, long long *total, long long *free);
    int (*download)(mm_pd_dev *d, const mm_pd_node *n, const char *src, const mm_pd_meta *m,
                     const volatile int *cancel, mm_pd_progress cb, void *u);
    int (*remove)(mm_pd_dev *d, const mm_pd_node *n, const mm_pd_file *f);
    int (*mkdir)(mm_pd_dev *d, const mm_pd_node *n, const char *name);
    int (*format)(mm_pd_dev *d, const mm_pd_node *unit);
    int (*commit)(mm_pd_dev *d);
} mm_pd_backend;
int mm_pd_count(void);
const mm_pd_backend *mm_pd_get(int i);
int mm_pd_format_ok(const char *formats, const char *ext);
int mm_pd_rate_choices(int limited, int max_kbps, const char **labels, int *kbps, int max);
int mm_pd_needs_resample(const char *formats, const char *path, int song_kbps, int limit_kbps, int *kbps);
long long mm_pd_size_after(long long size, int song_kbps, int out_kbps, int resample);
enum { MM_PD_EV_STATUS, MM_PD_EV_PROGRESS, MM_PD_EV_FILE_DONE, MM_PD_EV_ERROR, MM_PD_EV_FINISHED };
enum { MM_PD_ST_RESAMPLE = 1, MM_PD_ST_WRITE, MM_PD_ST_DELETE, MM_PD_ST_FORMAT };
typedef struct {
    int kind, file, state, pct, rc;
    char name[256];
} mm_pd_event;
typedef struct mm_pd_job mm_pd_job;
mm_pd_job *mm_pd_job_download(mm_pd_dev *d, const mm_pd_node *n, char *const *paths, const mm_pd_meta *meta,
                              int count, int limit_kbps);
mm_pd_job *mm_pd_job_delete(mm_pd_dev *d, const mm_pd_node *n, const mm_pd_file *files, int count);
mm_pd_job *mm_pd_job_format(mm_pd_dev *d, const mm_pd_node *unit);
int mm_pd_job_fd(const mm_pd_job *j);
int mm_pd_job_poll(mm_pd_job *j, mm_pd_event *ev);
void mm_pd_job_cancel(mm_pd_job *j);
void mm_pd_job_free(mm_pd_job *j);
#endif
