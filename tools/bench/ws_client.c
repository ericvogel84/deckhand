/*
 * T-019c: a small Home Assistant WebSocket client for the Mac bench.
 *
 * Plain TCP (POSIX sockets), single-threaded, one connection at a time. All
 * protocol and JSON work is delegated to deck_core (ws_frame, ha_ws).
 */
#include "ws_client.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "ha_ws.h"
#include "ws_frame.h"

#define WSC_STEP_TIMEOUT_MS 3000
#define WSC_RBUF_MAX        16384
#define WSC_MSG_MAX         16384
#define WSC_TEXT_MAX        4096
#define WSC_FRAME_MAX       (WSC_TEXT_MAX + 14)
#define WSC_CONTROL_MAX     125
#define WSC_CONTROL_FRAME_MAX (WSC_CONTROL_MAX + 14)

/* The live connection. */
static int g_fd = -1;
static int g_next_id = 1;

/* Bytes received but not yet consumed (a frame or part of one). */
static uint8_t g_rbuf[WSC_RBUF_MAX];
static size_t g_rlen;

/* The text message being joined from fragments. */
static uint8_t g_msg[WSC_MSG_MAX];
static size_t g_msg_len;
static bool g_assembling;

static void set_error(char *err, size_t err_size, const char *format, ...)
{
    if (err == NULL || err_size == 0) {
        return;
    }

    va_list args;
    va_start(args, format);
    vsnprintf(err, err_size, format, args);
    va_end(args);
}

static void clear_error(char *err, size_t err_size)
{
    if (err != NULL && err_size > 0) {
        err[0] = '\0';
    }
}

static int64_t now_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000 + (int64_t)ts.tv_nsec / 1000000;
}

/* Milliseconds left until deadline, never negative. */
static int remaining_ms(int64_t deadline)
{
    int64_t left = deadline - now_ms();

    if (left <= 0) {
        return 0;
    }
    if (left > INT_MAX) {
        return INT_MAX;
    }
    return (int)left;
}

static void base64_encode(const uint8_t *data, size_t len, char *out)
{
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0;
    size_t pos = 0;

    while (i + 3 <= len) {
        uint32_t value = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8) |
                         (uint32_t)data[i + 2];
        out[pos++] = alphabet[(value >> 18) & 0x3F];
        out[pos++] = alphabet[(value >> 12) & 0x3F];
        out[pos++] = alphabet[(value >> 6) & 0x3F];
        out[pos++] = alphabet[value & 0x3F];
        i += 3;
    }

    if (len - i == 1) {
        uint32_t value = (uint32_t)data[i] << 16;
        out[pos++] = alphabet[(value >> 18) & 0x3F];
        out[pos++] = alphabet[(value >> 12) & 0x3F];
        out[pos++] = '=';
        out[pos++] = '=';
    } else if (len - i == 2) {
        uint32_t value = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8);
        out[pos++] = alphabet[(value >> 18) & 0x3F];
        out[pos++] = alphabet[(value >> 12) & 0x3F];
        out[pos++] = alphabet[(value >> 6) & 0x3F];
        out[pos++] = '=';
    }
    out[pos] = '\0';
}

/*
 * Split "http://host[:port]" (anything after the authority is ignored).
 * Returns 0, -1 for a malformed URL, or -3 for https.
 */
static int parse_url(const char *url, char *host, size_t host_size, char *port,
                     size_t port_size, char *authority, size_t authority_size)
{
    if (strncmp(url, "https://", 8) == 0) {
        return -3;
    }
    if (strncmp(url, "http://", 7) != 0) {
        return -1;
    }

    const char *rest = url + 7;
    size_t len = strcspn(rest, "/?#");
    if (len == 0 || len >= authority_size) {
        return -1;
    }
    memcpy(authority, rest, len);
    authority[len] = '\0';

    const char *host_begin = authority;
    const char *host_end = NULL;
    const char *port_begin = NULL;

    if (authority[0] == '[') {
        char *close_bracket = strchr(authority, ']');
        if (close_bracket == NULL) {
            return -1;
        }
        host_begin = authority + 1;
        host_end = close_bracket;
        if (close_bracket[1] == ':') {
            port_begin = close_bracket + 2;
        } else if (close_bracket[1] != '\0') {
            return -1;
        }
    } else {
        char *colon = strrchr(authority, ':');
        if (colon != NULL) {
            host_end = colon;
            port_begin = colon + 1;
        } else {
            host_end = authority + strlen(authority);
        }
    }

    size_t host_len = (size_t)(host_end - host_begin);
    if (host_len == 0 || host_len >= host_size) {
        return -1;
    }
    memcpy(host, host_begin, host_len);
    host[host_len] = '\0';

    if (port_begin == NULL) {
        snprintf(port, port_size, "80");
        return 0;
    }

    size_t port_len = strlen(port_begin);
    if (port_len == 0 || port_len >= port_size) {
        return -1;
    }
    for (size_t i = 0; i < port_len; i++) {
        if (port_begin[i] < '0' || port_begin[i] > '9') {
            return -1;
        }
    }
    long value = strtol(port_begin, NULL, 10);
    if (value < 1 || value > 65535) {
        return -1;
    }
    memcpy(port, port_begin, port_len + 1);
    return 0;
}

