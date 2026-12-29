/* Layout of the ficha on a page of Settings (top_settings.h, docs/STYLES.md
 * 7.4) and on its Updates page (top_update.h): a panel over the whole
 * column with the page's name, a rule, the focused row, its value and its
 * description, and at the foot the version and the author. Pure C with no
 * 3DS headers, whole units. */
#ifndef SETTINGS_TOP_LAYOUT_H
#define SETTINGS_TOP_LAYOUT_H

#include "layout.h"
#include "theme.h"

#include <stdbool.h>

#define SETTINGS_TOP_TITLE_H 24
#define SETTINGS_TOP_LABEL_H 20
#define SETTINGS_TOP_VALUE_H 18
/* A t_cuerpo line (ui_line_height(TXT_CUERPO)). */
#define SETTINGS_TOP_LINE_H 15
#define SETTINGS_TOP_DESC_LINES 8
/* The foot with the version and the author. */
#define SETTINGS_TOP_FOOT_H 20

static inline ui_rect settings_top_panel_rect(void)
{
	ui_rect r = { 0, FICHA_TOP, SCREEN_TOP_W, FICHA_BOTTOM - FICHA_TOP };
	return r;
}

/* The text column, e3 inside the panel. */
static inline int settings_top_text_x(void)
{
	return settings_top_panel_rect().x + SP_3;
}

static inline int settings_top_text_w(void)
{
	return settings_top_panel_rect().w - 2 * SP_3;
}

static inline int settings_top_title_cy(void)
{
	return settings_top_panel_rect().y + SP_3 + SETTINGS_TOP_TITLE_H / 2;
}

static inline ui_rect settings_top_rule_rect(void)
{
	ui_rect r = { settings_top_text_x(),
	              settings_top_title_cy() + SETTINGS_TOP_TITLE_H / 2 + SP_2,
	              settings_top_text_w(), OUTLINE_W };
	return r;
}

static inline int settings_top_label_cy(void)
{
	ui_rect rule = settings_top_rule_rect();
	return rule.y + rule.h + SP_2 + SETTINGS_TOP_LABEL_H / 2;
}

static inline int settings_top_value_cy(void)
{
	return settings_top_label_cy() + SETTINGS_TOP_LABEL_H / 2 +
	       SETTINGS_TOP_VALUE_H / 2;
}

/* The top of the description's first line: under the value, or under the
 * label for a row with none. */
static inline int settings_top_desc_y(bool value)
{
	int above = value ? settings_top_value_cy() + SETTINGS_TOP_VALUE_H / 2
	                  : settings_top_label_cy() + SETTINGS_TOP_LABEL_H / 2;
	return above + SP_1;
}

static inline int settings_top_desc_cy(bool value, int i)
{
	return settings_top_desc_y(value) + i * SETTINGS_TOP_LINE_H +
	       SETTINGS_TOP_LINE_H / 2;
}

static inline int settings_top_foot_cy(void)
{
	ui_rect panel = settings_top_panel_rect();
	return panel.y + panel.h - SETTINGS_TOP_FOOT_H / 2 - SP_1;
}

static inline int settings_top_desc_lines(bool value)
{
	int room = (settings_top_foot_cy() - SETTINGS_TOP_FOOT_H / 2 -
	            settings_top_desc_y(value)) / SETTINGS_TOP_LINE_H;
	return room < 0 ? 0 : room > SETTINGS_TOP_DESC_LINES
	                      ? SETTINGS_TOP_DESC_LINES : room;
}

/* The Updates page (top_update.h) fills the panel with its text instead:
 * every whole line that fits under the value. */
static inline int settings_top_body_lines(void)
{
	ui_rect panel = settings_top_panel_rect();
	int room = (panel.y + panel.h - SP_2 - settings_top_desc_y(true)) /
	           SETTINGS_TOP_LINE_H;
	return room < 0 ? 0 : room;
}

/* Its scroll indicator (5.11), at the text column's right; the text leaves
 * e2 beside it. */
#define SETTINGS_TOP_SCROLL_W SP_1

static inline ui_rect settings_top_scroll_track(void)
{
	ui_rect r = { settings_top_text_x() + settings_top_text_w() -
	              SETTINGS_TOP_SCROLL_W,
	              settings_top_desc_y(true), SETTINGS_TOP_SCROLL_W,
	              settings_top_body_lines() * SETTINGS_TOP_LINE_H };
	return r;
}

static inline int settings_top_body_w(void)
{
	return settings_top_text_w() - SETTINGS_TOP_SCROLL_W - SP_2;
}

/* The release's notes being read take the whole column. */
static inline ui_rect update_page_rect(void)
{
	ui_rect r = { SP_2, FICHA_TOP,
	              SCREEN_TOP_W - 3 * SP_2 - SETTINGS_TOP_SCROLL_W,
	              FICHA_BOTTOM - FICHA_TOP };
	return r;
}

static inline int update_page_lines(void)
{
	return update_page_rect().h / SETTINGS_TOP_LINE_H;
}

#endif
