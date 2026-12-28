#ifndef MMJB_BUILTIN_H
#define MMJB_BUILTIN_H
#include <stddef.h>
typedef struct { const char *name; const unsigned char *start, *end; } mm_builtin_file;
typedef struct { const char *name; const mm_builtin_file *files; int nfiles; } mm_builtin_skin;
extern const mm_builtin_skin mm_builtin_table[];
extern const int mm_builtin_n;
const mm_builtin_skin *mm_builtin_find(const char *name);
const mm_builtin_file *mm_builtin_file_find(const mm_builtin_skin *s, const char *file);
#endif
