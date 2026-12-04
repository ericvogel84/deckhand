/*
 * T-014: Mac settings dev server.
 *
 * Serves the settings page and the same JSON API the ESP32 will serve, against
 * the real Home Assistant, so the page can be tried before the device web
 * server exists (ADR-006). Plain POSIX sockets, loopback only, one connection
 * at a time. All settings validation and JSON building comes from deck_core;
 * libcurl talks to Home Assistant.
 *
 * Usage: webdev [--port N] [config_path]
 */
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <curl/curl.h>

#include "deck_config.h"
#include "ha_api.h"
#include "key_jpeg.h"
#include "web_api.h"

#ifndef DECKHAND_WEB_DIR
#define DECKHAND_WEB_DIR "web"
#endif

#define DEFAULT_PORT      8080
#define CONFIG_FILE_MAX   (16 * 1024)
#define HEADER_MAX        8192
#define BODY_MAX          8192
#define PATH_MAX_LEN      1024
#define TARGET_MAX        2048
#define STATE_BODY_MAX    (16 * 1024)
#define JSON_MAX          (CFG_TEXT_MAX * 2)
#define PAGE_MAX          (256 * 1024)
#define URL_MAX           (CFG_URL_MAX + HA_PATH_MAX + 32)
#define DRAIN_MAX         (64 * 1024)
#define CONNECT_TIMEOUT_S 5L
#define STATE_TIMEOUT_S   20L
#define STREAM_TIMEOUT_S  60L
#define STATUS_TIMEOUT_S  3L
#define STATUS_CACHE_S    5L

/* GET /api/preview.jpg: one key, drawn like the deck (T-050). */
#define PREVIEW_JPEG_MAX  KEY_JPEG_MAX_SIZE
#define SUN_CACHE_S       60L
#define SUN_ENTITY        "sun.sun"

/* Kept off the stack. The server handles one connection at a time. */
static deck_config_t g_config;
static char g_config_path[PATH_MAX_LEN];
static char g_text[CONFIG_FILE_MAX + 1];
static char g_req[HEADER_MAX + 1];
static char g_body[BODY_MAX + 1];
static char g_json[JSON_MAX];
static char g_page[PAGE_MAX + 1];

static CURL *g_curl;
static volatile sig_atomic_t g_stop;

/* GET /api/status: the dev server cannot restart, so a save stands in for one. */
static uint32_t g_boot_id;
/* Home Assistant reachability, cached for a few seconds. */
static bool g_ha_live_value;
static bool g_ha_live_cached;
static time_t g_ha_live_time;

typedef struct {
    char data[STATE_BODY_MAX + 1];
    size_t len;
    bool too_large;
} body_buf_t;

static body_buf_t g_state_body;

typedef struct {
    char method[16];
    char path[TARGET_MAX];
    char query[TARGET_MAX];
    size_t content_length;
    bool body_too_large;
} request_t;

typedef struct {
    int fd;
    CURL *easy;
    bool headers_sent;
    long http_code;
} stream_ctx_t;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

/* ---------- small helpers ---------- */

static bool is_blank(char ch)
{
    return ch == ' ' || ch == '\t';
}

static bool equals_ci(const char *text, size_t len, const char *word)
{
    size_t word_len = strlen(word);

    return len == word_len && strncasecmp(text, word, len) == 0;
}

static int build_side_path(const char *base, const char *suffix, char *out, size_t size)
{
    int written = snprintf(out, size, "%s%s", base, suffix);

    return (written > 0 && (size_t)written < size) ? 0 : -1;
}

static int build_url(const char *path, char *out, size_t size)
{
    int written = snprintf(out, size, "%s%s", g_config.ha_url, path);

    return (written > 0 && (size_t)written < size) ? 0 : -1;
}

/* ---------- response building ---------- */

static const char *status_text(int code)
{
    switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    default: return "Error";
    }
}

static int send_all(int fd, const char *data, size_t len)
{
    size_t sent = 0;

    while (sent < len) {
        ssize_t written = send(fd, data + sent, len - sent, 0);

        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (written == 0) {
            return -1;
        }
        sent += (size_t)written;
    }
    return 0;
}

static void send_response(int fd, int code, const char *content_type, const char *body,
                          size_t len)
{
    char head[512];
    int written = snprintf(head, sizeof head,
                           "HTTP/1.1 %d %s\r\n"
                           "Content-Type: %s\r\n"
                           "Content-Length: %zu\r\n"
                           "Connection: close\r\n"
                           "\r\n",
                           code, status_text(code), content_type, len);

    if (written < 0 || (size_t)written >= sizeof head) {
        return;
    }
    if (send_all(fd, head, (size_t)written) != 0) {
        return;
    }
    if (len > 0) {
        (void)send_all(fd, body, len);
    }
}

