/* Layout of the ficha, the left column (docs/STYLES.md 4.2 and 7.1): 256
 * units wide, from y FICHA_TOP to FICHA_BOTTOM, laid out top to bottom:
 * the square cover, the title, the artist and the album centred, and on
 * the "now playing" card the progress and the times at the foot. The
 * detail card (7.12) is the same with more lines and a smaller cover when
 * they need the room. Pure C with no 3DS headers, whole units. */
#ifndef NOW_LAYOUT_H
#define NOW_LAYOUT_H

#include "layout.h"
#include "status_layout.h"
#include "theme.h"

/* The text column: the ficha less e2 either side. A wider text rolls. */
static inline int now_text_x(void)
{
	return SP_2;
}

static inline int now_text_w(void)
{
	return SCREEN_TOP_W - 2 * SP_2;
}

/* A square cover of `size`, centred across the column, its top at `y`. */
static inline ui_rect now_cover_rect(int y, int size)
{
	ui_rect r = { (SCREEN_TOP_W - size) / 2, y, size, size };
	return r;
}

/* The cover of what plays. */
static inline ui_rect now_art_rect(void)
{
	return now_cover_rect(FICHA_TOP, ART_SIZE);
}

/* The Playing tab's cover, alone in the column: its full width, centred in
 * its height. The title, the times and the bar are the panel's. */
static inline ui_rect now_big_art_rect(void)
{
	return now_cover_rect((FICHA_TOP + FICHA_BOTTOM - ART_BIG) / 2, ART_BIG);
}

/* The progress bar, as wide as the cover, over the times at the column's
 * foot; `meta_h` is t_meta's line. */
static inline ui_rect now_progress_rect(int meta_h)
{
	ui_rect art = now_art_rect();
	ui_rect r = { art.x, FICHA_BOTTOM - meta_h - SP_1 / 2 - PROGRESS_H,
	              art.w, PROGRESS_H };
	return r;
}

static inline int now_times_cy(int meta_h)
{
	return FICHA_BOTTOM - meta_h + meta_h / 2;
}

/* Lines of t_cuerpo under the title, and of an artist's biography in
 * t_meta under those (7.12). */
#define NOW_LINES 4
#define ARTIST_BIO_LINES 5

static inline int now_clamp_lines(int n, int max)
{
	return n < 0 ? 0 : n > max ? max : n;
}

/* The text block: the title, `count` t_cuerpo lines under it, and `meta`
 * t_meta lines e1 under those. */
static inline int now_detail_block_h(int title_h, int body_h, int count,
                                     int meta_h, int meta)
{
	count = now_clamp_lines(count, NOW_LINES);
	meta = now_clamp_lines(meta, ARTIST_BIO_LINES);
	return title_h + count * body_h + (meta > 0 ? SP_1 + meta * meta_h : 0);
}

/* The strip of kinds (5.17) at the column's top, and the card's cover e2
 * under it. */
static inline int results_strip_y(void)
{
	return FICHA_TOP;
}

static inline int results_card_y(void)
{
	return results_strip_y() + RESULTS_STRIP_H + SP_2;
}

/* The detail card's cover side: as large as the one of what plays, smaller
 * when a block `block_h` high under it, from `top`, would not fit. */
static inline int now_detail_art_size(int top, int block_h)
{
	int room = FICHA_BOTTOM - top - SP_2 - block_h;
	return room > ART_SIZE ? ART_SIZE : room;
}

/* For downloads_view_logic.h, whose manager card asks to end above a panel
 * in the column's corner: there is none, so it ends at the column's foot. */
static inline ui_rect now_mini_panel_rect(void)
{
	ui_rect r = { 0, FICHA_BOTTOM + SP_2, SCREEN_TOP_W, 0 };
	return r;
}

static inline int now_mini_clear_bottom(ui_rect p)
{
	return p.y - SP_2;
}

#endif
