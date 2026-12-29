/* Wayland + cairo plumbing. What is drawn and what input does is decided in the .blood files. */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include <pango/pangocairo.h>
#include <xkbcommon/xkbcommon.h>
#include <wayland-client.h>
/* The XML names an argument "namespace", which is fine in C. */
#include "layer-shell.h"

enum { EVENT_CLOSED, EVENT_DRAW, EVENT_CLICK, EVENT_KEY, EVENT_SCROLL };
#define ROW 30

static struct {
    struct wl_display *display;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer;
    cairo_t *cr; /* only valid while drawing */
    uint32_t width, height;
    int32_t scale;
    double pointer_x, pointer_y;
    struct wl_keyboard *keyboard;
    struct xkb_context *xkb;
    struct xkb_keymap *keymap;
    struct xkb_state *xkb_state;
    uint32_t click_y;
    /* pending keys: keysym and unicode code point */
    uint32_t keys[64][2];
    unsigned key_head, key_tail;
    int running, dirty, configured;
    uint32_t mode; /* 0 bar, 1 centered window, 2 wallpaper */
    int clicked;
    uint32_t click_x;
    time_t drawn;
    double scroll; /* accumulated wheel or touchpad movement */
    /* current frame, between bar_next() == EVENT_DRAW and bar_commit() */
    cairo_surface_t *image;
    void *pixels;
    size_t size;
    int fd;
} bar = { .scale = 1 };

static void set_color(uint32_t rgb) {
    cairo_set_source_rgb(bar.cr, (rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0);
}

void bar_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb) {
    if (!bar.cr) return;
    set_color(rgb);
    cairo_rectangle(bar.cr, x, y, w, h);
    cairo_fill(bar.cr);
}

/* Draws vertically centered text (if paint) and returns its width. */
static uint32_t layout_text(uint32_t x, uint32_t y, const uint8_t *s, size_t n, uint32_t rgb, int paint) {
    if (!bar.cr) return 0;
    PangoLayout *layout = pango_cairo_create_layout(bar.cr);
    PangoFontDescription *font = pango_font_description_from_string("IBM Plex Mono, Open Mono, monospace 10");
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, (const char *)s, (int)n);
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (paint) {
        set_color(rgb);
        cairo_move_to(bar.cr, x, y + (ROW - h) / 2);
        pango_cairo_show_layout(bar.cr, layout);
    }
    pango_font_description_free(font);
    g_object_unref(layout);
    return (uint32_t)w;
}

uint32_t bar_text(uint32_t x, uint32_t y, const uint8_t *s, size_t n, uint32_t rgb) { return layout_text(x, y, s, n, rgb, 1); }
uint32_t bar_text_width(const uint8_t *s, size_t n) { return layout_text(0, 0, s, n, 0, 0); }

