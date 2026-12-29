#include "top_lyrics.h"

#include "art_blur.h"
#include "draw.h"
#include "lyrics_layout.h"
#include "now_layout.h"
#include "text_wrap.h"
#include "theme.h"
#include "ui_font.h"

#include <3ds.h>
#include <citro2d.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Every row of the verses on screen, before and after a slide, and the
 * longest line measured. */
#define PAGE_ROWS 40
#define PAGE_GLYPHS 4096
#define MEASURE_GLYPHS (TEXT_WRAP_LINE_MAX + 4)

/* The verse being sung: larger, in the accent (2.6). */
#define CURRENT_SCALE TXT_TITULO
#define CURRENT_INK COL_LIMA

static C2D_TextBuf page_buf, measure_buf;
static C2D_Text texts[PAGE_ROWS];
/* One row of a verse, where it comes from and where it goes: `y` from the
 * column's top, `big` 0 to 1 towards the current verse's look, `seen`
 * whether that end of the slide shows it. */
static struct {
	float y_from, y_to;
	float big_from, big_to;
	bool seen_from, seen_to;
	int k;                  /* which of its verse's rows */
} rows[PAGE_ROWS];
static int row_count;
/* A plain page's furthest scroll, measured once per page: drawing happens
 * far more often than it changes. */
static int page_max;

static const lyrics_doc *doc;
static unsigned serial;
static int current = -1;
/* The verse the slide leaves, and when it started. */
static int previous = -1;
static u64 moved_ms;
static bool moving;
static int scroll;
/* Each verse's rows, 0 until measured: measuring is the costly part. */
static u8 row_cache[LYRICS_MAX_LINES];

/* What is parsed, and what was drawn. */
static bool parsed;
static bool drawn_valid;

/* From the cover to the lyrics and back (lyrics_fade). */
static bool wanted;
static float fade_from;
static u64 fade_ms;
static bool fading;

/* The soft copy of the cover, and the cover it was made from. */
static C3D_Tex blur_tex;
static const Tex3DS_SubTexture blur_subtex = {
	ART_BLUR_SIZE, ART_BLUR_SIZE, 0.0f, 1.0f, 1.0f, 0.0f
};
static bool blur_ready;
static char blur_url[sizeof(((artwork_state *)0)->shown_url)];

bool top_lyrics_init(void)
{
	page_buf = C2D_TextBufNew(PAGE_GLYPHS);
	measure_buf = C2D_TextBufNew(MEASURE_GLYPHS);
	if (!page_buf || !measure_buf ||
	    !C3D_TexInit(&blur_tex, ART_BLUR_SIZE, ART_BLUR_SIZE, GPU_RGBA8)) {
		top_lyrics_exit();
		return false;
	}
	C3D_TexSetFilter(&blur_tex, GPU_LINEAR, GPU_LINEAR);
	blur_ready = true;
	return true;
}

void top_lyrics_exit(void)
{
	if (page_buf)
		C2D_TextBufDelete(page_buf);
	if (measure_buf)
		C2D_TextBufDelete(measure_buf);
	page_buf = measure_buf = NULL;
	if (blur_ready)
		C3D_TexDelete(&blur_tex);
	blur_ready = false;
	blur_url[0] = '\0';
	doc = NULL;
}

static float measure(const char *string, void *ctx)
{
	(void)ctx;
	return ui_measure(measure_buf, string, TXT_CUERPO);
}

/* Synced verses wrap for the current verse's size, the larger. */
static int wrap(int line, char (*out)[TEXT_WRAP_LINE_MAX])
{
	float width = (float)lyrics_area().w;
	if (doc->synced)
		width = width * TXT_CUERPO / CURRENT_SCALE;
	return text_wrap(doc->lines[line].text, width, LYRICS_LINE_ROWS_MAX,
	                 measure, NULL, out);
}

/* A line with no words, an instrumental gap, still takes its row. */
static int rows_of(int line, void *ctx)
{
	(void)ctx;
	static char wrapped[LYRICS_LINE_ROWS_MAX][TEXT_WRAP_LINE_MAX];
	if (!row_cache[line]) {
		int n = wrap(line, wrapped);
		row_cache[line] = (u8)(n > 0 ? n : 1);
	}
	return row_cache[line];
}

