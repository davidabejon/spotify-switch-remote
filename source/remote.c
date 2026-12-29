/* libnx first (compat/3ds.h). */
#include <switch.h>

#include "remote.h"

#include "app.h"
#include "dealer.h"
#include "downloads.h"
#include "player.h"
#include "queue.h"
#include "remote_mode_logic.h"
#include "settings_model.h"
#include "spclient.h"
#include "tls.h"
#include "worker.h"

#include <3ds.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Tracks named in one request, and how many names are kept. */
#define NAME_BATCH 20
#define NAME_CACHE 128
#define NAME_RETRY_MS 15000
/* How long a skip or a start is shown as loading. */
#define BUSY_MS 6000
/* How long a start waits for the device before its position is given up,
 * and a return here for the track's name. */
#define START_MS 10000
#define RETURN_MS 6000
/* How long the dealer stays to send the pause of a return. */
#define LEAVE_MS 4000
/* Below this a start is from the start. */
#define SEEK_WORTH_MS 2000

#define LIST_MAX (1 + REMOTE_NEXT_MAX)

static const spotify_session *session_now;
static bool active, browsing;
static uint64_t leaving_until;      /* the dealer stays until then */
static unsigned leaving_id;         /* or until this command answers */

/* The device chosen, and whether it has been seen playing. */
static char target[REMOTE_ID_MAX], target_name[REMOTE_TEXT_MAX];
static bool target_seen;

/* The last cluster, and the same with what was asked and not yet told. */
static remote_cluster truth, view, parsed;
static bool have;

/* The track playing and the ones coming next. */
static sp_track list[LIST_MAX];
static bool named[LIST_MAX];
static int list_count;
static int list_order[LIST_MAX];
/* Apart from the player's own count: the screens compare the two. */
static unsigned serial = 1u << 31, revision;
static queue_origin origin = { .kind = ORIGIN_LIST };
static bool stale;                  /* the list is to be built again */

/* The names, by URI: a ring. */
static sp_track names[NAME_CACHE];
static int names_next;
static struct {
	char uri[REMOTE_URI_MAX];
	uint64_t at;
} missed[NAME_CACHE];
static int missed_next;

static struct {
	char host[128];
	char token[1024];
	char uris[NAME_BATCH][64];
	int count, got;
	sp_track out[NAME_BATCH];
} job;
static worker task;

static uint64_t busy_until;
static str_id busy_stage;

/* A start on the device, finished once it says it plays it. */
static struct {
	bool on, paused;
	char uri[64];
	uint32_t position_ms;
	int shuffle;                    /* -1: left as the device has it */
	int repeat;
	uint64_t until;
} start;

static uint64_t returning_until;    /* 0: not returning */

static dealer_state state_seen;

/* --- Commands ----------------------------------------------------------- */

/* The builders want the two ids for the path, which the dealer writes
 * itself. */
static unsigned send(const remote_request *r, dealer_path path)
{
	unsigned id = dealer_send(r->method, path, target, r->body);
	if (!id)
		tabs_notice(STR_REMOTE_NOT_CONNECTED, false);
	return id;
}

static remote_request request;

static bool command(bool built, dealer_path path)
{
	return built && send(&request, path) != 0;
}

#define FROM "self"

static void optimistic_position(void)
{
	uint64_t now = osGetTime();
	view.position_ms = remote_position_ms(&view, (int64_t)now);
	view.received_ms = (int64_t)now;
	view.server_ms = 0;
}

static void busy(str_id stage)
{
	busy_stage = stage;
	busy_until = osGetTime() + BUSY_MS;
}

void remote_toggle(void)
{
	if (!active || !have || returning_until)
		return;
	if (!view.active_id[0]) {
		/* Nothing is playing anywhere: the music moves to the device. */
		if (view.track.uri[0] &&
		    command(remote_cmd_transfer(&request, FROM, target),
		            DEALER_PATH_TRANSFER))
			busy(STR_REMOTE_SENDING);
		return;
	}
	bool playing = remote_is_playing(&view);
	if (!command(playing ? remote_cmd_pause(&request, FROM, target)
	                     : remote_cmd_resume(&request, FROM, target),
	             DEALER_PATH_PLAYER))
		return;
	optimistic_position();
	view.paused = playing;
	view.playing = true;
}

