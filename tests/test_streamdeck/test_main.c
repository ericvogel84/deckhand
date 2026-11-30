// T-002 acceptance tests: Stream Deck MK.2 protocol helpers (pure C, no hardware).
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unity.h>
#include "streamdeck.h"

void setUp(void) {}
void tearDown(void) {}

/* ---------- key reports ---------- */

static void make_report(uint8_t *r, size_t len) {
    memset(r, 0, len);
    r[0] = 0x01;
    r[2] = SD_KEY_COUNT; /* header bytes, contents ignored by the parser */
}

static void test_parse_no_keys_pressed(void) {
    uint8_t r[SD_KEY_REPORT_MIN_SIZE];
    make_report(r, sizeof r);
    bool p[SD_KEY_COUNT];
    memset(p, 1, sizeof p);
    TEST_ASSERT_EQUAL_INT(0, sd_parse_key_report(r, sizeof r, p));
    for (int i = 0; i < SD_KEY_COUNT; i++) TEST_ASSERT_FALSE(p[i]);
}

static void test_parse_first_last_and_middle_keys(void) {
    uint8_t r[512]; /* real reports are long; trailing bytes must be ignored */
    make_report(r, sizeof r);
    r[4 + 0] = 1;
    r[4 + 7] = 1;
    r[4 + 14] = 1;
    r[4 + 15] = 1; /* beyond key 14: not a key */
    bool p[SD_KEY_COUNT];
    TEST_ASSERT_EQUAL_INT(0, sd_parse_key_report(r, sizeof r, p));
    for (int i = 0; i < SD_KEY_COUNT; i++) {
        bool expect = (i == 0 || i == 7 || i == 14);
        TEST_ASSERT_EQUAL_MESSAGE(expect, p[i], "key state mismatch");
    }
}

static void test_parse_nonzero_counts_as_pressed(void) {
    uint8_t r[SD_KEY_REPORT_MIN_SIZE];
    make_report(r, sizeof r);
    r[4 + 3] = 0xFF;
    bool p[SD_KEY_COUNT];
    TEST_ASSERT_EQUAL_INT(0, sd_parse_key_report(r, sizeof r, p));
    TEST_ASSERT_TRUE(p[3]);
    TEST_ASSERT_FALSE(p[2]);
}

static void test_parse_rejects_short_report(void) {
    uint8_t r[SD_KEY_REPORT_MIN_SIZE];
    make_report(r, sizeof r);
    r[4] = 1;
    bool p[SD_KEY_COUNT];
    memset(p, 0, sizeof p);
    TEST_ASSERT_EQUAL_INT(-1, sd_parse_key_report(r, SD_KEY_REPORT_MIN_SIZE - 1, p));
    TEST_ASSERT_FALSE(p[0]); /* untouched */
}

static void test_parse_rejects_wrong_report_id(void) {
    uint8_t r[SD_KEY_REPORT_MIN_SIZE];
    make_report(r, sizeof r);
    r[0] = 0x02;
    r[4] = 1;
    bool p[SD_KEY_COUNT];
    memset(p, 0, sizeof p);
    TEST_ASSERT_EQUAL_INT(-1, sd_parse_key_report(r, sizeof r, p));
    TEST_ASSERT_FALSE(p[0]);
}

static void test_parse_rejects_null(void) {
    uint8_t r[SD_KEY_REPORT_MIN_SIZE];
    make_report(r, sizeof r);
    bool p[SD_KEY_COUNT];
    TEST_ASSERT_EQUAL_INT(-1, sd_parse_key_report(NULL, sizeof r, p));
    TEST_ASSERT_EQUAL_INT(-1, sd_parse_key_report(r, sizeof r, NULL));
}

/* ---------- image packets ---------- */

static uint8_t img[2500];
static uint8_t out[SD_IMAGE_REPORT_SIZE + 16];

static void fill_image(void) {
    for (size_t i = 0; i < sizeof img; i++) img[i] = (uint8_t)(i * 7 + 3);
}

static void test_image_packet_count(void) {
    TEST_ASSERT_EQUAL_INT(-1, sd_image_packet_count(0));
    TEST_ASSERT_EQUAL_INT(1, sd_image_packet_count(1));
    TEST_ASSERT_EQUAL_INT(1, sd_image_packet_count(1016));
    TEST_ASSERT_EQUAL_INT(2, sd_image_packet_count(1017));
    TEST_ASSERT_EQUAL_INT(3, sd_image_packet_count(2500));
}

