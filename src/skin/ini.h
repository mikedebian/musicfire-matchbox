#ifndef MMJB_INI_H
#define MMJB_INI_H
#include <stddef.h>
typedef struct mm_ini mm_ini;
mm_ini *mm_ini_load(const char *path);
mm_ini *mm_ini_parse(const char *text, size_t n);
void mm_ini_free(mm_ini *ini);
const char *mm_ini_get(const mm_ini *ini, const char *section, const char *key);
int mm_ini_int(const mm_ini *ini, const char *section, const char *key, int def);
int mm_ini_ints(const mm_ini *ini, const char *section, const char *key, int *v, int n);
int mm_ini_has_section(const mm_ini *ini, const char *section);
#endif
