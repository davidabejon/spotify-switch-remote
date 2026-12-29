#include "top.h"

#include "draw.h"
#include "logo.h"
#include "now_layout.h"
#include "ui.h"
#include "top_about.h"
#include "top_detail.h"
#include "top_logic.h"
#include "top_lyrics.h"
#include "top_now.h"
#include "top_settings.h"
#include "top_status.h"
#include "top_strip.h"
#include "top_update.h"
#include "view_downloads.h"

static player_phase phase = PLAYER_PHASE_IDLE;
/* The detail on top of the active tab and its image, or NULL. */
static const detail_doc *detail;
static artwork_state *detail_art;
/* The account signed in and its picture, for Settings. */
static const about_account *account;
static artwork_state *account_art;
static top_settings_level settings_level;
static bool queue_page;
static bool lyrics_on;
static results_strip strip;
static bool strip_on, drawn_strip_on;
static top_mode drawn_mode;
static bool drawn_valid;
/* The spinner: whether it shows, its frame count, and what was drawn. */
static bool spinning;
static int spinner_frames;
static bool drawn_spinning;
static int drawn_step;

static int spinner_step(void)
{
	return spinner_frames / LOADER_STEP;
}

bool top_init(void)
{
	drawn_valid = false;
	if (!top_now_init() || !top_detail_init() || !top_about_init() ||
	    !top_settings_init() || !top_strip_init() ||
	    !top_status_init() || !top_update_init() || !top_lyrics_init()) {
		top_exit();
		return false;
	}
	return true;
}

void top_exit(void)
{
	top_lyrics_exit();
	top_update_exit();
	top_status_exit();
	top_strip_exit();
	top_settings_exit();
	top_about_exit();
	top_detail_exit();
	top_now_exit();
}

void top_set(const player_info *info)
{
	phase = info->phase;
	top_now_set(info);
	/* The real share, not the sampled one: it disappears with the first
	 * byte. */
	spinning = top_shows_spinner(info->phase, info->download_pct);
	spinner_frames = spinning ? spinner_frames + 1 : 0;
}

void top_set_detail(const detail_doc *doc, artwork_state *art)
{
	detail = doc && art ? doc : NULL;
	detail_art = art;
}

void top_set_account(const about_account *acc, artwork_state *art)
{
	account = acc;
	account_art = art;
}

void top_set_status(const status_sample *s)
{
	top_status_set(s);
}

void top_set_settings(top_settings_level level)
{
	settings_level = level;
}

void top_set_queue(bool on)
{
	queue_page = on;
}

void top_set_lyrics(bool on)
{
	lyrics_on = on;
}

void top_set_results(const results_strip *s)
{
	strip_on = s != NULL;
	if (s)
		strip = *s;
}

static top_mode current_mode(app_tab tab)
{
	top_mode mode = top_mode_in_settings(
		top_mode_for(tab, phase, detail != NULL), settings_level);
	/* The queue's page first: the lyrics are the player's own. */
	mode = top_mode_in_queue(mode, queue_page);
	return top_mode_with_lyrics(mode, lyrics_on);
}

/* While a track loads on the player, its panel shows the loading bars: the
 * column does not add a second indicator. */
static bool spinner_shows(top_mode mode)
{
	return spinning && !(phase == PLAYER_PHASE_LOADING &&
	                     (mode == TOP_ART_BIG || mode == TOP_LYRICS));
}

bool top_dirty(app_tab tab, const artwork_state *art)
{
	top_mode mode = current_mode(tab);
	if (!drawn_valid || mode != drawn_mode ||
	    spinner_shows(mode) != drawn_spinning ||
	    (spinner_shows(mode) && spinner_step() != drawn_step) ||
	    strip_on != drawn_strip_on || (strip_on && top_strip_dirty(&strip)) ||
	    top_status_dirty())
		return true;
	switch (mode) {
	case TOP_NOW_CARD:
		return top_now_dirty(art);
	case TOP_ART_BIG:
		return artwork_dirty(art);
	case TOP_LYRICS:
		return top_lyrics_dirty(art);
	case TOP_DETAIL:
		return top_detail_dirty(detail, detail_art);
	case TOP_ABOUT:
		return account && top_about_dirty(account, account_art);
	case TOP_DOWNLOADS:
		return view_downloads_top_dirty();
	case TOP_SETTINGS:
		return top_settings_dirty();
	case TOP_UPDATES:
		return top_update_dirty();
	default:
		/* The logo never changes by itself. */
		return false;
	}
}

/* The logo's centre: the column's. */
static void draw_logo(void)
{
	logo_draw_centered(SCREEN_TOP_W / 2, (FICHA_TOP + FICHA_BOTTOM) / 2);
}

void top_draw(app_tab tab, artwork_state *art)
{
	top_mode mode = current_mode(tab);
	switch (mode) {
	case TOP_NOW_CARD:
		top_now_draw(art);
		break;
	case TOP_ART_BIG:
		top_now_draw_cover(art);
		break;
	case TOP_LYRICS:
		top_lyrics_draw(art);
		break;
	case TOP_DETAIL:
		top_detail_draw(detail, detail_art, strip_on ? results_card_y() : -1);
		break;
	case TOP_ABOUT:
		if (account)
			top_about_draw(account, account_art);
		else
			draw_logo();
		break;
	case TOP_DOWNLOADS:
		/* The manager's card down to the column's foot (now_layout.h). */
		view_downloads_draw_top(true, false);
		break;
	case TOP_SETTINGS:
		top_settings_draw();
		break;
	case TOP_UPDATES:
		top_update_draw();
		break;
	default:
		draw_logo();
		break;
	}
	if (strip_on)
		top_strip_draw(&strip);
	drawn_strip_on = strip_on;
	/* Over whatever is in the column, on any tab. */
	if (spinner_shows(mode))
		ui_spinner(SCREEN_TOP_W / 2,
		           mode == TOP_ART_BIG || mode == TOP_LYRICS
		           ? (FICHA_TOP + FICHA_BOTTOM) / 2
		           : FICHA_TOP + ART_SIZE / 2,
		           spinner_step());
	drawn_spinning = spinner_shows(mode);
	drawn_step = spinner_step();
	drawn_mode = mode;
	drawn_valid = true;
}

void top_status_bar_draw(void)
{
	ui_scene(GFX_FULL);
	top_status_draw();
}
