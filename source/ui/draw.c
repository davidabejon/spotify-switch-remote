#include "draw.h"

#include "icons.h"
#include "list_logic.h"
#include "settings_nav_logic.h"
#include "marquee_logic.h"
#include "player_logic.h"
#include "spinner_logic.h"
#include "text_fit.h"
#include "ui.h"
#include "ui_font.h"

#include <math.h>
#include <stddef.h>

/* The most actions a button bar takes. */
#define BAR_HINTS_MAX 8

void ui_fill(ui_rect r, u32 color)
{
	if (r.w > 0 && r.h > 0)
		C2D_DrawRectSolid(r.x, r.y, 0.0f, r.w, r.h, color);
}

/* A 1 px `tinta` outline filled with `fill`. Returns the inside. */
static ui_rect outlined(ui_rect r, u32 fill)
{
	ui_fill(r, COL_TINTA);
	ui_rect inside = ui_rect_inset(r, OUTLINE_W);
	ui_fill(inside, fill);
	return inside;
}

ui_rect ui_bevel_rect(ui_rect r, u32 fill, u32 light, u32 dark,
                      bool pressed)
{
	if (pressed)
		r = ui_rect_offset(r, PRESS_SHIFT, PRESS_SHIFT);
	else
		ui_fill(ui_rect_offset(r, SHADOW_OFF, SHADOW_OFF), COL_SOMBRA);
	ui_rect inside = outlined(r, fill);
	ui_rect top = { inside.x, inside.y, inside.w, BEVEL_W };
	ui_rect bottom = { inside.x, inside.y + inside.h - BEVEL_W, inside.w,
	                   BEVEL_W };
	ui_fill(top, pressed ? dark : light);
	ui_fill(bottom, pressed ? light : dark);
	return r;
}

void ui_panel(ui_rect r)
{
	outlined(r, COL_CAPA);
}

ui_rect ui_item_frame(ui_rect r, bool focused, bool pressed, u32 *ink,
                      u32 *meta_ink)
{
	if (pressed)
		r = ui_rect_offset(r, PRESS_SHIFT, PRESS_SHIFT);
	if (!pressed && !focused) {
		ui_panel(r);
		*ink = COL_TEXTO;
		*meta_ink = COL_TEXTO_2;
		return r;
	}
	ui_rect inside = outlined(r, pressed ? COL_MUSGO : COL_CLOROFILA);
	if (!pressed) {
		ui_rect band = { inside.x, inside.y + inside.h - BEVEL_W, inside.w,
		                 BEVEL_W };
		ui_fill(band, COL_MUSGO);
	}
	*ink = *meta_ink = COL_TINTA;
	return r;
}

void ui_focus_ring(ui_rect r)
{
	ui_rect o = ui_rect_inset(r, -(FOCUS_GAP + FOCUS_W));
	ui_rect top = { o.x, o.y, o.w, FOCUS_W };
	ui_rect bottom = { o.x, o.y + o.h - FOCUS_W, o.w, FOCUS_W };
	ui_rect left = { o.x, o.y + FOCUS_W, FOCUS_W, o.h - 2 * FOCUS_W };
	ui_rect right = { o.x + o.w - FOCUS_W, o.y + FOCUS_W, FOCUS_W,
	                  o.h - 2 * FOCUS_W };
	ui_fill(top, COL_LIMA);
	ui_fill(bottom, COL_LIMA);
	ui_fill(left, COL_LIMA);
	ui_fill(right, COL_LIMA);
}

int ui_line_height(float scale)
{
	/* The font's line at scale 1 is 30 units (compat/citro2d.h). */
	return (int)lroundf(30.0f * scale);
}

void ui_text_wrapped(const C2D_Text *text, int x, int y, float scale,
                     u32 color, int width)
{
	C2D_DrawText(text, C2D_WithColor | C2D_WordWrap, x, y, 0.0f, scale,
	             scale, color, (float)width);
}

void ui_text_wrapped_centered(const C2D_Text *text, int cx, int y,
                              float scale, u32 color, int width)
{
	C2D_DrawText(text, C2D_WithColor | C2D_WordWrap | C2D_AlignCenter,
	             cx, y, 0.0f, scale, scale, color, (float)width);
}

