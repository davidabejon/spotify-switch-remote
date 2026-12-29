/* The remote control mode: another Spotify Connect device plays and this
 * console only controls it. Behind it, the dealer (platform/dealer.h) and
 * what its clusters say (ui/remote_logic.h); in front, the same
 * player_info and queue_info the screens take from the local player, and the
 * same actions. The console is never a Connect device, so moving the music
 * to or from it is done by playing and pausing, not by transferring. Main
 * thread only. */
#ifndef REMOTE_H
#define REMOTE_H

#include "details.h"
#include "remote_logic.h"
#include "session.h"
#include "view_player.h"
#include "view_queue.h"

#include <stdbool.h>
#include <stdint.h>

/* The picker is open (or closed): the dealer runs while it is, or while
 * remote. */
void remote_browse(const spotify_session *session, bool open);
/* Another device is the one controlled. */
bool remote_active(void);
/* Once per frame, remote or not: the dealer's clusters and results, the
 * tracks' names, and what waits for them. */
void remote_poll(spotify_session *session);

/* The devices to pick from, how many, and which one is chosen (-1: this
 * console). */
int remote_device_count(void);
const remote_device *remote_device_at(int i);
int remote_chosen_index(void);
/* What the picker says with nothing to list: STR_COUNT when it lists. */
str_id remote_browse_state(void);

/* A device was picked, by its place in the list; or this console (-1). */
void remote_choose(spotify_session *session, int i);
/* Ends the mode at once, with nothing brought back: the connection or the
 * session is going. Gives the queue saved back to the player. */
void remote_end(spotify_session *session);
/* Before tls_set_abort(true), since the dealer's goodbye is a request; and
 * after it, the worker that names tracks. Both wait. */
void remote_stop_dealer(void);
void remote_stop_workers(void);

player_info remote_snapshot(void);
void remote_queue_info(queue_info *out);
/* The track the device plays, NULL when it has none. Until its metadata
 * arrives only the URI (and what the device sent) is filled. */
const sp_track *remote_now(void);
/* The same once named, else NULL: what the lyrics are asked with. */
const sp_track *remote_now_named(void);
uint32_t remote_position(void);
bool remote_is_shuffled(void);
/* The device's queue as this console lists it: the track playing first. */
const sp_track *remote_tracks(int *count);

void remote_toggle(void);
void remote_next_track(void);
void remote_previous(void);
void remote_seek(int permille);
void remote_shuffle(void);
void remote_repeat_cycle(void);
void remote_volume(int direction);
/* A row of the queue's page: its place in remote_tracks. */
void remote_jump(int track);
/* Plays `track` on the device, from the list `list_uri` (may be NULL). */
void remote_play(const sp_track *track, const char *list_uri);

#endif