void remote_next_track(void)
{
	if (active && command(remote_cmd_next(&request, FROM, target),
	                      DEALER_PATH_PLAYER))
		busy(STR_REMOTE_SENDING);
}

void remote_previous(void)
{
	if (active && command(remote_cmd_prev(&request, FROM, target),
	                      DEALER_PATH_PLAYER))
		busy(STR_REMOTE_SENDING);
}

static void seek_to(int64_t ms)
{
	if (!command(remote_cmd_seek(&request, FROM, target, ms),
	             DEALER_PATH_PLAYER))
		return;
	optimistic_position();
	view.position_ms = ms;
}

void remote_seek(int permille)
{
	if (active && view.duration_ms > 0)
		seek_to(view.duration_ms * permille / 1000);
}

void remote_shuffle(void)
{
	if (active && command(remote_cmd_shuffle(&request, FROM, target,
	                                         !view.shuffle),
	                      DEALER_PATH_PLAYER))
		view.shuffle = !view.shuffle;
}

void remote_repeat_cycle(void)
{
	remote_repeat next = (remote_repeat)((view.repeat + 1) % 3);
	if (active && command(remote_cmd_repeat(&request, FROM, target, next),
	                      DEALER_PATH_PLAYER))
		view.repeat = next;
}

static remote_device *target_device(remote_cluster *c)
{
	for (int i = 0; i < c->device_count; i++)
		if (strcmp(c->devices[i].id, target) == 0)
			return &c->devices[i];
	return NULL;
}

void remote_volume(int direction)
{
	remote_device *d = active ? target_device(&view) : NULL;
	if (!d || d->volume_disabled)
		return;
	int value = remote_volume_value(remote_volume_step(
		remote_volume_percent(d->volume), direction));
	if (value != d->volume &&
	    command(remote_cmd_volume(&request, FROM, target, value),
	            DEALER_PATH_VOLUME))
		d->volume = value;
}

static void play_context(const char *context, const char *uri)
{
	if (command(remote_cmd_play(&request, FROM, target, context, uri),
	            DEALER_PATH_PLAYER))
		busy(STR_REMOTE_SENDING);
}

void remote_play(const sp_track *track, const char *list_uri)
{
	if (!active || !session_now || !track || returning_until)
		return;
	char context[REMOTE_CONTEXT_MAX];
	remote_play_context(list_uri, session_now->username, track->album_uri,
	                    track->uri, context, sizeof(context));
	start.on = false;
	play_context(context, track->uri);
}

void remote_jump(int i)
{
	/* list[i] is view.next[i - 1]. */
	if (!active || i < 1 || i > view.next_count)
		return;
	const remote_next *n = &view.next[i - 1];
	/* In order, from the context, playing it from that track says the
	 * same; anything else is a skip to the entry. */
	if (view.context_uri[0] && !n->queued && !view.shuffle) {
		play_context(view.context_uri, n->uri);
		return;
	}
	if (command(remote_cmd_skip_to(&request, FROM, target, n),
	            DEALER_PATH_PLAYER))
		busy(STR_REMOTE_SENDING);
}

/* --- Names -------------------------------------------------------------- */

static const sp_track *name_of(const char *uri)
{
	for (int i = 0; i < NAME_CACHE; i++)
		if (strcmp(names[i].uri, uri) == 0)
			return &names[i];
	return NULL;
}

static bool missed_lately(const char *uri)
{
	for (int i = 0; i < NAME_CACHE; i++)
		if (strcmp(missed[i].uri, uri) == 0)
			return osGetTime() - missed[i].at < NAME_RETRY_MS;
	return false;
}

static void name_worker(void *arg)
{
	(void)arg;
	const char *uris[NAME_BATCH];
	for (int i = 0; i < job.count; i++)
		uris[i] = job.uris[i];
	char error[96];
	job.got = sp_track_metadata_batch(job.host, job.token, uris, job.count,
	                                  job.out, error, sizeof(error));
	secure_clear(job.token, sizeof(job.token));
}

/* The URI of the list's place `i`: the track playing, then what follows. */
static const char *uri_at(int i)
{
	return i == 0 ? view.track.uri : view.next[i - 1].uri;
}

