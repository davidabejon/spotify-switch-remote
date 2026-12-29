#include "view_player.h"

#include "draw.h"
#include "icons.h"
#include "list_logic.h"
#include "login_logic.h"    /* login_notice_height */
#include "marquee_logic.h"
#include "player_logic.h"
#include "press_logic.h"
#include "theme.h"
#include "thumbs.h"
#include "top_lyrics.h"
#include "ui.h"
#include "ui_font.h"

#include <citro2d.h>

#include <stdio.h>
#include <string.h>

#define STATIC_GLYPHS 768
/* The title, artist and album whole, the queue button and up next. */
#define TRACK_GLYPHS ((3 + 2 * UPNEXT_ROWS) * UI_FIELD_SIZE + 32)
#define TIME_GLYPHS 32
#define SCRATCH_GLYPHS UI_FIELD_SIZE

/* Touch control ids: the controls are their player_control, the links
 * LINK_CONTROL + their player_link, then the download and lyrics buttons,
 * and UPNEXT_CONTROL + the row under "Up next". */
#define LINK_CONTROL 10
#define SAVE_CONTROL 20
#define LYRICS_CONTROL 21
#define DEVICES_CONTROL 22
#define VOLUME_DOWN_CONTROL 23
#define VOLUME_UP_CONTROL 24
#define UPNEXT_CONTROL 30

/* A row's text, right of its cover. */
#define UPNEXT_TEXT_X (SP_1 + THUMB_SIZE + SP_2)

/* The button bar (STYLES.md 5.6). */
enum { GLYPH_A, GLYPH_B, GLYPH_X, GLYPH_Y, GLYPH_COUNT };
static const char *const glyph_letters[GLYPH_COUNT] = { "A", "B", "X", "Y" };
static const u32 glyph_colors[GLYPH_COUNT] = { COL_BTN_A, COL_BTN_B,
                                               COL_BTN_X, COL_BTN_Y };

static C2D_TextBuf static_buf, track_buf, time_buf, scratch_buf;

static C2D_Text idle_text, stage_text, upnext_title;
static C2D_Text failed_title, failed_body, seek_wait_text;
static C2D_Text letter_text[GLYPH_COUNT];
static C2D_Text hint_pause, hint_play, hint_retry, hint_back, hint_lyrics;
static C2D_Text hint_queue, hint_volume, hint_devices;
static C2D_Text devices_key;
static C2D_Text device_text, minus_text, plus_text;
static C2D_Text title_text, artist_text, album_text, queue_text;
static C2D_Text elapsed_text, duration_text, saved_text;
static C2D_Text next_name[UPNEXT_ROWS], next_artist[UPNEXT_ROWS];
static thumbs_client next_thumbs;
static char next_urls[UPNEXT_ROWS][80];
/* The links' texts (title, artist, album) as parsed: each one's width, the
 * room it has, and when their marquees (5.15) started. */
static int text_w[PLAYER_LINK_COUNT], box_w[PLAYER_LINK_COUNT];
static u64 parsed_ms;

/* What was parsed, to parse again only on a change. */
static lang_id parsed_lang = LANG_COUNT;
static str_id parsed_stage = STR_COUNT;
static char parsed_error[256];
static unsigned parsed_serial = ~0u;
static int parsed_index = -1, parsed_count = -1;
static unsigned parsed_elapsed = ~0u, parsed_duration = ~0u;
static int parsed_saved = -1;
static int parsed_next[UPNEXT_ROWS], parsed_next_count = -1;

static char info_error[256];
static player_info info = { .stage = STR_PLAYER_ART_LOADING,
                            .error = info_error };
/* 9: the download share follows the clock, not every frame; so does the
 * share of the track's own download to the card. */
static player_download_sample download;
static int saved_shown;

static press_state press_control[PLAYER_CONTROL_COUNT];
static press_state press_link[PLAYER_LINK_COUNT];
static press_state press_save, press_lyrics;
static press_state press_devices, press_volume[2];
/* What parse_static's idle message and device line were parsed from. */
static char parsed_device[192], parsed_idle[192];
static press_state press_next[UPNEXT_ROWS];
static press_state press_glyph[GLYPH_COUNT];
static touch_track touch = { -1 };
static player_action pending = PLAYER_ACTION_NONE;
static const press_state *pending_press;
static int loader_frames;
/* The bubble (5.9) after touching the progress bar before the whole track
 * has downloaded, or after X (view_player_notice): frames shown, or -1;
 * what it says, and whether that is good news or a refusal. */
static int bubble_frames = -1;
static str_id bubble_id = STR_PLAYER_SEEK_WAIT;
static bool bubble_ok;

static void show_bubble(str_id text, bool ok)
{
	if (text != bubble_id)
		parsed_stage = STR_COUNT;   /* parse_static parses it again */
	bubble_id = text;
	bubble_ok = ok;
	bubble_frames = 0;
}
/* The stylus on the progress bar: dragging its handle (the track moves
 * when it lifts), or still down on a bar that went away (a new track),
 * spent until it lifts. */
typedef enum { DRAG_NONE, DRAG_SEEK, DRAG_SPENT } drag_kind;
static drag_kind drag = DRAG_NONE;
static int drag_value;     /* thousandths along the bar */
static int action_value;   /* for view_player_value */

typedef struct {
	player_phase phase;
	unsigned serial;
	int index, count;
	str_id stage;
	bool paused;
	unsigned elapsed, duration, download;
	int seek;               /* the handle dragged, in thousandths, or -1 */
	bool seekable;          /* without it the bar has no handle */
	bool control[PLAYER_CONTROL_COUNT];
	bool has_prev, has_next, shuffle, shuffle_usable;
	queue_repeat repeat;
	bool remote, volume_usable, devices_pressed, volume_pressed[2];
	int volume;
	bool link[PLAYER_LINK_COUNT];
	int rolls[PLAYER_LINK_COUNT];   /* -1: a text that fits, or none */
	bool glyph[GLYPH_COUNT];
	dl_button saved;
	int saved_pct;
	bool save_pressed;
	bool offline;
	int loader_step;
	int next_count, next[UPNEXT_ROWS], thumbs;
	bool next_pressed[UPNEXT_ROWS];
	bool lyrics, lyrics_pressed, touch_mode;
	str_id bubble;          /* the bubble's text, STR_COUNT when none */
} player_look;
static player_look drawn;
static bool drawn_valid;

/* --- Lifetime --------------------------------------------------------- */

bool view_player_init(void)
{
	static_buf = C2D_TextBufNew(STATIC_GLYPHS);
	track_buf = C2D_TextBufNew(TRACK_GLYPHS);
	time_buf = C2D_TextBufNew(TIME_GLYPHS);
	scratch_buf = C2D_TextBufNew(SCRATCH_GLYPHS);
	if (!static_buf || !track_buf || !time_buf || !scratch_buf) {
		view_player_exit();
		return false;
	}
	return true;
}

void view_player_exit(void)
{
	C2D_TextBuf *bufs[] = { &static_buf, &track_buf, &time_buf,
	                        &scratch_buf };
	for (size_t i = 0; i < sizeof(bufs) / sizeof(bufs[0]); i++) {
		if (*bufs[i])
			C2D_TextBufDelete(*bufs[i]);
		*bufs[i] = NULL;
	}
}

