// T-019b acceptance tests: WebSocket handshake + frames. Byte examples from RFC 6455 section 5.7.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "ws_frame.h"

static uint8_t buf[70000];
static char text[512];
static ws_frame_t fr;

void setUp(void) { memset(buf, 0xEE, sizeof buf); memset(text, 'x', sizeof text); memset(&fr, 0x55, sizeof fr); }
void tearDown(void) {}

/* ---------- handshake ---------- */

static void test_handshake_request(void) {
    const char *want =
        "GET /api/websocket HTTP/1.1\r\n"
        "Host: 192.168.1.50:8123\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n";
    TEST_ASSERT_EQUAL_INT((int)strlen(want),
        ws_handshake_request("192.168.1.50:8123", "/api/websocket", "dGhlIHNhbXBsZSBub25jZQ==", text, sizeof text));
    TEST_ASSERT_EQUAL_STRING(want, text);
}

static void test_handshake_request_errors(void) {
    const char *key = "dGhlIHNhbXBsZSBub25jZQ==";
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request("", "/api/websocket", key, text, sizeof text));
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request("evil\r\nX: y", "/api/websocket", key, text, sizeof text));
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request("ha.local", "api/websocket", key, text, sizeof text)); /* no leading / */
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request("ha.local", "/a b", key, text, sizeof text));
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request("ha.local", "/api/websocket", "short", text, sizeof text));
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request("ha.local", "/api/websocket", key, text, 40));
    TEST_ASSERT_EQUAL_CHAR('\0', text[0]);
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_request(NULL, "/api/websocket", key, text, sizeof text));
}

static void test_handshake_response_ok(void) {
    const char *resp =
        "HTTP/1.1 101 Switching Protocols\r\n"
        "upgrade: WebSocket\r\n"
        "Connection: upgrade\r\n"
        "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n"
        "\r\n";
    size_t n = strlen(resp);
    TEST_ASSERT_EQUAL_INT((int)n, ws_handshake_response(resp, n));

    /* the first frame may arrive in the same read: only the header is consumed */
    memcpy(text, resp, n);
    memcpy(text + n, "\x81\x05Hello", 7);
    TEST_ASSERT_EQUAL_INT((int)n, ws_handshake_response(text, n + 7));
}

static void test_handshake_response_incomplete(void) {
    const char *part = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n";
    TEST_ASSERT_EQUAL_INT(0, ws_handshake_response(part, strlen(part)));
    TEST_ASSERT_EQUAL_INT(0, ws_handshake_response(part, 0));
}

static void test_handshake_response_refused(void) {
    const char *nf = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_response(nf, strlen(nf)));
    const char *no_upgrade = "HTTP/1.1 101 Switching Protocols\r\nConnection: upgrade\r\n\r\n";
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_response(no_upgrade, strlen(no_upgrade)));
    const char *wrong = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: h2c\r\n\r\n";
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_response(wrong, strlen(wrong)));
    TEST_ASSERT_EQUAL_INT(-1, ws_handshake_response(NULL, 10));
}

/* ---------- client frames (masked) ---------- */

static const uint8_t MASK[4] = {0x37, 0xfa, 0x21, 0x3d};

static void test_encode_masked_hello(void) {
    const uint8_t want[] = {0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58};
    TEST_ASSERT_EQUAL_INT(11, ws_encode_frame(WS_OP_TEXT, (const uint8_t *)"Hello", 5, MASK, buf, sizeof buf));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, buf, 11);
}