/* Runs a command without leaving zombies. */
void bar_spawn(const uint8_t *s, size_t n) {
    char *cmd = strndup((const char *)s, n);
    if (!cmd) return;
    pid_t child = fork();
    if (child == 0) {
        if (fork() == 0) {
            setsid();
            execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (child > 0) waitpid(child, NULL, 0);
    free(cmd);
}

static void buffer_release(void *data, struct wl_buffer *buffer) { wl_buffer_destroy(buffer); }
static const struct wl_buffer_listener buffer_listener = { buffer_release };

static int begin_frame(void) {
    int w = bar.width * bar.scale, h = bar.height * bar.scale, stride = w * 4;
    bar.size = (size_t)stride * h;
    bar.fd = memfd_create("clot", MFD_CLOEXEC);
    if (bar.fd < 0 || ftruncate(bar.fd, bar.size) < 0) { perror("shm"); return 0; }
    bar.pixels = mmap(NULL, bar.size, PROT_READ | PROT_WRITE, MAP_SHARED, bar.fd, 0);
    if (bar.pixels == MAP_FAILED) { perror("mmap"); close(bar.fd); return 0; }
    bar.image = cairo_image_surface_create_for_data(bar.pixels, CAIRO_FORMAT_ARGB32, w, h, stride);
    bar.cr = cairo_create(bar.image);
    cairo_scale(bar.cr, bar.scale, bar.scale);
    return 1;
}

/* Runs this same program again with an argument. */
void bar_spawn_self(const uint8_t *s, size_t n) {
    char exe[4096], cmd[4400];
    ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (len < 0) return;
    exe[len] = 0;
    int out = snprintf(cmd, sizeof cmd, "'%s' %.*s", exe, (int)n, (const char *)s);
    if (out > 0 && out < (int)sizeof cmd) bar_spawn((const uint8_t *)cmd, out);
}

void bar_close(void) { bar.running = 0; }

/* Sends what was drawn since the last EVENT_DRAW to the compositor. */
void bar_commit(void) {
    if (!bar.cr) return;
    int w = bar.width * bar.scale, h = bar.height * bar.scale;
    cairo_destroy(bar.cr);
    bar.cr = NULL;
    const char *snapshot = getenv("BAR_SNAPSHOT"); /* to check the output without looking at the screen */
    if (snapshot) cairo_surface_write_to_png(bar.image, snapshot);
    cairo_surface_destroy(bar.image);

    struct wl_shm_pool *pool = wl_shm_create_pool(bar.shm, bar.fd, bar.size);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    wl_buffer_add_listener(buffer, &buffer_listener, NULL);
    munmap(bar.pixels, bar.size);
    close(bar.fd);
    wl_surface_set_buffer_scale(bar.surface, bar.scale);
    wl_surface_attach(bar.surface, buffer, 0, 0);
    wl_surface_damage_buffer(bar.surface, 0, 0, w, h);
    wl_surface_commit(bar.surface);
}

/* --- events --- */
static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) { bar.pointer_x = wl_fixed_to_double(x); bar.pointer_y = wl_fixed_to_double(y); }
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {}
static void pointer_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) { bar.pointer_x = wl_fixed_to_double(x); bar.pointer_y = wl_fixed_to_double(y); }
static void pointer_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
    if (button == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED && bar.pointer_x >= 0) {
        bar.click_x = (uint32_t)bar.pointer_x;
        bar.click_y = bar.pointer_y > 0 ? (uint32_t)bar.pointer_y : 0;
        bar.clicked = 1;
    }
}
static void pointer_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value) {
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) bar.scroll += wl_fixed_to_double(value);
}
/* The seat is bound at version 1, so later events never arrive. */
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter, .leave = pointer_leave, .motion = pointer_motion,
    .button = pointer_button, .axis = pointer_axis,
};

static void key_keymap(void *d, struct wl_keyboard *k, uint32_t format, int32_t fd, uint32_t size) {
    char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;
    xkb_state_unref(bar.xkb_state);
    xkb_keymap_unref(bar.keymap);
    if (!bar.xkb) bar.xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    bar.keymap = xkb_keymap_new_from_string(bar.xkb, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    bar.xkb_state = bar.keymap ? xkb_state_new(bar.keymap) : NULL;
    munmap(map, size);
}
static void key_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {}
static void key_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) {}
static void key_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    if (!bar.xkb_state || state != WL_KEYBOARD_KEY_STATE_PRESSED || bar.key_tail - bar.key_head >= 64) return;
    uint32_t *slot = bar.keys[bar.key_tail++ % 64];
    slot[0] = xkb_state_key_get_one_sym(bar.xkb_state, key + 8);
    slot[1] = xkb_state_key_get_utf32(bar.xkb_state, key + 8);
}
static void key_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    if (bar.xkb_state) xkb_state_update_mask(bar.xkb_state, depressed, latched, locked, 0, 0, group);
}
static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = key_keymap, .enter = key_enter, .leave = key_leave, .key = key_key, .modifiers = key_modifiers,
};

static void seat_capabilities(void *d, struct wl_seat *seat, uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !bar.pointer) {
        bar.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(bar.pointer, &pointer_listener, NULL);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !bar.keyboard) {
        bar.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(bar.keyboard, &keyboard_listener, NULL);
    }
}
static const struct wl_seat_listener seat_listener = { .capabilities = seat_capabilities };

static void surface_enter(void *d, struct wl_surface *s, struct wl_output *o) {}
static void surface_leave(void *d, struct wl_surface *s, struct wl_output *o) {}
static void surface_scale(void *d, struct wl_surface *s, int32_t factor) { bar.scale = factor; bar.dirty = 1; }
static void surface_transform(void *d, struct wl_surface *s, uint32_t transform) {}
static const struct wl_surface_listener surface_listener = {
    .enter = surface_enter, .leave = surface_leave,
    .preferred_buffer_scale = surface_scale, .preferred_buffer_transform = surface_transform,
};

static void layer_configure(void *d, struct zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if (w) bar.width = w;
    if (h) bar.height = h;
    bar.configured = 1;
    bar.dirty = 1;
}
static void layer_closed(void *d, struct zwlr_layer_surface_v1 *layer) { bar.running = 0; }
static const struct zwlr_layer_surface_v1_listener layer_listener = { layer_configure, layer_closed };

