/*
 * T-010 bench tool: the Milestone 2 demo on the Mac.
 *
 * Drives a real Stream Deck MK.2 (hidapi) with live Home Assistant states
 * (libcurl), reusing the already-tested deck_core modules for all protocol,
 * config, JSON, request-building, look and press logic.
 *
 * Usage: ~/.cache/deckhand-bench/ha_bench [config_path]
 *
 * Quit the Elgato Stream Deck app first: it claims the device and hidapi's
 * open will fail while it runs.
 */
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include <curl/curl.h>
#include <hidapi.h>

#include "deck_config.h"
#include "deck_draw.h"
#include "ha_api.h"
#include "key_view.h"
#include "streamdeck.h"
#include "ws_link.h"

#define BENCH_BRIGHTNESS      70
#define BENCH_READ_SIZE       512
#define BENCH_READ_TIMEOUT_MS 50
#define BENCH_POLL_MS         2000
#define BENCH_REPOLL_MS       400
#define BENCH_CONFIG_MAX      (16 * 1024)
#define BENCH_HTTP_BODY_MAX   (16 * 1024)
#define BENCH_PATH_MAX        1024
#define BENCH_WS_CALLS        8

/* Presses sent over the WebSocket, waiting for their result: call id -> key. */
typedef struct {
    bool active;
    int id;
    uint8_t key;
    uint32_t press_ms;
    char domain[16];
    char service[32];
} ws_call_t;

static ws_call_t g_ws_calls[BENCH_WS_CALLS];

static bool g_ws_started;

/* ~41 KB of scratch; keep it off the stack. */
static sd_draw_buf_t g_draw;

static deck_config_t g_config;
static key_runtime_t g_runtime[SD_KEY_COUNT];
static key_look_t g_last_look[SD_KEY_COUNT];

static volatile sig_atomic_t g_stop;

/* Monotonic ms at which the next full poll is due. */
static uint32_t g_next_poll_ms;

/* HTTP client: one reused easy handle, one header list, one body buffer. */
static CURL *g_curl;
static struct curl_slist *g_headers;
static bool g_curl_initialized;

static char g_body[BENCH_HTTP_BODY_MAX + 1];
static size_t g_body_len;
static bool g_body_too_large;

static char g_auth_value[CFG_TOKEN_MAX + 8];
static char g_auth_line[CFG_TOKEN_MAX + 8 + 16];

/* Per-key last failure, so a persistent problem is logged only once. */
typedef struct {
    bool failed;
    char reason[64];
} fetch_status_t;

static fetch_status_t g_fetch_status[SD_KEY_COUNT];

static bool g_token_rejected_printed;

/* Why the last state fetch failed; lets the caller pick the warning text. */
typedef struct {
    int http_code;        /* 0 when no response arrived */
    CURLcode curl_code;   /* CURLE_OK unless libcurl itself failed */
    bool body_too_large;
    bool bad_response;    /* 200 but the JSON did not parse */
} http_result_t;

static void on_sigint(int sig)
{
    (void)sig;
    g_stop = 1;
}

static int read_clock_ms(uint32_t *out)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return -1;
    }
    *out = (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
    return 0;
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

static void release_hid(void)
{
    if (hid_exit() != 0) {
        fprintf(stderr, "warning: hid_exit failed\n");
    }
}

/* The device wants each 1024-byte image packet as one HID write. */
static int bench_write(void *ctx, const uint8_t *data, size_t len)
{
    hid_device *dev = (hid_device *)ctx;
    int written = hid_write(dev, data, len);

    return written == (int)len ? 0 : -1;
}

static int configure_deck(hid_device *dev)
{
    uint8_t report[SD_FEATURE_REPORT_SIZE];

    if (sd_build_reset_report(report, sizeof report) != SD_FEATURE_REPORT_SIZE ||
        send_feature(dev, report, "reset") != 0) {
        return -1;
    }
    if (sd_build_brightness_report(BENCH_BRIGHTNESS, report, sizeof report) !=
            SD_FEATURE_REPORT_SIZE ||
        send_feature(dev, report, "brightness") != 0) {
        return -1;
    }
    return 0;
}

static void print_config_summary(void)
{
    printf("Home Assistant: %s\n", g_config.ha_url);

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        const key_def_t *def = &g_config.keys[key];

        if (def->kind == KEY_NONE) {
            continue;
        }
        printf("key %u: %s %s\n", (unsigned)key + 1, key_kind_name(def->kind),
               def->entity_id);
    }
    fflush(stdout);
}

