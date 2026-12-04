#ifndef CLIMATE_PAGE_H
#define CLIMATE_PAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "ha_api.h"
#include "key_view.h"

#ifdef __cplusplus
extern "C" {
#endif

/* T-048: the thermostat page: 15 keys, 0..14, row by row from the top left. */
#define CLIMATE_PAGE_KEYS      15
#define CLIMATE_SEND_DELAY_MS  1200     /* temperature sent this long after the last +/- */
#define CLIMATE_HOLD_MS        10000    /* a sent value / mode / fan / preset shows until HA agrees, at most this long */
#define CLIMATE_PAGE_IDLE_MS   60000

/* climate_page_press / climate_page_tick results. */
#define CP_NONE  0
#define CP_SEND  1                      /* out holds a command to send now */
#define CP_CLOSE 2                      /* leave the page (may be combined with CP_SEND) */

#define CLIMATE_ENTITY_MAX CFG_ENTITY_MAX   /* same as a key's entity id: never cut */

/* A Home Assistant service call the page asks for; the domain is always "climate". */
typedef struct {
    char service[24];
    char body[192];
} climate_cmd_t;

/*
 * The page's own state: the last climate state from HA, the debounced
 * temperature send, the optimistic values waiting for HA to agree, and the
 * touch that keeps the page open. Plain data, no heap; zero it or call
 * climate_page_open before use.
 */
typedef struct {
    char entity_id[CLIMATE_ENTITY_MAX];
    ha_climate_t state;
    bool have_state;                /* false until the first climate_page_update */
    uint32_t last_touch_ms;         /* the idle timer runs from the last press */
    bool selected_cool;             /* auto: whether +/- changes the high (cool) setpoint */

    bool temp_waiting;              /* a temperature change waits for the debounce */
    uint32_t send_at_ms;
    bool pending_auto;              /* the waiting change is for both auto setpoints */
    int pending_target_x10;
    int pending_low_x10;
    int pending_high_x10;

    bool target_held;               /* optimistic values, shown until HA agrees or the deadline */
    int held_target_x10;
    uint32_t target_hold_until_ms;
    bool low_held;
    int held_low_x10;
    uint32_t low_hold_until_ms;
    bool high_held;
    int held_high_x10;
    uint32_t high_hold_until_ms;
    bool mode_held;
    char held_mode[16];
    uint32_t mode_hold_until_ms;
    bool fan_held;
    char held_fan[CLIMATE_NAME_MAX];
    uint32_t fan_hold_until_ms;
    bool preset_held;
    char held_preset[CLIMATE_NAME_MAX];
    uint32_t preset_hold_until_ms;
} climate_page_t;

/* Start a page for entity_id with the idle timer running from now_ms. NULL-safe. */
void climate_page_open(climate_page_t *p, const char *entity_id, uint32_t now_ms);

/* Take a new climate state from HA; matching optimistic values stop being held. NULL-safe. */
void climate_page_update(climate_page_t *p, const ha_climate_t *c, uint32_t now_ms);

/*
 * Press key (0..14) at now_ms. Fills *out when the result has CP_SEND. A key
 * outside 0..14, or p NULL, returns CP_NONE. Every valid key press counts as a
 * touch for the idle timer.
 */
int climate_page_press(climate_page_t *p, int key, uint32_t now_ms, climate_cmd_t *out);

/*
 * Retire the debounced send and the idle timer at now_ms. Fills *out when the
 * result has CP_SEND. Returns CP_NONE, CP_SEND, CP_CLOSE, or CP_SEND | CP_CLOSE.
 */
int climate_page_tick(climate_page_t *p, uint32_t now_ms, climate_cmd_t *out);

/* Fill out[0..14] with what the page shows at now_ms. NULL-safe. */
void climate_page_faces(const climate_page_t *p, uint32_t now_ms,
                        key_face_look_t out[CLIMATE_PAGE_KEYS]);

#ifdef __cplusplus
}
#endif

#endif /* CLIMATE_PAGE_H */