/* A JPEG reply: like send_response, with no-store so the page always asks again. */
static void send_jpeg(int fd, const uint8_t *body, size_t len)
{
    char head[256];
    int written = snprintf(head, sizeof head,
                           "HTTP/1.1 200 OK\r\n"
                           "Content-Type: image/jpeg\r\n"
                           "Content-Length: %zu\r\n"
                           "Cache-Control: no-store\r\n"
                           "Connection: close\r\n"
                           "\r\n",
                           len);

    if (written < 0 || (size_t)written >= sizeof head) {
        return;
    }
    if (send_all(fd, head, (size_t)written) != 0) {
        return;
    }
    if (len > 0) {
        (void)send_all(fd, (const char *)body, len);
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

static int send_error(int fd, int code, const char *message)
{
    char escaped[256];
    char body[320];
    int written;

    if (json_escape(message, escaped, sizeof escaped) != 0) {
        (void)snprintf(escaped, sizeof escaped, "%s", "error");
    }

    written = snprintf(body, sizeof body, "{\"error\":\"%s\"}", escaped);
    if (written < 0 || (size_t)written >= sizeof body) {
        static const char fallback[] = "{\"error\":\"error\"}";
        send_response(fd, code, "application/json", fallback, sizeof fallback - 1);
        return code;
    }
    send_response(fd, code, "application/json", body, (size_t)written);
    return code;
}

static int send_errorf(int fd, int code, const char *fmt, ...)
{
    char message[256];
    va_list args;

    va_start(args, fmt);
    (void)vsnprintf(message, sizeof message, fmt, args);
    va_end(args);

    return send_error(fd, code, message);
}

static void set_message(char *out, size_t size, const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    (void)vsnprintf(out, size, fmt, args);
    va_end(args);
}

/* ---------- request reading ---------- */

static const char *find_crlf(const char *start, const char *limit)
{
    for (const char *p = start; p + 1 < limit; p++) {
        if (p[0] == '\r' && p[1] == '\n') {
            return p;
        }
    }
    return NULL;
}

static const char *skip_blanks(const char *p, const char *limit)
{
    while (p < limit && is_blank(*p)) {
        p++;
    }
    return p;
}

static const char *token_end(const char *p, const char *limit)
{
    while (p < limit && !is_blank(*p)) {
        p++;
    }
    return p;
}

/* Parse a Content-Length value; sets too_large when it exceeds BODY_MAX. */
static bool parse_content_length(const char *text, size_t len, size_t *value, bool *too_large)
{
    size_t result = 0;
    bool large = false;

    if (len == 0) {
        return false;
    }

    for (size_t i = 0; i < len; i++) {
        char ch = text[i];

        if (ch < '0' || ch > '9') {
            return false;
        }
        if (large) {
            continue;
        }

        size_t digit = (size_t)(ch - '0');
        if (result > (SIZE_MAX - digit) / 10) {
            large = true;
            continue;
        }
        result = result * 10 + digit;
        if (result > BODY_MAX) {
            large = true;
        }
    }

    *value = large ? 0 : result;
    *too_large = large;
    return true;
}

/* The head block is [0, head_len) and includes the final CRLFCRLF. */
static int parse_head(const char *head, size_t head_len, request_t *req)
{
    const char *limit = head + head_len;
    const char *line_end = find_crlf(head, limit);
    const char *p;
    const char *end;

    if (line_end == NULL) {
        return 400;
    }

    p = head;
    end = token_end(p, line_end);
    if (end == p || (size_t)(end - p) >= sizeof req->method) {
        return 400;
    }
    memcpy(req->method, p, (size_t)(end - p));
    req->method[end - p] = '\0';

    p = skip_blanks(end, line_end);
    end = token_end(p, line_end);
    if (end == p || (size_t)(end - p) >= sizeof req->path) {
        return 400;
    }

    const char *target = p;
    size_t target_len = (size_t)(end - p);

    p = skip_blanks(end, line_end);
    end = token_end(p, line_end);
    if (end == p || (size_t)(end - p) < 5 || strncmp(p, "HTTP/", 5) != 0) {
        return 400;
    }

    const char *question = memchr(target, '?', target_len);
    size_t path_len = question == NULL ? target_len : (size_t)(question - target);
    size_t query_len = question == NULL ? 0 : target_len - path_len - 1;

    if (path_len == 0 || path_len >= sizeof req->path || query_len >= sizeof req->query) {
        return 400;
    }
    memcpy(req->path, target, path_len);
    req->path[path_len] = '\0';
    if (query_len > 0) {
        memcpy(req->query, question + 1, query_len);
    }
    req->query[query_len] = '\0';

    const char *cursor = line_end + 2;
    while (cursor < limit - 2) {
        const char *header_end = find_crlf(cursor, limit);
        const char *colon;

        if (header_end == NULL) {
            return 400;
        }
        colon = memchr(cursor, ':', (size_t)(header_end - cursor));
        if (colon != NULL) {
            const char *name_end = colon;
            const char *value = colon + 1;
            const char *value_end = header_end;

            while (name_end > cursor && is_blank(name_end[-1])) {
                name_end--;
            }
            while (value < header_end && is_blank(*value)) {
                value++;
            }
            while (value_end > value && is_blank(value_end[-1])) {
                value_end--;
            }

            if (equals_ci(cursor, (size_t)(name_end - cursor), "content-length")) {
                if (!parse_content_length(value, (size_t)(value_end - value),
                                          &req->content_length, &req->body_too_large)) {
                    return 400;
                }
            }
        }
        cursor = header_end + 2;
    }
    return 0;
}

/* Read and parse the head. Returns 0 or an HTTP status code to send. */
static int read_head(int fd, request_t *req, size_t *head_len, size_t *received)
{
    size_t used = 0;

    for (;;) {
        if (used >= HEADER_MAX) {
            return 431;
        }

        ssize_t got = recv(fd, g_req + used, HEADER_MAX - used, 0);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            return 400;
        }
        if (got == 0) {
            return 400;
        }

        used += (size_t)got;
        g_req[used] = '\0';

        char *end = strstr(g_req, "\r\n\r\n");
        if (end != NULL) {
            *head_len = (size_t)(end - g_req) + 4;
            *received = used;
            return parse_head(g_req, *head_len, req);
        }
    }
}

/* Read exactly Content-Length bytes (already-received bytes come first). */
static int read_body(int fd, const request_t *req, size_t head_len, size_t received)
{
    size_t have = received > head_len ? received - head_len : 0;

    if (have > req->content_length) {
        have = req->content_length;
    }
    if (have > 0) {
        memcpy(g_body, g_req + head_len, have);
    }

    while (have < req->content_length) {
        ssize_t got = recv(fd, g_body + have, req->content_length - have, 0);

        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (got == 0) {
            return -1;
        }
        have += (size_t)got;
    }

    g_body[have] = '\0';
    return 0;
}

/* Percent-decode in place. '+' is left alone, as the device API expects. */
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

/* ---------- Home Assistant access ---------- */

static struct curl_slist *make_ha_headers(void)
{
    char auth_value[CFG_TOKEN_MAX + 8];
    char auth_line[CFG_TOKEN_MAX + 32];
    struct curl_slist *list;
    struct curl_slist *next;
    int written;

    if (ha_auth_header(g_config.ha_token, auth_value, sizeof auth_value) < 0) {
        return NULL;
    }
    written = snprintf(auth_line, sizeof auth_line, "Authorization: %s", auth_value);
    if (written < 0 || (size_t)written >= sizeof auth_line) {
        return NULL;
    }

    list = curl_slist_append(NULL, auth_line);
    if (list == NULL) {
        return NULL;
    }
    next = curl_slist_append(list, "Content-Type: application/json");
    if (next == NULL) {
        curl_slist_free_all(list);
        return NULL;
    }
    return next;
}

static size_t buffer_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    body_buf_t *body = userdata;

    if (size != 0 && nmemb > SIZE_MAX / size) {
        body->too_large = true;
        return 0;
    }

    size_t len = size * nmemb;
    if (len > sizeof body->data - 1 - body->len) {
        body->too_large = true;
        return 0;
    }
    memcpy(body->data + body->len, ptr, len);
    body->len += len;
    return len;
}

