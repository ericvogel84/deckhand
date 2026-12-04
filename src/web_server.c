/*
 * T-021: settings page and JSON API over HTTP on the home network.
 *
 * Follows tools/webdev/webdev.c: the same routes, status codes and error
 * texts, so web/settings.html and web/settings.js work unchanged. All JSON
 * comes from deck_core (web_api.h, ha_api.h); only {"ok":true} and
 * {"error":"..."} are built here. The two page files are embedded by
 * src/CMakeLists.txt (EMBED_TXTFILES).
 *
 * One esp_http_server task handles one request at a time, so the scratch
 * buffers below are static and the handler is a single wildcard route that
 * does its own method/route matching.
 */
#include "web_server.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"

#include "deck_config.h"
#include "ha_api.h"
#include "ha_client.h"
#include "ha_link.h"
#include "key_jpeg.h"
#include "net_wifi.h"
#include "settings_store.h"
#include "web_api.h"

static const char *TAG = "web";

#define WEB_BODY_MAX      (CFG_TEXT_MAX * 2)
#define WEB_JSON_MAX      (CFG_TEXT_MAX * 2)
#define WEB_QUERY_MAX     256
#define WEB_MESSAGE_MAX   256
#define WEB_ERROR_JSON_MAX 320
#define WEB_SCAN_MAX      32

/* GET /api/preview.jpg: one key, drawn like the deck (T-050). */
#define WEB_PREVIEW_JPEG_MAX KEY_JPEG_MAX_SIZE   /* same room as the deck draw */
#define WEB_SUN_CACHE_MS     60000
#define WEB_SUN_ENTITY       "sun.sun"

/* The page and its script, embedded in the firmware. */
extern const char settings_html_start[] asm("_binary_settings_html_start");
extern const char settings_html_end[] asm("_binary_settings_html_end");
extern const char settings_js_start[] asm("_binary_settings_js_start");
extern const char settings_js_end[] asm("_binary_settings_js_end");
extern const char setup_html_start[] asm("_binary_setup_html_start");
extern const char setup_html_end[] asm("_binary_setup_html_end");

/* The settings the server works from; changed only by a restart after a save. */
static deck_config_t s_config;
/* POST /api/config result, kept off the httpd task stack. */
static deck_config_t s_updated;

static char s_body[WEB_BODY_MAX + 1];
static char s_json[WEB_JSON_MAX];
static char s_query[WEB_QUERY_MAX];
static char s_message[WEB_MESSAGE_MAX];

/* GET /api/wifi/scan scratch, kept off the httpd task stack. */
static wifi_ap_record_t s_scan_records[WEB_SCAN_MAX];
static web_wifi_net_t s_scan_nets[WEB_SCAN_MAX];

/* The sun state for the Automatic theme (T-050): read at most once a minute. */
static char s_sun_state[HA_STATE_MAX];
static uint32_t s_sun_fetched_ms;
static bool s_sun_fetched;

static bool s_running;
static bool s_url_logged;
/* Setup mode: GET / redirects to the setup page. Set before start. */
static bool s_setup_mode;
/* GET /api/status: changes on every start, so the page can see a restart. */
static uint32_t s_boot_id;

/* ---------- responses ---------- */

static const char *status_text(int code)
{
    switch (code) {
    case 200: return "OK";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    default: return "Error";
    }
}

/* Escape a string for a JSON object value. Bounded; -1 if out is too small. */
static int json_escape(const char *src, char *out, size_t size)
{
    size_t used = 0;

    for (const unsigned char *ch = (const unsigned char *)src; *ch != '\0'; ch++) {
        char buffer[7];
        const char *piece = buffer;

        switch (*ch) {
        case '"': piece = "\\\""; break;
        case '\\': piece = "\\\\"; break;
        case '\n': piece = "\\n"; break;
        case '\r': piece = "\\r"; break;
        case '\t': piece = "\\t"; break;
        default:
            if (*ch < 0x20) {
                (void)snprintf(buffer, sizeof buffer, "\\u%04x", (unsigned)*ch);
            } else {
                buffer[0] = (char)*ch;
                buffer[1] = '\0';
            }
            break;
        }

        size_t piece_len = strlen(piece);
        if (used + piece_len + 1 > size) {
            return -1;
        }
        memcpy(out + used, piece, piece_len);
        used += piece_len;
    }
    out[used] = '\0';
    return 0;
}

