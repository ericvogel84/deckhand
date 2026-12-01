#include "ws_frame.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#define WS_KEY_LEN 24
#define WS_CONTROL_MAX_PAYLOAD 125

static bool is_printable_ascii(const char *text)
{
    for (const char *ch = text; *ch != '\0'; ch++) {
        if ((unsigned char)*ch < 0x21 || (unsigned char)*ch > 0x7E) {
            return false;
        }
    }
    return true;
}

static bool valid_host(const char *host)
{
    return host != NULL && host[0] != '\0' && is_printable_ascii(host);
}

static bool valid_path(const char *path)
{
    return path != NULL && path[0] == '/' && is_printable_ascii(path);
}

static bool is_base64_char(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
           ch == '+' || ch == '/' || ch == '=';
}

static bool valid_key(const char *key)
{
    if (key == NULL || strlen(key) != WS_KEY_LEN) {
        return false;
    }
    for (size_t i = 0; i < WS_KEY_LEN; i++) {
        if (!is_base64_char(key[i])) {
            return false;
        }
    }
    return true;
}

static void clear_output(char *out, size_t size)
{
    if (out != NULL && size > 0) {
        out[0] = '\0';
    }
}

int ws_handshake_request(const char *host, const char *path, const char *key, char *out,
                         size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || !valid_host(host) || !valid_path(path) || !valid_key(key)) {
        return -1;
    }

    int written = snprintf(out, size,
                           "GET %s HTTP/1.1\r\n"
                           "Host: %s\r\n"
                           "Upgrade: websocket\r\n"
                           "Connection: Upgrade\r\n"
                           "Sec-WebSocket-Key: %s\r\n"
                           "Sec-WebSocket-Version: 13\r\n"
                           "\r\n",
                           path, host, key);
    if (written < 0 || (size_t)written >= size) {
        clear_output(out, size);
        return -1;
    }
    return written;
}

/* Length of the header ending with "\r\n\r\n", or 0 when it isn't in the first len bytes. */
static size_t header_length(const char *buf, size_t len)
{
    for (size_t i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            return i + 4;
        }
    }
    return 0;
}

static bool equals_ignore_case(const char *text, size_t len, const char *lowercase)
{
    if (strlen(lowercase) != len) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        char ch = text[i];
        if (ch >= 'A' && ch <= 'Z') {
            ch = (char)(ch - 'A' + 'a');
        }
        if (ch != lowercase[i]) {
            return false;
        }
    }
    return true;
}

static bool is_space(char ch)
{
    return ch == ' ' || ch == '\t';
}

/* One header line without its CRLF: "Name: value", name and value case-insensitive. */
static bool is_upgrade_websocket(const char *line, size_t len)
{
    size_t colon = 0;
    while (colon < len && line[colon] != ':') {
        colon++;
    }
    if (colon == len) {
        return false;
    }

    size_t name_begin = 0;
    size_t name_end = colon;
    while (name_begin < name_end && is_space(line[name_begin])) {
        name_begin++;
    }
    while (name_end > name_begin && is_space(line[name_end - 1])) {
        name_end--;
    }

    size_t value_begin = colon + 1;
    size_t value_end = len;
    while (value_begin < value_end && is_space(line[value_begin])) {
        value_begin++;
    }
    while (value_end > value_begin && is_space(line[value_end - 1])) {
        value_end--;
    }

    return equals_ignore_case(line + name_begin, name_end - name_begin, "upgrade") &&
           equals_ignore_case(line + value_begin, value_end - value_begin, "websocket");
}

int ws_handshake_response(const char *buf, size_t len)
{
    if (buf == NULL) {
        return -1;
    }

    size_t total = header_length(buf, len);
    if (total == 0) {
        return 0;
    }

    static const char status[] = "HTTP/1.1 101";
    const size_t status_len = sizeof status - 1;
    if (total < status_len || memcmp(buf, status, status_len) != 0) {
        return -1;
    }

    /* Skip the status line; the header ends with an empty line. */
    size_t pos = 0;
    while (pos + 1 < total && !(buf[pos] == '\r' && buf[pos + 1] == '\n')) {
        pos++;
    }
    if (pos + 1 >= total) {
        return -1;
    }
    pos += 2;

    while (pos + 1 < total) {
        if (buf[pos] == '\r' && buf[pos + 1] == '\n') {
            break;
        }
        size_t end = pos;
        while (end + 1 < total && !(buf[end] == '\r' && buf[end + 1] == '\n')) {
            end++;
        }
        if (is_upgrade_websocket(buf + pos, end - pos)) {
            return total > (size_t)INT_MAX ? -1 : (int)total;
        }
        pos = end + 2;
    }
    return -1;
}