static int stream_head(int fd)
{
    static const char head[] =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Connection: close\r\n"
        "\r\n";

    return send_all(fd, head, sizeof head - 1);
}

/* One GET <ha_url>/api/: any answer but 401 means Home Assistant is reachable. */
static bool probe_ha_live(void)
{
    char url[URL_MAX];
    struct curl_slist *headers;
    CURLcode rc;
    CURLcode info;
    long http_code = 0;
    bool live = false;

    if (build_url("/api/", url, sizeof url) != 0) {
        return false;
    }
    headers = make_ha_headers();
    if (headers == NULL) {
        return false;
    }

    g_state_body.len = 0;
    g_state_body.too_large = false;
    g_state_body.data[0] = '\0';

    curl_easy_reset(g_curl);
    rc = curl_easy_setopt(g_curl, CURLOPT_URL, url);
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_HTTPGET, 1L);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_TIMEOUT, STATUS_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_HTTPHEADER, headers);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEFUNCTION, buffer_write_cb);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEDATA, &g_state_body);
    }
    if (rc != CURLE_OK) {
        curl_slist_free_all(headers);
        return false;
    }

    rc = curl_easy_perform(g_curl);
    info = curl_easy_getinfo(g_curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);

    if (info == CURLE_OK && rc == CURLE_OK && http_code > 0 && http_code != 401) {
        live = true;
    }
    return live;
}

static bool ha_is_live(void)
{
    time_t now = time(NULL);

    if (!g_ha_live_cached || now - g_ha_live_time >= STATUS_CACHE_S) {
        g_ha_live_value = probe_ha_live();
        g_ha_live_time = now;
        g_ha_live_cached = true;
    }
    return g_ha_live_value;
}

/* GET /api/status: the page shows chips, an offline banner and a saving modal (T-057a). */
static int serve_status(int fd)
{
    web_status_t status;

    memset(&status, 0, sizeof status);
    status.ha_live = ha_is_live();
    (void)snprintf(status.wifi_ssid, sizeof status.wifi_ssid, "%s", g_config.wifi_ssid);
    status.has_rssi = true;
    status.rssi = -55; /* there is no radio on the Mac */
    status.boot_id = g_boot_id;

    int len = web_status_to_json(&status, g_json, sizeof g_json);

    if (len < 0) {
        return send_error(fd, 500, "could not build status JSON");
    }
    send_response(fd, 200, "application/json", g_json, (size_t)len);
    return 200;
}

/* A time-based id, different from the one before. */
static uint32_t next_boot_id(uint32_t previous)
{
    uint32_t candidate = (uint32_t)time(NULL);

    if (candidate == previous) {
        candidate = previous == UINT32_MAX ? 1u : previous + 1;
    }
    return candidate;
}