/* Read and parse the whole config file. The text buffer is static to keep it off the stack. */
static int load_config(const char *path)
{
    static char text[BENCH_CONFIG_MAX + 1];
    char err[128];
    FILE *file = fopen(path, "rb");

    if (file == NULL) {
        fprintf(stderr, "config %s: %s\n", path, strerror(errno));
        return -1;
    }

    size_t len = fread(text, 1, sizeof text, file);
    if (ferror(file)) {
        fprintf(stderr, "config %s: read failed\n", path);
        fclose(file);
        return -1;
    }
    if (fclose(file) != 0) {
        fprintf(stderr, "config %s: close failed\n", path);
        return -1;
    }
    if (len > BENCH_CONFIG_MAX) {
        fprintf(stderr, "config too large\n");
        return -1;
    }
    text[len] = '\0';

    if (deck_config_parse(text, &g_config, err, sizeof err) != 0) {
        fprintf(stderr, "config %s: %s\n", path, err);
        return -1;
    }

    print_config_summary();
    return 0;
}

/* Build the one Authorization header value used by every request. Never print it. */
static int prepare_auth(const char *path)
{
    if (ha_auth_header(g_config.ha_token, g_auth_value, sizeof g_auth_value) < 0) {
        fprintf(stderr, "config %s: ha_token must be printable ASCII without spaces\n", path);
        return -1;
    }

    int written = snprintf(g_auth_line, sizeof g_auth_line, "Authorization: %s",
                           g_auth_value);
    if (written < 0 || (size_t)written >= sizeof g_auth_line) {
        fprintf(stderr, "config %s: ha_token too long\n", path);
        return -1;
    }
    return 0;
}

static size_t body_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    (void)userdata;

    if (nmemb != 0 && size > SIZE_MAX / nmemb) {
        g_body_too_large = true;
        return 0;
    }

    size_t len = size * nmemb;

    if (len > BENCH_HTTP_BODY_MAX - g_body_len) {
        g_body_too_large = true;
        return 0;
    }
    memcpy(g_body + g_body_len, ptr, len);
    g_body_len += len;
    return len;
}

static int set_long_option(CURLoption option, long value, http_result_t *result)
{
    result->curl_code = curl_easy_setopt(g_curl, option, value);
    return result->curl_code == CURLE_OK ? 0 : -1;
}

static int set_ptr_option(CURLoption option, void *value, http_result_t *result)
{
    result->curl_code = curl_easy_setopt(g_curl, option, value);
    return result->curl_code == CURLE_OK ? 0 : -1;
}

static void http_cleanup(void)
{
    if (g_headers != NULL) {
        curl_slist_free_all(g_headers);
        g_headers = NULL;
    }
    if (g_curl != NULL) {
        curl_easy_cleanup(g_curl);
        g_curl = NULL;
    }
    if (g_curl_initialized) {
        curl_global_cleanup();
        g_curl_initialized = false;
    }
}

