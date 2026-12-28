#define _GNU_SOURCE
#include "sni.h"
#include <systemd/sd-bus.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#define ITEM_PATH "/StatusNotifierItem"
#define MENU_PATH "/MenuBar"
#define MAXITEMS 64
struct mm_sni {
    sd_bus *bus;
    sd_bus_slot *item_slot, *menu_slot, *watch_slot, *resp_slot;
    char name[96], id[64], title[128], tip_title[128], tip_text[256];
    uint8_t *icon; int icon_len;
    mm_sni_cb cb;
    uint32_t revision;
    int registered;
    void (*fc_done)(void *user, const char *path);
    void *fc_user;
    int fc_seq;
};
static char g_err[256];
const char *mm_sni_error(void) { return g_err; }
static int append_pixmaps(sd_bus_message *m, const mm_sni *s)
{
    int r = sd_bus_message_open_container(m, 'a', "(iiay)");
    for (int off = 0; r >= 0 && off + 8 <= s->icon_len;) {
        const uint8_t *p = s->icon + off;
        int32_t w = (int32_t)((uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]);
        int32_t h = (int32_t)((uint32_t)p[4] << 24 | p[5] << 16 | p[6] << 8 | p[7]);
        size_t n = (size_t)w * (size_t)h * 4;
        if (w <= 0 || h <= 0 || off + 8 + (int)n > s->icon_len) break;
        r = sd_bus_message_open_container(m, 'r', "iiay");
        if (r >= 0) r = sd_bus_message_append(m, "ii", w, h);
        if (r >= 0) r = sd_bus_message_append_array(m, 'y', p + 8, n);
        if (r >= 0) r = sd_bus_message_close_container(m);
        off += 8 + (int)n;
    }
    if (r >= 0) r = sd_bus_message_close_container(m);
    return r;
}
static int item_prop(sd_bus *bus, const char *path, const char *iface, const char *prop,
                     sd_bus_message *reply, void *u, sd_bus_error *err)
{
    (void)bus; (void)path; (void)iface; (void)err;
    mm_sni *s = u;
    if (!strcmp(prop, "Category")) return sd_bus_message_append(reply, "s", "ApplicationStatus");
    if (!strcmp(prop, "Id")) return sd_bus_message_append(reply, "s", s->id);
    if (!strcmp(prop, "Title")) return sd_bus_message_append(reply, "s", s->title);
    if (!strcmp(prop, "Status")) return sd_bus_message_append(reply, "s", "Active");
    if (!strcmp(prop, "WindowId")) return sd_bus_message_append(reply, "i", 0);
    if (!strcmp(prop, "IconName") || !strcmp(prop, "OverlayIconName") || !strcmp(prop, "AttentionIconName") ||
        !strcmp(prop, "AttentionMovieName") || !strcmp(prop, "IconThemePath"))
        return sd_bus_message_append(reply, "s", "");
    if (!strcmp(prop, "IconPixmap")) return append_pixmaps(reply, s);
    if (!strcmp(prop, "OverlayIconPixmap") || !strcmp(prop, "AttentionIconPixmap")) return sd_bus_message_append(reply, "a(iiay)", 0);
    if (!strcmp(prop, "ItemIsMenu")) return sd_bus_message_append(reply, "b", 0);
    if (!strcmp(prop, "Menu")) return sd_bus_message_append(reply, "o", MENU_PATH);
    if (!strcmp(prop, "ToolTip")) {
        int r = sd_bus_message_open_container(reply, 'r', "sa(iiay)ss");
        if (r >= 0) r = sd_bus_message_append(reply, "s", "");
        if (r >= 0) r = append_pixmaps(reply, s);
        if (r >= 0) r = sd_bus_message_append(reply, "ss", s->tip_title, s->tip_text);
        if (r >= 0) r = sd_bus_message_close_container(reply);
        return r;
    }
    return -EINVAL;
}
static int m_activate(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    mm_sni *s = u;
    if (s->cb.activate) s->cb.activate(s->cb.user);
    return sd_bus_reply_method_return(m, "");
}
static int m_secondary(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    mm_sni *s = u;
    if (s->cb.secondary) s->cb.secondary(s->cb.user);
    return sd_bus_reply_method_return(m, "");
}
static int m_noop(sd_bus_message *m, void *u, sd_bus_error *e) { (void)u; (void)e; return sd_bus_reply_method_return(m, ""); }
static const sd_bus_vtable item_vt[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Category", "s", item_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Id", "s", item_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Title", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("Status", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("WindowId", "i", item_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("IconName", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("IconThemePath", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("IconPixmap", "a(iiay)", item_prop, 0, 0),
    SD_BUS_PROPERTY("OverlayIconName", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("OverlayIconPixmap", "a(iiay)", item_prop, 0, 0),
    SD_BUS_PROPERTY("AttentionIconName", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("AttentionIconPixmap", "a(iiay)", item_prop, 0, 0),
    SD_BUS_PROPERTY("AttentionMovieName", "s", item_prop, 0, 0),
    SD_BUS_PROPERTY("ToolTip", "(sa(iiay)ss)", item_prop, 0, 0),
    SD_BUS_PROPERTY("ItemIsMenu", "b", item_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Menu", "o", item_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_METHOD("ContextMenu", "ii", "", m_noop, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Activate", "ii", "", m_activate, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SecondaryActivate", "ii", "", m_secondary, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Scroll", "is", "", m_noop, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NewTitle", "", 0),
    SD_BUS_SIGNAL("NewIcon", "", 0),
    SD_BUS_SIGNAL("NewAttentionIcon", "", 0),
    SD_BUS_SIGNAL("NewOverlayIcon", "", 0),
    SD_BUS_SIGNAL("NewToolTip", "", 0),
    SD_BUS_SIGNAL("NewStatus", "s", 0),
    SD_BUS_VTABLE_END
};
static int get_items(mm_sni *s, mm_sni_item *it)
{
    int n = s->cb.menu ? s->cb.menu(s->cb.user, it, MAXITEMS) : 0;
    for (int i = 0; i < n; i++) if (it[i].separator) it[i].id = 1 + i;
    return n;
}
static void label_of(const char *in, char *out, size_t n)
{
    size_t k = 0;
    for (; *in && k + 2 < n; in++) {
        if (*in == '&') { if (in[1] == '&') { out[k++] = *++in; } else out[k++] = '_'; }
        else if (*in == '_') { out[k++] = '_'; out[k++] = '_'; }
        else out[k++] = *in;
    }
    out[k] = 0;
}
static int has_prop(char **names, const char *p)
{
    if (!names || !names[0]) return 1;
    for (int i = 0; names[i]; i++) if (!strcmp(names[i], p)) return 1;
    return 0;
}
static int append_props(sd_bus_message *m, const mm_sni_item *it, int root, char **names)
{
    int r = sd_bus_message_open_container(m, 'a', "{sv}");
    if (root) {
        if (r >= 0 && has_prop(names, "children-display")) r = sd_bus_message_append(m, "{sv}", "children-display", "s", "submenu");
    } else if (it->separator) {
        if (r >= 0 && has_prop(names, "type")) r = sd_bus_message_append(m, "{sv}", "type", "s", "separator");
    } else {
        char l[256];
        label_of(it->label, l, sizeof l);
        if (r >= 0 && has_prop(names, "label")) r = sd_bus_message_append(m, "{sv}", "label", "s", l);
        if (r >= 0 && !it->enabled && has_prop(names, "enabled")) r = sd_bus_message_append(m, "{sv}", "enabled", "b", 0);
    }
    if (r >= 0) r = sd_bus_message_close_container(m);
    return r;
}
static int m_get_layout(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    mm_sni *s = u;
    int32_t parent, depth;
    char **names = NULL;
    int r = sd_bus_message_read(m, "ii", &parent, &depth);
    if (r >= 0) r = sd_bus_message_read_strv(m, &names);
    if (r < 0) return r;
    mm_sni_item it[MAXITEMS];
    int n = get_items(s, it);
    sd_bus_message *reply;
    r = sd_bus_message_new_method_return(m, &reply);
    if (r < 0) goto out;
    r = sd_bus_message_append(reply, "u", s->revision);
    if (r >= 0) r = sd_bus_message_open_container(reply, 'r', "ia{sv}av");
    int single = -1;
    if (parent != 0) for (int i = 0; i < n; i++) if (it[i].id == parent) single = i;
    if (r >= 0) r = sd_bus_message_append(reply, "i", parent);
    if (r >= 0) r = append_props(reply, single >= 0 ? &it[single] : NULL, single < 0, names);
    if (r >= 0) r = sd_bus_message_open_container(reply, 'a', "v");
    for (int i = 0; parent == 0 && depth != 0 && r >= 0 && i < n; i++) {
        r = sd_bus_message_open_container(reply, 'v', "(ia{sv}av)");
        if (r >= 0) r = sd_bus_message_open_container(reply, 'r', "ia{sv}av");
        if (r >= 0) r = sd_bus_message_append(reply, "i", it[i].id);
        if (r >= 0) r = append_props(reply, &it[i], 0, names);
        if (r >= 0) r = sd_bus_message_append(reply, "av", 0);
        if (r >= 0) r = sd_bus_message_close_container(reply);
        if (r >= 0) r = sd_bus_message_close_container(reply);
    }
    if (r >= 0) r = sd_bus_message_close_container(reply);
    if (r >= 0) r = sd_bus_message_close_container(reply);
    if (r >= 0) r = sd_bus_send(NULL, reply, NULL);
    sd_bus_message_unref(reply);
out:
    for (int i = 0; names && names[i]; i++) free(names[i]);
    free(names);
    return r;
}
static int m_get_group(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    mm_sni *s = u;
    int32_t *ids; size_t nb;
    int r = sd_bus_message_read_array(m, 'i', (const void **)&ids, &nb);
    char **names = NULL;
    if (r >= 0) r = sd_bus_message_read_strv(m, &names);
    if (r < 0) return r;
    mm_sni_item it[MAXITEMS];
    int n = get_items(s, it);
    sd_bus_message *reply;
    r = sd_bus_message_new_method_return(m, &reply);
    if (r >= 0) r = sd_bus_message_open_container(reply, 'a', "(ia{sv})");
    for (int i = 0; r >= 0 && i < n; i++) {
        int want = nb == 0;
        for (size_t k = 0; k < nb / sizeof *ids; k++) want |= ids[k] == it[i].id;
        if (!want) continue;
        r = sd_bus_message_open_container(reply, 'r', "ia{sv}");
        if (r >= 0) r = sd_bus_message_append(reply, "i", it[i].id);
        if (r >= 0) r = append_props(reply, &it[i], 0, names);
        if (r >= 0) r = sd_bus_message_close_container(reply);
    }
    if (r >= 0) r = sd_bus_message_close_container(reply);
    if (r >= 0) r = sd_bus_send(NULL, reply, NULL);
    sd_bus_message_unref(reply);
    for (int i = 0; names && names[i]; i++) free(names[i]);
    free(names);
    return r;
}
static int m_get_property(sd_bus_message *m, void *u, sd_bus_error *e)
{
    mm_sni *s = u;
    int32_t id; const char *name;
    int r = sd_bus_message_read(m, "is", &id, &name);
    if (r < 0) return r;
    mm_sni_item it[MAXITEMS];
    int n = get_items(s, it);
    for (int i = 0; i < n; i++) {
        if (it[i].id != id) continue;
        char l[256];
        label_of(it[i].label ? it[i].label : "", l, sizeof l);
        if (!strcmp(name, "label") && !it[i].separator) return sd_bus_reply_method_return(m, "v", "s", l);
        if (!strcmp(name, "enabled")) return sd_bus_reply_method_return(m, "v", "b", it[i].enabled);
        if (!strcmp(name, "type") && it[i].separator) return sd_bus_reply_method_return(m, "v", "s", "separator");
    }
    return sd_bus_error_set(e, "com.canonical.dbusmenu.Error", "no such property");
}
static void event(mm_sni *s, int id, const char *ev)
{
    if (strcmp(ev, "clicked") || !s->cb.command) return;
    mm_sni_item it[MAXITEMS];
    int n = get_items(s, it);
    for (int i = 0; i < n; i++)
        if (it[i].id == id && !it[i].separator && it[i].enabled) { s->cb.command(s->cb.user, id); return; }
}
static int m_event(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    int32_t id; const char *ev;
    int r = sd_bus_message_read(m, "is", &id, &ev);
    if (r < 0) return r;
    char evc[32];
    snprintf(evc, sizeof evc, "%s", ev);
    r = sd_bus_reply_method_return(m, "");
    event(u, id, evc);
    return r;
}
static int m_event_group(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    int r = sd_bus_message_enter_container(m, 'a', "(isvu)");
    int ids[16], n = 0; char evs[16][32];
    while (r > 0) {
        r = sd_bus_message_enter_container(m, 'r', "isvu");
        if (r <= 0) break;
        int32_t id; const char *ev;
        if (sd_bus_message_read(m, "is", &id, &ev) >= 0 && n < 16) { ids[n] = id; snprintf(evs[n], 32, "%s", ev); n++; }
        sd_bus_message_skip(m, "vu");
        sd_bus_message_exit_container(m);
    }
    r = sd_bus_reply_method_return(m, "ai", 0);
    for (int i = 0; i < n; i++) event(u, ids[i], evs[i]);
    return r;
}
static int m_about(sd_bus_message *m, void *u, sd_bus_error *e) { (void)u; (void)e; return sd_bus_reply_method_return(m, "b", 0); }
static int m_about_group(sd_bus_message *m, void *u, sd_bus_error *e) { (void)u; (void)e; return sd_bus_reply_method_return(m, "aiai", 0, 0); }
static int menu_prop(sd_bus *bus, const char *path, const char *iface, const char *prop,
                     sd_bus_message *reply, void *u, sd_bus_error *err)
{
    (void)bus; (void)path; (void)iface; (void)u; (void)err;
    if (!strcmp(prop, "Version")) return sd_bus_message_append(reply, "u", 3);
    if (!strcmp(prop, "TextDirection")) return sd_bus_message_append(reply, "s", "ltr");
    if (!strcmp(prop, "Status")) return sd_bus_message_append(reply, "s", "normal");
    if (!strcmp(prop, "IconThemePath")) return sd_bus_message_append(reply, "as", 0);
    return -EINVAL;
}
static const sd_bus_vtable menu_vt[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Version", "u", menu_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("TextDirection", "s", menu_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Status", "s", menu_prop, 0, 0),
    SD_BUS_PROPERTY("IconThemePath", "as", menu_prop, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_METHOD("GetLayout", "iias", "u(ia{sv}av)", m_get_layout, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetGroupProperties", "aias", "a(ia{sv})", m_get_group, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetProperty", "is", "v", m_get_property, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Event", "isvu", "", m_event, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("EventGroup", "a(isvu)", "ai", m_event_group, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("AboutToShow", "i", "b", m_about, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("AboutToShowGroup", "ai", "aiai", m_about_group, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("ItemsPropertiesUpdated", "a(ia{sv})a(ias)", 0),
    SD_BUS_SIGNAL("LayoutUpdated", "ui", 0),
    SD_BUS_SIGNAL("ItemActivationRequested", "iu", 0),
    SD_BUS_VTABLE_END
};
static const char *const WATCHERS[2] = { "org.kde.StatusNotifierWatcher", "org.freedesktop.StatusNotifierWatcher" };
static void reg(mm_sni *s)
{
    sd_bus_error e = SD_BUS_ERROR_NULL;
    int r = -1;
    for (int i = 0; i < 2 && r < 0; i++) {
        sd_bus_error_free(&e);
        sd_bus_message *m = NULL;
        if (sd_bus_message_new_method_call(s->bus, &m, WATCHERS[i], "/StatusNotifierWatcher", WATCHERS[i], "RegisterStatusNotifierItem") < 0) continue;
        sd_bus_message_set_auto_start(m, 0);
        sd_bus_message_append(m, "s", s->name);
        r = sd_bus_call(s->bus, m, 5 * 1000000, &e, NULL);
        sd_bus_message_unref(m);
    }
    s->registered = r >= 0;
    if (r < 0) snprintf(g_err, sizeof g_err, "no StatusNotifierWatcher (is a tray running?): %s", e.message ? e.message : strerror(-r));
    sd_bus_error_free(&e);
}
static int on_owner(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    mm_sni *s = u;
    const char *name, *old, *nw;
    if (sd_bus_message_read(m, "sss", &name, &old, &nw) < 0) return 0;
    if (strcmp(name, WATCHERS[0]) && strcmp(name, WATCHERS[1])) return 0;
    if (nw[0]) reg(s);
    else s->registered = 0;
    return 0;
}
mm_sni *mm_sni_new(const char *id, const char *title, const uint8_t *icon, int icon_len, mm_sni_cb cb)
{
    mm_sni *s = calloc(1, sizeof *s);
    s->cb = cb;
    snprintf(s->id, sizeof s->id, "%s", id);
    snprintf(s->title, sizeof s->title, "%s", title);
    snprintf(s->tip_title, sizeof s->tip_title, "%s", title);
    if (icon && icon_len > 0) { s->icon = malloc((size_t)icon_len); memcpy(s->icon, icon, (size_t)icon_len); s->icon_len = icon_len; }
    s->revision = 1;
    int r = sd_bus_open_user(&s->bus);
    if (r < 0) { snprintf(g_err, sizeof g_err, "no D-Bus session bus: %s", strerror(-r)); free(s->icon); free(s); return NULL; }
    snprintf(s->name, sizeof s->name, "org.kde.StatusNotifierItem-%d-1", (int)getpid());
    r = sd_bus_request_name(s->bus, s->name, 0);
    if (r >= 0) r = sd_bus_add_object_vtable(s->bus, &s->item_slot, ITEM_PATH, "org.kde.StatusNotifierItem", item_vt, s);
    if (r >= 0) r = sd_bus_add_object_vtable(s->bus, &s->menu_slot, MENU_PATH, "com.canonical.dbusmenu", menu_vt, s);
    if (r >= 0) r = sd_bus_add_match(s->bus, &s->watch_slot,
                                     "type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',"
                                     "interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0namespace='org'", on_owner, s);
    if (r < 0) { snprintf(g_err, sizeof g_err, "D-Bus: %s", strerror(-r)); mm_sni_free(s); return NULL; }
    reg(s);
    return s;
}
void mm_sni_free(mm_sni *s)
{
    if (!s) return;
    sd_bus_slot_unref(s->item_slot); sd_bus_slot_unref(s->menu_slot);
    sd_bus_slot_unref(s->watch_slot); sd_bus_slot_unref(s->resp_slot);
    if (s->bus) { sd_bus_flush(s->bus); sd_bus_flush_close_unref(s->bus); }
    free(s->icon);
    free(s);
}
int mm_sni_fd(mm_sni *s) { return sd_bus_get_fd(s->bus); }
int mm_sni_events(mm_sni *s) { int e = sd_bus_get_events(s->bus); return e < 0 ? 0 : e; }
int mm_sni_registered(mm_sni *s) { return s->registered; }
int mm_sni_process(mm_sni *s)
{
    int r;
    while ((r = sd_bus_process(s->bus, NULL)) > 0) ;
    return r;
}
void mm_sni_menu_changed(mm_sni *s)
{
    s->revision++;
    sd_bus_emit_signal(s->bus, MENU_PATH, "com.canonical.dbusmenu", "LayoutUpdated", "ui", s->revision, 0);
}
void mm_sni_set_icon(mm_sni *s, const uint8_t *icon, int icon_len)
{
    if (s->icon_len == icon_len && s->icon && icon && !memcmp(s->icon, icon, (size_t)icon_len)) return;
    uint8_t *n = icon && icon_len > 0 ? malloc((size_t)icon_len) : NULL;
    if (n) memcpy(n, icon, (size_t)icon_len);
    free(s->icon);
    s->icon = n; s->icon_len = n ? icon_len : 0;
    sd_bus_emit_signal(s->bus, ITEM_PATH, "org.kde.StatusNotifierItem", "NewIcon", "");
}
static void uri_to_path(const char *uri, char *out, size_t n)
{
    if (!strncmp(uri, "file://", 7)) uri += 7;
    size_t k = 0;
    for (; *uri && k + 1 < n; uri++) {
        if (*uri == '%' && uri[1] && uri[2]) {
            char h[3] = { uri[1], uri[2], 0 };
            out[k++] = (char)strtol(h, NULL, 16);
            uri += 2;
        } else out[k++] = *uri;
    }
    out[k] = 0;
}
static int on_response(sd_bus_message *m, void *u, sd_bus_error *e)
{
    (void)e;
    mm_sni *s = u;
    uint32_t code;
    char path[4096] = "";
    if (sd_bus_message_read(m, "u", &code) >= 0 && code == 0 &&
        sd_bus_message_enter_container(m, 'a', "{sv}") > 0) {
        while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
            const char *key;
            sd_bus_message_read(m, "s", &key);
            if (!strcmp(key, "uris") && sd_bus_message_enter_container(m, 'v', "as") > 0) {
                char **uris = NULL;
                if (sd_bus_message_read_strv(m, &uris) >= 0 && uris && uris[0]) uri_to_path(uris[0], path, sizeof path);
                for (int i = 0; uris && uris[i]; i++) free(uris[i]);
                free(uris);
                sd_bus_message_exit_container(m);
            } else sd_bus_message_skip(m, "v");
            sd_bus_message_exit_container(m);
        }
    }
    void (*done)(void *, const char *) = s->fc_done;
    void *du = s->fc_user;
    s->fc_done = NULL;
    s->resp_slot = sd_bus_slot_unref(s->resp_slot);
    if (done) done(du, path[0] ? path : NULL);
    return 0;
}
int mm_sni_open_file(mm_sni *s, const char *title, const char *const *filters, int nfilters,
                     void (*done)(void *user, const char *path), void *user)
{
    if (s->fc_done) return -1;
    const char *uniq = NULL;
    sd_bus_get_unique_name(s->bus, &uniq);
    char sender[96], token[32], handle[256];
    snprintf(sender, sizeof sender, "%s", uniq ? uniq + 1 : "");
    for (char *p = sender; *p; p++) if (*p == '.') *p = '_';
    snprintf(token, sizeof token, "mmtray%d", ++s->fc_seq);
    snprintf(handle, sizeof handle, "/org/freedesktop/portal/desktop/request/%s/%s", sender, token);
    int r = sd_bus_match_signal(s->bus, &s->resp_slot, "org.freedesktop.portal.Desktop", handle,
                                "org.freedesktop.portal.Request", "Response", on_response, s);
    if (r < 0) return r;
    sd_bus_message *m = NULL, *reply = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    r = sd_bus_message_new_method_call(s->bus, &m, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                       "org.freedesktop.portal.FileChooser", "OpenFile");
    if (r >= 0) r = sd_bus_message_append(m, "ss", "", title);
    if (r >= 0) r = sd_bus_message_open_container(m, 'a', "{sv}");
    if (r >= 0) r = sd_bus_message_append(m, "{sv}", "handle_token", "s", token);
    if (r >= 0) r = sd_bus_message_append(m, "{sv}", "modal", "b", 0);
    if (r >= 0 && nfilters > 0) {
        r = sd_bus_message_open_container(m, 'e', "sv");
        if (r >= 0) r = sd_bus_message_append(m, "s", "filters");
        if (r >= 0) r = sd_bus_message_open_container(m, 'v', "a(sa(us))");
        if (r >= 0) r = sd_bus_message_open_container(m, 'a', "(sa(us))");
        for (int i = 0; r >= 0 && i < nfilters; i++) {
            const char *name = filters[i], *pat = name + strlen(name) + 1;
            r = sd_bus_message_open_container(m, 'r', "sa(us)");
            if (r >= 0) r = sd_bus_message_append(m, "s", name);
            if (r >= 0) r = sd_bus_message_open_container(m, 'a', "(us)");
            char buf[256];
            snprintf(buf, sizeof buf, "%s", pat);
            for (char *tok = strtok(buf, ";"); r >= 0 && tok; tok = strtok(NULL, ";")) r = sd_bus_message_append(m, "(us)", 0, tok);
            if (r >= 0) r = sd_bus_message_close_container(m);
            if (r >= 0) r = sd_bus_message_close_container(m);
        }
        if (r >= 0) r = sd_bus_message_close_container(m);
        if (r >= 0) r = sd_bus_message_close_container(m);
        if (r >= 0) r = sd_bus_message_close_container(m);
    }
    if (r >= 0) r = sd_bus_message_close_container(m);
    if (r >= 0) r = sd_bus_call(s->bus, m, 0, &e, &reply);
    if (r < 0) {
        snprintf(g_err, sizeof g_err, "file chooser portal: %s", e.message ? e.message : strerror(-r));
        s->resp_slot = sd_bus_slot_unref(s->resp_slot);
    } else {
        s->fc_done = done; s->fc_user = user;
    }
    sd_bus_error_free(&e);
    sd_bus_message_unref(m);
    sd_bus_message_unref(reply);
    return r < 0 ? r : 0;
}
