/* Remote control of another Spotify Connect device: reading the cluster the
 * connect-state service sends (the answer to registering, and the updates
 * the dealer pushes) and building the commands sent back. The protocol is
 * the one tools/connect_spike.py proves. Pure C with no console headers,
 * tested in tests/native_logic_test.c.
 *
 * A cluster runs past 100 KB and is read in place, one level at a time; the
 * struct it fills is about 12 KB, best not put on a small thread's stack.
 *
 * Whether a music track comes with its title and artist depends on the
 * device playing: often the cluster has only the URI. The names, cover,
 * album and artist are then asked for with sp_track_metadata
 * (sp_track_metadata_batch for the ones coming next, which carry none). */
#ifndef REMOTE_LOGIC_H
#define REMOTE_LOGIC_H

#include "json.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REMOTE_DEVICES_MAX 16
#define REMOTE_NEXT_MAX    50
#define REMOTE_ID_MAX      65
#define REMOTE_URI_MAX     128
#define REMOTE_CONTEXT_MAX 192
#define REMOTE_TEXT_MAX    128
#define REMOTE_VOLUME_MAX  65535

typedef struct {
	char id[REMOTE_ID_MAX];
	char name[REMOTE_TEXT_MAX];
	char type[24];          /* "COMPUTER", "SMARTPHONE", "SPEAKER"... */
	int  volume;            /* 0..REMOTE_VOLUME_MAX */
	bool volume_disabled;
	bool can_play;
	bool controllable;
	bool active;
} remote_device;

/* What the cluster says of the track playing. Everything but `uri` may be
 * empty (title, artist...): see the note above. */
typedef struct {
	char uri[REMOTE_URI_MAX];
	char title[REMOTE_TEXT_MAX];
	char artist[REMOTE_TEXT_MAX];
	char album[REMOTE_TEXT_MAX];
	char album_uri[REMOTE_URI_MAX];
	char artist_uri[REMOTE_URI_MAX];
	char image[REMOTE_URI_MAX];     /* "spotify:image:..." or a URL */
} remote_track;

typedef struct {
	char uri[REMOTE_URI_MAX];
	char uid[48];           /* the entry's own id, when sent */
	bool queued;            /* added by hand, not from the context */
} remote_next;

typedef enum {
	REMOTE_REPEAT_OFF,
	REMOTE_REPEAT_CONTEXT,
	REMOTE_REPEAT_TRACK,
} remote_repeat;

typedef struct {
	remote_device devices[REMOTE_DEVICES_MAX];
	int           device_count;
	int           active;           /* index into devices, -1 when none */
	char          active_id[REMOTE_ID_MAX];

	bool          has_player;
	remote_track  track;
	char          context_uri[REMOTE_CONTEXT_MAX];
	bool          playing;          /* a track is loaded, maybe paused */
	bool          paused;
	int64_t       position_ms;      /* as of `position_at_ms` */
	int64_t       duration_ms;
	double        speed;
	bool          shuffle;
	remote_repeat repeat;
	remote_next   next[REMOTE_NEXT_MAX];
	int           next_count;

	/* Server clock, ms since the epoch; 0 when not sent. */
	int64_t       server_ms;        /* when the cluster was sent */
	int64_t       changed_ms;       /* the cluster's own timestamp */
	int64_t       position_at_ms;   /* player_state.timestamp */
	/* The caller's monotonic clock when it arrived. */
	int64_t       received_ms;
} remote_cluster;

/* ------------------------------------------------------------- reading */

static inline bool remote_key_is(const char *key, size_t len,
                                 const char *name)
{
	size_t n = strlen(name);
	return len == n + 2 && memcmp(key + 1, name, n) == 0;
}

/* A string for showing: one too long for `out` is cut between characters. */
static inline void remote_text(const char *v, size_t len, char *out,
                               size_t cap)
{
	char full[512];
	if (!json_slice_str(v, len, full, sizeof(full))) {
		out[0] = '\0';
		return;
	}
	size_t n = strlen(full);
	if (n >= cap) {
		n = cap - 1;
		while (n > 0 && ((unsigned char)full[n] & 0xC0) == 0x80)
			n--;
	}
	memcpy(out, full, n);
	out[n] = '\0';
}