static void names_poll(void)
{
	if (worker_poll(&task)) {
		for (int i = 0; i < job.got; i++) {
			names[names_next] = job.out[i];
			names_next = (names_next + 1) % NAME_CACHE;
		}
		for (int i = 0; i < job.count; i++) {
			if (name_of(job.uris[i]))
				continue;
			snprintf(missed[missed_next].uri,
			         sizeof(missed[0].uri), "%s", job.uris[i]);
			missed[missed_next].at = osGetTime();
			missed_next = (missed_next + 1) % NAME_CACHE;
		}
		stale = true;
	}
	if (worker_running(&task) || !have || !active || !session_now)
		return;
	job.count = 0;
	for (int i = 0; i < 1 + view.next_count && job.count < NAME_BATCH; i++) {
		const char *uri = uri_at(i);
		if (!remote_starts(uri, "spotify:track:") ||
		    strlen(uri) >= sizeof(job.uris[0]) || name_of(uri) ||
		    missed_lately(uri))
			continue;
		bool twice = false;
		for (int k = 0; k < job.count; k++)
			twice |= strcmp(job.uris[k], uri) == 0;
		if (!twice)
			snprintf(job.uris[job.count++], sizeof(job.uris[0]), "%s",
			         uri);
	}
	if (!job.count)
		return;
	job.got = 0;
	snprintf(job.host, sizeof(job.host), "%s", session_now->host);
	session_copy_library_token(session_now, job.token);
	if (!worker_start(&task, name_worker, NULL, SESSION_STACK))
		secure_clear(job.token, sizeof(job.token));
}

/* A track as the screens take it, from its name or from what the device
 * sent. */
static void fill(int i, sp_track *out, bool *is_named)
{
	const char *uri = uri_at(i);
	const sp_track *known = name_of(uri);
	*is_named = known != NULL;
	if (known) {
		*out = *known;
		return;
	}
	memset(out, 0, sizeof(*out));
	snprintf(out->uri, sizeof(out->uri), "%.*s", (int)sizeof(out->uri) - 1,
	         uri);
	if (i != 0)
		return;
	const remote_track *t = &view.track;
	snprintf(out->name, sizeof(out->name), "%s", t->title);
	snprintf(out->artist, sizeof(out->artist), "%s", t->artist);
	snprintf(out->album, sizeof(out->album), "%s", t->album);
	if (strlen(t->album_uri) < sizeof(out->album_uri))
		memcpy(out->album_uri, t->album_uri, strlen(t->album_uri) + 1);
	if (strlen(t->artist_uri) < sizeof(out->artist_uri))
		memcpy(out->artist_uri, t->artist_uri, strlen(t->artist_uri) + 1);
	if (remote_starts(t->image, "spotify:image:")) {
		snprintf(out->art_large, sizeof(out->art_large),
		         "https://i.scdn.co/image/%.40s",
		         t->image + strlen("spotify:image:"));
		memcpy(out->art_small, out->art_large, sizeof(out->art_small));
	}
}

/* The list from the cluster and the names; `serial` moves with anything the
 * screens would have to draw again. */
static void build_list(void)
{
	stale = false;
	int count = have && view.track.uri[0] ? 1 + view.next_count : 0;
	bool changed = count != list_count;
	for (int i = 0; i < count; i++) {
		static sp_track t;
		bool is_named;
		fill(i, &t, &is_named);
		if (changed || is_named != named[i] ||
		    strcmp(t.uri, list[i].uri) != 0 ||
		    strcmp(t.name, list[i].name) != 0)
			changed = true;
		if (i == 0 && is_named && view.duration_ms > 0)
			t.duration_ms = (int)view.duration_ms;
		list[i] = t;
		named[i] = is_named;
		list_order[i] = i;
	}
	list_count = count;
	if (!changed)
		return;
	serial++;
	revision++;
	if (count) {
		artwork_request(&cover_art, list[0].art_large);
		artwork_set_preview(&cover_art, list[0].art_small);
	} else {
		artwork_request(&cover_art, "");
	}
}

/* --- The dealer --------------------------------------------------------- */

