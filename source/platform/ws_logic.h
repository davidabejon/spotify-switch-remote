/* RFC 6455 framing, apart from the socket (ws.c). */
#ifndef WS_LOGIC_H
#define WS_LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
	WS_OP_CONTINUATION = 0,
	WS_OP_TEXT = 1,
	WS_OP_BINARY = 2,
	WS_OP_CLOSE = 8,
	WS_OP_PING = 9,
	WS_OP_PONG = 10
};

/* 2 fixed bytes, 8 of length, 4 of mask. */
#define WS_HEAD_MAX 14

typedef struct {
	bool     fin;
	bool     masked;
	int      opcode;
	uint8_t  mask[4];
	size_t   head;               /* header bytes */
	uint64_t len;                /* payload bytes */
} ws_header;

/* A client's frame header: final, masked with `mask`. Returns its size. */
static inline size_t ws_build_header(uint8_t out[WS_HEAD_MAX], int opcode,
                                     uint64_t len, const uint8_t mask[4])
{
	size_t n = 2;
	out[0] = (uint8_t)(0x80 | opcode);
	if (len < 126) {
		out[1] = (uint8_t)(0x80 | len);
	} else if (len < 65536) {
		out[1] = 0x80 | 126;
		out[2] = (uint8_t)(len >> 8);
		out[3] = (uint8_t)len;
		n = 4;
	} else {
		out[1] = 0x80 | 127;
		for (int i = 0; i < 8; i++)
			out[2 + i] = (uint8_t)(len >> (56 - 8 * i));
		n = 10;
	}
	memcpy(out + n, mask, 4);
	return n + 4;
}

/* Masks and unmasks alike. */
static inline void ws_mask(uint8_t *data, size_t len, const uint8_t mask[4])
{
	for (size_t i = 0; i < len; i++)
		data[i] ^= mask[i & 3];
}

/* The header at the start of `buf`: 1 when whole, 0 when more bytes are
 * needed, -1 when it is not a frame a server may send here (reserved bits, a
 * fragmented or long control frame). The payload is not looked at. */
static inline int ws_parse_header(const uint8_t *buf, size_t have,
                                  ws_header *h)
{
	if (have < 2)
		return 0;
	h->fin = (buf[0] & 0x80) != 0;
	h->opcode = buf[0] & 0x0F;
	h->masked = (buf[1] & 0x80) != 0;
	h->len = buf[1] & 0x7F;
	if ((buf[0] & 0x70) || (h->opcode > 2 && h->opcode < 8) || h->opcode > 10)
		return -1;
	if (h->opcode >= 8 && (!h->fin || h->len > 125))
		return -1;
	size_t n = 2;
	if (h->len >= 126) {
		size_t bytes = h->len == 126 ? 2 : 8;
		if (have < n + bytes)
			return 0;
		h->len = 0;
		for (size_t i = 0; i < bytes; i++)
			h->len = h->len << 8 | buf[n + i];
		n += bytes;
	}
	if (h->masked) {
		if (have < n + 4)
			return 0;
		memcpy(h->mask, buf + n, 4);
		n += 4;
	}
	h->head = n;
	return 1;
}

#endif