static int http_setup(void)
{
    CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);

    if (rc != CURLE_OK) {
        fprintf(stderr, "curl_global_init: %s\n", curl_easy_strerror(rc));
        return -1;
    }
    g_curl_initialized = true;

    g_curl = curl_easy_init();
    if (g_curl == NULL) {
        fprintf(stderr, "curl_easy_init failed\n");
        return -1;
    }

    if (curl_easy_setopt(g_curl, CURLOPT_CONNECTTIMEOUT, 2L) != CURLE_OK ||
        curl_easy_setopt(g_curl, CURLOPT_TIMEOUT, 3L) != CURLE_OK ||
        curl_easy_setopt(g_curl, CURLOPT_WRITEFUNCTION, body_write_cb) != CURLE_OK) {
        fprintf(stderr, "curl_easy_setopt failed\n");
        return -1;
    }

    g_headers = curl_slist_append(NULL, g_auth_line);
    if (g_headers == NULL) {
        fprintf(stderr, "curl_slist_append failed\n");
        return -1;
    }

    struct curl_slist *with_content_type =
        curl_slist_append(g_headers, "Content-Type: application/json");
    if (with_content_type == NULL) {
        fprintf(stderr, "curl_slist_append failed\n");
        return -1;
    }
    g_headers = with_content_type;

    if (curl_easy_setopt(g_curl, CURLOPT_HTTPHEADER, g_headers) != CURLE_OK) {
        fprintf(stderr, "curl_easy_setopt failed\n");
        return -1;
    }
    return 0;
}

/* Run one request on the shared handle. Returns the HTTP status, or -1 on transport/option failure. */
static int run_request(char *url, char *post_body, http_result_t *result)
{
    memset(result, 0, sizeof *result);
    g_body_len = 0;
    g_body[0] = '\0';
    g_body_too_large = false;

    if (set_ptr_option(CURLOPT_URL, url, result) != 0) {
        return -1;
    }

    if (post_body == NULL) {
        if (set_long_option(CURLOPT_HTTPGET, 1L, result) != 0) {
            return -1;
        }
    } else {
        if (set_long_option(CURLOPT_POST, 1L, result) != 0 ||
            set_ptr_option(CURLOPT_POSTFIELDS, post_body, result) != 0 ||
            set_long_option(CURLOPT_POSTFIELDSIZE, (long)strlen(post_body), result) != 0) {
            return -1;
        }
    }

    CURLcode rc = curl_easy_perform(g_curl);
    result->curl_code = rc;
    if (rc != CURLE_OK) {
        result->body_too_large = g_body_too_large;
        return -1;
    }

    long http_code = 0;
    rc = curl_easy_getinfo(g_curl, CURLINFO_RESPONSE_CODE, &http_code);
    if (rc != CURLE_OK) {
        result->curl_code = rc;
        return -1;
    }

    g_body[g_body_len] = '\0';
    result->http_code = (int)http_code;
    return result->http_code;
}

static int build_url(const char *path, char *out, size_t size)
{
    int written = snprintf(out, size, "%s%s", g_config.ha_url, path);

    return (written > 0 && (size_t)written < size) ? 0 : -1;
}

/* GET the key's state. Returns 200 on success, the HTTP code on other responses, or -1. */
static int http_get_state(const key_def_t *def, ha_state_t *state, http_result_t *result)
{
    char path[HA_PATH_MAX];
    char url[CFG_URL_MAX + HA_PATH_MAX];

    if (ha_state_path(def->entity_id, path, sizeof path) < 0 ||
        build_url(path, url, sizeof url) != 0) {
        memset(result, 0, sizeof *result);
        result->bad_response = true;
        return -1;
    }

    int code = run_request(url, NULL, result);
    if (code != 200) {
        return code;
    }

    if (ha_parse_state(g_body, g_body_len, state) != 0) {
        result->bad_response = true;
        return -1;
    }
    return 200;
}