static void test_image_single_packet(void) {
    fill_image();
    memset(out, 0xAA, sizeof out);
    TEST_ASSERT_EQUAL_INT(1024, sd_build_image_packet(4, img, 300, 0, out, SD_IMAGE_REPORT_SIZE));
    const uint8_t hdr[8] = {0x02, 0x07, 4, 1, 300 & 0xFF, 300 >> 8, 0, 0};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(hdr, out, 8);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(img, out + 8, 300);
    for (int i = 8 + 300; i < 1024; i++) TEST_ASSERT_EQUAL_HEX8(0, out[i]); /* zero padding */
    TEST_ASSERT_EQUAL_HEX8(0xAA, out[1024]); /* nothing written past the packet */
}

static void test_image_multi_page_slicing(void) {
    fill_image(); /* 2500 bytes -> 1016 + 1016 + 468 */
    const size_t lens[3] = {1016, 1016, 468};
    for (unsigned page = 0; page < 3; page++) {
        memset(out, 0xAA, sizeof out);
        TEST_ASSERT_EQUAL_INT(1024, sd_build_image_packet(14, img, sizeof img, page, out, sizeof out));
        TEST_ASSERT_EQUAL_HEX8(0x02, out[0]);
        TEST_ASSERT_EQUAL_HEX8(0x07, out[1]);
        TEST_ASSERT_EQUAL_UINT8(14, out[2]);
        TEST_ASSERT_EQUAL_UINT8(page == 2 ? 1 : 0, out[3]);
        TEST_ASSERT_EQUAL_UINT16(lens[page], (uint16_t)(out[4] | (out[5] << 8)));
        TEST_ASSERT_EQUAL_UINT16(page, (uint16_t)(out[6] | (out[7] << 8)));
        TEST_ASSERT_EQUAL_HEX8_ARRAY(img + page * 1016, out + 8, lens[page]);
        for (size_t i = 8 + lens[page]; i < 1024; i++) TEST_ASSERT_EQUAL_HEX8(0, out[i]);
    }
}

static void test_image_exact_fit_is_single_last_packet(void) {
    fill_image();
    TEST_ASSERT_EQUAL_INT(1024, sd_build_image_packet(0, img, 1016, 0, out, sizeof out));
    TEST_ASSERT_EQUAL_UINT8(1, out[3]);
    TEST_ASSERT_EQUAL_UINT16(1016, (uint16_t)(out[4] | (out[5] << 8)));
    TEST_ASSERT_EQUAL_HEX8(img[1015], out[1023]);
}

