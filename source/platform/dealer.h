/* Spotify Connect as a controller: the dealer's websocket, this console
 * registered as a hidden device that is told the whole cluster (who plays
 * what, where), and commands sent to another device. tools/connect_spike.py
 * is the protocol's reference.
 *
 * It runs on one worker of its own, which reconnects with backoff. Clusters
 * are handed over as raw JSON; reading them is the caller's business
 * (ui/remote_logic.h).
 *
 * Threads: dealer_start, dealer_stop, dealer_running and dealer_join are for
 * the main thread. The rest may be called from any thread. */
#ifndef DEALER_H
#define DEALER_H

#include "session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
	DEALER_OFF,           /* not started, or stopped */
	DEALER_CONNECTING,
	DEALER_READY,         /* registered: clusters come and commands go */
	DEALER_RETRYING       /* lost; waiting to connect again */
} dealer_state;

typedef struct {
	char    *json;        /* NUL-terminated; the caller frees it */
	size_t   len;
	/* False: the registration's reply, a Cluster object. True: a pushed
	 * ClusterUpdate, which holds it under "cluster". */
	bool     pushed;
	uint64_t received_ms; /* osGetTime() when it arrived */
} dealer_cluster;

/* The connect-state service a command goes to. */
typedef enum {
	DEALER_PATH_PLAYER,   /* POST, player/command: {"command": {...}} */
	DEALER_PATH_VOLUME,   /* PUT, connect/volume: {"volume": 0..65535} */
	DEALER_PATH_TRANSFER  /* POST, connect/transfer */
} dealer_path;

typedef struct {
	unsigned id;          /* what dealer_send returned */
	int      status;      /* HTTP status; 0 when no answer came */
} dealer_result;

/* Starts the worker. `session` must be signed in (its host is copied now,
 * its token on every use) and must outlive the worker. False when it is
 * already running or stopping, offline, or no thread could be made. */
bool dealer_start(const spotify_session *session);
/* Asks the worker to unregister and end. Returns at once. Call it, and let
 * the worker end, before tls_set_abort(true): the goodbye is a request. */
void dealer_stop(void);
/* Still running; joins a worker that has ended. */
bool dealer_running(void);
/* dealer_stop, then waits for the worker. May take seconds. */
void dealer_join(void);

dealer_state dealer_get_state(void);
/* Why the last connection was given up, "" when none has been: English,
 * for diagnosis, without tokens. */
void dealer_last_error(char *out, size_t size);

/* The newest cluster not yet taken: each one is the whole state, so an
 * older one still waiting is dropped. False when nothing new came. */
bool dealer_take_cluster(dealer_cluster *out);

/* Queues a command to device `to`. `method` is "POST" or "PUT", `body` JSON;
 * both strings are copied. A volume still queued for the same device is
 * replaced (it gets no result). Returns an id for its result, or 0 when not
 * DEALER_READY or the queue is full. Losing the connection drops what is
 * queued, with status 0. */
unsigned dealer_send(const char *method, dealer_path path, const char *to,
                     const char *body);

/* The oldest result not yet taken; only the last few are kept. */
bool dealer_take_result(dealer_result *out);

#endif
