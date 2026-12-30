/* Apps running in the background: they register an item with the StatusNotifierWatcher, which
 * we are unless someone on the bus already is. Where each icon goes is up to the .blood files.
 * Their menus (com.canonical.dbusmenu) are read here too. */
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include <unistd.h>
#include "tray.h"

#define WATCHER "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH "/StatusNotifierWatcher"
#define ITEM "org.kde.StatusNotifierItem"
#define MENU "com.canonical.dbusmenu"
#define MAX_ITEMS 24
#define MAX_ENTRIES 40
#define TIMEOUT_US 500000

struct item {
    char service[128], path[128], menu[128], name[128], theme[256];
    int stale, is_menu;
    cairo_surface_t *pixmap;
};

static sd_bus *bus;
static struct item items[MAX_ITEMS];
static unsigned count;
static int watching, changed, list_stale, wants_menu = -1;

static void copy(char *out, size_t size, const char *in) { snprintf(out, size, "%s", in ? in : ""); }

/* What goes into a command line later: nothing but the characters of D-Bus names and paths. */
static int plain(const char *s) {
    if (!*s) return 0;
    for (; *s; s++)
        if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.:/", *s)) return 0;
    return 1;
}

static int find(const char *service, const char *path) {
    for (unsigned i = 0; i < count; i++)
        if (!strcmp(items[i].service, service) && (!path || !strcmp(items[i].path, path))) return (int)i;
    return -1;
}

static void add(const char *service, const char *path) {
    if (count == MAX_ITEMS || !plain(service) || !plain(path) || find(service, path) >= 0) return;
    struct item *it = &items[count++];
    memset(it, 0, sizeof *it);
    copy(it->service, sizeof it->service, service);
    copy(it->path, sizeof it->path, path);
    it->stale = changed = 1;
}

static void drop(unsigned i) {
    if (watching) {
        char id[260];
        snprintf(id, sizeof id, "%s%s", items[i].service, items[i].path);
        sd_bus_emit_signal(bus, WATCHER_PATH, WATCHER, "StatusNotifierItemUnregistered", "s", id);
    }
    if (items[i].pixmap) cairo_surface_destroy(items[i].pixmap);
    memmove(&items[i], &items[i + 1], (--count - i) * sizeof items[0]);
    changed = 1;
}

/* "name/path", "name" or, from the app itself, "/path". */
static void add_id(const char *id, const char *sender) {
    if (id[0] == '/') { add(sender, id); return; }
    const char *slash = strchr(id, '/');
    if (!slash) { add(id, "/StatusNotifierItem"); return; }
    char service[128];
    snprintf(service, sizeof service, "%.*s", (int)(slash - id), id);
    add(service, slash);
}

static int method_register(sd_bus_message *m, void *data, sd_bus_error *error) {
    const char *id;
    int r = sd_bus_message_read(m, "s", &id);
    if (r < 0) return r;
    unsigned before = count;
    /* Read it later: the app is still waiting for this answer and could not reply to us. */
    add_id(id, sd_bus_message_get_sender(m));
    if (count > before) {
        char full[260];
        snprintf(full, sizeof full, "%s%s", items[before].service, items[before].path);
        sd_bus_emit_signal(bus, WATCHER_PATH, WATCHER, "StatusNotifierItemRegistered", "s", full);
    }
    return sd_bus_reply_method_return(m, "");
}

static int method_host(sd_bus_message *m, void *data, sd_bus_error *error) { return sd_bus_reply_method_return(m, ""); }

static int property_items(sd_bus *b, const char *path, const char *iface, const char *name, sd_bus_message *reply,
                          void *data, sd_bus_error *error) {
    int r = sd_bus_message_open_container(reply, 'a', "s");
    for (unsigned i = 0; r >= 0 && i < count; i++) {
        char id[260];
        snprintf(id, sizeof id, "%s%s", items[i].service, items[i].path);
        r = sd_bus_message_append(reply, "s", id);
    }
    return r < 0 ? r : sd_bus_message_close_container(reply);
}

static int property_host(sd_bus *b, const char *path, const char *iface, const char *name, sd_bus_message *reply,
                         void *data, sd_bus_error *error) {
    return sd_bus_message_append(reply, "b", 1);
}