/* Write Home Assistant's answer straight to the browser as it arrives. */
static size_t stream_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    stream_ctx_t *ctx = userdata;

    if (size != 0 && nmemb > SIZE_MAX / size) {
        return 0;
    }

    size_t len = size * nmemb;

    if (!ctx->headers_sent) {
        long code = 0;

        if (curl_easy_getinfo(ctx->easy, CURLINFO_RESPONSE_CODE, &code) != CURLE_OK) {
            return 0;
        }
        if (code != 200) {
            ctx->http_code = code;
            return 0;
        }
        if (stream_head(ctx->fd) != 0) {
            return 0;
        }
        ctx->headers_sent = true;
    }

    if (len > 0 && send_all(ctx->fd, ptr, len) != 0) {
        return 0;
    }
    return len;
}

/* ---------- endpoint handlers ---------- */

/* Serve one of the page's files from DECKHAND_WEB_DIR. */
static int serve_file(int fd, const char *name, const char *content_type)
{
    char path[PATH_MAX_LEN];
    FILE *file;
    size_t len;
    int written = snprintf(path, sizeof path, "%s/%s", DECKHAND_WEB_DIR, name);

    if (written < 0 || (size_t)written >= sizeof path) {
        return send_error(fd, 500, "could not read page");
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        return send_error(fd, 500, "could not read page");
    }

    len = fread(g_page, 1, PAGE_MAX, file);
    if (ferror(file)) {
        (void)fclose(file);
        return send_error(fd, 500, "could not read page");
    }
    if (len == PAGE_MAX && fgetc(file) != EOF) {
        (void)fclose(file);
        return send_error(fd, 500, "could not read page");
    }
    if (fclose(file) != 0) {
        return send_error(fd, 500, "could not read page");
    }

    g_page[len] = '\0';
    send_response(fd, 200, content_type, g_page, len);
    return 200;
}

static int serve_page(int fd)
{
    return serve_file(fd, "settings.html", "text/html; charset=utf-8");
}

static int serve_page_script(int fd)
{
    return serve_file(fd, "settings.js", "text/javascript; charset=utf-8");
}

/* GET /setup: the first-run page (T-022b). It shares settings.js with the settings page. */
static int serve_setup_page(int fd)
{
    return serve_file(fd, "setup.html", "text/html; charset=utf-8");
}

static int serve_config_get(int fd)
{
    int len = web_config_to_json(&g_config, g_json, sizeof g_json);

    if (len < 0) {
        return send_error(fd, 500, "could not build settings JSON");
    }
    send_response(fd, 200, "application/json", g_json, (size_t)len);
    return 200;
}

static int write_all(int fd, const char *data, size_t len)
{
    size_t written = 0;

    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        written += (size_t)n;
    }
    return 0;
}

/* Copy src to dst with mode 600, replacing dst. */
static int copy_file(const char *src, const char *dst)
{
    char buffer[4096];
    int in = open(src, O_RDONLY);
    int out;
    int rc = 0;

    if (in < 0) {
        return -1;
    }

    out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (out < 0) {
        (void)close(in);
        return -1;
    }
    if (fchmod(out, 0600) != 0) {
        rc = -1;
    }

    while (rc == 0) {
        ssize_t got = read(in, buffer, sizeof buffer);

        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            rc = -1;
            break;
        }
        if (got == 0) {
            break;
        }
        if (write_all(out, buffer, (size_t)got) != 0) {
            rc = -1;
        }
    }

    if (close(in) != 0) {
        rc = -1;
    }
    if (close(out) != 0) {
        rc = -1;
    }
    if (rc != 0) {
        (void)unlink(dst);
    }
    return rc;
}

/* Backup the old file, write the new text to a temp file, then rename it. */
static int save_settings(const char *text, size_t len)
{
    char backup[PATH_MAX_LEN];
    char temp[PATH_MAX_LEN];
    bool ok = true;
    int fd;

    if (build_side_path(g_config_path, ".bak", backup, sizeof backup) != 0 ||
        build_side_path(g_config_path, ".tmp", temp, sizeof temp) != 0) {
        return -1;
    }

    if (copy_file(g_config_path, backup) != 0) {
        return -1;
    }

    fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return -1;
    }
    if (fchmod(fd, 0600) != 0) {
        ok = false;
    }
    if (ok && write_all(fd, text, len) != 0) {
        ok = false;
    }
    if (ok && fsync(fd) != 0) {
        ok = false;
    }
    if (close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        (void)unlink(temp);
        return -1;
    }
    if (rename(temp, g_config_path) != 0) {
        (void)unlink(temp);
        return -1;
    }
    return 0;
}

static int serve_config_post(int fd, size_t body_len)
{
    deck_config_t updated;
    char err[256];
    int text_len;

    if (web_config_from_json(g_body, body_len, &g_config, &updated, err,
                             sizeof err) != 0) {
        return send_error(fd, 400, err[0] != '\0' ? err : "bad request");
    }

    text_len = deck_config_format(&updated, g_text, sizeof g_text);
    if (text_len < 0) {
        return send_error(fd, 500, "could not save settings");
    }
    if (save_settings(g_text, (size_t)text_len) != 0) {
        return send_error(fd, 500, "could not save settings");
    }

    g_config = updated;
    /* The device restarts after a save; the dev server only changes its boot id. */
    g_boot_id = next_boot_id(g_boot_id);
    send_response(fd, 200, "application/json", "{\"ok\":true}", sizeof "{\"ok\":true}" - 1);
    return 200;
}

