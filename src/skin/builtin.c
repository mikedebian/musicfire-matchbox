#include "builtin.h"
#include <strings.h>
const mm_builtin_skin *mm_builtin_find(const char *name)
{
    if (!name) return NULL;
    for (int i = 0; i < mm_builtin_n; i++)
        if (!strcasecmp(mm_builtin_table[i].name, name)) return &mm_builtin_table[i];
    return NULL;
}
const mm_builtin_file *mm_builtin_file_find(const mm_builtin_skin *s, const char *file)
{
    if (!s || !file) return NULL;
    for (int i = 0; i < s->nfiles; i++)
        if (!strcasecmp(s->files[i].name, file)) return &s->files[i];
    return NULL;
}
