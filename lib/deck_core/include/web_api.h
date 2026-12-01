#ifndef WEB_API_H
#define WEB_API_H

#include <stddef.h>

#include "deck_config.h"
#include "ha_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Settings as JSON for the settings page (ADR-006).
 *
 * Writes an object with "ha_url", "ha_token_set" and "wifi_password_set"
 * (booleans, the secret text is never included), "wifi_ssid" and "keys": an
 * array of exactly SD_KEY_COUNT objects {"kind","entity_id","label"}. KEY_NONE
 * keys always show "" for entity_id and label.
 *
 * Returns the JSON length (excluding the NUL), -1 if cfg or out is NULL, or -2
 * if out is too small. On failure out[0] is '\0' when out != NULL and
 * size > 0.
 */
int web_config_to_json(const deck_config_t *cfg, char *out, size_t size);

/*
 * Settings from the JSON the page sends.
 *
 * json is len bytes and need not be NUL-terminated. Starts from a copy of
 * *current and applies the fields that are present; unknown fields are
 * ignored. String values are trimmed of spaces and tabs. "ha_token" and
 * "wifi_password" are write-only: missing or "" keeps the current value.
 * "keys" must be an array of exactly SD_KEY_COUNT items and replaces all keys.
 * ha_url and ha_token must be non-empty afterwards.
 *
 * Returns 0 and writes the result to *out on success (out may be the same
 * pointer as current, and is left untouched on failure). Returns -1 on the
 * first problem and writes a message to err when err != NULL and
 * err_size > 0.
 */
int web_config_from_json(const char *json, size_t len, const deck_config_t *current,
                         deck_config_t *out, char *err, size_t err_size);

/*
 * The request body for POST /api/template that lists the entities shown in
 * the key type dropdown: a JSON object {"template": "..."} whose template
 * prints "<entity_id>\t<friendly name>\n" for every entity in the sensor,
 * light, lock and media_player domains. The string is static.
 */
const char *web_entity_template_body(void);

/*
 * A Home Assistant state as JSON for the Test button: {"state":"..","unit":..}.
 * Returns the JSON length (excluding the NUL), -1 if state or out is NULL, or
 * -2 if out is too small. On failure out[0] is '\0' when out != NULL and
 * size > 0.
 */
int web_state_to_json(const ha_state_t *state, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* WEB_API_H */