/*
 * GET one entity's state from Home Assistant, like /api/state does. Returns 0
 * on success, else an HTTP status for the page and the reason in err. A
 * missing entity is a 404 when the caller can act on it (T-056).
 */
static int fetch_state(const char *entity, ha_state_t *state, char *err, size_t err_size,
                       bool missing_is_404)
{
    char path[HA_PATH_MAX];
    char url[URL_MAX];
    struct curl_slist *headers;
    CURLcode rc;
    CURLcode info;
    long http_code = 0;

    if (ha_state_path(entity, path, sizeof path) < 0 ||
        build_url(path, url, sizeof url) != 0) {
        set_message(err, err_size, "could not build request");
        return 500;
    }

    headers = make_ha_headers();
    if (headers == NULL) {
        set_message(err, err_size, "could not build request");
        return 500;
    }

    g_state_body.len = 0;
    g_state_body.too_large = false;
    g_state_body.data[0] = '\0';

    curl_easy_reset(g_curl);
    rc = curl_easy_setopt(g_curl, CURLOPT_URL, url);
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_HTTPGET, 1L);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_TIMEOUT, STATE_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_HTTPHEADER, headers);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEFUNCTION, buffer_write_cb);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEDATA, &g_state_body);
    }
    if (rc != CURLE_OK) {
        curl_slist_free_all(headers);
        set_message(err, err_size, "could not build request");
        return 500;
    }

    rc = curl_easy_perform(g_curl);
    info = curl_easy_getinfo(g_curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);

    if (info != CURLE_OK) {
        set_message(err, err_size, "could not read Home Assistant status");
        return 502;
    }
    if (g_state_body.too_large) {
        set_message(err, err_size, "response too large");
        return 502;
    }
    if (http_code == 404 && missing_is_404) {
        set_message(err, err_size, "not found in Home Assistant");
        return 404;
    }
    if (rc != CURLE_OK) {
        if (http_code > 0 && http_code != 200) {
            set_message(err, err_size, "HTTP %ld", http_code);
        } else {
            set_message(err, err_size, "%s", curl_easy_strerror(rc));
        }
        return 502;
    }
    if (http_code != 200) {
        set_message(err, err_size, "HTTP %ld", http_code);
        return 502;
    }
    if (ha_parse_state(g_state_body.data, g_state_body.len, state) != 0) {
        set_message(err, err_size, "bad response");
        return 502;
    }
    return 0;
}

static int serve_state(int fd, const request_t *req)
{
    char entity[TARGET_MAX];
    char err[256];
    ha_state_t state;
    int found = query_value(req->query, "entity", entity, sizeof entity);

    if (found != 1 || !ha_valid_entity_id(entity)) {
        return send_error(fd, 400, "bad entity id");
    }

    int code = fetch_state(entity, &state, err, sizeof err, true);
    if (code != 0) {
        return send_error(fd, code, err);
    }

    int json_len = web_state_to_json(&state, g_json, sizeof g_json);
    if (json_len < 0) {
        return send_error(fd, 500, "could not build state JSON");
    }
    send_response(fd, 200, "application/json", g_json, (size_t)json_len);
    return 200;
}

/* GET /api/wifi/scan: a fixed list so the setup page can be tried on the Mac (T-022). */
static int serve_wifi_scan(int fd)
{
    static const web_wifi_net_t networks[] = {
        { .ssid = "HomeNet", .rssi = -48, .secure = true },
        { .ssid = "HomeNet", .rssi = -71, .secure = true },
        { .ssid = "Neighbors 5G", .rssi = -80, .secure = true },
        { .ssid = "CoffeeShop", .rssi = -66, .secure = false },
        { .ssid = "", .rssi = -50, .secure = true },
    };
    int len = web_wifi_scan_to_json(networks, sizeof networks / sizeof networks[0], g_json,
                                    sizeof g_json);

    if (len < 0) {
        return send_error(fd, 500, "could not build scan JSON");
    }
    send_response(fd, 200, "application/json", g_json, (size_t)len);
    return 200;
}

/* The sun state for the Automatic theme, refreshed at most once a minute (T-050). */
static const char *preview_sun_state(void)
{
    static char state[HA_STATE_MAX];
    static time_t fetched;
    static bool have_fetched;
    time_t now = time(NULL);

    if (!have_fetched || now - fetched >= SUN_CACHE_S) {
        ha_state_t sun;
        char err[64];

        if (fetch_state(SUN_ENTITY, &sun, err, sizeof err, false) == 0) {
            (void)snprintf(state, sizeof state, "%s", sun.state);
        } else {
            state[0] = '\0';
        }
        fetched = now;
        have_fetched = true;
    }
    return state;
}

