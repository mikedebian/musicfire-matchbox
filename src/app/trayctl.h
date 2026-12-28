#ifndef MMJB_TRAYCTL_H
#define MMJB_TRAYCTL_H
#include <stddef.h>
int mm_tray_enabled(void);
int mm_tray_configured(void);
void mm_tray_set_enabled(int on);
int mm_tray_running(void);
void mm_tray_start(void);
void mm_tray_stop(void);
void mm_trayctl_backend(const char *name);
void mm_tray_ensure(void);
void mm_tray_mark_closed(int closed);
int mm_tray_closed_this_session(void);
void mm_app_dir(char *out, size_t n);
int mm_tray_claim(void);
void mm_tray_release(void);
int mm_tray_icon_valid(const unsigned char *d, long len);
void mm_tray_set_skin_icon(const unsigned char *d, long len);
unsigned char *mm_tray_skin_icon(long *len);
#endif
