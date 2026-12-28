#include "json.h"
#include <stdlib.h>
#include <string.h>
typedef struct { const char *p, *e; int depth; } rd;
static void ws(rd *r) { while (r->p < r->e && (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r')) r->p++; }
static int put_utf8(char *o, unsigned c)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xc0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xe0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
    o[0] = (char)(0xf0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
    return 4;
}
static int hex4(const char *p, unsigned *v)
{
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        *v <<= 4;
        if (c >= '0' && c <= '9') *v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') *v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') *v |= (unsigned)(c - 'A' + 10);
        else return -1;
    }
    return 0;
}
static char *str(rd *r)
{
    if (r->p >= r->e || *r->p != '"') return NULL;
    r->p++;
    const char *s = r->p;
    size_t n = 0;
    while (s < r->e && *s != '"') { if (*s == '\\') s++; s++; n++; }
    if (s >= r->e) return NULL;
    char *o = malloc(n * 4 + 1), *w = o;
    if (!o) return NULL;
    while (r->p < r->e && *r->p != '"') {
        char c = *r->p++;
        if (c != '\\') { *w++ = c; continue; }
        if (r->p >= r->e) break;
        c = *r->p++;
        switch (c) {
        case 'n': *w++ = '\n'; break;
        case 't': *w++ = '\t'; break;
        case 'r': *w++ = '\r'; break;
        case 'b': *w++ = '\b'; break;
        case 'f': *w++ = '\f'; break;
        case 'u': {
            unsigned u, l;
            if (r->e - r->p < 4 || hex4(r->p, &u)) { free(o); return NULL; }
            r->p += 4;
            if (u >= 0xd800 && u < 0xdc00 && r->e - r->p >= 6 && r->p[0] == '\\' && r->p[1] == 'u' && !hex4(r->p + 2, &l) && l >= 0xdc00 && l < 0xe000) {
                u = 0x10000 + ((u - 0xd800) << 10) + (l - 0xdc00);
                r->p += 6;
            }
            w += put_utf8(w, u);
            break;
        }
        default: *w++ = c;
        }
    }
    *w = 0;
    r->p++;
    return o;
}
static int value(rd *r, mm_json *j);
static void free_kids(mm_json *j);
static int add_kid(mm_json *j, mm_json *k)
{
    mm_json *n = realloc(j->kids, (size_t)(j->nkids + 1) * sizeof *n);
    if (!n) return -1;
    j->kids = n;
    j->kids[j->nkids++] = *k;
    return 0;
}
static int value(rd *r, mm_json *j)
{
    memset(j, 0, sizeof *j);
    ws(r);
    if (r->p >= r->e || ++r->depth > 200) return -1;
    char c = *r->p;
    int rc = 0;
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        j->type = c == '{' ? MM_JOBJ : MM_JARR;
        r->p++;
        ws(r);
        if (r->p < r->e && *r->p == close) { r->p++; r->depth--; return 0; }
        for (;;) {
            mm_json k;
            char *key = NULL;
            ws(r);
            if (j->type == MM_JOBJ) {
                key = str(r);
                ws(r);
                if (!key || r->p >= r->e || *r->p != ':') { free(key); return -1; }
                r->p++;
            }
            if (value(r, &k)) { free(key); free(k.str); free_kids(&k); return -1; }
            k.key = key;
            if (add_kid(j, &k)) return -1;
            ws(r);
            if (r->p < r->e && *r->p == ',') { r->p++; continue; }
            if (r->p < r->e && *r->p == close) { r->p++; break; }
            return -1;
        }
    } else if (c == '"') {
        j->type = MM_JSTR;
        if (!(j->str = str(r))) rc = -1;
    } else if (r->e - r->p >= 4 && !strncmp(r->p, "true", 4)) { j->type = MM_JTRUE; r->p += 4; }
    else if (r->e - r->p >= 5 && !strncmp(r->p, "false", 5)) { j->type = MM_JFALSE; r->p += 5; }
    else if (r->e - r->p >= 4 && !strncmp(r->p, "null", 4)) { j->type = MM_JNULL; r->p += 4; }
    else if (c == '-' || (c >= '0' && c <= '9')) {
        char buf[64];
        size_t n = 0;
        while (r->p < r->e && n < sizeof buf - 1 && strchr("+-0123456789.eE", *r->p)) buf[n++] = *r->p++;
        buf[n] = 0;
        j->type = MM_JNUM;
        j->num = strtod(buf, NULL);
    } else rc = -1;
    r->depth--;
    return rc;
}
static void free_kids(mm_json *j)
{
    for (int i = 0; i < j->nkids; i++) {
        free(j->kids[i].key);
        free(j->kids[i].str);
        free_kids(&j->kids[i]);
    }
    free(j->kids);
}
mm_json *mm_json_parse(const char *text, size_t len)
{
    rd r = { text, text + len, 0 };
    mm_json *j = calloc(1, sizeof *j);
    if (!j) return NULL;
    if (value(&r, j)) { mm_json_free(j); return NULL; }
    ws(&r);
    if (r.p != r.e) { mm_json_free(j); return NULL; }
    return j;
}
void mm_json_free(mm_json *j)
{
    if (!j) return;
    free(j->str);
    free_kids(j);
    j->kids = NULL; j->nkids = 0; j->str = NULL;
    free(j);
}
const mm_json *mm_json_get(const mm_json *j, const char *key)
{
    if (!j || j->type != MM_JOBJ) return NULL;
    for (int i = 0; i < j->nkids; i++) if (j->kids[i].key && !strcmp(j->kids[i].key, key)) return &j->kids[i];
    return NULL;
}
const char *mm_json_str(const mm_json *j, const char *key)
{
    const mm_json *v = key ? mm_json_get(j, key) : j;
    return v && v->type == MM_JSTR ? v->str : NULL;
}
double mm_json_num(const mm_json *j, const char *key, double def)
{
    const mm_json *v = key ? mm_json_get(j, key) : j;
    return v && v->type == MM_JNUM ? v->num : def;
}
int mm_json_bool(const mm_json *j, const char *key)
{
    const mm_json *v = key ? mm_json_get(j, key) : j;
    return v && v->type == MM_JTRUE;
}
int mm_json_len(const mm_json *j) { return j && (j->type == MM_JARR || j->type == MM_JOBJ) ? j->nkids : 0; }
const mm_json *mm_json_at(const mm_json *j, int i) { return j && i >= 0 && i < mm_json_len(j) ? &j->kids[i] : NULL; }
