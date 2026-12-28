#ifndef MMJB_SNI_H
#define MMJB_SNI_H
#include <stdint.h>
typedef struct mm_sni mm_sni;
typedef struct {
    int id;
    const char *label;
    int separator, enabled, isdefault;
} mm_sni_item;
typedef struct {
    void *user;
    int (*menu)(void *user, mm_sni_item *items, int max);
    void (*command)(void *user, int id);
    void (*activate)(void *user);
    void (*secondary)(void *user);
} mm_sni_cb;
mm_sni *mm_sni_new(const char *id, const char *title, const uint8_t *icon, int icon_len, mm_sni_cb cb);
void mm_sni_free(mm_sni *s);
int mm_sni_fd(mm_sni *s);
int mm_sni_events(mm_sni *s);
int mm_sni_process(mm_sni *s);
void mm_sni_menu_changed(mm_sni *s);
void mm_sni_set_icon(mm_sni *s, const uint8_t *icon, int icon_len);
int mm_sni_registered(mm_sni *s);
const char *mm_sni_error(void);
int mm_sni_open_file(mm_sni *s, const char *title, const char *const *filters, int nfilters,
                     void (*done)(void *user, const char *path), void *user);
#endif
