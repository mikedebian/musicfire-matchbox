#define _GNU_SOURCE
#include "lyrprov.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
struct mm_lyrprov {
    mm_dlg *d;
    int cur;
    int dirty;
    unsigned tok;
    mm_lyr_query q;
};
static const char *methods[] = { "GET", "POST" };
static const char *formats[] = { "Plain text", "JSON", "XML" };
static const char *auths[] = { "None", "Key in a header", "Key in a query parameter", "HTTP Basic (user, password)", "Custom ({secret} in fields)" };
static const int ed_ids[] = { 9121, 9122, 9123, 9131, 9124, 9125, 9126, 9127, 9128, 9129, 9130, 9132, 9133, 9134, 9135 };
#define NED ((int)(sizeof ed_ids / sizeof *ed_ids))
static void cpy(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }
static void status(mm_lyrprov *p, const char *s) { mm_dlg_set_text(p->d, 0, 9119, s); }
static void fill_list(mm_lyrprov *p)
{
    mm_dlg_list_clear(p->d, 0, 9111);
    for (int i = 0; i < mm_lyr_count(); i++) {
        const mm_lyr_provider *v = mm_lyr_get(i);
        char s[128];
        snprintf(s, sizeof s, "%s%s%s", v->name, v->builtin ? " (built in)" : "", v->enabled ? "" : " - disabled");
        mm_dlg_list_add(p->d, 0, 9111, s);
    }
    if (p->cur >= mm_lyr_count()) p->cur = mm_lyr_count() - 1;
    if (p->cur >= 0) { mm_dlg_list_set_selected(p->d, 0, 9111, p->cur, 1); mm_dlg_list_set_current(p->d, 0, 9111, p->cur); }
}
static void show(mm_lyrprov *p)
{
    mm_dlg *d = p->d;
    const mm_lyr_provider *v = p->cur >= 0 ? mm_lyr_get(p->cur) : NULL;
    mm_lyr_provider e;
    memset(&e, 0, sizeof e);
    if (v) e = *v;
    mm_dlg_set_text(d, 0, 9121, e.name);
    mm_dlg_set_text(d, 0, 9122, v && v->builtin ? "https://lrclib.net/api/get, /api/search" : e.url);
    mm_dlg_combo_set_sel(d, 0, 9123, !strcasecmp(e.method, "POST") ? 1 : 0);
    mm_dlg_combo_set_sel(d, 0, 9131, v ? e.format : 1);
    mm_dlg_set_text(d, 0, 9124, e.params);
    mm_dlg_set_text(d, 0, 9125, e.headers);
    mm_dlg_set_text(d, 0, 9126, e.body);
    mm_dlg_combo_set_sel(d, 0, 9127, e.auth);
    mm_dlg_set_text(d, 0, 9128, e.auth_name);
    mm_dlg_set_text(d, 0, 9129, e.user);
    mm_dlg_set_text(d, 0, 9130, v && !v->builtin && mm_lyr_has_secret(v->id) ? "\x01stored" : "");
    mm_dlg_set_text(d, 0, 9132, e.path);
    mm_dlg_set_text(d, 0, 9133, e.title_path);
    mm_dlg_set_text(d, 0, 9134, e.artist_path);
    mm_dlg_set_text(d, 0, 9135, e.duration_path);
    int editable = v && !v->builtin;
    for (int i = 0; i < NED; i++) mm_dlg_enable(d, 0, ed_ids[i], editable);
    mm_dlg_set_check(d, 0, 9115, v && v->enabled);
    mm_dlg_enable(d, 0, 9115, v != NULL);
    mm_dlg_enable(d, 0, 9114, editable);
    mm_dlg_enable(d, 0, 9116, v && p->cur > 0);
    mm_dlg_enable(d, 0, 9117, v && p->cur + 1 < mm_lyr_count());
    mm_dlg_enable(d, 0, 9118, v != NULL);
    mm_dlg_enable(d, 0, 9136, 0);
    p->dirty = 0;
}
static int store(mm_lyrprov *p)
{
    if (p->cur < 0) return 0;
    const mm_lyr_provider *v = mm_lyr_get(p->cur);
    if (!v || v->builtin) return 0;
    mm_dlg *d = p->d;
    mm_lyr_provider e = *v;
    cpy(e.name, sizeof e.name, mm_dlg_text(d, 0, 9121));
    cpy(e.url, sizeof e.url, mm_dlg_text(d, 0, 9122));
    if (!e.name[0]) { status(p, "The provider needs a name."); return -1; }
    if (strncasecmp(e.url, "https://", 8) && strncasecmp(e.url, "http://", 7)) { status(p, "The address must start with https:// (or http://)."); return -1; }
    int m = mm_dlg_combo_sel(d, 0, 9123);
    cpy(e.method, sizeof e.method, methods[m == 1]);
    int f = mm_dlg_combo_sel(d, 0, 9131);
    e.format = f >= 0 && f <= 2 ? f : 1;
    cpy(e.params, sizeof e.params, mm_dlg_text(d, 0, 9124));
    cpy(e.headers, sizeof e.headers, mm_dlg_text(d, 0, 9125));
    cpy(e.body, sizeof e.body, mm_dlg_text(d, 0, 9126));
    int a = mm_dlg_combo_sel(d, 0, 9127);
    e.auth = a >= 0 && a <= 4 ? a : 0;
    cpy(e.auth_name, sizeof e.auth_name, mm_dlg_text(d, 0, 9128));
    cpy(e.user, sizeof e.user, mm_dlg_text(d, 0, 9129));
    cpy(e.path, sizeof e.path, mm_dlg_text(d, 0, 9132));
    cpy(e.title_path, sizeof e.title_path, mm_dlg_text(d, 0, 9133));
    cpy(e.artist_path, sizeof e.artist_path, mm_dlg_text(d, 0, 9134));
    cpy(e.duration_path, sizeof e.duration_path, mm_dlg_text(d, 0, 9135));
    if ((e.auth == MM_LYR_AUTH_HEADER || e.auth == MM_LYR_AUTH_QUERY) && !e.auth_name[0]) { status(p, "Name the header or parameter that carries the key."); return -1; }
    if (e.format != MM_LYR_FMT_TEXT && !e.path[0]) { status(p, "Give the field that holds the lyrics."); return -1; }
    const char *sec = mm_dlg_text(d, 0, 9130);
    if (sec && strcmp(sec, "\x01stored")) {
        if (*sec && !mm_lyr_keyring_available()) { status(p, "No system keyring (secret-tool) is available, so the key cannot be stored."); return -1; }
        if (mm_lyr_set_secret(e.id, *sec ? sec : NULL) && *sec) { status(p, "The key could not be stored in the keyring."); return -1; }
    }
    mm_lyr_set(p->cur, &e);
    if (mm_lyr_save()) { status(p, "The providers could not be saved."); return -1; }
    status(p, e.title_path[0] || e.artist_path[0] ? "Saved." :
              "Saved. Without title and artist fields its answers cannot be checked, so they are not inserted.");
    fill_list(p);
    show(p);
    return 0;
}
mm_lyrprov *mm_lyrprov_new(const mm_lyr_query *q)
{
    mm_dlg *d = mm_dlg_new(9110);
    if (!d) return NULL;
    mm_lyrprov *p = calloc(1, sizeof *p);
    p->d = d;
    if (q) p->q = *q;
    for (int i = 0; i < 2; i++) mm_dlg_combo_add(d, 0, 9123, methods[i]);
    for (int i = 0; i < 3; i++) mm_dlg_combo_add(d, 0, 9131, formats[i]);
    for (int i = 0; i < 5; i++) mm_dlg_combo_add(d, 0, 9127, auths[i]);
    p->cur = mm_lyr_count() ? 0 : -1;
    fill_list(p);
    show(p);
    if (!mm_lyr_keyring_available()) status(p, "No system keyring found: providers that need a key cannot be used.");
    return p;
}
void mm_lyrprov_free(mm_lyrprov *p)
{
    if (!p) return;
    mm_dlg_free(p->d);
    free(p);
}
mm_dlg *mm_lyrprov_dialog(mm_lyrprov *p) { return p ? p->d : NULL; }
int mm_lyrprov_event(mm_lyrprov *p, int res)
{
    mm_dlg *d = p->d;
    int r = (res & MM_DLGR_REDRAW) ? MM_LP_REDRAW : 0;
    if (res & (MM_DLGR_CANCEL | MM_DLGR_OK)) return MM_LP_CLOSE;
    if (!(res & (MM_DLGR_COMMAND | MM_DLGR_CHANGED))) return r;
    int pg, id;
    mm_dlg_last_command(d, &pg, &id);
    if (id == 9111) {
        int c = mm_dlg_list_current(d, 0, 9111);
        if (c >= 0 && c != p->cur) {
            if (p->dirty) status(p, "The changes to the previous provider were not saved.");
            else status(p, "");
            p->cur = c; show(p);
        }
        return MM_LP_REDRAW;
    }
    if (!(res & MM_DLGR_COMMAND)) {
        if (id == 9130) {
            const char *t = mm_dlg_text(d, 0, 9130);
            if (t && t[0] == 1 && strcmp(t, "\x01stored")) {
                char nt[256];
                cpy(nt, sizeof nt, !strncmp(t, "\x01stored", 7) && strlen(t) > 7 ? t + 7 : "");
                mm_dlg_set_text(d, 0, 9130, nt);
            }
        }
        for (int i = 0; i < NED; i++) if (id == ed_ids[i]) { p->dirty = 1; mm_dlg_enable(d, 0, 9136, 1); }
        return r | MM_LP_REDRAW;
    }
    switch (id) {
    case 9112: {
        mm_lyr_provider e;
        mm_lyr_new_provider(&e);
        cpy(e.name, sizeof e.name, "New provider");
        e.enabled = 0;
        if (mm_lyr_set(mm_lyr_count(), &e)) { status(p, "No more providers can be added."); return MM_LP_REDRAW; }
        mm_lyr_save();
        p->cur = mm_lyr_count() - 1;
        fill_list(p); show(p);
        status(p, "Fill in the provider, Save, Test, then tick Enabled.");
        return MM_LP_REDRAW;
    }
    case 9114:
        if (p->cur >= 0 && !mm_lyr_get(p->cur)->builtin) {
            mm_lyr_set_secret(mm_lyr_get(p->cur)->id, NULL);
            mm_lyr_remove(p->cur);
            mm_lyr_save();
            fill_list(p); show(p);
            status(p, "Removed (and its key from the keyring).");
        }
        return MM_LP_REDRAW;
    case 9116: case 9117:
        if (p->cur >= 0) {
            int to = p->cur + (id == 9116 ? -1 : 1);
            if (to >= 0 && to < mm_lyr_count()) { mm_lyr_move(p->cur, id == 9116 ? -1 : 1); mm_lyr_save(); p->cur = to; }
            int dirty = p->dirty;
            fill_list(p);
            if (!dirty) show(p);
        }
        return MM_LP_REDRAW;
    case 9115:
        if (p->cur >= 0) {
            mm_lyr_provider e = *mm_lyr_get(p->cur);
            e.enabled = mm_dlg_check(d, 0, 9115);
            mm_lyr_set(p->cur, &e);
            mm_lyr_save();
            fill_list(p);
        }
        return MM_LP_REDRAW;
    case 9136:
        store(p);
        return MM_LP_REDRAW;
    case 9118:
        if (p->cur < 0) return r;
        if (p->dirty && store(p)) return MM_LP_REDRAW;
        if (!p->q.title[0] || !p->q.artist[0]) { status(p, "Test looks up the track open in the Tag Editor; it needs a title and an artist."); return MM_LP_REDRAW; }
        if (mm_lyr_fd() < 0) { status(p, "Online lyrics are not available."); return MM_LP_REDRAW; }
        p->tok = mm_lyr_request(&p->q, 1, p->cur);
        {
            char s[400];
            snprintf(s, sizeof s, "Testing with \"%s\" by %s...", p->q.title, p->q.artist);
            status(p, s);
        }
        return MM_LP_REDRAW;
    }
    return r;
}
int mm_lyrprov_result(mm_lyrprov *p, const mm_lyr_result *r)
{
    if (!p || !r->token || r->token != p->tok) return 0;
    p->tok = 0;
    char s[600], first[80] = "";
    if (r->text) {
        size_t n = strcspn(r->text, "\n");
        if (n > 60) n = 60;
        memcpy(first, r->text, n); first[n] = 0;
    }
    switch (r->status) {
    case MM_LYR_FOUND: snprintf(s, sizeof s, "Works: lyrics found and the match checked (\"%s\"...).", first); break;
    case MM_LYR_UNVERIFIED: snprintf(s, sizeof s, "Answered (\"%s\"...), but cannot say which recording: give title and artist fields.", first); break;
    case MM_LYR_INSTRUMENTAL: snprintf(s, sizeof s, "Works: the recording is listed as an instrumental."); break;
    case MM_LYR_NONE: snprintf(s, sizeof s, "Works, but has no lyrics for this track (%s).", r->message); break;
    default: snprintf(s, sizeof s, "%s", r->message[0] ? r->message : "The test failed."); break;
    }
    status(p, s);
    return 1;
}
