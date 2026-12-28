#ifndef MMJB_MENUDATA_H
#define MMJB_MENUDATA_H
#include <stddef.h>
enum { MM_MD_SEPARATOR = 1, MM_MD_GRAYED = 2, MM_MD_CHECKED = 4 };
typedef struct mm_menu_def {
    const char *text;
    int id;
    int flags;
    const struct mm_menu_def *sub;
    size_t nsub;
} mm_menu_def;
typedef struct { int id; const mm_menu_def *items; size_t n; } mm_menu_res;
extern const mm_menu_res mm_menu_resources[];
#endif