/* A URI or an id: whole or empty, since a cut one names something else. */
static inline void remote_exact(const char *v, size_t len, char *out,
                                size_t cap)
{
	json_slice_str(v, len, out, cap);
}

/* A number, which the service writes as a string when it is 64-bit. */
static inline int64_t remote_number(const char *v, size_t len)
{
	char num[32];
	if (len >= 2 && v[0] == '"') {
		v++;
		len -= 2;
	}
	if (len == 0 || len >= sizeof(num))
		return 0;
	memcpy(num, v, len);
	num[len] = '\0';
	return (int64_t)strtoll(num, NULL, 10);
}

static inline bool remote_true(const char *v, size_t len)
{
	return (len == 4 && memcmp(v, "true", 4) == 0) ||
	       (len == 6 && memcmp(v, "\"true\"", 6) == 0);
}

/* False for a device not to be listed: a hidden one, as this remote is. */
static inline bool remote_read_device(const char *obj, size_t len,
                                      remote_device *d)
{
	const char *key, *v;
	size_t cur = 0, klen, vlen;
	bool hidden = false;

	while (json_pair_next(obj, len, &cur, &key, &klen, &v, &vlen)) {
		if (remote_key_is(key, klen, "name")) {
			remote_text(v, vlen, d->name, sizeof(d->name));
		} else if (remote_key_is(key, klen, "device_type")) {
			remote_text(v, vlen, d->type, sizeof(d->type));
		} else if (remote_key_is(key, klen, "volume")) {
			int64_t n = remote_number(v, vlen);
			d->volume = n < 0 ? 0 :
			            n > REMOTE_VOLUME_MAX ? REMOTE_VOLUME_MAX : (int)n;
		} else if (remote_key_is(key, klen, "can_play")) {
			d->can_play = remote_true(v, vlen);
		} else if (remote_key_is(key, klen, "capabilities")) {
			const char *c;
			size_t cl;
			if (json_member(v, vlen, "disable_volume", &c, &cl))
				d->volume_disabled = remote_true(c, cl);
			if (json_member(v, vlen, "is_controllable", &c, &cl))
				d->controllable = remote_true(c, cl);
			if (json_member(v, vlen, "hidden", &c, &cl))
				hidden = remote_true(c, cl);
		}
	}
	return !hidden;
}

/* The map of devices, keyed by their ids. Past REMOTE_DEVICES_MAX they are
 * dropped, except the active one, which takes the last place. */
static inline void remote_read_devices(const char *obj, size_t len,
                                       remote_cluster *c)
{
	const char *key, *v;
	size_t cur = 0, klen, vlen;

	while (json_pair_next(obj, len, &cur, &key, &klen, &v, &vlen)) {
		remote_device d;
		memset(&d, 0, sizeof(d));
		remote_exact(key, klen, d.id, sizeof(d.id));
		if (!d.id[0] || !remote_read_device(v, vlen, &d))
			continue;
		d.active = strcmp(d.id, c->active_id) == 0;
		int at = c->device_count;
		if (at >= REMOTE_DEVICES_MAX) {
			if (!d.active)
				continue;
			at = REMOTE_DEVICES_MAX - 1;
		} else {
			c->device_count++;
		}
		c->devices[at] = d;
		if (d.active)
			c->active = at;
	}
}

