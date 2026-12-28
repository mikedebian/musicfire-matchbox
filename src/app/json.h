#ifndef MMJB_JSON_H
#define MMJB_JSON_H
#include <stddef.h>
typedef enum { MM_JNULL, MM_JFALSE, MM_JTRUE, MM_JNUM, MM_JSTR, MM_JARR, MM_JOBJ } mm_jtype;
typedef struct mm_json {
    mm_jtype type;
    double num;
    char *str;
    char *key;
    struct mm_json *kids;
    int nkids;
} mm_json;
mm_json *mm_json_parse(const char *text, size_t len);
void mm_json_free(mm_json *j);
const mm_json *mm_json_get(const mm_json *j, const char *key);
const char *mm_json_str(const mm_json *j, const char *key);
double mm_json_num(const mm_json *j, const char *key, double def);
int mm_json_bool(const mm_json *j, const char *key);
int mm_json_len(const mm_json *j);
const mm_json *mm_json_at(const mm_json *j, int i);
#endif