/* GET /api/preview.jpg: one key as the deck draws it, as a JPEG (T-050). */
static int serve_preview(int fd, const request_t *req)
{
    key_def_t key;
    int theme_id;
    char err[256];

    if (web_preview_parse(req->query, &key, &theme_id) != 0) {
        return send_error(fd, 400, "bad preview query");
    }

    const key_theme_t *theme =
        theme_id < 0 ? key_theme((strcmp(preview_sun_state(), "below_horizon") == 0 ? KEY_THEME_NORTH_WOODS : KEY_THEME_RISO_PAPER) /* "auto" in the draft, whatever is saved */)
                     : key_theme((key_theme_id_t)theme_id);

    if (theme == NULL) {
        return send_error(fd, 500, "could not pick the preview theme");
    }

    ha_state_t state;
    bool have_state = false;

    if (key_view_needs_state(&key) &&
        fetch_state(key.entity_id, &state, err, sizeof err, false) == 0) {
        have_state = true;
    }

    key_image_t *image = malloc(sizeof *image);
    uint8_t *jpeg = malloc(PREVIEW_JPEG_MAX);

    if (image == NULL || jpeg == NULL) {
        free(image);
        free(jpeg);
        return send_error(fd, 503, "not enough memory for the preview");
    }

    size_t jpeg_len = 0;
    int rc = web_preview_render(&key, have_state ? &state : NULL, theme, image);

    if (rc == 0) {
        rc = key_image_to_jpeg(image, jpeg, PREVIEW_JPEG_MAX, &jpeg_len);
    }
    free(image);

    if (rc != 0) {
        free(jpeg);
        return send_error(fd, 500, "could not draw the preview");
    }

    send_jpeg(fd, jpeg, jpeg_len);
    free(jpeg);
    return 200;
}

/* POST a service call to Home Assistant. Returns 0, else an HTTP status and the reason in err. */
static int call_service(const key_action_t *action, const char *entity_id, char *err,
                        size_t err_size)
{
    char path[HA_PATH_MAX];
    char request_body[HA_BODY_MAX];
    char url[URL_MAX];
    struct curl_slist *headers;
    CURLcode rc;
    CURLcode info;
    long http_code = 0;

    if (ha_service_request(action->domain, action->service, entity_id, path, sizeof path,
                           request_body, sizeof request_body) < 0 ||
        build_url(path, url, sizeof url) != 0) {
        set_message(err, err_size, "could not build request");
        return 500;
    }

    headers = make_ha_headers();
    if (headers == NULL) {
        set_message(err, err_size, "could not build request");
        return 500;
    }

    g_state_body.len = 0;
    g_state_body.too_large = false;
    g_state_body.data[0] = '\0';

    curl_easy_reset(g_curl);
    rc = curl_easy_setopt(g_curl, CURLOPT_URL, url);
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_POST, 1L);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_POSTFIELDS, request_body);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_POSTFIELDSIZE, (long)strlen(request_body));
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_TIMEOUT, STATE_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_HTTPHEADER, headers);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEFUNCTION, buffer_write_cb);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEDATA, &g_state_body);
    }
    if (rc != CURLE_OK) {
        curl_slist_free_all(headers);
        set_message(err, err_size, "could not build request");
        return 500;
    }

    rc = curl_easy_perform(g_curl);
    info = curl_easy_getinfo(g_curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);

    if (info != CURLE_OK) {
        set_message(err, err_size, "could not reach Home Assistant");
        return 502;
    }
    if (rc != CURLE_OK) {
        if (http_code > 0 && (http_code < 200 || http_code > 299)) {
            set_message(err, err_size, "HTTP %ld", http_code);
        } else {
            set_message(err, err_size, "%s", curl_easy_strerror(rc));
        }
        return 502;
    }
    if (http_code < 200 || http_code > 299) {
        set_message(err, err_size, "HTTP %ld", http_code);
        return 502;
    }
    return 0;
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

/* Try press from the page: do what the deck's key press would do. Saves nothing. */
static int serve_press(int fd, size_t body_len)
{
    key_def_t key;
    bool confirm = false;
    ha_state_t state;
    key_action_t action;
    char err[256];

    if (web_press_from_json(g_body, body_len, &key, &confirm, err, sizeof err) != 0) {
        return send_error(fd, 400, err[0] != '\0' ? err : "bad request");
    }

    memset(&state, 0, sizeof state);

    bool needs_state = web_press_needs_state(&key);

    if (needs_state && fetch_state(key.entity_id, &state, err, sizeof err, false) != 0) {
        return send_error(fd, 502, err);
    }

    int rc = web_press_action(&key, needs_state ? &state : NULL, confirm, &action);

    if (rc == WEB_PRESS_CONFIRM) {
        char escaped_state[256];
        int written;

        if (json_escape(state.state, escaped_state, sizeof escaped_state) != 0) {
            return send_error(fd, 500, "could not build response");
        }
        written = snprintf(g_json, sizeof g_json, "{\"confirm\":\"%s\",\"state\":\"%s\"}",
                           web_press_confirm_word(&key), escaped_state);
        if (written < 0 || (size_t)written >= sizeof g_json) {
            return send_error(fd, 500, "could not build response");
        }
        send_response(fd, 200, "application/json", g_json, (size_t)written);
        return 200;
    }
    if (rc == WEB_PRESS_NOTHING) {
        return send_errorf(fd, 409, "can't do anything while %s is %s", press_subject(key.kind),
                           state.state);
    }
    if (rc != WEB_PRESS_CALL) {
        return send_error(fd, 500, "could not build request");
    }

    if (call_service(&action, key.entity_id, err, sizeof err) != 0) {
        return send_error(fd, 502, err);
    }

    int written = snprintf(g_json, sizeof g_json, "{\"ok\":true,\"called\":\"%s.%s\"}",
                           action.domain, action.service);
    if (written < 0 || (size_t)written >= sizeof g_json) {
        return send_error(fd, 500, "could not build response");
    }

    printf("called %s.%s %s\n", action.domain, action.service, key.entity_id);
    fflush(stdout);

    send_response(fd, 200, "application/json", g_json, (size_t)written);
    return 200;
}

