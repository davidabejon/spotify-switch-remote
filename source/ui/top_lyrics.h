/* The lyrics in the ficha, over a soft, veiled copy of the cover that
 * takes the column (STYLES.md 7.5): synced ones follow the playback, plain
 * ones are scrolled. Words wrap, nothing is cut. A repaint only when the
 * current line, the page or the document changes. Main thread only. */
#ifndef TOP_LYRICS_H
#define TOP_LYRICS_H

#include "artwork.h"

#include "../platform/lyrics.h"

#include <stdbool.h>
#include <stdint.h>

bool top_lyrics_init(void);
void top_lyrics_exit(void);

/* Once per frame. `doc` is the current track's lyrics, NULL with none
 * (the screen goes back to the cover at once); it must stay valid until the
 * next call, and `serial` changes with every document. `on`: whether they
 * are wanted; a change fades between the cover and them. `bar` is unused:
 * the status bar is not over this column. */
void top_lyrics_set(const lyrics_doc *doc, unsigned serial,
                    uint32_t position_ms, bool bar, bool on);

/* Whether they take the screen: wanted, or still fading out. */
bool top_lyrics_visible(void);

/* Plain lyrics: the page moves `lines` down (up when negative). Synced ones
 * follow the music and ignore it. */
void top_lyrics_scroll(int lines);

/* `art` is the playing track's cover, drawn under them. */
bool top_lyrics_dirty(const artwork_state *art);
void top_lyrics_draw(artwork_state *art);

#endif
