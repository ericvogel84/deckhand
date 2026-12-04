#ifndef HA_CLIENT_H
#define HA_CLIENT_H

#include <stddef.h>

#include "ha_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * T-011: Home Assistant REST client over HTTP(S).
 *
 * Safe to call from several tasks (one internal mutex serializes requests). The client keeps one
 * esp_http_client handle and reuses it until a transport error forces a
 * fresh one.
 */

/* Configure the base URL and token. Returns 0 on success, -1 on bad arguments. */
int ha_client_init(const char *base_url, const char *token);

/*
 * GET /api/states/<entity>.
 *
 * Returns the HTTP status (200 means *out was filled), or -1 on a transport,
 * parse or size error. When err is non-NULL and err_size is greater than 0, a
 * short reason ("HTTP 404", "timeout", "bad JSON", "response too large", ...)
 * is written to it, truncated and always NUL-terminated.
 */
int ha_client_get_state(const char *entity_id, ha_state_t *out, char *err, size_t err_size);

/*
 * GET /api/states/<entity> parsed as a climate entity (T-049).
 *
 * Same path, buffering, locking and return values as ha_client_get_state, but
 * the body is parsed with ha_parse_climate into *out.
 */
int ha_client_get_climate(const char *entity_id, ha_climate_t *out, char *err, size_t err_size);

/*
 * POST /api/services/<domain>/<service> with {"entity_id": ...}.
 *
 * Returns the HTTP status, or -1 on a transport or request-building error.
 */
int ha_client_call(const char *domain, const char *service, const char *entity_id);

/*
 * POST a JSON body to {ha_url}<path>.
 *
 * Returns the HTTP status, or -1 on a transport, request-building or
 * response-size error. A transport failure is logged, like ha_client_call.
 */
int ha_client_post(const char *path, const char *body);

/* Called with each chunk of the response body as it arrives. Return 0 to continue, -1 to abort. */
typedef int (*ha_stream_cb)(void *ctx, const char *data, size_t len);

/*
 * POST body to {ha_url}<path> and stream the response to cb (holds the ha_client mutex
 * throughout).
 *
 * Returns the HTTP status (200 on success) once the body is fully streamed, -1 if HA could not be
 * reached or cb aborted. cb is only called for a 200 response.
 */
int ha_client_stream_post(const char *path, const char *body, ha_stream_cb cb, void *ctx);

/* POST body to {ha_url}/api/template and stream the response to cb (holds the ha_client mutex
 * throughout). Same returns as ha_client_stream_post. */
int ha_client_stream_template(const char *body, ha_stream_cb cb, void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* HA_CLIENT_H */
