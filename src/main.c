/*
 * T-011: ESP32-S3 firmware glue. Boots, powers the USB-A host port, drives
 * the Stream Deck through deck_usb, joins Wi-Fi, polls Home Assistant through
 * ha_client, and runs the key loop built on the deck_core modules.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "board_otg.h"
#include "climate_page.h"
#include "deck_config.h"
#include "deck_core.h"
#include "deck_draw.h"
#include "deck_usb.h"
#include "forecast.h"
#include "ha_client.h"
#include "ha_link.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_view.h"
#include "net_wifi.h"
#include "press_timing.h"
#include "settings_plan.h"
#include "settings_store.h"
#include "setup_mode.h"
#include "streamdeck.h"
#include "web_server.h"

/* The board's host port is limited to 500 mA; the deck asks for up to 500 mA. */
#define APP_BRIGHTNESS         50
#define APP_RETRY_DELAY_MS     2000
#define APP_KEY_WAIT_TICKS     pdMS_TO_TICKS(25)

#define APP_POLL_MS            2000
#define APP_REPOLL_MS          400
#define APP_WIFI_RETRY_MS      1000
/* The thermostat page re-reads its climate state this often (T-049). */
#define APP_CLIMATE_POLL_MS    5000
/* After a page command, re-read the state about this long later. */
#define APP_CLIMATE_REPOST_MS  1500
/* ha_link_service() must run at least this often; it caps the HA task's wait. */
#define APP_SERVICE_MS         250

/* How long a press keeps waiting for a redraw before its timestamp is dropped. */
#define APP_REDRAW_WAIT_MS     10000

/* Followed for the Automatic theme (T-031b). */
#define APP_SUN_ENTITY "sun.sun"

#define HA_TASK_STACK          8192
#define HA_TASK_PRIORITY       5
#define HA_QUEUE_LENGTH        8

static const char *TAG = "deckhand";

/* Settings file baked into the firmware until M3. */
extern const char deckhand_conf_text[];

/* ~41 KB of scratch; keep it off the stack. */
static sd_draw_buf_t g_draw_buf;

/* The look every key is drawn in, from the theme setting (T-027). */
static const key_theme_t *g_theme;

/* Latest sun state for the Automatic theme; "" = not known yet (T-031b). */
static char g_sun_state[HA_STATE_MAX];

static deck_config_t g_config;

/* Setup mode (T-023b): the access point's identity and what the keys show. */
static bool g_setup_mode;
static char g_setup_ssid[SETUP_SSID_MAX];
static char g_setup_password[SETUP_PASSWORD_LEN + 1];
static char g_setup_keys[SD_KEY_COUNT][SETUP_KEY_TEXT_MAX];

/* Settings read from NVS; kept off app_main's small stack. */
static char g_saved_text[CFG_TEXT_MAX];
static deck_config_t g_saved_config;

/* Live key state shared by the deck loop and the HA task. Guarded by g_state_lock. */
static key_runtime_t g_runtime[SD_KEY_COUNT];
static SemaphoreHandle_t g_state_lock;

/* The thermostat page (T-049): one page at a time, guarded by g_state_lock. */
static climate_page_t g_page;
static bool g_page_open;
static uint8_t g_page_key;

typedef enum {
    PRESS_ITEM_PRESS,
    PRESS_ITEM_FORECAST,
    PRESS_ITEM_CLIMATE_FETCH,
    PRESS_ITEM_CLIMATE_COMMAND,
} press_item_type_t;

typedef struct {
    press_item_type_t type;
    uint8_t key;
    key_action_t action;
    uint32_t pressed_ms;
    char service[24];   /* PRESS_ITEM_CLIMATE_COMMAND only */
    char body[192];     /* PRESS_ITEM_CLIMATE_COMMAND only */
} press_item_t;

static QueueHandle_t g_press_queue;

/* Main task only: when each key was last pressed, so a redraw can be timed. */
static uint32_t g_press_redraw_ms[SD_KEY_COUNT];
static bool g_press_redraw_pending[SD_KEY_COUNT];

/* Main task only: whether the screen currently drawn is the thermostat page. */
static bool g_draw_page_open;

/* HA task only: per-key last logged failure, so a persistent problem is logged once. */
typedef struct {
    bool failed;
    char reason[64];
} fetch_status_t;

static fetch_status_t g_fetch_status[SD_KEY_COUNT];
static uint32_t g_next_poll_ms;
static bool g_token_rejected_logged;

/* HA task only: the thermostat page's next state read and failure logging. */
static uint32_t g_next_climate_ms;
static bool g_climate_failed_logged;
static bool g_climate_page_seen;
static bool g_forecast_heap_logged;   /* the first forecast fetch logged the heap before and after */

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void queue_climate_fetch(uint8_t key, uint32_t pressed_ms)
{
    press_item_t item;

    memset(&item, 0, sizeof item);
    item.type = PRESS_ITEM_CLIMATE_FETCH;
    item.key = key;
    item.pressed_ms = pressed_ms;
    if (xQueueSend(g_press_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "page: busy, climate fetch dropped");
    }
}

