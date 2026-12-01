#ifndef HA_LINK_H
#define HA_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ha_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * T-019f: the firmware's one Home Assistant WebSocket link.
 *
 * Owns an esp_websocket_client and one ha_session_t from deck_core. The
 * client's own task feeds incoming messages into the session and sends back
 * whatever the session builds, so all protocol knowledge stays in deck_core.
 * ha_task drives this: ha_link_service() every loop, ha_link_live() to pick
 * between this link and the HTTP client, and ha_link_call() for presses.
 */

typedef void (*ha_link_states_cb)(const char *entity_id, const ha_state_t *state);
typedef void (*ha_link_result_cb)(uint8_t key, bool ok, uint32_t pressed_ms, const char *error);

/*
 * Start the link for the given unique entities and callbacks.
 * http://host[:port][/] becomes ws://host[:port]/api/websocket (one trailing
 * '/' is dropped). Returns 0 on success, -3 for an https URL (not supported:
 * keep using HTTP), and -1 for NULL arguments, count 0, a URL that is not
 * http:// or does not fit, or when the session or the client cannot start.
 * Calling it a second time returns -1.
 */
int ha_link_start(const char *ha_url, const char *token, const char *const *entity_ids, size_t count,
                  ha_link_states_cb on_state, ha_link_result_cb on_result);

/* True only while the transport is connected and the session is subscribed. */
bool ha_link_live(void);

/*
 * Send one service call over the open connection. pressed_ms is the press
 * timestamp, so the result reports press to reply. Returns 0 when sent, and
 * -1 when not live or when building or sending the message failed; the caller
 * then uses HTTP for that press.
 */
int ha_link_call(uint8_t key, const char *domain, const char *service, const char *entity_id,
                 uint32_t pressed_ms);

/*
 * Do the work that cannot run on the client's task: stop after a rejected
 * token (once, the link then stays down) and reconnect after a failed
 * subscribe. Call it often: at least every 250 ms.
 */
void ha_link_service(void);

#ifdef __cplusplus
}
#endif

#endif /* HA_LINK_H */
