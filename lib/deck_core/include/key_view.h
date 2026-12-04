#ifndef KEY_VIEW_H
#define KEY_VIEW_H

#include <stdbool.h>
#include <stdint.h>

#include "deck_config.h"
#include "forecast.h"
#include "ha_api.h"
#include "key_face.h"
#include "key_image.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KEY_LABEL_MAX 40
#define KEY_CONFIRM_MS 3000
#define KEY_CONFIRM_BLINK_MS 400   /* the confirm look alternates filled / ring this often */

#define KEY_FLASH_MS          150
#define KEY_PENDING_LIGHT_MS  3000
#define KEY_PENDING_LOCK_MS   15000   /* Z-Wave locks and covers are slow */
#define KEY_CHART_MS          10000   /* how long the weather chart stays up */

/* Per-key live state: the last Home Assistant state, the press confirmation,
   the press flash and the pending look waiting for Home Assistant to confirm. */
typedef struct {
    bool have_state;            /* false until the first successful state fetch */
    ha_state_t state;
    uint32_t confirm_until_ms;  /* confirmation deadline; only meaningful while confirm_active */
    bool confirm_active;
    uint32_t flash_until_ms;    /* press flash deadline; only meaningful while flash_active */
    bool flash_active;
    uint32_t pending_until_ms;  /* pending look deadline; only meaningful while pending_active */
    bool pending_active;
    ha_state_t press_state;     /* the state when the pending press was made */
    char pending_word[16];      /* "ON...", "LOCKING...", ... */
    forecast_t forecast;        /* the last forecast shown on a weather key */
    bool chart_active;          /* the weather key shows the forecast chart */
    uint32_t chart_until_ms;    /* chart deadline; only meaningful while chart_active */
} key_runtime_t;

/* What one key shows. label may contain one '\n'. */
typedef struct {
    rgb_t bg;
    char label[KEY_LABEL_MAX];
} key_look_t;

/* What one key shows in the docs/design look (see key_view_face). */
#define KEY_VALUE_TEXT_MAX 16
typedef struct {
    key_face_kind_t kind;
    key_role_t role;
    bool active, unavailable, accent, icon_only;
    int icon;                          /* key_icon_t or KEY_FACE_NO_ICON */
    char label[KEY_LABEL_MAX];         /* "" = no label */
    char value[KEY_VALUE_TEXT_MAX];    /* VALUE only; "" = draw "--" */
    char unit[KEY_VALUE_TEXT_MAX];     /* VALUE only; "" = no unit */
    uint8_t chart_count;                          /* CHART only */
    int16_t chart_temp[FORECAST_HOURS];           /* CHART only: whole degrees */
    uint8_t chart_rain[FORECAST_HOURS];           /* CHART only: bar heights 0..100 % */
} key_face_look_t;                     /* plain data: safe to copy and memcmp (no pointers) */

/* What a key press asks Home Assistant to do; the entity is the key's entity_id. */
typedef struct {
    char domain[16];
    char service[32];
} key_action_t;

#define KEY_ACTION_NONE    0
#define KEY_ACTION_CALL    1
#define KEY_ACTION_CONFIRM 2   /* asks for a confirming second press (locked lock, or opening a garage/gate/door) */
#define KEY_ACTION_FORECAST 3  /* fetch the hourly forecast for this key's entity, then key_view_show_forecast */
#define KEY_ACTION_PAGE    4   /* open this key's page (the thermostat) */

/* True for the kinds whose look depends on a Home Assistant state. */
bool key_view_needs_state(const key_def_t *def);

/*
 * True when the album art should be drawn dimmed with the play icon: true
 * unless rt has a state and it is exactly "playing". True for NULL.
 */
bool key_view_art_dim(const key_runtime_t *rt);

/*
 * Fill *out with the look for def given the latest state. *out is zeroed first.
 * Does nothing if any argument is NULL.
 */
void key_view_look(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms, key_look_t *out);

/*
 * Fill *out with the docs/design look for def given the latest state: kind,
 * role, icon, label and value, from the same state logic key_view_look uses.
 * *out is zeroed first (and its icon is KEY_FACE_NO_ICON).
 * Does nothing if any argument is NULL.
 */
void key_view_face(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                   key_face_look_t *out);

/*
 * Fill *face from *look (pointers into look; "" label/value -> NULL). The
 * look must outlive the face. Does nothing if either argument is NULL.
 */
void key_face_from_look(const key_face_look_t *look, key_face_t *face);

/*
 * Decide what a press does. Returns 1 and fills *out (zeroed first) when Home
 * Assistant must be called, 0 when not (the look may still change, e.g. the
 * first press of a confirmation), and -1 if any argument is NULL.
 */
int key_view_press(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms, key_action_t *out);

/*
 * The one place that decides what a press does. state may be NULL (unknown);
 * *out is zeroed first.
 *
 * Light: light/toggle for any state. Lock: "unlocked" -> lock/lock;
 * "locked" -> KEY_ACTION_CONFIRM, or lock/unlock when confirmed; NULL or
 * any other state -> KEY_ACTION_NONE. Cover: "closed" -> KEY_ACTION_CONFIRM
 * for a garage, gate or door unless confirmed, else cover/open_cover; "open" ->
 * cover/close_cover; "opening" and "closing" -> cover/stop_cover; NULL or any
 * other state -> KEY_ACTION_NONE. Media keys: the same services as a press.
 * Switch: <entity domain>/toggle when the entity is allowed for the kind.
 * Run: scene and script turn_on, button and input_button press, else nothing.
 * KEY_NONE, sensors, status, weather and thermostat keys -> KEY_ACTION_NONE.
 *
 * Returns one of the KEY_ACTION_* values, or -1 when def or out is NULL.
 */
int key_view_action(const key_def_t *def, const ha_state_t *state, bool confirmed,
                    key_action_t *out);

/* The service call for the last press failed: drop the pending look (the flash, if any, stays). NULL-safe. */
void key_view_press_failed(key_runtime_t *rt);

/* Retire the press confirmation if its deadline has passed at now_ms.
 * Returns true only on the call that clears an active, expired confirmation. */
bool key_view_confirm_expired(key_runtime_t *rt, uint32_t now_ms);

/*
 * Retire whatever has run out at now_ms: flash, pending look, press
 * confirmation. Returns true if anything was cleared by this call (the key's
 * look may have changed). false for NULL.
 */
bool key_view_expire(key_runtime_t *rt, uint32_t now_ms);

/*
 * Show the forecast chart on a weather key for KEY_CHART_MS from now_ms.
 * Does nothing unless def is a weather key and f has at least one entry.
 * NULL-safe.
 */
void key_view_show_forecast(const key_def_t *def, key_runtime_t *rt, const forecast_t *f,
                            uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* KEY_VIEW_H */
