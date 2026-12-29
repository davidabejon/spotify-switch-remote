#include "dealer.h"

#include "ap.h"
#include "http.h"
#include "json.h"
#include "worker.h"
#include "ws.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "mbedtls/base64.h"

#define DEALER_FALLBACK   "dealer.spotify.com"
#define DEALER_TIMEOUT_MS 20000
#define SLICE_MS          100       /* how soon a command or a stop is seen */
#define PING_MS           15000
#define PONG_MS           45000
#define CONNECTION_ID_MS  15000
#define BACKOFF_MAX_MS    30000
#define TOKEN_WAIT_MS     10000     /* after a 401, for the renewed one */
/* A cluster, on the wire or inflated. */
#define CLUSTER_MAX       (4 * 1024 * 1024)

#define COMMANDS 8
#define RESULTS  8
#define ID_MAX   80
#define TOKEN_SIZE sizeof(((spotify_session *)0)->library_token)

typedef struct {
	unsigned    id;
	char        method[8];
	dealer_path path;
	char        to[ID_MAX];
	char       *body;               /* owned */
} command;

/* Under `lock`: what the worker and the callers share. */
static struct {
	dealer_state   state;
	command        commands[COMMANDS];
	int            command_head, command_count;
	dealer_result  results[RESULTS];
	int            result_head, result_count;
	dealer_cluster cluster;         /* json NULL: none */
	unsigned       next_id;
	char           error[160];      /* why the last connection ended */
} shared;
static LightLock lock; /* zero: unlocked */

/* The worker's own. */
static struct {
	const spotify_session *session;
	char     host[128];             /* spclient */
	char     device_id[64];
	char     from[96];              /* the `from` id that commands work with */
	char     device_path[128];      /* the registration that was accepted */
	char     connection_id[1024];
	ws_conn *ws;
	bool     registered;
	uint64_t next_ping, last_pong;
} conn;

static worker task;

/* --- Handing over -------------------------------------------------------- */

static void set_state(dealer_state state)
{
	LightLock_Lock(&lock);
	/* Once a stop is asked for, the worker no longer reads as ready. */
	shared.state = task.stop ? DEALER_OFF : state;
	LightLock_Unlock(&lock);
}

dealer_state dealer_get_state(void)
{
	LightLock_Lock(&lock);
	dealer_state state = shared.state;
	LightLock_Unlock(&lock);
	return state;
}

void dealer_last_error(char *out, size_t size)
{
	LightLock_Lock(&lock);
	snprintf(out, size, "%s", shared.error);
	LightLock_Unlock(&lock);
}

/* Takes ownership of `json`. */
static void publish(char *json, size_t len, bool pushed)
{
	LightLock_Lock(&lock);
	free(shared.cluster.json);
	shared.cluster.json = json;
	shared.cluster.len = len;
	shared.cluster.pushed = pushed;
	shared.cluster.received_ms = osGetTime();
	LightLock_Unlock(&lock);
}

bool dealer_take_cluster(dealer_cluster *out)
{
	LightLock_Lock(&lock);
	bool have = shared.cluster.json != NULL;
	if (have) {
		*out = shared.cluster;
		shared.cluster.json = NULL;
	}
	LightLock_Unlock(&lock);
	return have;
}

/* With `lock` held. */
static void push_result(unsigned id, int status)
{
	if (shared.result_count == RESULTS) {
		shared.result_head = (shared.result_head + 1) % RESULTS;
		shared.result_count--;
	}
	dealer_result *r =
		&shared.results[(shared.result_head + shared.result_count++) % RESULTS];
	r->id = id;
	r->status = status;
}

bool dealer_take_result(dealer_result *out)
{
	LightLock_Lock(&lock);
	bool have = shared.result_count > 0;
	if (have) {
		*out = shared.results[shared.result_head];
		shared.result_head = (shared.result_head + 1) % RESULTS;
		shared.result_count--;
	}
	LightLock_Unlock(&lock);
	return have;
}