float ui_text_width(const C2D_Text *text, float scale)
{
	float width = 0;
	C2D_TextGetDimensions(text, scale, scale, &width, NULL);
	return width;
}

void ui_text(const C2D_Text *text, int x, int cy, float scale, u32 color)
{
	int y = cy - ui_line_height(scale) / 2;
	C2D_DrawText(text, C2D_WithColor, x, y, 0.0f, scale, scale, color);
}

void ui_text_marquee(const C2D_Text *text, int x, int cy, float scale,
                     u32 color, int width, int offset, int screen_w)
{
	int text_w = ui_px_ceil(ui_text_width(text, scale));
	(void)screen_w;
	gfx_clip(x, 0, width, SCREEN_H);
	ui_text(text, x - offset, cy, scale, color);
	ui_text(text, x - offset + marquee_span(text_w), cy, scale, color);
	gfx_unclip();
}

void ui_text_centered(const C2D_Text *text, int cx, int cy, float scale,
                      u32 color)
{
	int x = cx - (int)lroundf(ui_text_width(text, scale) / 2);
	ui_text(text, x, cy, scale, color);
}

void ui_icon(const C2D_Image *icon, int x, int y, u32 color)
{
	if (!icon || !icon->tex)
		return;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAt(*icon, x, y, 0.0f, &tint, 1.0f, 1.0f);
}

float ui_button_content_width(const C2D_Text *label, bool icon)
{
	return (icon ? ICON_S + SP_1 : 0) + ui_text_width(label, TXT_CUERPO);
}

/* The button's surface in any state of 6.1. Returns where it ended up;
 * `*ink` is the colour of its content. */
static ui_rect button_body(ui_rect r, ui_button_kind kind,
                           ui_control_look look, u32 *ink_out)
{
	ui_rect body;
	u32 ink;
	if (look.disabled) {
		/* 6.1: flat `capa`, no bevel or shadow, `texto_off`. */
		body = r;
		outlined(body, COL_CAPA);
		ink = COL_TEXTO_OFF;
	} else {
		bool pressed = look.pressed;
		switch (kind) {
		case UI_BUTTON_PRIMARY:
			body = ui_bevel_rect(r, pressed ? COL_MUSGO : COL_CLOROFILA,
			                     COL_MENTA, COL_MUSGO, pressed);
			ink = COL_TINTA;
			break;
		case UI_BUTTON_DANGER:
			body = ui_bevel_rect(r, pressed ? COL_CORAL_OSC : COL_CORAL,
			                     COL_CORAL_LUZ, COL_CORAL_OSC, pressed);
			ink = COL_TINTA;
			break;
		default:
			body = ui_bevel_rect(r, pressed ? COL_CAPA : COL_CAPA_ALTA,
			                     COL_CAPA_LUZ, COL_SOMBRA, pressed);
			ink = COL_TEXTO;
			break;
		}
		if (look.focused)
			ui_focus_ring(body);
	}
	*ink_out = ink;
	return body;
}

void ui_glyph_button(ui_rect r, ui_button_kind kind, ui_control_look look,
                     const C2D_Text *letter, u32 color, bool inverted,
                     const C2D_Text *label)
{
	u32 ink;
	ui_rect body = button_body(r, kind, look, &ink);
	int glyph = letter ? ui_glyph_width(letter) + SP_1 : 0;
	int x = body.x + (body.w - glyph -
	                  ui_px_ceil(ui_text_width(label, TXT_META))) / 2;
	int cy = body.y + body.h / 2;
	if (letter)
		ui_glyph(x, cy, letter, color, inverted);
	ui_text(label, x + glyph, cy, TXT_META, ink);
}

void ui_icon_button(ui_rect r, ui_button_kind kind, ui_control_look look,
                    const C2D_Image *icon)
{
	u32 ink;
	ui_rect body = button_body(r, kind, look, &ink);
	/* 16 or 24 px (5.10): centred by its own size. */
	if (icon && icon->tex)
		ui_icon(icon, body.x + (body.w - icon->subtex->width) / 2,
		        body.y + (body.h - icon->subtex->height) / 2, ink);
}

