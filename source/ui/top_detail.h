/* The ficha while a detail is open (STYLES.md 7.12): the card of the
 * track, album, artist or playlist on top of the active tab -- or of the
 * focused home tile or search result, as a preview -- laid out as the "now
 * playing" card (top_now.h): the cover or portrait, the name in t_titulo
 * and up to NOW_LINES lines of t_cuerpo, centred:
 *
 *   track   artist / album / "3:42 - track 2 - disc 2" / year
 *   album   artist / "Album - 2004" / "11 tracks" / label
 *   artist  monthly listeners or "Artist", and the start of the biography
 *
 * The image is the caller's `detail_art`, never the playing track's
 * cover_art, which the player waits for. A text wider than the column
 * rolls (marquee_logic.h). Main thread only. */
#ifndef TOP_DETAIL_H
#define TOP_DETAIL_H

#include "artwork.h"
#include "details.h"

#include <stdbool.h>

bool top_detail_init(void);
void top_detail_exit(void);

/* Forces a repaint, for when the card comes into view. */
void top_detail_invalidate(void);

/* Only while the card is on screen: reads artwork_dirty, which only
 * drawing clears. */
bool top_detail_dirty(const detail_doc *doc, const artwork_state *art);

/* `art_y`: the cover's top, -1 for the card alone (at the column's top);
 * results_card_y under the strip of kinds. */
void top_detail_draw(const detail_doc *doc, artwork_state *art, int art_y);

/* An artist with `bio_open` shows its whole biography instead of the card,
 * word-wrapped to the screen and scrolled down by `bio_scroll` lines, with
 * a scroll indicator when it does not fit. For the view that scrolls it:
 * the furthest `bio_scroll` goes (0 when it all fits; wrapping it the
 * first time, after ui_init), and how many lines a page shows. */
int top_detail_bio_max_scroll(const detail_doc *d);
int top_detail_bio_page_lines(void);

/* Whether `d` shows its whole biography instead of the card. */
bool top_detail_showing_page(const detail_doc *d);

#endif
