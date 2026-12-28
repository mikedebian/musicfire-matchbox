#include "datpl.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
static int exists_nocase(const char *path)
{
    struct stat st;
    if (!stat(path, &st)) return 1;
    char dir[9200];
    snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/');
    const char *base = sl ? sl + 1 : path;
    if (sl) *sl = 0; else snprintf(dir, sizeof dir, ".");
    DIR *d = opendir(dir[0] ? dir : "/");
    if (!d) return 0;
    struct dirent *e;
    int found = 0;
    while (!found && (e = readdir(d))) found = !strcasecmp(e->d_name, base);
    closedir(d);
    return found;
}
int mm_dat_convert(const char *dat, const char *dir)
{
    if (!dat || !dir) return -1;
    FILE *f = fopen(dat, "rb");
    if (!f) return -1;
    unsigned char *b = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (n == cap) { cap = cap ? cap * 2 : 1 << 14; unsigned char *x = realloc(b, cap); if (!x) { free(b); fclose(f); return -1; } b = x; }
        size_t k = fread(b + n, 1, cap - n, f);
        if (!k) break;
        n += k;
    }
    fclose(f);
    FILE *out = NULL;
    int rc = 0;
    size_t pos = 0;
    while (pos < n) {
        const char *line = (const char *)b + pos;
        size_t l = 0;
        while (pos < n && b[pos] != '\n' && b[pos] != '\r') { pos++; l++; }
        if (pos < n && b[pos] == '\r') pos++;
        if (pos < n && b[pos] == '\n') pos++;
        if (!l) continue;
        if (line[0] == '[') {
            if (out) { fclose(out); out = NULL; }
            size_t nl = l >= 2 ? l - 2 : 0;
            char *name = malloc(nl + 1);
            if (!name) { rc = -1; break; }
            memcpy(name, line + 1, nl);
            name[nl] = 0;
            for (char *p = name; *p; p++) if (*p == '\\') *p = '/';
            size_t pl = strlen(dir) + nl + 32;
            char *base = malloc(pl), *path = malloc(pl + 16);
            if (!base || !path) { free(name); free(base); free(path); rc = -1; break; }
            snprintf(base, pl, "%s/%s", dir, name);
            snprintf(path, pl + 16, "%s.M3U", base);
            for (int i = 0; exists_nocase(path); i++) snprintf(path, pl + 16, "%s%d.%s", base, i, "M3U");
            out = fopen(path, "wb");
            free(name); free(base); free(path);
            if (!out) { rc = -1; break; }
        } else {
            const char *a = memchr(line, 0xff, l);
            if (!a) { rc = -1; break; }
            a++;
            const char *z = memchr(a, 0xff, (size_t)(line + l - a));
            if (!z) { rc = -1; break; }
            if (!out) { rc = -1; break; }
            if (fwrite(a, 1, (size_t)(z - a), out) != (size_t)(z - a) || fwrite("\r\r\n", 1, 3, out) != 3) { rc = -1; break; }
        }
    }
    if (out) fclose(out);
    free(b);
    return rc;
}
