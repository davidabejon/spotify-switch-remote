#include "view_queue.h"

#include "draw.h"
#include "icons.h"
#include "list_logic.h"
#include "marquee_logic.h"
#include "press_logic.h"
#include "queue_logic.h"
#include "theme.h"
#include "track_list.h"
#include "ui.h"
#include "ui_font.h"

#include <citro2d.h>

#include <stdio.h>
#include <string.h>

#define STATIC_GLYPHS 384
/* The header: its two lines and the position. */
#define HEADER_GLYPHS (3 * UI_FIELD_SIZE + 128)
/* "Press X again to remove" stays, and X is waited for, this long (2 s,
 * as in the downloads manager, 7.13). */
#define CONFIRM_FRAMES 120

/* The button bar (STYLES.md 5.6). */
enum { GLYPH_A, GLYPH_B, GLYPH_X, GLYPH_COUNT };
static const char *const glyph_letters[GLYPH_COUNT] = { "A", "B", "X" };
static const u32 glyph_colors[GLYPH_COUNT] = { COL_BTN_A, COL_BTN_B,
                                               COL_BTN_X };

static track_list list;
static queue_info info;
/* The tracks after the one playing, the list's rows. */
static int upcoming[TRACK_LIST_MAX];
/* The rows as the list last saw them: what changed says whether they moved
 * or only grew. */
static int seen[TRACK_LIST_MAX];
static int seen_count;
static bool opening = true;
/* The focused row was asked to be removed: the next order lacks it. */
static bool removing;

static C2D_TextBuf static_buf, header_buf, scratch_buf;
static C2D_Text letter_text[GLYPH_COUNT];
static C2D_Text hint_play, hint_remove, hint_back, bubble_text, adding_text;
static C2D_Text kicker_text, name_text, place_text;
static C2D_Text next_text, end_text, title_text, artist_text;
/* The track playing, as parsed: its title's width, and its URI. */
static int title_w;
static unsigned seen_revision;
static char playing[sizeof(((sp_track *)0)->uri)];
/* What the header was parsed from. */
static queue_origin origin;
/* The list's name: its width, and when its marquee (5.15) started. */
static int name_w;
static u64 name_ms;
static int place_current = -1, place_count = -1;
static press_state press_back;
static touch_track back_touch = { -1 };
static bool stale = true;
static lang_id parsed_lang = LANG_COUNT;

static press_state press_glyph[GLYPH_COUNT];
static queue_view_action pending = QUEUE_VIEW_NONE;
static const press_state *pending_press;
static int action_track;

/* The bubble (5.9): frames shown, or -1. `armed` is the track a second X
 * removes, -1 when the bubble says something else. */
static int bubble_frames = -1;
static str_id bubble_id = STR_QUEUE_REMOVE_AGAIN;
static bool bubble_ok;
static int armed = -1;

typedef struct {
	track_list_look list;
	int count;
	bool glyph[GLYPH_COUNT];
	int bubble;             /* the bubble's text, -1 when none */
	bool back, shuffled, adding;
	queue_repeat repeat;
	int current;
	int roll, title_roll;   /* the marquees; -1 when they fit */
} queue_look;
static queue_look drawn;
static bool drawn_valid;

/* --- Lifetime ---------------------------------------------------------- */

bool view_queue_init(void)
{
	static_buf = C2D_TextBufNew(STATIC_GLYPHS);
	header_buf = C2D_TextBufNew(HEADER_GLYPHS);
	scratch_buf = C2D_TextBufNew(UI_FIELD_SIZE);
	if (!static_buf || !header_buf || !scratch_buf ||
	    !track_list_init(&list, TRACK_LIST_THUMBS)) {
		view_queue_exit();
		return false;
	}
	list.is_queue = true;
	list.compact = true;
	track_list_set_frame(&list, list_queue_frame());
	return true;
}

void view_queue_claim_thumbs(void)
{
	track_list_thumbs_frame(&list);
}

