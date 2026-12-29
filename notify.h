/* The org.freedesktop.Notifications service, as seen by bar.c. */
#include <stddef.h>
#include <stdint.h>

enum { NOTE_NONE, NOTE_SHOW, NOTE_CLOSE };

int notify_open(void);
int notify_fd(void);
short notify_events(void);
int notify_process(void);
/* Takes the next pending request. For NOTE_SHOW, the text is then readable with bar_note_text. */
int notify_pop(uint32_t *id, uint32_t *timeout_ms);
