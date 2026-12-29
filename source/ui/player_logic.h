/* The player's phases and the layout of the Playing tab
 * (docs/STYLES.md 7.5). Pure C with no 3DS headers. Whole units throughout.
 *
 * Unlike the other tabs, which keep to the panel, this one is laid out on
 * the whole canvas (640 x 360), so its rects are in canvas coordinates:
 *   tabs        0..32    the tab bar (tabs_logic.h)
 *   cover      44..236   where every screen has it, drawn with the ficha
 *   up next    44..138   right of it: the next UPNEXT_ROWS tracks
 *   title     162..204   right of the cover, a link, the largest text
 *   artist    204..236   and album, links, level with the cover's bottom
 *   progress  238..270   elapsed, the bar, duration, across the canvas
 *   transport 276..324   download and lyrics; shuffle, previous, play, next,
 *                        repeat, centred; queue
 *   hints     336..360   button bar
 *
 * The links (STYLES.md 5.14) are touch only, TOUCH_MIN high (STYLES.md
 * 4.4): they open the track's, the artist's or the album's detail. There is
 * no volume of the app's own: the console's buttons set it. Controlling
 * another device (remote.h), its volume has two buttons left of the queue's,
 * and the devices button, right of the lyrics', is there in every case. */
#ifndef PLAYER_LOGIC_H
#define PLAYER_LOGIC_H

#include "layout.h"
#include "theme.h"

/* The panel column's left edge (compat/citro2d.h). */
#ifndef GFX_PANEL_X
#define GFX_PANEL_X 288
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef enum {
	PLAYER_PHASE_IDLE,      /* nothing played yet */
	PLAYER_PHASE_LOADING,   /* cover, audio key, connection */
	PLAYER_PHASE_PLAYING,   /* playing or paused */
	PLAYER_PHASE_FINISHED,
	PLAYER_PHASE_FAILED,
	/* The track the app was closed on: shown, nothing fetched yet. */
	PLAYER_PHASE_RESTORED
} player_phase;

/* --- "Previous" and failed tracks ------------------------------------- */

/* Past this, "previous" starts the track over. */
#define PLAYER_RESTART_AFTER_MS 3000

static inline bool player_prev_restarts(bool seekable, uint32_t position_ms)
{
	return seekable && position_ms > PLAYER_RESTART_AFTER_MS;
}

/* The queue leaves a failed track by itself, after showing why for
 * PLAYER_FAIL_SHOW_MS. The PLAYER_FAILS_MAX'th failure in a row stays. */
#define PLAYER_FAILS_MAX 3
#define PLAYER_FAIL_SHOW_MS 2000

static inline bool player_failure_skips(bool online, int fails_in_a_row)
{
	return online && fails_in_a_row < PLAYER_FAILS_MAX;
}

/* --- Layout of the Playing tab --------------------------------------- */

/* The canvas's margins, and the column right of the cover. */
#define PLAYER_LEFT (SP_4 + SP_2)
#define PLAYER_RIGHT (CANVAS_W - SP_4 - SP_2)
/* The cover's right edge on the canvas: centred in the ficha's column. */
#define PLAYER_COVER_RIGHT (SP_4 + (SCREEN_TOP_W + ART_BIG) / 2)
#define PLAYER_COL_X (PLAYER_COVER_RIGHT + SP_4)
#define PLAYER_COL_W (PLAYER_RIGHT - PLAYER_COL_X)

/* The tracks shown under "Up next". */
#define UPNEXT_ROWS 2

typedef enum {
	PLAYER_CONTROL_NONE = -1,
	PLAYER_CONTROL_PREV,
	PLAYER_CONTROL_PLAY,
	PLAYER_CONTROL_NEXT,
	PLAYER_CONTROL_SHUFFLE,
	PLAYER_CONTROL_REPEAT,
	PLAYER_CONTROL_COUNT
} player_control;

typedef enum {
	PLAYER_LINK_NONE = -1,
	PLAYER_LINK_TRACK,
	PLAYER_LINK_ARTIST,
	PLAYER_LINK_ALBUM,
	PLAYER_LINK_QUEUE,      /* the queue's button */
	PLAYER_LINK_COUNT
} player_link;