static void queue_climate_command(const climate_cmd_t *cmd, uint32_t pressed_ms)
{
    press_item_t item;

    memset(&item, 0, sizeof item);
    item.type = PRESS_ITEM_CLIMATE_COMMAND;
    item.pressed_ms = pressed_ms;
    snprintf(item.service, sizeof item.service, "%s", cmd->service);
    snprintf(item.body, sizeof item.body, "%s", cmd->body);
    if (xQueueSend(g_press_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "page: busy, climate command dropped");
    }
}

static int draw_face(uint8_t key, const key_face_t *face)
{
    int rc = sd_draw_face(&g_draw_buf, key, g_theme, face, deck_usb_write, NULL);

    if (rc != 0) {
        ESP_LOGE(TAG, "drawing key %u failed (%d)", (unsigned)key + 1, rc);
    }
    return rc;
}

static int configure_deck(void)
{
    uint8_t report[SD_FEATURE_REPORT_SIZE];

    int len = sd_build_reset_report(report, sizeof report);
    if (len != SD_FEATURE_REPORT_SIZE) {
        ESP_LOGE(TAG, "building the reset report failed (%d)", len);
        return -1;
    }
    if (deck_usb_send_feature(report, (size_t)len) != 0) {
        ESP_LOGE(TAG, "sending the reset report failed");
        return -1;
    }

    len = sd_build_brightness_report(APP_BRIGHTNESS, report, sizeof report);
    if (len != SD_FEATURE_REPORT_SIZE) {
        ESP_LOGE(TAG, "building the brightness report failed (%d)", len);
        return -1;
    }
    if (deck_usb_send_feature(report, (size_t)len) != 0) {
        ESP_LOGE(TAG, "sending the brightness report failed");
        return -1;
    }
    return 0;
}

/* Setup mode shows the network name, the password and the address on the keys. */
static int draw_setup_screen(void)
{
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        key_face_t face;

        memset(&face, 0, sizeof face);
        face.icon = KEY_FACE_NO_ICON;

        if (g_setup_keys[key][0] == '\0') {
            face.kind = KEY_FACE_EMPTY;
        } else {
            /* Keys 7 and 8 show the password half each. */
            bool password_key = key == 6 || key == 7;

            face.kind = KEY_FACE_TOGGLE;
            face.role = password_key ? KEY_ROLE_LIGHT : KEY_ROLE_NEUTRAL;
            face.active = password_key;
            face.label = g_setup_keys[key];
        }

        if (draw_face(key, &face) != 0) {
            return -1;
        }
    }
    return 0;
}

/*
 * Copy the current looks under the mutex, then draw the ones that changed.
 * Drawing stays in the main task. force redraws every key (after a reconnect).
 */
static int draw_current_looks(key_face_look_t last[SD_KEY_COUNT], bool also_expire,
                              bool force)
{
    key_face_look_t looks[SD_KEY_COUNT];
    key_face_look_t page_faces[CLIMATE_PAGE_KEYS];
    climate_cmd_t page_cmd;
    bool have_page_cmd = false;
    bool page_open;
    bool page_closed = false;
    uint8_t page_key = 0;
    uint32_t now = now_ms();

    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    page_open = g_page_open;
    page_key = g_page_key;
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (also_expire) {
            (void)key_view_expire(&g_runtime[key], now);
        }
        key_view_face(&g_config.keys[key], &g_runtime[key], now, &looks[key]);
    }

    memset(&page_cmd, 0, sizeof page_cmd);
    if (page_open) {
        int result = climate_page_tick(&g_page, now, &page_cmd);

        if ((result & CP_SEND) != 0) {
            have_page_cmd = true;
        }
        if ((result & CP_CLOSE) != 0) {
            g_page_open = false;
            page_open = false;
            page_closed = true;
        } else {
            climate_page_faces(&g_page, now, page_faces);
        }
    }
    xSemaphoreGive(g_state_lock);

    if (have_page_cmd) {
        queue_climate_command(&page_cmd, now);
    }
    if (page_closed) {
        ESP_LOGI(TAG, "page: closed after idle (key %u)", (unsigned)page_key + 1);
    }

    /* A page opening or closing replaces every key: redraw them all, and do not
     * let the press that caused it log a misleading redraw time. */
    if (page_open != g_draw_page_open) {
        g_draw_page_open = page_open;
        force = true;
        for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
            g_press_redraw_pending[key] = false;
        }
    }

    if (page_open) {
        for (uint8_t key = 0; key < CLIMATE_PAGE_KEYS; key++) {
            key_face_t face;
            bool changed = memcmp(&page_faces[key], &last[key], sizeof last[key]) != 0;

            if (!force && !changed) {
                continue;
            }
            key_face_from_look(&page_faces[key], &face);
            if (draw_face(key, &face) != 0) {
                return -1;
            }
            last[key] = page_faces[key];
        }
        return 0;
    }

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        key_face_t face;
        bool changed = memcmp(&looks[key], &last[key], sizeof looks[key]) != 0;

        if (!force && !changed) {
            continue;
        }
        key_face_from_look(&looks[key], &face);
        if (draw_face(key, &face) != 0) {
            return -1;
        }
        last[key] = looks[key];

        if (changed && g_press_redraw_pending[key]) {
            ESP_LOGI(TAG, "key %u: redrawn %u ms after press", (unsigned)key + 1,
                     (unsigned)press_timing_elapsed(g_press_redraw_ms[key], now_ms()));
            g_press_redraw_pending[key] = false;
        }
    }

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (!g_press_redraw_pending[key]) {
            continue;
        }
        if (press_timing_elapsed(g_press_redraw_ms[key], now) >= APP_REDRAW_WAIT_MS) {
            g_press_redraw_pending[key] = false;
        }
    }
    return 0;
}

