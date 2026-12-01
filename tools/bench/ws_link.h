#ifndef WS_LINK_H
#define WS_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ha_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The bench's one Home Assistant WebSocket link, shared by ws_probe and
 * ha_bench. Single-threaded: it owns the single connection kept by ws_client
 * and is driven from one loop with wsl_step.
 */

typedef struct {
    void (*on_line)(void *ctx, const char *line);   /* status lines, exact texts below */
    void (*on_state)(void *ctx, const char *entity_id, const ha_state_t *state);
    void (*on_result)(void *ctx, int id, bool success, const char *error);
    void (*on_pong)(void *ctx);
    void *ctx;
} wsl_callbacks_t;              /* any callback may be NULL */

typedef enum { WSL_OFFLINE, WSL_LIVE, WSL_AUTH_FAILED } wsl_status_t;

/*
 * Copies url, token and the entity list (unique ids, caller's order; max
 * SD_KEY_COUNT). The first connect attempt happens on the first wsl_step.
 *
 * Returns 0 on success, -1 for bad arguments, or -3 for an https URL (not
 * supported here). cb may be NULL.
 */
int wsl_start(const char *ha_url, const char *token, const char *const *entity_ids, size_t count,
              const wsl_callbacks_t *cb);

/*
 * Do one round of work at monotonic time now_ms, waiting up to wait_ms for
 * incoming messages (a connect attempt to an unreachable host may block
 * longer). Lines are reported through on_line:
 *   "connected", "auth failed: <message>", "disconnected: <reason>",
 *   "subscribed <n>", "disconnected: subscribe failed: <error>",
 *   "reconnecting in <ms> ms".
 * Retries use a backoff of 1000, 2000, 4000, ... capped at 30000 ms.
 *
 * Returns the status after the round.
 */
wsl_status_t wsl_step(int64_t now_ms, int wait_ms);

/* True only while connected and subscribed. */
bool wsl_live(void);

/*
 * Send one service call. Only while WSL_LIVE. Returns the message id (>0), or
 * -1 when not live or when sending failed (a send failure also disconnects
 * the link and schedules a retry).
 */
int wsl_call(const char *domain, const char *service, const char *entity_id);

/* Send one ping. Only while WSL_LIVE. Returns the message id (>0) or -1. */
int wsl_ping(void);

/* Close the connection and forget everything (safe to call any time). */
void wsl_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* WS_LINK_H */