static inline void remote_read_track(const char *obj, size_t len,
                                     remote_track *t, int64_t *duration)
{
	const char *key, *v;
	size_t cur = 0, klen, vlen;

	while (json_pair_next(obj, len, &cur, &key, &klen, &v, &vlen)) {
		if (remote_key_is(key, klen, "uri")) {
			remote_exact(v, vlen, t->uri, sizeof(t->uri));
		} else if (remote_key_is(key, klen, "album_uri")) {
			if (!t->album_uri[0])
				remote_exact(v, vlen, t->album_uri, sizeof(t->album_uri));
		} else if (remote_key_is(key, klen, "artist_uri")) {
			if (!t->artist_uri[0])
				remote_exact(v, vlen, t->artist_uri, sizeof(t->artist_uri));
		} else if (remote_key_is(key, klen, "metadata")) {
			const char *mk, *mv;
			size_t mc = 0, mkl, mvl;
			while (json_pair_next(v, vlen, &mc, &mk, &mkl, &mv, &mvl)) {
				if (remote_key_is(mk, mkl, "title"))
					remote_text(mv, mvl, t->title, sizeof(t->title));
				else if (remote_key_is(mk, mkl, "artist_name"))
					remote_text(mv, mvl, t->artist, sizeof(t->artist));
				else if (remote_key_is(mk, mkl, "album_title"))
					remote_text(mv, mvl, t->album, sizeof(t->album));
				else if (remote_key_is(mk, mkl, "album_uri"))
					remote_exact(mv, mvl, t->album_uri, sizeof(t->album_uri));
				else if (remote_key_is(mk, mkl, "artist_uri"))
					remote_exact(mv, mvl, t->artist_uri,
					             sizeof(t->artist_uri));
				else if (remote_key_is(mk, mkl, "image_url"))
					remote_exact(mv, mvl, t->image, sizeof(t->image));
				else if (remote_key_is(mk, mkl, "duration") && !*duration)
					*duration = remote_number(mv, mvl);
			}
		}
	}
}

/* The tracks coming next. The service's own markers among them (the end of
 * the context, the next page) are not tracks and are left out. */
static inline void remote_read_next(const char *arr, size_t len,
                                    remote_cluster *c)
{
	const char *item, *v;
	size_t cur = 0, ilen, vlen;

	while (c->next_count < REMOTE_NEXT_MAX &&
	       json_item_next(arr, len, &cur, &item, &ilen)) {
		remote_next *n = &c->next[c->next_count];
		if (!json_member(item, ilen, "uri", &v, &vlen))
			continue;
		remote_exact(v, vlen, n->uri, sizeof(n->uri));
		if (!n->uri[0] || strcmp(n->uri, "spotify:delimiter") == 0 ||
		    strncmp(n->uri, "spotify:meta:", 13) == 0) {
			n->uri[0] = '\0';
			continue;
		}
		if (!json_member_str(item, ilen, "uid", n->uid, sizeof(n->uid)))
			n->uid[0] = '\0';
		char provider[16];
		n->queued = (json_member_str(item, ilen, "provider", provider,
		                             sizeof(provider)) &&
		             strcmp(provider, "queue") == 0) ||
		            (json_path(item, ilen, "metadata.is_queued", &v, &vlen) &&
		             remote_true(v, vlen));
		c->next_count++;
	}
}

static inline void remote_read_player(const char *obj, size_t len,
                                      remote_cluster *c)
{
	const char *key, *v;
	size_t cur = 0, klen, vlen;
	bool repeat_context = false, repeat_track = false;
	int64_t track_duration = 0;

	c->has_player = true;
	while (json_pair_next(obj, len, &cur, &key, &klen, &v, &vlen)) {
		if (remote_key_is(key, klen, "track")) {
			remote_read_track(v, vlen, &c->track, &track_duration);
		} else if (remote_key_is(key, klen, "context_uri")) {
			remote_exact(v, vlen, c->context_uri, sizeof(c->context_uri));
		} else if (remote_key_is(key, klen, "is_playing")) {
			c->playing = remote_true(v, vlen);
		} else if (remote_key_is(key, klen, "is_paused")) {
			c->paused = remote_true(v, vlen);
		} else if (remote_key_is(key, klen, "timestamp")) {
			c->position_at_ms = remote_number(v, vlen);
		} else if (remote_key_is(key, klen, "position_as_of_timestamp")) {
			c->position_ms = remote_number(v, vlen);
		} else if (remote_key_is(key, klen, "duration")) {
			c->duration_ms = remote_number(v, vlen);
		} else if (remote_key_is(key, klen, "playback_speed")) {
			char num[24];
			if (vlen < sizeof(num)) {
				memcpy(num, v, vlen);
				num[vlen] = '\0';
				c->speed = strtod(num, NULL);
			}
		} else if (remote_key_is(key, klen, "options")) {
			const char *o;
			size_t ol;
			if (json_member(v, vlen, "shuffling_context", &o, &ol))
				c->shuffle = remote_true(o, ol);
			if (json_member(v, vlen, "repeating_context", &o, &ol))
				repeat_context = remote_true(o, ol);
			if (json_member(v, vlen, "repeating_track", &o, &ol))
				repeat_track = remote_true(o, ol);
		} else if (remote_key_is(key, klen, "next_tracks")) {
			remote_read_next(v, vlen, c);
		}
	}
	c->repeat = repeat_track ? REMOTE_REPEAT_TRACK :
	            repeat_context ? REMOTE_REPEAT_CONTEXT : REMOTE_REPEAT_OFF;
	if (!c->duration_ms)
		c->duration_ms = track_duration;
}

