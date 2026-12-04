#ifndef WEB_API_H
#define WEB_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "deck_config.h"
#include "ha_api.h"
#include "key_view.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Settings as JSON for the settings page (ADR-006).
 *
 * Writes an object with "ha_url", "ha_token_set" and "wifi_password_set"
 * (booleans, the secret text is never included), "wifi_ssid", "theme" (the
 * key theme id: "north-woods", "riso-paper" or "auto") and "keys": an array of
 * exactly SD_KEY_COUNT objects {"kind","entity_id","label"}. KEY_NONE keys always show
 * "" for entity_id and label.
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
 * "theme" must be a known theme id or "auto"; missing keeps the current theme
 * and automatic setting.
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
 * light, lock, media_player, switch, input_boolean, fan, automation, scene,
 * script, button, input_button, binary_sensor, person and device_tracker
 * domains. The string is static.
 */
const char *web_entity_template_body(void);

/*
 * A Home Assistant state as JSON for the Test button: {"state":"..","unit":..}.
 * Returns the JSON length (excluding the NUL), -1 if state or out is NULL, or
 * -2 if out is too small. On failure out[0] is '\0' when out != NULL and
 * size > 0.
 */
int web_state_to_json(const ha_state_t *state, char *out, size_t size);

/*
 * Wi-Fi scan results for the setup page (T-022).
 */
#define WEB_WIFI_MAX_LISTED 20

/*
 * One network as the scan reported it. ssid is NUL-terminated; "" marks a
 * hidden network, which the JSON leaves out.
 */
typedef struct {
    char ssid[CFG_SSID_MAX];
    int rssi;      /* dBm, e.g. -42 */
    bool secure;   /* needs a password */
} web_wifi_net_t;

/*
 * {"networks":[{"ssid":"..","rssi":-42,"secure":true},...]}
 *
 * Hidden networks (ssid "") are left out, and there is one entry per ssid: the
 * strongest (highest rssi) wins, with its own secure flag. Entries are sorted
 * strongest first; equal rssi keep their input order. At most
 * WEB_WIFI_MAX_LISTED entries are listed. The caller's array is not modified.
 *
 * Returns the JSON length (excluding the NUL), -1 if out is NULL or (nets is
 * NULL and count > 0), or -2 if out is too small. On failure out[0] is '\0'
 * when out != NULL and size > 0. count 0 writes {"networks":[]}.
 */
int web_wifi_scan_to_json(const web_wifi_net_t *nets, size_t count, char *out, size_t size);

/*
 * The deck's own status for the settings page (T-057a): the Home Assistant
 * link, the Wi-Fi network and signal, and an id that changes on every start.
 */
typedef struct {
    bool ha_live;      /* HA session connected and subscribed */
    char wifi_ssid[33]; /* the network the deck is on (or configured for) */
    bool has_rssi;
    int rssi;          /* dBm, when has_rssi */
    uint32_t boot_id;  /* changes on every start of the device */
} web_status_t;

/*
 * {"ha":"connected"|"offline","wifi":{"ssid":"...","rssi":-58|null},"boot":<unsigned number>}.
 * Length written, or -1 for NULL arguments or when it does not fit (never overflows).
 */
int web_status_to_json(const web_status_t *st, char *out, size_t size);

/*
 * "Try press" from the settings page: what a key press would do, without the
 * deck. The rules are those of key_view_press, but the browser asks first
 * instead of relying on a second press within KEY_CONFIRM_MS.
 */

#define WEB_PRESS_NOTHING 0   /* nothing to do (sensor/status/weather/none, or a lock/cover in another state) */
#define WEB_PRESS_CALL    1   /* *out holds the service to call */
#define WEB_PRESS_CONFIRM 2   /* a lock or cover needs confirming and confirm was false: ask the user first */

/*
 * Read {"kind":..., "entity_id":..., "confirm": bool (optional, default false)};
 * other fields are ignored. The entity id is trimmed.
 *
 * Returns 0 and fills *def (from a zeroed struct, label empty) and *confirm.
 * Returns -1 and writes the problem to err (when non-NULL): "bad JSON",
 * "kind must be text", "unknown type '<kind>'", "nothing to press",
 * "missing entity", "'<entity>' is not a <choices> entity" (the kind's domains,
 * e.g. "scene, script, button or input_button"), or "confirm must be true or
 * false".
 */
int web_press_from_json(const char *json, size_t len, key_def_t *def, bool *confirm, char *err,
                        size_t err_size);

/* True only for KEY_LOCK and KEY_COVER; false for NULL and every other kind. */
bool web_press_needs_state(const key_def_t *def);

/*
 * Decide what a press from the page does. *out is zeroed first. state may be
 * NULL unless web_press_needs_state(def). A locked lock, or a closed garage,
 * gate or door cover, returns WEB_PRESS_CONFIRM until confirm is true.
 *
 * Returns one of the WEB_PRESS_* values, or -1 for a NULL def/out or a lock or
 * cover without a state.
 */
int web_press_action(const key_def_t *def, const ha_state_t *state, bool confirm,
                     key_action_t *out);

/* The word the settings page asks about when web_press_action returns WEB_PRESS_CONFIRM:
 * "unlock" for a lock, "open" for a cover, "" for NULL and other kinds. */
const char *web_press_confirm_word(const key_def_t *def);

/*
 * Parse a preview query: kind=<config word>&entity_id=<id>&label=<text>&theme=<riso-paper|north-woods|auto>,
 * any order, URL-encoded ('+' = space, %XX; the result must be valid UTF-8). theme missing -> KEY_THEME_RISO_PAPER;
 * "auto" -> *theme = -1. label missing -> "". kind "none" needs nothing else. Otherwise entity_id is required
 * and must be allowed for the kind (key_kind_allows_entity). Fills *def (zeroed first) and *theme; 0 on success,
 * -1 for NULL arguments, an unknown kind/theme, a bad escape, invalid UTF-8, or a value too long for its field.
 */
int web_preview_parse(const char *query, key_def_t *def, int *theme);

/* Draw def as the deck would (key_view_face with a fresh runtime holding state, or no state when NULL, then
 * key_face_render with theme). Not rotated. 0, or -1 for NULL def/theme/img. */
int web_preview_render(const key_def_t *def, const ha_state_t *state, const key_theme_t *theme, key_image_t *img);

#ifdef __cplusplus
}
#endif

#endif /* WEB_API_H */