static void registry_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version) {
    if (!strcmp(iface, wl_compositor_interface.name))
        bar.compositor = wl_registry_bind(r, name, &wl_compositor_interface, version < 6 ? version : 6);
    else if (!strcmp(iface, wl_shm_interface.name))
        bar.shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name) && !bar.seat) {
        bar.seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
        wl_seat_add_listener(bar.seat, &seat_listener, NULL);
    } else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
        bar.layer_shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 1);
}
static void registry_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = { registry_global, registry_remove };

/* Creates the surface. mode: 0 the top bar, 1 a centered window that grabs the keyboard,
 * 2 the wallpaper. Returns 0 on success. */
int32_t bar_open(uint32_t mode, uint32_t width, uint32_t height) {
    bar.mode = mode;
    bar.width = width;
    bar.height = height;
    bar.display = wl_display_connect(NULL);
    if (!bar.display) { fprintf(stderr, "no Wayland session\n"); return 1; }
    struct wl_registry *registry = wl_display_get_registry(bar.display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    wl_display_roundtrip(bar.display);
    if (!bar.compositor || !bar.shm || !bar.layer_shell) {
        fprintf(stderr, "the compositor does not support wlr-layer-shell\n");
        wl_display_disconnect(bar.display);
        return 2;
    }
    bar.surface = wl_compositor_create_surface(bar.compositor);
    wl_surface_add_listener(bar.surface, &surface_listener, NULL);
    static const uint32_t layers[] = { ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND };
    static const char *names[] = { "clot-barra", "clot-launcher", "clot-fondo" };
    uint32_t sides = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    bar.layer = zwlr_layer_shell_v1_get_layer_surface(bar.layer_shell, bar.surface, NULL,
        layers[mode % 3], names[mode % 3]);
    zwlr_layer_surface_v1_add_listener(bar.layer, &layer_listener, NULL);
    zwlr_layer_surface_v1_set_size(bar.layer, width, height);
    if (mode == 0) {
        zwlr_layer_surface_v1_set_anchor(bar.layer, sides);
        zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, height);
    } else if (mode == 1) {
        zwlr_layer_surface_v1_set_keyboard_interactivity(bar.layer,
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    } else {
        zwlr_layer_surface_v1_set_anchor(bar.layer, sides | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
        zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, -1);
    }
    wl_surface_commit(bar.surface);

    bar.running = 1;
    return 0;
}

/* Blocks until there is something to do. (value, extra) is: (width, seconds of the day)
 * to draw (the wallpaper gets the height), (x, y) on a click, (keysym, unicode) on a key. */
uint32_t bar_next(uint32_t *value, uint32_t *extra) {
    while (bar.running) {
        if (bar.clicked) {
            bar.clicked = 0;
            bar.dirty = 1;
            *value = bar.click_x;
            *extra = bar.click_y;
            return EVENT_CLICK;
        }
        if (bar.key_head != bar.key_tail) {
            uint32_t *slot = bar.keys[bar.key_head++ % 64];
            bar.dirty = 1;
            *value = slot[0];
            *extra = slot[1];
            return EVENT_KEY;
        }
        if (bar.scroll >= 10 || bar.scroll <= -10) {
            *value = bar.pointer_x > 0 ? (uint32_t)bar.pointer_x : 0;
            *extra = bar.scroll < 0; /* 1 is up */
            bar.scroll = 0;
            bar.dirty = 1;
            return EVENT_SCROLL;
        }
        /* Only the bar shows the time, so only the bar wakes up on its own. */
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        time_t now = ts.tv_sec;
        if (bar.configured && (bar.dirty || (bar.mode == 0 && now != bar.drawn))) {
            struct tm tm;
            localtime_r(&now, &tm);
            bar.dirty = 0;
            bar.drawn = now;
            if (!begin_frame()) break;
            *value = bar.width;
            *extra = bar.mode == 2 ? bar.height : (uint32_t)(tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec);
            return EVENT_DRAW;
        }
        while (wl_display_prepare_read(bar.display) != 0) wl_display_dispatch_pending(bar.display);
        wl_display_flush(bar.display);
        struct pollfd pfd = { wl_display_get_fd(bar.display), POLLIN, 0 };
        if (poll(&pfd, 1, bar.mode == 0 ? 1001 - (int)(ts.tv_nsec / 1000000) : -1) > 0) wl_display_read_events(bar.display);
        else wl_display_cancel_read(bar.display);
        if (wl_display_dispatch_pending(bar.display) < 0 || wl_display_get_error(bar.display)) break;
    }
    return EVENT_CLOSED;
}