/* POST a service call. Returns the HTTP status, or -1. */
static int http_call(const key_action_t *action, const char *entity_id)
{
    char path[HA_PATH_MAX];
    char body[HA_BODY_MAX];
    char url[CFG_URL_MAX + HA_PATH_MAX];
    http_result_t result;

    if (ha_service_request(action->domain, action->service, entity_id,
                           path, sizeof path, body, sizeof body) < 0 ||
        build_url(path, url, sizeof url) != 0) {
        fprintf(stderr, "cannot build request for %s\n", entity_id);
        return -1;
    }

    int code = run_request(url, body, &result);
    if (code < 0) {
        if (result.body_too_large) {
            fprintf(stderr, "response too large\n");
        } else if (result.curl_code != CURLE_OK) {
            fprintf(stderr, "curl: %s\n", curl_easy_strerror(result.curl_code));
        }
    }
    return code;
}

static void describe_failure(const http_result_t *result, char *out, size_t size)
{
    if (result->body_too_large) {
        snprintf(out, size, "response too large");
    } else if (result->curl_code != CURLE_OK) {
        snprintf(out, size, "curl: %s", curl_easy_strerror(result->curl_code));
    } else if (result->bad_response || result->http_code == 200) {
        snprintf(out, size, "bad response");
    } else {
        snprintf(out, size, "HTTP %d", result->http_code);
    }
}

static void print_token_rejected_once(void)
{
    if (!g_token_rejected_printed) {
        fprintf(stderr, "Home Assistant rejected the token (401). Check ha_token.\n");
        g_token_rejected_printed = true;
    }
}

static void mark_unavailable(key_runtime_t *runtime)
{
    memset(&runtime->state, 0, sizeof runtime->state);
    snprintf(runtime->state.state, sizeof runtime->state.state, "unavailable");
    runtime->have_state = true;
}

static void report_fetch_failure(uint8_t key, const http_result_t *result)
{
    char reason[64];
    fetch_status_t *status = &g_fetch_status[key];

    describe_failure(result, reason, sizeof reason);
    if (status->failed && strcmp(status->reason, reason) == 0) {
        return;
    }

    fprintf(stderr, "key %u %s: %s\n", (unsigned)key + 1,
            g_config.keys[key].entity_id, reason);
    status->failed = true;
    snprintf(status->reason, sizeof status->reason, "%s", reason);
}

static void poll_key(uint8_t key)
{
    const key_def_t *def = &g_config.keys[key];
    key_runtime_t *runtime = &g_runtime[key];
    ha_state_t state;
    http_result_t result;

    int code = http_get_state(def, &state, &result);

    if (code == 200) {
        runtime->state = state;
        runtime->have_state = true;
        g_fetch_status[key].failed = false;
        g_fetch_status[key].reason[0] = '\0';
        return;
    }

    mark_unavailable(runtime);
    if (result.http_code == 401) {
        print_token_rejected_once();
    }
    report_fetch_failure(key, &result);
}

static void poll_all(void)
{
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (key_view_needs_state(&g_config.keys[key])) {
            poll_key(key);
        }
    }
    fflush(stdout);
}

/* Every key that needs a state, in key order, without duplicate entities. */
static const char *g_ws_entity_ids[SD_KEY_COUNT];
static size_t g_ws_entity_count;

static void collect_ws_entities(void)
{
    g_ws_entity_count = 0;

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        const key_def_t *def = &g_config.keys[key];

        if (!key_view_needs_state(def)) {
            continue;
        }

        bool seen = false;
        for (size_t i = 0; i < g_ws_entity_count; i++) {
            if (strcmp(g_ws_entity_ids[i], def->entity_id) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }
        g_ws_entity_ids[g_ws_entity_count++] = def->entity_id;
    }
}

static void ws_on_line(void *ctx, const char *line)
{
    (void)ctx;
    printf("ws: %s\n", line);
    fflush(stdout);
}

/* A pushed state replaces the runtime of every key that shows this entity. */
static void ws_on_state(void *ctx, const char *entity_id, const ha_state_t *state)
{
    (void)ctx;

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (g_config.keys[key].kind == KEY_NONE) {
            continue;
        }
        if (strcmp(g_config.keys[key].entity_id, entity_id) != 0) {
            continue;
        }

        g_runtime[key].state = *state;
        g_runtime[key].have_state = true;
        g_fetch_status[key].failed = false;
        g_fetch_status[key].reason[0] = '\0';
    }
}

