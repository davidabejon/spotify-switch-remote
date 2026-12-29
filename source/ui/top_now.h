/* The "now playing" card of the ficha (docs/STYLES.md 7.1): the big cover,
 * the title, the artist and the album centred, and the progress and the
 * times at the foot. No controls here. The layout is in now_layout.h. A
 * text too wide for the column rolls (marquee_logic.h).
 *
 * A repaint is only needed for a new second, the sampled download, a phase
 * or track change, the cover arriving, the language or a rolling text
 * moving. Main thread only. */
#ifndef TOP_NOW_H
#define TOP_NOW_H

#include "artwork.h"
#include "view_player.h"

#include <stdbool.h>

bool top_now_init(void);
void top_now_exit(void);

/* What the player is doing now, once per frame (the same snapshot as
 * view_player_set). `info` is copied; the track must stay valid until the
 * next call. */
void top_now_set(const player_info *info);

/* Forces a repaint, for when the card comes into view. */
void top_now_invalidate(void);

/* Only while the card is on screen: reads artwork_dirty, which only
 * drawing clears. */
bool top_now_dirty(const artwork_state *art);
void top_now_draw_cover(artwork_state *art);
void top_now_draw(artwork_state *art);

/* The card's head, shared with the detail card (top_detail.h): the cover
 * from `art` in `cover` with its hard shadow (`icon` while there is none),
 * then, centred under it, `title` in t_titulo, `count` `lines` in t_cuerpo
 * and `meta_count` `meta` lines in t_meta, already wrapped to
 * now_text_w(). `rolls`, NULL for none, holds 1 + count entries, the
 * title's first: -1 for a text that fits, else how far it has rolled. */
void top_now_draw_header(artwork_state *art, ui_rect cover,
                         const C2D_Text *title, const C2D_Text *const *lines,
                         int count, const int *rolls, int icon,
                         const C2D_Text *const *meta, int meta_count);

#endif