/* Reads a cluster, bare (the answer to registering) or inside the "cluster"
 * member of a pushed update; `len` bytes, already decompressed. `now_ms` is
 * a monotonic clock, the same remote_position_ms is given. `out` is cleared
 * first. False, leaving it empty, when the text is cut short or is not a
 * cluster: keep the last good one then. */
static inline bool remote_parse_cluster(const char *json, size_t len,
                                        int64_t now_ms, remote_cluster *out)
{
	memset(out, 0, sizeof(*out));
	out->active = -1;
	out->speed = 1.0;       /* not sent: the normal one; 0 is stalled */
	if (!json_complete(json, len))
		return false;

	const char *v;
	size_t vlen;
	if (json_member(json, len, "cluster", &v, &vlen)) {
		json = v;
		len = vlen;
	}
	/* Looked up first: the devices are marked against it as they are read,
	 * and it may come after them. */
	if (json_member(json, len, "active_device_id", &v, &vlen))
		remote_exact(v, vlen, out->active_id, sizeof(out->active_id));

	const char *key;
	size_t cur = 0, klen;
	bool known = out->active_id[0] != '\0';
	while (json_pair_next(json, len, &cur, &key, &klen, &v, &vlen)) {
		if (remote_key_is(key, klen, "devices")) {
			remote_read_devices(v, vlen, out);
		} else if (remote_key_is(key, klen, "player_state")) {
			remote_read_player(v, vlen, out);
		} else if (remote_key_is(key, klen, "server_timestamp_ms")) {
			out->server_ms = remote_number(v, vlen);
		} else if (remote_key_is(key, klen, "timestamp")) {
			out->changed_ms = remote_number(v, vlen);
		} else {
			continue;
		}
		known = true;
	}
	if (!known)
		return false;
	out->received_ms = now_ms;
	return true;
}

static inline bool remote_is_playing(const remote_cluster *c)
{
	return c->playing && !c->paused;
}

/* Where the track is at `now_ms`. The position was true at position_at_ms
 * and the cluster left the server at server_ms, both on the server's clock;
 * the time since then is measured on ours. The two clocks are never
 * subtracted from each other, so the console's may be wrong. */
static inline int64_t remote_position_ms(const remote_cluster *c,
                                         int64_t now_ms)
{
	int64_t pos = c->position_ms;
	if (remote_is_playing(c)) {
		int64_t elapsed = now_ms - c->received_ms;
		if (c->server_ms && c->position_at_ms)
			elapsed += c->server_ms - c->position_at_ms;
		if (elapsed > 0 && c->speed > 0)
			pos += (int64_t)((double)elapsed * c->speed);
	}
	if (c->duration_ms > 0 && pos > c->duration_ms)
		pos = c->duration_ms;
	return pos < 0 ? 0 : pos;
}

static inline int remote_volume_percent(int volume)
{
	return (volume * 100 + REMOTE_VOLUME_MAX / 2) / REMOTE_VOLUME_MAX;
}

static inline int remote_volume_value(int percent)
{
	if (percent < 0)
		percent = 0;
	if (percent > 100)
		percent = 100;
	return (percent * REMOTE_VOLUME_MAX + 50) / 100;
}

