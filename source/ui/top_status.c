#include "top_status.h"

#include "draw.h"
#include "icons.h"
#include "lang.h"
#include "status_layout.h"
#include "theme.h"
#include "ui_font.h"

#include <citro2d.h>

#include <stdio.h>

#define TEXT_GLYPHS 48

/* Right to left by priority, which is who keeps their place when the 144
 * units do not hold everything. */
enum { E_CLOCK, E_BATTERY, E_WIFI, E_SLEEP, E_DOWNLOADS, E_HEADSET, E_COUNT };

static const icon_id WIFI_ICON[] = {
	[STATUS_WIFI_OFF] = ICON_BAR_OFFLINE,
	[STATUS_WIFI_1] = ICON_WIFI_1,
	[STATUS_WIFI_2] = ICON_WIFI_2,
	[STATUS_WIFI_3] = ICON_WIFI_3,
};

static C2D_TextBuf text_buf;
static C2D_Text clock_text, pct_text, sleep_text, downloads_text;

static status_sample current, parsed, drawn;
static bool parsed_valid, drawn_valid;
/* The formats are the language's ("87 %", "87%"). */
static lang_id parsed_lang = LANG_COUNT, drawn_lang = LANG_COUNT;

bool top_status_init(void)
{
	text_buf = C2D_TextBufNew(TEXT_GLYPHS);
	current = parsed = drawn = status_sample_none();
	parsed_valid = drawn_valid = false;
	return text_buf != NULL;
}

void top_status_exit(void)
{
	if (text_buf)
		C2D_TextBufDelete(text_buf);
	text_buf = NULL;
	parsed_valid = drawn_valid = false;
}

void top_status_set(const status_sample *s)
{
	current = *s;
}

bool top_status_dirty(void)
{
	return !drawn_valid || drawn_lang != lang_get() ||
	       !status_same(&current, &drawn);
}

void top_status_invalidate(void)
{
	drawn_valid = false;
}

static void parse(C2D_Text *text, const char *string)
{
	ui_parse(text, text_buf, string);
	C2D_TextOptimize(text);
}

/* The texts, only when what they say changed. */
static void ensure_parsed(void)
{
	if (parsed_valid && parsed_lang == lang_get() &&
	    status_same(&current, &parsed))
		return;
	C2D_TextBufClear(text_buf);
	char text[24] = "";
	if (current.hour >= 0)
		snprintf(text, sizeof(text), "%02d:%02d", current.hour,
		         current.minute);
	parse(&clock_text, text);
	text[0] = '\0';
	int pct = status_battery_pct_shown(&current);
	if (pct >= 0)
		snprintf(text, sizeof(text), tr(STR_STATUS_BATTERY_FMT), pct);
	parse(&pct_text, text);
	text[0] = '\0';
	if (current.sleep > 0)
		snprintf(text, sizeof(text), tr(STR_STATUS_SLEEP_FMT), current.sleep);
	parse(&sleep_text, text);
	text[0] = '\0';
	if (current.downloads > 0)
		snprintf(text, sizeof(text), "%d", current.downloads);
	parse(&downloads_text, text);
	parsed = current;
	parsed_lang = lang_get();
	parsed_valid = true;
}

static int text_w(const C2D_Text *text, float scale)
{
	return ui_px_ceil(ui_text_width(text, scale));
}

static void icon(icon_id id, int x, u32 ink)
{
	C2D_Image img = icon_image(id);
	ui_icon(&img, x, STATUS_ICON_Y, ink);
}

/* An icon and its t_meta text e1 after it, if any; both in `texto`, as
 * the clock. */
static void icon_text(icon_id id, int x, const C2D_Text *text, bool has_text)
{
	icon(id, x, COL_TEXTO);
	if (has_text)
		ui_text(text, x + ICON_S + STATUS_ICON_GAP, STATUS_CY, TXT_META,
		        COL_TEXTO);
}

/* The bolt, the battery with its fill and the percentage; the fill in
 * `clorofila` while the charger is in, as the progress bar fills. Low, all
 * of it in a flat chip with a `tinta` outline and `tinta` content (5.17's
 * segment), `ambar` or `coral`: never with the charger. */
