#include "view_devices.h"

#include "draw.h"
#include "icons.h"
#include "list_logic.h"
#include "press_logic.h"
#include "remote.h"
#include "remote_mode_logic.h"
#include "ui.h"
#include "ui_font.h"

#include <citro2d.h>

#include <stdio.h>
#include <string.h>

/* The heading, the message, the rows and the bar's letters. */
#define GLYPHS ((3 + 2 * DEVICES_VISIBLE) * UI_FIELD_SIZE + 64)
/* How far the stylus moves before its touch scrolls instead. */
#define ROW_DRAG DRAG_START

enum { GLYPH_A, GLYPH_B, GLYPH_COUNT };

static C2D_TextBuf buf, scratch_buf;
static C2D_Text title_text, message_text, bubble_text;
static C2D_Text name_text[DEVICES_VISIBLE], sub_text[DEVICES_VISIBLE];
static C2D_Text letter_text[GLYPH_COUNT], hint_choose, hint_back;

/* The rows: this console, then the devices. */
static int count = 1, focus, first;
static int choice;
static bool follow_chosen;          /* the focus is not placed yet */
static press_state press_row, press_glyph[GLYPH_COUNT];
static int pressed_row = -1;
static touch_track touch = { -1 };
static int drag_from = -1;
static bool dragging;
static devices_view_action pending = DEVICES_VIEW_NONE;
static const press_state *pending_press;
static int bubble_frames = -1;
static str_id bubble_id = STR_DEVICES;
static bool bubble_ok;

/* What was parsed, and what was drawn. */
static char parsed[1600], drawn[1600];

bool view_devices_init(void)
{
	buf = C2D_TextBufNew(GLYPHS);
	scratch_buf = C2D_TextBufNew(UI_FIELD_SIZE);
	if (!buf || !scratch_buf) {
		view_devices_exit();
		return false;
	}
	return true;
}

void view_devices_exit(void)
{
	if (buf)
		C2D_TextBufDelete(buf);
	if (scratch_buf)
		C2D_TextBufDelete(scratch_buf);
	buf = scratch_buf = NULL;
}

void view_devices_enter(void)
{
	press_reset(&press_row);
	for (int i = 0; i < GLYPH_COUNT; i++)
		press_reset(&press_glyph[i]);
	pressed_row = -1;
	touch.target = -1;
	drag_from = -1;
	dragging = false;
	pending = DEVICES_VIEW_NONE;
	pending_press = NULL;
	bubble_frames = -1;
	parsed[0] = drawn[0] = '\0';
	count = 1 + remote_device_count();
}

void view_devices_open(void)
{
	focus = first = 0;
	follow_chosen = true;
	view_devices_enter();
}

void view_devices_notice(str_id text, bool ok)
{
	bubble_id = text;
	bubble_ok = ok;
	bubble_frames = 0;
}

int view_devices_choice(void)
{
	return choice;
}

/* --- Content ------------------------------------------------------------ */

/* The row's name and what it says under it. */
static void row_text(int row, const char **name, char *sub, size_t size)
{
	int chosen = remote_chosen_index();
	if (row == 0) {
		*name = tr(STR_DEVICES_THIS);
		snprintf(sub, size, "%s",
		         chosen == -1 ? tr(STR_DEVICES_SELECTED)
		                       : "Nintendo Switch");
		return;
	}
	const remote_device *d = remote_device_at(row - 1);
	*name = d->name;
	const char *state = chosen == row - 1 ? tr(STR_DEVICES_SELECTED)
	                    : d->active ? tr(STR_DEVICES_ACTIVE) : NULL;
	if (state)
		snprintf(sub, size, "%s · %s", d->type, state);
	else
		snprintf(sub, size, "%s", d->type);
}

/* Everything the page shows, in words: a change is a repaint. */
static void describe(char *out, size_t size)
{
	int n = snprintf(out, size, "%d|%d|%d|%d|%d|%d|%d|%d|%d|",
	                 (int)lang_get(), count, first, focus,
	                 press_down(&press_row) ? pressed_row : -1,
	                 press_down(&press_glyph[GLYPH_A]) +
	                 2 * press_down(&press_glyph[GLYPH_B]),
	                 bubble_frames >= 0 ? (int)bubble_id : -1,
	                 (int)remote_browse_state(), (int)nx_touch_mode());
	for (int i = 0; i < DEVICES_VISIBLE && first + i < count; i++) {
		const char *name;
		char sub[64];
		row_text(first + i, &name, sub, sizeof(sub));
		if (n >= 0 && (size_t)n < size)
			n += snprintf(out + n, size - (size_t)n, "%s/%s|", name,
			              sub);
	}
}

