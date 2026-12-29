#include "tabbar.h"

#include "draw.h"
#include "icons.h"
#include "lang.h"
#include "press_logic.h"
#include "theme.h"
#include "ui.h"
#include "ui_font.h"

static const icon_id tab_icons[TAB_COUNT] = {
	ICON_HOME, ICON_SEARCH, ICON_PLAYING, ICON_SETTINGS
};

static app_tab active = TAB_HOME;
static press_state press[TAB_COUNT];
static touch_track touch = { -1 };
/* The button that pressed a tab, released with it (6.5). */
static u32 press_keys;

typedef struct {
	app_tab active;
	bool pressed[TAB_COUNT];
	bool offline;
	bool update;
	lang_id lang;
	bool touch_mode;
} tabbar_look;
/* No connection: a mark on the Search tab, what it costs most. */
static bool offline;
/* A newer version not seen yet: a mark on the Settings tab, where it is. */
static bool update;
static tabbar_look drawn;
static bool drawn_valid;

/* The labels and the L and R letters, parsed on first draw and again when
 * the language or a mark changes. Kept for the life of the app. */
static C2D_TextBuf text_buf, scratch_buf;
static C2D_Text label_text[TAB_COUNT], l_text, r_text;
static lang_id parsed_lang = LANG_COUNT;
static bool parsed_offline, parsed_update;

void tabbar_reset(app_tab tab)
{
	active = tab;
	for (int i = 0; i < TAB_COUNT; i++)
		press_reset(&press[i]);
	touch.target = -1;
	press_keys = 0;
	drawn_valid = false;
}

void tabbar_set_active(app_tab tab)
{
	active = tab;
}

void tabbar_set_offline(bool on)
{
	offline = on;
}

void tabbar_set_update(bool on)
{
	update = on;
}

app_tab tabbar_active(void)
{
	return active;
}

bool tabbar_touching(void)
{
	return touch.target >= 0;
}

int tabbar_update(u32 down, u32 held, u32 up)
{
	for (int i = 0; i < TAB_COUNT; i++)
		press_tick(&press[i]);
	if (up & press_keys) {
		for (int i = 0; i < TAB_COUNT; i++)
			press_end(&press[i]);
		press_keys = 0;
	}

	/* Touch: only a touch that starts on the bar belongs to it. */
	int hit = -1;
	if (held & KEY_TOUCH) {
		touchPosition pos;
		hidTouchRead(&pos);
		hit = tabs_hit(pos.px + PANEL_X, pos.py);
	}
	int control;
	touch_event event = touch_track_update(&touch, (down & KEY_TOUCH) != 0,
	                                       (held & KEY_TOUCH) != 0,
	                                       (up & KEY_TOUCH) != 0, hit,
	                                       &control);
	switch (event) {
	case TOUCH_PRESS:
		press_begin(&press[control]);
		break;
	case TOUCH_CANCEL:
		press_cancel(&press[control]);
		break;
	case TOUCH_ACTIVATE:
		press_end(&press[control]);
		return control;
	case TOUCH_NONE:
		break;
	}
	if (touch.target >= 0)
		return -1;

	/* Buttons: the switch happens on pressing (6.5). */
	int delta = tabs_key_delta((down & KEY_L) != 0, (down & KEY_R) != 0,
	                           (down & KEY_ZL) != 0, (down & KEY_ZR) != 0);
	int next = tabs_step(active, delta);
	if (next < 0)
		return -1;
	press_begin(&press[next]);
	press_keys = down & (KEY_L | KEY_R | KEY_ZL | KEY_ZR);
	return next;
}

static tabbar_look current_look(void)
{
	tabbar_look look = { .active = active };
	for (int i = 0; i < TAB_COUNT; i++)
		look.pressed[i] = press_down(&press[i]);
	look.offline = offline;
	look.update = update;
	look.lang = lang_get();
	look.touch_mode = nx_touch_mode();
	return look;
}

bool tabbar_dirty(void)
{
	if (!drawn_valid)
		return true;
	tabbar_look look = current_look();
	if (look.active != drawn.active || look.offline != drawn.offline ||
	    look.update != drawn.update || look.lang != drawn.lang ||
	    look.touch_mode != drawn.touch_mode)
		return true;
	for (int i = 0; i < TAB_COUNT; i++)
		if (look.pressed[i] != drawn.pressed[i])
			return true;
	return false;
}

static bool marked(int tab)
{
	return (offline && tab == TAB_SEARCH) || (update && tab == TAB_SETTINGS);
}

static const char *tab_label(int tab)
{
	switch (tab) {
	case TAB_HOME:
		return tr(STR_SETTINGS_TAB_HOME);
	case TAB_SEARCH:
		return tr(STR_SETTINGS_TAB_SEARCH);
	case TAB_PLAYER:
		return tr(STR_SETTINGS_TAB_PLAYING);
	default:
		/* lang.h has no string for this tab's name. */
		return lang_get() == LANG_ES ? "Ajustes" : "Settings";
	}
}

