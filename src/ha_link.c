/*
 * T-019f: the firmware's Home Assistant WebSocket glue.
 *
 * One esp_websocket_client connection, one ha_session_t. Every protocol
 * decision (auth, subscribe, events, call results) is made by deck_core; this
 * file frames incoming messages, holds the mutex that guards the session, and
 * sends the messages the session hands back.
 *
 * Lock order: the client's own lock, then our link mutex, then the caller's
 * g_state_lock in the callbacks. No esp_websocket_client_* call is made while
 * the link mutex is held.
 */
#include "ha_link.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "esp_log.h"
#include "esp_websocket_client.h"

#include "deck_config.h"
#include "ha_session.h"

static const char *TAG = "ha_link";

#define HA_LINK_WS_PATH        "/api/websocket"
#define HA_LINK_BUFFER_SIZE    2048
#define HA_LINK_RX_MAX         (16 * 1024)
#define HA_LINK_REPLY_MAX      2048
#define HA_LINK_CALL_MAX       1024
#define HA_LINK_SEND_MS        1000
#define HA_LINK_RECONNECT_MS   2000
#define HA_LINK_NETWORK_MS     5000
#define HA_LINK_PING_SEC       10
#define HA_LINK_TASK_STACK     8192

/* WebSocket opcodes we assemble; ping, pong and close are the library's job. */
#define HA_LINK_OP_CONTINUATION 0x0
#define HA_LINK_OP_TEXT         0x1

static ha_session_t s_session;
static SemaphoreHandle_t s_lock;
static esp_websocket_client_handle_t s_client;

static char s_token[CFG_TOKEN_MAX];
static char s_uri[CFG_URL_MAX + sizeof HA_LINK_WS_PATH];

static ha_link_states_cb s_on_state;
static ha_link_result_cb s_on_result;

static bool s_started;
static bool s_running;      /* the client's task is running */
static bool s_connected;    /* the transport is connected */
static bool s_auth_stop;    /* the token was rejected: stop once, stay down */
static bool s_auth_stopped;
static bool s_restart;      /* the subscribe failed: drop and reconnect */

static char s_auth_error[64];

/* One text message assembled from the DATA events of a split frame. */
static char s_rx[HA_LINK_RX_MAX];
static size_t s_rx_len;
static bool s_rx_overflow;

/* The session's reply to the message being handled; only the event handler uses it. */
static char s_reply[HA_LINK_REPLY_MAX];

/* ha_link_call's message; only ha_task calls it. */
static char s_call[HA_LINK_CALL_MAX];

/* Send text on the client. Returns 0 when sent, -1 on any failure. */
static int send_text(esp_websocket_client_handle_t client, const char *text, int len)
{
    TickType_t timeout = pdMS_TO_TICKS(HA_LINK_SEND_MS);

    if (client == NULL || timeout == 0) {
        return -1;
    }
    return esp_websocket_client_send_text(client, text, len, timeout) < 0 ? -1 : 0;
}

/* Run the session on one complete message, report what it found, send its reply. */
static void handle_message(size_t len)
{
    ha_session_out_t res;
    bool send;
    uint8_t subscribed = 0;
    int rc;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    rc = ha_session_on_message(&s_session, s_token, s_rx, len, s_reply, sizeof s_reply, &res);
    if (rc == 0) {
        subscribed = (uint8_t)s_session.count;
        if (res.states_changed && s_on_state != NULL) {
            for (size_t i = 0; i < s_session.count; i++) {
                if (s_session.touched[i]) {
                    s_on_state(s_session.entity_ids[i], &s_session.states[i]);
                }
            }
        }
        if (res.call_done && s_on_result != NULL) {
            s_on_result(res.call_key, res.call_ok, res.call_sent_ms, res.error);
        }
        if (res.auth_failed) {
            s_auth_stop = true;
            snprintf(s_auth_error, sizeof s_auth_error, "%s", res.error);
        }
        if (res.disconnect) {
            s_restart = true;
        }
    }
    send = res.send;
    xSemaphoreGive(s_lock);

    if (rc < 0) {
        ESP_LOGW(TAG, "ws: ignoring a message the session could not read");
        return;
    }
    if (res.went_live) {
        ESP_LOGI(TAG, "ws: subscribed %u", (unsigned)subscribed);
    }
    if (send && send_text(s_client, s_reply, (int)strlen(s_reply)) != 0) {
        ESP_LOGW(TAG, "ws: sending a reply failed");
    }
}