static void test_encode_lengths(void) {
    static uint8_t payload[65536];
    const uint8_t zero_mask[4] = {0, 0, 0, 0};
    for (size_t i = 0; i < sizeof payload; i++) payload[i] = (uint8_t)i;

    /* 125: 7-bit length */
    TEST_ASSERT_EQUAL_INT(2 + 4 + 125, ws_encode_frame(WS_OP_TEXT, payload, 125, zero_mask, buf, sizeof buf));
    TEST_ASSERT_EQUAL_HEX8(0x80 | 125, buf[1]);

    /* 256: 16-bit length */
    TEST_ASSERT_EQUAL_INT(2 + 2 + 4 + 256, ws_encode_frame(WS_OP_BINARY, payload, 256, zero_mask, buf, sizeof buf));
    const uint8_t h16[] = {0x82, 0xFE, 0x01, 0x00};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(h16, buf, 4);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(payload, buf + 8, 256);   /* zero mask: payload unchanged */

    /* 65536: 64-bit length */
    TEST_ASSERT_EQUAL_INT(2 + 8 + 4 + 65536, ws_encode_frame(WS_OP_BINARY, payload, 65536, zero_mask, buf, sizeof buf));
    const uint8_t h64[] = {0x82, 0xFF, 0, 0, 0, 0, 0, 1, 0, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(h64, buf, 10);
}

static void test_encode_mask_applied_to_long_payload(void) {
    uint8_t payload[300];
    memset(payload, 0, sizeof payload);
    ws_encode_frame(WS_OP_TEXT, payload, sizeof payload, MASK, buf, sizeof buf);
    /* header 4 bytes + mask 4 bytes; payload of zeros becomes the repeating mask */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(MASK, buf + 4, 4);
    for (size_t i = 0; i < sizeof payload; i++) {
        TEST_ASSERT_EQUAL_HEX8(MASK[i % 4], buf[8 + i]);
    }
}

static void test_encode_control_and_errors(void) {
    TEST_ASSERT_EQUAL_INT(6, ws_encode_frame(WS_OP_PONG, NULL, 0, MASK, buf, sizeof buf));
    const uint8_t pong[] = {0x8A, 0x80, 0x37, 0xfa, 0x21, 0x3d};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(pong, buf, 6);

    uint8_t big[126] = {0};
    TEST_ASSERT_EQUAL_INT(-1, ws_encode_frame(WS_OP_PING, big, 126, MASK, buf, sizeof buf)); /* control > 125 */
    TEST_ASSERT_EQUAL_INT(-1, ws_encode_frame(WS_OP_TEXT, (const uint8_t *)"Hello", 5, MASK, buf, 10)); /* too small */
    TEST_ASSERT_EQUAL_INT(-1, ws_encode_frame(WS_OP_TEXT, NULL, 5, MASK, buf, sizeof buf));
    TEST_ASSERT_EQUAL_INT(-1, ws_encode_frame(WS_OP_TEXT, (const uint8_t *)"Hello", 5, NULL, buf, sizeof buf));
    TEST_ASSERT_EQUAL_INT(-1, ws_encode_frame((ws_opcode_t)3, (const uint8_t *)"Hello", 5, MASK, buf, sizeof buf));
}

/* ---------- server frames (unmasked) ---------- */

static void test_decode_hello(void) {
    const uint8_t in[] = {0x81, 0x05, 'H', 'e', 'l', 'l', 'o'};
    TEST_ASSERT_EQUAL_INT(7, ws_decode_frame(in, sizeof in, &fr));
    TEST_ASSERT_EQUAL_INT(WS_OP_TEXT, fr.opcode);
    TEST_ASSERT_TRUE(fr.fin);
    TEST_ASSERT_EQUAL_size_t(5, fr.payload_len);
    TEST_ASSERT_EQUAL_PTR(in + 2, fr.payload);
}

static void test_decode_fragment_and_ping(void) {
    const uint8_t first[] = {0x01, 0x03, 'H', 'e', 'l'};
    TEST_ASSERT_EQUAL_INT(5, ws_decode_frame(first, sizeof first, &fr));
    TEST_ASSERT_EQUAL_INT(WS_OP_TEXT, fr.opcode);
    TEST_ASSERT_FALSE(fr.fin);
    const uint8_t cont[] = {0x80, 0x02, 'l', 'o'};
    TEST_ASSERT_EQUAL_INT(4, ws_decode_frame(cont, sizeof cont, &fr));
    TEST_ASSERT_EQUAL_INT(WS_OP_CONT, fr.opcode);
    TEST_ASSERT_TRUE(fr.fin);
    const uint8_t ping[] = {0x89, 0x05, 'H', 'e', 'l', 'l', 'o'};
    TEST_ASSERT_EQUAL_INT(7, ws_decode_frame(ping, sizeof ping, &fr));
    TEST_ASSERT_EQUAL_INT(WS_OP_PING, fr.opcode);
}

static void test_decode_extended_lengths(void) {
    memset(buf, 'a', sizeof buf);
    buf[0] = 0x81; buf[1] = 126; buf[2] = 0x01; buf[3] = 0x00;           /* 256 */
    TEST_ASSERT_EQUAL_INT(4 + 256, ws_decode_frame(buf, 4 + 256, &fr));
    TEST_ASSERT_EQUAL_size_t(256, fr.payload_len);
    TEST_ASSERT_EQUAL_PTR(buf + 4, fr.payload);

    memset(buf, 'b', sizeof buf);
    const uint8_t h64[] = {0x82, 127, 0, 0, 0, 0, 0, 1, 0, 0};          /* 65536 */
    memcpy(buf, h64, sizeof h64);
    TEST_ASSERT_EQUAL_INT(10 + 65536, ws_decode_frame(buf, 10 + 65536, &fr));
    TEST_ASSERT_EQUAL_size_t(65536, fr.payload_len);
    TEST_ASSERT_EQUAL_INT(WS_OP_BINARY, fr.opcode);
}

static void test_decode_incomplete(void) {
    const uint8_t in[] = {0x81, 0x05, 'H', 'e', 'l', 'l', 'o'};
    for (size_t n = 0; n < sizeof in; n++) {
        TEST_ASSERT_EQUAL_INT(0, ws_decode_frame(in, n, &fr));
    }
    const uint8_t h16[] = {0x81, 126, 0x01};                             /* length bytes not all there */
    TEST_ASSERT_EQUAL_INT(0, ws_decode_frame(h16, sizeof h16, &fr));
    const uint8_t h16full[] = {0x81, 126, 0x01, 0x00, 'a'};              /* payload not all there */
    TEST_ASSERT_EQUAL_INT(0, ws_decode_frame(h16full, sizeof h16full, &fr));
}

static void test_decode_two_frames_in_one_buffer(void) {
    const uint8_t in[] = {0x81, 0x02, 'h', 'i', 0x8A, 0x00};
    int n = ws_decode_frame(in, sizeof in, &fr);
    TEST_ASSERT_EQUAL_INT(4, n);
    TEST_ASSERT_EQUAL_INT(2, ws_decode_frame(in + n, sizeof in - (size_t)n, &fr));
    TEST_ASSERT_EQUAL_INT(WS_OP_PONG, fr.opcode);
    TEST_ASSERT_EQUAL_size_t(0, fr.payload_len);
}

static void test_decode_invalid(void) {
    const uint8_t masked[] = {0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58};
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(masked, sizeof masked, &fr));  /* servers never mask */
    const uint8_t rsv[] = {0xC1, 0x00};
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(rsv, sizeof rsv, &fr));        /* RSV1 set */
    const uint8_t op3[] = {0x83, 0x00};
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(op3, sizeof op3, &fr));        /* reserved opcode */
    const uint8_t frag_ping[] = {0x09, 0x00};
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(frag_ping, sizeof frag_ping, &fr)); /* control must be FIN */
    const uint8_t long_ping[] = {0x89, 126, 0x00, 0x80};
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(long_ping, sizeof long_ping, &fr)); /* control > 125 */
    const uint8_t huge[] = {0x82, 127, 0x80, 0, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(huge, sizeof huge, &fr));      /* 64-bit top bit set */
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(NULL, 4, &fr));
    TEST_ASSERT_EQUAL_INT(-1, ws_decode_frame(masked, sizeof masked, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_handshake_request);
    RUN_TEST(test_handshake_request_errors);
    RUN_TEST(test_handshake_response_ok);
    RUN_TEST(test_handshake_response_incomplete);
    RUN_TEST(test_handshake_response_refused);
    RUN_TEST(test_encode_masked_hello);
    RUN_TEST(test_encode_lengths);
    RUN_TEST(test_encode_mask_applied_to_long_payload);
    RUN_TEST(test_encode_control_and_errors);
    RUN_TEST(test_decode_hello);
    RUN_TEST(test_decode_fragment_and_ping);
    RUN_TEST(test_decode_extended_lengths);
    RUN_TEST(test_decode_incomplete);
    RUN_TEST(test_decode_two_frames_in_one_buffer);
    RUN_TEST(test_decode_invalid);
    return UNITY_END();
}