void view_queue_exit(void)
{
	C2D_TextBuf *bufs[] = { &static_buf, &header_buf, &scratch_buf };
	for (size_t i = 0; i < sizeof(bufs) / sizeof(bufs[0]); i++) {
		if (*bufs[i])
			C2D_TextBufDelete(*bufs[i]);
		*bufs[i] = NULL;
	}
	track_list_exit(&list);
}

void view_queue_enter(void)
{
	track_list_reset_input(&list);
	for (int i = 0; i < GLYPH_COUNT; i++)
		press_reset(&press_glyph[i]);
	press_reset(&press_back);
	back_touch.target = -1;
	pending = QUEUE_VIEW_NONE;
	pending_press = NULL;
	bubble_frames = -1;
	armed = -1;
	removing = false;
	stale = true;
	drawn_valid = false;
	/* A rolling name starts from rest again. */
	name_ms = osGetTime();
}

void view_queue_open(void)
{
	opening = true;
	view_queue_enter();
}

/* --- Content ----------------------------------------------------------- */

/* The track of the focused row, as the list last saw it, or -1. */
static int focused_track(void)
{
	return list.selected >= 0 && list.selected < seen_count
	       ? seen[list.selected] : -1;
}

void view_queue_set(const queue_info *next)
{
	info = *next;
	int count = 0;
	for (int i = 1; i < info.count && count < TRACK_LIST_MAX; i++) {
		int p = info.current + i;
		if (p >= info.count) {
			if (!info.wraps)
				break;
			p -= info.count;
		}
		upcoming[count++] = info.order[p];
	}
	const sp_track *now = info.current >= 0 && info.current < info.count
	                      ? &info.tracks[info.order[info.current]] : NULL;
	if (strcmp(playing, now ? now->uri : "") != 0) {
		snprintf(playing, sizeof(playing), "%s", now ? now->uri : "");
		name_ms = osGetTime();
		stale = true;
	}
	/* Named after they were listed: the same places, read again. */
	if (info.revision != seen_revision) {
		seen_revision = info.revision;
		stale = true;
		if (!opening) {
			int first = list.first, selected = list.selected;
			track_list_set_order(&list, upcoming);
			track_list_set(&list, info.tracks, count, selected);
			track_list_scroll_to(&list, first);
			memcpy(seen, upcoming, (size_t)count * sizeof(seen[0]));
			seen_count = count;
		}
	}
	if (info.origin->kind != origin.kind ||
	    strcmp(info.origin->name, origin.name) != 0) {
		origin = *info.origin;
		name_ms = osGetTime();
		stale = true;
	}
	if (info.current != place_current || info.count != place_count) {
		place_current = info.current;
		place_count = info.count;
		stale = true;
	}
	if (opening) {
		opening = false;
		/* Before scrolling: it counts towards how far the list goes. */
		track_list_set_tail(&list, info.adding);
		track_list_set_order(&list, upcoming);
		track_list_set(&list, info.tracks, count, 0);
		track_list_scroll_to(&list, 0);
	} else if (count != seen_count ||
	           memcmp(seen, upcoming,
	                  (size_t)count * sizeof(seen[0])) != 0) {
		if (queue_only_grew(seen, seen_count, upcoming, count)) {
			track_list_extend(&list, count);
		} else if (removing) {
			/* The tracks are numbered anew, so none is followed; the
			 * rows stay put unless the focus would leave the view. */
			int first = list.first;
			track_list_resync(&list, count,
			                  queue_focus_removed(list.selected));
			track_list_scroll_to(&list, first);
		} else {
			track_list_resync(&list, count,
			                  queue_focus_follow(upcoming, count,
			                                     focused_track(),
			                                     list.selected));
		}
	}
	removing = false;
	memcpy(seen, upcoming, (size_t)count * sizeof(seen[0]));
	seen_count = count;
	/* The list reads its rows where they are. */
	track_list_set_order(&list, upcoming);
	/* After the rows: a radio's new ones take the loading row's place
	 * without the list moving. */
	track_list_set_tail(&list, info.adding);
}

/* --- Text -------------------------------------------------------------- */

