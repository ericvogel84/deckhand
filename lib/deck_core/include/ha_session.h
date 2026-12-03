#ifndef HA_SESSION_H
#define HA_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "deck_config.h"
#include "ha_api.h"
#include "streamdeck.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HA_SESSION_MAX_ENTITIES (SD_KEY_COUNT + 1)   /* keys plus sun.sun (T-031b) */
#define HA_SESSION_MAX_CALLS    8

typedef enum {
    HA_SESSION_CONNECTING,
    HA_SESSION_LIVE,
    HA_SESSION_AUTH_FAILED
} ha_session_phase_t;

typedef struct {
    bool active;
    int id;
    uint8_t key;
    uint32_t sent_ms;
} ha_session_call_t;

typedef struct {
    ha_session_phase_t phase;
    int next_id;                                   /* next message id on this connection (starts at 1) */
    int subscribe_id;
    size_t count;                                  /* unique entities */
    char entity_ids[HA_SESSION_MAX_ENTITIES][CFG_ENTITY_MAX];
    ha_state_t states[HA_SESSION_MAX_ENTITIES];    /* latest state per entity; kept across reconnects */
    bool touched[HA_SESSION_MAX_ENTITIES];         /* entities changed by the last message */
    ha_session_call_t calls[HA_SESSION_MAX_CALLS]; /* presses waiting for their result */
} ha_session_t;

typedef struct {
    bool send;            /* out holds a message to send now (NUL-terminated) */
    bool went_live;       /* this message confirmed the subscription */
    bool auth_failed;     /* HA rejected the token: stop reconnecting */
    bool disconnect;      /* subscribe failed: drop this connection and retry later */
    bool states_changed;  /* at least one touched[] is true */
    bool call_done;       /* a press result arrived: call_key, call_ok, call_sent_ms */
    bool call_ok;
    uint8_t call_key;
    uint32_t call_sent_ms;
    char error[64];       /* auth_invalid message / subscribe or call error message; "" otherwise */
} ha_session_out_t;

/* Copy the entity list (duplicates removed, first-seen order), clear states (all fields zero / ""),
   phase CONNECTING. 0, or -1 for NULL args, count 0, an invalid id, or more than MAX_ENTITIES unique ids. */
int ha_session_init(ha_session_t *s, const char *const *entity_ids, size_t count);

/* A new transport connection opened: next_id = 1, subscribe_id = 0, pending calls cleared, phase CONNECTING.
   States are kept. AUTH_FAILED stays AUTH_FAILED. */
void ha_session_connected(ha_session_t *s);

/* Handle one complete text message (len bytes, need not be NUL-terminated). *res is fully reset first.
   - auth_required -> out = auth message (token), send.
   - auth_ok -> out = subscribe message (id = next_id++, remember subscribe_id, all entities in order), send.
   - auth_invalid -> phase AUTH_FAILED, auth_failed, error = HA's message.
   - result with subscribe_id while not live -> success: phase LIVE, went_live; failure: disconnect, error.
   - result matching a pending call -> call_done/call_ok/call_key/call_sent_ms (+ error on failure); the call is
     forgotten (reported once).
   - any other result id, pong, other types -> nothing.
   - event -> clear touched[], ha_ws_apply_event on states (lookup marks touched), states_changed if any touched.
   - In AUTH_FAILED every message is ignored (returns 0, nothing set).
   Returns 0, or -1 for NULL s/json/token/out/res, unparsable JSON, or a reply that does not fit in out_size
   (then send stays false). */
int ha_session_on_message(ha_session_t *s, const char *token, const char *json, size_t len,
                          char *out, size_t out_size, ha_session_out_t *res);

/* Only while LIVE: build a call_service message with id = next_id++ into out, remember (id, key, now_ms).
   When all MAX_CALLS slots are busy, overwrite the oldest (smallest id). Returns the message length, or -1
   (not live, bad args, does not fit). */
int ha_session_call(ha_session_t *s, uint8_t key, const char *domain, const char *service,
                    const char *entity_id, uint32_t now_ms, char *out, size_t out_size);

bool ha_session_live(const ha_session_t *s);
bool ha_session_auth_failed(const ha_session_t *s);

#ifdef __cplusplus
}
#endif

#endif /* HA_SESSION_H */
