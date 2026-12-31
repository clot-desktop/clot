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
#include <librsvg/rsvg.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon.h>
#include <wayland-client.h>
/* The XML names an argument "namespace", which is fine in C. */
#include "layer-shell.h"
#include "notify.h"
#include "toplevels.h"
#include "tray.h"

enum { EVENT_CLOSED, EVENT_DRAW, EVENT_CLICK, EVENT_KEY, EVENT_SCROLL, EVENT_NOTE, EVENT_NOTE_GONE, EVENT_TICK,
    EVENT_WINDOWS, EVENT_HOVER, EVENT_TRAY, EVENT_MENU, EVENT_DRAG, EVENT_THEME };
#define ROW 30
#define MAX_WINDOWS 32

/* An open window, as told by the compositor. */
struct window {
    struct zwlr_foreign_toplevel_handle_v1 *handle;
    char app_id[64], title[128];
    int activated, minimized;
};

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
    uint32_t mode; /* 0 bar, 1 centered window, 2 wallpaper, 3 notifications, 4 dock,
                    * 5 panel under the bar, 6 menu under the start button */
    uint32_t reserve; /* dock only: space kept free for it */
    struct zwlr_foreign_toplevel_manager_v1 *toplevels;
    struct window windows[MAX_WINDOWS];
    unsigned window_count;
    int windows_changed, hover, hover_changed, moved;
    int held; /* the left button is down */
    uint64_t wake_at; /* monotonic ms, 0 for never */
    int clicked, menu_clicked;
    uint32_t click_x;
    time_t drawn;
    double scroll; /* accumulated wheel or touchpad movement */
    /* current frame, between bar_next() == EVENT_DRAW and bar_commit() */
    cairo_surface_t *image;
    void *pixels;
    size_t size;
    int fd;
} bar = { .scale = 1 };

/* The theme's colors. Blood names them by number, from 0x01000000 up. */
static uint32_t palette[16];
static double roundness = 1; /* of the corners, 1 being the default theme */
void bar_color(uint32_t token, uint32_t rgb) { palette[token & 15] = rgb; }
void bar_corners(uint32_t radius) { roundness = radius / 12.0; }

static void set_color(uint32_t rgb) {
    if (rgb >> 24) rgb = palette[rgb & 15];
    cairo_set_source_rgb(bar.cr, (rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0);
}

void bar_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb) {
    if (!bar.cr) return;
    set_color(rgb);
    cairo_rectangle(bar.cr, x, y, w, h);
    cairo_fill(bar.cr);
}

/* A rectangle with rounded corners; what is around them stays transparent. */
void bar_round(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t radius, uint32_t rgb) {
    if (!bar.cr) return;
    double r = radius * roundness, quarter = 1.5707963267948966;
    if (r > h / 2.0) r = h / 2.0;
    set_color(rgb);
    cairo_new_sub_path(bar.cr);
    cairo_arc(bar.cr, x + w - r, y + r, r, -quarter, 0);
    cairo_arc(bar.cr, x + w - r, y + h - r, r, 0, quarter);
    cairo_arc(bar.cr, x + r, y + h - r, r, quarter, 2 * quarter);
    cairo_arc(bar.cr, x + r, y + r, r, 2 * quarter, 3 * quarter);
    cairo_close_path(bar.cr);
    cairo_fill(bar.cr);
}

