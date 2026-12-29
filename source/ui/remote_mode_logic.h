/* What the remote control mode decides on its own (remote.h): the context a
 * list plays on another device, volume steps and the device picker's layout.
 * Pure C with no console headers, tested in tests/remote_mode_logic_test.c. */
#ifndef REMOTE_MODE_LOGIC_H
#define REMOTE_MODE_LOGIC_H

#include "layout.h"
#include "theme.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* The Liked Songs of the lists (SP_LIKED_URI). */
#define REMOTE_LIKED_URI "spotify:collection:tracks"

/* One volume step, in percent. */
#define REMOTE_VOLUME_STEP 5

static inline bool remote_starts(const char *s, const char *prefix)
{
	return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* The context another device can play for the list `uri`: an album, a
 * playlist, an artist or a user's collection as they are, Liked Songs as
 * `username`'s collection. False, with `out` empty, for anything else (the
 * downloads, a track, nothing). */
static inline bool remote_context_for(const char *uri, const char *username,
                                      char *out, size_t size)
{
	int n = -1;
	out[0] = '\0';
	if (!uri)
		return false;
	if (strcmp(uri, REMOTE_LIKED_URI) == 0) {
		if (username && username[0])
			n = snprintf(out, size, "spotify:user:%s:collection",
			             username);
	} else if (remote_starts(uri, "spotify:album:") ||
	           remote_starts(uri, "spotify:playlist:") ||
	           remote_starts(uri, "spotify:artist:") ||
	           remote_starts(uri, "spotify:user:")) {
		n = snprintf(out, size, "%s", uri);
	}
	if (n < 0 || (size_t)n >= size) {
		out[0] = '\0';
		return false;
	}
	return true;
}

/* The context for `track`: the list's when it has one, else its album, so
 * the music goes on after it, else the track alone. */
static inline void remote_play_context(const char *list_uri,
                                       const char *username,
                                       const char *album_uri,
                                       const char *track_uri, char *out,
                                       size_t size)
{
	if (remote_context_for(list_uri, username, out, size))
		return;
	if (remote_context_for(album_uri, username, out, size))
		return;
	snprintf(out, size, "%s", track_uri ? track_uri : "");
}

/* A step up (`direction` > 0) or down from `percent`, on multiples of the
 * step, within 0..100. */
static inline int remote_volume_step(int percent, int direction)
{
	int step = REMOTE_VOLUME_STEP;
	int next = direction > 0 ? (percent / step + 1) * step
	                         : ((percent + step - 1) / step - 1) * step;
	return next < 0 ? 0 : next > 100 ? 100 : next;
}

/* --- The device picker ------------------------------------------------ */

/* The rows on screen: under the heading, above the button bar. */
#define DEVICES_TOP (FICHA_TOP + SP_6)
#define DEVICES_PITCH (ROW_H + SP_1)
#define DEVICES_VISIBLE ((FICHA_BOTTOM - DEVICES_TOP + SP_1) / DEVICES_PITCH)

/* The row on screen in place `slot`, in the panel's coordinates. */
static inline ui_rect devices_row_rect(int slot)
{
	ui_rect r = { SP_2, DEVICES_TOP + slot * DEVICES_PITCH,
	              SCREEN_BOTTOM_W - 2 * SP_2, ROW_H };
	return r;
}

/* The first row shown, moved as little as keeps `focus` on screen and no
 * blank rows below the last. */
static inline int devices_first(int first, int focus, int count)
{
	if (focus >= 0 && focus < first)
		first = focus;
	if (focus >= first + DEVICES_VISIBLE)
		first = focus - DEVICES_VISIBLE + 1;
	if (first > count - DEVICES_VISIBLE)
		first = count - DEVICES_VISIBLE;
	return first < 0 ? 0 : first;
}

/* The row under (x, y), or -1. */
static inline int devices_hit(int x, int y, int first, int count)
{
	for (int i = 0; i < DEVICES_VISIBLE && first + i < count; i++)
		if (ui_rect_contains(devices_row_rect(i), x, y))
			return first + i;
	return -1;
}

#endif