static void test_image_rejects_bad_args(void) {
    fill_image();
    memset(out, 0xAA, sizeof out);
    TEST_ASSERT_EQUAL_INT(-1, sd_build_image_packet(15, img, 100, 0, out, sizeof out));   /* bad key */
    TEST_ASSERT_EQUAL_INT(-1, sd_build_image_packet(0, img, 100, 1, out, sizeof out));    /* page past end */
    TEST_ASSERT_EQUAL_INT(-1, sd_build_image_packet(0, img, 0, 0, out, sizeof out));      /* empty image */
    TEST_ASSERT_EQUAL_INT(-1, sd_build_image_packet(0, NULL, 100, 0, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, sd_build_image_packet(0, img, 100, 0, NULL, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, sd_build_image_packet(0, img, 100, 0, out, 1023));          /* buffer too small */
    TEST_ASSERT_EQUAL_HEX8(0xAA, out[0]); /* nothing written on error */
}

/* ---------- feature reports ---------- */

static void test_brightness_report(void) {
    uint8_t b[40];
    memset(b, 0xAA, sizeof b);
    TEST_ASSERT_EQUAL_INT(32, sd_build_brightness_report(42, b, sizeof b));
    TEST_ASSERT_EQUAL_HEX8(0x03, b[0]);
    TEST_ASSERT_EQUAL_HEX8(0x08, b[1]);
    TEST_ASSERT_EQUAL_UINT8(42, b[2]);
    for (int i = 3; i < 32; i++) TEST_ASSERT_EQUAL_HEX8(0, b[i]);
    TEST_ASSERT_EQUAL_HEX8(0xAA, b[32]);
}

static void test_brightness_clamps_to_100(void) {
    uint8_t b[32];
    TEST_ASSERT_EQUAL_INT(32, sd_build_brightness_report(250, b, sizeof b));
    TEST_ASSERT_EQUAL_UINT8(100, b[2]);
    TEST_ASSERT_EQUAL_INT(32, sd_build_brightness_report(0, b, sizeof b));
    TEST_ASSERT_EQUAL_UINT8(0, b[2]);
}

static void test_brightness_rejects_small_buffer(void) {
    uint8_t b[32];
    memset(b, 0xAA, sizeof b);
    TEST_ASSERT_EQUAL_INT(-1, sd_build_brightness_report(50, b, 31));
    TEST_ASSERT_EQUAL_HEX8(0xAA, b[0]);
    TEST_ASSERT_EQUAL_INT(-1, sd_build_brightness_report(50, NULL, 32));
}

static void test_reset_report(void) {
    uint8_t b[32];
    memset(b, 0xAA, sizeof b);
    TEST_ASSERT_EQUAL_INT(32, sd_build_reset_report(b, sizeof b));
    TEST_ASSERT_EQUAL_HEX8(0x03, b[0]);
    TEST_ASSERT_EQUAL_HEX8(0x02, b[1]);
    for (int i = 2; i < 32; i++) TEST_ASSERT_EQUAL_HEX8(0, b[i]);
    TEST_ASSERT_EQUAL_INT(-1, sd_build_reset_report(b, 10));
    TEST_ASSERT_EQUAL_INT(-1, sd_build_reset_report(NULL, 32));
}

/* ---------- key diffing ---------- */

static void test_diff_reports_changes_in_order(void) {
    bool prev[SD_KEY_COUNT] = {0}, cur[SD_KEY_COUNT] = {0};
    prev[9] = true;           /* 9 released */
    cur[2] = true;            /* 2 pressed */
    cur[14] = true;           /* 14 pressed */
    prev[5] = cur[5] = true;  /* 5 held: no event */
    sd_key_event_t ev[SD_KEY_COUNT];
    TEST_ASSERT_EQUAL_INT(3, sd_diff_keys(prev, cur, ev, SD_KEY_COUNT));
    TEST_ASSERT_EQUAL_UINT8(2, ev[0].key);  TEST_ASSERT_TRUE(ev[0].pressed);
    TEST_ASSERT_EQUAL_UINT8(9, ev[1].key);  TEST_ASSERT_FALSE(ev[1].pressed);
    TEST_ASSERT_EQUAL_UINT8(14, ev[2].key); TEST_ASSERT_TRUE(ev[2].pressed);
}

static void test_diff_no_changes(void) {
    bool s[SD_KEY_COUNT] = {0};
    s[1] = true;
    sd_key_event_t ev[1];
    TEST_ASSERT_EQUAL_INT(0, sd_diff_keys(s, s, ev, 1));
}

static void test_diff_respects_max_events(void) {
    bool prev[SD_KEY_COUNT] = {0}, cur[SD_KEY_COUNT];
    memset(cur, 1, sizeof cur);
    sd_key_event_t ev[3];
    TEST_ASSERT_EQUAL_INT(2, sd_diff_keys(prev, cur, ev, 2));
    TEST_ASSERT_EQUAL_UINT8(0, ev[0].key);
    TEST_ASSERT_EQUAL_UINT8(1, ev[1].key);
    TEST_ASSERT_EQUAL_INT(0, sd_diff_keys(prev, cur, NULL, 0));
    TEST_ASSERT_EQUAL_INT(-1, sd_diff_keys(NULL, cur, ev, 2));
    TEST_ASSERT_EQUAL_INT(-1, sd_diff_keys(prev, cur, NULL, 2));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_no_keys_pressed);
    RUN_TEST(test_parse_first_last_and_middle_keys);
    RUN_TEST(test_parse_nonzero_counts_as_pressed);
    RUN_TEST(test_parse_rejects_short_report);
    RUN_TEST(test_parse_rejects_wrong_report_id);
    RUN_TEST(test_parse_rejects_null);
    RUN_TEST(test_image_packet_count);
    RUN_TEST(test_image_single_packet);
    RUN_TEST(test_image_multi_page_slicing);
    RUN_TEST(test_image_exact_fit_is_single_last_packet);
    RUN_TEST(test_image_rejects_bad_args);
    RUN_TEST(test_brightness_report);
    RUN_TEST(test_brightness_clamps_to_100);
    RUN_TEST(test_brightness_rejects_small_buffer);
    RUN_TEST(test_reset_report);
    RUN_TEST(test_diff_reports_changes_in_order);
    RUN_TEST(test_diff_no_changes);
    RUN_TEST(test_diff_respects_max_events);
    return UNITY_END();
}