void view_player_enter(void)
{
	for (int i = 0; i < PLAYER_CONTROL_COUNT; i++)
		press_reset(&press_control[i]);
	for (int i = 0; i < PLAYER_LINK_COUNT; i++)
		press_reset(&press_link[i]);
	press_reset(&press_save);
	press_reset(&press_lyrics);
	press_reset(&press_devices);
	press_reset(&press_volume[0]);
	press_reset(&press_volume[1]);
	for (int i = 0; i < UPNEXT_ROWS; i++)
		press_reset(&press_next[i]);
	for (int i = 0; i < GLYPH_COUNT; i++)
		press_reset(&press_glyph[i]);
	touch.target = -1;
	pending = PLAYER_ACTION_NONE;
	pending_press = NULL;
	drag = DRAG_NONE;
	bubble_frames = -1;
	drawn_valid = false;
	/* A rolling text starts from rest again. */
	parsed_ms = osGetTime();
}

void view_player_set(const player_info *next)
{
	bool tick = next->elapsed_s != info.elapsed_s ||
	            next->phase != info.phase || next->serial != info.serial;
	/* The handle belonged to the track it was dragged on. */
	if (drag == DRAG_SEEK &&
	    (!next->seekable || next->serial != info.serial))
		drag = DRAG_SPENT;
	/* Once a second even while paused: the card's download goes on. */
	static int saved_frames;
	if (tick || next->saved != info.saved || ++saved_frames >= 60) {
		saved_frames = 0;
		saved_shown = next->saved == DL_BUTTON_PROGRESS ? next->saved_pct
		                                                : 0;
	}
	info = *next;
	snprintf(info_error, sizeof(info_error), "%s",
	         next->error ? next->error : "");
	info.error = info_error;
	player_sample_download(&download, tick, info.download_pct);
}

/* --- Text ------------------------------------------------------------- */

static void parse(C2D_Text *text, C2D_TextBuf buf, const char *string)
{
	ui_parse(text, buf, string);
	C2D_TextOptimize(text);
}

static void parse_fitted(C2D_Text *text, C2D_TextBuf buf, const char *string,
                         float scale, int width)
{
	ui_parse_fitted(text, buf, scratch_buf, string, scale, width);
}

/* A link's text starts at its zone's left edge: the zone only makes the
 * touch target TOUCH_MIN high. */
static ui_rect link_rect(int link)
{
	return player_link_rect(link, text_w[PLAYER_LINK_ARTIST]);
}

static int link_text_width(int link)
{
	return link_rect(link).w;
}

/* The device line: its icon, the name and a chevron, which say it opens
 * the list. No wider than the column left of the panel, where it goes
 * with a failed track. */
#define CHEVRON_W 7
#define DEVICE_LINE_EXTRA (ICON_S + 2 * SP_1 + CHEVRON_W)
#define DEVICE_TEXT_W (GFX_PANEL_X - PLAYER_LEFT - DEVICE_LINE_EXTRA)

/* Where the music plays, now. With nothing playing the message over the
 * line says the rest, so only the name. */
static void device_line(char *out, size_t size)
{
	if (!info.remote)
		snprintf(out, size, "%s", tr(STR_DEVICES_THIS));
	else if (info.phase == PLAYER_PHASE_IDLE)
		snprintf(out, size, "%s", info.device);
	else if (info.volume_usable)
		snprintf(out, size, tr(STR_REMOTE_VOLUME_FMT), info.device,
		         info.volume);
	else
		snprintf(out, size, tr(STR_REMOTE_PLAYING_ON_FMT), info.device);
}

static const char *idle_message(void)
{
	return info.idle_note ? info.idle_note : tr(STR_PLAYER_IDLE);
}

/* True once either differs from what is on the screen. */
static bool device_text_stale(void)
{
	char line[sizeof(parsed_device)];
	device_line(line, sizeof(line));
	return strcmp(parsed_device, line) != 0 ||
	       strcmp(parsed_idle, idle_message()) != 0;
}

static void parse_static(void)
{
	C2D_TextBufClear(static_buf);
	device_line(parsed_device, sizeof(parsed_device));
	snprintf(parsed_idle, sizeof(parsed_idle), "%s", idle_message());
	parse_fitted(&idle_text, static_buf, parsed_idle, TXT_CUERPO,
	             SCREEN_BOTTOM_W);
	parse_fitted(&device_text, static_buf, parsed_device, TXT_META,
	             DEVICE_TEXT_W);
	parse(&hint_devices, static_buf, tr(STR_DEVICES));
	parse(&devices_key, static_buf, "RS");
	parse(&minus_text, static_buf, "-");
	parse(&plus_text, static_buf, "+");
	parse(&hint_volume, static_buf, tr(STR_HINT_VOLUME));
	parse(&stage_text, static_buf, tr(info.stage));
	parse(&upnext_title, static_buf, tr(STR_PLAYER_UP_NEXT));
	ui_rect notice = player_notice_rect();
	parse_fitted(&failed_title, static_buf, tr(STR_PLAYER_FAILED_TITLE),
	             TXT_CABEZA, notice.w - 2 * SP_3 - ICON_S - SP_1);
	parse_fitted(&seek_wait_text, static_buf, tr(bubble_id),
	             TXT_CUERPO,
	             SCREEN_BOTTOM_W - 2 * SP_2 - 2 * SP_3 - ICON_S - SP_1);
	parse(&failed_body, static_buf,
	      info.error[0] ? info.error : tr(STR_PLAYER_INTERRUPTED));
	for (int i = 0; i < GLYPH_COUNT; i++)
		parse(&letter_text[i], static_buf, glyph_letters[i]);
	parse(&hint_pause, static_buf, tr(STR_HINT_PAUSE));
	parse(&hint_play, static_buf, tr(STR_HINT_PLAY));
	parse(&hint_retry, static_buf, tr(STR_HINT_RETRY));
	parse(&hint_back, static_buf, tr(STR_HINT_BACK));
	parse(&hint_lyrics, static_buf, tr(STR_HINT_LYRICS));
	parse(&hint_queue, static_buf, tr(STR_HINT_QUEUE));
}

/* A link's whole string: one wider than `width` rolls inside it instead of
 * being cut. */
static void parse_link(int link, C2D_Text *text, const char *string,
                       float scale, int width)
{
	parse(text, track_buf, string);
	text_w[link] = ui_px_ceil(ui_text_width(text, scale));
	box_w[link] = width;
}

