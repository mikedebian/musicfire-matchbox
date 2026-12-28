#ifndef MMJB_CUPSAPI_H
#define MMJB_CUPSAPI_H
#include <stddef.h>
int mm_cups_load(void);
const char *mm_cups_server(void);
int mm_cups_server_is_local(void);
int mm_cups_reachable(int msec);
int mm_cups_printers(char ***names, int *def);
void mm_cups_free_list(char **names, int n);
void mm_cups_info(const char *name, char *status, char *type, char *where, char *comment, size_t n);
typedef struct { char media[128]; char name[160]; int w, h; } mm_cups_media;
int mm_cups_media_list(const char *printer, mm_cups_media **list, int *def);
int mm_cups_can_duplex(const char *printer);
int mm_cups_submit(const char *printer, const char *pdf, int copies, const char *title,
                    const char *media, const char *sides, char *err, size_t errn);
int mm_cups_submit_ex(const char *printer, const char *pdf, int copies, const char *title,
                       const char *media, const char *sides, int exact, char *err, size_t errn);
#endif