/* ------------------------------------------------------------ commands
 *
 * `from` is this remote's device id, `to` the device to control. Each
 * builder returns false, and the request must not be sent, when an argument
 * is missing or does not fit. */

typedef struct {
	const char *method;     /* "POST" or "PUT" */
	char        path[256];  /* on the spclient host */
	char        body[1024]; /* Content-Type: application/json */
} remote_request;

typedef struct {
	char  *out;
	size_t cap, len;
	bool   ok;
} remote_writer;

static inline void remote_put(remote_writer *w, const char *fmt, ...)
{
	if (!w->ok)
		return;
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(w->out + w->len, w->cap - w->len, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= w->cap - w->len)
		w->ok = false;
	else
		w->len += (size_t)n;
}

/* `s` as a quoted JSON string; UTF-8 goes through as it is. */
static inline void remote_put_string(remote_writer *w, const char *s)
{
	remote_put(w, "\"");
	for (; *s; s++) {
		unsigned char ch = (unsigned char)*s;
		if (ch == '"' || ch == '\\')
			remote_put(w, "\\%c", ch);
		else if (ch < 0x20)
			remote_put(w, "\\u%04x", ch);
		else
			remote_put(w, "%c", ch);
	}
	remote_put(w, "\"");
}

/* `s` percent-encoded as one path segment. */
static inline void remote_put_segment(remote_writer *w, const char *s)
{
	for (; *s; s++) {
		unsigned char ch = (unsigned char)*s;
		if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
		    (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
		    ch == '.' || ch == '~')
			remote_put(w, "%c", ch);
		else
			remote_put(w, "%%%02X", ch);
	}
}

/* The method and path; the writer returned is for the body. */
static inline remote_writer remote_begin(remote_request *r,
                                         const char *method,
                                         const char *kind, const char *from,
                                         const char *to)
{
	r->method = method;
	r->body[0] = '\0';
	r->path[0] = '\0';
	remote_writer p = { r->path, sizeof(r->path), 0,
	                    from && from[0] && to && to[0] };
	remote_put(&p, "/connect-state/v1/%s/from/", kind);
	if (p.ok)
		remote_put_segment(&p, from);
	remote_put(&p, "/to/");
	if (p.ok)
		remote_put_segment(&p, to);
	remote_writer b = { r->body, sizeof(r->body), 0, p.ok };
	return b;
}

static inline remote_writer remote_begin_command(remote_request *r,
                                                 const char *from,
                                                 const char *to,
                                                 const char *endpoint)
{
	remote_writer w = remote_begin(r, "POST", "player/command", from, to);
	remote_put(&w, "{\"command\":{\"endpoint\":\"%s\"", endpoint);
	return w;
}

static inline bool remote_end_command(remote_writer *w)
{
	remote_put(w, "}}");
	return w->ok;
}

static inline bool remote_bare_command(remote_request *r, const char *from,
                                       const char *to, const char *endpoint)
{
	remote_writer w = remote_begin_command(r, from, to, endpoint);
	return remote_end_command(&w);
}

static inline bool remote_cmd_pause(remote_request *r, const char *from,
                                    const char *to)
{
	return remote_bare_command(r, from, to, "pause");
}

static inline bool remote_cmd_resume(remote_request *r, const char *from,
                                     const char *to)
{
	return remote_bare_command(r, from, to, "resume");
}

static inline bool remote_cmd_next(remote_request *r, const char *from,
                                   const char *to)
{
	return remote_bare_command(r, from, to, "skip_next");
}

static inline bool remote_cmd_prev(remote_request *r, const char *from,
                                   const char *to)
{
	return remote_bare_command(r, from, to, "skip_prev");
}

static inline bool remote_cmd_seek(remote_request *r, const char *from,
                                   const char *to, int64_t position_ms)
{
	remote_writer w = remote_begin_command(r, from, to, "seek_to");
	remote_put(&w, ",\"value\":%lld",
	           (long long)(position_ms < 0 ? 0 : position_ms));
	return remote_end_command(&w);
}