/* The links show a track: while it loads, plays, once finished and once
 * restored, the phases that draw its text. Idle and failed have none. */
static inline bool player_links_enabled(player_phase phase)
{
	return phase == PLAYER_PHASE_LOADING || phase == PLAYER_PHASE_PLAYING ||
	       phase == PLAYER_PHASE_FINISHED || phase == PLAYER_PHASE_RESTORED;
}

/* The sizes of the track's three lines (theme.h's are for the lists). */
#define TXT_PLAYER_TITLE  1.15f
#define TXT_PLAYER_ARTIST 0.70f
#define TXT_PLAYER_ALBUM  0.70f

/* The height of the title's row and of the artist's and album's. */
#define PLAYER_TITLE_H 42
#define PLAYER_SECOND_H 32

#define PLAYER_QUEUE_W 104
#define PLAYER_LYRICS_W 64

/* The top of the transport row, and its centre. */
#define PLAYER_CONTROLS_TOP (FICHA_BOTTOM - BTN_PLAY)
#define PLAYER_CONTROLS_CY (PLAYER_CONTROLS_TOP + BTN_PLAY / 2)

/* `artist_w`: the artist's text, which the album follows: it takes the
 * room it needs, up to two thirds of the row. The two rows stack up from
 * the cover's bottom. */
static inline ui_rect player_link_rect(int link, int artist_w)
{
	int second = FICHA_TOP + ART_BIG - PLAYER_SECOND_H;
	int title = second - PLAYER_TITLE_H;
	int room = PLAYER_COL_W - SP_4;
	int most = room * 2 / 3;
	int artist = artist_w < TOUCH_MIN ? TOUCH_MIN
	             : artist_w > most ? most : artist_w;
	switch (link) {
	case PLAYER_LINK_QUEUE:
		return (ui_rect){ PLAYER_RIGHT - PLAYER_QUEUE_W,
		                  PLAYER_CONTROLS_CY - TOUCH_MIN / 2,
		                  PLAYER_QUEUE_W, TOUCH_MIN };
	case PLAYER_LINK_ARTIST:
		return (ui_rect){ PLAYER_COL_X, second, artist,
		                  PLAYER_SECOND_H };
	case PLAYER_LINK_ALBUM:
		return (ui_rect){ PLAYER_COL_X + artist + SP_4, second,
		                  room - artist, PLAYER_SECOND_H };
	default:
		return (ui_rect){ PLAYER_COL_X, title, PLAYER_COL_W,
		                  PLAYER_TITLE_H };
	}
}

/* The lyrics button, right of the download's: as X. With it the left side
 * is as wide as the queue's button on the right. Another device's track is
 * not downloaded here, so then it takes the download's place. */
static inline ui_rect player_lyrics_rect(bool remote)
{
	ui_rect r = { PLAYER_LEFT + (remote ? 0 : TOUCH_MIN + SP_2),
	              PLAYER_CONTROLS_CY - TOUCH_MIN / 2,
	              PLAYER_LYRICS_W, TOUCH_MIN };
	return r;
}

/* The track's download: a button saying where it is. */
static inline ui_rect player_download_rect(void)
{
	ui_rect r = { PLAYER_LEFT, PLAYER_CONTROLS_CY - TOUCH_MIN / 2,
	              TOUCH_MIN, TOUCH_MIN };
	return r;
}

/* The devices button, right of the lyrics'. */
#define PLAYER_DEVICES_W 72

static inline ui_rect player_devices_rect(bool remote)
{
	ui_rect r = player_lyrics_rect(remote);
	r.x += r.w + SP_1;
	r.w = PLAYER_DEVICES_W;
	return r;
}

/* Another device's volume: down (`direction` < 0) or up, left of the
 * queue's button. */
static inline ui_rect player_volume_rect(int direction)
{
	int up = PLAYER_RIGHT - PLAYER_QUEUE_W - SP_1 - TOUCH_MIN;
	ui_rect r = { direction > 0 ? up : up - SP_1 - TOUCH_MIN,
	              PLAYER_CONTROLS_CY - TOUCH_MIN / 2, TOUCH_MIN,
	              TOUCH_MIN };
	return r;
}