static void handle_press_events(const bool cur[SD_KEY_COUNT],
                                bool prev[SD_KEY_COUNT], bool settings_ok)
{
    sd_key_event_t events[SD_KEY_COUNT];
    int count = sd_diff_keys(prev, cur, events, SD_KEY_COUNT);

    if (count < 0) {
        ESP_LOGE(TAG, "could not compare key states");
        return;
    }

    for (int i = 0; i < count; i++) {
        uint8_t key = events[i].key;
        key_action_t action;
        climate_cmd_t cmd;
        bool page_open;
        int page_result = CP_NONE;
        int rc = 0;

        if (!events[i].pressed) {
            continue;
        }
        uint32_t pressed_ms = now_ms();
        ESP_LOGI(TAG, "key %u pressed", (unsigned)key + 1);
        if (!settings_ok) {
            continue;
        }
        if (setup_combo_blocks_press(key, cur)) {
            ESP_LOGI(TAG, "key %u: part of the 1 + 15 hold, no action", (unsigned)key + 1);
            continue;
        }

        memset(&action, 0, sizeof action);
        memset(&cmd, 0, sizeof cmd);

        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        page_open = g_page_open;
        if (page_open) {
            page_result = climate_page_press(&g_page, key, pressed_ms, &cmd);
            if ((page_result & CP_CLOSE) != 0) {
                g_page_open = false;
            }
        } else {
            rc = key_view_press(&g_config.keys[key], &g_runtime[key], pressed_ms, &action);
        }
        xSemaphoreGive(g_state_lock);

        /* The page owns every key while it is up (T-049). */
        if (page_open) {
            ESP_LOGI(TAG, "page: key %u", (unsigned)key + 1);
            if ((page_result & CP_SEND) != 0) {
                queue_climate_command(&cmd, pressed_ms);
            }
            if ((page_result & CP_CLOSE) != 0) {
                ESP_LOGI(TAG, "page: closed");
            }
            continue;
        }

        if (rc < 0) {
            ESP_LOGE(TAG, "key %u: cannot handle the press", (unsigned)key + 1);
            continue;
        }

        /* The look may change either way; time how long its redraw takes. */
        g_press_redraw_pending[key] = true;
        g_press_redraw_ms[key] = pressed_ms;

        if (rc == 0) {
            continue;
        }

        /* A page key opens the page instead of calling Home Assistant. */
        if (rc == KEY_ACTION_PAGE) {
            xSemaphoreTake(g_state_lock, portMAX_DELAY);
            if (g_config.keys[key].kind == KEY_THERMOSTAT) {
                climate_page_open(&g_page, g_config.keys[key].entity_id, pressed_ms);
                g_page_open = true;
                g_page_key = key;
            }
            xSemaphoreGive(g_state_lock);
            ESP_LOGI(TAG, "page: opening for %s", g_config.keys[key].entity_id);
            queue_climate_fetch(key, pressed_ms);
            continue;
        }

        press_item_t item;

        memset(&item, 0, sizeof item);
        item.type = rc == KEY_ACTION_FORECAST ? PRESS_ITEM_FORECAST : PRESS_ITEM_PRESS;
        item.key = key;
        item.action = action;
        item.pressed_ms = pressed_ms;
        if (xQueueSend(g_press_queue, &item, 0) != pdTRUE) {
            ESP_LOGW(TAG, "key %u: busy, press dropped", (unsigned)key + 1);
        }
    }

    memcpy(prev, cur, sizeof(bool) * SD_KEY_COUNT);
}

/* Keys 1+15 held together for 5 s: request setup mode (or cancel it) and restart.
 * Only restarts once the flag is safely stored. */
static void handle_setup_hold(bool setup_mode, bool settings_ok)
{
    if (!setup_mode) {
        if (settings_store_request_setup(true) != 0) {
            ESP_LOGE(TAG, "could not save the setup request");
            return;
        }
        ESP_LOGI(TAG, "setup requested");
        esp_restart();
        return;
    }

    if (!settings_ok) {
        /* Nothing usable to go back to. */
        return;
    }
    if (settings_store_request_setup(false) != 0) {
        ESP_LOGE(TAG, "could not clear the setup request");
        return;
    }
    ESP_LOGI(TAG, "setup cancelled");
    esp_restart();
}

