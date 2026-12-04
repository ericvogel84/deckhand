/*
 * T-011: Home Assistant REST client for the ESP32.
 *
 * Reuses one esp_http_client handle (and its connection when Home Assistant
 * allows keep-alive), builds every request with the already-tested deck_core
 * helpers, and reads responses into a static buffer so the task stack stays
 * small. The HA task and the web server both call in; a mutex serializes them.
 */
#include "ha_client.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include "deck_config.h"

static const char *TAG = "ha_client";

#define HA_TIMEOUT_MS     3000
#define HA_STREAM_TIMEOUT_MS 15000
#define HA_RESPONSE_MAX   (16 * 1024)
#define HA_URL_MAX        (CFG_URL_MAX + HA_PATH_MAX)
#define HA_HTTP_BUF_SIZE  1024
#define HA_STREAM_BUF_SIZE 512
#define HA_TEMPLATE_PATH  "/api/template"

static char s_base_url[CFG_URL_MAX];
static char s_auth[CFG_TOKEN_MAX + 8];   /* "Bearer " + token */

static esp_http_client_handle_t s_client;

/* One request at a time: the HA task and the web server share this client. */
static SemaphoreHandle_t s_lock;

/* Response body of the latest request. Static: no PSRAM, small task stacks. */
static char s_body[HA_RESPONSE_MAX + 1];
static size_t s_body_len;
static bool s_body_too_large;

/* The streaming request reads the body itself, so the event handler must not copy it too. */
static bool s_streaming;

/* One chunk of a streamed response. Static: the mutex serializes callers. */
static char s_stream_buf[HA_STREAM_BUF_SIZE];

/* Take the client for one whole request. False when it was never set up. */
static bool lock_client(void)
{
    if (s_lock == NULL) {
        return false;
    }
    return xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE;
}

static void unlock_client(void)
{
    (void)xSemaphoreGive(s_lock);
}

static void set_err(char *err, size_t err_size, const char *text)
{
    if (err != NULL && err_size > 0) {
        snprintf(err, err_size, "%s", text);
    }
}

static esp_err_t http_event_handler(esp_http_client_event_t *event)
{
    if (s_streaming) {
        return ESP_OK;
    }
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data_len > 0) {
        size_t len = (size_t)event->data_len;

        if (len > HA_RESPONSE_MAX - s_body_len) {
            /* Keep reading (and discarding) so the connection ends cleanly. */
            s_body_too_large = true;
            return ESP_OK;
        }
        memcpy(s_body + s_body_len, event->data, len);
        s_body_len += len;
    }
    return ESP_OK;
}

static void close_client(void)
{
    if (s_client != NULL) {
        esp_http_client_cleanup(s_client);
        s_client = NULL;
    }
}

static esp_err_t open_client(void)
{
    esp_http_client_config_t config = {
        .url = s_base_url,
        .timeout_ms = HA_TIMEOUT_MS,
        .event_handler = http_event_handler,
        .buffer_size = HA_HTTP_BUF_SIZE,
        .buffer_size_tx = HA_HTTP_BUF_SIZE,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_err_t err;

    if (s_client != NULL) {
        return ESP_OK;
    }

    s_client = esp_http_client_init(&config);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "creating the HTTP client failed");
        return ESP_FAIL;
    }

    err = esp_http_client_set_header(s_client, "Authorization", s_auth);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setting the Authorization header failed: %s", esp_err_to_name(err));
        close_client();
        return err;
    }
    return ESP_OK;
}

static int build_url(const char *path, char *out, size_t size)
{
    int written = snprintf(out, size, "%s%s", s_base_url, path);

    return (written > 0 && (size_t)written < size) ? 0 : -1;
}

static void describe_transport_error(esp_err_t err, int sock_errno,
                                     char *out, size_t size)
{
    if (err == ESP_ERR_HTTP_READ_TIMEOUT || sock_errno == ETIMEDOUT) {
        snprintf(out, size, "timeout");
    } else if (err == ESP_ERR_HTTP_CONNECTION_CLOSED) {
        snprintf(out, size, "connection closed");
    } else if (sock_errno == ECONNREFUSED) {
        snprintf(out, size, "connection refused");
    } else if (sock_errno == ECONNRESET) {
        snprintf(out, size, "connection reset");
    } else if (sock_errno == ENETUNREACH || sock_errno == EHOSTUNREACH) {
        snprintf(out, size, "network unreachable");
    } else {
        snprintf(out, size, "request failed");
    }
}

/*
 * Run one request on the shared handle.
 * Returns the HTTP status, or -1 on transport/option failure. On -1 the
 * handle is discarded so the next call starts with a fresh connection.
 */