static void send_body(httpd_req_t *req, int code, const char *type, const char *body,
                      size_t len)
{
    char status[64];
    int written = snprintf(status, sizeof status, "%d %s", code, status_text(code));

    if (written < 0 || (size_t)written >= sizeof status) {
        ESP_LOGE(TAG, "the status line for %d is too long", code);
        (void)httpd_resp_send_500(req);
        return;
    }
    if (httpd_resp_set_status(req, status) != ESP_OK ||
        httpd_resp_set_type(req, type) != ESP_OK) {
        ESP_LOGW(TAG, "setting the response headers failed");
    }
    if (httpd_resp_send(req, body, (ssize_t)len) != ESP_OK) {
        ESP_LOGW(TAG, "sending the response failed");
    }
}

static void send_json(httpd_req_t *req, int code, const char *body, size_t len)
{
    send_body(req, code, "application/json", body, len);
}

static void send_error(httpd_req_t *req, int code, const char *message)
{
    char escaped[WEB_MESSAGE_MAX];
    char body[WEB_ERROR_JSON_MAX];
    int written;

    if (json_escape(message, escaped, sizeof escaped) != 0) {
        (void)snprintf(escaped, sizeof escaped, "%s", "error");
    }

    written = snprintf(body, sizeof body, "{\"error\":\"%s\"}", escaped);
    if (written < 0 || (size_t)written >= sizeof body) {
        static const char fallback[] = "{\"error\":\"error\"}";

        send_json(req, code, fallback, sizeof fallback - 1);
        return;
    }
    send_json(req, code, body, (size_t)written);
}

static void send_errorf(httpd_req_t *req, int code, const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    (void)vsnprintf(s_message, sizeof s_message, fmt, args);
    va_end(args);

    send_error(req, code, s_message);
}

/* Setup mode: there are no settings to show yet, so send the browser to /setup. */
static void redirect_to_setup(httpd_req_t *req)
{
    char status[64];
    int written = snprintf(status, sizeof status, "%d %s", 302, status_text(302));

    if (written < 0 || (size_t)written >= sizeof status) {
        ESP_LOGE(TAG, "the status line for %d is too long", 302);
        (void)httpd_resp_send_500(req);
        return;
    }
    if (httpd_resp_set_status(req, status) != ESP_OK ||
        httpd_resp_set_hdr(req, "Location", "/setup") != ESP_OK) {
        ESP_LOGW(TAG, "setting the redirect headers failed");
    }
    if (httpd_resp_send(req, NULL, 0) != ESP_OK) {
        ESP_LOGW(TAG, "sending the redirect failed");
    }
}

/* ---------- routing helpers ---------- */

/* req->uri keeps the query string; compare only the path part. */
static bool uri_is(const httpd_req_t *req, const char *path)
{
    const char *query = strchr(req->uri, '?');
    size_t len = query == NULL ? strlen(req->uri) : (size_t)(query - req->uri);

    return len == strlen(path) && strncmp(req->uri, path, len) == 0;
}

static int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

/* Percent-decode in place. '+' is left alone, as the device API expects. */
static void percent_decode(char *text)
{
    char *out = text;

    for (const char *in = text; *in != '\0';) {
        int high = in[0] == '%' ? hex_value(in[1]) : -1;
        int low = high >= 0 ? hex_value(in[2]) : -1;

        if (high >= 0 && low >= 0) {
            *out++ = (char)(high * 16 + low);
            in += 3;
        } else {
            *out++ = *in++;
        }
    }
    *out = '\0';
}

