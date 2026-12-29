/* The status bar (docs/STYLES.md 5.22) at the right end of the bottom
 * button bar: canvas x 488..632, y 336..360, drawn on GFX_FULL. Pure C
 * with no 3DS headers, whole units. */
#ifndef STATUS_LAYOUT_H
#define STATUS_LAYOUT_H

#include "theme.h"

#include <stdbool.h>

#define STATUS_X 488
#define STATUS_W 144
#define STATUS_Y (SCREEN_H - BAR_H)
#define STATUS_H BAR_H
#define STATUS_CY (STATUS_Y + STATUS_H / 2)
#define STATUS_ICON_Y (STATUS_Y + (STATUS_H - ICON_S) / 2)
#define STATUS_RIGHT (STATUS_X + STATUS_W)
#define STATUS_GAP SP_1
#define STATUS_ICON_GAP SP_1

/* The battery's fill, inside ICON_BATTERY's outline: x 4..9 and y 6..9 of
 * the icon, STATUS_BATTERY_FILL_W wide when full. */
#define STATUS_BATTERY_FILL_X 4
#define STATUS_BATTERY_FILL_Y 6
#define STATUS_BATTERY_FILL_H 4
/* The bolt draws only columns 4..11 of its box, so it is placed by them;
 * the battery 1 unit after. */
#define STATUS_BOLT_X 4
#define STATUS_BOLT_W 8
#define STATUS_BOLT_ADVANCE (STATUS_BOLT_W + 1)
/* Low, the battery and its percentage go in a chip. */
#define STATUS_CHIP_PAD SP_1
#define STATUS_CHIP_Y (STATUS_Y + 3)
#define STATUS_CHIP_H (STATUS_H - 6)

/* An icon and, when `text_w` > 0, its text e1 after it. */
static inline int status_icon_text_w(int text_w)
{
	return ICON_S + (text_w > 0 ? STATUS_ICON_GAP + text_w : 0);
}

/* The battery element: the bolt with the charger in, the battery, its
 * percentage when `pct_w` > 0, and the chip's padding when low. */
static inline int status_battery_w(bool bolt, int pct_w, bool chip)
{
	return (chip ? 2 * STATUS_CHIP_PAD : 0) +
	       (bolt ? STATUS_BOLT_ADVANCE : 0) + ICON_S +
	       (pct_w > 0 ? STATUS_ICON_GAP + pct_w : 0);
}

/* Places `n` elements `w[i]` wide from `right` leftwards, the first the
 * rightmost, e1 apart; one 0 wide, or that would cross `left`, is left out
 * (x[i] = -1). Earlier ones win the room. */
static inline void status_place(const int *w, int n, int left, int right,
                                int *x)
{
	int at = right;
	for (int i = 0; i < n; i++) {
		if (w[i] <= 0 || at - w[i] < left) {
			x[i] = -1;
			continue;
		}
		x[i] = at - w[i];
		at = x[i] - STATUS_GAP;
	}
}

/* For downloads_view_logic.h: the manager's card starts at the ficha's
 * top, e3 over its title. */
static inline int top_page_y(bool bar)
{
	(void)bar;
	return FICHA_TOP;
}

static inline int top_page_pad(bool bar)
{
	(void)bar;
	return SP_3;
}

#endif