/* Collect one frame of a text message; handle it when it is complete. */
static void handle_data(const esp_websocket_event_data_t *data)
{
    int offset = data->payload_offset;
    int len = data->data_len;
    int payload_len = data->payload_len;

    if (data->op_code != HA_LINK_OP_TEXT && data->op_code != HA_LINK_OP_CONTINUATION) {
        return;
    }
    /* A message starts with a text frame; continuation frames restart payload_offset at 0 too. */
    if (data->op_code == HA_LINK_OP_TEXT && offset == 0) {
        s_rx_len = 0;
        s_rx_overflow = false;
    }
    if (!s_rx_overflow) {
        if (len <= 0) {
            /* Nothing to copy for this frame. */
        } else if ((size_t)len > sizeof s_rx - s_rx_len) {
            s_rx_overflow = true;
            ESP_LOGW(TAG, "ws: message of %d bytes dropped (buffer is %u bytes)", payload_len,
                     (unsigned)sizeof s_rx);
        } else {
            memcpy(s_rx + s_rx_len, data->data_ptr, (size_t)len);
            s_rx_len += (size_t)len;
        }
    }
    if (!data->fin || offset + len < payload_len) {
        return;
    }
    if (!s_rx_overflow) {
        handle_message(s_rx_len);
    }
    s_rx_len = 0;
    s_rx_overflow = false;
}

static void handle_connected(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_connected = true;
    ha_session_connected(&s_session);
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "ws: connected");
}

static void handle_disconnected(void)
{
    bool was_connected;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    was_connected = s_connected;
    s_connected = false;
    xSemaphoreGive(s_lock);

    if (was_connected) {
        ESP_LOGW(TAG, "ws: disconnected");
    }
}

/* Runs on the client's task, with the client's lock held. */
static void websocket_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id,
                                    void *event_data)
{
    (void)arg;
    (void)event_base;

    switch (event_id) {
    case WEBSOCKET_EVENT_CONNECTED:
        handle_connected();
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
    case WEBSOCKET_EVENT_ERROR:
        handle_disconnected();
        break;
    case WEBSOCKET_EVENT_DATA:
        if (event_data != NULL) {
            handle_data(event_data);
        }
        break;
    default:
        break;
    }
}

/* Build ws://host[:port]/api/websocket from the configured http:// URL. */
static int build_uri(const char *ha_url)
{
    size_t len = strlen(ha_url);
    int written;

    if (len == 0) {
        return -1;
    }
    if (ha_url[len - 1] == '/') {
        len--;
    }
    if (len >= sizeof s_uri) {
        return -1;
    }
    /* Caller checked the "http://" prefix: swap it for "ws://". */
    written = snprintf(s_uri, sizeof s_uri, "ws://%.*s%s", (int)len - 7, ha_url + 7, HA_LINK_WS_PATH);
    if (written < 0 || (size_t)written >= sizeof s_uri) {
        return -1;
    }
    return 0;
}

/* Copy the token the session needs for the auth reply. */
static int copy_token(const char *token)
{
    int written = snprintf(s_token, sizeof s_token, "%s", token);

    return (written >= 0 && (size_t)written < sizeof s_token) ? 0 : -1;
}

/* Stop the client's task. Never called from the event handler. */
static void stop_client(esp_websocket_client_handle_t client)
{
    esp_err_t err = esp_websocket_client_stop(client);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ws: stopping the client failed: %s", esp_err_to_name(err));
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_running = false;
    s_connected = false;
    xSemaphoreGive(s_lock);
}

/* Start the client's task again after a stop. */
static bool start_client(esp_websocket_client_handle_t client)
{
    esp_err_t err = esp_websocket_client_start(client);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ws: restarting the client failed: %s", esp_err_to_name(err));
        return false;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_running = true;
    xSemaphoreGive(s_lock);
    return true;
}

