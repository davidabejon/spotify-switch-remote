#include "ws.h"
#include "ws_logic.h"
#include "tls.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "mbedtls/base64.h"
#include "mbedtls/sha1.h"

#define WS_GUID     "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
#define WS_UPGRADE  8192            /* the upgrade reply's headers, at most */
#define WS_READ     16384

typedef struct {
	uint8_t *data;
	size_t   len, cap;
} bytes;

struct ws_conn {
	tls_conn *tls;
	bytes     in;                   /* received, not yet framed */
	bytes     message;              /* the data frames so far */
	bool      joining;              /* a fragmented message is open */
	bool      delivered;            /* `message` was handed out */
};

/* Room for `extra` more bytes and a NUL. */
static bool reserve(bytes *b, size_t extra)
{
	if (b->len + extra + 1 <= b->cap)
		return true;
	size_t cap = b->cap ? b->cap : 4096;
	while (cap < b->len + extra + 1)
		cap *= 2;
	uint8_t *data = realloc(b->data, cap);
	if (!data)
		return false;
	b->data = data;
	b->cap = cap;
	return true;
}

static void consume(bytes *b, size_t n)
{
	b->len -= n;
	memmove(b->data, b->data + n, b->len);
}

static int send_frame(ws_conn *ws, int opcode, const void *payload, size_t len)
{
	uint8_t mask[4];
	if (R_FAILED(PS_GenerateRandomBytes(mask, sizeof(mask))))
		return -1;
	uint8_t *frame = malloc(WS_HEAD_MAX + len);
	if (!frame)
		return -1;
	size_t head = ws_build_header(frame, opcode, len, mask);
	if (len) {
		memcpy(frame + head, payload, len);
		ws_mask(frame + head, len, mask);
	}
	int n = (int)(head + len);
	int rc = tls_write(ws->tls, frame, (size_t)n) == n ? 0 : -1;
	free(frame);
	return rc;
}

/* The value of header `name` ("name:") in `head`, or NULL. */
static const char *header_value(const char *head, const char *name)
{
	size_t n = strlen(name);
	for (const char *p = head; p; p = strstr(p, "\r\n")) {
		if (p != head)
			p += 2;
		if (strncasecmp(p, name, n) == 0) {
			p += n;
			return p + strspn(p, " \t");
		}
	}
	return NULL;
}

static bool upgrade(ws_conn *ws, const char *host, const char *path,
                    int *status, char *err, size_t errlen)
{
	uint8_t nonce[16], digest[20];
	char key[32], want[32], joined[80];
	size_t klen = 0, wlen = 0;

	if (R_FAILED(PS_GenerateRandomBytes(nonce, sizeof(nonce))) ||
	    mbedtls_base64_encode((unsigned char *)key, sizeof(key), &klen,
	                          nonce, sizeof(nonce)))
		goto broken;
	snprintf(joined, sizeof(joined), "%s%s", key, WS_GUID);
	if (mbedtls_sha1((const unsigned char *)joined, strlen(joined), digest) ||
	    mbedtls_base64_encode((unsigned char *)want, sizeof(want), &wlen,
	                          digest, sizeof(digest)))
		goto broken;

	size_t cap = strlen(path) + strlen(host) + 256;
	char *request = malloc(cap);
	if (!request)
		goto broken;
	int n = snprintf(request, cap,
	                 "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\n"
	                 "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
	                 "Sec-WebSocket-Version: 13\r\n"
	                 "User-Agent: spotify-switch/1.0\r\n\r\n",
	                 path, host, key);
	bool sent = tls_write(ws->tls, request, (size_t)n) == n;
	free(request);
	if (!sent) {
		snprintf(err, errlen, "websocket: write failed");
		return false;
	}

	char *end = NULL;
	while (!end) {
		if (ws->in.len >= WS_UPGRADE || !reserve(&ws->in, 1024))
			goto broken;
		int got = tls_read(ws->tls, ws->in.data + ws->in.len, 1024);
		if (got <= 0) {
			snprintf(err, errlen, "websocket: closed during the upgrade");
			return false;
		}
		ws->in.len += (size_t)got;
		ws->in.data[ws->in.len] = '\0';
		end = strstr((char *)ws->in.data, "\r\n\r\n");
	}
	end[2] = '\0';

	int code = 0;
	sscanf((char *)ws->in.data, "HTTP/1.%*d %d", &code);
	if (status)
		*status = code;
	const char *accept = header_value((char *)ws->in.data,
	                                  "sec-websocket-accept:");
	if (code != 101 || !accept || strncmp(accept, want, wlen) != 0) {
		snprintf(err, errlen, "websocket: upgrade refused (HTTP %d)", code);
		return false;
	}
	/* Frames may have come with the headers. */
	consume(&ws->in, (size_t)(end + 4 - (char *)ws->in.data));
	return true;
broken:
	snprintf(err, errlen, "websocket: upgrade failed");
	return false;
}