unsigned dealer_send(const char *method, dealer_path path, const char *to,
                     const char *body)
{
	if (!method || !to || !body || strlen(method) >= 8 || !to[0] ||
	    strlen(to) >= ID_MAX)
		return 0;
	char *copy = strdup(body);
	if (!copy)
		return 0;
	unsigned id = 0;
	LightLock_Lock(&lock);
	if (shared.state == DEALER_READY) {
		command *c = NULL;
		for (int i = 0; path == DEALER_PATH_VOLUME && i < shared.command_count;
		     i++) {
			command *q = &shared.commands[(shared.command_head + i) % COMMANDS];
			if (q->path == path && strcmp(q->to, to) == 0)
				c = q;
		}
		if (c)
			free(c->body);
		else if (shared.command_count < COMMANDS)
			c = &shared.commands[(shared.command_head +
			                      shared.command_count++) % COMMANDS];
		if (c) {
			if (!++shared.next_id)
				shared.next_id = 1;
			c->id = id = shared.next_id;
			snprintf(c->method, sizeof(c->method), "%s", method);
			c->path = path;
			snprintf(c->to, sizeof(c->to), "%s", to);
			c->body = copy;
		}
	}
	LightLock_Unlock(&lock);
	if (!id)
		free(copy);
	return id;
}

/* The oldest queued command; its body is then the caller's. */
static bool next_command(command *out)
{
	LightLock_Lock(&lock);
	bool have = shared.command_count > 0;
	if (have) {
		*out = shared.commands[shared.command_head];
		shared.command_head = (shared.command_head + 1) % COMMANDS;
		shared.command_count--;
	}
	LightLock_Unlock(&lock);
	return have;
}

static void drop_commands(void)
{
	command c;
	while (next_command(&c)) {
		free(c.body);
		LightLock_Lock(&lock);
		push_result(c.id, 0);
		LightLock_Unlock(&lock);
	}
}

/* --- spclient ------------------------------------------------------------ */

static void copy_token(char out[TOKEN_SIZE])
{
	session_copy_library_token(conn.session, out);
}

/* One connect-state request with our connection id. After a 401 the main
 * thread renews the token (library_token_poll): waits for that and asks once
 * more. Returns the HTTP status, 0 with no answer; `r` is the caller's to
 * free either way. */
static int state_request(const char *method, const char *path,
                         const char *body, size_t limit, http_reply *r)
{
	char extra[sizeof(conn.connection_id) + 64];
	snprintf(extra, sizeof(extra),
	         "X-Spotify-Connection-Id: %s\r\nAccept-Encoding: gzip\r\n",
	         conn.connection_id);
	char token[TOKEN_SIZE], fresh[TOKEN_SIZE];
	copy_token(token);
	for (int attempt = 0;; attempt++) {
		if (http_request_ex(conn.host, path, method, token,
		                    body ? "application/json" : NULL, NULL, extra,
		                    body, body ? strlen(body) : 0, limit, r) != 0)
			return 0;
		if (r->status != 401 || attempt)
			return r->status;
		u64 start = osGetTime();
		for (;;) {
			copy_token(fresh);
			if (strcmp(fresh, token) != 0)
				break;
			if (task.stop || osGetTime() - start > TOKEN_WAIT_MS)
				return r->status;
			svcSleepThread(SLICE_MS * 1000000LL);
		}
		memcpy(token, fresh, sizeof(token));
		http_reply_free(r);
	}
}

/* `data` (len bytes) gunzipped, NUL-terminated, or NULL. */
static char *gunzip(const uint8_t *data, size_t len, size_t *outlen)
{
	z_stream z = {0};
	if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK)
		return NULL;
	size_t cap = len < CLUSTER_MAX / 6 ? len * 6 + 1024 : CLUSTER_MAX;
	char *out = malloc(cap);
	z.next_in = (Bytef *)data;
	z.avail_in = (uInt)len;
	int rc = Z_OK;
	while (out && rc == Z_OK) {
		if (z.total_out + 1 >= cap) {
			cap *= 2;
			char *bigger = cap <= CLUSTER_MAX ? realloc(out, cap) : NULL;
			if (!bigger)
				free(out);
			out = bigger;
			continue;
		}
		z.next_out = (Bytef *)out + z.total_out;
		z.avail_out = (uInt)(cap - 1 - z.total_out);
		rc = inflate(&z, Z_NO_FLUSH);
	}
	inflateEnd(&z);
	if (!out || rc != Z_STREAM_END) {
		free(out);
		return NULL;
	}
	out[z.total_out] = '\0';
	*outlen = z.total_out;
	return out;
}

static bool is_gzip(const char *data, size_t len)
{
	return len > 2 && (uint8_t)data[0] == 0x1F && (uint8_t)data[1] == 0x8B;
}

/* Hands `data` over if it is a JSON object, inflating it first if needed.
 * Takes ownership. A protobuf one is not expected with a JSON registration
 * and is dropped. */
