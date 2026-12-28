#ifndef MMJB_MBPAGE_H
#define MMJB_MBPAGE_H
#include <stddef.h>
char *mm_mbp_search(const char *json, const char *artist, const char *title);
char *mm_mbp_artist(const char *json);
char *mm_mbp_release(const char *json);
char *mm_mbp_recording(const char *json);
char *mm_mbp_message(const char *heading, const char *text, int lookup);
char *mm_mbp_footer(const char *web, int can_home, int can_back, int can_refresh);
#endif
