#ifndef MMJB_TAGEDIT_H
#define MMJB_TAGEDIT_H
#include "../ui/dialog.h"
#include "tags.h"
typedef struct mm_tagedit mm_tagedit;
typedef struct {
    void *user;
    int (*album)(void *user, const char *artist, const char *album, char ***paths);
    void (*written)(void *user, const char *path);
} mm_tagedit_cb;
mm_tagedit *mm_tagedit_new(char **paths, int n, int write_v1, int write_v2, mm_tagedit_cb cb);
void mm_tagedit_set_genres(const char *const *g, int n);
void mm_tagedit_free(mm_tagedit *t);
mm_dlg *mm_tagedit_dialog(mm_tagedit *t);
enum { MM_TE_REDRAW = 1, MM_TE_CLOSE = 2, MM_TE_FIND_ART = 4, MM_TE_COPY_ART = 8, MM_TE_PASTE_ART = 16,
       MM_TE_ASK_LOAD = 32, MM_TE_RESULTS = 64, MM_TE_LYRICS_PROVIDERS = 128 };
int mm_tagedit_event(mm_tagedit *t, int res);
int mm_tagedit_load_album(mm_tagedit *t, int answer);
int mm_tagedit_set_art(mm_tagedit *t, const unsigned char *data, size_t n);
const unsigned char *mm_tagedit_art(mm_tagedit *t, size_t *n, const char **mime);
int mm_tagedit_results(mm_tagedit *t, const char ***lines, const char ***paths);
struct mm_lyr_result; struct mm_lyr_query;
int mm_tagedit_lyrics_result(mm_tagedit *t, const struct mm_lyr_result *r);
void mm_tagedit_lyrics_query(mm_tagedit *t, struct mm_lyr_query *q);
#endif