ws_conn *ws_open(const char *host, uint16_t port, const char *path,
                 int timeout_ms, int *status, char *err, size_t errlen)
{
	if (status)
		*status = 0;
	ws_conn *ws = calloc(1, sizeof(*ws));
	if (!ws) {
		snprintf(err, errlen, "websocket: out of memory");
		return NULL;
	}
	ws->tls = tls_connect(host, port, timeout_ms, NULL, err, errlen);
	if (!ws->tls || !upgrade(ws, host, path, status, err, errlen)) {
		tls_close(ws->tls);
		free(ws->in.data);
		free(ws);
		return NULL;
	}
	return ws;
}

int ws_send_text(ws_conn *ws, const char *text, size_t len)
{
	return send_frame(ws, WS_OP_TEXT, text, len);
}

/* Takes whole frames off `in`: 1 when a message completed, 0 when more
 * bytes are needed, -1 on the end. */
static int take_frames(ws_conn *ws, char *err, size_t errlen)
{
	for (;;) {
		ws_header h;
		int rc = ws_parse_header(ws->in.data, ws->in.len, &h);
		if (rc == 0)
			return 0;
		if (rc < 0 || h.len > WS_MESSAGE_MAX - ws->message.len) {
			snprintf(err, errlen, rc < 0 ? "websocket: bad frame"
			                             : "websocket: message too long");
			return -1;
		}
		if (ws->in.len - h.head < h.len)
			return 0;
		uint8_t *payload = ws->in.data + h.head;
		size_t len = (size_t)h.len;
		if (h.masked)
			ws_mask(payload, len, h.mask);

		bool complete = false;
		if (h.opcode == WS_OP_CLOSE) {
			unsigned code = len >= 2 ? payload[0] << 8 | payload[1] : 0;
			snprintf(err, errlen, "websocket: closed by the server (%u)", code);
			return -1;
		} else if (h.opcode == WS_OP_PING) {
			if (send_frame(ws, WS_OP_PONG, payload, len)) {
				snprintf(err, errlen, "websocket: write failed");
				return -1;
			}
		} else if (h.opcode != WS_OP_PONG) {
			if ((h.opcode == WS_OP_CONTINUATION) != ws->joining) {
				snprintf(err, errlen, "websocket: fragments out of order");
				return -1;
			}
			if (!reserve(&ws->message, len)) {
				snprintf(err, errlen, "websocket: out of memory");
				return -1;
			}
			memcpy(ws->message.data + ws->message.len, payload, len);
			ws->message.len += len;
			ws->message.data[ws->message.len] = '\0';
			ws->joining = !h.fin;
			complete = h.fin;
		}
		consume(&ws->in, h.head + len);
		if (complete)
			return 1;
	}
}

int ws_poll(ws_conn *ws, int wait_ms, const char **msg, size_t *len,
            char *err, size_t errlen)
{
	if (ws->delivered) {
		ws->delivered = false;
		ws->message.len = 0;
		/* A cluster can be large: its buffer is not kept. */
		if (ws->message.cap > 64 * 1024) {
			free(ws->message.data);
			memset(&ws->message, 0, sizeof(ws->message));
		}
	}
	u64 start = osGetTime();
	for (;;) {
		int rc = take_frames(ws, err, errlen);
		if (rc < 0)
			return -1;
		if (rc > 0) {
			ws->delivered = true;
			*msg = (const char *)ws->message.data;
			*len = ws->message.len;
			return 1;
		}
		u64 spent = osGetTime() - start;
		int ready = tls_poll(ws->tls, spent < (u64)wait_ms
		                              ? (int)((u64)wait_ms - spent) : 0);
		if (ready == 0)
			return 0;
		if (ready < 0 || !reserve(&ws->in, WS_READ)) {
			snprintf(err, errlen, "websocket: connection lost");
			return -1;
		}
		int got = tls_read(ws->tls, ws->in.data + ws->in.len, WS_READ);
		if (got <= 0) {
			snprintf(err, errlen, "websocket: connection lost");
			return -1;
		}
		ws->in.len += (size_t)got;
		/* A steady stream does not hold the caller past its wait. */
		if (osGetTime() - start > (u64)wait_ms + 1000)
			return 0;
	}
}

void ws_close(ws_conn *ws)
{
	if (!ws)
		return;
	static const uint8_t NORMAL[2] = { 1000 >> 8, 1000 & 0xFF };
	send_frame(ws, WS_OP_CLOSE, NORMAL, sizeof(NORMAL));
	tls_close(ws->tls);
	free(ws->in.data);
	free(ws->message.data);
	free(ws);
}