/* Remember a WebSocket call until its result arrives; overwrite the oldest when full. */
static void remember_ws_call(int id, uint8_t key, const key_action_t *action, uint32_t now)
{
    ws_call_t *slot = NULL;

    for (size_t i = 0; i < BENCH_WS_CALLS; i++) {
        if (!g_ws_calls[i].active) {
            slot = &g_ws_calls[i];
            break;
        }
    }
    if (slot == NULL) {
        int32_t oldest_age = -1;

        for (size_t i = 0; i < BENCH_WS_CALLS; i++) {
            int32_t age = (int32_t)(now - g_ws_calls[i].press_ms);
            if (age > oldest_age) {
                oldest_age = age;
                slot = &g_ws_calls[i];
            }
        }
    }

    slot->active = true;
    slot->id = id;
    slot->key = key;
    slot->press_ms = now;
    snprintf(slot->domain, sizeof slot->domain, "%s", action->domain);
    snprintf(slot->service, sizeof slot->service, "%s", action->service);
}

/* Find and release the entry for this call id. Returns false when it is not ours. */
static bool take_ws_call(int id, ws_call_t *out)
{
    for (size_t i = 0; i < BENCH_WS_CALLS; i++) {
        if (g_ws_calls[i].active && g_ws_calls[i].id == id) {
            *out = g_ws_calls[i];
            g_ws_calls[i].active = false;
            return true;
        }
    }
    return false;
}

static void ws_on_result(void *ctx, int id, bool success, const char *error)
{
    (void)ctx;

    ws_call_t call;
    if (!take_ws_call(id, &call)) {
        return;
    }

    uint32_t now = 0;
    if (read_clock_ms(&now) != 0) {
        now = call.press_ms;
    }
    uint32_t elapsed = now - call.press_ms;
    const char *entity = g_config.keys[call.key].entity_id;

    if (success) {
        printf("key %u: %s.%s %s -> ok (%u ms)\n", (unsigned)call.key + 1, call.domain,
               call.service, entity, (unsigned)elapsed);
    } else {
        printf("key %u: %s.%s %s -> failed: %s (%u ms)\n", (unsigned)call.key + 1,
               call.domain, call.service, entity, error[0] != '\0' ? error : "unknown",
               (unsigned)elapsed);
        key_view_press_failed(&g_runtime[call.key]);
    }
    fflush(stdout);
}

static void ws_on_pong(void *ctx)
{
    (void)ctx;
}

/* Start the WebSocket link for every entity the keys need. Returns wsl_start's result. */
static int start_ws_link(void)
{
    collect_ws_entities();
    if (g_ws_entity_count == 0) {
        return 0;
    }

    wsl_callbacks_t callbacks = {
        .on_line = ws_on_line,
        .on_state = ws_on_state,
        .on_result = ws_on_result,
        .on_pong = ws_on_pong,
        .ctx = NULL,
    };

    int rc = wsl_start(g_config.ha_url, g_config.ha_token, g_ws_entity_ids, g_ws_entity_count,
                       &callbacks);
    if (rc == 0) {
        g_ws_started = true;
    }
    return rc;
}

static int draw_key(hid_device *dev, uint8_t key, const key_look_t *look)
{
    if (sd_draw_key(&g_draw, key, look->bg, look->label, bench_write, dev) != 0) {
        fprintf(stderr, "draw key %u failed\n", (unsigned)key + 1);
        return -1;
    }
    return 0;
}

static int draw_initial(hid_device *dev)
{
    uint32_t now = 0;

    if (read_clock_ms(&now) != 0) {
        fprintf(stderr, "clock_gettime failed\n");
        return -1;
    }

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        key_look_t look;

        key_view_look(&g_config.keys[key], &g_runtime[key], now, &look);
        if (draw_key(dev, key, &look) != 0) {
            return -1;
        }
        g_last_look[key] = look;
    }
    return 0;
}

