#define _GNU_SOURCE
#include <stddef.h>
#include "mbpage.h"
#include "json.h"
#include "mbz.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { char *s; size_t n, cap; } sb;
static void add(sb *b, const char *t, size_t l)
{
    if (b->n + l + 1 > b->cap) { b->cap = (b->n + l + 1) * 2; b->s = realloc(b->s, b->cap); }
    memcpy(b->s + b->n, t, l); b->n += l; b->s[b->n] = 0;
}
static void put(sb *b, const char *t) { add(b, t, strlen(t)); }
static void putf(sb *b, const char *f, ...)
{
    char t[2048];
    va_list ap; va_start(ap, f); vsnprintf(t, sizeof t, f, ap); va_end(ap);
    put(b, t);
}
static void esc(sb *b, const char *t)
{
    for (; t && *t; t++) {
        const char *e = *t == '&' ? "&amp;" : *t == '<' ? "&lt;" : *t == '>' ? "&gt;" : *t == '"' ? "&quot;" : NULL;
        if (e) put(b, e); else if ((unsigned char)*t >= 0x20 || *t == '\t') add(b, t, 1);
    }
}
static const char *S(const mm_json *j, const char *k) { const char *v = mm_json_str(j, k); return v ? v : ""; }
static const char *ID(const mm_json *j) { const char *v = mm_json_str(j, "id"); return v && mm_mb_is_id(v) ? v : NULL; }
static void length(sb *b, const mm_json *j)
{
    double ms = mm_json_num(j, "length", -1);
    if (ms > 0) { long s = (long)(ms / 1000 + 0.5); putf(b, "%ld:%02ld", s / 60, s % 60); }
}
static void credit(sb *b, const mm_json *ac)
{
    for (int i = 0; i < mm_json_len(ac); i++) {
        const mm_json *c = mm_json_at(ac, i), *a = mm_json_get(c, "artist");
        const char *id = a ? ID(a) : NULL, *nm = mm_json_str(c, "name");
        if (!nm && a) nm = mm_json_str(a, "name");
        if (id) putf(b, "<A HREF=\"mfmb:artist:%s\">", id);
        esc(b, nm);
        if (id) put(b, "</A>");
        esc(b, mm_json_str(c, "joinphrase"));
    }
}
static void row(sb *b, const char *label)
{
    putf(b, "<TR><TD WIDTH=\"90\" VALIGN=\"top\"><FONT FACE=\"Arial\" SIZE=\"2\" COLOR=\"#216673\"><B>%s</B></FONT></TD><TD><FONT FACE=\"Arial\" SIZE=\"2\">", label);
}
static void row_end(sb *b) { put(b, "</FONT></TD></TR>\n"); }
static void row_text(sb *b, const char *label, const char *v) { if (v && *v) { row(b, label); esc(b, v); row_end(b); } }
static void table_start(sb *b) { put(b, "<TABLE BORDER=\"0\" CELLPADDING=\"1\" CELLSPACING=\"2\" WIDTH=\"100%\">\n"); }
static void heading(sb *b, const char *t) { put(b, "<P><SPAN CLASS=\"pagehead\">"); esc(b, t); put(b, "</SPAN></P>\n"); }
static void genres(sb *b, const mm_json *j)
{
    const mm_json *g = mm_json_get(j, "genres");
    if (!g || mm_json_len(g) <= 0) g = mm_json_get(j, "tags");
    int n = mm_json_len(g);
    if (n <= 0) return;
    int used[64] = { 0 }, shown = 0;
    row(b, "Genre");
    for (int k = 0; k < 5 && k < n; k++) {
        int best = -1; double bc = -1;
        for (int i = 0; i < n && i < 64; i++) {
            double c = mm_json_num(mm_json_at(g, i), "count", 0);
            if (!used[i] && c > bc) { bc = c; best = i; }
        }
        if (best < 0) break;
        used[best] = 1;
        if (shown++) put(b, ", ");
        esc(b, S(mm_json_at(g, best), "name"));
    }
    row_end(b);
}
static void release_line(sb *b, const mm_json *r)
{
    const char *id = ID(r);
    if (id) putf(b, "<A HREF=\"mfmb:release:%s\">", id);
    esc(b, S(r, "title"));
    if (id) put(b, "</A>");
    const char *d = S(r, "date"), *c = S(r, "country");
    const mm_json *rg = mm_json_get(r, "release-group");
    const char *t = rg ? S(rg, "primary-type") : "";
    if (*d || *c || *t) {
        put(b, " <SPAN CLASS=\"tiny\">(");
        int k = 0;
        if (*d) { add(b, d, strlen(d) > 4 ? 4 : strlen(d)); k++; }
        if (*c) { if (k++) put(b, ", "); esc(b, c); }
        if (*t) { if (k++) put(b, ", "); esc(b, t); }
        put(b, ")</SPAN>");
    }
}
static void releases(sb *b, const mm_json *rels, int max)
{
    int n = mm_json_len(rels);
    if (n <= 0) return;
    put(b, "<UL>\n");
    for (int i = 0; i < n && i < max; i++) { put(b, "<LI><FONT FACE=\"Arial\" SIZE=\"2\">"); release_line(b, mm_json_at(rels, i)); put(b, "</FONT></LI>\n"); }
    put(b, "</UL>\n");
    if (n > max) putf(b, "<P><SPAN CLASS=\"tiny\">and %d more releases</SPAN></P>\n", n - max);
}
static mm_json *parse(const char *json) { return json ? mm_json_parse(json, strlen(json)) : NULL; }
char *mm_mbp_search(const char *json, const char *artist, const char *title)
{
    mm_json *j = parse(json);
    const mm_json *recs = j ? mm_json_get(j, "recordings") : NULL;
    if (!recs || recs->type != MM_JARR) { mm_json_free(j); return NULL; }
    sb b = { 0 };
    put(&b, "<FONT SIZE=\"2\"><IMG SRC=\"currentlylisteningto.gif\" WIDTH=\"230\" HEIGHT=\"24\" BORDER=\"0\"></FONT>\n<P></P>\n");
    table_start(&b);
    if (artist && *artist) { row(&b, "Artist"); put(&b, "<B>"); esc(&b, artist); put(&b, "</B>"); row_end(&b); }
    row_text(&b, "Track Title", title);
    put(&b, "</TABLE>\n");
    int n = mm_json_len(recs);
    if (n == 0) {
        heading(&b, "Not found");
        put(&b, "<P><SPAN CLASS=\"text\">MusicBrainz has no recording of this title by this artist. The names in the track's tag may be spelled differently there.</SPAN></P>\n");
        mm_json_free(j);
        return b.s;
    }
    const mm_json *r = mm_json_at(recs, 0);
    heading(&b, "MusicBrainz");
    table_start(&b);
    row(&b, "Recording");
    const char *id = ID(r);
    if (id) putf(&b, "<A HREF=\"mfmb:recording:%s\">", id);
    put(&b, "<B>"); esc(&b, S(r, "title")); put(&b, "</B>");
    if (id) put(&b, "</A>");
    if (*S(r, "disambiguation")) { put(&b, " <SPAN CLASS=\"tiny\">("); esc(&b, S(r, "disambiguation")); put(&b, ")</SPAN>"); }
    row_end(&b);
    if (mm_json_len(mm_json_get(r, "artist-credit")) > 0) { row(&b, "Artist"); credit(&b, mm_json_get(r, "artist-credit")); row_end(&b); }
    if (mm_json_num(r, "length", -1) > 0) { row(&b, "Length"); length(&b, r); row_end(&b); }
    row_text(&b, "First released", S(r, "first-release-date"));
    const mm_json *is = mm_json_get(r, "isrcs");
    if (mm_json_len(is) > 0 && mm_json_at(is, 0)->type == MM_JSTR) row_text(&b, "ISRC", mm_json_at(is, 0)->str);
    genres(&b, r);
    double sc = mm_json_num(r, "score", -1);
    if (sc >= 0) { char t[32]; snprintf(t, sizeof t, "%.0f%%", sc); row_text(&b, "Match", t); }
    put(&b, "</TABLE>\n");
    if (mm_json_len(mm_json_get(r, "releases")) > 0) { heading(&b, "Appears on"); releases(&b, mm_json_get(r, "releases"), 12); }
    int others = 0;
    for (int i = 1; i < n && others < 8; i++) {
        const mm_json *o = mm_json_at(recs, i);
        if (mm_json_num(o, "score", 0) < 50) break;
        const char *oid = ID(o);
        if (!oid) continue;
        if (!others++) { heading(&b, "Other matches"); put(&b, "<UL>\n"); }
        putf(&b, "<LI><FONT FACE=\"Arial\" SIZE=\"2\"><A HREF=\"mfmb:recording:%s\">", oid);
        esc(&b, S(o, "title"));
        put(&b, "</A> - ");
        credit(&b, mm_json_get(o, "artist-credit"));
        if (mm_json_num(o, "length", -1) > 0) { put(&b, " <SPAN CLASS=\"tiny\">("); length(&b, o); put(&b, ")</SPAN>"); }
        put(&b, "</FONT></LI>\n");
    }
    if (others) put(&b, "</UL>\n");
    mm_json_free(j);
    return b.s;
}
char *mm_mbp_recording(const char *json)
{
    mm_json *r = parse(json);
    if (!r || !ID(r)) { mm_json_free(r); return NULL; }
    sb b = { 0 };
    put(&b, "<P><SPAN CLASS=\"title\">"); esc(&b, S(r, "title")); put(&b, "</SPAN></P>\n");
    table_start(&b);
    if (mm_json_len(mm_json_get(r, "artist-credit")) > 0) { row(&b, "Artist"); credit(&b, mm_json_get(r, "artist-credit")); row_end(&b); }
    row_text(&b, "Version", S(r, "disambiguation"));
    if (mm_json_num(r, "length", -1) > 0) { row(&b, "Length"); length(&b, r); row_end(&b); }
    row_text(&b, "First released", S(r, "first-release-date"));
    const mm_json *is = mm_json_get(r, "isrcs");
    if (mm_json_len(is) > 0) {
        row(&b, "ISRC");
        for (int i = 0; i < mm_json_len(is) && i < 4; i++) if (mm_json_at(is, i)->type == MM_JSTR) { if (i) put(&b, ", "); esc(&b, mm_json_at(is, i)->str); }
        row_end(&b);
    }
    genres(&b, r);
    put(&b, "</TABLE>\n");
    if (mm_json_len(mm_json_get(r, "releases")) > 0) { heading(&b, "Appears on"); releases(&b, mm_json_get(r, "releases"), 25); }
    mm_json_free(r);
    return b.s;
}
char *mm_mbp_artist(const char *json)
{
    mm_json *a = parse(json);
    if (!a || !ID(a)) { mm_json_free(a); return NULL; }
    sb b = { 0 };
    put(&b, "<P><SPAN CLASS=\"title\">"); esc(&b, S(a, "name")); put(&b, "</SPAN></P>\n");
    table_start(&b);
    row_text(&b, "About", S(a, "disambiguation"));
    row_text(&b, "Type", S(a, "type"));
    const mm_json *area = mm_json_get(a, "area");
    row_text(&b, "From", area ? S(area, "name") : S(a, "country"));
    const mm_json *ls = mm_json_get(a, "life-span");
    if (ls && (*S(ls, "begin") || *S(ls, "end"))) {
        row(&b, "Active");
        esc(&b, S(ls, "begin"));
        if (*S(ls, "end")) { put(&b, " - "); esc(&b, S(ls, "end")); }
        else if (!mm_json_bool(ls, "ended")) put(&b, " - today");
        row_end(&b);
    }
    genres(&b, a);
    put(&b, "</TABLE>\n");
    const mm_json *rg = mm_json_get(a, "release-groups");
    int n = mm_json_len(rg);
    if (n > 0) {
        heading(&b, "Releases");
        int ord[128], m = 0;
        for (int i = 0; i < n && m < 128; i++) ord[m++] = i;
        for (int i = 1; i < m; i++)
            for (int k = i; k > 0 && strcmp(S(mm_json_at(rg, ord[k - 1]), "first-release-date"), S(mm_json_at(rg, ord[k]), "first-release-date")) > 0; k--) {
                int t = ord[k]; ord[k] = ord[k - 1]; ord[k - 1] = t;
            }
        table_start(&b);
        for (int i = 0; i < m; i++) {
            const mm_json *g = mm_json_at(rg, ord[i]);
            const char *gid = ID(g), *d = S(g, "first-release-date");
            putf(&b, "<TR><TD WIDTH=\"40\"><FONT FACE=\"Arial\" SIZE=\"2\">%.4s</FONT></TD><TD><FONT FACE=\"Arial\" SIZE=\"2\">", d);
            if (gid) putf(&b, "<A HREF=\"https://musicbrainz.org/release-group/%s\">", gid);
            esc(&b, S(g, "title"));
            if (gid) put(&b, "</A>");
            if (*S(g, "primary-type")) { put(&b, " <SPAN CLASS=\"tiny\">("); esc(&b, S(g, "primary-type")); put(&b, ")</SPAN>"); }
            put(&b, "</FONT></TD></TR>\n");
        }
        put(&b, "</TABLE>\n");
    }
    mm_json_free(a);
    return b.s;
}
char *mm_mbp_release(const char *json)
{
    mm_json *r = parse(json);
    if (!r || !ID(r)) { mm_json_free(r); return NULL; }
    sb b = { 0 };
    put(&b, "<P><SPAN CLASS=\"title\">"); esc(&b, S(r, "title")); put(&b, "</SPAN></P>\n");
    table_start(&b);
    if (mm_json_len(mm_json_get(r, "artist-credit")) > 0) { row(&b, "Artist"); credit(&b, mm_json_get(r, "artist-credit")); row_end(&b); }
    row_text(&b, "Released", S(r, "date"));
    row_text(&b, "Country", S(r, "country"));
    const mm_json *li = mm_json_get(r, "label-info");
    if (mm_json_len(li) > 0) {
        row(&b, "Label");
        for (int i = 0; i < mm_json_len(li) && i < 3; i++) {
            const mm_json *l = mm_json_at(li, i), *lb = mm_json_get(l, "label");
            if (i) put(&b, "; ");
            esc(&b, lb ? S(lb, "name") : "");
            if (*S(l, "catalog-number")) { put(&b, " <SPAN CLASS=\"tiny\">"); esc(&b, S(l, "catalog-number")); put(&b, "</SPAN>"); }
        }
        row_end(&b);
    }
    row_text(&b, "Barcode", S(r, "barcode"));
    row_text(&b, "Status", S(r, "status"));
    const mm_json *rg = mm_json_get(r, "release-group");
    if (rg) row_text(&b, "Type", S(rg, "primary-type"));
    put(&b, "</TABLE>\n");
    const mm_json *media = mm_json_get(r, "media");
    int nm = mm_json_len(media);
    for (int m = 0; m < nm; m++) {
        const mm_json *md = mm_json_at(media, m), *tr = mm_json_get(md, "tracks");
        char h[200];
        snprintf(h, sizeof h, nm > 1 ? "%s %d" : "%s", *S(md, "format") ? S(md, "format") : "Tracks", (int)mm_json_num(md, "position", m + 1));
        heading(&b, h);
        table_start(&b);
        for (int i = 0; i < mm_json_len(tr); i++) {
            const mm_json *t = mm_json_at(tr, i), *rec = mm_json_get(t, "recording");
            const char *rid = rec ? ID(rec) : NULL;
            putf(&b, "<TR%s><TD WIDTH=\"24\" ALIGN=\"right\"><FONT FACE=\"Arial\" SIZE=\"2\">", i & 1 ? "" : " CLASS=\"rowcolor\"");
            esc(&b, S(t, "number"));
            put(&b, "</FONT></TD><TD><FONT FACE=\"Arial\" SIZE=\"2\">");
            if (rid) putf(&b, "<A HREF=\"mfmb:recording:%s\">", rid);
            esc(&b, S(t, "title"));
            if (rid) put(&b, "</A>");
            put(&b, "</FONT></TD><TD WIDTH=\"40\" ALIGN=\"right\"><FONT FACE=\"Arial\" SIZE=\"2\">");
            length(&b, t);
            put(&b, "</FONT></TD></TR>\n");
        }
        put(&b, "</TABLE>\n");
    }
    mm_json_free(r);
    return b.s;
}
char *mm_mbp_message(const char *heading_t, const char *text, int lookup)
{
    sb b = { 0 };
    heading(&b, heading_t);
    put(&b, "<P><SPAN CLASS=\"text\">"); esc(&b, text); put(&b, "</SPAN></P>\n");
    if (lookup) put(&b, "<P><FONT FACE=\"Arial\" SIZE=\"2\"><A HREF=\"mfmb:lookup\">Look this track up on MusicBrainz</A></FONT></P>\n");
    return b.s;
}
char *mm_mbp_footer(const char *web, int can_home, int can_back, int can_refresh)
{
    sb b = { 0 };
    put(&b, "<P><SPAN CLASS=\"tiny\">");
    int k = 0;
    if (can_home) { put(&b, "<A HREF=\"mfmb:home\">Now Playing</A>"); k++; }
    if (can_back) { if (k++) put(&b, " | "); put(&b, "<A HREF=\"mfmb:back\">Back</A>"); }
    if (can_refresh) { if (k++) put(&b, " | "); put(&b, "<A HREF=\"mfmb:refresh\">Refresh</A>"); }
    if (web && *web) { if (k++) put(&b, " | "); put(&b, "<A HREF=\""); esc(&b, web); put(&b, "\">View on MusicBrainz</A>"); }
    if (k++) put(&b, " | ");
    put(&b, "<A HREF=\"mfmb:clear\">Clear saved information</A> | <A HREF=\"mfmb:donate\">Support MusicBrainz</A>");
    put(&b, "<BR>Information from MusicBrainz, the open music encyclopedia (musicbrainz.org).</SPAN></P>\n");
    return b.s;
}