static void parse_track(void)
{
	C2D_TextBufClear(track_buf);
	if (!info.track)
		return;
	char queue[32];
	snprintf(queue, sizeof(queue), "%s %d/%d", tr(STR_HINT_QUEUE),
	         info.index + 1, info.count);
	parse_fitted(&queue_text, track_buf, queue, TXT_META,
	             PLAYER_QUEUE_W - GLYPH_H - 2 * SP_1);
	/* A button's label, not a link's text: it never rolls. */
	text_w[PLAYER_LINK_QUEUE] = 0;
	box_w[PLAYER_LINK_QUEUE] = PLAYER_QUEUE_W;
	const char *urls[UPNEXT_ROWS];
	int room = PLAYER_COL_W - UPNEXT_TEXT_X - SP_2;
	for (int i = 0; i < info.next_count; i++) {
		const sp_track *next = info.next[i];
		parse_fitted(&next_name[i], track_buf,
		             next->name[0] ? next->name : tr(STR_UNTITLED),
		             TXT_CUERPO, room);
		parse_fitted(&next_artist[i], track_buf,
		             next->artist[0] ? next->artist
		                             : tr(STR_UNKNOWN_ARTIST),
		             TXT_META, room);
		/* Copies: the queue may move under the pool's pointers. */
		snprintf(next_urls[i], sizeof(next_urls[i]), "%s",
		         next->art_small);
		urls[i] = next_urls[i];
	}
	thumbs_client_set(&next_thumbs, urls, info.next_count);
	const char *name = info.track->name[0] ? info.track->name
	                                       : tr(STR_UNTITLED);
	const char *artist = info.track->artist[0] ? info.track->artist
	                                           : tr(STR_UNKNOWN_ARTIST);
	const char *album = info.track->album[0] ? info.track->album
	                                         : tr(STR_UNKNOWN_ALBUM);
	parse_link(PLAYER_LINK_TRACK, &title_text, name, TXT_PLAYER_TITLE,
	           link_text_width(PLAYER_LINK_TRACK));
	parse_link(PLAYER_LINK_ARTIST, &artist_text, artist, TXT_PLAYER_ARTIST,
	           0);
	box_w[PLAYER_LINK_ARTIST] = link_text_width(PLAYER_LINK_ARTIST);
	parse_link(PLAYER_LINK_ALBUM, &album_text, album, TXT_PLAYER_ALBUM,
	           link_text_width(PLAYER_LINK_ALBUM));
}

/* The time by the progress bar: where the dragged handle would take the
 * track, else where it is. */
static unsigned shown_elapsed(void)
{
	if (drag == DRAG_SEEK)
		return (unsigned)((unsigned long long)info.duration_s *
		                  (unsigned)drag_value / 1000u);
	return info.elapsed_s;
}

static void parse_times(void)
{
	C2D_TextBufClear(time_buf);
	char text[16];
	player_format_time(shown_elapsed(), text, sizeof(text));
	parse(&elapsed_text, time_buf, text);
	player_format_time(info.duration_s, text, sizeof(text));
	parse(&duration_text, time_buf, text);
	snprintf(text, sizeof(text), "%d%%", saved_shown);
	parse(&saved_text, time_buf, text);
}

static void ensure_parsed(void)
{
	bool lang_changed = parsed_lang != lang_get();
	if (lang_changed || parsed_stage != info.stage ||
	    device_text_stale() ||
	    strcmp(parsed_error, info.error) != 0) {
		parse_static();
		parsed_stage = info.stage;
		snprintf(parsed_error, sizeof(parsed_error), "%s", info.error);
	}
	bool next_changed = parsed_next_count != info.next_count;
	for (int i = 0; i < info.next_count; i++)
		next_changed |= parsed_next[i] != info.next_track[i];
	if (lang_changed || next_changed || parsed_serial != info.serial ||
	    parsed_index != info.index || parsed_count != info.count) {
		parsed_next_count = info.next_count;
		for (int i = 0; i < info.next_count; i++)
			parsed_next[i] = info.next_track[i];
		/* The marquees restart with the track, not when the queue
		 * grows under it. */
		if (lang_changed || parsed_serial != info.serial)
			parsed_ms = osGetTime();
		parse_track();
		parsed_serial = info.serial;
		parsed_index = info.index;
		parsed_count = info.count;
	}
	if (parsed_elapsed != shown_elapsed() ||
	    parsed_duration != info.duration_s || parsed_saved != saved_shown) {
		parse_times();
		parsed_elapsed = shown_elapsed();
		parsed_duration = info.duration_s;
		parsed_saved = saved_shown;
	}
	parsed_lang = lang_get();
}

/* --- State ------------------------------------------------------------ */

/* The controls, and with them the bars, are on screen. */
static bool has_controls(void)
{
	return info.phase == PLAYER_PHASE_PLAYING ||
	       info.phase == PLAYER_PHASE_FINISHED ||
	       info.phase == PLAYER_PHASE_RESTORED;
}

/* Previous and next also answer while a track loads and once it failed:
 * neither leaves the queue stuck on it. */
static bool has_skips(void)
{
	return has_controls() || info.phase == PLAYER_PHASE_LOADING ||
	       info.phase == PLAYER_PHASE_FAILED;
}

/* The failed track's notice, as tall as it always was, taller for a long
 * explanation. After ensure_parsed. */
static ui_rect failed_notice_rect(void)
{
	ui_rect notice = player_notice_rect();
	int fitted = login_notice_height(
		ui_px_ceil(ui_text_width(&failed_body, TXT_CUERPO)),
		notice.w - 2 * SP_3, ui_line_height(TXT_CUERPO),
		player_notice_max_h());
	if (fitted > notice.h)
		notice.h = fitted;
	return notice;
}

/* Its skip buttons show when the notice leaves them room; a long one has
 * the screen, and the D-pad still skips. */
static bool failed_skips_fit(void)
{
	/* The account's refusal has the whole screen, and no other track to
	 * skip to. */
	if (info.refused)
		return false;
	ui_rect notice = failed_notice_rect();
	return notice.y + notice.h + SP_1 <=
	       player_failed_skip_rect(PLAYER_CONTROL_PREV).y;
}

/* The control under (x, y) where this phase draws it. */
static int hit_control(int x, int y)
{
	if (info.phase != PLAYER_PHASE_FAILED)
		return player_hit_test(x, y);
	for (int i = PLAYER_CONTROL_PREV; i <= PLAYER_CONTROL_NEXT; i++)
		if (i != PLAYER_CONTROL_PLAY && failed_skips_fit() &&
		    ui_rect_contains(player_failed_skip_rect(i), x, y))
			return i;
	return PLAYER_CONTROL_NONE;
}

static bool control_enabled(int control)
{
	switch (control) {
	case PLAYER_CONTROL_PREV:
		return has_skips() && info.has_prev;
	case PLAYER_CONTROL_NEXT:
		return has_skips() && info.has_next;
	case PLAYER_CONTROL_SHUFFLE:
		return has_controls() && info.shuffle_usable;
	default:
		return has_controls();
	}
}

/* There is a queue to open, whatever became of its track. Idle, what is
 * left of one belongs to a session that ended. */
static bool has_queue(void)
{
	return info.phase != PLAYER_PHASE_IDLE && info.count > 0;
}

/* A link answers while the track's text shows, the artist and the album
 * only when the track names them. */
static bool link_enabled(int link)
{
	if (!player_links_enabled(info.phase) || !info.track)
		return false;
	switch (link) {
	case PLAYER_LINK_ARTIST:
		return info.track->artist_uri[0] != '\0' && !info.offline;
	case PLAYER_LINK_ALBUM:
		return info.track->album_uri[0] != '\0' && !info.offline;
	default:
		return true;
	}
}

/* The download icon shows with the track's text; it acts, like X, while
 * the track is not on the card nor on its way there. */
static bool save_shown(void)
{
	return player_links_enabled(info.phase) && info.track;
}

static bool volume_shown(void)
{
	return info.remote && info.volume_usable &&
	       info.phase != PLAYER_PHASE_IDLE;
}

/* The middle of what the bars leave free, where the idle message goes. */
static int free_middle(void)
{
	return (TAB_H + SCREEN_H - BAR_H) / 2;
}

/* The device line, as touched and drawn: over the title; centred under
 * the message with nothing playing; with a failed track, in the transport
 * row's left end, clear of the notice. */