static int serve_entities(int fd)
{
    char url[URL_MAX];
    struct curl_slist *headers;
    stream_ctx_t ctx;
    const char *body = web_entity_template_body();
    CURLcode rc;
    CURLcode info;
    long http_code = 0;
    int written = snprintf(url, sizeof url, "%s/api/template", g_config.ha_url);

    if (written < 0 || (size_t)written >= sizeof url) {
        return send_error(fd, 500, "could not build request");
    }

    headers = make_ha_headers();
    if (headers == NULL) {
        return send_error(fd, 500, "could not build request");
    }

    ctx.fd = fd;
    ctx.easy = g_curl;
    ctx.headers_sent = false;
    ctx.http_code = 0;

    curl_easy_reset(g_curl);
    rc = curl_easy_setopt(g_curl, CURLOPT_URL, url);
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_POST, 1L);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_POSTFIELDS, body);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_POSTFIELDSIZE, (long)strlen(body));
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_TIMEOUT, STREAM_TIMEOUT_S);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_HTTPHEADER, headers);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEFUNCTION, stream_write_cb);
    }
    if (rc == CURLE_OK) {
        rc = curl_easy_setopt(g_curl, CURLOPT_WRITEDATA, &ctx);
    }
    if (rc != CURLE_OK) {
        curl_slist_free_all(headers);
        return send_error(fd, 500, "could not build request");
    }

    rc = curl_easy_perform(g_curl);
    info = curl_easy_getinfo(g_curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);

    /* Headers already went out: the browser has the stream, good or bad. */
    if (ctx.headers_sent) {
        return 200;
    }

    if (info != CURLE_OK) {
        return send_error(fd, 502, "could not read Home Assistant status");
    }
    if (http_code > 0 && http_code != 200) {
        return send_errorf(fd, 502, "HTTP %ld", http_code);
    }
    if (rc != CURLE_OK) {
        return send_error(fd, 502, curl_easy_strerror(rc));
    }

    /* A 200 with no body: send the empty stream head. */
    (void)stream_head(fd);
    return 200;
}

/* ---------- routing ---------- */

static int dispatch(int fd, const request_t *req)
{
    if (strcmp(req->path, "/") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_page(fd);
    }
    if (strcmp(req->path, "/settings.js") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_page_script(fd);
    }
    if (strcmp(req->path, "/setup") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_setup_page(fd);
    }
    if (strcmp(req->path, "/api/config") == 0) {
        if (strcmp(req->method, "GET") == 0) {
            return serve_config_get(fd);
        }
        if (strcmp(req->method, "POST") == 0) {
            return serve_config_post(fd, req->content_length);
        }
        return send_error(fd, 405, "method not allowed");
    }
    if (strcmp(req->path, "/api/press") == 0) {
        if (strcmp(req->method, "POST") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_press(fd, req->content_length);
    }
    if (strcmp(req->path, "/api/entities") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_entities(fd);
    }
    if (strcmp(req->path, "/api/wifi/scan") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_wifi_scan(fd);
    }
    if (strcmp(req->path, "/api/status") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_status(fd);
    }
    if (strcmp(req->path, "/api/preview.jpg") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_preview(fd, req);
    }
    if (strcmp(req->path, "/api/state") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            return send_error(fd, 405, "method not allowed");
        }
        return serve_state(fd, req);
    }
    return send_error(fd, 404, "not found");
}

static void log_request(const request_t *req, int code)
{
    printf("%s %s -> %d\n", req->method[0] != '\0' ? req->method : "?",
           req->path[0] != '\0' ? req->path : "-", code);
    fflush(stdout);
}

static void handle_connection(int fd)
{
    request_t req;
    struct timeval timeout = {30, 0};
    size_t head_len = 0;
    size_t received = 0;
    int code;

    memset(&req, 0, sizeof req);
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);

    code = read_head(fd, &req, &head_len, &received);
    if (code != 0) {
        send_error(fd, code, code == 431 ? "request headers too large" : "bad request");
        log_request(&req, code);
        return;
    }

    if (req.body_too_large) {
        send_error(fd, 413, "request body too large");
        log_request(&req, 413);
        return;
    }

    if (read_body(fd, &req, head_len, received) != 0) {
        send_error(fd, 400, "bad request");
        log_request(&req, 400);
        return;
    }

    code = dispatch(fd, &req);
    log_request(&req, code);
}