static bool is_control_opcode(ws_opcode_t op)
{
    return op == WS_OP_CLOSE || op == WS_OP_PING || op == WS_OP_PONG;
}

static bool is_known_opcode(ws_opcode_t op)
{
    return op == WS_OP_CONT || op == WS_OP_TEXT || op == WS_OP_BINARY || is_control_opcode(op);
}

static void write_masked_length(uint8_t *out, size_t len, size_t *pos)
{
    if (len < 126) {
        out[(*pos)++] = (uint8_t)(0x80 | len);
    } else if (len < 65536) {
        out[(*pos)++] = 0x80 | 126;
        out[(*pos)++] = (uint8_t)(len >> 8);
        out[(*pos)++] = (uint8_t)(len & 0xFF);
    } else {
        out[(*pos)++] = 0x80 | 127;
        for (int shift = 56; shift >= 0; shift -= 8) {
            out[(*pos)++] = (uint8_t)(((uint64_t)len >> shift) & 0xFF);
        }
    }
}

int ws_encode_frame(ws_opcode_t op, const uint8_t *payload, size_t len, const uint8_t mask[4],
                    uint8_t *out, size_t size)
{
    if (out == NULL || mask == NULL || !is_known_opcode(op)) {
        return -1;
    }
    if (payload == NULL && len != 0) {
        return -1;
    }
    if (is_control_opcode(op) && len > WS_CONTROL_MAX_PAYLOAD) {
        return -1;
    }

    size_t header = len < 126 ? 2 : (len < 65536 ? 4 : 10);
    if (len > SIZE_MAX - header - 4) {
        return -1;
    }
    size_t total = header + 4 + len;
    if (total > size || total > (size_t)INT_MAX) {
        return -1;
    }

    size_t pos = 0;
    out[pos++] = (uint8_t)(0x80 | (uint8_t)op);
    write_masked_length(out, len, &pos);
    memcpy(out + pos, mask, 4);
    pos += 4;

    for (size_t i = 0; i < len; i++) {
        out[pos + i] = (uint8_t)(payload[i] ^ mask[i % 4]);
    }
    return (int)total;
}

static size_t read_length(const uint8_t *buf, size_t len7, size_t *header, bool *invalid)
{
    if (len7 < 126) {
        *header = 2;
        return len7;
    }
    if (len7 == 126) {
        *header = 4;
        return ((size_t)buf[2] << 8) | (size_t)buf[3];
    }

    *header = 10;
    if ((buf[2] & 0x80) != 0) {
        *invalid = true;
        return 0;
    }
    uint64_t big = 0;
    for (size_t i = 2; i < 10; i++) {
        big = (big << 8) | buf[i];
    }
#if SIZE_MAX < UINT64_MAX
    if (big > (uint64_t)SIZE_MAX) {
        *invalid = true;
        return 0;
    }
#endif
    return (size_t)big;
}

int ws_decode_frame(const uint8_t *buf, size_t len, ws_frame_t *out)
{
    if (buf == NULL || out == NULL) {
        return -1;
    }
    if (len < 2) {
        return 0;
    }

    bool fin = (buf[0] & 0x80) != 0;
    if ((buf[0] & 0x70) != 0) {
        return -1;
    }
    uint8_t opcode = buf[0] & 0x0F;
    if (!is_known_opcode((ws_opcode_t)opcode)) {
        return -1;
    }
    if ((buf[1] & 0x80) != 0) {
        return -1;
    }

    size_t len7 = buf[1] & 0x7F;
    if (is_control_opcode((ws_opcode_t)opcode) && (!fin || len7 > WS_CONTROL_MAX_PAYLOAD)) {
        return -1;
    }

    size_t header = 0;
    bool invalid = false;
    if (len7 == 126 && len < 4) {
        return 0;
    }
    if (len7 == 127 && len < 10) {
        return 0;
    }
    size_t payload_len = read_length(buf, len7, &header, &invalid);
    if (invalid) {
        return -1;
    }

    if (payload_len > SIZE_MAX - header) {
        return -1;
    }
    size_t total = header + payload_len;
    if (total > (size_t)INT_MAX) {
        return -1;
    }
    if (len < total) {
        return 0;
    }

    out->opcode = (ws_opcode_t)opcode;
    out->fin = fin;
    out->payload = buf + header;
    out->payload_len = payload_len;
    return (int)total;
}
