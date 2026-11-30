/*
 * T-006: ESP32-S3 firmware glue. Boots, powers the USB-A host port, drives
 * the Stream Deck through deck_usb, and runs the M1 demo (same as the Mac
 * bench tool, tools/bench/bench.c).
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"

#include "board_otg.h"
#include "deck_core.h"
#include "deck_draw.h"
#include "deck_usb.h"
#include "streamdeck.h"

/* The board's host port is limited to 500 mA; the deck asks for up to 500 mA. */
#define DEMO_BRIGHTNESS         50
#define DEMO_RETRY_DELAY_MS     2000
#define DEMO_KEY_WAIT_TICKS     pdMS_TO_TICKS(1000)

static const char *TAG = "deckhand";

/* ~41 KB of scratch; keep it off the stack. */
static sd_draw_buf_t g_draw_buf;

static int draw_key(uint8_t key, rgb_t bg, const char *label)
{
    int rc = sd_draw_key(&g_draw_buf, key, bg, label, deck_usb_write, NULL);

    if (rc != 0) {
        ESP_LOGE(TAG, "drawing key %u failed (%d)", (unsigned)key + 1, rc);
    }
    return rc;
}

static int draw_all_keys(void)
{
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        char label[8];

        snprintf(label, sizeof label, "%u", (unsigned)key + 1);
        if (draw_key(key, sd_demo_color(key), label) != 0) {
            return -1;
        }
    }
    ESP_LOGI(TAG, "drew %d keys", SD_KEY_COUNT);
    return 0;
}

static int handle_key_events(const bool cur[SD_KEY_COUNT],
                             bool prev[SD_KEY_COUNT],
                             unsigned presses[SD_KEY_COUNT])
{
    sd_key_event_t events[SD_KEY_COUNT];
    int count = sd_diff_keys(prev, cur, events, SD_KEY_COUNT);

    if (count < 0) {
        ESP_LOGE(TAG, "could not compare key states");
        return -1;
    }

    for (int i = 0; i < count; i++) {
        uint8_t key = events[i].key;

        if (!events[i].pressed) {
            ESP_LOGI(TAG, "key %u released", (unsigned)key + 1);
            continue;
        }

        presses[key]++;
        ESP_LOGI(TAG, "key %u pressed", (unsigned)key + 1);

        char label[16];
        snprintf(label, sizeof label, "%u\nx%u", (unsigned)key + 1,
                 presses[key]);
        if (draw_key(key, sd_demo_color(key + presses[key]), label) != 0) {
            return -1;
        }
    }

    memcpy(prev, cur, sizeof(bool) * SD_KEY_COUNT);
    return 0;
}

/* Runs the demo on a connected deck. Returns 0 when the deck disconnects, -1 on error. */
static int run_key_loop(void)
{
    bool prev[SD_KEY_COUNT] = {false};
    unsigned presses[SD_KEY_COUNT] = {0};
    bool overcurrent = false;

    for (;;) {
        bool cur[SD_KEY_COUNT];

        if (deck_usb_next_keys(cur, DEMO_KEY_WAIT_TICKS)) {
            if (handle_key_events(cur, prev, presses) != 0) {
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

static int run_demo(void)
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

    len = sd_build_brightness_report(DEMO_BRIGHTNESS, report, sizeof report);
    if (len != SD_FEATURE_REPORT_SIZE) {
        ESP_LOGE(TAG, "building the brightness report failed (%d)", len);
        return -1;
    }
    if (deck_usb_send_feature(report, (size_t)len) != 0) {
        ESP_LOGE(TAG, "sending the brightness report failed");
        return -1;
    }

    if (draw_all_keys() != 0) {
        return -1;
    }
    return run_key_loop();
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

    bool usb_started = false;

    for (;;) {
        if (!usb_started) {
            esp_err_t err = board_otg_usb_host_power_on();

            if (err != ESP_OK) {
                ESP_LOGE(TAG, "USB host port power on failed: %s",
                         esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(DEMO_RETRY_DELAY_MS));
                continue;
            }
            err = deck_usb_start();
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "starting the USB host failed: %s",
                         esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(DEMO_RETRY_DELAY_MS));
                continue;
            }
            usb_started = true;
        }

        if (!deck_usb_wait_connected(portMAX_DELAY)) {
            ESP_LOGW(TAG, "waiting for a Stream Deck timed out");
            vTaskDelay(pdMS_TO_TICKS(DEMO_RETRY_DELAY_MS));
            continue;
        }

        if (run_demo() != 0) {
            vTaskDelay(pdMS_TO_TICKS(DEMO_RETRY_DELAY_MS));
        }
    }
}