int ha_link_start(const char *ha_url, const char *token, const char *const *entity_ids,
                  size_t count, ha_link_states_cb on_state, ha_link_result_cb on_result)
{
    esp_websocket_client_config_t config = {0};
    esp_err_t err;

    if (ha_url == NULL || token == NULL || entity_ids == NULL || count == 0) {
        return -1;
    }
    if (s_started) {
        ESP_LOGW(TAG, "ws: the link is already started");
        return -1;
    }
    if (strncmp(ha_url, "https://", 8) == 0) {
        return -3;
    }
    if (strncmp(ha_url, "http://", 7) != 0) {
        ESP_LOGE(TAG, "ws: ha_url must start with http://");
        return -1;
    }
    if (build_uri(ha_url) != 0) {
        ESP_LOGE(TAG, "ws: the Home Assistant URL is too long");
        return -1;
    }
    if (copy_token(token) != 0) {
        ESP_LOGE(TAG, "ws: ha_token is too long");
        return -1;
    }
    if (ha_session_init(&s_session, entity_ids, count) != 0) {
        ESP_LOGE(TAG, "ws: the entity list for the link is invalid");
        return -1;
    }

    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            ESP_LOGE(TAG, "ws: creating the link mutex failed");
            return -1;
        }
    }

    s_on_state = on_state;
    s_on_result = on_result;
    s_connected = false;
    s_auth_stop = false;
    s_auth_stopped = false;
    s_restart = false;
    s_rx_len = 0;
    s_rx_overflow = false;

    config.uri = s_uri;
    config.buffer_size = HA_LINK_BUFFER_SIZE;
    config.reconnect_timeout_ms = HA_LINK_RECONNECT_MS;
    config.network_timeout_ms = HA_LINK_NETWORK_MS;
    config.ping_interval_sec = HA_LINK_PING_SEC;
    config.task_stack = HA_LINK_TASK_STACK;
    config.enable_close_reconnect = true;   /* also reconnect after HA closes cleanly (e.g. a restart) */

    s_client = esp_websocket_client_init(&config);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "ws: creating the client failed");
        return -1;
    }

    err = esp_websocket_register_events(s_client, WEBSOCKET_EVENT_ANY, websocket_event_handler,
                                        NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ws: registering the events failed: %s", esp_err_to_name(err));
        esp_websocket_client_destroy(s_client);
        s_client = NULL;
        return -1;
    }

    err = esp_websocket_client_start(s_client);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ws: starting the client failed: %s", esp_err_to_name(err));
        esp_websocket_client_destroy(s_client);
        s_client = NULL;
        return -1;
    }

    s_started = true;
    s_running = true;
    return 0;
}

bool ha_link_live(void)
{
    bool live;

    if (s_lock == NULL) {
        return false;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    live = s_connected && ha_session_live(&s_session);
    xSemaphoreGive(s_lock);
    return live;
}

int ha_link_call(uint8_t key, const char *domain, const char *service, const char *entity_id,
                 uint32_t pressed_ms)
{
    esp_websocket_client_handle_t client;
    int len = -1;

    if (s_lock == NULL || domain == NULL || service == NULL || entity_id == NULL) {
        return -1;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    client = s_client;
    if (s_connected && ha_session_live(&s_session)) {
        len = ha_session_call(&s_session, key, domain, service, entity_id, pressed_ms, s_call,
                              sizeof s_call);
    }
    xSemaphoreGive(s_lock);

    if (len < 0) {
        return -1;
    }
    return send_text(client, s_call, len);
}

void ha_link_service(void)
{
    esp_websocket_client_handle_t client;
    bool running;
    bool auth_stop;
    bool restart;
    char error[sizeof s_auth_error];

    if (s_lock == NULL) {
        return;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    client = s_client;
    running = s_running;
    auth_stop = s_auth_stop && !s_auth_stopped;
    if (auth_stop) {
        s_auth_stopped = true;
        snprintf(error, sizeof error, "%s", s_auth_error);
    }
    restart = s_restart;
    s_restart = false;
    xSemaphoreGive(s_lock);

    if (client == NULL || !running) {
        return;
    }

    if (auth_stop) {
        stop_client(client);
        ESP_LOGW(TAG, "Home Assistant rejected the token (WebSocket): %s",
                 error[0] != '\0' ? error : "unknown");
        return;
    }

    if (restart) {
        stop_client(client);
        (void)start_client(client);
    }
}
