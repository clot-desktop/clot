/* D-Bus side of the notifications. Which ones are shown, and for how long, is up to notify.blood. */
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include "notify.h"

#define PATH "/org/freedesktop/Notifications"
#define NAME "org.freedesktop.Notifications"
#define QUEUE 32

struct note { int kind; uint32_t id, timeout_ms; char summary[256], body[1024]; };

static sd_bus *bus;
static struct note queue[QUEUE], current;
static unsigned head, tail;
static uint32_t last_id;

/* Copies one line of text, without cutting a UTF-8 character in half. */
static void copy_line(char *out, size_t size, const char *in) {
    size_t n = strnlen(in, size - 1);
    if (in[n]) while (n > 0 && ((unsigned char)in[n] & 0xc0) == 0x80) n--;
    for (size_t i = 0; i < n; i++) out[i] = in[i] == '\n' || in[i] == '\t' ? ' ' : in[i];
    out[n] = 0;
}

static struct note *push(int kind, uint32_t id) {
    if (tail - head >= QUEUE) head++; /* a flood drops the oldest */
    struct note *n = &queue[tail++ % QUEUE];
    memset(n, 0, sizeof *n);
    n->kind = kind;
    n->id = id;
    return n;
}

static int method_notify(sd_bus_message *m, void *data, sd_bus_error *error) {
    const char *app, *icon, *summary, *body;
    uint32_t replaces;
    int32_t timeout;
    int r = sd_bus_message_read(m, "susss", &app, &replaces, &icon, &summary, &body);
    if (r >= 0) r = sd_bus_message_skip(m, "as");
    if (r >= 0) r = sd_bus_message_skip(m, "a{sv}");
    if (r >= 0) r = sd_bus_message_read(m, "i", &timeout);
    if (r < 0) return r;
    uint32_t id = replaces ? replaces : ++last_id;
    struct note *n = push(NOTE_SHOW, id);
    n->timeout_ms = timeout < 0 ? 5000 : (uint32_t)timeout; /* 0 never expires */
    copy_line(n->summary, sizeof n->summary, summary);
    copy_line(n->body, sizeof n->body, body);
    return sd_bus_reply_method_return(m, "u", id);
}

static int method_close(sd_bus_message *m, void *data, sd_bus_error *error) {
    uint32_t id;
    int r = sd_bus_message_read(m, "u", &id);
    if (r < 0) return r;
    push(NOTE_CLOSE, id);
    return sd_bus_reply_method_return(m, "");
}

static int method_capabilities(sd_bus_message *m, void *data, sd_bus_error *error) {
    return sd_bus_reply_method_return(m, "as", 1, "body");
}

static int method_information(sd_bus_message *m, void *data, sd_bus_error *error) {
    return sd_bus_reply_method_return(m, "ssss", "clot", "clot", "0.1", "1.2");
}

static const sd_bus_vtable vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", method_notify, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("CloseNotification", "u", "", method_close, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetCapabilities", "", "as", method_capabilities, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetServerInformation", "", "ssss", method_information, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
    SD_BUS_VTABLE_END,
};

int notify_open(void) {
    int r = sd_bus_open_user(&bus);
    if (r >= 0) r = sd_bus_add_object_vtable(bus, NULL, PATH, NAME, vtable, NULL);
    if (r >= 0) r = sd_bus_request_name(bus, NAME, 0);
    if (r < 0) {
        fprintf(stderr, "cannot serve notifications (is another daemon running?): %s\n", strerror(-r));
        return 1;
    }
    return 0;
}

int notify_fd(void) { return bus ? sd_bus_get_fd(bus) : -1; }
short notify_events(void) { return bus ? sd_bus_get_events(bus) : 0; }

int notify_process(void) {
    int r = 0;
    while (bus && (r = sd_bus_process(bus, NULL)) > 0) {}
    return r;
}

int notify_pop(uint32_t *id, uint32_t *timeout_ms) {
    if (head == tail) return NOTE_NONE;
    current = queue[head++ % QUEUE];
    *id = current.id;
    *timeout_ms = current.timeout_ms;
    return current.kind;
}

/* field: 0 summary, 1 body. Returns the bytes written to out. */
uint32_t bar_note_text(uint32_t field, uint8_t *out, size_t size) {
    const char *text = field ? current.body : current.summary;
    size_t n = strlen(text);
    if (n > size) return 0;
    memcpy(out, text, n);
    return (uint32_t)n;
}

/* reason: 1 expired, 2 dismissed by the user, 3 closed by the sender. */
void bar_note_closed(uint32_t id, uint32_t reason) {
    if (bus) sd_bus_emit_signal(bus, PATH, NAME, "NotificationClosed", "uu", id, reason);
}