static bool wanted(void)
{
	return active || browsing || leaving_until;
}

static void forget_cluster(void)
{
	have = false;
	memset(&truth, 0, sizeof(truth));
	memset(&view, 0, sizeof(view));
	truth.active = view.active = -1;
	stale = true;
}

static void set_target(const remote_device *d)
{
	snprintf(target, sizeof(target), "%s", d->id);
	snprintf(target_name, sizeof(target_name), "%s", d->name);
	serial++;
}

/* The music was moved from another device's side: the control follows it. */
static void follow_active(void)
{
	remote_device *d = target_device(&view);
	if (d && d->active) {
		target_seen = true;
		return;
	}
	if (target_seen && view.active >= 0) {
		set_target(&view.devices[view.active]);
		return;
	}
	static bool told;
	if (d)
		told = false;
	else if (!told) {
		told = true;
		tabs_notice(STR_REMOTE_DEVICE_GONE, false);
	}
}

static void finish_start(void)
{
	if (!start.on)
		return;
	if (osGetTime() > start.until) {
		start.on = false;
		return;
	}
	if (strcmp(truth.track.uri, start.uri) != 0 ||
	    strcmp(truth.active_id, target) != 0)
		return;
	start.on = false;
	if (start.position_ms > SEEK_WORTH_MS)
		seek_to(start.position_ms);
	if (start.shuffle >= 0 && view.shuffle != (start.shuffle != 0))
		remote_shuffle();
	if (start.repeat >= 0 && (int)view.repeat != start.repeat &&
	    command(remote_cmd_repeat(&request, FROM, target,
	                              (remote_repeat)start.repeat),
	            DEALER_PATH_PLAYER))
		view.repeat = (remote_repeat)start.repeat;
	if (start.paused &&
	    command(remote_cmd_pause(&request, FROM, target),
	            DEALER_PATH_PLAYER)) {
		optimistic_position();
		view.paused = true;
	}
}

static void take_cluster(void)
{
	dealer_cluster c;
	if (!dealer_take_cluster(&c))
		return;
	if (remote_parse_cluster(c.json, c.len, (int64_t)c.received_ms,
	                         &parsed)) {
		truth = view = parsed;
		have = true;
		stale = true;
		busy_until = 0;
		if (active && !returning_until) {
			follow_active();
			finish_start();
		}
	}
	free(c.json);
}

static void take_results(void)
{
	dealer_result r;
	while (dealer_take_result(&r)) {
		if (leaving_until && r.id == leaving_id)
			leaving_until = 0;
		if (r.status >= 200 && r.status < 300)
			continue;
		/* Back to what the device last said. */
		view = truth;
		stale = true;
		busy_until = 0;
		start.on = false;
		tabs_notice(r.status ? STR_REMOTE_FAILED : STR_REMOTE_LOST,
		            false);
	}
}

/* --- Coming back here -------------------------------------------------- */

static void leave(void)
{
	active = false;
	returning_until = 0;
	start.on = false;
	busy_until = 0;
	target[0] = target_name[0] = '\0';
	list_count = 0;
	/* The queue's page showed the device's: not left open over this
	 * console's, which may be empty. */
	queue_open = false;
	serial++;
}

/* The device's track and what follows it, here, from where it is. */
static void finish_return(spotify_session *session)
{
	if (!named[0] && osGetTime() < returning_until)
		return;
	static sp_track out[LIST_MAX];
	int n = 0;
	for (int i = 0; i < list_count; i++)
		if (named[i])
			out[n++] = list[i];
	if (!named[0] || !n) {
		leave();
		queue_restore(session);
		return;
	}
	bool playing = remote_is_playing(&view);
	uint32_t at = remote_position();
	static char context[REMOTE_CONTEXT_MAX];
	snprintf(context, sizeof(context), "%s", view.context_uri);
	if (playing &&
	    remote_cmd_pause(&request, FROM, target)) {
		leaving_id = send(&request, DEALER_PATH_PLAYER);
		if (leaving_id)
			leaving_until = osGetTime() + LEAVE_MS;
	}
	leave();
	queue_play_handoff(session, out, n, at, !playing, context);
}