static ui_rect devices_rect(void)
{
	int w = DEVICE_LINE_EXTRA +
	        ui_px_ceil(ui_text_width(&device_text, TXT_META));
	ui_rect r = { PLAYER_COL_X,
	              player_link_rect(PLAYER_LINK_TRACK, 0).y - TOUCH_MIN + SP_1,
	              w, TOUCH_MIN };
	if (info.phase == PLAYER_PHASE_IDLE) {
		r.x = GFX_PANEL_X + (SCREEN_BOTTOM_W - w) / 2;
		r.y = free_middle();
	} else if (info.phase == PLAYER_PHASE_FAILED) {
		r.x = PLAYER_LEFT;
		r.y = PLAYER_CONTROLS_CY - TOUCH_MIN / 2;
	}
	return r;
}

/* The line's centre: over the title it sits low in its touch zone, clear
 * of up next. */
static int device_line_cy(ui_rect r)
{
	if (info.phase == PLAYER_PHASE_IDLE || info.phase == PLAYER_PHASE_FAILED)
		return r.y + r.h / 2;
	return player_device_cy();
}

static bool save_enabled(void)
{
	return save_shown() && !info.offline &&
	       (info.saved == DL_BUTTON_DOWNLOAD ||
	                        info.saved == DL_BUTTON_RETRY);
}

static player_look current_look(void)
{
	player_look look = {
		.phase = info.phase,
		.serial = info.serial,
		.index = info.index,
		.count = info.count,
		.has_prev = info.has_prev,
		.has_next = info.has_next,
		.shuffle = info.shuffle,
		.shuffle_usable = info.shuffle_usable,
		.repeat = info.repeat,
		.remote = info.remote,
		.volume_usable = volume_shown(),
		.volume = info.volume,
		.devices_pressed = press_down(&press_devices),
		.volume_pressed = { press_down(&press_volume[0]),
		                    press_down(&press_volume[1]) },
		.stage = info.stage,
		.paused = info.paused,
		.elapsed = shown_elapsed(),
		.duration = info.duration_s,
		.seek = drag == DRAG_SEEK ? drag_value : -1,
		.seekable = info.seekable,
		.download = download.shown,
		.loader_step = info.phase == PLAYER_PHASE_LOADING
		               ? loader_frames / LOADER_STEP : 0,
		.bubble = bubble_frames >= 0 ? bubble_id : STR_COUNT,
		.saved = save_shown() ? info.saved : (dl_button)-1,
		.offline = info.offline,
		.saved_pct = saved_shown,
		.save_pressed = press_down(&press_save),
		.next_count = info.next_count,
		.thumbs = next_thumbs.synced ? next_thumbs.serial + 1 : 0,
		.lyrics = top_lyrics_visible(),
		.lyrics_pressed = press_down(&press_lyrics),
		.touch_mode = nx_touch_mode(),
	};
	for (int i = 0; i < UPNEXT_ROWS; i++) {
		look.next[i] = i < info.next_count ? info.next_track[i] : -1;
		look.next_pressed[i] = press_down(&press_next[i]);
	}
	for (int i = 0; i < PLAYER_CONTROL_COUNT; i++)
		look.control[i] = press_down(&press_control[i]);
	/* Only where the track's text shows: nothing else rolls. */
	bool texts = player_links_enabled(info.phase) && info.track;
	unsigned ms = (unsigned)(osGetTime() - parsed_ms);
	for (int i = 0; i < PLAYER_LINK_COUNT; i++) {
		look.link[i] = press_down(&press_link[i]);
		look.rolls[i] = texts ? marquee_roll(ms, text_w[i], box_w[i]) : -1;
	}
	for (int i = 0; i < GLYPH_COUNT; i++)
		look.glyph[i] = press_down(&press_glyph[i]);
	return look;
}

static bool same_look(const player_look *a, const player_look *b)
{
	if (a->phase != b->phase || a->serial != b->serial ||
	    a->index != b->index || a->count != b->count ||
	    a->stage != b->stage || a->paused != b->paused ||
	    a->elapsed != b->elapsed || a->duration != b->duration ||
	    a->download != b->download || a->next_count != b->next_count ||
	    a->thumbs != b->thumbs || a->lyrics != b->lyrics ||
	    a->lyrics_pressed != b->lyrics_pressed ||
	    a->touch_mode != b->touch_mode ||
	    a->seek != b->seek || a->loader_step != b->loader_step ||
	    a->bubble != b->bubble || a->saved != b->saved ||
	    a->saved_pct != b->saved_pct || a->save_pressed != b->save_pressed ||
	    a->offline != b->offline || a->seekable != b->seekable ||
	    a->has_prev != b->has_prev || a->has_next != b->has_next ||
	    a->shuffle != b->shuffle || a->remote != b->remote ||
	    a->volume_usable != b->volume_usable || a->volume != b->volume ||
	    a->devices_pressed != b->devices_pressed ||
	    a->volume_pressed[0] != b->volume_pressed[0] ||
	    a->volume_pressed[1] != b->volume_pressed[1] ||
	    a->shuffle_usable != b->shuffle_usable || a->repeat != b->repeat)
		return false;
	for (int i = 0; i < PLAYER_CONTROL_COUNT; i++)
		if (a->control[i] != b->control[i])
			return false;
	/* 9: the links repaint on being pressed and released, and as a text
	 * that rolls moves. */
	for (int i = 0; i < PLAYER_LINK_COUNT; i++)
		if (a->link[i] != b->link[i] || a->rolls[i] != b->rolls[i])
			return false;
	for (int i = 0; i < UPNEXT_ROWS; i++)
		if (a->next[i] != b->next[i] ||
		    a->next_pressed[i] != b->next_pressed[i])
			return false;
	for (int i = 0; i < GLYPH_COUNT; i++)
		if (a->glyph[i] != b->glyph[i])
			return false;
	return true;
}

static void tick(void)
{
	for (int i = 0; i < PLAYER_CONTROL_COUNT; i++)
		press_tick(&press_control[i]);
	for (int i = 0; i < PLAYER_LINK_COUNT; i++)
		press_tick(&press_link[i]);
	press_tick(&press_save);
	press_tick(&press_lyrics);
	press_tick(&press_devices);
	press_tick(&press_volume[0]);
	press_tick(&press_volume[1]);
	for (int i = 0; i < UPNEXT_ROWS; i++)
		press_tick(&press_next[i]);
	for (int i = 0; i < GLYPH_COUNT; i++)
		press_tick(&press_glyph[i]);
	if (info.phase == PLAYER_PHASE_LOADING)
		loader_frames++;
	/* 5.9: shown BUBBLE_SHOW frames, gone without a transition. */
	if (bubble_frames >= 0 && ++bubble_frames >= BUBBLE_SHOW)
		bubble_frames = -1;
}

/* --- Input ------------------------------------------------------------ */

static player_action link_action(int link)
{
	switch (link) {
	case PLAYER_LINK_ARTIST:
		return PLAYER_ACTION_OPEN_ARTIST;
	case PLAYER_LINK_ALBUM:
		return PLAYER_ACTION_OPEN_ALBUM;
	case PLAYER_LINK_QUEUE:
		return PLAYER_ACTION_OPEN_QUEUE;
	default:
		return PLAYER_ACTION_OPEN_TRACK;
	}
}