static lyrics_metrics metrics(void)
{
	lyrics_metrics m = { ui_line_height(TXT_CUERPO),
	                     ui_line_height(CURRENT_SCALE), SP_1,
	                     lyrics_area().h };
	return m;
}

static int visible_rows(void)
{
	return lyrics_visible_rows(ui_line_height(TXT_CUERPO));
}

static int max_scroll(void)
{
	return lyrics_max_scroll(doc->count, visible_rows(), rows_of, NULL);
}

/* The document or the column changed: all measured and placed again, with
 * no slide. */
static void reset(void)
{
	memset(row_cache, 0, sizeof(row_cache));
	previous = current;
	moving = false;
	parsed = drawn_valid = false;
}

static float fade_now(void)
{
	return lyrics_fade(fade_from, wanted,
	                   (unsigned)(osGetTime() - fade_ms));
}

bool top_lyrics_visible(void)
{
	return doc && (wanted || fade_now() > 0.0f);
}

void top_lyrics_set(const lyrics_doc *next, unsigned next_serial,
                    uint32_t position_ms, bool on)
{
	bool other = next != doc || next_serial != serial;
	doc = next;
	serial = next_serial;
	/* Another document starts from the cover. */
	if (other) {
		wanted = fading = false;
		fade_from = 0.0f;
	}
	if (!doc)
		on = false;
	if (on != wanted) {
		fade_from = wanted || fading ? fade_now() : 0.0f;
		wanted = on;
		fade_ms = osGetTime();
		fading = true;
		drawn_valid = false;
	}
	int at = doc ? lyrics_index_at(doc, position_ms) : -1;
	if (other) {
		scroll = 0;
		current = at;
		reset();
		return;
	}
	if (at != current) {
		int jump = at > current ? at - current : current - at;
		/* Off screen, there is nothing to slide. */
		previous = jump > LYRICS_ANIM_MAX_JUMP || !top_lyrics_visible()
		           ? at : current;
		current = at;
		moving = previous != current;
		moved_ms = osGetTime();
		parsed = drawn_valid = false;
	}
}

void top_lyrics_scroll(int lines)
{
	if (!doc || doc->synced)
		return;
	int max = max_scroll();
	int next = scroll + lines;
	next = next > max ? max : next;
	next = next < 0 ? 0 : next;
	if (next != scroll) {
		scroll = next;
		parsed = drawn_valid = false;
	}
}

bool top_lyrics_dirty(const artwork_state *art)
{
	/* 9: every frame only while a verse slides or the cover fades. */
	return !drawn_valid || moving || fading || artwork_dirty(art);
}

/* Parses one verse's rows; returns them, fewer when the page is full. */
static int parse_line(int line)
{
	static char wrapped[LYRICS_LINE_ROWS_MAX][TEXT_WRAP_LINE_MAX];
	int lines = wrap(line, wrapped);
	int k = 0;
	for (; k < lines && row_count + k < PAGE_ROWS; k++) {
		ui_parse(&texts[row_count + k], page_buf, wrapped[k]);
		C2D_TextOptimize(&texts[row_count + k]);
		rows[row_count + k].k = k;
	}
	return k;
}

/* The verses shown before or after the slide, each with both its places. */
static void parse_synced(void)
{
	lyrics_metrics m = metrics();
	int first, last, old_first, old_last;
	if (!lyrics_stack_range(doc->count, current, rows_of, NULL, &m, &first,
	                        &last))
		return;
	/* With lyrics to show, both have a range. */
	if (!lyrics_stack_range(doc->count, previous, rows_of, NULL, &m,
	                        &old_first, &old_last))
		return;
	int lo = old_first < first ? old_first : first;
	int hi = old_last > last ? old_last : last;
	for (int line = lo; line <= hi; line++) {
		float from = (float)lyrics_stack_y(doc->count, previous, line,
		                                   rows_of, NULL, &m);
		float to = (float)lyrics_stack_y(doc->count, current, line,
		                                 rows_of, NULL, &m);
		int n = parse_line(line);
		for (int k = 0; k < n; k++) {
			int h_from = line == previous ? m.big_h : m.row_h;
			int h_to = line == current ? m.big_h : m.row_h;
			rows[row_count].y_from = from + k * h_from;
			rows[row_count].y_to = to + k * h_to;
			rows[row_count].big_from = line == previous;
			rows[row_count].big_to = line == current;
			rows[row_count].seen_from =
				line >= old_first && line <= old_last;
			rows[row_count].seen_to = line >= first && line <= last;
			row_count++;
		}
	}
}