/* Shut the write side, drain whatever the client still sends, then close. */
static void finish_connection(int fd)
{
    if (shutdown(fd, SHUT_WR) == 0) {
        struct timeval timeout = {0, 200000};
        char sink[4096];
        size_t drained = 0;

        (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        while (drained < DRAIN_MAX) {
            ssize_t got = recv(fd, sink, sizeof sink, 0);

            if (got <= 0) {
                break;
            }
            drained += (size_t)got;
        }
    }
    (void)close(fd);
}

/* ---------- startup ---------- */

static int install_signals(void)
{
    struct sigaction action;

    memset(&action, 0, sizeof action);
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;

    if (sigaction(SIGINT, &action, NULL) != 0 || sigaction(SIGTERM, &action, NULL) != 0) {
        fprintf(stderr, "cannot install signal handlers: %s\n", strerror(errno));
        return -1;
    }
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        fprintf(stderr, "cannot ignore SIGPIPE: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

static int load_config(const char *path)
{
    char err[128];
    FILE *file = fopen(path, "rb");
    size_t len;

    if (file == NULL) {
        fprintf(stderr, "config %s: %s\n", path, strerror(errno));
        return -1;
    }

    len = fread(g_text, 1, CONFIG_FILE_MAX, file);
    if (ferror(file)) {
        fprintf(stderr, "config %s: read failed\n", path);
        (void)fclose(file);
        return -1;
    }
    if (len == CONFIG_FILE_MAX && fgetc(file) != EOF) {
        fprintf(stderr, "config %s: file too large\n", path);
        (void)fclose(file);
        return -1;
    }
    if (fclose(file) != 0) {
        fprintf(stderr, "config %s: close failed\n", path);
        return -1;
    }
    g_text[len] = '\0';

    if (deck_config_parse(g_text, &g_config, err, sizeof err) != 0) {
        fprintf(stderr, "config %s: %s\n", path, err);
        return -1;
    }
    return 0;
}

static int parse_port(const char *text, int *port)
{
    char *end = NULL;
    long value;

    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 1 || value > 65535) {
        return -1;
    }
    *port = (int)value;
    return 0;
}

static int parse_args(int argc, char **argv, int *port)
{
    const char *path = NULL;
    const char *home;
    int written;

    *port = DEFAULT_PORT;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0) {
            if (i + 1 >= argc || parse_port(argv[i + 1], port) != 0) {
                fprintf(stderr, "usage: %s [--port N] [config_path]\n", argv[0]);
                return -1;
            }
            i++;
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            fprintf(stderr, "usage: %s [--port N] [config_path]\n", argv[0]);
            return -1;
        } else {
            if (path != NULL) {
                fprintf(stderr, "usage: %s [--port N] [config_path]\n", argv[0]);
                return -1;
            }
            path = argv[i];
        }
    }

    if (path == NULL) {
        home = getenv("HOME");
        if (home == NULL || home[0] == '\0') {
            fprintf(stderr, "HOME is not set; pass the config path\n");
            return -1;
        }
        written = snprintf(g_config_path, sizeof g_config_path,
                           "%s/.config/deckhand/deckhand.conf", home);
    } else {
        written = snprintf(g_config_path, sizeof g_config_path, "%s", path);
    }

    if (written < 0 || (size_t)written >= sizeof g_config_path) {
        fprintf(stderr, "config path too long\n");
        return -1;
    }
    return 0;
}

static int http_setup(void)
{
    CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);

    if (rc != CURLE_OK) {
        fprintf(stderr, "curl_global_init: %s\n", curl_easy_strerror(rc));
        return -1;
    }

    g_curl = curl_easy_init();
    if (g_curl == NULL) {
        fprintf(stderr, "curl_easy_init failed\n");
        curl_global_cleanup();
        return -1;
    }
    return 0;
}

static int open_listener(int port)
{
    struct sockaddr_in addr;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;

    if (fd < 0) {
        fprintf(stderr, "socket: %s\n", strerror(errno));
        return -1;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) != 0) {
        fprintf(stderr, "setsockopt: %s\n", strerror(errno));
        (void)close(fd);
        return -1;
    }

    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        fprintf(stderr, "bind 127.0.0.1:%d: %s\n", port, strerror(errno));
        (void)close(fd);
        return -1;
    }
    if (listen(fd, 8) != 0) {
        fprintf(stderr, "listen: %s\n", strerror(errno));
        (void)close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char **argv)
{
    int port;
    int listener;

    if (parse_args(argc, argv, &port) != 0) {
        return 1;
    }
    if (load_config(g_config_path) != 0) {
        return 1;
    }
    g_boot_id = next_boot_id(0);
    if (install_signals() != 0) {
        return 1;
    }
    if (http_setup() != 0) {
        return 1;
    }

    listener = open_listener(port);
    if (listener < 0) {
        curl_easy_cleanup(g_curl);
        curl_global_cleanup();
        return 1;
    }

    printf("serving http://127.0.0.1:%d/ (settings: %s)\n", port, g_config_path);
    fflush(stdout);

    while (!g_stop) {
        int client = accept(listener, NULL, NULL);

        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            fprintf(stderr, "accept: %s\n", strerror(errno));
            continue;
        }
        handle_connection(client);
        finish_connection(client);
    }

    (void)close(listener);
    curl_easy_cleanup(g_curl);
    curl_global_cleanup();
    return 0;
}