static int property_version(sd_bus *b, const char *path, const char *iface, const char *name, sd_bus_message *reply,
                            void *data, sd_bus_error *error) {
    return sd_bus_message_append(reply, "i", 0);
}

static const sd_bus_vtable vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("RegisterStatusNotifierItem", "s", "", method_register, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RegisterStatusNotifierHost", "s", "", method_host, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("RegisteredStatusNotifierItems", "as", property_items, 0, 0),
    SD_BUS_PROPERTY("IsStatusNotifierHostRegistered", "b", property_host, 0, 0),
    SD_BUS_PROPERTY("ProtocolVersion", "i", property_version, 0, 0),
    SD_BUS_SIGNAL("StatusNotifierItemRegistered", "s", 0),
    SD_BUS_SIGNAL("StatusNotifierItemUnregistered", "s", 0),
    SD_BUS_SIGNAL("StatusNotifierHostRegistered", "", 0),
    SD_BUS_VTABLE_END,
};

/* An app left the bus. */
static int owner_changed(sd_bus_message *m, void *data, sd_bus_error *error) {
    const char *name, *old, *new;
    if (sd_bus_message_read(m, "sss", &name, &old, &new) < 0 || *new) return 0;
    for (int i; (i = find(name, NULL)) >= 0;) drop((unsigned)i);
    return 0;
}

static int item_signal(sd_bus_message *m, void *data, sd_bus_error *error) {
    const char *path = sd_bus_message_get_path(m);
    /* The signal comes from the unique name, the item may be known by another: reread by path. */
    for (unsigned i = 0; path && i < count; i++)
        if (!strcmp(items[i].path, path)) items[i].stale = changed = 1;
    return 0;
}

static int list_changed(sd_bus_message *m, void *data, sd_bus_error *error) {
    list_stale = 1;
    return 0;
}

static void read_list(void) {
    char **ids = NULL;
    list_stale = 0;
    if (sd_bus_get_property_strv(bus, WATCHER, WATCHER_PATH, WATCHER, "RegisteredStatusNotifierItems", NULL, &ids) < 0) return;
    while (count) drop(count - 1);
    for (char **id = ids; id && *id; id++) { add_id(*id, ""); free(*id); }
    free(ids);
    changed = 1;
}

static void get_string(const struct item *it, const char *property, char type, char *out, size_t size) {
    sd_bus_message *reply = NULL;
    const char *value = "";
    char t[2] = { type, 0 };
    out[0] = 0;
    if (sd_bus_get_property(bus, it->service, it->path, ITEM, property, NULL, &reply, t) >= 0 &&
        sd_bus_message_read_basic(reply, type, &value) >= 0)
        copy(out, size, value);
    sd_bus_message_unref(reply);
}

/* IconPixmap: the smallest one that is big enough, else the biggest. */
static void get_pixmap(struct item *it) {
    sd_bus_message *reply = NULL;
    if (it->pixmap) cairo_surface_destroy(it->pixmap);
    it->pixmap = NULL;
    if (sd_bus_get_property(bus, it->service, it->path, ITEM, "IconPixmap", NULL, &reply, "a(iiay)") < 0 ||
        sd_bus_message_enter_container(reply, 'a', "(iiay)") < 0) { sd_bus_message_unref(reply); return; }
    int best = 0;
    while (sd_bus_message_enter_container(reply, 'r', "iiay") > 0) {
        int w, h;
        const void *bytes;
        size_t n;
        if (sd_bus_message_read(reply, "ii", &w, &h) < 0 || sd_bus_message_read_array(reply, 'y', &bytes, &n) < 0) break;
        sd_bus_message_exit_container(reply);
        if (w <= 0 || h <= 0 || w > 512 || h > 512 || n < (size_t)w * h * 4) continue;
        if (best && !(best < 18 ? w > best : w >= 18 && w < best)) continue;
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); continue; }
        unsigned char *out = cairo_image_surface_get_data(s);
        int stride = cairo_image_surface_get_stride(s);
        const unsigned char *in = bytes; /* ARGB, most significant first, not premultiplied */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++, in += 4) {
                uint32_t a = in[0], r = in[1] * a / 255, g = in[2] * a / 255, b = in[3] * a / 255;
                ((uint32_t *)(out + y * stride))[x] = a << 24 | r << 16 | g << 8 | b;
            }
        cairo_surface_mark_dirty(s);
        if (it->pixmap) cairo_surface_destroy(it->pixmap);
        it->pixmap = s;
        best = w;
    }
    sd_bus_message_unref(reply);
}