/* Runs the deck loop on a connected deck. Returns 0 when the deck disconnects, -1 on error. */
static int run_deck(bool settings_ok, bool setup_mode)
{
    bool prev[SD_KEY_COUNT] = {false};
    bool cur[SD_KEY_COUNT] = {false};
    key_face_look_t last[SD_KEY_COUNT];
    setup_hold_t hold;
    bool overcurrent = false;

    memset(last, 0, sizeof last);
    setup_hold_init(&hold);

    if (configure_deck() != 0) {
        return -1;
    }

    if (setup_mode) {
        if (draw_setup_screen() != 0) {
            return -1;
        }
    } else if (draw_current_looks(last, false, true) != 0) {
        /* After a (re)connect, draw every key from the current state. */
        return -1;
    }

    uint32_t heap_logged_ms = now_ms();

    for (;;) {
        bool got_keys = deck_usb_next_keys(cur, APP_KEY_WAIT_TICKS);

        /* Memory headroom, once a minute: sizes future features (album art, camera). */
        if (now_ms() - heap_logged_ms >= 60000) {
            heap_logged_ms = now_ms();
            ESP_LOGI(TAG, "heap: %u free, %u min, %u largest block", (unsigned)esp_get_free_heap_size(),
                     (unsigned)esp_get_minimum_free_heap_size(),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        }

        if (got_keys && !setup_mode) {
            handle_press_events(cur, prev, settings_ok);
        }

        /* The hold completes with no new key event, so check it every pass. */
        if (setup_hold_update(&hold, cur, now_ms())) {
            handle_setup_hold(setup_mode, settings_ok);
        }

        if (!setup_mode) {
            /* Follow the sun for the Automatic theme (T-031b), redrawing every
             * key when the look changes. */
            char sun_state[HA_STATE_MAX];
            const key_theme_t *theme;

            xSemaphoreTake(g_state_lock, portMAX_DELAY);
            memcpy(sun_state, g_sun_state, sizeof sun_state);
            xSemaphoreGive(g_state_lock);

            theme = key_theme(deck_theme_for_sun(&g_config, sun_state));
            if (theme != NULL && theme != g_theme) {
                g_theme = theme;
                ESP_LOGI(TAG, "theme: %s (sun %s)", g_theme->id,
                         sun_state[0] != '\0' ? sun_state : "unknown");
                if (draw_current_looks(last, true, true) != 0) {
                    return -1;
                }
            } else if (draw_current_looks(last, true, false) != 0) {
                return -1;
            }
        }

        bool now_overcurrent = board_otg_overcurrent();
        if (now_overcurrent && !overcurrent) {
            ESP_LOGW(TAG, "USB host port over-current!");
        }
        overcurrent = now_overcurrent;

        if (!deck_usb_wait_connected(0)) {
            return 0;
        }
    }
}

static void store_unavailable(uint8_t key)
{
    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    memset(&g_runtime[key].state, 0, sizeof g_runtime[key].state);
    snprintf(g_runtime[key].state.state, sizeof g_runtime[key].state.state,
             "unavailable");
    g_runtime[key].have_state = true;
    xSemaphoreGive(g_state_lock);
}

static void log_token_rejected_once(void)
{
    if (!g_token_rejected_logged) {
        ESP_LOGW(TAG, "Home Assistant rejected the token (HTTP 401)");
        g_token_rejected_logged = true;
    }
}

static void report_fetch_failure(uint8_t key, const char *reason)
{
    fetch_status_t *status = &g_fetch_status[key];

    if (status->failed && strcmp(status->reason, reason) == 0) {
        return;
    }
    ESP_LOGW(TAG, "key %u %s: %s", (unsigned)key + 1,
             g_config.keys[key].entity_id, reason);
    status->failed = true;
    snprintf(status->reason, sizeof status->reason, "%s", reason);
}

static void poll_key(uint8_t key)
{
    const key_def_t *def = &g_config.keys[key];
    ha_state_t state;
    char err[64];
    int status = ha_client_get_state(def->entity_id, &state, err, sizeof err);

    if (status == 200) {
        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        g_runtime[key].state = state;
        g_runtime[key].have_state = true;
        xSemaphoreGive(g_state_lock);

        g_fetch_status[key].failed = false;
        g_fetch_status[key].reason[0] = '\0';
        return;
    }

    store_unavailable(key);
    if (status == 401) {
        log_token_rejected_once();
    }
    report_fetch_failure(key, err[0] != '\0' ? err : "fetch failed");
}

static void handle_press_item(const press_item_t *item);

/* Keep g_sun_state fresh while the WebSocket is down (T-031b). A failure
 * leaves the old value in place; it is not worth a warning. */
static void poll_sun(void)
{
    ha_state_t state;
    char err[64];
    int status = ha_client_get_state(APP_SUN_ENTITY, &state, err, sizeof err);

    if (status == 200) {
        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        snprintf(g_sun_state, sizeof g_sun_state, "%s", state.state);
        xSemaphoreGive(g_state_lock);
        return;
    }
    ESP_LOGD(TAG, "sun: %s", err[0] != '\0' ? err : "fetch failed");
}

/* Poll every state key, handling waiting presses before each fetch so a press
 * never waits for more than the one request already in flight. Returns how
 * many presses were handled. */
static int poll_all(void)
{
    uint32_t start_ms = now_ms();
    int polled = 0;
    int pressed = 0;

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        press_item_t item;

        while (xQueueReceive(g_press_queue, &item, 0) == pdTRUE) {
            handle_press_item(&item);
            pressed++;
        }

        if (!key_view_needs_state(&g_config.keys[key])) {
            continue;
        }
        poll_key(key);
        polled++;
    }

    if (g_config.theme_auto) {
        poll_sun();
        polled++;
    }

    ESP_LOGD(TAG, "poll: %d entities in %u ms", polled,
             (unsigned)press_timing_elapsed(start_ms, now_ms()));
    return pressed;
}