static player_action control_action(int control)
{
	switch (control) {
	case PLAYER_CONTROL_PREV:
		return PLAYER_ACTION_PREV;
	case PLAYER_CONTROL_NEXT:
		return PLAYER_ACTION_NEXT;
	case PLAYER_CONTROL_SHUFFLE:
		return PLAYER_ACTION_SHUFFLE;
	case PLAYER_CONTROL_REPEAT:
		return PLAYER_ACTION_REPEAT;
	default:
		return PLAYER_ACTION_TOGGLE;
	}
}

/* Pausing answers in the same frame (6.8), as do shuffle and repeat;
 * anything that loads a track takes the screens over, so it waits for the
 * press to be seen. */
static bool loads_track(player_action action)
{
	if (action == PLAYER_ACTION_SHUFFLE || action == PLAYER_ACTION_REPEAT)
		return false;
	/* Another device's answer is shown, not waited for. */
	if (info.remote)
		return false;
	return action != PLAYER_ACTION_TOGGLE ||
	       info.phase != PLAYER_PHASE_PLAYING;
}

static void queue(player_action action, const press_state *press)
{
	pending = action;
	pending_press = press;
}

static void release_keys(u32 up)
{
	if (touch.target < 0) {
		if (up & KEY_A)
			press_end(&press_control[PLAYER_CONTROL_PLAY]);
		if (up & KEY_DLEFT)
			press_end(&press_control[PLAYER_CONTROL_PREV]);
		if (up & KEY_DRIGHT)
			press_end(&press_control[PLAYER_CONTROL_NEXT]);
	}
	if (up & KEY_A)
		press_end(&press_glyph[GLYPH_A]);
	if (up & KEY_B)
		press_end(&press_glyph[GLYPH_B]);
	if (up & KEY_X)
		press_end(&press_glyph[GLYPH_X]);
	if (up & KEY_Y)
		press_end(&press_glyph[GLYPH_Y]);
	if (up & KEY_DUP)
		press_end(&press_volume[1]);
	if (up & KEY_DDOWN)
		press_end(&press_volume[0]);
	if (up & KEY_RSTICK)
		press_end(&press_devices);
}

/* The stylus in canvas units, which this view lays out in: hidTouchRead
 * counts from the panel's edge. */
static void read_touch(int *x, int *y)
{
	touchPosition pos;
	hidTouchRead(&pos);
	*x = pos.px + GFX_PANEL_X;
	*y = pos.py;
}

/* Returns the action to run now, if any; sets `*owned` while the stylus
 * owns the input. */
static player_action handle_touch(u32 down, u32 held, u32 up, bool *owned)
{
	int hit = -1;
	if (held & KEY_TOUCH) {
		int x, y;
		read_touch(&x, &y);
		hit = hit_control(x, y);
		if (hit >= 0 && !control_enabled(hit))
			hit = -1;
		if (hit < 0 &&
		    ui_rect_contains(devices_rect(), x, y))
			hit = DEVICES_CONTROL;
		if (hit < 0 && volume_shown()) {
			if (ui_rect_contains(player_volume_rect(-1), x, y))
				hit = VOLUME_DOWN_CONTROL;
			else if (ui_rect_contains(player_volume_rect(1), x, y))
				hit = VOLUME_UP_CONTROL;
		}
		if (hit < 0) {
			bool enabled[PLAYER_LINK_COUNT];
			for (int i = 0; i < PLAYER_LINK_COUNT; i++)
				enabled[i] = link_enabled(i);
			int link = player_link_hit(x, y, text_w[PLAYER_LINK_ARTIST],
			                           enabled);
			if (link >= 0)
				hit = LINK_CONTROL + link;
			else if (save_enabled() &&
			         ui_rect_contains(player_download_rect(), x, y))
				hit = SAVE_CONTROL;
			else if (save_shown() &&
			         ui_rect_contains(player_lyrics_rect(), x, y))
				hit = LYRICS_CONTROL;
			for (int i = 0; hit < 0 && i < info.next_count; i++)
				if (player_links_enabled(info.phase) &&
				    ui_rect_contains(player_upnext_rect(i), x, y))
					hit = UPNEXT_CONTROL + i;
		}
	}
	int control = -1;
	touch_event event = touch_track_update(&touch, (down & KEY_TOUCH) != 0,
	                                       (held & KEY_TOUCH) != 0,
	                                       (up & KEY_TOUCH) != 0, hit,
	                                       &control);
	player_action now = PLAYER_ACTION_NONE;
	if (event == TOUCH_NONE || control < 0) {
		*owned = touch.target >= 0;
		return now;
	}
	if (control >= DEVICES_CONTROL && control <= VOLUME_UP_CONTROL) {
		press_state *press = control == DEVICES_CONTROL
			? &press_devices
			: &press_volume[control - VOLUME_DOWN_CONTROL];
		if (event == TOUCH_PRESS) {
			press_begin(press);
		} else if (event == TOUCH_CANCEL) {
			press_cancel(press);
		} else {
			press_end(press);
			if (control == DEVICES_CONTROL) {
				queue(PLAYER_ACTION_DEVICES, press);
			} else {
				action_value = control == VOLUME_UP_CONTROL ? 1 : -1;
				now = PLAYER_ACTION_VOLUME;
			}
		}
		*owned = touch.target >= 0;
		return now;
	}
	bool save = control == SAVE_CONTROL;
	bool lyrics = control == LYRICS_CONTROL;
	bool row = control >= UPNEXT_CONTROL;
	bool link = !save && !lyrics && !row && control >= LINK_CONTROL;
	press_state *press = save ? &press_save
	                     : lyrics ? &press_lyrics
	                     : row ? &press_next[control - UPNEXT_CONTROL]
	                     : link ? &press_link[control - LINK_CONTROL]
	                            : &press_control[control];
	switch (event) {
	case TOUCH_PRESS:
		press_begin(press);
		break;
	case TOUCH_CANCEL:
		press_cancel(press);
		break;
	case TOUCH_ACTIVATE: {
		press_end(press);
		if (save) {
			queue(PLAYER_ACTION_DOWNLOAD, press);
			break;
		}
		if (lyrics) {
			now = PLAYER_ACTION_LYRICS;
			break;
		}
		if (row) {
			int i = control - UPNEXT_CONTROL;
			if (i < info.next_count) {
				action_value = info.next_track[i];
				queue(PLAYER_ACTION_JUMP, press);
			}
			break;
		}
		if (link) {
			/* A detail takes the screen over: once the press is seen. */
			queue(link_action(control - LINK_CONTROL), press);
			break;
		}
		player_action action = control_action(control);
		if (loads_track(action))
			queue(action, &press_control[control]);
		else
			now = action;
		break;
	}
	case TOUCH_NONE:
		break;
	}
	*owned = touch.target >= 0;
	return now;
}

/* The stylus on the progress bar, before the buttons and links: a press in
 * its zone (player_logic.h) drags it until the stylus lifts, wherever it
 * goes meanwhile. Returns the action to run now; sets `*owned` while a drag
 * has the input. */