void remote_end(spotify_session *session)
{
	browsing = false;
	leaving_until = 0;
	dealer_stop();
	if (!active)
		return;
	leave();
	queue_restore(session);
}

/* --- Choosing ----------------------------------------------------------- */

void remote_browse(const spotify_session *session, bool open)
{
	session_now = session;
	browsing = open;
}

bool remote_active(void)
{
	return active;
}

int remote_device_count(void)
{
	return have ? view.device_count : 0;
}

const remote_device *remote_device_at(int i)
{
	return &view.devices[i];
}

int remote_chosen_index(void)
{
	if (!active)
		return -1;
	remote_device *d = target_device(&view);
	return d ? (int)(d - view.devices) : -2;
}

str_id remote_browse_state(void)
{
	if (dealer_get_state() == DEALER_RETRYING)
		return STR_DEVICES_RETRYING;
	if (!have)
		return STR_DEVICES_SEARCHING;
	return view.device_count ? STR_COUNT : STR_DEVICES_NONE;
}

/* What this console plays goes on there. */
static void start_there(const sp_track *track, uint32_t position_ms,
                        bool paused)
{
	char context[REMOTE_CONTEXT_MAX];
	remote_play_context(queue_context(), session_now->username,
	                    track->album_uri, track->uri, context,
	                    sizeof(context));
	if (!command(remote_cmd_play(&request, FROM, target, context, track->uri),
	             DEALER_PATH_PLAYER))
		return;
	busy(STR_REMOTE_SENDING);
	start.on = true;
	start.paused = paused;
	snprintf(start.uri, sizeof(start.uri), "%s", track->uri);
	start.position_ms = position_ms;
	start.shuffle = queue_source != QUEUE_RADIO ? shuffle_on : -1;
	start.repeat = (int)repeat_mode;
	start.until = osGetTime() + START_MS;
}

void remote_choose(spotify_session *session, int i)
{
	session_now = session;
	if (i < 0) {
		if (!active || returning_until)
			return;
		if (have && view.track.uri[0] && view.active_id[0]) {
			returning_until = osGetTime() + RETURN_MS;
		} else {
			/* Nothing to bring: what was left here is shown. */
			leave();
			queue_restore(session);
		}
		return;
	}
	if (!have || i >= view.device_count)
		return;
	/* The music is not stopped here for a command that cannot go. */
	if (dealer_get_state() != DEALER_READY) {
		tabs_notice(STR_REMOTE_NOT_CONNECTED, false);
		return;
	}
	remote_device d = view.devices[i];
	bool other = view.active_id[0] && strcmp(view.active_id, d.id) != 0;
	if (active) {
		if (strcmp(target, d.id) == 0)
			return;
		returning_until = 0;
		start.on = false;
		bool move = view.track.uri[0] != '\0';
		set_target(&d);
		target_seen = false;
		if (move && command(remote_cmd_transfer(&request, FROM, target),
		                    DEALER_PATH_TRANSFER))
			busy(STR_REMOTE_SENDING);
		return;
	}

	player_phase phase = player_phase_now();
	bool playing = phase == PLAYER_PHASE_LOADING ||
	               (phase == PLAYER_PHASE_PLAYING && !player_paused_or_held());
	static sp_track track;
	uint32_t at = 0;
	if (playing) {
		track = *player_track();
		at = player_resume_point();
	}
	/* What plays here is kept for coming back, then stops. */
	queue_save();
	player_halt();
	queue_open = false;
	if (player_sleep_option() != SETTINGS_SLEEP_OFF) {
		sleep_timer_set(SETTINGS_SLEEP_OFF);
		tabs_notice(STR_REMOTE_NO_SLEEP, false);
	}
	active = true;
	leaving_until = 0;
	target_seen = false;
	set_target(&d);
	stale = true;
	list_count = 0;
	if (playing)
		start_there(&track, at, false);
	else if (other && command(remote_cmd_transfer(&request, FROM, target),
	                          DEALER_PATH_TRANSFER))
		busy(STR_REMOTE_SENDING);
}

