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

#include "esp_log.h"
#include "esp_timer.h"

#include "board_otg.h"
#include "deck_config.h"
#include "deck_core.h"
#include "deck_draw.h"
#include "deck_usb.h"
#include "ha_client.h"
#include "key_view.h"
#include "net_wifi.h"
#include "streamdeck.h"

/* The board's host port is limited to 500 mA; the deck asks for up to 500 mA. */
#define APP_BRIGHTNESS         50
#define APP_RETRY_DELAY_MS     2000
#define APP_KEY_WAIT_TICKS     pdMS_TO_TICKS(100)

#define APP_POLL_MS            2000
#define APP_REPOLL_MS          400
#define APP_WIFI_RETRY_MS      1000

#define HA_TASK_STACK          8192
#define HA_TASK_PRIORITY       5
#define HA_QUEUE_LENGTH        8

static const char *TAG = "deckhand";

/* Settings file baked into the firmware until M3. */
extern const char deckhand_conf_text[];

/* ~41 KB of scratch; keep it off the stack. */
static sd_draw_buf_t g_draw_buf;

static deck_config_t g_config;

/* Live key state shared by the deck loop and the HA task. Guarded by g_state_lock. */
static key_runtime_t g_runtime[SD_KEY_COUNT];
static SemaphoreHandle_t g_state_lock;

typedef struct {
    uint8_t key;
    key_action_t action;
} press_item_t;

static QueueHandle_t g_press_queue;

/* HA task only: per-key last logged failure, so a persistent problem is logged once. */
typedef struct {
    bool failed;
    char reason[64];
} fetch_status_t;

static fetch_status_t g_fetch_status[SD_KEY_COUNT];
static uint32_t g_next_poll_ms;
static bool g_token_rejected_logged;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static int draw_key(uint8_t key, rgb_t bg, const char *label)
{
    int rc = sd_draw_key(&g_draw_buf, key, bg, label, deck_usb_write, NULL);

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

static int draw_setup_error(void)
{
    rgb_t black = {0, 0, 0};
    rgb_t red = {120, 0, 0};

    if (draw_key(0, red, "SETUP\nERROR") != 0) {
        return -1;
    }
    for (uint8_t key = 1; key < SD_KEY_COUNT; key++) {
        if (draw_key(key, black, NULL) != 0) {
            return -1;
        }
    }
    return 0;
}

/*
 * Copy the current looks under the mutex, then draw the ones that changed.
 * Drawing stays in the main task. force redraws every key (after a reconnect).
 */
static int draw_current_looks(key_look_t last[SD_KEY_COUNT], bool also_expire,
                             bool force)
{
    key_look_t looks[SD_KEY_COUNT];
    uint32_t now = now_ms();

    xSemaphoreTake(g_state_lock, portMAX_DELAY);
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (also_expire) {
            (void)key_view_confirm_expired(&g_runtime[key], now);
        }
        key_view_look(&g_config.keys[key], &g_runtime[key], now, &looks[key]);
    }
    xSemaphoreGive(g_state_lock);

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (!force && memcmp(&looks[key], &last[key], sizeof looks[key]) == 0) {
            continue;
        }
        if (draw_key(key, looks[key].bg, looks[key].label) != 0) {
            return -1;
        }
        last[key] = looks[key];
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
        int rc;

        if (!events[i].pressed) {
            continue;
        }
        ESP_LOGI(TAG, "key %u pressed", (unsigned)key + 1);
        if (!settings_ok) {
            continue;
        }

        uint32_t now = now_ms();
        xSemaphoreTake(g_state_lock, portMAX_DELAY);
        rc = key_view_press(&g_config.keys[key], &g_runtime[key], now, &action);
        xSemaphoreGive(g_state_lock);

        if (rc < 0) {
            ESP_LOGE(TAG, "key %u: cannot handle the press", (unsigned)key + 1);
            continue;
        }
        if (rc == 0) {
            continue;
        }

        press_item_t item = {.key = key, .action = action};
        if (xQueueSend(g_press_queue, &item, 0) != pdTRUE) {
            ESP_LOGW(TAG, "key %u: busy, press dropped", (unsigned)key + 1);
        }
    }

    memcpy(prev, cur, sizeof(bool) * SD_KEY_COUNT);
}

/* Runs the deck loop on a connected deck. Returns 0 when the deck disconnects, -1 on error. */
static int run_deck(bool settings_ok)
{
    bool prev[SD_KEY_COUNT] = {false};
    key_look_t last[SD_KEY_COUNT];
    bool overcurrent = false;

    memset(last, 0, sizeof last);

    if (configure_deck() != 0) {
        return -1;
    }

    if (settings_ok) {
        /* After a (re)connect, draw every key from the current state. */
        if (draw_current_looks(last, false, true) != 0) {
            return -1;
        }
    } else if (draw_setup_error() != 0) {
        return -1;
    }

    for (;;) {
        bool cur[SD_KEY_COUNT];

        if (deck_usb_next_keys(cur, APP_KEY_WAIT_TICKS)) {
            handle_press_events(cur, prev, settings_ok);
        }

        if (settings_ok && draw_current_looks(last, true, false) != 0) {
            return -1;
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

static void poll_all(void)
{
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (key_view_needs_state(&g_config.keys[key])) {
            poll_key(key);
        }
    }
}

static void handle_press_item(const press_item_t *item)
{
    uint8_t key = item->key;
    int status;

    if (!net_wifi_is_connected()) {
        ESP_LOGW(TAG, "key %u: not on Wi-Fi, press ignored", (unsigned)key + 1);
        return;
    }

    status = ha_client_call(item->action.domain, item->action.service,
                            g_config.keys[key].entity_id);
    ESP_LOGI(TAG, "key %u: %s.%s %s -> HTTP %d", (unsigned)key + 1,
             item->action.domain, item->action.service,
             g_config.keys[key].entity_id, status);
    if (status == 401) {
        log_token_rejected_once();
    }

    /* Show the result of the call quickly instead of waiting for the next poll. */
    g_next_poll_ms = now_ms() + APP_REPOLL_MS;
}

static void ha_task(void *arg)
{
    (void)arg;

    g_next_poll_ms = now_ms();

    for (;;) {
        uint32_t now = now_ms();
        int32_t wait_ms = (int32_t)(g_next_poll_ms - now);
        TickType_t wait_ticks = 0;
        press_item_t item;

        if (wait_ms > 0) {
            wait_ticks = pdMS_TO_TICKS((uint32_t)wait_ms);
            if (wait_ticks == 0) {
                wait_ticks = 1;
            }
        }

        if (xQueueReceive(g_press_queue, &item, wait_ticks) == pdTRUE) {
            handle_press_item(&item);
            continue;
        }

        now = now_ms();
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

        poll_all();
        g_next_poll_ms = now_ms() + APP_POLL_MS;
    }
}

static bool load_settings(void)
{
    char err[128];

    if (deck_config_parse(deckhand_conf_text, &g_config, err, sizeof err) != 0) {
        ESP_LOGE(TAG, "settings error: %s", err);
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
    if (settings_ok) {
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

        if (run_deck(settings_ok) != 0) {
            vTaskDelay(pdMS_TO_TICKS(APP_RETRY_DELAY_MS));
        }
    }
}