void ui_button(ui_rect r, ui_button_kind kind, ui_control_look look,
               const C2D_Text *label, const C2D_Image *icon)
{
	u32 ink;
	ui_rect body = button_body(r, kind, look, &ink);
	bool has_icon = icon && icon->tex;
	int width = ui_px_ceil(ui_button_content_width(label, has_icon));
	int x = body.x + (body.w - width) / 2;
	int cy = body.y + body.h / 2;
	if (has_icon) {
		ui_icon(icon, x, cy - ICON_S / 2, ink);
		x += ICON_S + SP_1;
	}
	ui_text(label, x, cy, TXT_CUERPO, ink);
}

int ui_glyph_width(const C2D_Text *letter)
{
	int w = ui_px_ceil(ui_text_width(letter, TXT_META)) + SP_2;
	return w < GLYPH_H ? GLYPH_H : w;
}

int ui_glyph(int x, int cy, const C2D_Text *letter, u32 color, bool inverted)
{
	int w = ui_glyph_width(letter);
	ui_rect r = { x, cy - GLYPH_H / 2, w, GLYPH_H };
	/* 6.5: inverted, a `tinta` glyph with the letter in the button's
	 * colour, 1 px lower. */
	if (inverted)
		r = ui_rect_offset(r, 0, GLYPH_SHIFT);
	outlined(r, inverted ? COL_TINTA : color);
	ui_text_centered(letter, r.x + r.w / 2, r.y + r.h / 2, TXT_META,
	                 inverted ? color : COL_TINTA);
	return w;
}

int ui_glyph_icon_width(void)
{
	return ICON_S;
}

int ui_glyph_icon(int x, int cy, const C2D_Image *icon, bool inverted)
{
	int w = ui_glyph_icon_width();
	ui_rect r = { x, cy - GLYPH_H / 2, w, GLYPH_H };
	if (inverted)
		r = ui_rect_offset(r, 0, GLYPH_SHIFT);
	/* A button with no colour of its own, like START and SELECT (5.6):
	 * `texto_2`, the icon in `tinta`; inverted the other way round (6.5).
	 * The icon's triangles keep to its middle rows, inside the outline. */
	outlined(r, inverted ? COL_TINTA : COL_TEXTO_2);
	ui_icon(icon, r.x + (w - ICON_S) / 2, r.y + r.h / 2 - ICON_S / 2,
	        inverted ? COL_TEXTO_2 : COL_TINTA);
	return w;
}

static int hint_glyph_width(const ui_hint *h)
{
	return h->icon ? ui_glyph_icon_width() : ui_glyph_width(h->letter);
}

/* The room of each arrow of a D-pad's button. */
#define HINT_ARROW_W 20

/* A D-pad's action in touch mode: its two ways, one at each end. */
static bool hint_two_ways(const ui_hint *h)
{
	return h->key2 && nx_touch_mode();
}

static int hint_width(const ui_hint *h)
{
	int label = h->label
	            ? ui_px_ceil(ui_text_width(h->label, TXT_META)) : 0;
	if (hint_two_ways(h))
		return 2 * HINT_ARROW_W + label;
	return hint_glyph_width(h) + (h->label ? SP_1 + label : 0);
}

/* A small solid arrow centred on (cx, cy), pointing where `key` moves. */
static void hint_arrow(int cx, int cy, u32 key)
{
	for (int i = 0; i < 5; i++) {
		if (key == KEY_DLEFT)
			ui_fill((ui_rect){ cx - 2 + i, cy - i, 1, 2 * i + 1 },
			        COL_TEXTO);
		else if (key == KEY_DRIGHT)
			ui_fill((ui_rect){ cx + 2 - i, cy - i, 1, 2 * i + 1 },
			        COL_TEXTO);
		else if (key == KEY_DUP)
			ui_fill((ui_rect){ cx - i, cy - 2 + i, 2 * i + 1, 1 },
			        COL_TEXTO);
		else
			ui_fill((ui_rect){ cx - i, cy + 2 - i, 2 * i + 1, 1 },
			        COL_TEXTO);
	}
}

/* One action at `x`; returns where the next one starts. It registers where
 * a finger presses it, TOUCH_MIN high down to the screen's edge. In touch
 * mode it is a button, its glyph gone (5.6). */