static int run_request(const char *url, const char *post_body,
                       char *err, size_t err_size)
{
    esp_err_t rc;

    set_err(err, err_size, "");
    s_body_len = 0;
    s_body[0] = '\0';
    s_body_too_large = false;

    rc = open_client();
    if (rc != ESP_OK) {
        set_err(err, err_size, "client init failed");
        return -1;
    }

    rc = esp_http_client_set_url(s_client, url);
    if (rc != ESP_OK) {
        close_client();
        set_err(err, err_size, "bad URL");
        return -1;
    }

    if (post_body == NULL) {
        rc = esp_http_client_set_method(s_client, HTTP_METHOD_GET);
        if (rc == ESP_OK) {
            /* Also clears a Content-Type left over from an earlier POST;
             * ESP_ERR_NOT_FOUND just means there was none to clear. */
            rc = esp_http_client_set_post_field(s_client, NULL, 0);
            if (rc == ESP_ERR_NOT_FOUND) {
                rc = ESP_OK;
            }
        }
    } else {
        rc = esp_http_client_set_method(s_client, HTTP_METHOD_POST);
        /* Content-Type first: set_post_field looks it up and fails with
         * ESP_ERR_NOT_FOUND when it is missing (the first POST after boot). */
        if (rc == ESP_OK) {
            rc = esp_http_client_set_header(s_client, "Content-Type", "application/json");
        }
        if (rc == ESP_OK) {
            rc = esp_http_client_set_post_field(s_client, post_body, (int)strlen(post_body));
        }
    }
    if (rc != ESP_OK) {
        close_client();
        set_err(err, err_size, "bad request");
        return -1;
    }

    rc = esp_http_client_perform(s_client);
    if (rc != ESP_OK) {
        int sock_errno = esp_http_client_get_errno(s_client);

        close_client();
        if (err != NULL && err_size > 0) {
            describe_transport_error(rc, sock_errno, err, err_size);
        }
        return -1;
    }

    s_body[s_body_len] = '\0';

    if (s_body_too_large) {
        set_err(err, err_size, "response too large");
        return -1;
    }

    int status = esp_http_client_get_status_code(s_client);
    if (status <= 0) {
        close_client();
        set_err(err, err_size, "no response");
        return -1;
    }
    return status;
}

int ha_client_init(const char *base_url, const char *token)
{
    int written;

    if (base_url == NULL || token == NULL) {
        return -1;
    }

    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            ESP_LOGE(TAG, "creating the client lock failed");
            return -1;
        }
    }

    written = snprintf(s_base_url, sizeof s_base_url, "%s", base_url);
    if (written < 0 || (size_t)written >= sizeof s_base_url) {
        ESP_LOGE(TAG, "ha_url is too long");
        return -1;
    }
    if (ha_auth_header(token, s_auth, sizeof s_auth) < 0) {
        ESP_LOGE(TAG, "ha_token must be printable ASCII without spaces");
        return -1;
    }

    close_client();
    return 0;
}

int ha_client_get_state(const char *entity_id, ha_state_t *out,
                        char *err, size_t err_size)
{
    char path[HA_PATH_MAX];
    char url[HA_URL_MAX];
    int status;
    int result;

    set_err(err, err_size, "");

    if (entity_id == NULL || out == NULL) {
        set_err(err, err_size, "bad arguments");
        return -1;
    }
    if (!lock_client()) {
        set_err(err, err_size, "client not ready");
        return -1;
    }

    if (ha_state_path(entity_id, path, sizeof path) < 0) {
        set_err(err, err_size, "bad entity id");
        result = -1;
    } else if (build_url(path, url, sizeof url) != 0) {
        set_err(err, err_size, "URL too long");
        result = -1;
    } else {
        status = run_request(url, NULL, err, err_size);
        if (status < 0) {
            result = -1;
        } else if (status != 200) {
            if (err != NULL && err_size > 0) {
                snprintf(err, err_size, "HTTP %d", status);
            }
            result = status;
        } else if (ha_parse_state(s_body, s_body_len, out) != 0) {
            set_err(err, err_size, "bad JSON");
            result = -1;
        } else {
            result = 200;
        }
    }

    unlock_client();
    return result;
}

int ha_client_get_climate(const char *entity_id, ha_climate_t *out,
                          char *err, size_t err_size)
{
    char path[HA_PATH_MAX];
    char url[HA_URL_MAX];
    int status;
    int result;

    set_err(err, err_size, "");

    if (entity_id == NULL || out == NULL) {
        set_err(err, err_size, "bad arguments");
        return -1;
    }
    if (!lock_client()) {
        set_err(err, err_size, "client not ready");
        return -1;
    }

    if (ha_state_path(entity_id, path, sizeof path) < 0) {
        set_err(err, err_size, "bad entity id");
        result = -1;
    } else if (build_url(path, url, sizeof url) != 0) {
        set_err(err, err_size, "URL too long");
        result = -1;
    } else {
        status = run_request(url, NULL, err, err_size);
        if (status < 0) {
            result = -1;
        } else if (status != 200) {
            if (err != NULL && err_size > 0) {
                snprintf(err, err_size, "HTTP %d", status);
            }
            result = status;
        } else if (ha_parse_climate(s_body, s_body_len, out) != 0) {
            set_err(err, err_size, "bad JSON");
            result = -1;
        } else {
            result = 200;
        }
    }

    unlock_client();
    return result;
}