/* 1 and the decoded value when found, 0 when missing, -1 when too long. */
static int query_value(const char *query, const char *name, char *out, size_t size)
{
    size_t name_len = strlen(name);
    const char *p = query;

    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t item_len = amp == NULL ? strlen(p) : (size_t)(amp - p);

        if (item_len > name_len && p[name_len] == '=' &&
            memcmp(p, name, name_len) == 0) {
            size_t value_len = item_len - name_len - 1;

            if (value_len >= size) {
                return -1;
            }
            memcpy(out, p + name_len + 1, value_len);
            out[value_len] = '\0';
            percent_decode(out);
            return 1;
        }

        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }
    return 0;
}

/* Read ?entity=... from the request. Same answers as webdev's query_value. */
static int request_entity(httpd_req_t *req, char *out, size_t size)
{
    esp_err_t err = httpd_req_get_url_query_str(req, s_query, sizeof s_query);

    if (err == ESP_ERR_NOT_FOUND) {
        s_query[0] = '\0';
    } else if (err != ESP_OK) {
        ESP_LOGW(TAG, "the query string is too long or malformed");
        return 0;
    }
    return query_value(s_query, "entity", out, size);
}

/* ---------- request body ---------- */

/*
 * Read the whole body into s_body. Returns its length, or -1 when a reply
 * (413 or 400) has already been sent.
 */