static int draw_hint(const ui_hint *h, int x, int cy)
{
	int w = hint_width(h);
	int left = x - SP_3 / 2, top = SCREEN_H - TOUCH_MIN;
	if (h->key2) {
		int half = (w + SP_3) / 2;
		nx_hint_add(left, top, half, TOUCH_MIN, h->key);
		nx_hint_add(left + half, top, w + SP_3 - half, TOUCH_MIN,
		            h->key2);
	} else {
		nx_hint_add(left, top, w + SP_3, TOUCH_MIN, h->key);
	}

	if (nx_touch_mode() && (h->label || h->key2)) {
		ui_rect r = { x - SP_1, cy - BAR_H / 2 + 3, w + 2 * SP_1,
		              BAR_H - 5 };
		ui_rect body = ui_bevel_rect(r, h->inverted ? COL_CAPA
		                                            : COL_CAPA_ALTA,
		                             COL_CAPA_LUZ, COL_SOMBRA,
		                             h->inverted);
		int mid = body.y + body.h / 2;
		if (h->key2) {
			hint_arrow(body.x + HINT_ARROW_W / 2, mid, h->key);
			hint_arrow(body.x + body.w - HINT_ARROW_W / 2, mid,
			           h->key2);
		}
		if (h->label)
			ui_text_centered(h->label, body.x + body.w / 2, mid,
			                 TXT_META, COL_TEXTO);
		return x + w + SP_3;
	}

	if (h->icon)
		x += ui_glyph_icon(x, cy, h->icon, h->inverted);
	else
		x += ui_glyph(x, cy, h->letter, h->color, h->inverted);
	if (!h->label)
		return x + SP_3;
	x += SP_1;
	ui_text(h->label, x, cy, TXT_META, COL_TEXTO_2);
	return x + ui_px_ceil(ui_text_width(h->label, TXT_META)) + SP_3;
}

static int hints_width(const ui_hint *hints, int count)
{
	int width = 0;
	for (int i = 0; i < count; i++)
		width += hint_width(&hints[i]) + (i ? SP_3 : 0);
	return width;
}

void ui_button_bar(ui_rect bar, const ui_hint *hints, int count)
{
	ui_button_bar_split(bar, hints, count, 0);
}

/* A `capa` strip with a `tinta` line on top, from x0 to x1 (canvas). */
static void bar_strip(ui_rect bar, int x0, int x1)
{
	ui_fill((ui_rect){ x0, bar.y, x1 - x0, bar.h }, COL_CAPA);
	ui_fill((ui_rect){ x0, bar.y, x1 - x0, OUTLINE_W }, COL_TINTA);
}

/* The bar spans the whole canvas, whatever the width of `bar`, which only
 * gives its height. The status slot is left alone: the ficha paints it.
 * Restores the panel's scene, the one every caller draws in. */
void ui_button_bar_split(ui_rect bar, const ui_hint *hints, int count,
                         int trailing)
{
	ui_hint fit[BAR_HINTS_MAX];
	if (count > BAR_HINTS_MAX)
		count = BAR_HINTS_MAX;
	for (int i = 0; i < count; i++)
		fit[i] = hints[i];
	/* What does not fit loses labels from the last action back. */
	for (int i = count - 1;
	     i >= 0 && hints_width(fit, count) > HINTS_W - 2 * SP_2; i--)
		fit[i].label = NULL;

	ui_scene(GFX_FULL);
	bar_strip(bar, 0, STATUS_SLOT_X);
	bar_strip(bar, STATUS_SLOT_X + STATUS_SLOT_W, CANVAS_W);
	int cy = bar.y + bar.h / 2;
	int x = SP_2;
	int lead = count - trailing;
	for (int i = 0; i < lead; i++)
		x = draw_hint(&fit[i], x, cy);
	/* The trailing ones against the right margin, in the same spacing. */
	if (lead < count)
		x = HINTS_W - SP_2 - hints_width(fit + lead, count - lead);
	for (int i = lead; i < count; i++)
		x = draw_hint(&fit[i], x, cy);
	ui_scene(GFX_BOTTOM);
}

void ui_progress(ui_rect r, int download, int progress, ui_handle handle)
{
	ui_rect inside = outlined(r, COL_CAPA_ALTA);
	if (download >= 0) {
		ui_rect loaded = inside;
		loaded.w = player_fill_px(inside.w, download);
		ui_fill(loaded, COL_MUSGO);
	}
	ui_rect played = inside;
	played.w = player_fill_px(inside.w, progress);
	ui_fill(played, COL_CLOROFILA);
	if (handle != UI_HANDLE_NONE) {
		ui_rect knob = { played.x + played.w - HANDLE_W / 2,
		                 r.y + r.h / 2 - HANDLE_H / 2, HANDLE_W, HANDLE_H };
		outlined(knob, handle == UI_HANDLE_PRESSED ? COL_LIMA : COL_TEXTO);
	}
}

