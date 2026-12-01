/*
 * T-019e: the bench's shared Home Assistant WebSocket link.
 *
 * One plain-TCP connection, driven from one loop. ws_client does the framing
 * and login; deck_core does the message work (ha_ws). Everything here is
 * single-threaded and non-blocking apart from wsc_connect and short sleeps.
 */
#include "ws_link.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "deck_config.h"
#include "ha_ws.h"
#include "streamdeck.h"
#include "ws_client.h"

#define WSL_MESSAGE_MAX  8192
#define WSL_LINE_MAX     256
#define WSL_BACKOFF_MIN  1000
#define WSL_BACKOFF_MAX  30000

typedef struct {
    char entity_id[CFG_ENTITY_MAX];
    ha_state_t state;
    bool touched;
} link_slot_t;

typedef struct {
    bool started;
    wsl_status_t status;
    bool connected;         /* the socket is up and logged in */
    char url[CFG_URL_MAX];
    char token[CFG_TOKEN_MAX];
    const char *ids[SD_KEY_COUNT];   /* point at slots[].entity_id */
    link_slot_t slots[SD_KEY_COUNT];
    size_t count;
    wsl_callbacks_t cb;
    int subscribe_id;
    int backoff;
    int64_t retry_at_ms;
} link_t;

static link_t g_link;

static int64_t clock_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000 + (int64_t)ts.tv_nsec / 1000000;
}

static void sleep_ms(int ms)
{
    struct timespec req;
    struct timespec rem;

    if (ms <= 0) {
        return;
    }
    req.tv_sec = ms / 1000;
    req.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&req, &rem) != 0 && errno == EINTR) {
        req = rem;
    }
}

static void emit_line(const char *format, ...)
{
    char text[WSL_LINE_MAX];
    va_list args;

    if (g_link.cb.on_line == NULL) {
        return;
    }

    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    g_link.cb.on_line(g_link.cb.ctx, text);
}

/* True for the given entity, marking it touched so on_state is called for it. */
static ha_state_t *slot_lookup(void *ctx, const char *entity_id)
{
    (void)ctx;

    for (size_t i = 0; i < g_link.count; i++) {
        if (strcmp(g_link.slots[i].entity_id, entity_id) == 0) {
            g_link.slots[i].touched = true;
            return &g_link.slots[i].state;
        }
    }
    return NULL;
}

/* Apply one event to the link's own state table, then report each touched entity in list order. */
static void handle_event(const char *json, size_t len)
{
    for (size_t i = 0; i < g_link.count; i++) {
        g_link.slots[i].touched = false;
    }

    if (ha_ws_apply_event(json, len, slot_lookup, NULL) < 0) {
        return;
    }

    for (size_t i = 0; i < g_link.count; i++) {
        if (!g_link.slots[i].touched) {
            continue;
        }
        if (g_link.cb.on_state != NULL) {
            g_link.cb.on_state(g_link.cb.ctx, g_link.slots[i].entity_id, &g_link.slots[i].state);
        }
    }
}

/* Drop the connection's state but keep the configuration. */
static void clear_connection(void)
{
    wsc_close();
    g_link.connected = false;
    g_link.status = WSL_OFFLINE;
    g_link.subscribe_id = 0;
}

/* Announce the next retry and remember when it is due, doubling the backoff. */
static void schedule_retry(void)
{
    emit_line("reconnecting in %d ms", g_link.backoff);
    g_link.retry_at_ms = clock_ms() + g_link.backoff;
    g_link.backoff = g_link.backoff >= WSL_BACKOFF_MAX / 2 ? WSL_BACKOFF_MAX : g_link.backoff * 2;
}

static void handle_message(const char *message, size_t len)
{
    ha_ws_msg_t msg;

    if (ha_ws_parse(message, len, &msg) != 0) {
        return;
    }

    switch (msg.type) {
    case HA_WS_PONG:
        if (g_link.cb.on_pong != NULL) {
            g_link.cb.on_pong(g_link.cb.ctx);
        }
        break;
    case HA_WS_EVENT:
        handle_event(message, len);
        break;
    case HA_WS_RESULT:
        if (g_link.status != WSL_LIVE && msg.id == g_link.subscribe_id) {
            if (!msg.success) {
                emit_line("disconnected: subscribe failed: %s",
                          msg.error[0] != '\0' ? msg.error : "unknown");
                clear_connection();
                schedule_retry();
            } else {
                g_link.status = WSL_LIVE;
                emit_line("subscribed %zu", g_link.count);
            }
        } else if (g_link.cb.on_result != NULL) {
            g_link.cb.on_result(g_link.cb.ctx, msg.id, msg.success, msg.error);
        }
        break;
    default:
        break;
    }
}

