#ifndef WS_FRAME_H
#define WS_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WS_OP_CONT = 0x0,
    WS_OP_TEXT = 0x1,
    WS_OP_BINARY = 0x2,
    WS_OP_CLOSE = 0x8,
    WS_OP_PING = 0x9,
    WS_OP_PONG = 0xA
} ws_opcode_t;

typedef struct {
    ws_opcode_t opcode;
    bool fin;
    const uint8_t *payload; /* points into the caller's buffer */
    size_t payload_len;
} ws_frame_t;

/*
 * Build the HTTP upgrade request, exactly:
 *   "GET <path> HTTP/1.1\r\nHost: <host>\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
 *   "Sec-WebSocket-Key: <key>\r\nSec-WebSocket-Version: 13\r\n\r\n"
 *
 * host: non-empty, printable ASCII 0x21..0x7E (may include ":port").
 * path: starts with '/', printable ASCII 0x21..0x7E.
 * key: exactly 24 characters of base64 ([A-Za-z0-9+/=]).
 *
 * Returns the number of characters written (excluding the NUL), or -1 on bad
 * input or a buffer that is too small. On -1 out[0] is '\0' when size > 0.
 */
int ws_handshake_request(const char *host, const char *path, const char *key, char *out,
                         size_t size);

/*
 * Check Home Assistant's reply to the upgrade request. buf is len bytes and
 * need not be NUL-terminated.
 *
 * > 0: the header is complete (ends with "\r\n\r\n"), the status line starts
 *      with "HTTP/1.1 101", and there is an "Upgrade" header whose value is
 *      "websocket" (header name and value case-insensitive, surrounding spaces
 *      ignored). Returns the header's length including the final "\r\n\r\n";
 *      bytes after it are frame data.
 * 0:   no "\r\n\r\n" in the first len bytes yet (read more).
 * -1:  NULL buf, or a complete header that isn't an accepted upgrade.
 */
int ws_handshake_response(const char *buf, size_t len);

/*
 * Encode one client frame: FIN set, MASK bit set, the 4 mask bytes, then the
 * payload XOR mask[i % 4].
 *
 * Length: < 126 in the 7-bit field; < 65536 as 126 + 16-bit big-endian;
 * otherwise 127 + 64-bit big-endian. payload may be NULL only when len is 0.
 * Control opcodes (CLOSE/PING/PONG) allow len <= 125.
 *
 * Returns the number of bytes written, or -1 on NULL mask/out, a bad opcode, a
 * too-long control frame, or a buffer that is too small.
 */
int ws_encode_frame(ws_opcode_t op, const uint8_t *payload, size_t len, const uint8_t mask[4],
                    uint8_t *out, size_t size);

/*
 * Decode one server frame at the start of buf.
 *
 * Returns the whole frame's size in bytes (header + payload) when it is all in
 * buf, 0 when more bytes are needed, and -1 when invalid: NULL buf/out; MASK
 * bit set (servers never mask); any RSV bit set; an opcode not in ws_opcode_t;
 * a control frame without FIN or with length > 125; a 64-bit length with its
 * top bit set or larger than SIZE_MAX; or a total size that doesn't fit in an
 * int. On success *out is filled and out->payload points into buf.
 */
int ws_decode_frame(const uint8_t *buf, size_t len, ws_frame_t *out);

#ifdef __cplusplus
}
#endif

#endif /* WS_FRAME_H */