static int redraw_keys(hid_device *dev, uint32_t now)
{
    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        key_look_t look;

        (void)key_view_expire(&g_runtime[key], now);
        key_view_look(&g_config.keys[key], &g_runtime[key], now, &look);
        if (memcmp(&look, &g_last_look[key], sizeof look) == 0) {
            continue;
        }
        if (draw_key(dev, key, &look) != 0) {
            return -1;
        }
        g_last_look[key] = look;
    }
    return 0;
}

/* Draw one key from the current state at once, so a press flash shows without waiting for HA. */
static int redraw_key(hid_device *dev, uint8_t key, uint32_t now)
{
    key_look_t look;

    key_view_look(&g_config.keys[key], &g_runtime[key], now, &look);
    if (draw_key(dev, key, &look) != 0) {
        return -1;
    }
    g_last_look[key] = look;
    return 0;
}

static void handle_press(hid_device *dev, uint8_t key, uint32_t now)
{
    const key_def_t *def = &g_config.keys[key];
    key_action_t action;

    int rc = key_view_press(def, &g_runtime[key], now, &action);
    if (rc < 0) {
        fprintf(stderr, "key %u: cannot handle press\n", (unsigned)key + 1);
        return;
    }

    if (redraw_key(dev, key, now) != 0) {
        fprintf(stderr, "warning: redrawing key %u failed\n", (unsigned)key + 1);
    }
    if (rc == 0) {
        return;
    }

    int ws_id = wsl_call(action.domain, action.service, def->entity_id);
    if (ws_id > 0) {
        remember_ws_call(ws_id, key, &action, now);
        printf("key %u: %s.%s %s -> sent (ws)\n", (unsigned)key + 1, action.domain,
               action.service, def->entity_id);
        fflush(stdout);
        return;
    }

    int code = http_call(&action, def->entity_id);
    printf("key %u: %s.%s %s -> HTTP %d\n", (unsigned)key + 1, action.domain,
           action.service, def->entity_id, code);
    if (code < 200 || code >= 300) {
        key_view_press_failed(&g_runtime[key]);
    }
    if (code == 401) {
        print_token_rejected_once();
    }
    fflush(stdout);

    /* Show the result of the call quickly instead of waiting for the next poll. */
    g_next_poll_ms = now + BENCH_REPOLL_MS;
}

static void handle_key_report(hid_device *dev, const uint8_t *report, size_t len,
                              bool prev[SD_KEY_COUNT], uint32_t now)
{
    bool current[SD_KEY_COUNT];

    if (sd_parse_key_report(report, len, current) != 0) {
        fprintf(stderr, "warning: ignoring unparsable key report (%d bytes)\n", (int)len);
        return;
    }

    sd_key_event_t events[SD_KEY_COUNT];
    int count = sd_diff_keys(prev, current, events, SD_KEY_COUNT);
    if (count < 0) {
        fprintf(stderr, "warning: could not compare key states\n");
        return;
    }

    for (int i = 0; i < count; i++) {
        if (events[i].pressed) {
            handle_press(dev, events[i].key, now);
        }
    }
    memcpy(prev, current, sizeof current);
}

static void blank_keys(hid_device *dev)
{
    rgb_t black = {0, 0, 0};

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        if (sd_draw_key(&g_draw, key, black, NULL, bench_write, dev) != 0) {
            fprintf(stderr, "warning: clearing key %u failed\n", (unsigned)key + 1);
        }
    }
}

