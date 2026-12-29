/* The part of citro2d/citro3d this app uses, on SDL2 (c2d.c).
 *
 * Coordinates are in units: the canvas is 640x360 units and one unit is 3 px
 * of the 1920x1080 window (docs/STYLES.md 4). Drawing is relative to the
 * origin of the current scene (gfx_scene): the ficha column on the left
 * (GFX_TOP), the panel column on the right (GFX_BOTTOM), or the whole
 * canvas (GFX_FULL). `z` is ignored: things paint in call order. Main
 * thread only. */
#ifndef C2D_COMPAT_H
#define C2D_COMPAT_H

#include "3ds.h"

typedef enum { GFX_TOP, GFX_BOTTOM, GFX_FULL } gfxScreen_t;

/* Where each scene's origin is, in units. */
#define GFX_FICHA_X 16
#define GFX_PANEL_X 288

bool gfx_init(void);
void gfx_exit(void);
/* A frame: clears to the background gradient; then scenes; then present. */
void gfx_begin(void);
void gfx_scene(gfxScreen_t scene);
void gfx_end(void);
/* A frame's worth of sleep, when nothing is drawn. */
void gfx_wait(void);
/* The background gradient again over a rectangle of the current scene. */
void gfx_background(float x, float y, float w, float h);
/* Draws only inside this rectangle of the current scene, until unclip. */
void gfx_clip(int x, int y, int w, int h);
void gfx_unclip(void);

/* --- Textures and images ----------------------------------------------
 * `data` is laid out as a GPU_RGBA8 texture of the 3DS (8x8 Morton tiles,
 * bytes A,B,G,R: ui/image_util.h); C3D_TexFlush uploads it. Width and
 * height are multiples of 8. */
typedef enum { GPU_RGBA8 } GPU_TEXCOLOR;
typedef enum { GPU_NEAREST, GPU_LINEAR } GPU_TEXTURE_FILTER_PARAM;
typedef struct {
	void *data;
	u16 width, height;
	void *sdl;       /* SDL_Texture, made on the first flush */
	int linear;
} C3D_Tex;
typedef struct {
	u16 width, height;
	float left, top, right, bottom;   /* top = 1.0 is the first row */
} Tex3DS_SubTexture;
typedef struct {
	C3D_Tex *tex;
	const Tex3DS_SubTexture *subtex;
} C2D_Image;

bool C3D_TexInit(C3D_Tex *tex, u16 width, u16 height, GPU_TEXCOLOR format);
void C3D_TexDelete(C3D_Tex *tex);
void C3D_TexFlush(C3D_Tex *tex);
void C3D_TexSetFilter(C3D_Tex *tex, GPU_TEXTURE_FILTER_PARAM mag,
                      GPU_TEXTURE_FILTER_PARAM min);

/* --- Shapes ------------------------------------------------------------ */
static inline u32 C2D_Color32(u8 r, u8 g, u8 b, u8 a)
{
	return (u32)r | (u32)g << 8 | (u32)b << 16 | (u32)a << 24;
}

bool C2D_DrawRectSolid(float x, float y, float z, float w, float h,
                       u32 color);
/* A colour per corner: top left, top right, bottom left, bottom right. */
bool C2D_DrawRectangle(float x, float y, float z, float w, float h, u32 tl,
                       u32 tr, u32 bl, u32 br);

typedef struct {
	u32 color;     /* replaces the image's colour, by `blend` */
	float blend;
	float alpha;
} C2D_ImageTint;
static inline void C2D_PlainImageTint(C2D_ImageTint *tint, u32 color,
                                      float blend)
{
	tint->color = color;
	tint->blend = blend;
	tint->alpha = 1.0f;
}
static inline void C2D_AlphaImageTint(C2D_ImageTint *tint, float alpha)
{
	tint->color = 0xFFFFFFFF;
	tint->blend = 0.0f;
	tint->alpha = alpha;
}
/* One texel of the subtexture is one unit, times the scale. */
bool C2D_DrawImageAt(C2D_Image image, float x, float y, float z,
                     const C2D_ImageTint *tint, float sx, float sy);
static inline void C2D_Flush(void) {}

/* --- Text ---------------------------------------------------------------
 * At scale 1 a line is 30 units tall, as with the 3DS system font, so the
 * type scale of theme.h means the same. */
typedef struct C2D_TextBuf_s *C2D_TextBuf;
typedef struct {
	C2D_TextBuf buf;
	const char *str;      /* owned by buf; may hold '\n' */
	float width;          /* units at scale 1, the widest line */
	u32 lines;
	u32 words;
} C2D_Text;

#define C2D_AtBaseline   BIT(0)
#define C2D_WithColor    BIT(1)
#define C2D_AlignLeft    0
#define C2D_AlignRight   BIT(2)
#define C2D_AlignCenter  BIT(3)
#define C2D_WordWrap     BIT(4)

C2D_TextBuf C2D_TextBufNew(size_t max_glyphs);
void C2D_TextBufDelete(C2D_TextBuf buf);
void C2D_TextBufClear(C2D_TextBuf buf);
const char *C2D_TextParse(C2D_Text *text, C2D_TextBuf buf, const char *str);
static inline void C2D_TextOptimize(const C2D_Text *text) { (void)text; }
void C2D_TextGetDimensions(const C2D_Text *text, float sx, float sy,
                           float *width, float *height);
/* Text drawn from now on is rendered at `scale` and stretched to the size
 * each draw asks for, for one that grows or shrinks: rendering every size
 * in between is far too slow. 0 to render each at its own again. */
void gfx_text_raster(float scale);

/* Then, by flags: u32 colour (C2D_WithColor), double wrap width in units
 * (C2D_WordWrap). `y` is the top of the line. */
void C2D_DrawText(const C2D_Text *text, u32 flags, float x, float y, float z,
                  float sx, float sy, ...);

#endif