static void parse(C2D_Text *text, const char *string)
{
	ui_parse(text, static_buf, string);
	C2D_TextOptimize(text);
}

/* Where what is queued starts, right of the back button. */
static int header_text_x(void)
{
	ui_rect back = list_queue_back_rect();
	return back.x + back.w + SP_2;
}

/* The column under the cover (now_big_art_rect), in panel coordinates. */
static int column_x(void)
{
	return list_queue_back_rect().x;
}

/* The room of the list's name: up to the cover's right edge. */
static int name_box_w(void)
{
	return column_x() + ART_BIG - header_text_x();
}

/* "Queue - Album" over the album's name, and the position. */
static void parse_header(void)
{
	C2D_TextBufClear(header_buf);
	const char *kind = NULL;
	const char *name = origin.name;
	char based[192];
	switch (origin.kind) {
	case ORIGIN_ALBUM:
		kind = tr(STR_QUEUE_ALBUM);
		break;
	case ORIGIN_PLAYLIST:
		kind = tr(STR_PLAYLIST_TYPE);
		break;
	case ORIGIN_LIKED:
		kind = tr(STR_PLAYLIST_TYPE);
		name = tr(STR_LIKED_SONGS);
		break;
	case ORIGIN_ARTIST:
		kind = tr(STR_ARTIST_TOP_TRACKS);
		break;
	case ORIGIN_RADIO:
		kind = tr(STR_QUEUE_RADIO);
		snprintf(based, sizeof(based), tr(STR_QUEUE_BASED_ON_FMT), name);
		name = based;
		break;
	case ORIGIN_DOWNLOADS:
		name = tr(STR_SETTINGS_DOWNLOADS);
		break;
	default:
		name = "";
		break;
	}
	char top[96];
	if (kind)
		snprintf(top, sizeof(top), tr(STR_QUEUE_OF_FMT), kind);
	else
		snprintf(top, sizeof(top), "%s", tr(STR_HINT_QUEUE));
	ui_parse(&kicker_text, header_buf, top);
	C2D_TextOptimize(&kicker_text);
	/* Whole: a name wider than its room rolls instead of being cut. */
	ui_parse(&name_text, header_buf, name[0] ? name : tr(STR_UNTITLED));
	C2D_TextOptimize(&name_text);
	name_w = ui_px_ceil(ui_text_width(&name_text, TXT_CUERPO));
	char place[32];
	snprintf(place, sizeof(place), "%d / %d", place_current + 1,
	         place_count);
	ui_parse(&place_text, header_buf, place);
	C2D_TextOptimize(&place_text);
	const sp_track *now = info.current >= 0 && info.current < info.count
	                      ? &info.tracks[info.order[info.current]] : NULL;
	ui_parse(&title_text, header_buf,
	         !now ? "" : now->name[0] ? now->name : tr(STR_UNTITLED));
	C2D_TextOptimize(&title_text);
	title_w = ui_px_ceil(ui_text_width(&title_text, TXT_CABEZA));
	ui_parse_fitted(&artist_text, header_buf, scratch_buf,
	                !now ? "" : now->artist[0] ? now->artist
	                                           : tr(STR_UNKNOWN_ARTIST),
	                TXT_CUERPO, ART_BIG);
}

static void ensure_parsed(void)
{
	if (stale || parsed_lang != lang_get()) {
		C2D_TextBufClear(static_buf);
		for (int i = 0; i < GLYPH_COUNT; i++)
			parse(&letter_text[i], glyph_letters[i]);
		parse(&hint_play, tr(STR_HINT_PLAY));
		parse(&hint_remove, tr(STR_HINT_QUEUE_REMOVE));
		parse(&adding_text, tr(STR_QUEUE_ADDING));
		parse(&hint_back, tr(STR_HINT_BACK));
		parse(&next_text, tr(STR_PLAYER_UP_NEXT));
		parse(&end_text, tr(STR_QUEUE_END));
		parse(&bubble_text, tr(bubble_id));
		parse_header();
		parsed_lang = lang_get();
		stale = false;
	}
	track_list_ensure_parsed(&list);
}

