#ifndef MMJB_PORTAL_H
#define MMJB_PORTAL_H
typedef void (*mm_portal_cb)(void *user, const char *path, const char *err);
int mm_portal_open_file(const char *title, const char *filter_name, const char *const *globs, mm_portal_cb cb, void *user);
int mm_portal_open_folder(const char *title, const char *folder, mm_portal_cb cb, void *user);
int mm_portal_save_file(const char *title, const char *current_name, const char *folder, mm_portal_cb cb, void *user);
int mm_portal_fd(void);
void mm_portal_dispatch(void);
#endif
