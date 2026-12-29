/* The tab bar (docs/STYLES.md 5.12): layout, hit testing and which tab the
 * buttons move to. Pure C with no 3DS headers, tested in
 * tests/native_logic_test.c.
 *
 * The bar takes the top TAB_H units across the whole canvas; touches
 * reach it as canvas coordinates (the panel's x plus PANEL_X). */
#ifndef TABS_LOGIC_H
#define TABS_LOGIC_H

#include "layout.h"
#include "theme.h"

#include <stdbool.h>

/* In the bar's order, left to right. */
typedef enum {
	TAB_HOME,
	TAB_SEARCH,
	TAB_PLAYER,
	TAB_SETTINGS,
	TAB_COUNT
} app_tab;

/* The bar spans the whole canvas (GFX_FULL): every rectangle here is in
 * canvas units. The tabs leave TABS_SIDE at each end for the L and R
 * glyphs. */
#define TABS_SIDE 32

static inline ui_rect tabs_bar_rect(void)
{
	ui_rect r = { 0, 0, CANVAS_W, TAB_H };
	return r;
}

/* Tab `tab`: a quarter of the room, the full height of the bar. */
static inline ui_rect tabs_tab_rect(int tab)
{
	int w = (CANVAS_W - 2 * TABS_SIDE) / TAB_COUNT;
	ui_rect r = { TABS_SIDE + tab * w, 0, w, TAB_H };
	return r;
}

/* How a tab looks: its bottom edge rises and it shrinks upwards only,
 * TAB_LIFT_ACTIVE px while it is the active tab and TAB_LIFT_PRESSED px
 * while pressed. */
typedef enum {
	TAB_FACE_REST,
	TAB_FACE_ACTIVE,
	TAB_FACE_PRESSED
} tab_face;

/* What tab `tab` draws. Hit testing keeps the full tabs_tab_rect. */
static inline ui_rect tabs_tab_face(int tab, tab_face face)
{
	ui_rect r = tabs_tab_rect(tab);
	if (face == TAB_FACE_ACTIVE)
		r.h -= TAB_LIFT_ACTIVE;
	else if (face == TAB_FACE_PRESSED)
		r.h -= TAB_LIFT_PRESSED;
	return r;
}

/* The tab under (x, y), or -1 outside the bar. */
static inline int tabs_hit(int x, int y)
{
	if (!ui_rect_contains(tabs_bar_rect(), x, y))
		return -1;
	/* The end tabs also take the touches on the L and R glyphs. */
	if (x < TABS_SIDE)
		return 0;
	int tab = (x - TABS_SIDE) / tabs_tab_rect(0).w;
	return tab < TAB_COUNT ? tab : TAB_COUNT - 1;
}

/* The tab `delta` steps from `tab`, stopping at both ends like the lists
 * (6.6): the bar does not wrap. -1 when there is nowhere to go. */
static inline int tabs_step(int tab, int delta)
{
	if (tab < 0 || tab >= TAB_COUNT || delta == 0)
		return -1;
	int next = tab + (delta < 0 ? -1 : 1);
	return next >= 0 && next < TAB_COUNT ? next : -1;
}

/* Which way this frame's buttons move the bar: -1, 0 or +1. L/R, and
 * ZL/ZR on the New 3DS, belong to the bar alone: no view uses them. */
static inline int tabs_key_delta(bool l, bool r, bool zl, bool zr)
{
	int delta = ((r || zr) ? 1 : 0) - ((l || zl) ? 1 : 0);
	return delta;
}

#endif