static void handle_press_item(const press_item_t *item)
{
    uint8_t key = item->key;
    press_timing_t timing;
    char line[160];

    if (!net_wifi_is_connected()) {
        ESP_LOGW(TAG, "key %u: not on Wi-Fi, press ignored", (unsigned)key + 1);
        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        key_view_press_failed(&g_runtime[key]);
        xSemaphoreGive(g_state_lock);
        return;
    }

    timing.key = key;
    snprintf(timing.domain, sizeof timing.domain, "%s", item->action.domain);
    snprintf(timing.service, sizeof timing.service, "%s", item->action.service);
    timing.pressed_ms = item->pressed_ms;
    timing.sent_ms = now_ms();

    timing.http_status = ha_client_call(item->action.domain, item->action.service,
                                        g_config.keys[key].entity_id);
    timing.replied_ms = now_ms();

    if (press_timing_format(&timing, line, sizeof line) < 0) {
        ESP_LOGW(TAG, "key %u: timing line did not fit in %u bytes", (unsigned)key + 1,
                 (unsigned)sizeof line);
    } else {
        ESP_LOGI(TAG, "%s", line);
    }

    if (timing.http_status == 401) {
        log_token_rejected_once();
    }

    /* A failed service call must not keep claiming the pending look. */
    if (timing.http_status < 200 || timing.http_status >= 300) {
        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        key_view_press_failed(&g_runtime[key]);
        xSemaphoreGive(g_state_lock);
    }

    /* Show the result of the call quickly instead of waiting for the next poll. */
    g_next_poll_ms = now_ms() + APP_REPOLL_MS;
}

/* Hand each chunk of the forecast reply to the heap-free parser. */
static int forecast_stream_cb(void *ctx, const char *data, size_t len)
{
    forecast_parse_feed((forecast_parser_t *)ctx, data, len);
    return 0;
}

/* A weather key was tapped: fetch the hourly forecast over HTTP, since the
 * WebSocket call_service path cannot return a response, then show the chart.
 * The reply is streamed into the parser and never held whole. */
static void handle_forecast_item(const press_item_t *item)
{
    uint8_t key = item->key;
    const char *entity_id = g_config.keys[key].entity_id;
    forecast_parser_t parser;
    forecast_t forecast;
    char path[HA_PATH_MAX];
    char body[HA_BODY_MAX];
    uint32_t sent_ms;
    int status;
    int parsed;

    if (!net_wifi_is_connected()) {
        ESP_LOGW(TAG, "key %u: not on Wi-Fi, press ignored", (unsigned)key + 1);
        return;
    }

    if (forecast_request(entity_id, path, sizeof path, body, sizeof body) != 0) {
        ESP_LOGE(TAG, "key %u: cannot build the forecast request", (unsigned)key + 1);
        return;
    }

    if (!g_forecast_heap_logged) {
        ESP_LOGI(TAG, "heap: %u free before the first forecast fetch",
                 (unsigned)esp_get_free_heap_size());
    }

    forecast_parse_begin(&parser, &forecast);
    sent_ms = now_ms();
    status = ha_client_stream_post(path, body, forecast_stream_cb, &parser);
    parsed = status == 200 ? forecast_parse_finish(&parser) : -1;

    if (!g_forecast_heap_logged) {
        g_forecast_heap_logged = true;
        ESP_LOGI(TAG, "heap: %u free after the first forecast fetch",
                 (unsigned)esp_get_free_heap_size());
    }

    if (status == 401) {
        log_token_rejected_once();
    }
    if (status > 0 && status != 200) {
        ESP_LOGW(TAG, "key %u: forecast failed: HTTP %d", (unsigned)key + 1, status);
        return;
    }
    if (status < 0 || parsed != 0) {
        ESP_LOGW(TAG, "key %u: could not read the forecast", (unsigned)key + 1);
        return;
    }

    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    key_view_show_forecast(&g_config.keys[key], &g_runtime[key], &forecast, now_ms());
    xSemaphoreGive(g_state_lock);

    ESP_LOGI(TAG, "key %u: forecast %u h in %u ms", (unsigned)key + 1,
             (unsigned)forecast.count, (unsigned)press_timing_elapsed(sent_ms, now_ms()));

    /* Show the chart without waiting for the next poll. */
    g_next_poll_ms = now_ms() + APP_REPOLL_MS;
}

/* True while the thermostat page is up; the page state itself stays locked. */
static bool climate_page_is_open(void)
{
    bool open;

    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    open = g_page_open;
    xSemaphoreGive(g_state_lock);
    return open;
}

/* Log a climate failure only once per page open. */
static void note_climate_page_state(void)
{
    bool open = climate_page_is_open();

    if (open && !g_climate_page_seen) {
        g_climate_failed_logged = false;
    }
    g_climate_page_seen = open;
}

