/*
 * T-005 bench tool: drives a real Stream Deck MK.2 from the Mac over USB
 * (hidapi), using the same deck_core code the ESP32 firmware will use.
 *
 * Usage: ~/.cache/deckhand-bench/bench [seconds]
 *
 * Quit the Elgato Stream Deck app first: it claims the device and hidapi's
 * open will fail while it runs.
 */
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include <hidapi.h>

#include "deck_draw.h"
#include "streamdeck.h"

#define BENCH_DEFAULT_SECONDS 60
#define BENCH_MAX_SECONDS     (24 * 60 * 60)
#define BENCH_BRIGHTNESS      70
#define BENCH_READ_SIZE       512
#define BENCH_READ_TIMEOUT_MS 250
#define BENCH_STRING_LEN      128

/* ~41 KB of scratch; keep it off the stack. */
static sd_draw_buf_t g_draw;

static volatile sig_atomic_t g_stop;

static void on_sigint(int sig)
{
    (void)sig;
    g_stop = 1;
}

static void print_hid_error(hid_device *dev)
{
    const wchar_t *err = hid_error(dev);

    if (err != NULL) {
        fprintf(stderr, "%ls\n", err);
    } else {
        fprintf(stderr, "unknown hidapi error\n");
    }
}

/* hidapi may hand back an empty product string; don't print a blank name. */
static const wchar_t *product_name(const struct hid_device_info *info)
{
    if (info->product_string == NULL || info->product_string[0] == L'\0') {
        return L"(no product string)";
    }
    return info->product_string;
}

/* Open the MK.2 (or the protocol-identical Original V2), or list every Elgato device and explain why that failed. */
static int open_deck(hid_device **out)
{
    hid_device *dev = hid_open(SD_VENDOR_ID, SD_MK2_PRODUCT_ID, NULL);
    if (dev == NULL) {
        dev = hid_open(SD_VENDOR_ID, SD_ORIGINAL_V2_PRODUCT_ID, NULL);
    }
    if (dev != NULL) {
        *out = dev;
        return 0;
    }

    struct hid_device_info *devices = hid_enumerate(SD_VENDOR_ID, 0);
    for (const struct hid_device_info *info = devices; info != NULL; info = info->next) {
        fprintf(stderr, "  vendor 0x%04hx product 0x%04hx: %ls\n",
                info->vendor_id, info->product_id, product_name(info));
    }
    if (devices == NULL) {
        fprintf(stderr, "  (no Elgato devices found)\n");
    } else {
        hid_free_enumeration(devices);
    }

    fprintf(stderr,
            "No Stream Deck MK.2 / Original V2 found. Is it plugged in, and is the Elgato Stream Deck app quit?\n");
    return -1;
}

/* Return one hidapi wide string, or a placeholder if it is unavailable. */
static const wchar_t *wide_string(hid_device *dev,
                                  int (*getter)(hid_device *, wchar_t *, size_t),
                                  wchar_t *buf, size_t cap)
{
    buf[0] = L'\0';

    if (getter(dev, buf, cap) != 0 || buf[0] == L'\0') {
        return L"(unknown)";
    }
    return buf;
}

static int send_feature(hid_device *dev, const uint8_t *report, const char *what)
{
    int sent = hid_send_feature_report(dev, report, SD_FEATURE_REPORT_SIZE);

    if (sent != SD_FEATURE_REPORT_SIZE) {
        fprintf(stderr, "%s failed: ", what);
        print_hid_error(dev);
        return -1;
    }
    return 0;
}

/* The device wants each 1024-byte image packet as one HID write. */
static int bench_write(void *ctx, const uint8_t *data, size_t len)
{
    hid_device *dev = (hid_device *)ctx;
    int written = hid_write(dev, data, len);

    return written == (int)len ? 0 : -1;
}

static int draw_key(hid_device *dev, uint8_t key, rgb_t bg, const char *label)
{
    if (sd_draw_key(&g_draw, key, bg, label, bench_write, dev) != 0) {
        fprintf(stderr, "draw key %u failed\n", (unsigned)key + 1);
        return -1;
    }
    return 0;
}

