#include "ui.h"

bool ui_init(void) { return gfx_init(); }
void ui_exit(void) { gfx_exit(); }
void ui_begin(void) { gfx_begin(); }
void ui_scene(gfxScreen_t screen) { gfx_scene(screen); }
void ui_end(void) { gfx_end(); }

void ui_background(ui_rect r)
{
	gfx_background((float)r.x, (float)r.y, (float)r.w, (float)r.h);
}

bool ui_take_restored(void) { return nx_take_restored(); }
bool ui_take_woke(void) { return nx_take_woke(); }
