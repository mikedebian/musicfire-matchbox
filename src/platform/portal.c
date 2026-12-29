#define _GNU_SOURCE
#include "portal.h"
#include <systemd/sd-bus.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static sd_bus *g_bus;
static struct { sd_bus_slot *slot; mm_portal_cb cb; void *user; } g_req;
static void uri_path(const char *uri, char *out, size_t n)
{
    if (!strncmp(uri, "file://", 7)) uri += 7;
    size_t k = 0;
    for (const char *s = uri; *s && k + 1 < n; s++) {
        if (*s == '%' && s[1] && s[2]) {
            char h[3] = { s[1], s[2], 0 };
            out[k++] = (char)strtol(h, NULL, 16);
            s += 2;
        } else out[k++] = *s;
    }
    out[k] = 0;
}
static int on_response(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)u; (void)e;
    uint32_t resp = 2;
    char path[4096] = "";
    if (sd_bus_message_read(m, "u", &resp) >= 0 && resp == 0 && sd_bus_message_enter_container(m, 'a', "{sv}") >= 0) {
        while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
            const char *key;
            sd_bus_message_read(m, "s", &key);
            if (!strcmp(key, "uris") && sd_bus_message_enter_container(m, 'v', "as") >= 0) {
                const char *uri;
                if (sd_bus_message_enter_container(m, 'a', "s") >= 0) {
                    if (sd_bus_message_read(m, "s", &uri) > 0 && !path[0]) uri_path(uri, path, sizeof path);
                    while (sd_bus_message_read(m, "s", &uri) > 0) ;
                    sd_bus_message_exit_container(m);
                }
                sd_bus_message_exit_container(m);
            } else sd_bus_message_skip(m, "v");
            sd_bus_message_exit_container(m);
        }
    }
    mm_portal_cb cb = g_req.cb; void *user = g_req.user;
    g_req.slot = sd_bus_slot_unref(g_req.slot);
    g_req.cb = NULL;
    if (cb) cb(user, path[0] ? path : NULL, NULL);
    return 0;
}
static int request(const char *method, const char *title, const char *name, const char *filter_name, const char *const *globs,
                   const char *folder, int dir, mm_portal_cb cb, void *user)
{
    if (g_req.cb) return -1;
    if (!g_bus && sd_bus_open_user(&g_bus) < 0) { g_bus = NULL; cb(user, NULL, "No D-Bus session bus: the file chooser (xdg-desktop-portal) is not available."); return 0; }
    const char *unique;
    if (sd_bus_get_unique_name(g_bus, &unique) < 0) unique = ":0";
    char sender[256], token[64], handle[512];
    size_t k = 0;
    for (const char *s = unique + (*unique == ':'); *s && k + 1 < sizeof sender; s++) sender[k++] = *s == '.' ? '_' : *s;
    sender[k] = 0;
    snprintf(token, sizeof token, "mfmb%ld%d", (long)time(NULL), getpid());
    snprintf(handle, sizeof handle, "/org/freedesktop/portal/desktop/request/%s/%s", sender, token);
    char match[1024];
    snprintf(match, sizeof match, "type='signal',interface='org.freedesktop.portal.Request',member='Response',path='%s'", handle);
    if (sd_bus_add_match(g_bus, &g_req.slot, match, on_response, NULL) < 0) { cb(user, NULL, "The file chooser could not be opened."); return 0; }
    g_req.cb = cb; g_req.user = user;
    sd_bus_message *m = NULL, *reply = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int r = sd_bus_message_new_method_call(g_bus, &m, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                           "org.freedesktop.portal.FileChooser", method);
    if (r >= 0) r = sd_bus_message_append(m, "ss", "", title);
    if (r >= 0) r = sd_bus_message_open_container(m, 'a', "{sv}");
    if (r >= 0) r = sd_bus_message_append(m, "{sv}", "handle_token", "s", token);
    if (r >= 0) r = sd_bus_message_append(m, "{sv}", "modal", "b", 1);
    if (r >= 0 && name) r = sd_bus_message_append(m, "{sv}", "current_name", "s", name);
    if (r >= 0 && dir) r = sd_bus_message_append(m, "{sv}", "directory", "b", 1);
    if (r >= 0 && folder && *folder) {
        r = sd_bus_message_open_container(m, 'e', "sv");
        if (r >= 0) r = sd_bus_message_append(m, "s", "current_folder");
        if (r >= 0) r = sd_bus_message_open_container(m, 'v', "ay");
        if (r >= 0) r = sd_bus_message_append_array(m, 'y', folder, strlen(folder) + 1);
        if (r >= 0) r = sd_bus_message_close_container(m);
        if (r >= 0) r = sd_bus_message_close_container(m);
    }
    if (r >= 0 && filter_name && globs) {
        r = sd_bus_message_open_container(m, 'e', "sv");
        if (r >= 0) r = sd_bus_message_append(m, "s", "filters");
        if (r >= 0) r = sd_bus_message_open_container(m, 'v', "a(sa(us))");
        if (r >= 0) r = sd_bus_message_open_container(m, 'a', "(sa(us))");
        if (r >= 0) r = sd_bus_message_open_container(m, 'r', "sa(us)");
        if (r >= 0) r = sd_bus_message_append(m, "s", filter_name);
        if (r >= 0) r = sd_bus_message_open_container(m, 'a', "(us)");
        for (int i = 0; r >= 0 && globs[i]; i++) r = sd_bus_message_append(m, "(us)", 0, globs[i]);
        for (int i = 0; i < 4 && r >= 0; i++) r = sd_bus_message_close_container(m);
        if (r >= 0) r = sd_bus_message_close_container(m);
    }
    if (r >= 0) r = sd_bus_message_close_container(m);
    if (r >= 0) r = sd_bus_call(g_bus, m, 0, &err, &reply);
    sd_bus_message_unref(m);
    sd_bus_message_unref(reply);
    if (r < 0) {
        g_req.slot = sd_bus_slot_unref(g_req.slot);
        g_req.cb = NULL;
        char msg[512];
        snprintf(msg, sizeof msg, "The file chooser (xdg-desktop-portal) is not available: %s", err.message ? err.message : "no answer");
        sd_bus_error_free(&err);
        cb(user, NULL, msg);
        return 0;
    }
    sd_bus_error_free(&err);
    return 0;
}
int mm_portal_open_file(const char *title, const char *filter_name, const char *const *globs, mm_portal_cb cb, void *user)
{
    return request("OpenFile", title, NULL, filter_name, globs, NULL, 0, cb, user);
}
int mm_portal_open_folder(const char *title, const char *folder, mm_portal_cb cb, void *user)
{
    return request("OpenFile", title, NULL, NULL, NULL, folder, 1, cb, user);
}
int mm_portal_save_file(const char *title, const char *current_name, const char *folder, mm_portal_cb cb, void *user)
{
    return request("SaveFile", title, current_name, NULL, NULL, folder, 0, cb, user);
}
int mm_portal_fd(void) { return g_bus ? sd_bus_get_fd(g_bus) : -1; }
void mm_portal_dispatch(void)
{
    if (!g_bus) return;
    while (sd_bus_process(g_bus, NULL) > 0) ;
}