/* Read the thermostat state over HTTP and show it if the same page is still up. */
static void handle_climate_fetch(void)
{
    char entity[CLIMATE_ENTITY_MAX] = "";
    ha_climate_t climate;
    char err[64];
    bool open;
    int status;

    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    open = g_page_open;
    if (open) {
        snprintf(entity, sizeof entity, "%s", g_page.entity_id);
    }
    xSemaphoreGive(g_state_lock);

    if (!open) {
        return;
    }
    if (!net_wifi_is_connected()) {
        if (!g_climate_failed_logged) {
            ESP_LOGW(TAG, "page: not on Wi-Fi, climate fetch skipped");
            g_climate_failed_logged = true;
        }
        g_next_climate_ms = now_ms() + APP_WIFI_RETRY_MS;
        return;
    }

    status = ha_client_get_climate(entity, &climate, err, sizeof err);
    if (status == 200) {
        uint32_t now = now_ms();

        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        if (g_page_open && strcmp(g_page.entity_id, entity) == 0) {
            climate_page_update(&g_page, &climate, now);
        }
        xSemaphoreGive(g_state_lock);

        g_next_climate_ms = now + APP_CLIMATE_POLL_MS;
        return;
    }

    if (status == 401) {
        log_token_rejected_once();
    }
    if (!g_climate_failed_logged) {
        ESP_LOGW(TAG, "page: climate fetch failed: %s",
                 err[0] != '\0' ? err : "request failed");
        g_climate_failed_logged = true;
    }
    g_next_climate_ms = now_ms() + APP_CLIMATE_POLL_MS;
}

/* Service names come from the page model; refuse anything a path must not hold. */
static bool climate_service_valid(const char *service)
{
    if (service == NULL || service[0] == '\0') {
        return false;
    }
    for (const char *ch = service; *ch != '\0'; ch++) {
        if (!((*ch >= 'a' && *ch <= 'z') || *ch == '_')) {
            return false;
        }
    }
    return true;
}

/* Send one page command to Home Assistant, then re-read the climate state soon. */
static void handle_climate_command(const press_item_t *item)
{
    char path[HA_PATH_MAX];
    uint32_t sent_ms;
    int written;
    int status;

    if (!climate_service_valid(item->service)) {
        ESP_LOGW(TAG, "page: refusing climate service '%s'", item->service);
        return;
    }
    written = snprintf(path, sizeof path, "/api/services/climate/%s", item->service);
    if (written < 0 || (size_t)written >= sizeof path) {
        ESP_LOGE(TAG, "page: the climate service path is too long");
        return;
    }
    if (!net_wifi_is_connected()) {
        ESP_LOGW(TAG, "page: not on Wi-Fi, climate command dropped");
        return;
    }

    sent_ms = now_ms();
    status = ha_client_post(path, item->body);
    if (status == 401) {
        log_token_rejected_once();
    }
    ESP_LOGI(TAG, "page: climate.%s -> HTTP %d in %u ms", item->service, status,
             (unsigned)press_timing_elapsed(sent_ms, now_ms()));

    /* Commands and fetches never use the WebSocket path (T-049). */
    g_next_climate_ms = now_ms() + APP_CLIMATE_REPOST_MS;
}

/* A state pushed over the WebSocket updates every key that shows this entity. */
static void on_ws_state(const char *entity_id, const ha_state_t *state)
{
    if (entity_id == NULL || state == NULL) {
        return;
    }

    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    if (g_config.theme_auto && strcmp(entity_id, APP_SUN_ENTITY) == 0) {
        snprintf(g_sun_state, sizeof g_sun_state, "%s", state->state);
    }
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (!key_view_needs_state(&g_config.keys[key])) {
            continue;
        }
        if (strcmp(g_config.keys[key].entity_id, entity_id) != 0) {
            continue;
        }
        g_runtime[key].state = *state;
        g_runtime[key].have_state = true;
    }
    xSemaphoreGive(g_state_lock);
}

static void on_ws_result(uint8_t key, bool ok, uint32_t pressed_ms, const char *error)
{
    uint32_t elapsed;

    if (key >= SD_KEY_COUNT) {
        ESP_LOGW(TAG, "ws: result for unknown key %u", (unsigned)key + 1);
        return;
    }

    elapsed = press_timing_elapsed(pressed_ms, now_ms());
    if (ok) {
        ESP_LOGI(TAG, "key %u: %s -> ok (ws, %u ms)", (unsigned)key + 1,
                 g_config.keys[key].entity_id, (unsigned)elapsed);
        return;
    }

    ESP_LOGW(TAG, "key %u: %s -> failed (ws, %u ms): %s", (unsigned)key + 1,
             g_config.keys[key].entity_id, (unsigned)elapsed,
             error != NULL && error[0] != '\0' ? error : "unknown");
    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    key_view_press_failed(&g_runtime[key]);
    xSemaphoreGive(g_state_lock);
}

/* Start the WebSocket link for the unique entities the keys need.
 * Returns true once the attempt is done (or there is nothing to subscribe),
 * so ha_task never tries again. The entity pointers stay valid: the config is
 * not modified after startup. */
static bool start_ws_link(void)
{
    const char *ids[SD_KEY_COUNT + 1];
    size_t count = 0;
    int rc;

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        const key_def_t *def = &g_config.keys[key];
        bool seen = false;

        if (!key_view_needs_state(def)) {
            continue;
        }
        for (size_t i = 0; i < count; i++) {
            if (strcmp(ids[i], def->entity_id) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }
        ids[count++] = def->entity_id;
    }

    /* The Automatic theme follows the sun unless a key already shows it. */
    if (g_config.theme_auto) {
        bool seen = false;

        for (size_t i = 0; i < count; i++) {
            if (strcmp(ids[i], APP_SUN_ENTITY) == 0) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            ids[count++] = APP_SUN_ENTITY;
        }
    }

    if (count == 0) {
        return true;
    }

    rc = ha_link_start(g_config.ha_url, g_config.ha_token, ids, count, on_ws_state,
                       on_ws_result);
    if (rc == -3) {
        ESP_LOGI(TAG, "ws: https not supported, using HTTP");
    } else if (rc != 0) {
        ESP_LOGW(TAG, "ws: could not start the WebSocket link, using HTTP");
    }
    return true;
}