static void parse(C2D_Text *text, const char *string, float scale, int width)
{
	ui_parse_fitted(text, buf, scratch_buf, string, scale, width);
}

static void ensure_parsed(void)
{
	static char now[sizeof(parsed)];
	describe(now, sizeof(now));
	if (strcmp(now, parsed) == 0)
		return;
	snprintf(parsed, sizeof(parsed), "%s", now);
	C2D_TextBufClear(buf);
	int width = devices_row_rect(0).w - 2 * SP_2;
	parse(&title_text, tr(STR_DEVICES), TXT_CABEZA, width);
	str_id state = remote_browse_state();
	parse(&message_text, state != STR_COUNT ? tr(state) : "", TXT_META,
	      width);
	for (int i = 0; i < DEVICES_VISIBLE && first + i < count; i++) {
		const char *name;
		char sub[64];
		row_text(first + i, &name, sub, sizeof(sub));
		parse(&name_text[i], name, TXT_CUERPO, width);
		parse(&sub_text[i], sub, TXT_META, width);
	}
	ui_parse(&letter_text[GLYPH_A], buf, "A");
	ui_parse(&letter_text[GLYPH_B], buf, "B");
	ui_parse(&hint_choose, buf, tr(STR_HINT_CHOOSE));
	ui_parse(&hint_back, buf, tr(STR_HINT_BACK));
	parse(&bubble_text, tr(bubble_id), TXT_CUERPO,
	      SCREEN_BOTTOM_W - 2 * SP_2 - 2 * SP_3 - ICON_S - SP_1);
}

/* --- Input -------------------------------------------------------------- */

static void queue(devices_view_action action, const press_state *press)
{
	pending = action;
	pending_press = press;
}

static void pick(int row)
{
	focus = row;
	choice = row - 1;
	pressed_row = row;
	queue(DEVICES_VIEW_CHOOSE, &press_row);
}

/* True while the stylus owns the input. */
static bool handle_touch(u32 down, u32 held, u32 up)
{
	int hit = -1;
	if (held & KEY_TOUCH) {
		touchPosition pos;
		hidTouchRead(&pos);
		if (down & KEY_TOUCH) {
			drag_from = pos.py;
			dragging = false;
		}
		int moved = drag_from < 0 ? 0 : pos.py - drag_from;
		if (moved >= DEVICES_PITCH || moved <= -DEVICES_PITCH ||
		    (!dragging && (moved >= ROW_DRAG || moved <= -ROW_DRAG))) {
			if (count > DEVICES_VISIBLE) {
				dragging = true;
				if (moved >= DEVICES_PITCH && first > 0) {
					first--;
					drag_from += DEVICES_PITCH;
				} else if (moved <= -DEVICES_PITCH &&
				           first < count - DEVICES_VISIBLE) {
					first++;
					drag_from -= DEVICES_PITCH;
				}
				/* The focus stays among the rows shown. */
				if (focus < first)
					focus = first;
				if (focus >= first + DEVICES_VISIBLE)
					focus = first + DEVICES_VISIBLE - 1;
			}
		}
		if (!dragging)
			hit = devices_hit(pos.px, pos.py, first, count);
	}
	int control;
	touch_event event = touch_track_update(&touch, (down & KEY_TOUCH) != 0,
	                                       (held & KEY_TOUCH) != 0,
	                                       (up & KEY_TOUCH) != 0, hit,
	                                       &control);
	if (event == TOUCH_PRESS) {
		pressed_row = control;
		press_begin(&press_row);
	} else if (event == TOUCH_CANCEL) {
		press_cancel(&press_row);
	} else if (event == TOUCH_ACTIVATE && !dragging) {
		press_end(&press_row);
		pick(control);
	}
	return touch.target >= 0 || event != TOUCH_NONE;
}

