/* The ficha on a page of Settings (docs/STYLES.md 7.4): a `capa` panel
 * that says where you are and what the focused row does, laid out by
 * settings_top_layout.h. view_settings_top_info says what; the root keeps
 * the account and the credits (top_about.h) and the manager its own card.
 * Main thread only. */
#ifndef TOP_SETTINGS_H
#define TOP_SETTINGS_H

#include <stdbool.h>

/* After ui_init; false when there is no memory for the text. */
bool top_settings_init(void);
void top_settings_exit(void);

bool top_settings_dirty(void);
void top_settings_draw(void);

#endif