static void run_loop(hid_device *dev)
{
    bool prev[SD_KEY_COUNT] = {false};
    uint8_t input[BENCH_READ_SIZE];
    bool was_live = false;

    /* Due immediately: the HTTP poll runs whenever the WebSocket link is not live. */
    if (read_clock_ms(&g_next_poll_ms) != 0) {
        fprintf(stderr, "clock_gettime failed\n");
        return;
    }

    while (!g_stop) {
        uint32_t now = 0;

        if (read_clock_ms(&now) != 0) {
            fprintf(stderr, "clock_gettime failed\n");
            break;
        }

        int len = hid_read_timeout(dev, input, sizeof input, BENCH_READ_TIMEOUT_MS);
        if (len < 0) {
            fprintf(stderr, "read failed: ");
            print_hid_error(dev);
            break;
        }
        if (len > 0) {
            handle_key_report(dev, input, (size_t)len, prev, now);
        }

        if (read_clock_ms(&now) != 0) {
            fprintf(stderr, "clock_gettime failed\n");
            break;
        }

        if (g_ws_started) {
            /* ws_link schedules retries on the full 64-bit monotonic clock, not the 32-bit one. */
            struct timespec ts;
            if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
                (void)wsl_step((int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000, 0);
            }
        }

        bool live = wsl_live();
        if (was_live && !live) {
            /* The link just dropped: show fresh states right away. */
            g_next_poll_ms = now;
        }
        was_live = live;

        if (!live && (int32_t)(now - g_next_poll_ms) >= 0) {
            poll_all();

            uint32_t after_poll = 0;
            if (read_clock_ms(&after_poll) == 0) {
                now = after_poll;
            }
            g_next_poll_ms = now + BENCH_POLL_MS;
        }

        if (redraw_keys(dev, now) != 0) {
            break;
        }
    }
}

static int parse_args(int argc, char **argv, const char **path, char *buf, size_t size)
{
    if (argc > 2) {
        fprintf(stderr, "usage: %s [config_path]\n", argv[0]);
        return -1;
    }
    if (argc == 2) {
        *path = argv[1];
        return 0;
    }

    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0') {
        fprintf(stderr, "HOME is not set; pass the config path\n");
        return -1;
    }

    int written = snprintf(buf, size, "%s/.config/deckhand/deckhand.conf", home);
    if (written < 0 || (size_t)written >= size) {
        fprintf(stderr, "config path too long\n");
        return -1;
    }
    *path = buf;
    return 0;
}

int main(int argc, char **argv)
{
    const char *config_path = NULL;
    char path_buf[BENCH_PATH_MAX];

    if (parse_args(argc, argv, &config_path, path_buf, sizeof path_buf) != 0) {
        return 1;
    }
    if (load_config(config_path) != 0) {
        return 1;
    }
    if (prepare_auth(config_path) != 0) {
        return 1;
    }

    int ws_rc = start_ws_link();
    if (ws_rc == -3) {
        printf("websocket: https not supported, using HTTP polling only\n");
        fflush(stdout);
    } else if (ws_rc < 0) {
        fprintf(stderr, "websocket: cannot start, using HTTP polling only\n");
    }

    if (http_setup() != 0) {
        http_cleanup();
        return 1;
    }
    if (signal(SIGINT, on_sigint) == SIG_ERR) {
        fprintf(stderr, "cannot install SIGINT handler\n");
        http_cleanup();
        return 1;
    }
    if (hid_init() != 0) {
        fprintf(stderr, "hid_init failed\n");
        http_cleanup();
        return 1;
    }

    hid_device *dev = NULL;
    if (open_deck(&dev) != 0) {
        release_hid();
        http_cleanup();
        return 1;
    }
    if (configure_deck(dev) != 0) {
        hid_close(dev);
        release_hid();
        http_cleanup();
        return 1;
    }
    if (draw_initial(dev) != 0) {
        blank_keys(dev);
        hid_close(dev);
        release_hid();
        http_cleanup();
        return 1;
    }

    run_loop(dev);

    wsl_stop();
    blank_keys(dev);
    hid_close(dev);
    release_hid();
    http_cleanup();
    printf("bye\n");
    fflush(stdout);
    return 0;
}