/* Plain lyrics have no current verse: the page, all alike. */
static void parse_plain_page(void)
{
	lyrics_placed placed[LYRICS_ROWS_VISIBLE_MAX];
	int n = lyrics_place_page(doc->count, scroll, visible_rows(), rows_of,
	                          NULL, placed);
	int row_h = ui_line_height(TXT_CUERPO);
	for (int i = 0; i < n; i++) {
		int lines = parse_line(placed[i].line);
		for (int k = 0; k < lines; k++) {
			float y = (float)((placed[i].row + k) * row_h);
			rows[row_count].y_from = rows[row_count].y_to = y;
			rows[row_count].big_from = rows[row_count].big_to = 0.0f;
			rows[row_count].seen_from = rows[row_count].seen_to = true;
			row_count++;
		}
	}
}

static void parse_page(void)
{
	C2D_TextBufClear(page_buf);
	row_count = 0;
	if (doc->synced)
		parse_synced();
	else
		parse_plain_page();
	page_max = doc->synced ? 0 : max_scroll();
	parsed = true;
}

/* Each channel `t` of the way from one colour to the other, at `alpha`. */
static u32 blend(u32 from, u32 to, float t, float alpha)
{
	u32 out = 0;
	for (int shift = 0; shift < 32; shift += 8) {
		float v = lyrics_mix((float)((from >> shift) & 0xFF),
		                     (float)((to >> shift) & 0xFF), t);
		if (shift == 24)
			v *= alpha;
		out |= (u32)lroundf(v) << shift;
	}
	return out;
}

/* The soft copy, made again only for another cover. */
static void blur_cover(const artwork_state *art)
{
	static u8 soft[ART_BLUR_SIZE * ART_BLUR_SIZE * 4];
	if (strcmp(blur_url, art->shown_url) == 0)
		return;
	art_blur(art->tex.data, ARTWORK_TEX_SIZE, art->subtex.width,
	         art->subtex.height, soft);
	image_copy_to_texture(soft, ART_BLUR_SIZE, ART_BLUR_SIZE, blur_tex.data,
	                      ART_BLUR_SIZE, ART_BLUR_SIZE);
	C3D_TexFlush(&blur_tex);
	snprintf(blur_url, sizeof(blur_url), "%s", art->shown_url);
}

static u32 with_alpha(u32 color, float alpha)
{
	return (color & 0x00FFFFFFu) | ((u32)lroundf(alpha * 255.0f) << 24);
}

/* A row, its middle `cy` down, over a 1 px `tinta` outline, which keeps its
 * letters apart from the cover behind: citro2d has none, so the row is drawn
 * once off each corner first. Squared, the outline's `alpha` fades with the
 * letters instead of piling up dark under them. `cy` is not rounded: a
 * sliding row moves by pixels, not by units. */
static void outlined_row(const C2D_Text *text, float cy, float scale, u32 ink,
                         float alpha)
{
	u32 edge = with_alpha(COL_TINTA, alpha * alpha);
	ui_rect area = lyrics_area();
	float cx = area.x + area.w / 2;
	/* The font's line at scale 1 is 30 units (compat/citro2d.h). */
	float y = cy - 15.0f * scale;
	u32 flags = C2D_WithColor | C2D_AlignCenter;
	for (int i = 0; i < 4; i++)
		C2D_DrawText(text, flags, cx + (i & 1 ? OUTLINE_W : -OUTLINE_W),
		             y + (i & 2 ? OUTLINE_W : -OUTLINE_W), 0.0f, scale,
		             scale, edge);
	C2D_DrawText(text, flags, cx, y, 0.0f, scale, scale, ink);
}