devices_view_action view_devices_update(u32 down)
{
	u32 held = hidKeysHeld();
	u32 up = hidKeysUp();
	count = 1 + remote_device_count();
	int chosen = remote_chosen_index();
	if (follow_chosen && remote_browse_state() == STR_COUNT) {
		follow_chosen = false;
		if (chosen >= 0)
			focus = chosen + 1;
	}
	if (focus >= count)
		focus = count - 1;
	first = devices_first(first, -1, count);

	press_tick(&press_row);
	for (int i = 0; i < GLYPH_COUNT; i++)
		press_tick(&press_glyph[i]);
	if (bubble_frames >= 0 && ++bubble_frames >= BUBBLE_SHOW_LONG)
		bubble_frames = -1;
	if (up & KEY_A) {
		press_end(&press_glyph[GLYPH_A]);
		press_end(&press_row);
	}
	if (up & KEY_B)
		press_end(&press_glyph[GLYPH_B]);

	if (pending != DEVICES_VIEW_NONE) {
		if (!press_shown(pending_press))
			return DEVICES_VIEW_NONE;
		devices_view_action action = pending;
		pending = DEVICES_VIEW_NONE;
		pending_press = NULL;
		return action;
	}
	if (handle_touch(down, held, up) || pending != DEVICES_VIEW_NONE)
		return DEVICES_VIEW_NONE;

	if ((down & KEY_UP) && focus > 0) {
		focus--;
		first = devices_first(first, focus, count);
	} else if ((down & KEY_DOWN) && focus < count - 1) {
		focus++;
		first = devices_first(first, focus, count);
	} else if (down & KEY_A) {
		press_begin(&press_glyph[GLYPH_A]);
		press_begin(&press_row);
		pick(focus);
	} else if (down & (KEY_B | KEY_RSTICK)) {
		press_begin(&press_glyph[GLYPH_B]);
		queue(DEVICES_VIEW_BACK, &press_glyph[GLYPH_B]);
	}
	return DEVICES_VIEW_NONE;
}

/* --- Drawing ------------------------------------------------------------ */

bool view_devices_dirty(void)
{
	static char now[sizeof(drawn)];
	describe(now, sizeof(now));
	return strcmp(now, drawn) != 0;
}

void view_devices_draw_bottom(void)
{
	ensure_parsed();
	ui_text(&title_text, SP_2, FICHA_TOP + SP_3, TXT_CABEZA, COL_TEXTO);
	for (int i = 0; i < DEVICES_VISIBLE && first + i < count; i++) {
		int row = first + i;
		u32 ink, meta;
		ui_rect r = ui_item_frame(devices_row_rect(i), row == focus,
		                          press_down(&press_row) &&
		                          row == pressed_row, &ink, &meta);
		ui_text(&name_text[i], r.x + SP_2, r.y + r.h / 2 - 7, TXT_CUERPO,
		        ink);
		ui_text(&sub_text[i], r.x + SP_2, r.y + r.h / 2 + 8, TXT_META,
		        meta);
	}
	/* Under the rows while there is room for it. */
	if (remote_browse_state() != STR_COUNT && count < DEVICES_VISIBLE) {
		ui_rect r = devices_row_rect(count);
		ui_text(&message_text, r.x, r.y + r.h / 2, TXT_META,
		        COL_TEXTO_2);
	}

	ui_hint hints[GLYPH_COUNT] = {
		{ &letter_text[GLYPH_A], &hint_choose, COL_BTN_A,
		  press_down(&press_glyph[GLYPH_A]), NULL, KEY_A, 0 },
		{ &letter_text[GLYPH_B], &hint_back, COL_BTN_B,
		  press_down(&press_glyph[GLYPH_B]), NULL, KEY_B, 0 },
	};
	ui_button_bar(list_hints_rect(), hints, GLYPH_COUNT);

	if (bubble_frames >= 0) {
		C2D_Image icon = icon_image(bubble_ok ? ICON_NOTE : ICON_ERROR);
		ui_bubble(list_bubble_rect(ui_bubble_content_width(&bubble_text)),
		          &icon, &bubble_text);
	}
	snprintf(drawn, sizeof(drawn), "%s", parsed);
}
