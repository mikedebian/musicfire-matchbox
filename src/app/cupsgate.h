#ifndef MMJB_CUPSGATE_H
#define MMJB_CUPSGATE_H
typedef struct {
    int systemd;
    char svc_load[24], svc_active[24], svc_file[24];
    char sock_load[24], sock_active[24], sock_file[24];
    int cupsd;
    int libcups;
    int local;
    char server[256];
    int reachable;
    int nprinters;
} mm_cupsstate;
enum {
    MM_CG_READY,
    MM_CG_NO_PRINTER,
    MM_CG_INACTIVE,
    MM_CG_FAILED,
    MM_CG_NOT_INSTALLED,
    MM_CG_NO_SYSTEMD,
    MM_CG_NO_ANSWER,
    MM_CG_REMOTE_DOWN
};
int mm_cupsgate_verdict(const mm_cupsstate *s);
const char *mm_cupsgate_unit(const mm_cupsstate *s);
enum { MM_CG_JOB_CHECK, MM_CG_JOB_START, MM_CG_JOB_WEB };
enum { MM_CG_AUTH_OK, MM_CG_AUTH_DENIED, MM_CG_AUTH_NO_AGENT };
typedef struct {
    unsigned token;
    int job;
    mm_cupsstate st;
    int ok;
    int auth;
    int web_disabled;
    char unit[24];
    char msg[512];
} mm_cg_result;
int mm_cupsgate_init(void);
void mm_cupsgate_stop(void);
unsigned mm_cupsgate_check(void);
unsigned mm_cupsgate_start(void);
unsigned mm_cupsgate_web(void);
int mm_cupsgate_take(mm_cg_result *r);
void mm_cupsgate_probe(mm_cupsstate *s);
#define MM_CUPS_WEB_URL "http://localhost:631/"
#endif