static void read_item(struct item *it) {
    it->stale = 0;
    get_string(it, "IconName", 's', it->name, sizeof it->name);
    get_string(it, "IconThemePath", 's', it->theme, sizeof it->theme);
    get_string(it, "Menu", 'o', it->menu, sizeof it->menu);
    int is_menu = 0;
    sd_bus_get_property_trivial(bus, it->service, it->path, ITEM, "ItemIsMenu", NULL, 'b', &is_menu);
    it->is_menu = is_menu;
    get_pixmap(it);
}

static int open_bus(void) {
    if (bus) return 1;
    if (sd_bus_open_user(&bus) < 0) return 0;
    sd_bus_set_method_call_timeout(bus, TIMEOUT_US);
    return 1;
}

void tray_open(void) {
    if (!open_bus()) return;
    sd_bus_add_object_vtable(bus, NULL, WATCHER_PATH, WATCHER, vtable, NULL);
    watching = sd_bus_request_name(bus, WATCHER, 0) >= 0;
    sd_bus_match_signal(bus, NULL, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                        "NameOwnerChanged", owner_changed, NULL);
    sd_bus_add_match(bus, NULL, "type='signal',interface='" ITEM "'", item_signal, NULL);
    if (!watching) {
        sd_bus_match_signal(bus, NULL, WATCHER, WATCHER_PATH, WATCHER, NULL, list_changed, NULL);
        char host[64];
        snprintf(host, sizeof host, "org.kde.StatusNotifierHost-%d", getpid());
        sd_bus_request_name(bus, host, 0);
        sd_bus_call_method(bus, WATCHER, WATCHER_PATH, WATCHER, "RegisterStatusNotifierHost", NULL, NULL, "s", host);
        list_stale = 1;
    }
}

int tray_fd(void) { return bus ? sd_bus_get_fd(bus) : -1; }
short tray_events(void) { return bus ? sd_bus_get_events(bus) : 0; }

int tray_process(void) {
    while (bus && sd_bus_process(bus, NULL) > 0) {}
    if (list_stale) read_list();
    for (unsigned i = 0; i < count; i++)
        if (items[i].stale) read_item(&items[i]);
    int r = changed;
    changed = 0;
    return r;
}

int tray_wants_menu(void) {
    int i = wants_menu;
    wants_menu = -1;
    return i;
}

/* --- what Blood asks --- */
static uint32_t give(const char *text, uint8_t *out, size_t size) {
    size_t n = strlen(text);
    if (n > size) return 0;
    memcpy(out, text, n);
    return (uint32_t)n;
}

uint32_t bar_tray_count(void) { return count; }

/* field: 0 icon name, 1 icon theme path, 2 bus name, 3 menu path. */
uint32_t bar_tray_text(uint32_t i, uint32_t field, uint8_t *out, size_t size) {
    if (i >= count) return 0;
    const char *text = field == 0 ? items[i].name : field == 1 ? items[i].theme : field == 2 ? items[i].service : items[i].menu;
    if (field >= 2 && !plain(text)) return 0;
    return give(text, out, size);
}

static int activated(sd_bus_message *m, void *data, sd_bus_error *error) {
    /* Many apps only have a menu: show it instead. */
    if (sd_bus_message_is_method_error(m, NULL)) wants_menu = (int)(intptr_t)data;
    return 0;
}

/* A left click. 1 if the app only has a menu, to be shown now. */
uint32_t bar_tray_activate(uint32_t i) {
    if (i >= count) return 0;
    if (items[i].is_menu) return 1;
    sd_bus_call_method_async(bus, NULL, items[i].service, items[i].path, ITEM, "Activate", activated,
                             (void *)(intptr_t)i, "ii", 0, 0);
    return 0;
}

