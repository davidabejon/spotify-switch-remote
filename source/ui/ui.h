/* The renderer's life cycle and the frame. Main thread only.
 *
 * The canvas is two columns (docs/STYLES.md 4.2): the ficha (GFX_TOP) on the
 * left and the panel (GFX_BOTTOM) on the right, over one background. */
#ifndef UI_H
#define UI_H

#include <3ds.h>
#include <citro2d.h>

#include <stdbool.h>

/* Colours, sizes and timings: theme.h (docs/STYLES.md). */
#include "layout.h"
#include "theme.h"

bool ui_init(void);
void ui_exit(void);

/* One frame: ui_begin, then ui_scene for each column drawn into, then
 * ui_end, which presents and paces the loop. */
void ui_begin(void);
void ui_scene(gfxScreen_t screen);
void ui_end(void);

/* The background over `r` of the current scene: hides what slid under a
 * control, such as rows dragged under a button. */
void ui_background(ui_rect r);

/* True once after the app regains the screen (HOME menu, sleep, applets)
 * and on the first call: everything has to be redrawn then. */
bool ui_take_restored(void);

/* True once after the console wakes from sleep: the Wi-Fi the sleep
 * dropped takes a few seconds to come back. */
bool ui_take_woke(void);

#endif