/* The line that says where the music plays, between up next and the
 * title: its vertical centre. */
static inline int player_device_cy(void)
{
	return player_link_rect(PLAYER_LINK_TRACK, 0).y - SP_2;
}

/* The "Up next" heading, and row `row` of the tracks under it. */
static inline ui_rect player_upnext_title_rect(void)
{
	ui_rect r = { PLAYER_COL_X, FICHA_TOP, PLAYER_COL_W, SP_4 };
	return r;
}

static inline ui_rect player_upnext_rect(int row)
{
	ui_rect r = { PLAYER_COL_X,
	              FICHA_TOP + SP_4 + SP_1 + row * (ROW_H + SP_1),
	              PLAYER_COL_W, ROW_H };
	return r;
}

/* The link under (x, y) among the `enabled` ones, or PLAYER_LINK_NONE. */
static inline player_link player_link_hit(int x, int y, int artist_w,
                                          const bool enabled[PLAYER_LINK_COUNT])
{
	for (int i = 0; i < PLAYER_LINK_COUNT; i++)
		if (enabled[i] && ui_rect_contains(player_link_rect(i, artist_w), x, y))
			return (player_link)i;
	return PLAYER_LINK_NONE;
}

static inline ui_rect player_control_rect(int control)
{
	int play_x = (CANVAS_W - BTN_PLAY) / 2;
	int prev_x = play_x - SP_2 - BTN_SKIP;
	int next_x = play_x + BTN_PLAY + SP_2;
	int skip_y = PLAYER_CONTROLS_CY - BTN_SKIP / 2;
	int mode_y = PLAYER_CONTROLS_CY - TOUCH_MIN / 2;
	ui_rect r;
	switch (control) {
	case PLAYER_CONTROL_PREV:
		r = (ui_rect){ prev_x, skip_y, BTN_SKIP, BTN_SKIP };
		break;
	case PLAYER_CONTROL_NEXT:
		r = (ui_rect){ next_x, skip_y, BTN_SKIP, BTN_SKIP };
		break;
	case PLAYER_CONTROL_SHUFFLE:
		r = (ui_rect){ prev_x - SP_2 - TOUCH_MIN, mode_y, TOUCH_MIN,
		               TOUCH_MIN };
		break;
	case PLAYER_CONTROL_REPEAT:
		r = (ui_rect){ next_x + BTN_SKIP + SP_2, mode_y, TOUCH_MIN,
		               TOUCH_MIN };
		break;
	default:
		r = (ui_rect){ play_x, PLAYER_CONTROLS_TOP, BTN_PLAY, BTN_PLAY };
		break;
	}
	return r;
}

/* The mark under the icon of a side button that is on: with its fill, the
 * state shows by more than colour. `body`: the button as drawn (moved while
 * pressed). */
static inline ui_rect player_mark_rect(ui_rect body)
{
	ui_rect r = { body.x + (body.w - 3 * SP_1) / 2, body.y + body.h - 6,
	              3 * SP_1, 2 };
	return r;
}

/* The control under (x, y), or PLAYER_CONTROL_NONE. */
static inline player_control player_hit_test(int x, int y)
{
	for (int i = 0; i < PLAYER_CONTROL_COUNT; i++)
		if (ui_rect_contains(player_control_rect(i), x, y))
			return (player_control)i;
	return PLAYER_CONTROL_NONE;
}

/* A failed track keeps previous and next, at the bottom, under its notice,
 * in the middle of the panel's column. */
static inline ui_rect player_failed_skip_rect(int control)
{
	int middle = GFX_PANEL_X + SCREEN_BOTTOM_W / 2;
	ui_rect r = { control == PLAYER_CONTROL_PREV ? middle - SP_2 - BTN_SKIP
	                                             : middle + SP_2,
	              SCREEN_H - BAR_H - SP_2 - BTN_SKIP, BTN_SKIP, BTN_SKIP };
	return r;
}

/* The vertical centre of the progress bar and its times. */
static inline int player_times_cy(void)
{
	return FICHA_TOP + ART_BIG + SP_4 + SP_1 / 2;
}

/* The room of a time either side of the bar. */
#define PLAYER_TIME_W 48