static void show_bubble(str_id text, bool ok)
{
	bubble_id = text;
	bubble_ok = ok;
	bubble_frames = 0;
	stale = true;
}

/* --- State ------------------------------------------------------------- */

static queue_look current_look(void)
{
	queue_look look = {
		.list = track_list_get_look(&list),
		.count = list.count,
		.bubble = bubble_frames >= 0 ? (int)bubble_id : -1,
		.back = press_down(&press_back),
		.shuffled = info.shuffled,
		.adding = info.adding,
		.repeat = info.repeat,
		.current = info.current,
		.roll = marquee_roll((unsigned)(osGetTime() - name_ms), name_w,
		                     name_box_w()),
		.title_roll = marquee_roll((unsigned)(osGetTime() - name_ms),
		                           title_w, ART_BIG),
	};
	for (int i = 0; i < GLYPH_COUNT; i++)
		look.glyph[i] = press_down(&press_glyph[i]);
	return look;
}

static bool same_look(const queue_look *a, const queue_look *b)
{
	if (!track_list_same_look(&a->list, &b->list) || a->count != b->count ||
	    a->bubble != b->bubble || a->back != b->back ||
	    a->shuffled != b->shuffled || a->adding != b->adding ||
	    a->repeat != b->repeat || a->current != b->current ||
	    a->roll != b->roll || a->title_roll != b->title_roll)
		return false;
	for (int i = 0; i < GLYPH_COUNT; i++)
		if (a->glyph[i] != b->glyph[i])
			return false;
	return true;
}

static void tick(void)
{
	track_list_tick(&list);
	press_tick(&press_back);
	for (int i = 0; i < GLYPH_COUNT; i++)
		press_tick(&press_glyph[i]);
	if (bubble_frames >= 0 &&
	    ++bubble_frames >= (armed >= 0 ? CONFIRM_FRAMES : BUBBLE_SHOW)) {
		bubble_frames = -1;
		armed = -1;
	}
}

/* --- Input ------------------------------------------------------------- */

/* The rows never include the track playing. */
static bool removable(void)
{
	return !info.read_only && focused_track() >= 0;
}

static void queue(queue_view_action action, const press_state *press)
{
	/* The row asked for now, wherever it has moved to when it acts. */
	if (action == QUEUE_VIEW_PLAY)
		action_track = focused_track();
	pending = action;
	pending_press = press;
}

/* The header's back button: true while the stylus is on it. */
static bool handle_back(u32 down, u32 held, u32 up)
{
	int hit = -1;
	if (held & KEY_TOUCH) {
		touchPosition pos;
		hidTouchRead(&pos);
		if (ui_rect_contains(list_queue_back_rect(), pos.px, pos.py))
			hit = 0;
	}
	int control;
	touch_event event = touch_track_update(&back_touch,
	                                       (down & KEY_TOUCH) != 0,
	                                       (held & KEY_TOUCH) != 0,
	                                       (up & KEY_TOUCH) != 0, hit,
	                                       &control);
	if (event == TOUCH_PRESS) {
		press_begin(&press_back);
	} else if (event == TOUCH_CANCEL) {
		press_cancel(&press_back);
	} else if (event == TOUCH_ACTIVATE) {
		press_end(&press_back);
		queue(QUEUE_VIEW_BACK, &press_back);
	}
	return back_touch.target >= 0 || event != TOUCH_NONE;
}