void ui_loader(int cx, int cy, int step)
{
	/* Each bar a step behind the previous one: 0, -2, -4, -2 px. */
	static const int lift[] = { 0, 1, 2, 1 };
	int x = cx - UI_LOADER_W / 2;
	for (int i = 0; i < UI_LOADER_BARS; i++) {
		int up = lift[(step + i) % 4] * LOADER_STEP_PX;
		ui_rect bar = { x + i * (LOADER_BAR_W + SP_1),
		                cy - LOADER_BAR_H / 2 - up, LOADER_BAR_W,
		                LOADER_BAR_H };
		outlined(bar, COL_CLOROFILA);
	}
}

void ui_spinner(int cx, int cy, int step)
{
	/* citro2d blends by alpha: the backdrop lets the screen show through. */
	ui_fill(spinner_backdrop_rect(cx, cy), SCRIM_COLOR);
	ui_spinner_ring(cx, cy, step);
}

/* The lit block, the one behind it, and the rest. */
static u32 spinner_fill(int i, int step)
{
	return i == spinner_lit(step) ? COL_CLOROFILA
	     : i == spinner_lit(step - 1) ? COL_MUSGO : COL_CAPA_ALTA;
}

void ui_spinner_ring(int cx, int cy, int step)
{
	for (int i = 0; i < SPINNER_CELLS; i++)
		outlined(spinner_cell_rect(cx, cy, i), spinner_fill(i, step));
}

void ui_spinner_mini(ui_rect box, int step)
{
	for (int i = 0; i < SPINNER_CELLS; i++)
		outlined(spinner_mini_cell_rect(box, i), spinner_fill(i, step));
}

void ui_notice(ui_rect r, bool error, const C2D_Image *icon,
               const C2D_Text *title, const C2D_Text *body)
{
	ui_rect body_rect = error
		? ui_bevel_rect(r, COL_CORAL, COL_CORAL_LUZ, COL_CORAL_OSC, false)
		: ui_bevel_rect(r, COL_AMBAR, COL_AMBAR_LUZ, COL_AMBAR_OSC, false);
	int x = body_rect.x + SP_3;
	int title_cy = body_rect.y + SP_3 + ICON_S / 2;
	ui_icon(icon, x, body_rect.y + SP_3, COL_TINTA);
	ui_text(title, x + ICON_S + SP_1, title_cy, TXT_CABEZA, COL_TINTA);
	int body_y = body_rect.y + SP_3 + ICON_S + SP_2;
	ui_text_wrapped(body, x, body_y, TXT_CUERPO, COL_TINTA,
	                body_rect.w - 2 * SP_3);
}

void ui_art(ui_rect box, const C2D_Image *image)
{
	ui_art_or(box, image, ICON_NOTE);
}

void ui_art_or(ui_rect box, const C2D_Image *image, int icon)
{
	ui_rect inside = outlined(box, COL_CAPA_ALTA);
	if (image && image->tex && image->subtex->width &&
	    image->subtex->height) {
		/* Fitted into the box and centred, on whole pixels; the
		 * `capa_alta` fill shows only beside a non-square image. */
		int w = image->subtex->width, h = image->subtex->height;
		float sx = (float)inside.w / (float)w;
		float sy = (float)inside.h / (float)h;
		float scale = sx < sy ? sx : sy;
		int shown_w = ui_px_ceil(w * scale), shown_h = ui_px_ceil(h * scale);
		C2D_DrawImageAt(*image, inside.x + (inside.w - shown_w) / 2,
		                inside.y + (inside.h - shown_h) / 2, 0.0f, NULL,
		                scale, scale);
		return;
	}
	C2D_Image note = icon_image((icon_id)icon);
	ui_icon(&note, box.x + (box.w - ICON_S) / 2,
	        box.y + (box.h - ICON_S) / 2, COL_TEXTO_2);
}

float ui_bubble_content_width(const C2D_Text *text)
{
	return ICON_S + SP_1 + ui_text_width(text, TXT_CUERPO);
}

