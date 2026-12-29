/* The ficha, the left column, with the tabs (docs/STYLES.md 7.1): the logo
 * while no music plays, else the "now playing" card (top_now.h) or the
 * lyrics (top_lyrics.h); the account and the credits on Settings' root
 * (top_about.h), what a page's focused row does on its pages
 * (top_settings.h); the card of a detail (top_detail.h) whenever the
 * active tab shows one, or of the focused tile or result as a preview;
 * and, on Search's results, the strip of kinds above that card
 * (top_strip.h). top_logic.h decides which. It has no controls. While a
 * track's download is still at 0%, a spinner (spinner_logic.h) turns over
 * the column's cover.
 *
 * The status bar (top_status.h) is not in this column: it sits at the right
 * end of the bottom button bar and main.c draws it last
 * (top_status_bar_draw).
 *
 * It only asks for a frame when what it shows changes (STYLES.md 9). Main
 * thread only. */
#ifndef TOP_H
#define TOP_H

#include "artwork.h"
#include "details.h"
#include "results_logic.h"
#include "status_logic.h"
#include "top_about.h"
#include "top_logic.h"
#include "tabs_logic.h"
#include "view_player.h"

#include <stdbool.h>

/* After ui_init; false when there is no memory for the card's text. */
bool top_init(void);
void top_exit(void);

/* Once per frame with the tabs, with the same snapshot as
 * view_player_set. */
void top_set(const player_info *info);

/* Once per frame with the tabs: the detail on top of the active tab, or
 * NULL, and the image its card shows (never the playing track's). */
void top_set_detail(const detail_doc *doc, artwork_state *art);

/* The account for Settings (top_about.h) and its picture; both stay the
 * caller's and must outlive the tabs. */
void top_set_account(const about_account *account, artwork_state *art);

/* Where Settings is: its root shows the account, a page what its focused
 * row does, the downloads manager its card. Once per frame with the
 * tabs. */
void top_set_settings(top_settings_level level);

/* Whether the queue's page is on screen, once per frame with the tabs. */
void top_set_queue(bool on);

/* Whether the player's lyrics show in the card's place, once per frame
 * with the tabs (top_lyrics_set). */
void top_set_lyrics(bool on);

/* The strip of kinds, once per frame with the tabs: NULL whenever
 * top_shows_strip says no. Copied. */
void top_set_results(const results_strip *strip);

/* Whether the status bar shows (Settings > General, STYLES.md 5.22). A
 * change asks for a frame. */
void top_set_status_bar(bool on);

/* What the status bar shows (status_logic.h), from main.c's poll while it
 * shows. Copied. */
void top_set_status(const status_sample *s);

/* Whether the column or the status bar needs a frame. */
bool top_dirty(app_tab tab, const artwork_state *art);

/* The column, on the GFX_TOP scene. */
void top_draw(app_tab tab, artwork_state *art);

/* The status bar, while it shows: call it after the button bar is drawn.
 * It switches to the GFX_FULL scene. */
void top_status_bar_draw(void);

#endif
