/* The status bar (docs/STYLES.md 5.22) at the right end of the bottom
 * button bar: the clock, the battery, the Wi-Fi, the headphones, the sleep
 * timer and the downloads waiting. The layout is in status_layout.h, what
 * it shows in status_logic.h; top.c draws it (top_status_bar_draw), only
 * while it shows (Settings > General). Texts are parsed only when what
 * they say changes. Main thread only. */
#ifndef TOP_STATUS_H
#define TOP_STATUS_H

#include "status_logic.h"

#include <stdbool.h>

/* After ui_init; false when there is no memory for its text. */
bool top_status_init(void);
void top_status_exit(void);

/* What the console said, from main.c's poll. Copied. */
void top_status_set(const status_sample *s);

/* Whether what it draws changed since it was last drawn. */
bool top_status_dirty(void);

/* Forces a repaint. */
void top_status_invalidate(void);

/* On the GFX_FULL scene, over the button bar. */
void top_status_draw(void);

#endif