static inline bool remote_cmd_shuffle(remote_request *r, const char *from,
                                      const char *to, bool on)
{
	remote_writer w = remote_begin_command(r, from, to,
	                                       "set_shuffling_context");
	remote_put(&w, ",\"value\":%s", on ? "true" : "false");
	return remote_end_command(&w);
}

static inline bool remote_cmd_repeat(remote_request *r, const char *from,
                                     const char *to, remote_repeat mode)
{
	remote_writer w = remote_begin_command(r, from, to, "set_options");
	remote_put(&w, ",\"repeating_context\":%s,\"repeating_track\":%s",
	           mode == REMOTE_REPEAT_CONTEXT ? "true" : "false",
	           mode == REMOTE_REPEAT_TRACK ? "true" : "false");
	return remote_end_command(&w);
}

static inline bool remote_cmd_add_to_queue(remote_request *r,
                                           const char *from, const char *to,
                                           const char *track_uri)
{
	remote_writer w = remote_begin_command(r, from, to, "add_to_queue");
	if (!track_uri || !track_uri[0])
		return false;
	remote_put(&w, ",\"track\":{\"uri\":");
	remote_put_string(&w, track_uri);
	remote_put(&w, ",\"provider\":\"queue\","
	               "\"metadata\":{\"is_queued\":\"true\"}}");
	return remote_end_command(&w);
}

/* Plays a context (album, playlist, artist, collection), from `track_uri`
 * when given (NULL or empty starts it from the top). */
static inline bool remote_cmd_play(remote_request *r, const char *from,
                                   const char *to, const char *context_uri,
                                   const char *track_uri)
{
	remote_writer w = remote_begin_command(r, from, to, "play");
	if (!context_uri || !context_uri[0])
		return false;
	char url[REMOTE_CONTEXT_MAX + 16];
	int n = snprintf(url, sizeof(url), "context://%s", context_uri);
	if (n < 0 || (size_t)n >= sizeof(url))
		return false;
	remote_put(&w, ",\"context\":{\"uri\":");
	remote_put_string(&w, context_uri);
	remote_put(&w, ",\"url\":");
	remote_put_string(&w, url);
	remote_put(&w, ",\"metadata\":{}},"
	               "\"play_origin\":{\"feature_identifier\":\"harmony\"},"
	               "\"options\":{\"license\":\"tft\",\"skip_to\":{");
	if (track_uri && track_uri[0]) {
		remote_put(&w, "\"track_uri\":");
		remote_put_string(&w, track_uri);
	}
	remote_put(&w, "},\"player_options_override\":{}}");
	return remote_end_command(&w);
}

/* Skips ahead to `entry`, one of the tracks coming next. */
static inline bool remote_cmd_skip_to(remote_request *r, const char *from,
                                      const char *to, const remote_next *entry)
{
	remote_writer w = remote_begin_command(r, from, to, "skip_next");
	if (!entry || !entry->uri[0])
		return false;
	remote_put(&w, ",\"track\":{\"uri\":");
	remote_put_string(&w, entry->uri);
	if (entry->uid[0]) {
		remote_put(&w, ",\"uid\":");
		remote_put_string(&w, entry->uid);
	}
	remote_put(&w, ",\"provider\":\"%s\"}",
	           entry->queued ? "queue" : "context");
	return remote_end_command(&w);
}

/* Moves playback to `to`, keeping it paused if it was. */
static inline bool remote_cmd_transfer(remote_request *r, const char *from,
                                       const char *to)
{
	remote_writer w = remote_begin(r, "POST", "connect/transfer", from, to);
	remote_put(&w, "{\"transfer_options\":{\"restore_paused\":\"restore\"}}");
	return w.ok;
}

/* `volume` is 0..REMOTE_VOLUME_MAX (remote_volume_value). */
static inline bool remote_cmd_volume(remote_request *r, const char *from,
                                     const char *to, int volume)
{
	remote_writer w = remote_begin(r, "PUT", "connect/volume", from, to);
	if (volume < 0)
		volume = 0;
	if (volume > REMOTE_VOLUME_MAX)
		volume = REMOTE_VOLUME_MAX;
	remote_put(&w, "{\"volume\":%d}", volume);
	return w.ok;
}

#endif