static void deliver(char *data, size_t len, bool pushed)
{
	if (data && is_gzip(data, len)) {
		char *plain = gunzip((const uint8_t *)data, len, &len);
		free(data);
		data = plain;
	}
	if (!data || !len || data[0] != '{') {
		free(data);
		return;
	}
	publish(data, len, pushed);
}

/* Announces this console as a hidden controller. The reply is the cluster. */
static bool register_device(char *err, size_t errlen)
{
	static const char BODY[] =
		"{\"member_type\":\"CONNECT_STATE\",\"device\":{\"device_info\":"
		"{\"capabilities\":{\"can_be_player\":false,\"hidden\":true,"
		"\"needs_full_player_state\":true}}}}";
	int status = 0;
	/* The whole id, and half of it should the service want the shorter. */
	static const int ID_LEN[] = { 40, 32 };
	for (int i = 0; i < 2 && !task.stop; i++) {
		snprintf(conn.device_path, sizeof(conn.device_path),
		         "/connect-state/v1/devices/hobs_%.*s", ID_LEN[i],
		         conn.device_id);
		http_reply r;
		status = state_request("PUT", conn.device_path, BODY, CLUSTER_MAX, &r);
		if (status == 200) {
			conn.registered = true;
			deliver(r.body, r.len, false);
			return true;
		}
		http_reply_free(&r);
		if (status != 400)
			break;
	}
	snprintf(err, errlen, "registration refused (HTTP %d)", status);
	return false;
}

static void unregister_device(void)
{
	if (!conn.registered)
		return;
	http_reply r;
	state_request("DELETE", conn.device_path, NULL, 0, &r);
	http_reply_free(&r);
	conn.registered = false;
}

