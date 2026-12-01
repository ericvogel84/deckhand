#ifndef WS_CLIENT_H
#define WS_CLIENT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A small, single-threaded Home Assistant WebSocket client for the Mac bench.
 * One connection at a time, driven from one loop. Plain TCP only (no TLS).
 *
 * Every call that can fail writes a short reason to err (NUL-terminated,
 * truncated to err_size); err may be NULL when err_size is 0.
 */

/*
 * Connect to ha_url ("http://host[:port]", port defaults to 80), upgrade to
 * WebSocket on /api/websocket, and log in. Blocking, with a 3 s timeout for
 * each step.
 *
 * Returns 0 when logged in. -1 on failure ("connect failed: <reason>",
 * "handshake refused", "timeout", "closed", ...). -2 when Home Assistant
 * rejected the token; err holds Home Assistant's message. -3 for an https URL
 * (not supported here).
 */
int wsc_connect(const char *ha_url, const char *token, char *err, size_t err_size);

/*
 * Send one text message. Returns the id used, or -1. The client numbers
 * messages from 1 on each connection; auth has no id.
 */
int wsc_subscribe(const char *const *entity_ids, size_t count);
int wsc_call(const char *domain, const char *service, const char *entity_id);
int wsc_ping(void);

/*
 * Wait up to timeout_ms for one complete text message and copy it into buf,
 * NUL-terminated. *len is set to the message length.
 *
 * 1 = got one message, 0 = timed out, -1 = connection closed or broken
 * (err filled; call wsc_close afterwards).
 *
 * Server pings are answered with a pong (same payload), fragmented messages
 * are joined, pongs and binary messages are ignored, and a close frame counts
 * as closed. A message that does not fit in buf fails with "message too large".
 */
int wsc_read(char *buf, size_t size, size_t *len, int timeout_ms, char *err,
             size_t err_size);

/* Close the connection, if any. Safe to call more than once. */
void wsc_close(void);

#ifdef __cplusplus
}
#endif

#endif /* WS_CLIENT_H */
