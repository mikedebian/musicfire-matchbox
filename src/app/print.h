#ifndef MMJB_PRINT_H
#define MMJB_PRINT_H
#include "tags.h"
#include "../gfx/canvas.h"
typedef struct {
    const char *path;
    mm_tag tag;
    int ms, kbps;
} mm_prtrack;
typedef struct {
    char name[256];
    mm_prtrack *t; int n;
} mm_prgroup;
typedef struct {
    int what;
    int layout;
    int cols[5], sortby, gridlines, pagenums;
    const mm_prtrack *lib; int nlib;
    const mm_prgroup *pls; int npls;
    double paper_w, paper_h;
    int landscape;
} mm_printreq;
typedef struct mm_printdoc mm_printdoc;
void mm_print_init(const char *data_dir);
int mm_print_layouts(void);
const char *mm_print_layout_name(int k);
mm_printdoc *mm_print_prepare(const mm_printreq *r);
int mm_print_pages(const mm_printdoc *d);
void mm_print_page_size(const mm_printdoc *d, int page, double *w, double *h, int *landscape);
struct mm_jcdoc;
mm_printdoc *mm_print_jewel(struct mm_jcdoc *jc);
void mm_print_render(mm_printdoc *d, int page, mm_canvas *c, double dpi);
int mm_print_pdf(mm_printdoc *d, const char *path, int from, int to, double dpi);
void mm_print_free(mm_printdoc *d);
int mm_print_page_lines(const mm_printdoc *d, int page, int *out, int max);
#endif