queue_view_action view_queue_update(u32 down)
{
	u32 held = hidKeysHeld();
	u32 up = hidKeysUp();
	ensure_parsed();
	tick();
	if (up & KEY_A) {
		press_end(&press_glyph[GLYPH_A]);
		track_list_release(&list);
	}
	if (up & KEY_B) {
		press_end(&press_glyph[GLYPH_B]);
		if (back_touch.target < 0)
			press_end(&press_back);
	}
	if (up & KEY_X)
		press_end(&press_glyph[GLYPH_X]);
	/* Uploads happen here, on the main thread, never while drawing. */
	track_list_thumbs_frame(&list);

	if (pending != QUEUE_VIEW_NONE) {
		if (!press_shown(pending_press))
			return QUEUE_VIEW_NONE;
		queue_view_action action = pending;
		pending = QUEUE_VIEW_NONE;
		pending_press = NULL;
		return action;
	}

	if (handle_back(down, held, up) || pending != QUEUE_VIEW_NONE)
		return QUEUE_VIEW_NONE;
	track_list_touch touched = track_list_update_touch(&list, down, held, up);
	if (touched == TRACK_LIST_ACTIVATE)
		queue(QUEUE_VIEW_PLAY, &list.press);
	if (touched != TRACK_LIST_IDLE)
		return QUEUE_VIEW_NONE;

	if (track_list_realign(&list, down, KEY_A | KEY_X)) {
		/* 6.6: the first press only brings the focus back into view. */
		if (down & KEY_A)
			press_begin(&press_glyph[GLYPH_A]);
		if (down & KEY_X)
			press_begin(&press_glyph[GLYPH_X]);
		return QUEUE_VIEW_NONE;
	}
	track_list_navigate(&list, down);

	if ((down & KEY_A) && focused_track() >= 0) {
		press_begin(&press_glyph[GLYPH_A]);
		queue(QUEUE_VIEW_PLAY, track_list_focused_press(&list));
	} else if ((down & KEY_X) && info.read_only && focused_track() >= 0) {
		show_bubble(STR_REMOTE_NO_REMOVE, false);
	} else if ((down & KEY_X) && removable()) {
		press_begin(&press_glyph[GLYPH_X]);
		int track = focused_track();
		if (bubble_frames >= 0 && armed == track) {
			bubble_frames = -1;
			armed = -1;
			action_track = track;
			removing = true;
			return QUEUE_VIEW_REMOVE;
		}
		armed = track;
		show_bubble(STR_QUEUE_REMOVE_AGAIN, false);
	} else if (down & KEY_B) {
		press_begin(&press_glyph[GLYPH_B]);
		press_begin(&press_back);
		queue(QUEUE_VIEW_BACK, &press_glyph[GLYPH_B]);
	} else if (down & KEY_SELECT) {
		armed = -1;
		show_bubble(STR_LANG_NAME, true);
		return QUEUE_VIEW_LANGUAGE;
	}
	return QUEUE_VIEW_NONE;
}

void view_queue_notice(str_id text, bool ok)
{
	armed = -1;
	show_bubble(text, ok);
}

int view_queue_track(void)
{
	return action_track;
}

bool view_queue_dirty(void)
{
	if (stale || parsed_lang != lang_get() || !drawn_valid ||
	    track_list_text_stale(&list))
		return true;
	queue_look look = current_look();
	return !same_look(&look, &drawn);
}

/* --- Drawing ----------------------------------------------------------- */

/* The row after the last one while a radio's tracks are on their way. */
static void draw_adding(const queue_look *look)
{
	ui_rect row = list_row_at_in(list.frame, list.count, look->list.scroll);
	int cy = row.y + row.h / 2;
	C2D_Image icon = icon_image(ICON_QUEUED);
	ui_icon(&icon, row.x + SP_1 + (THUMB_SIZE - ICON_S) / 2, cy - ICON_S / 2,
	        COL_TEXTO_2);
	ui_text(&adding_text, list_text_x(row), cy, TXT_CUERPO, COL_TEXTO_2);
}

static void rolling(const C2D_Text *text, int x, int cy, float scale,
                    u32 color, int width, int roll)
{
	if (roll < 0)
		ui_text(text, x, cy, scale, color);
	else
		ui_text_marquee(text, x, cy, scale, color, width, roll, CANVAS_W);
}

/* The heading, over the rows that scroll beneath it, with the queue's
 * marks and place; and the column under the cover. */
