#ifndef HA_WS_H
#define HA_WS_H

#include <stdbool.h>
#include <stddef.h>

#include "ha_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The kinds of message we receive on the Home Assistant WebSocket API. */
typedef enum {
    HA_WS_AUTH_REQUIRED,
    HA_WS_AUTH_OK,
    HA_WS_AUTH_INVALID,
    HA_WS_RESULT,
    HA_WS_EVENT,
    HA_WS_PONG,
    HA_WS_OTHER
} ha_ws_type_t;

typedef struct {
    ha_ws_type_t type;
    int id;         /* 0 when the message has no numeric "id" */
    bool success;   /* RESULT only; false otherwise */
    char error[64]; /* auth_invalid "message" or result error.message, truncated; "" if none */
} ha_ws_msg_t;

/*
 * Builders. All return the number of characters written (excluding the NUL),
 * or -1 on bad input or if the buffer is too small. On -1 out[0] is '\0' when
 * size is greater than 0. The output is compact JSON with a fixed key order.
 *
 * Every builder requires id >= 1.
 */

/*
 * Build {"type":"auth","access_token":"<token>"}.
 * token must be non-empty printable ASCII (0x21..0x7E) without '"' or '\\'.
 */
int ha_ws_auth_msg(const char *token, char *out, size_t size);

/*
 * Build {"id":<id>,"type":"subscribe_entities","entity_ids":[...]}.
 * count must be at least 1 and every entity id must pass ha_valid_entity_id.
 */
int ha_ws_subscribe_msg(int id, const char *const *entity_ids, size_t count, char *out,
                        size_t size);

/*
 * Build {"id":<id>,"type":"call_service","domain":"<d>","service":"<s>",
 *        "target":{"entity_id":"<e>"}}.
 * domain and service must be non-empty [a-z0-9_]; entity_id must pass
 * ha_valid_entity_id.
 */
int ha_ws_call_msg(int id, const char *domain, const char *service, const char *entity_id,
                   char *out, size_t size);

/* Build {"id":<id>,"type":"ping"}. */
int ha_ws_ping_msg(int id, char *out, size_t size);

/*
 * Classify one incoming message. json is len bytes and need not be
 * NUL-terminated; *msg is zeroed first.
 *
 * Returns 0 on success, -1 for NULL args, bad JSON, a non-object top level, or
 * a missing/non-string "type". Unknown types are HA_WS_OTHER.
 */
int ha_ws_parse(const char *json, size_t len, ha_ws_msg_t *msg);

/* Return the state to update for entity_id, or NULL to ignore that entity. */
typedef ha_state_t *(*ha_ws_lookup_fn)(void *ctx, const char *entity_id);

/*
 * Apply a subscribe_entities event to the states returned by lookup.
 *
 * added: state = "s" (empty if missing); unit and device_class from
 *        attributes.unit_of_measurement and attributes.device_class, or "".
 * changed: "+"."s" replaces the state if present; "+"."a" string values for
 *        unit_of_measurement and device_class replace those fields if present;
 *        "-"."a" listing either name clears that field; everything else is
 *        kept. attributes.temperature and attributes.current_temperature (a
 *        number, rounded to whole degrees) and attributes.hvac_action (a
 *        string) follow the same rules for their fields (T-044, T-047).
 * removed: state = "unavailable", unit = "", device_class = "",
 *        temperature = "", current_temperature = "", action = "".
 *
 * Values longer than their field are truncated. Returns how many entity
 * updates were applied (lookup returned non-NULL), 0 for a valid message that
 * isn't an event (lookup not called), or -1 for NULL json/lookup or bad JSON.
 */
int ha_ws_apply_event(const char *json, size_t len, ha_ws_lookup_fn lookup, void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* HA_WS_H */
