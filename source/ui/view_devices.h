/* The device picker: a page of the Playing tab, over its player. This
 * console and the Spotify Connect devices of the account, as remote.h lists
 * them; A or a tap picks one, B goes back. Its layout is in
 * remote_mode_logic.h. Main thread only. */
#ifndef VIEW_DEVICES_H
#define VIEW_DEVICES_H

#include "lang.h"

#include <3ds.h>

#include <stdbool.h>

typedef enum {
	DEVICES_VIEW_NONE,
	/* view_devices_choice(): a device's place in remote.h's list, or -1
	 * for this console. */
	DEVICES_VIEW_CHOOSE,
	DEVICES_VIEW_BACK
} devices_view_action;

bool view_devices_init(void);
void view_devices_exit(void);
/* The page was just opened: the focus starts on what is chosen. */
void view_devices_open(void);
/* Coming back to the tab: no press carries over. */
void view_devices_enter(void);
/* Once per frame, after hidScanInput. */
devices_view_action view_devices_update(u32 down);
int view_devices_choice(void);
void view_devices_notice(str_id text, bool ok);
bool view_devices_dirty(void);
void view_devices_draw_bottom(void);

#endif