static player_action handle_bar(u32 down, u32 held, bool *owned)
{
	*owned = false;
	int x, y;
	if (drag == DRAG_NONE) {
		if (!(down & KEY_TOUCH) || touch.target >= 0)
			return PLAYER_ACTION_NONE;
		read_touch(&x, &y);
		if (!ui_rect_contains(player_seek_zone(), x, y))
			return PLAYER_ACTION_NONE;
		if (info.seekable) {
			drag = DRAG_SEEK;
		} else if (info.phase == PLAYER_PHASE_PLAYING) {
			/* Still downloading: the track cannot move yet. The press
			 * is spent and a bubble says to wait for 100%. */
			drag = DRAG_SPENT;
			show_bubble(STR_PLAYER_SEEK_WAIT, false);
		} else {
			return PLAYER_ACTION_NONE;
		}
		drag_value = -1;
	}
	*owned = true;
	if (!(held & KEY_TOUCH)) {
		/* Lifted: there is no position this frame, the last one counts. */
		drag_kind was = drag;
		drag = DRAG_NONE;
		if (was == DRAG_SEEK && drag_value >= 0) {
			action_value = drag_value;
			return PLAYER_ACTION_SEEK;
		}
		return PLAYER_ACTION_NONE;
	}
	if (drag == DRAG_SEEK) {
		read_touch(&x, &y);
		drag_value = player_bar_permille(player_progress_rect(), x);
	}
	return PLAYER_ACTION_NONE;
}

/* A physical button on a control (6.5): the control shows the press. */
static player_action press_key(int control, int glyph)
{
	press_begin(&press_control[control]);
	if (glyph >= 0)
		press_begin(&press_glyph[glyph]);
	player_action action = control_action(control);
	if (!loads_track(action))
		return action;
	queue(action, &press_control[control]);
	return PLAYER_ACTION_NONE;
}

player_action view_player_update(u32 down)
{
	u32 held = hidKeysHeld();
	u32 up = hidKeysUp();
	ensure_parsed();
	thumbs_client_frame(&next_thumbs);
	tick();
	release_keys(up);

	if (pending != PLAYER_ACTION_NONE) {
		if (!press_shown(pending_press))
			return PLAYER_ACTION_NONE;
		player_action action = pending;
		pending = PLAYER_ACTION_NONE;
		pending_press = NULL;
		return action;
	}

	bool owned;
	player_action bar = handle_bar(down, held, &owned);
	if (owned)
		return bar;
	player_action now = handle_touch(down, held, up, &owned);
	if (now != PLAYER_ACTION_NONE || owned || pending != PLAYER_ACTION_NONE)
		return now;

	if (down & KEY_A) {
		if (info.phase == PLAYER_PHASE_FAILED) {
			/* No control on screen: the glyph shows the press. */
			press_begin(&press_glyph[GLYPH_A]);
			queue(PLAYER_ACTION_TOGGLE, &press_glyph[GLYPH_A]);
			return PLAYER_ACTION_NONE;
		}
		if (control_enabled(PLAYER_CONTROL_PLAY))
			return press_key(PLAYER_CONTROL_PLAY, GLYPH_A);
	}
	/* The D-pad only: the Circle Pad scrolls the lyrics, and a diagonal
	 * must not skip the track. */
	if ((down & KEY_DLEFT) && control_enabled(PLAYER_CONTROL_PREV))
		return press_key(PLAYER_CONTROL_PREV, -1);
	if ((down & KEY_DRIGHT) && control_enabled(PLAYER_CONTROL_NEXT))
		return press_key(PLAYER_CONTROL_NEXT, -1);
	if (down & KEY_B) {
		press_begin(&press_glyph[GLYPH_B]);
		queue(PLAYER_ACTION_BACK, &press_glyph[GLYPH_B]);
		return PLAYER_ACTION_NONE;
	}
	if (down & KEY_RSTICK) {
		press_begin(&press_devices);
		queue(PLAYER_ACTION_DEVICES, &press_devices);
		return PLAYER_ACTION_NONE;
	}
	if ((down & (KEY_DUP | KEY_DDOWN)) && volume_shown()) {
		action_value = (down & KEY_DUP) ? 1 : -1;
		press_begin(&press_volume[action_value > 0]);
		return PLAYER_ACTION_VOLUME;
	}
	if (down & KEY_SELECT)
		return PLAYER_ACTION_LANGUAGE;
	if ((down & KEY_X) && save_shown()) {
		press_begin(&press_glyph[GLYPH_X]);
		return PLAYER_ACTION_LYRICS;
	} else if ((down & KEY_Y) && has_queue()) {
		press_begin(&press_glyph[GLYPH_Y]);
		queue(PLAYER_ACTION_OPEN_QUEUE, &press_glyph[GLYPH_Y]);
	}
	return PLAYER_ACTION_NONE;
}

void view_player_notice(str_id text, bool ok)
{
	show_bubble(text, ok);
}

int view_player_value(void)
{
	return action_value;
}

bool view_player_dirty(void)
{
	if (!drawn_valid || parsed_lang != lang_get() || device_text_stale())
		return true;
	player_look look = current_look();
	return !same_look(&look, &drawn);
}

/* --- Drawing ---------------------------------------------------------- */

/* The account's refusal: it will not pass, so it is the whole screen's,
 * centred and large, over the ficha's logo too. */
#define REFUSED_TITLE_SCALE 1.1f
#define REFUSED_BODY_SCALE  0.9f

static void draw_refused(const C2D_Image *icon)
{
	ui_rect r = { PLAYER_LEFT, FICHA_TOP, PLAYER_RIGHT - PLAYER_LEFT,
	              FICHA_BOTTOM - FICHA_TOP };
	ui_rect face = ui_bevel_rect(r, COL_CORAL, COL_CORAL_LUZ,
	                             COL_CORAL_OSC, false);
	int width = face.w - 2 * SP_6;
	int line = ui_line_height(REFUSED_BODY_SCALE);
	/* Wrapping leaves each line a little short of the width. */
	int text = ui_px_ceil(ui_text_width(&failed_body,
	                                    REFUSED_BODY_SCALE));
	int lines = (text + text / 10) / width + 1;
	int title = ui_line_height(REFUSED_TITLE_SCALE);
	int height = ICON_S * 3 / 2 + SP_2 + title + SP_4 + lines * line;
	int y = face.y + (face.h - height) / 2;
	int cx = face.x + face.w / 2;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, COL_TINTA, 1.0f);
	C2D_DrawImageAt(*icon, cx - ICON_S * 3 / 4, y, 0.0f, &tint,
	                1.5f, 1.5f);
	y += ICON_S * 3 / 2 + SP_2;
	ui_text_centered(&failed_title, cx, y + title / 2, REFUSED_TITLE_SCALE,
	                 COL_TINTA);
	y += title + SP_4;
	ui_text_wrapped_centered(&failed_body, cx, y, REFUSED_BODY_SCALE,
	                         COL_TINTA, width);
}

/* A link (STYLES.md 5.14): text, not a button. At rest it is
 * plain text in `rest`; pressed (6.3) the text turns `lima` and gets a
 * BEVEL_W underline in the same colour, with no panel and no shift, so it
 * still reads as the text it was. `lima` is the accent that keeps 4.5:1
 * on both background tones (2.6). `roll` >= 0: a text wider than its room,
 * rolled that far inside it (5.15). */
static void draw_link(int link, const C2D_Text *text, float scale,
                      bool pressed, u32 rest, int roll)
{
	ui_rect zone = link_rect(link);
	int x = zone.x;
	int cy = zone.y + zone.h / 2;
	u32 ink = pressed ? COL_LIMA : rest;
	if (roll < 0)
		ui_text(text, x, cy, scale, ink);
	else
		ui_text_marquee(text, x, cy, scale, ink, box_w[link], roll,
		                CANVAS_W);
	if (pressed) {
		ui_rect line = { x, cy + ui_line_height(scale) / 2,
		                 roll < 0 ? text_w[link] : box_w[link], BEVEL_W };
		ui_fill(line, COL_LIMA);
	}
}

