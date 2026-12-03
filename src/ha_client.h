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
 * POST /api/services/<domain>/<service> with {"entity_id": ...}.
 *
 * Returns the HTTP status, or -1 on a transport or request-building error.
 */
int ha_client_call(const char *domain, const char *service, const char *entity_id);

#ifdef __cplusplus
}
#endif

#endif /* HA_CLIENT_H */