/* The mark of DESIGN.md: a C that a clot closes, drawn on a 100 x 100 box. */
void bar_seal(uint32_t x, uint32_t y, uint32_t size, uint32_t ring, uint32_t clot) {
    if (!bar.cr) return;
    cairo_save(bar.cr);
    cairo_translate(bar.cr, x, y);
    cairo_scale(bar.cr, size / 100.0, size / 100.0);
    set_color(ring);
    cairo_set_line_width(bar.cr, 18);
    cairo_set_line_cap(bar.cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_path(bar.cr);
    cairo_arc_negative(bar.cr, 48.96, 50, 34, -0.7427, 0.7427);
    cairo_stroke(bar.cr);
    set_color(clot);
    cairo_arc(bar.cr, 79, 50, 15, 0, 6.283185307179586);
    cairo_fill(bar.cr);
    cairo_restore(bar.cr);
}

#define TEXT "IBM Plex Mono, Open Mono, monospace 10"
/* For hints and the names under icons. */
#define SMALL "IBM Plex Mono, Open Mono, monospace 8.25"

/* Draws vertically centered text (if paint) and returns its width. */
static uint32_t layout_text(uint32_t x, uint32_t y, const uint8_t *s, size_t n, uint32_t rgb, int paint, const char *face) {
    /* Between frames there is nothing to paint on, but words can still be measured. */
    static cairo_t *ruler;
    if (!bar.cr && paint) return 0;
    if (!bar.cr && !ruler) {
        cairo_surface_t *dot = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
        ruler = cairo_create(dot);
        cairo_surface_destroy(dot);
    }
    PangoLayout *layout = pango_cairo_create_layout(bar.cr ? bar.cr : ruler);
    PangoFontDescription *font = pango_font_description_from_string(face);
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

uint32_t bar_text(uint32_t x, uint32_t y, const uint8_t *s, size_t n, uint32_t rgb) { return layout_text(x, y, s, n, rgb, 1, TEXT); }
uint32_t bar_text_width(const uint8_t *s, size_t n) { return layout_text(0, 0, s, n, 0, 0, TEXT); }
uint32_t bar_small(uint32_t x, uint32_t y, const uint8_t *s, size_t n, uint32_t rgb) { return layout_text(x, y, s, n, rgb, 1, SMALL); }
uint32_t bar_small_width(const uint8_t *s, size_t n) { return layout_text(0, 0, s, n, 0, 0, SMALL); }

/* Asks bar_next for an EVENT_DRAW: for what changes without a click or a key. */
void bar_redraw(void) { bar.dirty = 1; }

/* A picture over the whole surface, cut at the sides it does not fit. 0 if it cannot be read. */
uint32_t bar_picture(const uint8_t *s, size_t n) {
    char path[1024];
    int width, height;
    if (!bar.cr || n >= sizeof path) return 0;
    memcpy(path, s, n);
    path[n] = 0;
    if (!gdk_pixbuf_get_file_info(path, &width, &height) || width <= 0 || height <= 0) return 0;
    double wide = (double)bar.width * bar.scale / width, tall = (double)bar.height * bar.scale / height;
    double by = wide > tall ? wide : tall;
    GdkPixbuf *read = gdk_pixbuf_new_from_file_at_scale(path, (int)(width * by + 0.999), (int)(height * by + 0.999), FALSE, NULL);
    if (!read) return 0;
    int w = gdk_pixbuf_get_width(read), h = gdk_pixbuf_get_height(read);
    int channels = gdk_pixbuf_get_n_channels(read), stride = gdk_pixbuf_get_rowstride(read);
    const guchar *from = gdk_pixbuf_read_pixels(read);
    cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    unsigned char *to = cairo_image_surface_get_data(image);
    int across = cairo_image_surface_get_stride(image);
    for (int y = 0; y < h && to; y++) {
        uint32_t *row = (uint32_t *)(to + (size_t)y * across);
        for (int x = 0; x < w; x++) {
            const guchar *p = from + (size_t)y * stride + x * channels;
            row[x] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
        }
    }
    cairo_surface_mark_dirty(image);
    cairo_save(bar.cr);
    cairo_identity_matrix(bar.cr);
    cairo_set_source_surface(bar.cr, image, ((double)bar.width * bar.scale - w) / 2, ((double)bar.height * bar.scale - h) / 2);
    cairo_paint(bar.cr);
    cairo_restore(bar.cr);
    cairo_surface_destroy(image);
    g_object_unref(read);
    return 1;
}

/* --- the config file, watched so that changes show at once --- */
static char watched[1024];
static struct timespec watched_time;
static off_t watched_size;

static int watched_changed(void) {
    struct stat now;
    if (!watched[0]) return 0;
    if (stat(watched, &now)) memset(&now, 0, sizeof now);
    if (now.st_mtim.tv_sec == watched_time.tv_sec && now.st_mtim.tv_nsec == watched_time.tv_nsec && now.st_size == watched_size) return 0;
    watched_time = now.st_mtim;
    watched_size = now.st_size;
    return 1;
}

void bar_watch(const uint8_t *s, size_t n) {
    if (n >= sizeof watched) return;
    memcpy(watched, s, n);
    watched[n] = 0;
    watched_changed();
}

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

/* Runs a program with no shell, without waiting or leaving zombies. `args` are the program
 * and its arguments separated by NULs; `input` is written to it, so that a password never
 * shows in the process list. */
void bar_run(const uint8_t *args, size_t n, const uint8_t *input, size_t len) {
    char line[1024], *argv[16];
    int argc = 0, fds[2];
    if (!n || n >= sizeof line || pipe(fds)) return;
    memcpy(line, args, n);
    line[n] = 0;
    for (char *at = line; at < line + n && argc < 15; at += strlen(at) + 1) argv[argc++] = at;
    argv[argc] = NULL;
    /* A pipe holds far more than a password: this never blocks. */
    if (len && len < 512 && write(fds[1], input, len) < 0) perror("pipe");
    close(fds[1]);
    pid_t child = fork();
    if (child == 0) {
        if (fork() == 0) {
            setsid();
            dup2(fds[0], 0);
            execvp(argv[0], argv);
            _exit(127);
        }
        _exit(0);
    }
    close(fds[0]);
    if (child > 0) waitpid(child, NULL, 0);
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
    /* After an update the old file is gone and Linux says so in the name: run the new one. */
    static const char gone[] = " (deleted)";
    ssize_t cut = sizeof gone - 1;
    if (len > cut && !strcmp(exe + len - cut, gone)) exe[len - cut] = 0;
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
static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) { bar.pointer_x = wl_fixed_to_double(x); bar.pointer_y = wl_fixed_to_double(y); bar.hover = 1; bar.hover_changed = 1; }
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) { bar.hover = 0; bar.hover_changed = 1; }
static void pointer_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) { bar.pointer_x = wl_fixed_to_double(x); bar.pointer_y = wl_fixed_to_double(y); bar.moved = 1; }
static void pointer_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
    if (button == BTN_LEFT) bar.held = state == WL_POINTER_BUTTON_STATE_PRESSED;
    if (button == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED && bar.pointer_x >= 0) {
        bar.click_x = (uint32_t)bar.pointer_x;
        bar.click_y = bar.pointer_y > 0 ? (uint32_t)bar.pointer_y : 0;
        bar.clicked = 1;
    }
    if (button == BTN_RIGHT && state == WL_POINTER_BUTTON_STATE_PRESSED && bar.mode == 0 && bar.pointer_x >= 0) {
        bar.click_x = (uint32_t)bar.pointer_x;
        bar.menu_clicked = 1;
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

/* --- open windows --- */
static struct window *window_of(struct zwlr_foreign_toplevel_handle_v1 *handle) {
    for (unsigned i = 0; i < bar.window_count; i++)
        if (bar.windows[i].handle == handle) return &bar.windows[i];
    return NULL;
}
static void window_title(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *title) {
    struct window *w = window_of(h);
    if (w) snprintf(w->title, sizeof w->title, "%s", title);
}
static void window_app_id(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, const char *app_id) {
    struct window *w = window_of(h);
    if (w) snprintf(w->app_id, sizeof w->app_id, "%s", app_id);
}
static void window_output(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_output *o) {}
static void window_state(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct wl_array *states) {
    struct window *w = window_of(h);
    if (!w) return;
    w->activated = w->minimized = 0;
    uint32_t *state;
    wl_array_for_each(state, states) {
        if (*state == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED) w->activated = 1;
        if (*state == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED) w->minimized = 1;
    }
}
static void window_done(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) { bar.windows_changed = 1; }
static void window_closed(void *d, struct zwlr_foreign_toplevel_handle_v1 *h) {
    struct window *w = window_of(h);
    if (w) {
        unsigned after = bar.window_count - (unsigned)(w - bar.windows) - 1;
        memmove(w, w + 1, after * sizeof *w);
        bar.window_count--;
        bar.windows_changed = 1;
    }
    zwlr_foreign_toplevel_handle_v1_destroy(h);
}
static void window_parent(void *d, struct zwlr_foreign_toplevel_handle_v1 *h, struct zwlr_foreign_toplevel_handle_v1 *parent) {}
static const struct zwlr_foreign_toplevel_handle_v1_listener window_listener = {
    .title = window_title, .app_id = window_app_id, .output_enter = window_output,
    .output_leave = window_output, .state = window_state, .done = window_done,
    .closed = window_closed, .parent = window_parent,
};
static void manager_toplevel(void *d, struct zwlr_foreign_toplevel_manager_v1 *m, struct zwlr_foreign_toplevel_handle_v1 *h) {
    if (bar.window_count == MAX_WINDOWS) { zwlr_foreign_toplevel_handle_v1_destroy(h); return; }
    bar.windows[bar.window_count++] = (struct window){ .handle = h };
    zwlr_foreign_toplevel_handle_v1_add_listener(h, &window_listener, NULL);
}
static void manager_finished(void *d, struct zwlr_foreign_toplevel_manager_v1 *m) {}
static const struct zwlr_foreign_toplevel_manager_v1_listener manager_listener = { manager_toplevel, manager_finished };

uint32_t bar_window_count(void) { return bar.window_count; }

/* Copies the app's name (the last part of its id, or the title) and returns its length. */
uint32_t bar_window_name(uint32_t i, uint8_t *out, size_t n) {
    if (i >= bar.window_count) return 0;
    const struct window *w = &bar.windows[i];
    const char *dot = strrchr(w->app_id, '.');
    const char *name = dot && dot[1] ? dot + 1 : w->app_id[0] ? w->app_id : w->title;
    size_t len = strlen(name);
    if (len > n) len = n;
    while (len && (name[len] & 0xc0) == 0x80) len--; /* never cut a character in half */
    memcpy(out, name, len);
    return (uint32_t)len;
}

/* 1 focused, 2 minimized. */
uint32_t bar_window_flags(uint32_t i) {
    if (i >= bar.window_count) return 0;
    return (bar.windows[i].activated ? 1 : 0) | (bar.windows[i].minimized ? 2 : 0);
}

/* The whole app id, which names the .desktop file. */
uint32_t bar_window_id(uint32_t i, uint8_t *out, size_t n) {
    if (i >= bar.window_count) return 0;
    size_t len = strlen(bar.windows[i].app_id);
    if (len > n) len = n;
    memcpy(out, bar.windows[i].app_id, len);
    return (uint32_t)len;
}

/* --- icons --- */
#define MAX_ICONS 256
static struct { RsvgHandle *svg; cairo_surface_t *png; } icons[MAX_ICONS];
static uint32_t icon_count;

/* Loads a .svg or .png and returns its number, from 1; 0 if it is not there. */
uint32_t bar_icon_load(const uint8_t *s, size_t n) {
    char path[1024];
    if (icon_count == MAX_ICONS || n < 4 || n >= sizeof path) return 0;
    memcpy(path, s, n);
    path[n] = 0;
    if (access(path, R_OK)) return 0;
    if (!strcmp(path + n - 4, ".png")) {
        cairo_surface_t *png = cairo_image_surface_create_from_png(path);
        if (cairo_surface_status(png) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(png); return 0; }
        icons[icon_count].png = png;
    } else {
        RsvgHandle *svg = rsvg_handle_new_from_file(path, NULL);
        if (!svg) return 0;
        icons[icon_count].svg = svg;
    }
    return ++icon_count;
}

void bar_icon_draw(uint32_t id, uint32_t x, uint32_t y, uint32_t size) {
    if (!bar.cr || !id || id > icon_count) return;
    cairo_save(bar.cr);
    if (icons[id - 1].svg) {
        RsvgRectangle area = { x, y, size, size };
        rsvg_handle_render_document(icons[id - 1].svg, bar.cr, &area, NULL);
    } else {
        cairo_surface_t *png = icons[id - 1].png;
        int w = cairo_image_surface_get_width(png), h = cairo_image_surface_get_height(png);
        int side = w > h ? w : h;
        if (side > 0) {
            cairo_translate(bar.cr, x, y);
            cairo_scale(bar.cr, (double)size / side, (double)size / side);
            cairo_set_source_surface(bar.cr, png, 0, 0);
            cairo_paint(bar.cr);
        }
    }
    cairo_restore(bar.cr);
}

uint32_t bar_tray_draw(uint32_t i, uint32_t x, uint32_t y, uint32_t size) {
    return bar.cr ? tray_paint(bar.cr, i, x, y, size) : 0;
}

/* What a click on a task does: minimize the focused window, bring back any other. */
void bar_window_click(uint32_t i) {
    if (i >= bar.window_count || !bar.seat) return;
    struct window *w = &bar.windows[i];
    if (w->activated && !w->minimized) {
        zwlr_foreign_toplevel_handle_v1_set_minimized(w->handle);
    } else {
        zwlr_foreign_toplevel_handle_v1_unset_minimized(w->handle);
        zwlr_foreign_toplevel_handle_v1_activate(w->handle, bar.seat);
    }
}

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
    else if (!strcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name) && bar.mode == 4) {
        bar.toplevels = wl_registry_bind(r, name, &zwlr_foreign_toplevel_manager_v1_interface, version < 3 ? version : 3);
        zwlr_foreign_toplevel_manager_v1_add_listener(bar.toplevels, &manager_listener, NULL);
    }
}
static void registry_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = { registry_global, registry_remove };