/* Where the track is in the downloads, still (9): an arrow to download
 * it (or try again), a clock while queued, the share while downloading,
 * a check once on the card. */
static void draw_saved(const player_look *look)
{
	ui_rect r = player_download_rect();
	bool wants = look->saved == DL_BUTTON_DOWNLOAD ||
	             look->saved == DL_BUTTON_RETRY;
	ui_control_look button = {
		.pressed = look->save_pressed,
		.disabled = wants && look->offline,
	};
	icon_id id = ICON_DOWNLOAD;
	if (look->saved == DL_BUTTON_QUEUED)
		id = ICON_QUEUED;
	else if (look->saved == DL_BUTTON_REMOVE || look->saved == DL_BUTTON_HELD)
		id = ICON_DOWNLOADED;
	C2D_Image icon = icon_image(id);
	bool share = look->saved == DL_BUTTON_PROGRESS;
	ui_icon_button(r, UI_BUTTON_SECONDARY, button, share ? NULL : &icon);
	if (share)
		ui_text_centered(&saved_text, r.x + r.w / 2, r.y + r.h / 2,
		                 TXT_META, COL_TEXTO);
}

/* The lyrics and queue buttons, each with its physical button. */
static void draw_chips(const player_look *look)
{
	bool glyphs = !look->touch_mode;
	if (look->saved != (dl_button)-1) {
		ui_control_look button = { .pressed = look->lyrics_pressed };
		ui_glyph_button(player_lyrics_rect(),
		                look->lyrics ? UI_BUTTON_PRIMARY
		                             : UI_BUTTON_SECONDARY, button,
		                glyphs ? &letter_text[GLYPH_X] : NULL,
		                glyph_colors[GLYPH_X], look->glyph[GLYPH_X],
		                &hint_lyrics);
	}
	if (has_queue()) {
		ui_control_look button = {
			.pressed = look->link[PLAYER_LINK_QUEUE] };
		ui_glyph_button(link_rect(PLAYER_LINK_QUEUE),
		                UI_BUTTON_SECONDARY, button,
		                glyphs ? &letter_text[GLYPH_Y] : NULL,
		                glyph_colors[GLYPH_Y], look->glyph[GLYPH_Y],
		                &queue_text);
	}
}

/* Where the music plays, which opens the devices, and the other device's
 * volume buttons: in every phase. */
static void draw_remote(const player_look *look)
{
	ui_rect r = devices_rect();
	int shift = look->devices_pressed ? PRESS_SHIFT : 0;
	int x = r.x + shift, cy = device_line_cy(r) + shift;
	u32 ink = look->phase == PLAYER_PHASE_FAILED && info.refused
	          ? COL_TINTA : look->remote ? COL_CLOROFILA : COL_TEXTO_2;
	C2D_Image speaker = icon_image(ICON_SPEAKER);
	ui_icon(&speaker, x, cy - ICON_S / 2, ink);
	x += ICON_S + SP_1;
	ui_text(&device_text, x, cy, TXT_META, ink);
	x += ui_px_ceil(ui_text_width(&device_text, TXT_META)) + SP_1;
	/* The chevron, row by row, pointing down. */
	for (int i = 0; i * 2 < CHEVRON_W; i++)
		ui_fill((ui_rect){ x + i, cy - 2 + i, CHEVRON_W - 2 * i, 1 },
		        ink);
	if (look->remote && look->volume_usable)
		for (int i = 0; i < 2; i++) {
			ui_control_look volume = {
				.pressed = look->volume_pressed[i] };
			ui_button(player_volume_rect(i ? 1 : -1),
			          UI_BUTTON_SECONDARY, volume,
			          i ? &plus_text : &minus_text, NULL);
		}
}

/* The tracks that follow, each a row that plays it. */
static void draw_upnext(const player_look *look)
{
	if (!look->next_count)
		return;
	ui_rect head = player_upnext_title_rect();
	ui_text(&upnext_title, head.x, head.y + head.h / 2, TXT_META,
	        COL_TEXTO_2);
	for (int i = 0; i < look->next_count; i++) {
		u32 ink, meta;
		ui_rect r = ui_item_frame(player_upnext_rect(i), false,
		                          look->next_pressed[i], &ink, &meta);
		ui_rect art = { r.x + SP_1, r.y + (r.h - THUMB_SIZE) / 2,
		                THUMB_SIZE, THUMB_SIZE };
		C2D_Image image;
		bool ready = thumbs_client_image(&next_thumbs, i, &image);
		ui_art(art, ready ? &image : NULL);
		int x = r.x + UPNEXT_TEXT_X;
		ui_text(&next_name[i], x, r.y + r.h / 2 - 7, TXT_CUERPO, ink);
		ui_text(&next_artist[i], x, r.y + r.h / 2 + 8, TXT_META, meta);
	}
}

static void draw_track(const player_look *look)
{
	draw_upnext(look);
	draw_link(PLAYER_LINK_TRACK, &title_text, TXT_PLAYER_TITLE,
	          look->link[PLAYER_LINK_TRACK], COL_TEXTO,
	          look->rolls[PLAYER_LINK_TRACK]);
	draw_link(PLAYER_LINK_ARTIST, &artist_text, TXT_PLAYER_ARTIST,
	          look->link[PLAYER_LINK_ARTIST], COL_TEXTO_2,
	          look->rolls[PLAYER_LINK_ARTIST]);
	draw_link(PLAYER_LINK_ALBUM, &album_text, TXT_PLAYER_ALBUM,
	          look->link[PLAYER_LINK_ALBUM], COL_TEXTO_2,
	          look->rolls[PLAYER_LINK_ALBUM]);
	draw_saved(look);
	draw_chips(look);
}

/* Shuffle or repeat: a secondary button, and while on a `clorofila` one
 * with a mark under its icon (5.2). */
static void draw_mode(const player_look *look, int control, bool on,
                      icon_id id)
{
	ui_control_look button = {
		.pressed = look->control[control],
		.disabled = !control_enabled(control),
	};
	ui_rect r = player_control_rect(control);
	C2D_Image icon = icon_image(id);
	on = on && !button.disabled;
	ui_icon_button(r, on ? UI_BUTTON_PRIMARY : UI_BUTTON_SECONDARY, button,
	               &icon);
	if (!on)
		return;
	if (button.pressed)
		r = ui_rect_offset(r, PRESS_SHIFT, PRESS_SHIFT);
	ui_fill(player_mark_rect(r), COL_TINTA);
}

/* Previous and next alone, at `rect`'s place for each. */
static void draw_skips(const player_look *look, ui_rect (*rect)(int))
{
	for (int i = PLAYER_CONTROL_PREV; i <= PLAYER_CONTROL_NEXT; i++) {
		if (i == PLAYER_CONTROL_PLAY)
			continue;
		ui_control_look button = {
			.pressed = look->control[i],
			.disabled = !control_enabled(i),
		};
		C2D_Image icon = icon_m_image(i == PLAYER_CONTROL_PREV ? ICON_M_PREV
		                                                      : ICON_M_NEXT);
		ui_icon_button(rect(i), UI_BUTTON_SECONDARY, button, &icon);
	}
}