/* Send one press over the live link. False when it has to go over HTTP instead. */
static bool handle_press_ws(const press_item_t *item)
{
    uint8_t key = item->key;

    if (!net_wifi_is_connected()) {
        return false;
    }
    if (ha_link_call(key, item->action.domain, item->action.service,
                     g_config.keys[key].entity_id, item->pressed_ms) != 0) {
        return false;
    }
    ESP_LOGI(TAG, "key %u: %s -> sent (ws)", (unsigned)key + 1,
             g_config.keys[key].entity_id);
    return true;
}

static void ha_task(void *arg)
{
    bool link_tried = false;
    bool was_live = false;

    (void)arg;

    g_next_poll_ms = now_ms();

    for (;;) {
        ha_link_service();

        if (!link_tried && net_wifi_is_connected()) {
            link_tried = start_ws_link();
        }

        bool live = ha_link_live();

        if (was_live && !live) {
            /* Catch up right away with what changed while the link was live. */
            g_next_poll_ms = now_ms();
        }
        was_live = live;

        note_climate_page_state();

        TickType_t wait_ticks = 0;
        press_item_t item;

        if (live) {
            /* No polling: only service the link and take presses. */
            wait_ticks = pdMS_TO_TICKS(APP_SERVICE_MS);
        } else {
            uint32_t now = now_ms();
            int32_t wait_ms = (int32_t)(g_next_poll_ms - now);

            if (wait_ms > 0) {
                uint32_t capped_ms = (uint32_t)wait_ms < APP_SERVICE_MS
                                         ? (uint32_t)wait_ms
                                         : APP_SERVICE_MS;

                wait_ticks = pdMS_TO_TICKS(capped_ms);
                if (wait_ticks == 0) {
                    wait_ticks = 1;
                }
            }
        }

        if (xQueueReceive(g_press_queue, &item, wait_ticks) == pdTRUE) {
            /* The page may have opened while this task was waiting. */
            note_climate_page_state();

            if (item.type == PRESS_ITEM_CLIMATE_FETCH) {
                handle_climate_fetch();
                continue;
            }
            if (item.type == PRESS_ITEM_CLIMATE_COMMAND) {
                handle_climate_command(&item);
                continue;
            }
            if (item.type == PRESS_ITEM_FORECAST) {
                handle_forecast_item(&item);
                continue;
            }
            if (live && handle_press_ws(&item)) {
                continue;
            }
            handle_press_item(&item);
            continue;
        }

        /* The page reads its state over HTTP every few seconds, live link or not. */
        note_climate_page_state();
        if (g_climate_page_seen) {
            uint32_t now = now_ms();

            if ((int32_t)(now - g_next_climate_ms) >= 0) {
                if (!net_wifi_is_connected()) {
                    g_next_climate_ms = now + APP_WIFI_RETRY_MS;
                } else {
                    handle_climate_fetch();
                }
            }
        }

        if (live) {
            continue;
        }

        uint32_t now = now_ms();
        if ((int32_t)(now - g_next_poll_ms) < 0) {
            continue;
        }

        if (!net_wifi_is_connected()) {
            /* Don't keep showing stale lock/light states while offline. */
            for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
                if (key_view_needs_state(&g_config.keys[key])) {
                    store_unavailable(key);
                }
            }
            g_next_poll_ms = now_ms() + APP_WIFI_RETRY_MS;
            continue;
        }

        int presses = poll_all();
        g_next_poll_ms = now_ms() + (presses > 0 ? APP_REPOLL_MS : APP_POLL_MS);
    }
}

static bool load_settings(void)
{
    char err[128];
    uint32_t saved_hash = 0;
    uint32_t builtin_hash = settings_text_hash(deckhand_conf_text);
    bool have_saved = false;
    bool saved_parses = false;
    bool builtin_parses;
    settings_plan_t plan;

    if (settings_store_init() != ESP_OK) {
        ESP_LOGW(TAG, "settings store unavailable, trying the built-in settings");
    } else {
        int found = settings_store_load(g_saved_text, sizeof g_saved_text, &saved_hash);

        if (found < 0) {
            ESP_LOGW(TAG, "could not read the saved settings, trying the built-in settings");
        } else if (found > 0) {
            have_saved = true;
            saved_parses = deck_config_parse(g_saved_text, &g_saved_config, err,
                                             sizeof err) == 0;
            if (!saved_parses) {
                ESP_LOGE(TAG, "settings error: %s", err);
            }
        }
    }

    builtin_parses = deck_config_parse(deckhand_conf_text, &g_config, err, sizeof err) == 0;
    if (!builtin_parses) {
        ESP_LOGE(TAG, "settings error: %s", err);
    }

    plan = settings_plan(have_saved, saved_parses, saved_hash, builtin_hash, builtin_parses);

    if (plan.source == SETTINGS_FROM_SAVED) {
        g_config = g_saved_config;
        ESP_LOGI(TAG, "settings: saved");
    } else if (plan.source == SETTINGS_FROM_BUILTIN) {
        bool saved = true;

        if (plan.save_builtin) {
            saved = settings_store_save(deckhand_conf_text, builtin_hash) == 0;
        }
        ESP_LOGI(TAG, "settings: built-in (%s)", saved ? "saved" : "not saved");
    } else {
        ESP_LOGE(TAG, "settings: none usable");
        return false;
    }

    ESP_LOGI(TAG, "Home Assistant: %s", g_config.ha_url);
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        const key_def_t *def = &g_config.keys[key];

        if (def->kind == KEY_NONE) {
            continue;
        }
        ESP_LOGI(TAG, "key %u: %s %s", (unsigned)key + 1,
                 key_kind_name(def->kind), def->entity_id);
    }
    return true;
}

