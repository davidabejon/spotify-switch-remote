/* Layout of Settings' root in the ficha (top_about.h, docs/STYLES.md 7.4):
 * the account's card at the top, and under it a panel with the credits,
 * each a label over its value, a rule and the trademark notice. Pure C with
 * no 3DS headers, whole units. */
#ifndef ABOUT_LAYOUT_H
#define ABOUT_LAYOUT_H

#include "layout.h"
#include "theme.h"

#define ABOUT_AVATAR 72
#define ABOUT_ROWS 4
#define ABOUT_ROW_PITCH 28

static inline ui_rect about_card_rect(void)
{
	ui_rect r = { 0, FICHA_TOP, SCREEN_TOP_W, ABOUT_AVATAR + 2 * SP_2 };
	return r;
}

/* The account's picture, e2 inside the card's top left corner. */
static inline ui_rect about_avatar_rect(void)
{
	ui_rect card = about_card_rect();
	ui_rect r = { card.x + SP_2, card.y + SP_2, ABOUT_AVATAR, ABOUT_AVATAR };
	return r;
}

/* Where the card's lines start, and how wide they may be. */
static inline int about_card_text_x(void)
{
	ui_rect avatar = about_avatar_rect();
	return avatar.x + avatar.w + SP_3;
}

static inline int about_card_text_w(void)
{
	ui_rect card = about_card_rect();
	return card.x + card.w - SP_2 - about_card_text_x();
}

/* The credits' panel, down to the column's foot. */
static inline ui_rect about_panel_rect(void)
{
	ui_rect card = about_card_rect();
	int y = card.y + card.h + SP_2;
	ui_rect r = { 0, y, SCREEN_TOP_W, FICHA_BOTTOM - y };
	return r;
}

static inline int about_text_x(void)
{
	return SP_2;
}

static inline int about_text_w(void)
{
	return SCREEN_TOP_W - 2 * SP_2;
}

/* The top of credit row `i`: its label, then its value. */
static inline int about_row_y(int i)
{
	return about_panel_rect().y + SP_1 + i * ABOUT_ROW_PITCH;
}

static inline ui_rect about_rule_rect(void)
{
	ui_rect r = { about_text_x(), about_row_y(ABOUT_ROWS) + SP_1 / 2,
	              about_text_w(), OUTLINE_W };
	return r;
}

static inline int about_notice_y(void)
{
	return about_rule_rect().y + OUTLINE_W + SP_1 / 2;
}

#endif