/* The raised `capa_alta` surface of a bubble (5.9), shared by both kinds;
 * returns where it landed. */
static ui_rect bubble_body(ui_rect r)
{
	return ui_bevel_rect(r, COL_CAPA_ALTA, COL_CAPA_LUZ, COL_SOMBRA, false);
}

void ui_bubble(ui_rect r, const C2D_Image *icon, const C2D_Text *text)
{
	ui_rect body = bubble_body(r);
	int cy = body.y + body.h / 2;
	int x = body.x + SP_3;
	ui_icon(icon, x, cy - ICON_S / 2, COL_TEXTO);
	ui_text(text, x + ICON_S + SP_1, cy, TXT_CUERPO, COL_TEXTO);
}

void ui_announce(ui_rect r, const C2D_Image *icon, const C2D_Text *text,
                 const C2D_Text *count)
{
	ui_rect body = ui_bevel_rect(r, COL_CLOROFILA, COL_MENTA, COL_MUSGO,
	                             false);
	/* Where the countdown starts: the text keeps SP_1 clear of it. */
	int count_x = body.x + body.w - SP_3;
	if (count) {
		count_x = body.x + body.w - SP_2 -
		          ui_px_ceil(ui_text_width(count, TXT_META));
		ui_text(count, count_x,
		        body.y + SP_1 + ui_line_height(TXT_META) / 2, TXT_META,
		        COL_TINTA);
	}
	/* The icon and the text centred both ways; one long enough to reach
	 * the countdown moves left, never past the margin. */
	int cy = body.y + body.h / 2;
	int w = ICON_S + SP_1 + ui_px_ceil(ui_text_width(text, TXT_CUERPO));
	int x = body.x + (body.w - w) / 2;
	if (x + w > count_x - SP_1)
		x = count_x - SP_1 - w;
	if (x < body.x + SP_3)
		x = body.x + SP_3;
	ui_icon(icon, x, cy - ICON_S / 2, COL_TINTA);
	ui_text(text, x + ICON_S + SP_1, cy, TXT_CUERPO, COL_TINTA);
}

float ui_bubble_loading_content_width(const C2D_Text *text)
{
	return UI_LOADER_W + SP_1 + ui_text_width(text, TXT_CUERPO);
}

void ui_bubble_loading(ui_rect r, int step, const C2D_Text *text)
{
	ui_rect body = bubble_body(r);
	int cy = body.y + body.h / 2;
	int x = body.x + SP_3;
	ui_loader(x + UI_LOADER_W / 2, cy, step);
	ui_text(text, x + UI_LOADER_W + SP_1, cy, TXT_CUERPO, COL_TEXTO);
}

/* --- Text fitting ------------------------------------------------------ */

typedef struct {
	C2D_TextBuf scratch;
	float scale;
} fit_ctx;

static float measure_fit(const char *string, void *ctx)
{
	const fit_ctx *fit = ctx;
	return ui_measure(fit->scratch, string, fit->scale);
}

float ui_measure(C2D_TextBuf scratch, const char *string, float scale)
{
	C2D_Text text;
	C2D_TextBufClear(scratch);
	ui_parse(&text, scratch, string);
	return ui_text_width(&text, scale);
}

void ui_parse_fitted(C2D_Text *text, C2D_TextBuf buf, C2D_TextBuf scratch,
                     const char *string, float scale, int width)
{
	char fitted[UI_FIELD_SIZE];
	fit_ctx fit = { scratch, scale };
	text_fit(string, (float)width, measure_fit, &fit, fitted,
	         sizeof(fitted));
	ui_parse(text, buf, fitted);
	C2D_TextOptimize(text);
}

/* --- Settings (5.19, 5.20, 5.21) --------------------------------------- */

void ui_page_header(ui_rect r, bool pressed, bool focused,
                    const C2D_Text *title)
{
	/* The rule first: the button's shadow and focus border end above it. */
	ui_fill(settings_header_rule_rect(r), COL_CAPA_LUZ);
	ui_control_look look = { .pressed = pressed, .focused = focused };
	C2D_Image back = icon_image(ICON_BACK);
	ui_icon_button(settings_header_back_rect(r), UI_BUTTON_SECONDARY, look,
	               &back);
	if (title)
		ui_text(title, settings_header_title_x(r), r.y + r.h / 2, TXT_TITULO,
		        COL_TEXTO);
}