static void encode_id(const char *id, char *out, size_t outlen)
{
	/* url_encode (http.c) has no header. */
	static const char HEX[] = "0123456789ABCDEF";
	size_t n = 0;
	for (; *id && n + 4 <= outlen; id++) {
		unsigned char c = (unsigned char)*id;
		if ((c | 32) >= 'a' && (c | 32) <= 'z') {
			out[n++] = (char)c;
		} else if ((c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
		           c == '~') {
			out[n++] = (char)c;
		} else {
			out[n++] = '%';
			out[n++] = HEX[c >> 4];
			out[n++] = HEX[c & 15];
		}
	}
	out[n] = '\0';
}

/* A refused request (400, 403, 404) had no effect, so the other ids this
 * console could be known by are tried, and the one that works is kept. */
static int run_command(const command *c)
{
	static const char *const SERVICE[] = {
		"player/command", "connect/volume", "connect/transfer"
	};
	char ids[4][96];
	snprintf(ids[0], sizeof(ids[0]), "%s", conn.from);
	snprintf(ids[1], sizeof(ids[1]), "%s", conn.device_id);
	snprintf(ids[2], sizeof(ids[2]), "hobs_%s", conn.device_id);
	snprintf(ids[3], sizeof(ids[3]), "hobs_%.32s", conn.device_id);

	int status = 0;
	for (int i = 0; i < 4 && !task.stop; i++) {
		if (i && strcmp(ids[i], ids[0]) == 0)
			continue;
		char from[3 * 96], to[3 * ID_MAX], path[640];
		encode_id(ids[i], from, sizeof(from));
		encode_id(c->to, to, sizeof(to));
		snprintf(path, sizeof(path), "/connect-state/v1/%s/from/%s/to/%s",
		         SERVICE[c->path], from, to);
		http_reply r;
		status = state_request(c->method, path, c->body, 0, &r);
		http_reply_free(&r);
		if (status != 400 && status != 403 && status != 404) {
			if (status >= 200 && status < 300)
				memcpy(conn.from, ids[i], sizeof(conn.from));
			break;
		}
	}
	return status;
}

/* --- The dealer's messages ----------------------------------------------- */

/* The string at the slice `v`, decoded into a new buffer, or NULL. */
static char *slice_dup(const char *v, size_t len)
{
	char *out = malloc(len + 1);
	if (out && !json_slice_str(v, len, out, len + 1)) {
		free(out);
		out = NULL;
	}
	return out;
}

/* One of a cluster message's payloads: the object itself, or base64 of it
 * (maybe gzipped), bare or under "compressed". */
static void cluster_payload(const char *v, size_t len)
{
	const char *packed;
	size_t packed_len;
	if (len && v[0] == '{') {
		if (json_member(v, len, "compressed", &packed, &packed_len)) {
			v = packed;
			len = packed_len;
		} else {
			char *copy = malloc(len + 1);
			if (copy) {
				memcpy(copy, v, len);
				copy[len] = '\0';
				publish(copy, len, true);
			}
			return;
		}
	}
	char *text = slice_dup(v, len);
	if (!text)
		return;
	size_t n = strlen(text), size = 0;
	unsigned char *data = malloc(n / 4 * 3 + 4);
	if (data && mbedtls_base64_decode(data, n / 4 * 3 + 3, &size,
	                                  (const unsigned char *)text, n) == 0) {
		data[size] = '\0';
		free(text);
		deliver((char *)data, size, true);
		return;
	}
	free(data);
	free(text);
}

static bool starts_with(const char *s, const char *prefix)
{
	return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* False when the connection must be given up. */
static bool handle(const char *msg, size_t len)
{
	char type[16];
	if (!json_member_str(msg, len, "type", type, sizeof(type)))
		return true;
	if (strcmp(type, "pong") == 0) {
		conn.last_pong = osGetTime();
	} else if (strcmp(type, "ping") == 0) {
		static const char PONG[] = "{\"type\":\"pong\"}";
		return ws_send_text(conn.ws, PONG, sizeof(PONG) - 1) == 0;
	} else if (strcmp(type, "request") == 0) {
		/* Nothing can be asked of a controller: refused, echoing the key. */
		const char *key;
		size_t key_len;
		char reply[512];
		if (!json_member(msg, len, "key", &key, &key_len) ||
		    key_len >= sizeof(reply) - 64)
			return true;
		int n = snprintf(reply, sizeof(reply),
		                 "{\"type\":\"reply\",\"key\":%.*s,"
		                 "\"payload\":{\"success\":false}}", (int)key_len, key);
		return ws_send_text(conn.ws, reply, (size_t)n) == 0;
	} else if (strcmp(type, "message") == 0) {
		/* Room for the start of the URI, which is all that is read. */
		const char *uri;
		size_t uri_len;
		if (!json_member(msg, len, "uri", &uri, &uri_len) || !uri_len ||
		    uri[0] != '"')
			return true;
		char head[96];
		size_t h = 0;
		for (size_t i = 1; i < uri_len - 1 && h < sizeof(head) - 1; i++)
			if (uri[i] != '\\')
				head[h++] = uri[i];
		head[h] = '\0';

		if (starts_with(head, "hm://pusher/v1/connections/")) {
			if (!json_member_str(msg, len, "headers.Spotify-Connection-Id",
			                     conn.connection_id,
			                     sizeof(conn.connection_id)))
				conn.connection_id[0] = '\0';
		} else if (starts_with(head, "hm://connect-state/v1/cluster")) {
			const char *list, *item;
			size_t list_len, item_len, cursor = 0;
			if (json_member(msg, len, "payloads", &list, &list_len))
				while (json_item_next(list, list_len, &cursor, &item,
				                      &item_len))
					cluster_payload(item, item_len);
		}
	}
	return true;
}

/* --- The worker ---------------------------------------------------------- */

/* The first dealer apresolve names, as host and port. */
static void resolve_dealer(char *host, size_t hostlen, uint16_t *port)
{
	snprintf(host, hostlen, "%s", DEALER_FALLBACK);
	*port = 443;
	http_reply r;
	if (http_get("apresolve.spotify.com", "/?type=dealer", NULL, &r) == 0 &&
	    r.status == 200) {
		const char *list, *item;
		size_t list_len, item_len, cursor = 0;
		char entry[160];
		if (json_member(r.body, r.len, "dealer", &list, &list_len) &&
		    json_item_next(list, list_len, &cursor, &item, &item_len) &&
		    json_slice_str(item, item_len, entry, sizeof(entry))) {
			char *colon = strrchr(entry, ':');
			int p = 443;
			if (colon) {
				*colon = '\0';
				p = atoi(colon + 1);
			}
			if (entry[0] && p > 0 && p < 65536) {
				snprintf(host, hostlen, "%s", entry);
				*port = (uint16_t)p;
			}
		}
	}
	http_reply_free(&r);
}

static bool open_socket(char *err, size_t errlen)
{
	char host[160];
	uint16_t port;
	resolve_dealer(host, sizeof(host), &port);

	char token[TOKEN_SIZE];
	copy_token(token);
	char path[3 * TOKEN_SIZE + 32];
	int n = snprintf(path, sizeof(path), "/?access_token=");
	encode_id(token, path + n, sizeof(path) - (size_t)n);

	int status = 0;
	conn.ws = ws_open(host, port, path, DEALER_TIMEOUT_MS, &status, err,
	                  errlen);
	/* A 401 has the main thread renew the token for the next attempt. */
	http_note_status(token, status);
	return conn.ws != NULL;
}

/* One connection, from the upgrade until it fails or a stop. `reached` is set
 * once registered. */
static void serve(bool *reached, char *err, size_t errlen)
{
	conn.connection_id[0] = '\0';
	if (!open_socket(err, errlen))
		return;
	uint64_t opened = osGetTime();
	conn.next_ping = opened + PING_MS;
	conn.last_pong = opened;

	while (!task.stop) {
		const char *msg;
		size_t len;
		int got = ws_poll(conn.ws, SLICE_MS, &msg, &len, err, errlen);
		if (got < 0 || (got > 0 && !handle(msg, len)))
			return;

		if (!conn.registered) {
			if (conn.connection_id[0]) {
				if (!register_device(err, errlen))
					return;
				*reached = true;
				set_state(DEALER_READY);
			} else if (osGetTime() - opened > CONNECTION_ID_MS) {
				snprintf(err, errlen, "no connection id from the dealer");
				return;
			}
		} else {
			command c;
			if (next_command(&c)) {
				int status = run_command(&c);
				free(c.body);
				LightLock_Lock(&lock);
				push_result(c.id, status);
				LightLock_Unlock(&lock);
			}
		}

		uint64_t now = osGetTime();
		if (now >= conn.next_ping) {
			static const char PING[] = "{\"type\":\"ping\"}";
			if (ws_send_text(conn.ws, PING, sizeof(PING) - 1))
				return;
			conn.next_ping = now + PING_MS;
		}
		/* The pong may be waiting behind a slow command: it is read above
		 * before this is judged. */
		if (got == 0 && now - conn.last_pong > PONG_MS) {
			snprintf(err, errlen, "no pong from the dealer");
			return;
		}
	}
}

static void dealer_worker(void *arg)
{
	(void)arg;
	ap_device_id(conn.device_id, sizeof(conn.device_id));
	snprintf(conn.from, sizeof(conn.from), "%s", conn.device_id);

	uint32_t wait_ms = 1000;
	while (!task.stop) {
		set_state(DEALER_CONNECTING);
		bool reached = false;
		char err[160] = "";
		serve(&reached, err, sizeof(err));
		if (task.stop)
			break;

		set_state(DEALER_RETRYING);
		drop_commands();
		ws_close(conn.ws);
		conn.ws = NULL;
		/* The registration lasts as long as its connection. */
		conn.registered = false;
		LightLock_Lock(&lock);
		snprintf(shared.error, sizeof(shared.error), "%s", err);
		LightLock_Unlock(&lock);

		if (reached)
			wait_ms = 1000;
		for (uint32_t slept = 0; slept < wait_ms && !task.stop;
		     slept += SLICE_MS)
			svcSleepThread(SLICE_MS * 1000000LL);
		wait_ms = wait_ms * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : wait_ms * 2;
	}

	unregister_device();
	ws_close(conn.ws);
	conn.ws = NULL;
	set_state(DEALER_OFF);
	drop_commands();
}

bool dealer_start(const spotify_session *session)
{
	if (dealer_running() || !session || !session->online || !session->host[0])
		return false;
	memset(&conn, 0, sizeof(conn));
	conn.session = session;
	snprintf(conn.host, sizeof(conn.host), "%s", session->host);

	LightLock_Lock(&lock);
	free(shared.cluster.json);
	shared.cluster.json = NULL;
	shared.result_count = 0;
	shared.error[0] = '\0';
	shared.state = DEALER_CONNECTING;
	LightLock_Unlock(&lock);
	/* The stack of the sign-in: TLS, and several tokens at once. */
	if (!worker_start(&task, dealer_worker, NULL, SESSION_STACK)) {
		set_state(DEALER_OFF);
		return false;
	}
	return true;
}

void dealer_stop(void)
{
	if (!worker_running(&task))
		return;
	worker_abort(&task);
	/* No more commands are taken. */
	set_state(DEALER_OFF);
}

bool dealer_running(void)
{
	if (worker_running(&task))
		worker_poll(&task);
	return worker_running(&task);
}

void dealer_join(void)
{
	dealer_stop();
	worker_join(&task);
}