static void draw_header(const queue_look *look)
{
	ui_rect r = list_queue_header_rect();
	ui_background((ui_rect){ r.x, TAB_H, r.w,
	                         list.frame.top - TAB_H });
	int cy = r.y + r.h / 2;
	ui_text(&next_text, r.x, cy, TXT_META, COL_TEXTO_2);
	int right = r.x + r.w -
	            ui_px_ceil(ui_text_width(&place_text, TXT_META));
	ui_text(&place_text, right, cy, TXT_META, COL_TEXTO_2);
	if (look->repeat != QUEUE_REPEAT_OFF) {
		right -= ICON_S + SP_1;
		C2D_Image icon = icon_image(look->repeat == QUEUE_REPEAT_TRACK
		                            ? ICON_REPEAT_ONE : ICON_REPEAT);
		ui_icon(&icon, right, cy - ICON_S / 2, COL_TEXTO_2);
	}
	if (look->shuffled) {
		right -= ICON_S + SP_1;
		C2D_Image icon = icon_image(ICON_SHUFFLE);
		ui_icon(&icon, right, cy - ICON_S / 2, COL_TEXTO_2);
	}

	int left = column_x();
	int under = FICHA_TOP + ART_BIG;
	rolling(&title_text, left, under + SP_3 + SP_1, TXT_CABEZA, COL_TEXTO,
	        ART_BIG, look->title_roll);
	ui_text(&artist_text, left, under + SP_6 + SP_3, TXT_CUERPO,
	        COL_TEXTO_2);
	ui_control_look button = { .pressed = look->back };
	C2D_Image back = icon_image(ICON_BACK);
	ui_rect b = list_queue_back_rect();
	ui_icon_button(b, UI_BUTTON_SECONDARY, button, &back);
	int x = header_text_x();
	ui_text(&kicker_text, x, b.y + ui_line_height(TXT_META) / 2, TXT_META,
	        COL_TEXTO_2);
	rolling(&name_text, x, b.y + b.h - ui_line_height(TXT_CUERPO) / 2,
	        TXT_CUERPO, COL_TEXTO, name_box_w(), look->roll);
}

void view_queue_draw_bottom(void)
{
	ensure_parsed();
	queue_look look = current_look();

	track_list_draw(&list, &look.list);
	if (look.adding) {
		ui_rect clip = list_clip_rect(list.frame);
		gfx_clip(clip.x, clip.y, clip.w, clip.h);
		draw_adding(&look);
		gfx_unclip();
	}
	else if (!look.count) {
		ui_rect row = list_row_rect_in(list.frame, 0);
		ui_text(&end_text, row.x, row.y + row.h / 2, TXT_CUERPO,
		        COL_TEXTO_2);
	}
	draw_header(&look);

	ui_hint hints[GLYPH_COUNT];
	int n = 0;
	if (focused_track() >= 0)
		hints[n++] = (ui_hint){ &letter_text[GLYPH_A], &hint_play,
		                        glyph_colors[GLYPH_A],
		                        look.glyph[GLYPH_A], NULL, KEY_A, 0 };
	if (removable())
		hints[n++] = (ui_hint){ &letter_text[GLYPH_X], &hint_remove,
		                        glyph_colors[GLYPH_X], look.glyph[GLYPH_X],
		                        NULL, KEY_X, 0 };
	hints[n++] = (ui_hint){ &letter_text[GLYPH_B], &hint_back,
	                        glyph_colors[GLYPH_B], look.glyph[GLYPH_B], NULL, KEY_B, 0 };
	/* After the rows: nudged and dragged ones slide under it. */
	ui_button_bar(list_hints_rect(), hints, n);

	if (look.bubble >= 0) {
		C2D_Image icon = icon_image(!bubble_ok ? (armed >= 0 ? ICON_DELETE
		                                                      : ICON_ERROR)
		                            : bubble_id == STR_LANG_NAME
		                                  ? ICON_LANGUAGE : ICON_NOTE);
		ui_bubble(list_bubble_rect(ui_bubble_content_width(&bubble_text)),
		          &icon, &bubble_text);
	}

	drawn = look;
	drawn_valid = true;
}