static void draw_controls(const player_look *look)
{
	static const icon_m_id control_icons[] = {
		ICON_M_PREV, ICON_M_PLAY, ICON_M_NEXT
	};
	for (int i = 0; i <= PLAYER_CONTROL_NEXT; i++) {
		ui_control_look button = {
			.pressed = look->control[i],
			.disabled = !control_enabled(i),
		};
		icon_m_id id = control_icons[i];
		if (i == PLAYER_CONTROL_PLAY &&
		    look->phase == PLAYER_PHASE_PLAYING && !look->paused)
			id = ICON_M_PAUSE;
		C2D_Image icon = icon_m_image(id);
		ui_icon_button(player_control_rect(i),
		               i == PLAYER_CONTROL_PLAY ? UI_BUTTON_PRIMARY
		                                        : UI_BUTTON_SECONDARY,
		               button, &icon);
	}
	draw_mode(look, PLAYER_CONTROL_SHUFFLE,
	          look->shuffle && look->shuffle_usable, ICON_SHUFFLE);
	draw_mode(look, PLAYER_CONTROL_REPEAT, look->repeat != QUEUE_REPEAT_OFF,
	          look->repeat == QUEUE_REPEAT_TRACK ? ICON_REPEAT_ONE
	                                             : ICON_REPEAT);
}

static void draw_bar(const player_look *look)
{
	int cy = player_times_cy();
	int w = ui_px_ceil(ui_text_width(&duration_text, TXT_META));
	/* Finished: the whole length, and the bar full. */
	ui_text(look->phase == PLAYER_PHASE_FINISHED ? &duration_text
	                                             : &elapsed_text,
	        PLAYER_LEFT, cy, TXT_META, COL_TEXTO_2);
	ui_text(&duration_text, PLAYER_RIGHT - w, cy, TXT_META, COL_TEXTO_2);
	int progress = look->seek >= 0
	               ? look->seek
	               : player_progress_permille(
	                     look->phase == PLAYER_PHASE_FINISHED, look->elapsed,
	                     look->duration);
	/* 5.4: a handle only on a bar that can be dragged. */
	ui_progress(player_progress_rect(),
	            player_permille(look->download, 100), progress,
	            look->seek >= 0 ? UI_HANDLE_PRESSED
	            : look->seekable ? UI_HANDLE_REST : UI_HANDLE_NONE);
}

static void draw_hints(const player_look *look)
{
	ui_hint hints[GLYPH_COUNT + 2];
	int n = 0;
	static C2D_Image updown;
	const C2D_Text *a_label = NULL;
	switch (look->phase) {
	case PLAYER_PHASE_PLAYING:
		a_label = look->paused ? &hint_play : &hint_pause;
		break;
	case PLAYER_PHASE_FINISHED:
	case PLAYER_PHASE_RESTORED:
		a_label = &hint_play;
		break;
	case PLAYER_PHASE_FAILED:
		a_label = &hint_retry;
		break;
	default:
		break;
	}
	if (a_label)
		hints[n++] = (ui_hint){ &letter_text[GLYPH_A], a_label,
		                        glyph_colors[GLYPH_A],
		                        look->glyph[GLYPH_A], NULL, KEY_A, 0 };
	/* Lyrics and queue are buttons on screen with their glyphs; a failed
	 * track has none, and Y still opens the queue. */
	if (look->phase == PLAYER_PHASE_FAILED && has_queue())
		hints[n++] = (ui_hint){ &letter_text[GLYPH_Y], &hint_queue,
		                        glyph_colors[GLYPH_Y],
		                        look->glyph[GLYPH_Y], NULL, KEY_Y, 0 };
	if (look->remote && look->volume_usable) {
		updown = icon_image(ICON_DPAD_UD);
		hints[n++] = (ui_hint){ NULL, &hint_volume, 0,
		                        look->volume_pressed[0] ||
		                        look->volume_pressed[1], &updown,
		                        KEY_DUP, KEY_DDOWN };
	}
	hints[n++] = (ui_hint){ &letter_text[GLYPH_B], &hint_back,
	                        glyph_colors[GLYPH_B], look->glyph[GLYPH_B], NULL, KEY_B, 0 };
	/* The right stick's click: by touch, the button says it. */
	if (!look->touch_mode)
		hints[n++] = (ui_hint){ &devices_key, &hint_devices, COL_BTN_Y,
		                        look->devices_pressed, NULL,
		                        KEY_RSTICK, 0 };
	/* 5.6: four actions that do not fit lose the last one's label. */
	int width = 0;
	for (int i = 0; i < n; i++)
		width += (hints[i].icon ? ui_glyph_icon_width()
		                        : ui_glyph_width(hints[i].letter)) + SP_1 +
		         ui_px_ceil(ui_text_width(hints[i].label, TXT_META)) +
		         (i ? SP_3 : 0);
	if (width > HINTS_W - 2 * SP_2)
		hints[n - 1].label = NULL;
	ui_button_bar(player_hints_rect(), hints, n);
}

void view_player_claim_thumbs(void)
{
	ensure_parsed();
	thumbs_client_frame(&next_thumbs);
}

void view_player_draw_bottom(void)
{
	ensure_parsed();
	player_look look = current_look();
	/* The whole canvas, not only the panel. */
	ui_scene(GFX_FULL);
	int middle = free_middle();

	switch (look.phase) {
	case PLAYER_PHASE_IDLE:
		/* A single message: centred (3.3), over the device line. */
		ui_text_centered(&idle_text, GFX_PANEL_X + SCREEN_BOTTOM_W / 2,
		                 middle - SP_4,
		                 TXT_CUERPO, COL_TEXTO);
		break;
	case PLAYER_PHASE_FAILED: {
		C2D_Image icon = icon_image(ICON_ERROR);
		if (info.refused)
			draw_refused(&icon);
		else
			ui_notice(failed_notice_rect(), true, &icon, &failed_title,
			          &failed_body);
		if (failed_skips_fit() && (look.has_prev || look.has_next))
			draw_skips(&look, player_failed_skip_rect);
		break;
	}
	case PLAYER_PHASE_LOADING: {
		/* Waiting, with no audio yet: the indicator is allowed (5.7). */
		draw_track(&look);
		ui_loader(CANVAS_W / 2, PLAYER_CONTROLS_CY, look.loader_step);
		/* Under the skip buttons, not between them. */
		draw_skips(&look, player_control_rect);
		ui_text_centered(&stage_text, CANVAS_W / 2, player_times_cy(),
		                 TXT_CUERPO, COL_TEXTO);
		break;
	}
	default:
		draw_track(&look);
		draw_controls(&look);
		draw_bar(&look);
		break;
	}
	/* Over the refusal's notice too: another device can still play. */
	ui_scene(GFX_FULL);
	draw_remote(&look);
	/* The button bar leaves the panel's scene set. */
	draw_hints(&look);
	if (look.bubble != STR_COUNT) {
		C2D_Image icon = icon_image(bubble_ok ? ICON_NOTE : ICON_ERROR);
		/* Just above the title, over the end of up next. */
		ui_rect r = list_bubble_rect(
			ui_bubble_content_width(&seek_wait_text));
		r.x = PLAYER_COL_X + (PLAYER_COL_W - r.w) / 2;
		r.y = link_rect(PLAYER_LINK_TRACK).y - BUBBLE_H - SP_1;
		ui_scene(GFX_FULL);
		ui_bubble(r, &icon, &seek_wait_text);
		ui_scene(GFX_BOTTOM);
	}

	drawn = look;
	drawn_valid = true;
}