int ha_client_post(const char *path, const char *body)
{
    char url[HA_URL_MAX];
    char err[96];
    int status;

    if (path == NULL || body == NULL) {
        return -1;
    }
    if (!lock_client()) {
        ESP_LOGE(TAG, "the Home Assistant client is not ready");
        return -1;
    }

    if (build_url(path, url, sizeof url) != 0) {
        ESP_LOGE(TAG, "the request URL is too long");
        status = -1;
    } else {
        status = run_request(url, body, err, sizeof err);
        if (status < 0) {
            ESP_LOGW(TAG, "POST %s failed: %s", path, err);
        }
    }

    unlock_client();
    return status;
}

int ha_client_call(const char *domain, const char *service, const char *entity_id)
{
    char path[HA_PATH_MAX];
    char body[HA_BODY_MAX];

    if (domain == NULL || service == NULL || entity_id == NULL) {
        return -1;
    }
    if (ha_service_request(domain, service, entity_id,
                           path, sizeof path, body, sizeof body) < 0) {
        ESP_LOGE(TAG, "cannot build the service request for %s", entity_id);
        return -1;
    }
    return ha_client_post(path, body);
}

/* Read the rest of a 200 response and hand each chunk to cb. 0, or -1 on an error or abort. */
static int stream_body(ha_stream_cb cb, void *ctx)
{
    for (;;) {
        int got = esp_http_client_read(s_client, s_stream_buf, (int)sizeof s_stream_buf);

        if (got < 0) {
            ESP_LOGW(TAG, "reading the streamed response failed");
            return -1;
        }
        if (got == 0) {
            return 0;
        }
        if (cb(ctx, s_stream_buf, (size_t)got) != 0) {
            ESP_LOGW(TAG, "the stream consumer stopped the response");
            return -1;
        }
    }
}

int ha_client_stream_post(const char *path, const char *body, ha_stream_cb cb, void *ctx)
{
    char url[HA_URL_MAX];
    size_t body_len;
    int64_t headers;
    int status;
    int result = -1;
    esp_err_t rc;

    if (path == NULL || body == NULL || cb == NULL) {
        return -1;
    }
    if (s_lock == NULL) {
        return -1;
    }
    if (xSemaphoreTake(s_lock, portMAX_DELAY) != pdTRUE) {
        return -1;
    }

    body_len = strlen(body);
    if (build_url(path, url, sizeof url) != 0) {
        ESP_LOGE(TAG, "the request URL is too long");
        goto done;
    }

    rc = open_client();
    if (rc != ESP_OK) {
        ESP_LOGE(TAG, "creating the HTTP client failed");
        goto done;
    }
    (void)esp_http_client_set_timeout_ms(s_client, HA_STREAM_TIMEOUT_MS);

    rc = esp_http_client_set_url(s_client, url);
    if (rc == ESP_OK) {
        rc = esp_http_client_set_method(s_client, HTTP_METHOD_POST);
    }
    if (rc == ESP_OK) {
        rc = esp_http_client_set_header(s_client, "Content-Type", "application/json");
    }
    if (rc == ESP_OK) {
        rc = esp_http_client_open(s_client, (int)body_len);
    }
    if (rc != ESP_OK) {
        ESP_LOGE(TAG, "starting the request failed: %s", esp_err_to_name(rc));
        close_client();
        goto done;
    }

    if (esp_http_client_write(s_client, body, (int)body_len) != (int)body_len) {
        ESP_LOGE(TAG, "writing the request failed");
        close_client();
        goto done;
    }

    s_streaming = true;

    headers = esp_http_client_fetch_headers(s_client);
    if (headers < 0) {
        ESP_LOGE(TAG, "reading the response headers failed");
        close_client();
        goto stream_done;
    }

    status = esp_http_client_get_status_code(s_client);
    if (status <= 0) {
        ESP_LOGE(TAG, "no status in the response");
        close_client();
        goto stream_done;
    }
    result = status;

    if (status == 200 && stream_body(cb, ctx) != 0) {
        result = -1;
    }

    if (result < 0) {
        close_client();
    } else {
        (void)esp_http_client_close(s_client);
    }

stream_done:
    s_streaming = false;
    if (s_client != NULL) {
        (void)esp_http_client_set_timeout_ms(s_client, HA_TIMEOUT_MS);
    }
done:
    unlock_client();
    return result;
}

int ha_client_stream_template(const char *body, ha_stream_cb cb, void *ctx)
{
    return ha_client_stream_post(HA_TEMPLATE_PATH, body, cb, ctx);
}