/* The cover at `fade`: it stays where it is and turns soft and veiled
 * behind the words. With none, its placeholder sinks into the column. */
static void draw_cover(artwork_state *art, float fade)
{
	ui_rect big = now_big_art_rect();
	ui_rect column = lyrics_column();
	if (!art->has_texture) {
		artwork_draw_in(art, big, ART_SHADOW_OFF);
		u32 top = with_alpha(COL_FONDO_SUP, fade);
		u32 low = with_alpha(COL_FONDO_INF, fade);
		C2D_DrawRectangle(column.x, column.y, 0.0f, column.w, column.h,
		                  top, top, low, low);
		return;
	}
	artwork_draw_in(art, big, ART_SHADOW_OFF);
	blur_cover(art);
	C2D_Image soft = { &blur_tex, &blur_subtex };
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, fade);
	/* Inside the cover's outline, which stays. */
	ui_rect face = ui_rect_inset(big, OUTLINE_W);
	C2D_DrawImageAt(soft, face.x, face.y, 0.0f, &tint,
	                (float)face.w / ART_BLUR_SIZE,
	                (float)face.h / ART_BLUR_SIZE);
	ui_fill(face, with_alpha(COL_TINTA, LYRICS_VEIL_ALPHA * fade));
}

void top_lyrics_draw(artwork_state *art)
{
	if (!doc)
		return;
	if (!parsed) {
		parse_page();
		/* The slide starts once its verses are ready. */
		if (moving)
			moved_ms = osGetTime();
	}
	float fade = fade_now();
	if (fading && osGetTime() - fade_ms >= LYRICS_FADE_MS)
		fading = false;
	draw_cover(art, fade);
	float words = lyrics_text_alpha(fade);
	float t = moving ? lyrics_ease((unsigned)(osGetTime() - moved_ms))
	                 : 1.0f;
	ui_rect area = lyrics_area();
	/* Plain lyrics read in the bright ink. */
	u32 rest = doc->synced ? COL_TEXTO_2 : COL_TEXTO;
	for (int i = 0; i < row_count; i++) {
		/* A verse coming in or going out fades. */
		float alpha = lyrics_mix(rows[i].seen_from, rows[i].seen_to, t) *
		              words;
		if (alpha <= 0.0f)
			continue;
		float big = lyrics_mix(rows[i].big_from, rows[i].big_to, t);
		float scale = lyrics_mix(TXT_CUERPO, CURRENT_SCALE, big);
		/* One rendering through the whole slide, stretched. */
		gfx_text_raster(big > 0.0f ? CURRENT_SCALE : TXT_CUERPO);
		float h = lyrics_mix(ui_line_height(TXT_CUERPO),
		                     ui_line_height(CURRENT_SCALE), big);
		float y = lyrics_mix(rows[i].y_from, rows[i].y_to, t);
		outlined_row(&texts[i], area.y + y + h / 2, scale,
		             blend(rest, CURRENT_INK, big, alpha), alpha);
	}
	gfx_text_raster(0.0f);
	if (t >= 1.0f)
		moving = false;
	/* 5.11: only for a page that does not fit. */
	int max = page_max;
	if (max > 0) {
		ui_rect track = { area.x + area.w, area.y,
		                  LYRICS_SCROLL_W, area.h };
		int thumb_h = area.h * visible_rows() / (doc->count > 0
		                                         ? doc->count : 1);
		thumb_h = thumb_h < SP_3 ? SP_3
		        : thumb_h > area.h / 2 ? area.h / 2 : thumb_h;
		int thumb_y = area.y + (area.h - thumb_h) * scroll / max;
		ui_fill(track, with_alpha(COL_CAPA, words));
		ui_fill((ui_rect){ track.x, thumb_y, track.w, thumb_h },
		        with_alpha(COL_CLOROFILA, words));
	}
	drawn_valid = true;
}