static int read_body(httpd_req_t *req)
{
    size_t total = req->content_len;
    size_t have = 0;

    if (total > WEB_BODY_MAX) {
        send_error(req, 413, "too large");
        return -1;
    }

    while (have < total) {
        int got = httpd_req_recv(req, s_body + have, total - have);

        if (got == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (got <= 0) {
            ESP_LOGW(TAG, "reading the request body failed (%d)", got);
            send_error(req, 400, "bad request");
            return -1;
        }
        have += (size_t)got;
    }
    s_body[have] = '\0';
    return (int)have;
}

/* ---------- endpoint handlers ---------- */

static void serve_page(httpd_req_t *req)
{
    size_t len = (size_t)(settings_html_end - settings_html_start) - 1;  /* EMBED_TXTFILES adds a NUL */

    send_body(req, 200, "text/html", settings_html_start, len);
}

static void serve_page_script(httpd_req_t *req)
{
    size_t len = (size_t)(settings_js_end - settings_js_start) - 1;  /* EMBED_TXTFILES adds a NUL */

    send_body(req, 200, "application/javascript", settings_js_start, len);
}

/* GET /setup: the first-run page (T-022b). It shares settings.js with the settings page. */
static void serve_setup_page(httpd_req_t *req)
{
    size_t len = (size_t)(setup_html_end - setup_html_start) - 1;  /* EMBED_TXTFILES adds a NUL */

    send_body(req, 200, "text/html", setup_html_start, len);
}

static void serve_config_get(httpd_req_t *req)
{
    int len = web_config_to_json(&s_config, s_json, sizeof s_json);

    if (len < 0) {
        send_error(req, 500, "could not build settings JSON");
        return;
    }
    send_json(req, 200, s_json, (size_t)len);
}

static void serve_config_post(httpd_req_t *req)
{
    int len = read_body(req);

    if (len < 0) {
        return;
    }

    if (web_config_from_json(s_body, (size_t)len, &s_config, &s_updated, s_message,
                             sizeof s_message) != 0) {
        send_error(req, 400, s_message[0] != '\0' ? s_message : "bad request");
        return;
    }

    if (settings_store_apply(&s_updated) != 0) {
        send_error(req, 500, "could not save settings");
        return;
    }

    /* The device restarts shortly; answer from the saved settings meanwhile. */
    s_config = s_updated;
    send_json(req, 200, "{\"ok\":true}", sizeof "{\"ok\":true}" - 1);
}

/*
 * GET one entity's state from Home Assistant. A missing entity is a 404 when
 * the caller can act on it (the settings page says "not found"); every other
 * failure stays a 502.
 */
static int fetch_state(httpd_req_t *req, const char *entity_id, ha_state_t *state,
                       bool missing_is_404)
{
    int status = ha_client_get_state(entity_id, state, s_message, sizeof s_message);

    if (status == 200) {
        return 0;
    }
    if (status == 404 && missing_is_404) {
        send_error(req, 404, "not found in Home Assistant");
        return -1;
    }
    send_error(req, 502, s_message[0] != '\0' ? s_message
                                              : "could not read Home Assistant status");
    return -1;
}

static void serve_state(httpd_req_t *req)
{
    char entity[WEB_QUERY_MAX];
    ha_state_t state;
    int found = request_entity(req, entity, sizeof entity);

    if (found != 1 || !ha_valid_entity_id(entity)) {
        send_error(req, 400, "bad entity id");
        return;
    }

    if (fetch_state(req, entity, &state, true) != 0) {
        return;
    }

    int len = web_state_to_json(&state, s_json, sizeof s_json);

    if (len < 0) {
        send_error(req, 500, "could not build state JSON");
        return;
    }
    send_json(req, 200, s_json, (size_t)len);
}

/* What a 409 message calls the key: "the lock", "the cover", or "it". */
static const char *press_subject(key_kind_t kind)
{
    switch (kind) {
    case KEY_LOCK:
        return "the lock";
    case KEY_COVER:
        return "the cover";
    default:
        return "it";
    }
}

static void serve_press(httpd_req_t *req)
{
    key_def_t key;
    bool confirm = false;
    ha_state_t state;
    key_action_t action;
    int len = read_body(req);

    if (len < 0) {
        return;
    }

    if (web_press_from_json(s_body, (size_t)len, &key, &confirm, s_message,
                            sizeof s_message) != 0) {
        send_error(req, 400, s_message[0] != '\0' ? s_message : "bad request");
        return;
    }

    memset(&state, 0, sizeof state);

    bool needs_state = web_press_needs_state(&key);

    if (needs_state && fetch_state(req, key.entity_id, &state, false) != 0) {
        return;
    }

    int rc = web_press_action(&key, needs_state ? &state : NULL, confirm, &action);

    if (rc == WEB_PRESS_CONFIRM) {
        char escaped_state[WEB_MESSAGE_MAX];
        int written;

        if (json_escape(state.state, escaped_state, sizeof escaped_state) != 0) {
            send_error(req, 500, "could not build response");
            return;
        }
        written = snprintf(s_json, sizeof s_json, "{\"confirm\":\"%s\",\"state\":\"%s\"}",
                           web_press_confirm_word(&key), escaped_state);
        if (written < 0 || (size_t)written >= sizeof s_json) {
            send_error(req, 500, "could not build response");
            return;
        }
        send_json(req, 200, s_json, (size_t)written);
        return;
    }
    if (rc == WEB_PRESS_NOTHING) {
        send_errorf(req, 409, "can't do anything while %s is %s", press_subject(key.kind),
                    state.state);
        return;
    }
    if (rc != WEB_PRESS_CALL) {
        send_error(req, 500, "could not build request");
        return;
    }

    int status = ha_client_call(action.domain, action.service, key.entity_id);

    if (status < 0) {
        send_error(req, 502, "could not reach Home Assistant");
        return;
    }
    if (status < 200 || status >= 300) {
        send_errorf(req, 502, "HTTP %d", status);
        return;
    }

    int written = snprintf(s_json, sizeof s_json, "{\"ok\":true,\"called\":\"%s.%s\"}",
                           action.domain, action.service);

    if (written < 0 || (size_t)written >= sizeof s_json) {
        send_error(req, 500, "could not build response");
        return;
    }

    ESP_LOGI(TAG, "called %s.%s %s", action.domain, action.service, key.entity_id);
    send_json(req, 200, s_json, (size_t)written);
}

/* GET /api/entities streams Home Assistant's entity list (T-021b). */
typedef struct {
    httpd_req_t *req;
    bool started;
} entity_stream_t;

/* One chunk from Home Assistant is one HTTP chunk to the browser. */
static int stream_entity_chunk(void *ctx, const char *data, size_t len)
{
    entity_stream_t *stream = ctx;

    if (!stream->started &&
        httpd_resp_set_type(stream->req, "text/plain; charset=utf-8") != ESP_OK) {
        ESP_LOGW(TAG, "setting the entity list type failed");
        return -1;
    }
    if (httpd_resp_send_chunk(stream->req, data, (ssize_t)len) != ESP_OK) {
        ESP_LOGW(TAG, "sending an entity list chunk failed");
        return -1;
    }
    stream->started = true;
    return 0;
}

static void finish_entities(httpd_req_t *req)
{
    if (httpd_resp_send_chunk(req, NULL, 0) != ESP_OK) {
        ESP_LOGW(TAG, "finishing the entity list failed");
    }
}

static void serve_entities(httpd_req_t *req)
{
    entity_stream_t stream = { .req = req, .started = false };
    const char *body = web_entity_template_body();
    int status = ha_client_stream_template(body, stream_entity_chunk, &stream);

    if (status < 0) {
        if (!stream.started) {
            send_error(req, 502, "could not reach Home Assistant");
            return;
        }
        ESP_LOGW(TAG, "the entity list ended early");
        finish_entities(req);
        return;
    }
    if (status != 200) {
        if (!stream.started) {
            send_errorf(req, 502, "HTTP %d", status);
            return;
        }
        ESP_LOGW(TAG, "the entity list ended after HTTP %d", status);
        finish_entities(req);
        return;
    }
    if (!stream.started) {
        /* Home Assistant answered with an empty body: still a text/plain 200. */
        if (httpd_resp_set_type(req, "text/plain; charset=utf-8") != ESP_OK) {
            ESP_LOGW(TAG, "setting the entity list type failed");
        }
    }
    finish_entities(req);
}

/* Map one scan record to a deck_core network; the SSID is copied with a bound. */
static void map_scan_record(const wifi_ap_record_t *record, web_wifi_net_t *net)
{
    size_t len = 0;

    memset(net, 0, sizeof *net);
    while (len + 1 < sizeof net->ssid && record->ssid[len] != 0) {
        len++;
    }
    memcpy(net->ssid, record->ssid, len);

    net->rssi = record->rssi;
    net->secure = record->authmode != WIFI_AUTH_OPEN;
}

/* GET /api/wifi/scan: one blocking scan, strongest first (T-022). */
static void serve_wifi_scan(httpd_req_t *req)
{
    uint16_t count = WEB_SCAN_MAX;
    esp_err_t err = esp_wifi_scan_start(NULL, true);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "starting the Wi-Fi scan failed: %s", esp_err_to_name(err));
        send_error(req, 503, "scan failed");
        return;
    }

    err = esp_wifi_scan_get_ap_records(&count, s_scan_records);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "reading the Wi-Fi scan failed: %s", esp_err_to_name(err));
        send_error(req, 503, "scan failed");
        return;
    }

    for (uint16_t i = 0; i < count; i++) {
        map_scan_record(&s_scan_records[i], &s_scan_nets[i]);
    }

    int len = web_wifi_scan_to_json(s_scan_nets, count, s_json, sizeof s_json);

    if (len < 0) {
        send_error(req, 500, "could not build scan JSON");
        return;
    }
    send_json(req, 200, s_json, (size_t)len);
}

