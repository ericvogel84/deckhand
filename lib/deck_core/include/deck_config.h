#ifndef DECK_CONFIG_H
#define DECK_CONFIG_H

#include <stdbool.h>
#include <stddef.h>

#include "key_assets.h"
#include "streamdeck.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CFG_URL_MAX      128
#define CFG_TOKEN_MAX    256
#define CFG_SSID_MAX     33
#define CFG_PASSWORD_MAX 65
#define CFG_ENTITY_MAX   64
#define CFG_LABEL_MAX    16
/* All sizes include the NUL terminator: a value may be at most MAX-1 characters. */

/* Big enough for any valid config written by deck_config_format. */
#define CFG_TEXT_MAX 4096

/* What one key shows or does. */
typedef enum {
    KEY_NONE = 0, KEY_SENSOR, KEY_LIGHT, KEY_LOCK,
    KEY_MEDIA_PREV, KEY_MEDIA_PLAY_PAUSE, KEY_MEDIA_NEXT, KEY_MEDIA_VOL_DOWN, KEY_MEDIA_VOL_UP,
    KEY_SWITCH, KEY_RUN, KEY_STATUS, KEY_COVER, KEY_WEATHER, KEY_THERMOSTAT, KEY_VACUUM,
} key_kind_t;

typedef struct {
    key_kind_t kind;
    char entity_id[CFG_ENTITY_MAX];
    char label[CFG_LABEL_MAX];
} key_def_t;

typedef struct {
    char ha_url[CFG_URL_MAX];
    char ha_token[CFG_TOKEN_MAX];
    char wifi_ssid[CFG_SSID_MAX];
    char wifi_password[CFG_PASSWORD_MAX];
    key_theme_id_t theme;           /* 0 (a zeroed config) is KEY_THEME_RISO_PAPER, the default */
    bool theme_auto;                /* follow the sun (T-031); theme is then ignored */
    key_def_t keys[SD_KEY_COUNT];   /* keys[0] is "key1" (top-left) */
} deck_config_t;

/*
 * Parse the device settings from the text of a config file.
 *
 * Format: one "name = value" per line; blank lines and lines whose first
 * non-blank character is '#' are ignored. Spaces and tabs around the line,
 * the name and the value are trimmed, and lines may end in '\n' or '\r\n'.
 * Settings: ha_url, ha_token, wifi_ssid, wifi_password, theme, key1 .. key15.
 * A key value is "<kind> <entity_id> [label]", where label is the rest of
 * the value. ha_url must start with http:// or https://; trailing '/' are
 * stripped. theme is "riso-paper" (the default when missing), "north-woods"
 * or "auto" (follow the sun). Keys not mentioned stay KEY_NONE with empty
 * strings.
 *
 * cfg is zeroed at the start, so a failed parse leaves a partial config.
 * Returns 0 on success. Returns -1 on the first problem; if err is non-NULL
 * and err_size is greater than 0, a message is written to err (truncated to
 * fit, always NUL-terminated). err is cleared at the start of parsing.
 */
int deck_config_parse(const char *text, deck_config_t *cfg, char *err, size_t err_size);

/*
 * Write cfg as the text that deck_config_parse reads (see its comment).
 *
 * Returns the text length (excluding the NUL) on success; -1 for NULL args or
 * settings that cannot be written so that they read back the same; -2 if out
 * is too small. On any failure out[0] is '\0' (when out != NULL and size > 0).
 * Strings that are empty are left out, and so are KEY_NONE keys.
 */
int deck_config_format(const deck_config_t *cfg, char *out, size_t size);

/*
 * The theme to draw with: cfg's fixed theme, or with theme_auto: North Woods
 * when sun_state is exactly "below_horizon", else Riso Paper (also for NULL,
 * "", "unavailable", "above_horizon"). NULL cfg -> Riso Paper.
 */
key_theme_id_t deck_theme_for_sun(const deck_config_t *cfg, const char *sun_state);

/*
 * The config-file word for kind ("sensor", "light", "status", ...), or "none"
 * for KEY_NONE and for values that are not a known kind.
 */
const char *key_kind_name(key_kind_t kind);

/*
 * The kind for a config-file word ("sensor", "light", ...). Returns KEY_NONE
 * for "none", NULL and for names that are not a known kind.
 */
key_kind_t key_kind_from_name(const char *name);

/*
 * The first Home Assistant domain an entity id of this kind lives in
 * ("sensor", "light", "lock", "media_player", "switch", "scene", "binary_sensor",
 * "cover", "weather", "climate", ...), or "" for KEY_NONE and unknown kinds. Used for messages and defaults;
 * use key_kind_allows_entity to accept an entity id.
 */
const char *key_kind_domain(key_kind_t kind);

/* True if entity_id is "<domain>.<name>" with a non-empty name and a domain this kind accepts.
 * False for NULL, KEY_NONE and unknown kinds. */
bool key_kind_allows_entity(key_kind_t kind, const char *entity_id);

/*
 * Write the choices for a kind's domains: "a", "a or b", "a, b or c" or
 * "a, b, c or d". Always NUL-terminated when out != NULL and size > 0,
 * truncated to fit; "" for KEY_NONE and unknown kinds.
 */
void key_kind_domain_choices(key_kind_t kind, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* DECK_CONFIG_H */
