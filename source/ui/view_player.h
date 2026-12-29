/* The Playing tab (docs/STYLES.md 7.5), laid out on the whole canvas: up
 * next, the track, the progress bar and the controls (the skips also while
 * a track loads or after it failed). The cover goes in the column
 * (artwork.h), drawn by the caller.
 *
 * The audio itself lives in main.c and keeps playing on every tab; this
 * view only shows a snapshot of it (player_info) and turns input into
 * actions. Input follows STYLES.md 6: A presses the play button, left and
 * right the skip buttons, and touch acts on lifting the stylus. The stylus
 * drags the progress bar: its handle and the time follow it, and the track
 * moves there when it lifts; before the whole track has downloaded the
 * progress bar does not move and a bubble
 * (5.9) says to wait for 100%. The title, the artist and
 * the album are links, touch only, to their details
 * (5.14); the queue's button and Y open the queue (view_queue.h), the
 * lyrics' button is X, and a track under "Up next" plays it. Shuffle and
 * repeat sit at the sides of the controls, and at the left a button says
 * where the track is in the downloads -- an arrow, a clock, its share, a
 * check -- and keeps it on the SD card. Per 9, a GPU frame is only needed
 * when the clock's second, the pause, a press or the phase changes; the
 * download share is sampled with the clock. Main thread only. */
#ifndef VIEW_PLAYER_H
#define VIEW_PLAYER_H

#include "downloads_logic.h"
#include "lang.h"
#include "player_logic.h"
#include "queue_logic.h"
#include "spclient.h"

#include <3ds.h>

#include <stdbool.h>

typedef struct {
	player_phase phase;
	const sp_track *track;  /* NULL when idle */
	unsigned serial;        /* changes with every track started */
	int index, count;       /* place in the queue */
	/* Previous and next have somewhere to go. */
	bool has_prev, has_next;
	/* The shuffle setting, and whether this queue follows it (a radio
	 * does not). */
	bool shuffle, shuffle_usable;
	queue_repeat repeat;
	str_id stage;           /* while loading */
	bool paused;
	unsigned elapsed_s;
	unsigned duration_s;
	unsigned download_pct;
	/* The track can move to another point: playing, with its length
	 * known and its whole file downloaded. */
	bool seekable;
	const char *error;      /* when failed */
	/* Failed because Spotify refuses the account every key: no other
	 * track would play either. */
	bool refused;
	/* Where the track is in the downloads, and its share while it
	 * downloads (sampled with the clock, as download_pct). */
	dl_button saved;
	int saved_pct;
	/* No connection: the artist's and the album's links, and downloading,
	 * need one. */
	bool offline;
	/* The tracks that follow, in the order they play, and their places in
	 * the queue's list (queue_jump). */
	const sp_track *next[UPNEXT_ROWS];
	int next_track[UPNEXT_ROWS];
	int next_count;
	/* Another device plays and this console controls it (remote.h). */
	bool remote;
	/* That device's name, "" when not remote. */
	const char *device;
	/* Idle: what to say instead of "Nothing playing yet". */
	const char *idle_note;
	/* Remote, and the device allows it: its volume, 0..100. */
	bool volume_usable;
	int volume;
} player_info;

typedef enum {
	PLAYER_ACTION_NONE,
	/* A or the middle button: pause/resume, or play the track again once
	 * finished or failed. */
	PLAYER_ACTION_TOGGLE,
	PLAYER_ACTION_PREV,
	PLAYER_ACTION_NEXT,
	/* The side buttons: switch shuffle, cycle repeat. */
	PLAYER_ACTION_SHUFFLE,
	PLAYER_ACTION_REPEAT,
	/* "3 of 24", or Y: the queue. */
	PLAYER_ACTION_OPEN_QUEUE,
	/* B: back to the Search tab, the audio keeps playing. */
	PLAYER_ACTION_BACK,
	/* SELECT: switch the language. */
	PLAYER_ACTION_LANGUAGE,
	/* The links: the detail of the track playing, of its artist or of its
	 * album, on this tab. */
	PLAYER_ACTION_OPEN_TRACK,
	PLAYER_ACTION_OPEN_ARTIST,
	PLAYER_ACTION_OPEN_ALBUM,
	/* The stylus lifted from the progress bar: move the track to
	 * view_player_value() thousandths of its length. */
	PLAYER_ACTION_SEEK,
	/* A track under "Up next": play it, view_player_value() being its
	 * place in the queue's list. */
	PLAYER_ACTION_JUMP,
	/* X, or the download icon by the links: keep the track that plays on
	 * the SD card. */
	PLAYER_ACTION_DOWNLOAD,
	/* X: the lyrics on the top screen. */
	PLAYER_ACTION_LYRICS,
	/* The devices button, or a click of the right stick: the picker. */
	PLAYER_ACTION_DEVICES,
	/* Remote: the volume a step up or down, view_player_value() being +1
	 * or -1. */
	PLAYER_ACTION_VOLUME
} player_action;

bool view_player_init(void);
void view_player_exit(void);

/* Switching to the tab: no press carries over; forces a repaint. */
void view_player_enter(void);

/* What the player is doing now. Once per frame, before view_player_update
 * and view_player_dirty. `info` is copied; its strings must stay valid
 * until the next call. */
void view_player_set(const player_info *info);

/* As view_queue_claim_thumbs, for the covers of up next. */
void view_player_claim_thumbs(void);

/* Once per frame, after hidScanInput. START and the tabs stay with the
 * caller. */
player_action view_player_update(u32 down);

/* The value of the PLAYER_ACTION_SEEK (thousandths) or PLAYER_ACTION_JUMP
 * (a track) just returned. */
int view_player_value(void);

bool view_player_dirty(void);
/* A bubble over the player for a moment, as after touching the progress
 * bar too soon: `ok` for good news (a note), else a refusal. */
void view_player_notice(str_id text, bool ok);
void view_player_draw_bottom(void);

#endif
