/* citro2d.h on SDL2 and SDL2_ttf, with the console's shared fonts. */
#include <switch.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "3ds.h"
#include "citro2d.h"
#include "theme.h"

/* Pixels per unit. */
#define S 3
#define WIN_W 1920
#define WIN_H 1080
/* A line at scale 1, in units, and the font size that fits it. */
#define LINE_UNITS 30.0f
#define FONT_PX_AT_1 60.0f

static SDL_Window *window;
static SDL_Renderer *renderer;
static int origin_x, origin_y;

/* --- Frames -------------------------------------------------------------- */

static void fonts_exit(void);
static void fonts_init(void);

bool gfx_init(void)
{
	if (SDL_Init(SDL_INIT_VIDEO) != 0 || TTF_Init() != 0)
		return false;
	window = SDL_CreateWindow("", 0, 0, WIN_W, WIN_H, 0);
	if (window)
		renderer = SDL_CreateRenderer(window, -1,
			SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (!renderer) {
		gfx_exit();
		return false;
	}
	fonts_init();
	return true;
}

void gfx_exit(void)
{
	fonts_exit();
	if (renderer)
		SDL_DestroyRenderer(renderer);
	if (window)
		SDL_DestroyWindow(window);
	renderer = NULL;
	window = NULL;
	TTF_Quit();
	SDL_Quit();
}

static SDL_Color sdl_color(u32 c)
{
	SDL_Color out = { (u8)c, (u8)(c >> 8), (u8)(c >> 16), (u8)(c >> 24) };
	return out;
}

/* The background's colour at `y` units from the top. */
static u32 background_at(float y)
{
	u32 out = 0;
	for (int shift = 0; shift < 32; shift += 8) {
		int top = (int)((COL_FONDO_SUP >> shift) & 0xFF);
		int bottom = (int)((COL_FONDO_INF >> shift) & 0xFF);
		int c = top + (int)((bottom - top) * y / SCREEN_H);
		out |= (u32)(c < 0 ? 0 : c > 255 ? 255 : c) << shift;
	}
	return out;
}

static void gradient_px(float x, float y, float w, float h, u32 tl, u32 tr,
                        u32 bl, u32 br)
{
	SDL_Vertex v[4] = {
		{ { x, y }, sdl_color(tl), { 0, 0 } },
		{ { x + w, y }, sdl_color(tr), { 0, 0 } },
		{ { x, y + h }, sdl_color(bl), { 0, 0 } },
		{ { x + w, y + h }, sdl_color(br), { 0, 0 } },
	};
	static const int order[6] = { 0, 1, 2, 2, 1, 3 };
	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(renderer, NULL, v, 4, order, 6);
}

/* Nested clips keep to what the outer ones allow: a marquee inside a
 * clipped list. */
static SDL_Rect clips[4];
static int clip_count;

void gfx_begin(void)
{
	SDL_Event event;
	while (SDL_PollEvent(&event)) {
	}
	origin_x = origin_y = 0;
	clip_count = 0;
	nx_hint_clear();
	SDL_RenderSetClipRect(renderer, NULL);
	gradient_px(0, 0, WIN_W, WIN_H, COL_FONDO_SUP, COL_FONDO_SUP,
	            COL_FONDO_INF, COL_FONDO_INF);
}

void gfx_scene(gfxScreen_t scene)
{
	origin_x = scene == GFX_TOP ? GFX_FICHA_X
	           : scene == GFX_BOTTOM ? GFX_PANEL_X : 0;
	origin_y = 0;
}

void gfx_end(void)
{
	SDL_RenderPresent(renderer);
}

void gfx_wait(void)
{
	SDL_Delay(16);
}

void gfx_background(float x, float y, float w, float h)
{
	if (w <= 0 || h <= 0)
		return;
	u32 top = background_at(y + origin_y);
	u32 bottom = background_at(y + origin_y + h);
	C2D_DrawRectangle(x, y, 0, w, h, top, top, bottom, bottom);
}

void gfx_clip(int x, int y, int w, int h)
{
	SDL_Rect r = { (x + origin_x) * S, (y + origin_y) * S,
	               w > 0 ? w * S : 0, h > 0 ? h * S : 0 };
	if (clip_count > 0 &&
	    !SDL_IntersectRect(&clips[clip_count - 1], &r, &r))
		r.w = r.h = 0;
	if (clip_count < 4)
		clips[clip_count++] = r;
	SDL_RenderSetClipRect(renderer, &r);
}

void gfx_unclip(void)
{
	if (clip_count > 0)
		clip_count--;
	SDL_RenderSetClipRect(renderer, clip_count > 0 ? &clips[clip_count - 1]
	                                               : NULL);
}

/* Both edges rounded the same way, so touching rectangles stay touching. */
static SDL_Rect unit_rect(float x, float y, float w, float h)
{
	int x0 = (int)SDL_lroundf((x + origin_x) * S);
	int y0 = (int)SDL_lroundf((y + origin_y) * S);
	int x1 = (int)SDL_lroundf((x + w + origin_x) * S);
	int y1 = (int)SDL_lroundf((y + h + origin_y) * S);
	SDL_Rect r = { x0, y0, x1 - x0, y1 - y0 };
	return r;
}

bool C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 color)
{
	(void)z;
	SDL_Color c = sdl_color(color);
	SDL_Rect r = unit_rect(x, y, w, h);
	SDL_SetRenderDrawBlendMode(renderer, c.a == 255 ? SDL_BLENDMODE_NONE
	                                                : SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
	SDL_RenderFillRect(renderer, &r);
	return true;
}

bool C2D_DrawRectangle(float x, float y, float z, float w, float h, u32 tl,
                       u32 tr, u32 bl, u32 br)
{
	(void)z;
	SDL_Rect r = unit_rect(x, y, w, h);
	gradient_px((float)r.x, (float)r.y, (float)r.w, (float)r.h, tl, tr, bl,
	            br);
	return true;
}

/* --- Textures ------------------------------------------------------------ */

bool C3D_TexInit(C3D_Tex *tex, u16 width, u16 height, GPU_TEXCOLOR format)
{
	(void)format;
	memset(tex, 0, sizeof(*tex));
	tex->data = calloc((size_t)width * height, 4);
	if (!tex->data)
		return false;
	tex->width = width;
	tex->height = height;
	tex->linear = 1;
	return true;
}

void C3D_TexDelete(C3D_Tex *tex)
{
	if (tex->sdl)
		SDL_DestroyTexture(tex->sdl);
	free(tex->data);
	memset(tex, 0, sizeof(*tex));
}

void C3D_TexSetFilter(C3D_Tex *tex, GPU_TEXTURE_FILTER_PARAM mag,
                      GPU_TEXTURE_FILTER_PARAM min)
{
	(void)min;
	tex->linear = mag == GPU_LINEAR;
	if (tex->sdl)
		SDL_SetTextureScaleMode(tex->sdl, tex->linear
		                        ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
}

void C3D_TexFlush(C3D_Tex *tex)
{
	if (!tex->data)
		return;
	if (!tex->sdl) {
		tex->sdl = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
		                             SDL_TEXTUREACCESS_STATIC, tex->width,
		                             tex->height);
		if (!tex->sdl)
			return;
		SDL_SetTextureBlendMode(tex->sdl, SDL_BLENDMODE_BLEND);
		C3D_TexSetFilter(tex, tex->linear ? GPU_LINEAR : GPU_NEAREST,
		                 GPU_LINEAR);
	}
	u8 *flat = malloc((size_t)tex->width * tex->height * 4);
	if (!flat)
		return;
	const u8 *src = tex->data;
	for (u32 y = 0; y < tex->height; y++) {
		u32 row = (y >> 3) * (tex->width >> 3);
		u32 ym = ((y & 1) << 1) | ((y & 2) << 2) | ((y & 4) << 3);
		u8 *out = flat + (size_t)y * tex->width * 4;
		for (u32 x = 0; x < tex->width; x++, out += 4) {
			u32 xm = (x & 1) | ((x & 2) << 1) | ((x & 4) << 2);
			const u8 *p = src + (size_t)(((row + (x >> 3)) << 6) + xm + ym) * 4;
			out[0] = p[3];
			out[1] = p[2];
			out[2] = p[1];
			out[3] = p[0];
		}
	}
	SDL_UpdateTexture(tex->sdl, NULL, flat, tex->width * 4);
	free(flat);
}

bool C2D_DrawImageAt(C2D_Image image, float x, float y, float z,
                     const C2D_ImageTint *tint, float sx, float sy)
{
	(void)z;
	C3D_Tex *tex = image.tex;
	const Tex3DS_SubTexture *sub = image.subtex;
	if (!tex || !tex->sdl || !sub)
		return false;
	SDL_Rect src = {
		(int)SDL_lroundf(sub->left * tex->width),
		(int)SDL_lroundf((1.0f - sub->top) * tex->height),
		(int)SDL_lroundf((sub->right - sub->left) * tex->width),
		(int)SDL_lroundf((sub->top - sub->bottom) * tex->height),
	};
	SDL_Rect dst = unit_rect(x, y, sub->width * sx, sub->height * sy);
	SDL_Color c = { 255, 255, 255, 255 };
	float alpha = 1.0f;
	if (tint) {
		/* A full replacement: the image is white (icons.c). */
		if (tint->blend >= 0.5f)
			c = sdl_color(tint->color);
		alpha = tint->alpha;
	}
	SDL_SetTextureColorMod(tex->sdl, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(tex->sdl, (u8)(alpha * 255.0f + 0.5f));
	SDL_RenderCopy(renderer, tex->sdl, &src, &dst);
	return true;
}

/* --- Fonts ---------------------------------------------------------------- */

/* The shared fonts, in the order a character is looked for. */
static const PlSharedFontType font_types[] = {
	PlSharedFontType_Standard, PlSharedFontType_ChineseSimplified,
	PlSharedFontType_ExtChineseSimplified,
	PlSharedFontType_ChineseTraditional, PlSharedFontType_KO,
	PlSharedFontType_NintendoExt,
};
#define FACES ((int)(sizeof(font_types) / sizeof(font_types[0])))

typedef struct {
	int px;
	TTF_Font *face[FACES];
} sized_font;

#define SIZES 12
static sized_font sized[SIZES];
static int sized_count;
static PlFontData font_data[FACES];
static bool font_ok[FACES];

static void fonts_init(void)
{
	plInitialize(PlServiceType_User);
	for (int i = 0; i < FACES; i++)
		font_ok[i] = R_SUCCEEDED(plGetSharedFontByType(&font_data[i],
		                                               font_types[i]));
}

static void glyphs_clear(void);

static void fonts_exit(void)
{
	glyphs_clear();
	for (int s = 0; s < sized_count; s++)
		for (int i = 0; i < FACES; i++)
			if (sized[s].face[i])
				TTF_CloseFont(sized[s].face[i]);
	sized_count = 0;
	plExit();
}

static sized_font *font_of(int px)
{
	for (int s = 0; s < sized_count; s++)
		if (sized[s].px == px)
			return &sized[s];
	if (sized_count == SIZES)
		return &sized[SIZES - 1];
	sized_font *f = &sized[sized_count++];
	memset(f, 0, sizeof(*f));
	f->px = px;
	return f;
}

static TTF_Font *face_of(sized_font *f, int i)
{
	if (!f->face[i] && font_ok[i]) {
		SDL_RWops *rw = SDL_RWFromConstMem(font_data[i].address,
		                                   (int)font_data[i].size);
		if (rw)
			f->face[i] = TTF_OpenFontRW(rw, 1, f->px);
		if (f->face[i])
			TTF_SetFontHinting(f->face[i], TTF_HINTING_LIGHT);
	}
	return f->face[i];
}

static size_t utf8_next(const char *s, u32 *cp)
{
	const u8 *p = (const u8 *)s;
	int n = p[0] < 0x80 ? 1 : (p[0] >> 5) == 6 ? 2 : (p[0] >> 4) == 14 ? 3
	        : (p[0] >> 3) == 30 ? 4 : 0;
	if (!n) {
		*cp = 0xFFFD;
		return 1;
	}
	u32 v = n == 1 ? p[0] : p[0] & (0x7F >> n);
	for (int i = 1; i < n; i++) {
		if ((p[i] & 0xC0) != 0x80) {
			*cp = 0xFFFD;
			return (size_t)i;
		}
		v = v << 6 | (p[i] & 0x3F);
	}
	*cp = v;
	return (size_t)n;
}

static int face_for(sized_font *f, u32 cp)
{
	if (cp < 0x80)
		return 0;
	for (int i = 0; i < FACES; i++) {
		TTF_Font *font = face_of(f, i);
		if (font && TTF_GlyphIsProvided32(font, cp))
			return i;
	}
	return 0;
}

/* The bytes from `s` (at most `len`) drawn with one face. */
static size_t run_length(sized_font *f, const char *s, size_t len, int *face)
{
	size_t at = 0;
	u32 cp;
	size_t n = utf8_next(s, &cp);
	*face = face_for(f, cp);
	at = n;
	while (at < len) {
		n = utf8_next(s + at, &cp);
		if (cp != ' ' && face_for(f, cp) != *face)
			break;
		at += n;
	}
	return at > len ? len : at;
}

/* How far the glyphs of a line reach past the first face's cell, in px: the
 * console's fonts have tails and accents outside their declared height. */
typedef struct {
	int above, below;
} overhang;

/* The px SDL_ttf moves a rendered run's baseline down to fit what rises
 * over the face's ascent. */
static int raised_px(TTF_Font *font, const char *s)
{
	int ascent = TTF_FontAscent(font), raised = 0;
	size_t len = strlen(s);
	for (size_t at = 0; at < len;) {
		u32 cp;
		at += utf8_next(s + at, &cp);
		int maxy;
		if (TTF_GlyphMetrics32(font, cp, NULL, NULL, NULL, &maxy, NULL) == 0 &&
		    maxy - ascent > raised)
			raised = maxy - ascent;
	}
	return raised;
}

/* Runs `len` bytes of one line through the faces: the width in px. With
 * `over`, how far it reaches outside the cell, added to what it holds. With
 * `target`, the glyphs drawn on it, the cell's top `over->above` down. */
static int line_px(sized_font *f, const char *s, size_t len,
                   overhang *over, SDL_Surface *target)
{
	int x = 0;
	char chunk[1024];
	while (len) {
		int face;
		size_t n = run_length(f, s, len, &face);
		if (n >= sizeof(chunk))
			n = sizeof(chunk) - 1;
		memcpy(chunk, s, n);
		chunk[n] = '\0';
		TTF_Font *font = face_of(f, face);
		int w = 0, h = 0;
		if (font && TTF_SizeUTF8(font, chunk, &w, &h) == 0) {
			if (over) {
				/* Baselines together. */
				TTF_Font *first = face_of(f, 0);
				int top = TTF_FontAscent(first) - TTF_FontAscent(font) -
				          raised_px(font, chunk);
				if (target) {
					SDL_Color white = { 255, 255, 255, 255 };
					SDL_Surface *piece = TTF_RenderUTF8_Blended(font, chunk,
					                                            white);
					if (piece) {
						SDL_Rect dst = { x, over->above + top, 0, 0 };
						SDL_SetSurfaceBlendMode(piece,
						                        SDL_BLENDMODE_NONE);
						SDL_BlitSurface(piece, NULL, target, &dst);
						SDL_FreeSurface(piece);
					}
				} else {
					int below = top + h - TTF_FontHeight(first);
					if (-top > over->above)
						over->above = -top;
					if (below > over->below)
						over->below = below;
				}
			}
			x += w;
		}
		s += n;
		len -= n;
	}
	return x;
}

/* --- Rendered lines, kept -------------------------------------------------- */

typedef struct {
	char *text;
	int px;
	u32 hash;
	SDL_Texture *tex;
	int w, h;
	overhang over;
	u32 used;
} cached_line;

#define LINES 384
static cached_line cache[LINES];
static u32 cache_clock;

static void glyphs_clear(void)
{
	for (int i = 0; i < LINES; i++) {
		if (cache[i].tex)
			SDL_DestroyTexture(cache[i].tex);
		free(cache[i].text);
		memset(&cache[i], 0, sizeof(cache[i]));
	}
}

static cached_line *line_texture(const char *s, size_t len, int px)
{
	u32 hash = 2166136261u ^ (u32)px;
	for (size_t i = 0; i < len; i++)
		hash = (hash ^ (u8)s[i]) * 16777619u;
	int victim = 0;
	for (int i = 0; i < LINES; i++) {
		cached_line *c = &cache[i];
		if (c->text && c->hash == hash && c->px == px &&
		    strlen(c->text) == len && memcmp(c->text, s, len) == 0) {
			c->used = ++cache_clock;
			return c;
		}
		if (c->used < cache[victim].used)
			victim = i;
	}
	sized_font *f = font_of(px);
	TTF_Font *first = face_of(f, 0);
	overhang over = { 0, 0 };
	int w = line_px(f, s, len, &over, NULL);
	if (!first || w <= 0)
		return NULL;
	if (w > 4096)
		w = 4096;
	SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, w,
		TTF_FontHeight(first) + over.above + over.below, 32,
		SDL_PIXELFORMAT_ARGB8888);
	if (!surface)
		return NULL;
	line_px(f, s, len, &over, surface);
	cached_line *c = &cache[victim];
	if (c->tex)
		SDL_DestroyTexture(c->tex);
	free(c->text);
	memset(c, 0, sizeof(*c));
	c->tex = SDL_CreateTextureFromSurface(renderer, surface);
	c->w = surface->w;
	c->h = surface->h;
	c->over = over;
	SDL_FreeSurface(surface);
	c->text = malloc(len + 1);
	if (!c->tex || !c->text) {
		if (c->tex)
			SDL_DestroyTexture(c->tex);
		free(c->text);
		memset(c, 0, sizeof(*c));
		return NULL;
	}
	memcpy(c->text, s, len);
	c->text[len] = '\0';
	c->px = px;
	c->hash = hash;
	c->used = ++cache_clock;
	SDL_SetTextureBlendMode(c->tex, SDL_BLENDMODE_BLEND);
	SDL_SetTextureScaleMode(c->tex, SDL_ScaleModeLinear);
	return c;
}

/* --- Text ------------------------------------------------------------------ */

typedef struct node {
	struct node *next;
	char str[];
} node;

struct C2D_TextBuf_s {
	node *first;
};

C2D_TextBuf C2D_TextBufNew(size_t max_glyphs)
{
	(void)max_glyphs;
	return calloc(1, sizeof(struct C2D_TextBuf_s));
}

void C2D_TextBufClear(C2D_TextBuf buf)
{
	while (buf->first) {
		node *next = buf->first->next;
		free(buf->first);
		buf->first = next;
	}
}

void C2D_TextBufDelete(C2D_TextBuf buf)
{
	if (!buf)
		return;
	C2D_TextBufClear(buf);
	free(buf);
}

static int font_px(float scale)
{
	int px = (int)(FONT_PX_AT_1 * scale + 0.5f);
	return px < 8 ? 8 : px;
}

/* The widest line of `s` at `scale`, in units. */
static float text_units(const char *s, float scale)
{
	sized_font *f = font_of(font_px(scale));
	int widest = 0;
	for (;;) {
		const char *end = strchr(s, '\n');
		size_t len = end ? (size_t)(end - s) : strlen(s);
		int w = len ? line_px(f, s, len, NULL, NULL) : 0;
		if (w > widest)
			widest = w;
		if (!end)
			break;
		s = end + 1;
	}
	return (float)widest / S;
}

const char *C2D_TextParse(C2D_Text *text, C2D_TextBuf buf, const char *str)
{
	memset(text, 0, sizeof(*text));
	size_t len = strlen(str);
	node *n = malloc(sizeof(*n) + len + 1);
	if (!n) {
		text->str = "";
		return str;
	}
	memcpy(n->str, str, len + 1);
	n->next = buf->first;
	buf->first = n;
	text->buf = buf;
	text->str = n->str;
	text->lines = 1;
	for (const char *p = n->str; *p; p++) {
		if (*p == '\n')
			text->lines++;
		else if (*p != ' ' && (p == n->str || p[-1] == ' ' || p[-1] == '\n'))
			text->words++;
	}
	text->width = text_units(n->str, 1.0f);
	return str + len;
}

void C2D_TextGetDimensions(const C2D_Text *text, float sx, float sy,
                           float *width, float *height)
{
	/* Measured at the size it is drawn at, so fitting is exact. */
	if (width)
		*width = text->str ? text_units(text->str, sx) : 0;
	if (height)
		*height = text->lines * LINE_UNITS * sy;
}

static float raster_scale;

void gfx_text_raster(float scale)
{
	raster_scale = scale;
}

/* `ratio`: how much the rendered line is stretched. */
static void draw_line(const char *s, size_t len, int px, float x, float y,
                      float scale, float ratio, u32 flags, u32 color)
{
	if (!len)
		return;
	cached_line *c = line_texture(s, len, px);
	if (!c)
		return;
	float w = c->w * ratio;
	float left = (x + origin_x) * S;
	if (flags & C2D_AlignCenter)
		left -= w / 2;
	else if (flags & C2D_AlignRight)
		left -= w;
	/* The face's own height centred in the line's cell: what overhangs it
	 * spills out on its side. */
	float cell = LINE_UNITS * scale * S;
	int body = c->h - c->over.above - c->over.below;
	float top = (y + origin_y) * S + (cell - body * ratio) / 2 -
	            c->over.above * ratio;
	SDL_Color col = sdl_color(color);
	SDL_SetTextureColorMod(c->tex, col.r, col.g, col.b);
	SDL_SetTextureAlphaMod(c->tex, col.a);
	SDL_FRect dst = { left, top, w, c->h * ratio };
	/* At its own size, on whole pixels: between them it would blur. */
	if (ratio == 1.0f) {
		dst.x = SDL_roundf(left);
		dst.y = SDL_roundf(top);
	}
	SDL_RenderCopyF(renderer, c->tex, NULL, &dst);
}

/* How many bytes of `s` (one paragraph) go on a line `width` px wide. */
static size_t wrap_at(sized_font *f, const char *s, size_t len, int width)
{
	if (line_px(f, s, len, NULL, NULL) <= width)
		return len;
	size_t best = 0;
	for (size_t i = 1; i < len; i++)
		if (s[i] == ' ') {
			if (line_px(f, s, i, NULL, NULL) > width)
				break;
			best = i;
		}
	if (best)
		return best;
	/* One word wider than the line: cut it between characters. */
	size_t at = 0;
	while (at < len) {
		u32 cp;
		size_t n = utf8_next(s + at, &cp);
		if (at && line_px(f, s, at + n, NULL, NULL) > width)
			break;
		at += n;
	}
	return at;
}

void C2D_DrawText(const C2D_Text *text, u32 flags, float x, float y, float z,
                  float sx, float sy, ...)
{
	(void)z;
	(void)sy;
	u32 color = 0xFF000000;
	float wrap = 0;
	va_list args;
	va_start(args, sy);
	if (flags & C2D_WithColor)
		color = va_arg(args, u32);
	if (flags & C2D_WordWrap)
		wrap = (float)va_arg(args, double);
	va_end(args);
	if (!text->str)
		return;
	float base = raster_scale > 0 ? raster_scale : sx;
	int px = font_px(base);
	sized_font *f = font_of(px);
	const char *s = text->str;
	for (;;) {
		const char *end = strchr(s, '\n');
		size_t len = end ? (size_t)(end - s) : strlen(s);
		do {
			size_t n = wrap > 0 ? wrap_at(f, s, len, (int)(wrap * S)) : len;
			draw_line(s, n, px, x, y, sx, sx / base, flags, color);
			y += LINE_UNITS * sx;
			s += n;
			len -= n;
			while (len && *s == ' ') {
				s++;
				len--;
			}
		} while (len);
		if (!end)
			break;
		s = end + 1;
	}
}