/* Wait for a non-blocking connect to finish. Returns 1 on success. */
static bool wait_connected(int fd, int timeout_ms, int *out_error)
{
    struct pollfd pfd = {fd, POLLOUT, 0};
    int rc;

    do {
        rc = poll(&pfd, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);

    if (rc == 0) {
        *out_error = ETIMEDOUT;
        return false;
    }
    if (rc < 0) {
        *out_error = errno;
        return false;
    }

    int so_error = 0;
    socklen_t so_len = sizeof so_error;
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &so_len) != 0) {
        *out_error = errno;
        return false;
    }
    if (so_error != 0) {
        *out_error = so_error;
        return false;
    }
    return true;
}

/* Resolve and connect one address. Returns the fd, or -1 with err set. */
static int open_socket(const struct addrinfo *addr, char *err, size_t err_size)
{
    int fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (fd < 0) {
        set_error(err, err_size, "connect failed: %s", strerror(errno));
        return -1;
    }

    /* Bench runs on macOS: never let a dead peer raise SIGPIPE. */
#ifdef SO_NOSIGPIPE
    int no_sigpipe = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof no_sigpipe);
#endif
    int no_delay = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof no_delay);

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        set_error(err, err_size, "connect failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    int rc = connect(fd, addr->ai_addr, addr->ai_addrlen);
    if (rc == 0) {
        return fd;
    }
    if (errno != EINPROGRESS) {
        set_error(err, err_size, "connect failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    int connect_error = 0;
    if (!wait_connected(fd, WSC_STEP_TIMEOUT_MS, &connect_error)) {
        set_error(err, err_size, "connect failed: %s", strerror(connect_error));
        close(fd);
        return -1;
    }
    return fd;
}

static int send_all(const uint8_t *data, size_t len, char *err, size_t err_size)
{
    size_t done = 0;
    int64_t deadline = now_ms() + WSC_STEP_TIMEOUT_MS;

    while (done < len) {
        ssize_t sent = send(g_fd, data + done, len - done, 0);
        if (sent > 0) {
            done += (size_t)sent;
            continue;
        }
        if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            set_error(err, err_size, "send failed: %s", strerror(errno));
            return -1;
        }

        int left = remaining_ms(deadline);
        if (left == 0) {
            set_error(err, err_size, "timeout");
            return -1;
        }

        struct pollfd pfd = {g_fd, POLLOUT, 0};
        int rc;
        do {
            rc = poll(&pfd, 1, left);
        } while (rc < 0 && errno == EINTR);
        if (rc < 0) {
            set_error(err, err_size, "send failed: %s", strerror(errno));
            return -1;
        }
    }
    return 0;
}

static int send_frame(ws_opcode_t opcode, const uint8_t *payload, size_t len, char *err,
                      size_t err_size)
{
    uint8_t frame[WSC_FRAME_MAX];
    uint8_t mask[4];

    arc4random_buf(mask, sizeof mask);

    int encoded = ws_encode_frame(opcode, payload, len, mask, frame, sizeof frame);
    if (encoded < 0) {
        set_error(err, err_size, "message too large");
        return -1;
    }
    return send_all(frame, (size_t)encoded, err, err_size);
}

static int send_text(const char *text, char *err, size_t err_size)
{
    return send_frame(WS_OP_TEXT, (const uint8_t *)text, strlen(text), err, err_size);
}

static int send_control(ws_opcode_t opcode, const uint8_t *payload, size_t len, char *err,
                        size_t err_size)
{
    uint8_t frame[WSC_CONTROL_FRAME_MAX];
    uint8_t mask[4];

    arc4random_buf(mask, sizeof mask);

    int encoded = ws_encode_frame(opcode, payload, len, mask, frame, sizeof frame);
    if (encoded < 0) {
        set_error(err, err_size, "send failed");
        return -1;
    }
    return send_all(frame, (size_t)encoded, err, err_size);
}

/* Drop n consumed bytes from the front of the read buffer. */
static void consume(size_t n)
{
    if (n >= g_rlen) {
        g_rlen = 0;
        return;
    }
    memmove(g_rbuf, g_rbuf + n, g_rlen - n);
    g_rlen -= n;
}

/* Read a little more into the buffer. 1 = got data, 0 = timeout, -1 = closed/error. */
static int receive_more(int timeout_ms, char *err, size_t err_size)
{
    if (g_rlen >= sizeof g_rbuf) {
        set_error(err, err_size, "message too large");
        return -1;
    }

    struct pollfd pfd = {g_fd, POLLIN, 0};
    int rc;
    do {
        rc = poll(&pfd, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);

    if (rc == 0) {
        return 0;
    }
    if (rc < 0) {
        set_error(err, err_size, "recv failed: %s", strerror(errno));
        return -1;
    }

    ssize_t got = recv(g_fd, g_rbuf + g_rlen, sizeof g_rbuf - g_rlen, 0);
    if (got == 0) {
        set_error(err, err_size, "closed");
        return -1;
    }
    if (got < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return 0;
        }
        set_error(err, err_size, "recv failed: %s", strerror(errno));
        return -1;
    }

    g_rlen += (size_t)got;
    return 1;
}

/*
 * Handle one decoded frame: answer pings, ignore pongs/binary, join text
 * fragments. Returns 1 when a complete text message is in buf, 0 to continue,
 * and -1 on close or error.
 */
static int handle_frame(const ws_frame_t *frame, char *buf, size_t size, size_t *len,
                        char *err, size_t err_size)
{
    switch (frame->opcode) {
    case WS_OP_PING:
        return send_control(WS_OP_PONG, frame->payload, frame->payload_len, err, err_size);
    case WS_OP_PONG:
        return 0;
    case WS_OP_CLOSE:
        set_error(err, err_size, "closed");
        return -1;
    case WS_OP_BINARY:
        return 0;
    case WS_OP_TEXT:
        g_msg_len = 0;
        g_assembling = true;
        break;
    case WS_OP_CONT:
        if (!g_assembling) {
            return 0;
        }
        break;
    default:
        return 0;
    }

    if (frame->payload_len > sizeof g_msg - g_msg_len) {
        set_error(err, err_size, "message too large");
        return -1;
    }
    memcpy(g_msg + g_msg_len, frame->payload, frame->payload_len);
    g_msg_len += frame->payload_len;

    if (!frame->fin) {
        return 0;
    }
    g_assembling = false;

    if (g_msg_len >= size) {
        set_error(err, err_size, "message too large");
        return -1;
    }
    memcpy(buf, g_msg, g_msg_len);
    buf[g_msg_len] = '\0';
    *len = g_msg_len;
    return 1;
}

int wsc_read(char *buf, size_t size, size_t *len, int timeout_ms, char *err,
             size_t err_size)
{
    clear_error(err, err_size);
    if (len != NULL) {
        *len = 0;
    }
    if (buf == NULL || len == NULL || size == 0) {
        set_error(err, err_size, "bad argument");
        return -1;
    }
    if (g_fd < 0) {
        set_error(err, err_size, "closed");
        return -1;
    }

    if (timeout_ms < 0) {
        timeout_ms = 0;
    }
    int64_t deadline = now_ms() + timeout_ms;
    bool received_once = false;   /* a 0 ms read must still check the socket once (non-blocking) */

    for (;;) {
        while (g_rlen > 0) {
            ws_frame_t frame;
            int used = ws_decode_frame(g_rbuf, g_rlen, &frame);

            if (used < 0) {
                set_error(err, err_size, "bad frame");
                return -1;
            }
            if (used == 0) {
                if (g_rlen >= sizeof g_rbuf) {
                    set_error(err, err_size, "message too large");
                    return -1;
                }
                break;
            }

            int rc = handle_frame(&frame, buf, size, len, err, err_size);
            consume((size_t)used);
            if (rc != 0) {
                return rc;
            }
        }

        int left = remaining_ms(deadline);
        if (left == 0 && received_once) {
            return 0;
        }
        received_once = true;

        int got = receive_more(left, err, err_size);
        if (got < 0) {
            return -1;
        }
        if (got == 0) {
            return 0;
        }
    }
}

int wsc_subscribe(const char *const *entity_ids, size_t count)
{
    char text[WSC_TEXT_MAX];
    char err[64];
    int id = g_next_id;

    if (ha_ws_subscribe_msg(id, entity_ids, count, text, sizeof text) < 0) {
        return -1;
    }
    if (send_text(text, err, sizeof err) != 0) {
        return -1;
    }
    g_next_id = id + 1;
    return id;
}

int wsc_call(const char *domain, const char *service, const char *entity_id)
{
    char text[WSC_TEXT_MAX];
    char err[64];
    int id = g_next_id;

    if (ha_ws_call_msg(id, domain, service, entity_id, text, sizeof text) < 0) {
        return -1;
    }
    if (send_text(text, err, sizeof err) != 0) {
        return -1;
    }
    g_next_id = id + 1;
    return id;
}

int wsc_ping(void)
{
    char text[64];
    char err[64];
    int id = g_next_id;

    if (ha_ws_ping_msg(id, text, sizeof text) < 0) {
        return -1;
    }
    if (send_text(text, err, sizeof err) != 0) {
        return -1;
    }
    g_next_id = id + 1;
    return id;
}

/* Upgrade the connection. The read buffer keeps any frame bytes received early. */
static int do_handshake(const char *authority, char *err, size_t err_size)
{
    uint8_t raw_key[16];
    char key[25];
    char request[512];

    arc4random_buf(raw_key, sizeof raw_key);
    base64_encode(raw_key, sizeof raw_key, key);

    int request_len = ws_handshake_request(authority, "/api/websocket", key, request,
                                           sizeof request);
    if (request_len < 0) {
        set_error(err, err_size, "handshake failed");
        return -1;
    }
    if (send_all((const uint8_t *)request, (size_t)request_len, err, err_size) != 0) {
        return -1;
    }

    int64_t deadline = now_ms() + WSC_STEP_TIMEOUT_MS;
    for (;;) {
        int header_len = ws_handshake_response((const char *)g_rbuf, g_rlen);
        if (header_len > 0) {
            consume((size_t)header_len);
            return 0;
        }
        if (header_len < 0) {
            set_error(err, err_size, "handshake refused");
            return -1;
        }

        int left = remaining_ms(deadline);
        if (left == 0) {
            set_error(err, err_size, "timeout");
            return -1;
        }

        int got = receive_more(left, err, err_size);
        if (got < 0) {
            return -1;
        }
        if (got == 0) {
            set_error(err, err_size, "timeout");
            return -1;
        }
    }
}

/* Wait for auth_required, send the token, and wait for auth_ok. */
static int do_login(const char *token, char *err, size_t err_size)
{
    char message[1024];
    char text[1024];
    int64_t deadline = now_ms() + WSC_STEP_TIMEOUT_MS;

    for (;;) {
        int left = remaining_ms(deadline);
        if (left == 0) {
            set_error(err, err_size, "timeout");
            return -1;
        }

        size_t len = 0;
        int rc = wsc_read(message, sizeof message, &len, left, err, err_size);
        if (rc < 0) {
            return -1;
        }
        if (rc == 0) {
            set_error(err, err_size, "timeout");
            return -1;
        }

        ha_ws_msg_t msg;
        if (ha_ws_parse(message, len, &msg) != 0) {
            continue;
        }

        if (msg.type == HA_WS_AUTH_REQUIRED) {
            int text_len = ha_ws_auth_msg(token, text, sizeof text);
            if (text_len < 0) {
                set_error(err, err_size, "token cannot be sent");
                return -1;
            }
            if (send_text(text, err, err_size) != 0) {
                return -1;
            }
        } else if (msg.type == HA_WS_AUTH_OK) {
            return 0;
        } else if (msg.type == HA_WS_AUTH_INVALID) {
            set_error(err, err_size, "%s",
                      msg.error[0] != '\0' ? msg.error : "token rejected");
            return -2;
        }
    }
}

int wsc_connect(const char *ha_url, const char *token, char *err, size_t err_size)
{
    char host[256];
    char port[16];
    char authority[300];

    clear_error(err, err_size);
    if (ha_url == NULL || token == NULL) {
        set_error(err, err_size, "bad argument");
        return -1;
    }

    int parsed = parse_url(ha_url, host, sizeof host, port, sizeof port, authority,
                           sizeof authority);
    if (parsed == -3) {
        return -3;
    }
    if (parsed != 0) {
        set_error(err, err_size, "bad url");
        return -1;
    }

    wsc_close();

    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *addresses = NULL;
    int gai = getaddrinfo(host, port, &hints, &addresses);
    if (gai != 0) {
        set_error(err, err_size, "connect failed: %s", gai_strerror(gai));
        return -1;
    }

    int fd = -1;
    for (const struct addrinfo *addr = addresses; addr != NULL; addr = addr->ai_next) {
        fd = open_socket(addr, err, err_size);
        if (fd >= 0) {
            break;
        }
    }
    freeaddrinfo(addresses);

    if (fd < 0) {
        return -1;
    }

    g_fd = fd;
    g_next_id = 1;
    g_rlen = 0;
    g_msg_len = 0;
    g_assembling = false;

    if (do_handshake(authority, err, err_size) != 0) {
        wsc_close();
        return -1;
    }

    int login = do_login(token, err, err_size);
    if (login != 0) {
        wsc_close();
        return login;
    }
    return 0;
}

void wsc_close(void)
{
    if (g_fd >= 0) {
        close(g_fd);
        g_fd = -1;
    }
    g_rlen = 0;
    g_msg_len = 0;
    g_assembling = false;
}