/* GET /api/status: the deck's own state for the settings page (T-057a). Never asks HA. */
static void serve_status(httpd_req_t *req)
{
    web_status_t status;
    wifi_ap_record_t ap;

    memset(&status, 0, sizeof status);
    status.ha_live = ha_link_live();
    (void)snprintf(status.wifi_ssid, sizeof status.wifi_ssid, "%s", s_config.wifi_ssid);

    if (net_wifi_is_connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        status.has_rssi = true;
        status.rssi = ap.rssi;
    }
    status.boot_id = s_boot_id;

    int len = web_status_to_json(&status, s_json, sizeof s_json);

    if (len < 0) {
        send_error(req, 500, "could not build status JSON");
        return;
    }
    send_json(req, 200, s_json, (size_t)len);
}

/* The sun state for the Automatic theme, refreshed at most once a minute. */
static const char *preview_sun_state(void)
{
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);

    if (!s_sun_fetched || now_ms - s_sun_fetched_ms >= WEB_SUN_CACHE_MS) {
        ha_state_t sun;

        if (ha_client_get_state(WEB_SUN_ENTITY, &sun, s_message, sizeof s_message) == 200) {
            snprintf(s_sun_state, sizeof s_sun_state, "%s", sun.state);
        } else {
            s_sun_state[0] = '\0';
        }
        s_sun_fetched_ms = now_ms;
        s_sun_fetched = true;
    }
    return s_sun_state;
}