/* --- menus --- */
static struct { int32_t id; char label[128]; } entries[MAX_ENTRIES];
static unsigned entry_count;

/* One (ia{sv}av) node and what hangs from it. */
static void read_node(sd_bus_message *m, const char *parent, int depth) {
    int32_t id;
    if (sd_bus_message_enter_container(m, 'r', "ia{sv}av") <= 0 || sd_bus_message_read(m, "i", &id) < 0) return;
    char label[64] = "";
    int hidden = 0, separator = 0;
    sd_bus_message_enter_container(m, 'a', "{sv}");
    while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
        const char *key, *text;
        int flag;
        sd_bus_message_read(m, "s", &key);
        if (!strcmp(key, "label") && sd_bus_message_read(m, "v", "s", &text) >= 0) {
            size_t n = 0;
            for (; *text && n + 1 < sizeof label; text++)
                if (*text != '_') label[n++] = *text == '\n' ? ' ' : *text; /* _ marks a mnemonic */
            while (n && (*text & 0xc0) == 0x80 && (label[n - 1] & 0x80)) n--;
            label[n] = 0;
        } else if ((!strcmp(key, "visible") || !strcmp(key, "enabled")) && sd_bus_message_read(m, "v", "b", &flag) >= 0) {
            if (!flag) hidden = 1;
        } else if (!strcmp(key, "type") && sd_bus_message_read(m, "v", "s", &text) >= 0) {
            separator = !strcmp(text, "separator");
        } else {
            sd_bus_message_skip(m, "v");
        }
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    char full[128];
    snprintf(full, sizeof full, "%s%s%s", parent, *parent && *label ? ": " : "", label);
    int children = 0;
    sd_bus_message_enter_container(m, 'a', "v");
    while (sd_bus_message_enter_container(m, 'v', "(ia{sv}av)") > 0) {
        if (!hidden && depth < 3) { read_node(m, full, depth + 1); children++; }
        else sd_bus_message_skip(m, "(ia{sv}av)");
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    sd_bus_message_exit_container(m);
    if (depth && !children && !hidden && !separator && *label && entry_count < MAX_ENTRIES) {
        entries[entry_count].id = id;
        copy(entries[entry_count].label, sizeof entries[0].label, full);
        entry_count++;
    }
}

/* Reads the menu at `path` of `service`. How many entries it has. */
uint32_t bar_menu_load(const uint8_t *service, size_t sn, const uint8_t *path, size_t pn) {
    char s[128], p[128];
    snprintf(s, sizeof s, "%.*s", (int)sn, (const char *)service);
    snprintf(p, sizeof p, "%.*s", (int)pn, (const char *)path);
    entry_count = 0;
    if (!open_bus()) return 0;
    /* Some apps fill the menu only when told it is about to show. */
    sd_bus_call_method(bus, s, p, MENU, "AboutToShow", NULL, NULL, "i", 0);
    sd_bus_message *reply = NULL;
    uint32_t revision;
    if (sd_bus_call_method(bus, s, p, MENU, "GetLayout", NULL, &reply, "iias", 0, -1, 0) >= 0 &&
        sd_bus_message_read(reply, "u", &revision) >= 0)
        read_node(reply, "", 0);
    sd_bus_message_unref(reply);
    return entry_count;
}

uint32_t bar_menu_id(uint32_t i) { return i < entry_count ? (uint32_t)entries[i].id : 0; }
uint32_t bar_menu_label(uint32_t i, uint8_t *out, size_t size) { return i < entry_count ? give(entries[i].label, out, size) : 0; }

/* Draws the icon the app sent as pixels, if it did. */
uint32_t tray_paint(cairo_t *cr, uint32_t i, uint32_t x, uint32_t y, uint32_t size) {
    if (i >= count || !items[i].pixmap) return 0;
    int w = cairo_image_surface_get_width(items[i].pixmap), h = cairo_image_surface_get_height(items[i].pixmap);
    int side = w > h ? w : h;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, (double)size / side, (double)size / side);
    cairo_set_source_surface(cr, items[i].pixmap, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    return 1;
}