static inline ui_rect player_progress_rect(void)
{
	ui_rect r = { PLAYER_LEFT + PLAYER_TIME_W,
	              player_times_cy() - PROGRESS_H / 2,
	              PLAYER_RIGHT - PLAYER_LEFT - 2 * PLAYER_TIME_W,
	              PROGRESS_H };
	return r;
}

/* Where the stylus takes the bar: taller than it is drawn, the whole
 * width. */
static inline ui_rect player_seek_zone(void)
{
	ui_rect r = { 0, player_times_cy() - TOUCH_MIN / 2, CANVAS_W,
	              TOUCH_MIN };
	return r;
}

/* The share of bar `bar` at x, in thousandths, clamped: past either end
 * is that end. */
static inline int player_bar_permille(ui_rect bar, int x)
{
	if (bar.w <= 0 || x <= bar.x)
		return 0;
	if (x >= bar.x + bar.w)
		return 1000;
	return (x - bar.x) * 1000 / bar.w;
}

/* The notice of a failed track, under the tab bar. */
static inline ui_rect player_notice_rect(void)
{
	ui_rect r = { GFX_PANEL_X + SP_2, TAB_H + SP_4,
	              SCREEN_BOTTOM_W - 2 * SP_2, 4 * SP_6 };
	return r;
}

/* The tallest the notice grows for a long explanation: down to SP_2 above
 * the button bar. */
static inline int player_notice_max_h(void)
{
	return SCREEN_H - BAR_H - SP_2 - player_notice_rect().y;
}

static inline ui_rect player_hints_rect(void)
{
	ui_rect r = { 0, SCREEN_H - BAR_H, SCREEN_BOTTOM_W, BAR_H };
	return r;
}

/* How much of `total` is `part`, in thousandths, clamped to 0..1000. */
static inline int player_permille(unsigned part, unsigned total)
{
	if (total == 0)
		return 0;
	if (part >= total)
		return 1000;
	return (int)((unsigned long long)part * 1000u / total);
}

/* How many of `width` px a fraction in thousandths fills. */
static inline int player_fill_px(int width, int permille)
{
	if (permille <= 0 || width <= 0)
		return 0;
	if (permille >= 1000)
		return width;
	return width * permille / 1000;
}

/* The progress bar's fill in thousandths: full once the track finished
 * (7.5), else the elapsed share. */
static inline int player_progress_permille(bool finished, unsigned elapsed,
                                           unsigned duration)
{
	return finished ? 1000 : player_permille(elapsed, duration);
}

/* "m:ss", as the player shows the elapsed time and the duration. */
static inline void player_format_time(unsigned seconds, char *out,
                                      size_t len)
{
	snprintf(out, len, "%u:%02u", seconds / 60, seconds % 60);
}

/* 9: the download share is shown with the clock, not every frame. It
 * follows the real value on every `tick` (a new second, phase or track)
 * and otherwise once every PLAYER_DOWNLOAD_FRAMES frames. */
enum { PLAYER_DOWNLOAD_FRAMES = 60 };

typedef struct {
	unsigned shown;
	int frames;
} player_download_sample;

static inline void player_sample_download(player_download_sample *sample,
                                          bool tick, unsigned pct)
{
	if (tick || ++sample->frames >= PLAYER_DOWNLOAD_FRAMES) {
		sample->shown = pct;
		sample->frames = 0;
	}
}

/* Without a connection only downloaded tracks play: from position `pos`
 * of the play order, the next one `direction` (-1 or +1) away whose track
 * `playable` says can play, or -1. `order` maps positions to the queue's
 * indexes, as playback_order does. Like queue_step, it never wraps around
 * the ends unless `wrap` (the queue repeats), when it looks all the way
 * round, `pos` itself last. */
static inline int playback_next_playable(int pos, int count, int direction,
                                         const int *order,
                                         const bool *playable, bool wrap)
{
	if (count <= 0 || pos < -1 || pos > count ||
	    (direction != -1 && direction != 1))
		return -1;
	for (int i = 1; i <= count; i++) {
		int p = pos + direction * i;
		if (wrap)
			p = (p % count + count) % count;
		else if (p < 0 || p >= count)
			break;
		if (playable[order[p]])
			return p;
	}
	return -1;
}

#endif