static bool ensure_parsed(void)
{
	if (!text_buf) {
		text_buf = C2D_TextBufNew((TAB_COUNT + 1) * UI_FIELD_SIZE);
		scratch_buf = C2D_TextBufNew(UI_FIELD_SIZE);
	}
	if (!text_buf || !scratch_buf)
		return false;
	if (parsed_lang == lang_get() && parsed_offline == offline &&
	    parsed_update == update)
		return true;
	C2D_TextBufClear(text_buf);
	for (int i = 0; i < TAB_COUNT; i++) {
		/* Centred with its icon, clear of a mark at the right end. */
		int side = marked(i) ? SP_1 + ICON_S : SP_1;
		ui_parse_fitted(&label_text[i], text_buf, scratch_buf,
		                tab_label(i), TXT_CUERPO,
		                tabs_tab_rect(i).w - 2 * side - ICON_S - SP_1);
	}
	ui_parse(&l_text, text_buf, "L");
	ui_parse(&r_text, text_buf, "R");
	parsed_lang = lang_get();
	parsed_offline = offline;
	parsed_update = update;
	return true;
}

/* 5.12: at rest a `capa` panel with the icon and label in `texto`; active, flat
 * `clorofila` with a `musgo` bottom band and the icon in `tinta`; pressed,
 * `musgo` with the icon in `tinta`. Pressed and active tabs do not move
 * like other controls (6.3): their bottom edge rises (tabs_tab_face), more
 * while pressed, and the strip left below is filled with the background
 * so rows scrolling under the bar stay hidden. */
static void draw_tab(int tab, bool pressed)
{
	tab_face face = pressed ? TAB_FACE_PRESSED
	              : tab == (int)active ? TAB_FACE_ACTIVE : TAB_FACE_REST;
	ui_rect r = tabs_tab_face(tab, face);
	if (face != TAB_FACE_REST) {
		ui_rect full = tabs_tab_rect(tab);
		ui_rect strip = { full.x, r.y + r.h, full.w, full.h - r.h };
		ui_fill(strip, COL_FONDO_SUP);
	}
	u32 ink;
	if (pressed) {
		ui_fill(r, COL_TINTA);
		ui_fill(ui_rect_inset(r, OUTLINE_W), COL_MUSGO);
		ink = COL_TINTA;
	} else if (tab == (int)active) {
		ui_fill(r, COL_TINTA);
		ui_rect inside = ui_rect_inset(r, OUTLINE_W);
		ui_fill(inside, COL_CLOROFILA);
		ui_rect band = { inside.x, inside.y + inside.h - BEVEL_W, inside.w,
		                 BEVEL_W };
		ui_fill(band, COL_MUSGO);
		ink = COL_TINTA;
	} else {
		ui_panel(r);
		ink = COL_TEXTO;
	}
	int cy = r.y + r.h / 2;
	int width = ICON_S + SP_1 +
	            ui_px_ceil(ui_text_width(&label_text[tab], TXT_CUERPO));
	int x = r.x + (r.w - width) / 2;
	C2D_Image icon = icon_image(tab_icons[tab]);
	ui_icon(&icon, x, cy - ICON_S / 2, ink);
	ui_text(&label_text[tab], x + ICON_S + SP_1, cy, TXT_CUERPO, ink);
	/* Still, beside the tab's own icon (9): searching needs a connection,
	 * and a new version is in Settings. A shape, not a tint. */
	if (marked(tab)) {
		C2D_Image mark = icon_image(tab == TAB_SEARCH ? ICON_OFFLINE
		                                              : ICON_NEW_VERSION);
		ui_icon(&mark, r.x + r.w - SP_1 - ICON_S, cy - ICON_S / 2,
		        ink);
	}
}

void tabbar_draw(void)
{
	tabbar_look look = current_look();
	if (!ensure_parsed())
		return;
	ui_scene(GFX_FULL);
	/* The strip hides whatever scrolls under the bar. */
	ui_fill(tabs_bar_rect(), COL_CAPA);
	/* Tabs only shrink inside their own space: no order needed. */
	for (int i = 0; i < TAB_COUNT; i++)
		draw_tab(i, look.pressed[i]);
	if (!look.touch_mode) {
		ui_glyph((TABS_SIDE - ui_glyph_width(&l_text)) / 2, TAB_H / 2,
		         &l_text, COL_TEXTO_2, false);
		ui_glyph(CANVAS_W - (TABS_SIDE + ui_glyph_width(&r_text)) / 2,
		         TAB_H / 2, &r_text, COL_TEXTO_2, false);
	}
	ui_scene(GFX_BOTTOM);
	drawn = look;
	drawn_valid = true;
}
