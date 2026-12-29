#ifndef MMJB_SETTINGS_H
#define MMJB_SETTINGS_H
int mm_settings_get_int(const char *section, const char *key, int def);
void mm_settings_set_int(const char *section, const char *key, int v);
int mm_settings_load_rect(const char *name, int rect[4]);
void mm_settings_set_rect(const char *name, const int rect[4]);
const char *mm_settings_get_str(const char *section, const char *key);
void mm_settings_set_str(const char *section, const char *key, const char *v);
void mm_settings_remove(const char *section, const char *key);
int mm_settings_save(void);
void mm_settings_use_file(const char *name);
#endif