static int parse_seconds(int argc, char **argv)
{
    if (argc <= 1) {
        return BENCH_DEFAULT_SECONDS;
    }

    char *end = NULL;
    long parsed = strtol(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || parsed <= 0 || parsed > BENCH_MAX_SECONDS) {
        fprintf(stderr, "usage: %s [seconds]  (1..%d, default %d)\n",
                argv[0], BENCH_MAX_SECONDS, BENCH_DEFAULT_SECONDS);
        return -1;
    }
    return (int)parsed;
}

static void release_deck(hid_device *dev)
{
    hid_close(dev);
    hid_exit();
}

int main(int argc, char **argv)
{
    int seconds = parse_seconds(argc, argv);
    if (seconds < 0) {
        return 1;
    }

    signal(SIGINT, on_sigint);

    if (hid_init() != 0) {
        fprintf(stderr, "hid_init failed\n");
        return 1;
    }

    hid_device *dev = NULL;
    if (open_deck(&dev) != 0) {
        hid_exit();
        return 1;
    }

    wchar_t manufacturer[BENCH_STRING_LEN];
    wchar_t product[BENCH_STRING_LEN];
    wchar_t serial[BENCH_STRING_LEN];
    const wchar_t *manufacturer_str =
        wide_string(dev, hid_get_manufacturer_string, manufacturer, BENCH_STRING_LEN);
    const wchar_t *product_str =
        wide_string(dev, hid_get_product_string, product, BENCH_STRING_LEN);
    const wchar_t *serial_str =
        wide_string(dev, hid_get_serial_number_string, serial, BENCH_STRING_LEN);

    printf("Found: %ls %ls (serial %ls)\n", manufacturer_str, product_str, serial_str);
    fflush(stdout);

    uint8_t report[SD_FEATURE_REPORT_SIZE];
    if (sd_build_reset_report(report, sizeof report) != SD_FEATURE_REPORT_SIZE ||
        send_feature(dev, report, "reset") != 0) {
        release_deck(dev);
        return 1;
    }
    if (sd_build_brightness_report(BENCH_BRIGHTNESS, report, sizeof report) !=
            SD_FEATURE_REPORT_SIZE ||
        send_feature(dev, report, "brightness") != 0) {
        release_deck(dev);
        return 1;
    }

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        char label[8];
        snprintf(label, sizeof label, "%u", (unsigned)key + 1);
        if (draw_key(dev, key, sd_demo_color(key), label) != 0) {
            release_deck(dev);
            return 1;
        }
    }
    printf("drew %d keys\n", SD_KEY_COUNT);
    fflush(stdout);

    bool prev[SD_KEY_COUNT] = {false};
    unsigned presses[SD_KEY_COUNT] = {0};
    uint8_t input[BENCH_READ_SIZE];
    time_t deadline = time(NULL) + seconds;

    while (!g_stop && time(NULL) < deadline) {
        int len = hid_read_timeout(dev, input, sizeof input, BENCH_READ_TIMEOUT_MS);
        if (len < 0) {
            fprintf(stderr, "read failed: ");
            print_hid_error(dev);
            break;
        }
        if (len == 0) {
            continue;
        }

        bool current[SD_KEY_COUNT];
        if (sd_parse_key_report(input, (size_t)len, current) != 0) {
            fprintf(stderr, "warning: ignoring unparsable key report (%d bytes)\n", len);
            continue;
        }

        sd_key_event_t events[SD_KEY_COUNT];
        int count = sd_diff_keys(prev, current, events, SD_KEY_COUNT);
        if (count < 0) {
            fprintf(stderr, "warning: could not compare key states\n");
            continue;
        }

        for (int i = 0; i < count; i++) {
            uint8_t key = events[i].key;

            if (!events[i].pressed) {
                printf("key %u released\n", (unsigned)key + 1);
                continue;
            }

            presses[key]++;
            printf("key %u pressed\n", (unsigned)key + 1);

            char label[16];
            snprintf(label, sizeof label, "%u\nx%u", (unsigned)key + 1,
                     (unsigned)presses[key]);
            if (draw_key(dev, key, sd_demo_color(key + presses[key]), label) != 0) {
                memcpy(prev, current, sizeof prev);
                release_deck(dev);
                return 1;
            }
        }

        memcpy(prev, current, sizeof prev);
        fflush(stdout);
    }

    rgb_t black = {0, 0, 0};
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (draw_key(dev, key, black, NULL) != 0) {
            fprintf(stderr, "warning: clearing key %u failed\n", (unsigned)key + 1);
        }
    }

    release_deck(dev);
    printf("bye\n");
    return 0;
}