void remote_poll(spotify_session *session)
{
	session_now = session;
	if (leaving_until && osGetTime() > leaving_until)
		leaving_until = 0;
	bool running = dealer_running();
	if (wanted() && !running) {
		forget_cluster();
		dealer_start(session);
	} else if (!wanted() && running) {
		dealer_stop();
	}
	if (!wanted())
		return;
	dealer_state state = dealer_get_state();
	if (active && state == DEALER_RETRYING && state_seen == DEALER_READY)
		tabs_notice(STR_REMOTE_LOST, false);
	state_seen = state;
	take_cluster();
	take_results();
	names_poll();
	if (stale && active)
		build_list();
	if (returning_until)
		finish_return(session);
}

void remote_stop_dealer(void)
{
	browsing = false;
	leaving_until = 0;
	if (active)
		leave();
	/* Only a registered one has a goodbye to send. One still connecting
	 * would hold the exit until its requests time out. */
	if (dealer_get_state() != DEALER_READY)
		tls_set_abort(true);
	dealer_join();
	forget_cluster();
}

void remote_stop_workers(void)
{
	worker_join(&task);
	secure_clear(&job, sizeof(job));
	session_now = NULL;
}

/* --- What the screens take ---------------------------------------------- */

const sp_track *remote_now(void)
{
	return active && list_count ? &list[0] : NULL;
}

const sp_track *remote_now_named(void)
{
	return active && list_count && named[0] ? &list[0] : NULL;
}

uint32_t remote_position(void)
{
	return have ? (uint32_t)remote_position_ms(&view, (int64_t)osGetTime())
	            : 0;
}

bool remote_is_shuffled(void)
{
	return have && view.shuffle;
}

const sp_track *remote_tracks(int *count)
{
	*count = list_count;
	return list;
}

player_info remote_snapshot(void)
{
	static char idle[192];
	const sp_track *track = remote_now();
	player_info info = {
		.phase = PLAYER_PHASE_IDLE,
		.serial = serial,
		.remote = true,
		.device = target_name,
		.stage = STR_REMOTE_SENDING,
		.error = "",
	};
	remote_device *d = have ? target_device(&view) : NULL;
	if (d && !d->volume_disabled) {
		info.volume_usable = true;
		info.volume = remote_volume_percent(d->volume);
	}
	if (!track) {
		if (have)
			snprintf(idle, sizeof(idle), tr(STR_REMOTE_IDLE_FMT),
			         target_name);
		else
			snprintf(idle, sizeof(idle), "%s",
			         tr(dealer_get_state() == DEALER_RETRYING
			            ? STR_DEVICES_RETRYING : STR_REMOTE_CONNECTING));
		info.idle_note = idle;
		return info;
	}
	info.phase = PLAYER_PHASE_PLAYING;
	if (returning_until) {
		info.phase = PLAYER_PHASE_LOADING;
		info.stage = STR_REMOTE_RETURNING;
	} else if (busy_until && osGetTime() < busy_until) {
		info.phase = PLAYER_PHASE_LOADING;
		info.stage = busy_stage;
	}
	info.track = track;
	info.count = list_count;
	info.has_prev = info.has_next = true;
	info.shuffle = view.shuffle;
	info.shuffle_usable = true;
	info.repeat = (queue_repeat)view.repeat;
	info.paused = !remote_is_playing(&view);
	info.elapsed_s = remote_position() / 1000;
	info.duration_s = (unsigned)(view.duration_ms / 1000);
	info.seekable = view.duration_ms > 0;
	dl_state dl_now = DL_QUEUED;
	bool alone = false;
	int pct = 0;
	bool known = downloads_track_state(track->uri, &dl_now, &pct, &alone);
	info.saved = dl_track_button(known, dl_now, alone, false);
	info.saved_pct = pct;
	for (int i = 1; i < list_count && i <= UPNEXT_ROWS; i++) {
		info.next[info.next_count] = &list[i];
		info.next_track[info.next_count++] = i;
	}
	return info;
}

void remote_queue_info(queue_info *out)
{
	snprintf(origin.name, sizeof(origin.name), "%s", target_name);
	*out = (queue_info){
		.tracks = list,
		.order = list_order,
		.count = list_count,
		.current = 0,
		.origin = &origin,
		.shuffled = view.shuffle,
		.repeat = (queue_repeat)view.repeat,
		.revision = revision,
		.read_only = true,
	};
}