uint64_t bar_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Asks bar_next for an EVENT_TICK at that time; 0 cancels. */
void bar_wake_at(uint64_t ms) { bar.wake_at = ms; }

static void create_surface(uint32_t mode, uint32_t width, uint32_t height) {
    bar.surface = wl_compositor_create_surface(bar.compositor);
    wl_surface_add_listener(bar.surface, &surface_listener, NULL);
    static const uint32_t layers[] = { ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_TOP, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY };
    static const char *names[] = { "clot-bar", "clot-launcher", "clot-wallpaper", "clot-notifications", "clot-dock", "clot-flyout", "clot-flyout" };
    uint32_t sides = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
        ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    bar.layer = zwlr_layer_shell_v1_get_layer_surface(bar.layer_shell, bar.surface, NULL,
        layers[mode], names[mode]);
    zwlr_layer_surface_v1_add_listener(bar.layer, &layer_listener, NULL);
    zwlr_layer_surface_v1_set_size(bar.layer, width, height);
    if (mode == 0) {
        zwlr_layer_surface_v1_set_anchor(bar.layer, sides);
        zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, height);
        /* It floats. The space kept for it includes the margin above. */
        zwlr_layer_surface_v1_set_margin(bar.layer, 8, 8, 0, 8);
    } else if (mode == 1) {
        zwlr_layer_surface_v1_set_keyboard_interactivity(bar.layer,
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    } else if (mode == 2) {
        zwlr_layer_surface_v1_set_anchor(bar.layer, sides | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
        zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, -1);
    } else if (mode == 4) {
        /* Anchored to one edge only, so it floats centered. */
        zwlr_layer_surface_v1_set_anchor(bar.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
        zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, bar.reserve);
    } else if (mode == 6) {
        /* Like a panel: it closes when something else is clicked. */
        zwlr_layer_surface_v1_set_keyboard_interactivity(bar.layer,
            ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
        zwlr_layer_surface_v1_set_anchor(bar.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
        zwlr_layer_surface_v1_set_margin(bar.layer, 8, 0, 0, 8);
    } else {
        if (mode == 5)
            zwlr_layer_surface_v1_set_keyboard_interactivity(bar.layer,
                ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
        zwlr_layer_surface_v1_set_anchor(bar.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_margin(bar.layer, 8, 8, 0, 0);
    }
    wl_surface_commit(bar.surface);

}

static void destroy_surface(void) {
    if (!bar.surface) return;
    zwlr_layer_surface_v1_destroy(bar.layer);
    wl_surface_destroy(bar.surface);
    bar.layer = NULL;
    bar.surface = NULL;
    bar.configured = 0;
}

/* The top bar only: away from the edges, or against them. */
void bar_float(uint32_t on) {
    if (bar.mode != 0 || !bar.layer) return;
    int gap = on ? 8 : 0;
    zwlr_layer_surface_v1_set_margin(bar.layer, gap, gap, 0, gap);
    wl_surface_commit(bar.surface);
}

/* Dock only: how much of the screen it keeps for itself; set before bar_resize. */
void bar_reserve(uint32_t pixels) {
    bar.reserve = pixels;
    if (bar.layer) zwlr_layer_surface_v1_set_exclusive_zone(bar.layer, pixels);
}

/* Notifications and dock: sizes the surface, and removes it when height is 0. */
void bar_resize(uint32_t width, uint32_t height) {
    if (!height) {
        destroy_surface();
        return;
    }
    if (bar.surface && width == bar.width && height == bar.height) return;
    bar.width = width;
    bar.height = height;
    bar.configured = 0; /* draw once the compositor agrees on the size */
    if (!bar.surface) {
        create_surface(bar.mode, width, height);
    } else {
        zwlr_layer_surface_v1_set_size(bar.layer, width, height);
        wl_surface_commit(bar.surface);
    }
}

/* Creates the surface. mode: 0 the top bar, 1 a centered window that grabs the keyboard,
 * 2 the wallpaper, 3 notifications, 4 the dock (3 and 4 have no surface until bar_resize).
 * Returns 0 on success. */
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
    if (mode == 3) {
        if (notify_open()) return 3;
    } else if (mode == 4) {
        if (!bar.toplevels) {
            fprintf(stderr, "the compositor does not list its windows\n");
            wl_display_disconnect(bar.display);
            return 4;
        }
    } else {
        create_surface(mode, width, height);
        if (mode == 0) tray_open();
    }
    bar.running = 1;
    return 0;
}

/* Blocks until there is something to do. (value, extra) is: (width, seconds of the day)
 * to draw (the wallpaper gets the height), (x, y) on a click, (keysym, unicode) on a key. */
uint32_t bar_next(uint32_t *value, uint32_t *extra) {
    while (bar.running) {
        /* The pieces that stay up take a changed theme at once. */
        if ((bar.mode == 0 || (bar.mode >= 2 && bar.mode <= 4)) && watched_changed()) {
            bar.dirty = 1;
            return EVENT_THEME;
        }
        if (bar.clicked) {
            bar.clicked = 0;
            bar.dirty = 1;
            *value = bar.click_x;
            *extra = bar.click_y;
            return EVENT_CLICK;
        }
        if (bar.menu_clicked) {
            bar.menu_clicked = 0;
            *value = bar.click_x;
            return EVENT_MENU;
        }
        if (bar.mode == 0) {
            int wanted = tray_wants_menu();
            if (wanted >= 0) {
                /* Its menu is shown from Blood. */
                *value = (uint32_t)wanted;
                return EVENT_TRAY;
            }
        }
        if (bar.key_head != bar.key_tail) {
            uint32_t *slot = bar.keys[bar.key_head++ % 64];
            bar.dirty = 1;
            *value = slot[0];
            *extra = slot[1];
            return EVENT_KEY;
        }
        if (bar.scroll >= 10 || bar.scroll <= -10) {
            /* Panels care about the row, the bar about the column. */
            double at = bar.mode == 5 ? bar.pointer_y : bar.pointer_x;
            *value = at > 0 ? (uint32_t)at : 0;
            *extra = bar.scroll < 0; /* 1 is up */
            bar.scroll = 0;
            bar.dirty = 1;
            return EVENT_SCROLL;
        }
        /* Only the dock is told about windows. */
        if (bar.windows_changed) {
            bar.windows_changed = 0;
            bar.dirty = 1;
            return EVENT_WINDOWS;
        }
        /* Menus follow the pointer: (x, y) of where it is now, and whether it drags. */
        if ((bar.mode == 6 || bar.mode == 5) && bar.moved) {
            bar.moved = 0;
            *value = bar.pointer_x > 0 ? (uint32_t)bar.pointer_x : 0;
            *extra = bar.pointer_y > 0 ? (uint32_t)bar.pointer_y : 0;
            return bar.held ? EVENT_DRAG : EVENT_HOVER;
        }
        if (bar.mode == 4) {
            /* The dock: whether the pointer is on it, and where along it. */
            if (bar.hover_changed || bar.moved) {
                bar.hover_changed = bar.moved = 0;
                *value = bar.hover;
                *extra = bar.pointer_x > 0 ? (uint32_t)bar.pointer_x : 0;
                return EVENT_HOVER;
            }
            if (bar.wake_at && bar_now_ms() >= bar.wake_at) {
                bar.wake_at = 0;
                bar.dirty = 1;
                return EVENT_TICK;
            }
        }
        if (bar.mode == 5 && bar.wake_at && bar_now_ms() >= bar.wake_at) {
            bar.wake_at = 0;
            bar.dirty = 1;
            return EVENT_TICK;
        }
        if (bar.mode == 3) {
            uint32_t id, timeout_ms;
            int kind = notify_pop(&id, &timeout_ms);
            if (kind != NOTE_NONE) {
                bar.dirty = 1;
                *value = id;
                *extra = timeout_ms;
                return kind == NOTE_SHOW ? EVENT_NOTE : EVENT_NOTE_GONE;
            }
            if (bar.wake_at && bar_now_ms() >= bar.wake_at) {
                bar.wake_at = 0;
                bar.dirty = 1;
                return EVENT_TICK;
            }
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
            if (bar.mode >= 3) *extra = bar.height;
            return EVENT_DRAW;
        }
        while (wl_display_prepare_read(bar.display) != 0) wl_display_dispatch_pending(bar.display);
        wl_display_flush(bar.display);
        /* poll ignores the second entry when there is no bus: its fd is -1 */
        struct pollfd pfd[3] = {
            { wl_display_get_fd(bar.display), POLLIN, 0 },
            { notify_fd(), notify_events(), 0 },
            { tray_fd(), tray_events(), 0 },
        };
        int timeout = -1;
        if (bar.mode == 0) {
            timeout = 1001 - (int)(ts.tv_nsec / 1000000);
        } else if (bar.wake_at) {
            uint64_t ms = bar_now_ms();
            timeout = bar.wake_at > ms ? (int)(bar.wake_at - ms) : 0;
        }
        if (watched[0] && (timeout < 0 || timeout > 1000)) timeout = 1000;
        if (poll(pfd, 3, timeout) > 0 && (pfd[0].revents & POLLIN)) wl_display_read_events(bar.display);
        else wl_display_cancel_read(bar.display);
        if (notify_process() < 0) break;
        if (bar.mode == 0 && tray_process()) bar.dirty = 1;
        if (wl_display_dispatch_pending(bar.display) < 0 || wl_display_get_error(bar.display)) break;
    }
    return EVENT_CLOSED;
}
