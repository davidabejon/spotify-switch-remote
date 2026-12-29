/* The queue: a page of the Playing tab (docs/STYLES.md 7.16), opened from
 * its button or with Y, B back to the player.
 *
 * At the left, under the cover of what plays (drawn by the caller), its
 * title and artist, a back button and the name of what is queued. At the
 * right, the tracks that follow in the order they play (track_list.h),
 * starting over when the queue repeats. A, or a tap on the focused row,
 * plays the focused track; X takes it out of the queue, asked twice. The
 * list may change while open: the focus stays on its track.
 *
 * It owns no queue: main.c passes it in and does what the actions say. Main
 * thread only. */
#ifndef VIEW_QUEUE_H
#define VIEW_QUEUE_H

#include "details.h"
#include "lang.h"
#include "queue_logic.h"
#include "spclient.h"

#include <3ds.h>

#include <stdbool.h>

typedef struct {
	const sp_track *tracks;   /* main.c's arrays, which never move */
	const int *order;         /* the indexes into `tracks`, as they play */
	int count;
	int current;              /* the position playing */
	const queue_origin *origin;
	/* The header's marks: the queue was shuffled, and how it repeats. */
	bool shuffled;
	queue_repeat repeat;
	bool adding;              /* a radio's next tracks are on their way */
	bool wraps;               /* past the end it starts over */
	/* Changes when the rows' contents change under the same places. */
	unsigned revision;
	/* Another device's queue: nothing can be removed from it. */
	bool read_only;
} queue_info;

typedef enum {
	QUEUE_VIEW_NONE,
	/* Play, or remove, view_queue_track(). */
	QUEUE_VIEW_PLAY,
	QUEUE_VIEW_REMOVE,
	/* B: back to the player. */
	QUEUE_VIEW_BACK,
	/* SELECT: switch the language. */
	QUEUE_VIEW_LANGUAGE
} queue_view_action;

/* After ui_init and icons_init. */
bool view_queue_init(void);
void view_queue_exit(void);

/* The page was just opened: the next view_queue_set starts it at the track
 * playing. */
void view_queue_open(void);
/* Coming back to the tab: no press or drag carries over. */
void view_queue_enter(void);

/* The queue now. Before view_queue_update and view_queue_dirty. */
void view_queue_set(const queue_info *info);

/* Takes the covers' pool before a frame draws the page, so the ones
 * already fetched show in its first frame. */
void view_queue_claim_thumbs(void);

/* Once per frame, after hidScanInput. START and the tabs stay with the
 * caller. */
queue_view_action view_queue_update(u32 down);

/* The track (an index into queue_info.tracks) of the last PLAY or REMOVE
 * returned. */
int view_queue_track(void);

/* A bubble over the queue for a moment (view_player_notice). */
void view_queue_notice(str_id text, bool ok);

bool view_queue_dirty(void);
void view_queue_draw_bottom(void);

#endif
