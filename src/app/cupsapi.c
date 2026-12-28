#define _GNU_SOURCE
#include "cupsapi.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
typedef struct { char *name, *value; } c_option;
typedef struct { char *name, *instance; int is_default, num_options; c_option *options; } c_dest;
typedef struct { char media[128]; int width, length, bottom, left, right, top; } c_size;
typedef void c_http, c_dinfo;
enum { C_ENC_IF_REQUESTED = 0 };
static struct {
    void *h;
    int (*GetDests2)(c_http *, c_dest **);
    void (*FreeDests)(int, c_dest *);
    const char *(*GetOption)(const char *, int, c_option *);
    int (*AddOption)(const char *, const char *, int, c_option **);
    void (*FreeOptions)(int, c_option *);
    int (*PrintFile2)(c_http *, const char *, const char *, const char *, int, c_option *);
    const char *(*LastErrorString)(void);
    const char *(*Server)(void);
    int (*IppPort)(void);
    c_http *(*Connect2)(const char *, int, void *, int, int, int, int, int *);
    void (*HttpClose)(c_http *);
    c_dinfo *(*CopyDestInfo)(c_http *, c_dest *);
    void (*FreeDestInfo)(c_dinfo *);
    int (*MediaCount)(c_http *, c_dest *, c_dinfo *, unsigned);
    int (*MediaByIndex)(c_http *, c_dest *, c_dinfo *, int, unsigned, c_size *);
    int (*MediaDefault)(c_http *, c_dest *, c_dinfo *, unsigned, c_size *);
    const char *(*LocalizeMedia)(c_http *, c_dest *, c_dinfo *, unsigned, c_size *);
    int (*CheckSupported)(c_http *, c_dest *, c_dinfo *, const char *, const char *);
} C;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static int g_state;
int mm_cups_load(void)
{
    pthread_mutex_lock(&g_mx);
    if (!g_state) {
        void *h = dlopen("libcups.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!h) h = dlopen("libcups.so", RTLD_NOW | RTLD_LOCAL);
        g_state = -1;
        if (h) {
            C.h = h;
#define S(f,n) *(void **)&C.f = dlsym(h, n)
            S(GetDests2, "cupsGetDests2"); S(FreeDests, "cupsFreeDests"); S(GetOption, "cupsGetOption");
            S(AddOption, "cupsAddOption"); S(FreeOptions, "cupsFreeOptions"); S(PrintFile2, "cupsPrintFile2");
            S(LastErrorString, "cupsLastErrorString"); S(Server, "cupsServer"); S(IppPort, "ippPort");
            S(Connect2, "httpConnect2"); S(HttpClose, "httpClose"); S(CopyDestInfo, "cupsCopyDestInfo");
            S(FreeDestInfo, "cupsFreeDestInfo"); S(MediaCount, "cupsGetDestMediaCount");
            S(MediaByIndex, "cupsGetDestMediaByIndex"); S(MediaDefault, "cupsGetDestMediaDefault");
            S(LocalizeMedia, "cupsLocalizeDestMedia"); S(CheckSupported, "cupsCheckDestSupported");
#undef S
            if (C.GetDests2 && C.FreeDests && C.GetOption && C.AddOption && C.FreeOptions && C.PrintFile2 &&
                C.LastErrorString && C.Server && C.IppPort && C.Connect2 && C.HttpClose) g_state = 1;
            else { dlclose(h); memset(&C, 0, sizeof C); }
        }
    }
    int r = g_state == 1 ? 0 : -1;
    pthread_mutex_unlock(&g_mx);
    return r;
}
const char *mm_cups_server(void) { return mm_cups_load() ? "" : C.Server(); }
int mm_cups_server_is_local(void)
{
    const char *s = mm_cups_server();
    return !*s || s[0] == '/' || !strncmp(s, "localhost", 9) || !strncmp(s, "127.", 4) || !strncmp(s, "::1", 3) || !strncmp(s, "[::1]", 5);
}
int mm_cups_reachable(int msec)
{
    if (mm_cups_load()) return -1;
    c_http *h = C.Connect2(C.Server(), C.IppPort(), NULL, AF_UNSPEC, C_ENC_IF_REQUESTED, 1, msec, NULL);
    if (!h) return -1;
    C.HttpClose(h);
    return 0;
}
static c_http *conn(void)
{
    return C.Connect2(C.Server(), C.IppPort(), NULL, AF_UNSPEC, C_ENC_IF_REQUESTED, 1, 10000, NULL);
}
int mm_cups_printers(char ***names, int *def)
{
    *names = NULL; *def = -1;
    if (mm_cups_load()) return -1;
    c_http *h = conn();
    if (!h) return -1;
    c_dest *d = NULL;
    int n = C.GetDests2(h, &d), k = 0;
    if (n > 0) {
        *names = calloc((size_t)n, sizeof **names);
        for (int i = 0; i < n; i++) {
            if (d[i].instance) continue;
            if (d[i].is_default) *def = k;
            (*names)[k++] = strdup(d[i].name);
        }
    }
    C.FreeDests(n, d);
    C.HttpClose(h);
    return k;
}
void mm_cups_free_list(char **names, int n)
{
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
}
static c_dest *find_dest(c_dest *d, int n, const char *name)
{
    for (int i = 0; i < n; i++) if (!d[i].instance && !strcmp(d[i].name, name)) return &d[i];
    return NULL;
}
void mm_cups_info(const char *name, char *status, char *type, char *where, char *comment, size_t n)
{
    status[0] = type[0] = where[0] = comment[0] = 0;
    if (mm_cups_load() || !name) return;
    c_http *h = conn();
    if (!h) { snprintf(status, n, "Not available"); return; }
    c_dest *d = NULL;
    int nd = C.GetDests2(h, &d);
    c_dest *x = find_dest(d, nd, name);
    if (x) {
        const char *st = C.GetOption("printer-state", x->num_options, x->options);
        const char *acc = C.GetOption("printer-is-accepting-jobs", x->num_options, x->options);
        int s = st ? atoi(st) : 0;
        snprintf(status, n, "%s", s == 5 ? "Paused" : s == 4 ? "Printing" : s == 3 ? "Ready" : "");
        if (acc && !strcmp(acc, "false")) snprintf(status, n, "Not accepting jobs");
        const char *v;
        if ((v = C.GetOption("printer-make-and-model", x->num_options, x->options))) snprintf(type, n, "%s", v);
        if ((v = C.GetOption("printer-location", x->num_options, x->options))) snprintf(where, n, "%s", v);
        if (!where[0] && (v = C.GetOption("device-uri", x->num_options, x->options))) snprintf(where, n, "%s", v);
        if ((v = C.GetOption("printer-info", x->num_options, x->options))) snprintf(comment, n, "%s", v);
    }
    C.FreeDests(nd, d);
    C.HttpClose(h);
}
int mm_cups_media_list(const char *printer, mm_cups_media **list, int *def)
{
    *list = NULL; *def = -1;
    if (mm_cups_load() || !C.CopyDestInfo || !C.MediaCount || !C.MediaByIndex) return 0;
    c_http *h = conn();
    if (!h) return 0;
    c_dest *d = NULL;
    int nd = C.GetDests2(h, &d), k = 0;
    c_dest *x = find_dest(d, nd, printer);
    c_dinfo *di = x ? C.CopyDestInfo(h, x) : NULL;
    if (di) {
        int n = C.MediaCount(h, x, di, 0);
        c_size dz;
        memset(&dz, 0, sizeof dz);
        int hasdef = C.MediaDefault && C.MediaDefault(h, x, di, 0, &dz);
        if (n > 0) *list = calloc((size_t)n, sizeof **list);
        for (int i = 0; i < n; i++) {
            c_size s;
            if (!C.MediaByIndex(h, x, di, i, 0, &s)) continue;
            int dup = 0;
            for (int j = 0; j < k; j++) if (!strcmp((*list)[j].media, s.media)) dup = 1;
            if (dup) continue;
            mm_cups_media *m = &(*list)[k];
            snprintf(m->media, sizeof m->media, "%s", s.media);
            const char *nm = C.LocalizeMedia ? C.LocalizeMedia(h, x, di, 0, &s) : NULL;
            snprintf(m->name, sizeof m->name, "%s", nm && *nm ? nm : s.media);
            m->w = s.width; m->h = s.length;
            if (hasdef && !strcmp(s.media, dz.media)) *def = k;
            k++;
        }
        if (C.FreeDestInfo) C.FreeDestInfo(di);
    }
    C.FreeDests(nd, d);
    C.HttpClose(h);
    return k;
}
int mm_cups_can_duplex(const char *printer)
{
    if (mm_cups_load() || !C.CopyDestInfo || !C.CheckSupported) return 0;
    c_http *h = conn();
    if (!h) return 0;
    c_dest *d = NULL;
    int nd = C.GetDests2(h, &d), r = 0;
    c_dest *x = find_dest(d, nd, printer);
    c_dinfo *di = x ? C.CopyDestInfo(h, x) : NULL;
    if (di) {
        r = C.CheckSupported(h, x, di, "sides", "two-sided-long-edge");
        if (C.FreeDestInfo) C.FreeDestInfo(di);
    }
    C.FreeDests(nd, d);
    C.HttpClose(h);
    return r;
}
int mm_cups_submit(const char *printer, const char *pdf, int copies, const char *title,
                   const char *media, const char *sides, char *err, size_t errn)
{
    return mm_cups_submit_ex(printer, pdf, copies, title, media, sides, 0, err, errn);
}
int mm_cups_submit_ex(const char *printer, const char *pdf, int copies, const char *title,
                      const char *media, const char *sides, int exact, char *err, size_t errn)
{
    err[0] = 0;
    if (mm_cups_load()) { snprintf(err, errn, "The CUPS library (libcups) is not installed."); return -1; }
    c_http *h = conn();
    if (!h) { snprintf(err, errn, "The print server (CUPS) does not answer."); return -1; }
    c_option *o = NULL;
    int no = 0;
    char nc[16];
    snprintf(nc, sizeof nc, "%d", copies < 1 ? 1 : copies);
    no = C.AddOption("copies", nc, no, &o);
    if (media && *media) no = C.AddOption("media", media, no, &o);
    if (sides && *sides) no = C.AddOption("sides", sides, no, &o);
    if (exact) no = C.AddOption("print-scaling", "none", no, &o);
    int job = C.PrintFile2(h, printer, pdf, title, no, o);
    if (job <= 0) snprintf(err, errn, "The print job could not be sent: %s", C.LastErrorString() ? C.LastErrorString() : "unknown error");
    C.FreeOptions(no, o);
    C.HttpClose(h);
    return job > 0 ? 0 : -1;
}