void ui_switch(ui_rect r, bool on)
{
	ui_rect inside = outlined(r, on ? COL_CLOROFILA : COL_SOMBRA);
	int k = inside.h - 2 * OUTLINE_W;
	ui_rect knob = { on ? inside.x + inside.w - OUTLINE_W - k
	                    : inside.x + OUTLINE_W,
	                 inside.y + OUTLINE_W, k, k };
	ui_fill(knob, on ? COL_TINTA : COL_TEXTO_2);
}

static int setting_trailing_width(const ui_setting *s)
{
	switch (s->trailing) {
	case UI_TRAIL_CHEVRON:
		return s->chevron ? ui_px_ceil(ui_text_width(s->chevron, TXT_META))
		                  : 0;
	case UI_TRAIL_SWITCH:
		return UI_SWITCH_W;
	case UI_TRAIL_CHECK:
		return ICON_S;
	default:
		return 0;
	}
}

int ui_setting_value_room(int w, const ui_setting *s)
{
	int label = s->label ? ui_px_ceil(ui_text_width(s->label, TXT_CUERPO))
	                     : 0;
	int trailing = setting_trailing_width(s);
	int room = w - 2 * SP_2 - label - SP_3;
	if (trailing)
		room -= trailing + SP_2;
	return room > 0 ? room : 0;
}

void ui_setting_row(ui_rect r, ui_control_look look, const ui_setting *s)
{
	u32 ink, meta;
	r = ui_item_frame(r, look.focused && !look.disabled, look.pressed, &ink,
	                  &meta);
	if (look.disabled)
		ink = meta = COL_TEXTO_OFF;
	int cy = r.y + r.h / 2;
	if (s->label)
		ui_text(s->label, r.x + SP_2, cy, TXT_CUERPO, ink);
	int right = r.x + r.w - SP_2;
	int trailing = setting_trailing_width(s);
	switch (s->trailing) {
	case UI_TRAIL_CHEVRON:
		if (s->chevron)
			ui_text(s->chevron, right - trailing, cy, TXT_META, meta);
		break;
	case UI_TRAIL_SWITCH:
		ui_switch((ui_rect){ right - UI_SWITCH_W, cy - UI_SWITCH_H / 2,
		                     UI_SWITCH_W, UI_SWITCH_H }, s->on);
		break;
	case UI_TRAIL_CHECK:
		if (s->on) {
			C2D_Image check = icon_image(ICON_DOWNLOADED);
			ui_icon(&check, right - ICON_S, cy - ICON_S / 2, ink);
		}
		break;
	default:
		break;
	}
	if (trailing)
		right -= trailing + SP_2;
	if (s->value) {
		int w = ui_px_ceil(ui_text_width(s->value, TXT_CUERPO));
		ui_text(s->value, right - w, cy, TXT_CUERPO, meta);
	}
}

void ui_category_row(ui_rect r, bool focused, bool pressed, int icon,
                     const C2D_Text *name, const C2D_Text *summary,
                     const C2D_Text *chevron)
{
	u32 ink, meta;
	r = ui_item_frame(r, focused, pressed, &ink, &meta);
	/* Where a thumbnail goes, as one without a cover (5.3); the square
	 * stays `capa_alta` with the focus, as the numbered rows do. */
	ui_rect box = list_thumb_rect(r);
	outlined(box, COL_CAPA_ALTA);
	C2D_Image image = icon_image((icon_id)icon);
	ui_icon(&image, box.x + (box.w - ICON_S) / 2,
	        box.y + (box.h - ICON_S) / 2, COL_TEXTO);
	int x = list_text_x(r);
	int title_cy = r.y + SP_1 + ui_line_height(TXT_CABEZA) / 2;
	int sub_cy = r.y + r.h - SP_1 - ui_line_height(TXT_CUERPO) / 2;
	if (name)
		ui_text(name, x, title_cy, TXT_CABEZA, ink);
	if (summary)
		ui_text(summary, x, sub_cy, TXT_CUERPO, meta);
	if (chevron) {
		int w = ui_px_ceil(ui_text_width(chevron, TXT_META));
		ui_text(chevron, r.x + r.w - SP_2 - w, title_cy, TXT_META, meta);
	}
}
