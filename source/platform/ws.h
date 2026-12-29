/* A minimal websocket client (RFC 6455) over tls.c: what the dealer needs.
 * Text and binary messages, fragments joined, pings answered; no extensions,
 * no subprotocols. One thread per connection. */
#ifndef WS_H
#define WS_H

#include <stddef.h>
#include <stdint.h>

typedef struct ws_conn ws_conn;

/* The longest message taken; a longer one ends the connection. */
#define WS_MESSAGE_MAX (4 * 1024 * 1024)

/* Connects to wss://host:port and upgrades at `path`, which starts with '/'
 * and is already encoded. `status` (may be NULL) gets the upgrade's HTTP
 * status, 0 when none came. NULL with `err` set on failure; `err` never
 * holds the path, which may carry a token. */
ws_conn *ws_open(const char *host, uint16_t port, const char *path,
                 int timeout_ms, int *status, char *err, size_t errlen);

/* One text message. 0, or -1 when the connection is gone. */
int ws_send_text(ws_conn *ws, const char *text, size_t len);

/* Waits up to `wait_ms` for a message. 1 with `msg` (NUL-terminated, valid
 * until the next ws_poll or ws_close) and `len`; 0 when none completed, what
 * arrived is kept; -1 when the connection is over, with `err` set. */
int ws_poll(ws_conn *ws, int wait_ms, const char **msg, size_t *len,
            char *err, size_t errlen);

/* Says goodbye (1000) and frees. NULL is allowed. */
void ws_close(ws_conn *ws);

#endif