/* Read and handle messages until the wait runs out, the socket breaks, or the link disconnects. */
static wsl_status_t service_connected(int wait_ms)
{
    int timeout = wait_ms;

    for (;;) {
        char message[WSL_MESSAGE_MAX];
        char err[128];
        size_t len = 0;

        int rc = wsc_read(message, sizeof message, &len, timeout, err, sizeof err);
        if (rc < 0) {
            emit_line("disconnected: %s", err[0] != '\0' ? err : "closed");
            clear_connection();
            schedule_retry();
            return g_link.status;
        }
        if (rc == 0) {
            return g_link.status;
        }

        handle_message(message, len);
        if (!g_link.connected) {
            return g_link.status;
        }
        timeout = 0;
    }
}

int wsl_start(const char *ha_url, const char *token, const char *const *entity_ids, size_t count,
              const wsl_callbacks_t *cb)
{
    if (ha_url == NULL || token == NULL || entity_ids == NULL || count == 0 ||
        count > SD_KEY_COUNT) {
        return -1;
    }
    if (strncmp(ha_url, "https://", 8) == 0) {
        return -3;
    }

    size_t url_len = strlen(ha_url);
    size_t token_len = strlen(token);
    if (url_len == 0 || url_len >= sizeof g_link.url || token_len == 0 ||
        token_len >= sizeof g_link.token) {
        return -1;
    }

    wsl_stop();

    memcpy(g_link.url, ha_url, url_len + 1);
    memcpy(g_link.token, token, token_len + 1);
    if (cb != NULL) {
        g_link.cb = *cb;
    }

    for (size_t i = 0; i < count; i++) {
        const char *id = entity_ids[i];

        if (id == NULL || !ha_valid_entity_id(id) || strlen(id) >= CFG_ENTITY_MAX) {
            wsl_stop();
            return -1;
        }

        bool seen = false;
        for (size_t j = 0; j < g_link.count; j++) {
            if (strcmp(g_link.slots[j].entity_id, id) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }

        memcpy(g_link.slots[g_link.count].entity_id, id, strlen(id) + 1);
        memset(&g_link.slots[g_link.count].state, 0, sizeof g_link.slots[g_link.count].state);
        g_link.slots[g_link.count].touched = false;
        g_link.ids[g_link.count] = g_link.slots[g_link.count].entity_id;
        g_link.count++;
    }

    g_link.status = WSL_OFFLINE;
    g_link.connected = false;
    g_link.subscribe_id = 0;
    g_link.backoff = WSL_BACKOFF_MIN;
    g_link.retry_at_ms = 0;
    g_link.started = true;
    return 0;
}

wsl_status_t wsl_step(int64_t now_ms, int wait_ms)
{
    if (!g_link.started) {
        return WSL_OFFLINE;
    }
    if (wait_ms < 0) {
        wait_ms = 0;
    }
    if (g_link.status == WSL_AUTH_FAILED) {
        sleep_ms(wait_ms);
        return g_link.status;
    }
    if (g_link.connected) {
        return service_connected(wait_ms);
    }

    int64_t remaining = g_link.retry_at_ms - now_ms;
    if (remaining > 0) {
        sleep_ms((int)(remaining < (int64_t)wait_ms ? remaining : (int64_t)wait_ms));
        return g_link.status;
    }

    char err[128];
    int rc = wsc_connect(g_link.url, g_link.token, err, sizeof err);

    if (rc == 0) {
        emit_line("connected");
        g_link.connected = true;
        g_link.backoff = WSL_BACKOFF_MIN;

        int id = wsc_subscribe(g_link.ids, g_link.count);
        if (id < 0) {
            emit_line("disconnected: cannot send subscribe");
            clear_connection();
            schedule_retry();
            return g_link.status;
        }
        g_link.subscribe_id = id;
        return g_link.status;
    }

    if (rc == -2) {
        emit_line("auth failed: %s", err[0] != '\0' ? err : "unknown");
        clear_connection();
        g_link.status = WSL_AUTH_FAILED;
        return g_link.status;
    }

    emit_line("disconnected: %s", err[0] != '\0' ? err : "closed");
    clear_connection();
    schedule_retry();
    return g_link.status;
}

bool wsl_live(void)
{
    return g_link.status == WSL_LIVE;
}

int wsl_call(const char *domain, const char *service, const char *entity_id)
{
    if (g_link.status != WSL_LIVE || domain == NULL || service == NULL || entity_id == NULL) {
        return -1;
    }

    int id = wsc_call(domain, service, entity_id);
    if (id < 0) {
        emit_line("disconnected: cannot send call");
        clear_connection();
        schedule_retry();
        return -1;
    }
    return id;
}

int wsl_ping(void)
{
    if (g_link.status != WSL_LIVE) {
        return -1;
    }

    int id = wsc_ping();
    if (id < 0) {
        emit_line("disconnected: cannot send ping");
        clear_connection();
        schedule_retry();
        return -1;
    }
    return id;
}

void wsl_stop(void)
{
    wsc_close();
    memset(&g_link, 0, sizeof g_link);
}
