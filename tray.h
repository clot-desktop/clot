/* The system tray (StatusNotifierItem), as seen by bar.c. */
#include <stdint.h>
#include <cairo/cairo.h>

void tray_open(void);
int tray_fd(void);
short tray_events(void);
/* Handles what arrived. 1 if the bar should draw again. */
int tray_process(void);
/* The item whose menu was asked for by activating it, or -1. */
int tray_wants_menu(void);
uint32_t tray_paint(cairo_t *cr, uint32_t i, uint32_t x, uint32_t y, uint32_t size);
