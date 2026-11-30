#ifndef KEY_VIEW_H
#define KEY_VIEW_H

#include <stdbool.h>
#include <stdint.h>

#include "deck_config.h"
#include "ha_api.h"
#include "key_image.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KEY_LABEL_MAX 40
#define KEY_CONFIRM_MS 3000

/* Per-key live state: the last Home Assistant state and the unlock confirmation. */
typedef struct {
    bool have_state;            /* false until the first successful state fetch */
    ha_state_t state;
    uint32_t confirm_until_ms;  /* unlock confirmation deadline; only meaningful while confirm_active */
    bool confirm_active;
} key_runtime_t;

/* What one key shows. label may contain one '\n'. */
typedef struct {
    rgb_t bg;
    char label[KEY_LABEL_MAX];
} key_look_t;

/* What a key press asks Home Assistant to do; the entity is the key's entity_id. */
typedef struct {
    char domain[16];
    char service[32];
} key_action_t;

/* True for the kinds whose look depends on a Home Assistant state. */
bool key_view_needs_state(const key_def_t *def);

/*
 * Fill *out with the look for def given the latest state. *out is zeroed first.
 * Does nothing if any argument is NULL.
 */
void key_view_look(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms, key_look_t *out);

/*
 * Decide what a press does. Returns 1 and fills *out (zeroed first) when Home
 * Assistant must be called, 0 when not (the look may still change, e.g. the
 * first press of an unlock confirmation), and -1 if any argument is NULL.
 */
int key_view_press(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms, key_action_t *out);

/*
 * Retire the unlock confirmation if its deadline has passed at now_ms.
 * Returns true only on the call that clears an active, expired confirmation.
 */
bool key_view_confirm_expired(key_runtime_t *rt, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* KEY_VIEW_H */