static void draw_battery(int x, int w, status_battery cls, int pct_w)
{
	bool chip = cls == STATUS_BATTERY_LOW || cls == STATUS_BATTERY_CRITICAL;
	u32 ink = COL_TEXTO, pct_ink = COL_TEXTO;
	u32 fill_ink = current.adapter ? COL_CLOROFILA : COL_TEXTO;
	if (chip) {
		ui_rect r = { x, STATUS_CHIP_Y, w, STATUS_CHIP_H };
		ui_fill(r, COL_TINTA);
		ui_fill(ui_rect_inset(r, OUTLINE_W),
		        cls == STATUS_BATTERY_CRITICAL ? COL_CORAL : COL_AMBAR);
		ink = pct_ink = fill_ink = COL_TINTA;
		x += STATUS_CHIP_PAD;
	}
	if (current.adapter) {
		icon(ICON_CHARGING, x - STATUS_BOLT_X, ink);
		x += STATUS_BOLT_ADVANCE;
	}
	icon(ICON_BATTERY, x, ink);
	int fill = status_battery_fill(&current);
	if (fill > 0)
		ui_fill((ui_rect){ x + STATUS_BATTERY_FILL_X,
		                   STATUS_ICON_Y + STATUS_BATTERY_FILL_Y, fill,
		                   STATUS_BATTERY_FILL_H }, fill_ink);
	x += ICON_S;
	if (pct_w > 0)
		ui_text(&pct_text, x + STATUS_ICON_GAP, STATUS_CY, TXT_META, pct_ink);
}

/* The fan whole in `texto_off` (it reads on `capa`, 2.6), its lit arcs in
 * `texto` over it; with no connection, the fan struck through. */
static void draw_wifi(status_wifi wifi, int x)
{
	if (wifi == STATUS_WIFI_OFF) {
		icon(ICON_BAR_OFFLINE, x, COL_TEXTO);
		return;
	}
	if (wifi != STATUS_WIFI_3)
		icon(ICON_WIFI_3, x, COL_TEXTO_OFF);
	icon(WIFI_ICON[wifi], x, COL_TEXTO);
}

void top_status_draw(void)
{
	ensure_parsed();
	/* The button bar leaves this slot alone: its panel and top edge. */
	ui_fill((ui_rect){ STATUS_X, STATUS_Y, STATUS_W, STATUS_H }, COL_CAPA);
	ui_fill((ui_rect){ STATUS_X, STATUS_Y, STATUS_W, OUTLINE_W },
	        COL_TINTA);

	int w[E_COUNT] = { 0 }, x[E_COUNT];
	if (current.hour >= 0)
		w[E_CLOCK] = text_w(&clock_text, TXT_CUERPO);
	status_battery cls = status_battery_class(&current);
	bool low = cls == STATUS_BATTERY_LOW || cls == STATUS_BATTERY_CRITICAL;
	int pct_w = status_battery_pct_shown(&current) >= 0
	            ? text_w(&pct_text, TXT_META) : 0;
	if (cls != STATUS_BATTERY_NONE)
		w[E_BATTERY] = status_battery_w(current.adapter, pct_w, low);
	status_wifi wifi = status_wifi_icon(&current);
	if (wifi != STATUS_WIFI_NONE)
		w[E_WIFI] = ICON_S;
	int sleep_w = current.sleep > 0 ? text_w(&sleep_text, TXT_META) : 0;
	if (current.sleep >= STATUS_SLEEP_TRACK)
		w[E_SLEEP] = status_icon_text_w(sleep_w);
	int dl_w = current.downloads > 0 ? text_w(&downloads_text, TXT_META) : 0;
	if (current.downloads > 0)
		w[E_DOWNLOADS] = status_icon_text_w(dl_w);
	if (current.headset)
		w[E_HEADSET] = ICON_S;
	/* Crowded, the battery's fill says enough: the percentage goes first,
	 * unless it is low. */
	int total = 0;
	for (int i = 0; i < E_COUNT; i++)
		total += w[i] > 0 ? w[i] + STATUS_GAP : 0;
	if (total - STATUS_GAP > STATUS_W && !low && cls != STATUS_BATTERY_NONE) {
		pct_w = 0;
		w[E_BATTERY] = status_battery_w(current.adapter, 0, false);
	}
	status_place(w, E_COUNT, STATUS_X, STATUS_RIGHT, x);

	if (x[E_CLOCK] >= 0)
		ui_text(&clock_text, x[E_CLOCK], STATUS_CY, TXT_CUERPO, COL_TEXTO);
	if (x[E_BATTERY] >= 0)
		draw_battery(x[E_BATTERY], w[E_BATTERY], cls, pct_w);
	if (x[E_WIFI] >= 0)
		draw_wifi(wifi, x[E_WIFI]);
	if (x[E_HEADSET] >= 0)
		icon(ICON_HEADPHONES, x[E_HEADSET], COL_TEXTO);
	if (x[E_SLEEP] >= 0)
		icon_text(ICON_SLEEP, x[E_SLEEP], &sleep_text, sleep_w > 0);
	if (x[E_DOWNLOADS] >= 0)
		icon_text(ICON_BAR_DOWNLOAD, x[E_DOWNLOADS], &downloads_text,
		          dl_w > 0);

	drawn = current;
	drawn_lang = lang_get();
	drawn_valid = true;
}