/* GET /api/preview.jpg: one key as the deck draws it, as a JPEG (T-050). */
static void serve_preview(httpd_req_t *req)
{
    key_def_t key;
    int theme_id;
    esp_err_t err = httpd_req_get_url_query_str(req, s_query, sizeof s_query);

    if (err == ESP_ERR_NOT_FOUND) {
        s_query[0] = '\0';
    } else if (err != ESP_OK) {
        ESP_LOGW(TAG, "the preview query is too long or malformed");
        send_error(req, 400, "bad preview query");
        return;
    }

    if (web_preview_parse(s_query, &key, &theme_id) != 0) {
        send_error(req, 400, "bad preview query");
        return;
    }

    const key_theme_t *theme = theme_id < 0
                                   ? key_theme((strcmp(preview_sun_state(), "below_horizon") == 0 ? KEY_THEME_NORTH_WOODS : KEY_THEME_RISO_PAPER) /* "auto" in the draft, whatever is saved */)
                                   : key_theme((key_theme_id_t)theme_id);

    if (theme == NULL) {
        send_error(req, 500, "could not pick the preview theme");
        return;
    }

    ha_state_t state;
    bool have_state = false;

    if (key_view_needs_state(&key) &&
        ha_client_get_state(key.entity_id, &state, s_message, sizeof s_message) == 200) {
        have_state = true;
    }

    key_image_t *image = malloc(sizeof *image);
    uint8_t *jpeg = malloc(WEB_PREVIEW_JPEG_MAX);

    if (image == NULL || jpeg == NULL) {
        free(image);
        free(jpeg);
        send_error(req, 503, "not enough memory for the preview");
        return;
    }

    size_t jpeg_len = 0;
    int rc = web_preview_render(&key, have_state ? &state : NULL, theme, image);

    if (rc == 0) {
        rc = key_image_to_jpeg(image, jpeg, WEB_PREVIEW_JPEG_MAX, &jpeg_len);
    }
    free(image);

    if (rc != 0) {
        free(jpeg);
        send_error(req, 500, "could not draw the preview");
        return;
    }

    if (httpd_resp_set_hdr(req, "Cache-Control", "no-store") != ESP_OK) {
        ESP_LOGW(TAG, "setting the preview cache header failed");
    }
    send_body(req, 200, "image/jpeg", (const char *)jpeg, jpeg_len);
    free(jpeg);
}