/* T-023b: own Wi-Fi network, keys show how to join, the setup page is served there.
 * Without usable settings the server starts from a zeroed config so the page's
 * POST builds a fresh one instead of patching stale values. */
static void start_setup_mode(bool settings_ok)
{
    uint8_t random[SETUP_PASSWORD_LEN];
    uint8_t mac[6];
    esp_err_t err;

    esp_fill_random(random, sizeof random);
    if (setup_password(random, sizeof random, g_setup_password,
                       sizeof g_setup_password) != 0) {
        ESP_LOGE(TAG, "could not make the setup key");
    }

    err = esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "reading the Wi-Fi MAC failed: %s", esp_err_to_name(err));
    } else if (setup_ssid(mac, g_setup_ssid, sizeof g_setup_ssid) != 0) {
        ESP_LOGE(TAG, "could not make the setup network name");
    }

    if (setup_key_texts(g_setup_ssid, g_setup_password, g_setup_keys) != 0) {
        ESP_LOGE(TAG, "could not make the setup key texts");
    }

    err = net_wifi_start_setup(g_setup_ssid, g_setup_password);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the setup network did not start: %s", esp_err_to_name(err));
    }

    if (!settings_ok) {
        memset(&g_config, 0, sizeof g_config);
    }

    web_server_set_setup_mode(true);
    if (web_server_start(&g_config) != 0) {
        ESP_LOGE(TAG, "starting the web server failed");
    }

    /* Never log the password: it is only shown on the keys. */
    ESP_LOGI(TAG, "setup mode: join %s", g_setup_ssid);
}

void app_main(void)
{
    char banner[64];
    int written = deck_core_boot_banner(banner, sizeof banner);

    if (written < 0) {
        ESP_LOGE(TAG, "boot banner did not fit in %u bytes",
                 (unsigned)sizeof banner);
        return;
    }
    ESP_LOGI(TAG, "%s", banner);

    g_state_lock = xSemaphoreCreateMutex();
    g_press_queue = xQueueCreate(HA_QUEUE_LENGTH, sizeof(press_item_t));
    if (g_state_lock == NULL || g_press_queue == NULL) {
        ESP_LOGE(TAG, "creating the shared state failed");
        return;
    }

    bool settings_ok = load_settings();

    g_theme = key_theme(deck_theme_for_sun(&g_config, NULL));
    if (g_theme == NULL) {
        g_theme = key_theme(KEY_THEME_NORTH_WOODS);
    }
    if (g_theme == NULL) {
        ESP_LOGE(TAG, "the North Woods theme is missing");
        return;
    }

    g_setup_mode = setup_needed(settings_ok, g_config.wifi_ssid,
                                settings_store_setup_requested());

    if (g_setup_mode) {
        start_setup_mode(settings_ok);
    } else if (settings_ok) {
        esp_err_t wifi_err = net_wifi_start(g_config.wifi_ssid, g_config.wifi_password);

        if (wifi_err != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi did not start: %s", esp_err_to_name(wifi_err));
        }
        if (ha_client_init(g_config.ha_url, g_config.ha_token) != 0) {
            ESP_LOGE(TAG, "Home Assistant client setup failed");
        } else if (xTaskCreate(ha_task, "ha", HA_TASK_STACK, NULL, HA_TASK_PRIORITY,
                               NULL) != pdPASS) {
            ESP_LOGE(TAG, "starting the Home Assistant task failed");
        }

        /* Serve the settings page on the home network (T-021). */
        if (wifi_err == ESP_OK && web_server_start(&g_config) != 0) {
            ESP_LOGE(TAG, "starting the web server failed");
        }
    }

    bool usb_started = false;

    for (;;) {
        if (!usb_started) {
            esp_err_t err = board_otg_usb_host_power_on();

            if (err != ESP_OK) {
                ESP_LOGE(TAG, "USB host port power on failed: %s",
                         esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(APP_RETRY_DELAY_MS));
                continue;
            }
            err = deck_usb_start();
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "starting the USB host failed: %s",
                         esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(APP_RETRY_DELAY_MS));
                continue;
            }
            usb_started = true;
        }

        if (!deck_usb_wait_connected(portMAX_DELAY)) {
            ESP_LOGW(TAG, "waiting for a Stream Deck timed out");
            vTaskDelay(pdMS_TO_TICKS(APP_RETRY_DELAY_MS));
            continue;
        }

        if (run_deck(settings_ok, g_setup_mode) != 0) {
            vTaskDelay(pdMS_TO_TICKS(APP_RETRY_DELAY_MS));
        }
    }
}