/* Same routes, methods and error texts as webdev's dispatch(). */
static esp_err_t handle_request(httpd_req_t *req)
{
    if (uri_is(req, "/")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else if (s_setup_mode) {
            redirect_to_setup(req);
        } else {
            serve_page(req);
        }
    } else if (uri_is(req, "/settings.js")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_page_script(req);
        }
    } else if (uri_is(req, "/setup")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_setup_page(req);
        }
    } else if (uri_is(req, "/api/config")) {
        if (req->method == HTTP_GET) {
            serve_config_get(req);
        } else if (req->method == HTTP_POST) {
            serve_config_post(req);
        } else {
            send_error(req, 405, "method not allowed");
        }
    } else if (uri_is(req, "/api/press")) {
        if (req->method != HTTP_POST) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_press(req);
        }
    } else if (uri_is(req, "/api/preview.jpg")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_preview(req);
        }
    } else if (uri_is(req, "/api/state")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_state(req);
        }
    } else if (uri_is(req, "/api/entities")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_entities(req);
        }
    } else if (uri_is(req, "/api/wifi/scan")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_wifi_scan(req);
        }
    } else if (uri_is(req, "/api/status")) {
        if (req->method != HTTP_GET) {
            send_error(req, 405, "method not allowed");
        } else {
            serve_status(req);
        }
    } else {
        send_error(req, 404, "not found");
    }
    return ESP_OK;
}

/* ---------- startup ---------- */

static void log_url(const esp_ip4_addr_t *ip)
{
    ESP_LOGI(TAG, "web: http://" IPSTR "/", IP2STR(ip));
}

/* Announce deckhand.local. Not fatal: the IP address still works. */
static void start_mdns(void)
{
    esp_err_t err = mdns_init();

    if (err == ESP_OK) {
        err = mdns_hostname_set("deckhand");
    }
    if (err == ESP_OK) {
        err = mdns_instance_name_set("deckhand");
    }
    if (err == ESP_OK) {
        err = mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "starting mDNS failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "web: http://deckhand.local/");
}

/* The IP often arrives after net_wifi_start() returns, so log the URL then. */
static void on_ip_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;

    if (base != IP_EVENT || id != IP_EVENT_STA_GOT_IP || data == NULL || !s_running) {
        return;
    }

    const ip_event_got_ip_t *event = data;

    log_url(&event->ip_info.ip);
    s_url_logged = true;
}

static void log_url_if_set(void)
{
    /* Setup mode serves on the access point, whose default IP is 192.168.4.1. */
    const char *ifkey = s_setup_mode ? "WIFI_AP_DEF" : "WIFI_STA_DEF";
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(ifkey);
    esp_netif_ip_info_t info;

    if (netif == NULL) {
        return;
    }
    if (esp_netif_get_ip_info(netif, &info) != ESP_OK || info.ip.addr == 0) {
        return;
    }
    log_url(&info.ip);
    s_url_logged = true;
}

void web_server_set_setup_mode(bool on)
{
    s_setup_mode = on;
}

int web_server_start(const deck_config_t *config)
{
    httpd_config_t server_config = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server = NULL;
    esp_err_t err;

    if (config == NULL) {
        ESP_LOGE(TAG, "no settings to serve");
        return -1;
    }
    s_config = *config;
    s_boot_id = esp_random();

    /* The settings only change with a restart, so a copy is enough. */
    err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                              &on_ip_event, NULL, NULL);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "registering the IP event handler failed: %s",
                 esp_err_to_name(err));
    }

    /* The wildcard handler below does its own route matching. */
    server_config.uri_match_fn = httpd_uri_match_wildcard;
    /* The JPEG encoder needs ~4.5 KB of stack in the preview handler. */
    server_config.stack_size = 10240;
    /* lwIP has 10 sockets; listen + control + 4 clients leaves room for the HA
       websocket and REST calls. A new visitor closes the longest-idle client. */
    server_config.max_open_sockets = 4;
    server_config.lru_purge_enable = true;

    err = httpd_start(&server, &server_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting the web server failed: %s", esp_err_to_name(err));
        return -1;
    }

    start_mdns();

    const httpd_uri_t handler = {
        .uri = "/*",
        .method = HTTP_ANY,
        .handler = &handle_request,
        .user_ctx = NULL,
    };

    err = httpd_register_uri_handler(server, &handler);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "registering the web pages failed: %s", esp_err_to_name(err));
        (void)httpd_stop(server);
        return -1;
    }

    s_running = true;
    if (!s_url_logged) {
        log_url_if_set();
    }
    ESP_LOGI(TAG, "web server started");
    return 0;
}
