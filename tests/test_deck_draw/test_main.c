// T-005 acceptance tests: sd_draw_key (render -> rotate -> JPEG -> image packets via a write callback).
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>
#include "deck_draw.h"

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "../test_key_jpeg/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

/* Fake device: records every packet. */
#define MAX_PACKETS 32
typedef struct {
    uint8_t packets[MAX_PACKETS][SD_IMAGE_REPORT_SIZE];
    size_t lens[MAX_PACKETS];
    int count;
    int fail_at; /* index of the write that fails, -1 = never */
} fake_dev_t;

static int fake_write(void *ctx, const uint8_t *data, size_t len) {
    fake_dev_t *d = (fake_dev_t *)ctx;
    if (d->count == d->fail_at) { d->count++; return -1; }
    TEST_ASSERT_TRUE(d->count < MAX_PACKETS);
    TEST_ASSERT_TRUE(len <= SD_IMAGE_REPORT_SIZE);
    memcpy(d->packets[d->count], data, len);
    d->lens[d->count] = len;
    d->count++;
    return 0;
}

static sd_draw_buf_t buf;
static fake_dev_t dev;
static key_image_t expect;

void setUp(void) { memset(&dev, 0, sizeof dev); dev.fail_at = -1; }
void tearDown(void) {}

static void check_packet_headers(uint8_t key) {
    TEST_ASSERT_TRUE(dev.count >= 1);
    for (int i = 0; i < dev.count; i++) {
        const uint8_t *p = dev.packets[i];
        TEST_ASSERT_EQUAL_UINT(SD_IMAGE_REPORT_SIZE, dev.lens[i]);
        TEST_ASSERT_EQUAL_HEX8(0x02, p[0]);
        TEST_ASSERT_EQUAL_HEX8(0x07, p[1]);
        TEST_ASSERT_EQUAL_UINT8(key, p[2]);
        TEST_ASSERT_EQUAL_UINT8(i == dev.count - 1 ? 1 : 0, p[3]);
        TEST_ASSERT_EQUAL_UINT16(i, (uint16_t)(p[6] | (p[7] << 8)));
        uint16_t plen = (uint16_t)(p[4] | (p[5] << 8));
        if (i < dev.count - 1) TEST_ASSERT_EQUAL_UINT16(SD_IMAGE_PAYLOAD_MAX, plen);
        else TEST_ASSERT_TRUE(plen >= 1 && plen <= SD_IMAGE_PAYLOAD_MAX);
    }
}

/* Reassemble payloads into one JPEG; returns its length. */
static size_t reassemble(uint8_t *out, size_t cap) {
    size_t n = 0;
    for (int i = 0; i < dev.count; i++) {
        uint16_t plen = (uint16_t)(dev.packets[i][4] | (dev.packets[i][5] << 8));
        TEST_ASSERT_TRUE(n + plen <= cap);
        memcpy(out + n, dev.packets[i] + SD_IMAGE_HEADER_SIZE, plen);
        n += plen;
    }
    return n;
}

static void test_draw_packets_single_page_text_key(void) {
    TEST_ASSERT_EQUAL_INT(0, sd_draw_key(&buf, 7, (rgb_t){30, 80, 200}, "8", fake_write, &dev));
    TEST_ASSERT_TRUE(dev.count >= 1 && dev.count <= 6); /* text keys are a few KB */
    check_packet_headers(7);
}

static void test_draw_packets_multi_page_busy_key(void) {
    TEST_ASSERT_EQUAL_INT(0, sd_draw_key(&buf, 14, (rgb_t){0, 90, 0},
                                         "W#M@%&W#M\n@%&W#M@%&\nQ8B0g$WMN", fake_write, &dev));
    TEST_ASSERT_TRUE(dev.count >= 2);
    check_packet_headers(14);
}

static void test_draw_payload_is_rotated_jpeg(void) {
    static uint8_t jpg[MAX_PACKETS * SD_IMAGE_PAYLOAD_MAX];
    rgb_t bg = {255, 180, 0};
    TEST_ASSERT_EQUAL_INT(0, sd_draw_key(&buf, 0, bg, "SOLAR\n3.2kW", fake_write, &dev));
    size_t n = reassemble(jpg, sizeof jpg);
    int w = 0, h = 0, c = 0;
    uint8_t *px = stbi_load_from_memory(jpg, (int)n, &w, &h, &c, 3);
    TEST_ASSERT_NOT_NULL_MESSAGE(px, "reassembled payload is not a JPEG");
    TEST_ASSERT_EQUAL_INT(72, w);
    TEST_ASSERT_EQUAL_INT(72, h);

    key_image_render(&expect, bg, "SOLAR\n3.2kW");
    long err_rot = 0, err_upright = 0;
    for (int y = 0; y < 72; y++)
        for (int x = 0; x < 72; x++)
            for (int ch = 0; ch < 3; ch++) {
                int got = px[(y * 72 + x) * 3 + ch];
                int rot = expect.px[((71 - y) * 72 + (71 - x)) * 3 + ch];
                int up = expect.px[(y * 72 + x) * 3 + ch];
                err_rot += abs(got - rot);
                err_upright += abs(got - up);
            }
    free(px);
    TEST_ASSERT_TRUE_MESSAGE(err_rot / (72.0 * 72 * 3) < 8.0, "sent image is not the rotated render");
    TEST_ASSERT_TRUE_MESSAGE(err_upright > err_rot * 4, "image was not rotated");
}

static void test_draw_rejects_bad_args(void) {
    rgb_t c = {1, 2, 3};
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_key(&buf, SD_KEY_COUNT, c, "x", fake_write, &dev));
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_key(NULL, 0, c, "x", fake_write, &dev));
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_key(&buf, 0, c, "x", NULL, &dev));
    TEST_ASSERT_EQUAL_INT(0, dev.count);
}

static void test_draw_truncated_label_still_draws(void) {
    TEST_ASSERT_EQUAL_INT(0, sd_draw_key(&buf, 3, (rgb_t){0, 0, 0}, "THIS LABEL IS WAY TOO LONG", fake_write, &dev));
    TEST_ASSERT_TRUE(dev.count >= 1);
    check_packet_headers(3);
}

static void test_draw_stops_on_write_error(void) {
    dev.fail_at = 0;
    TEST_ASSERT_EQUAL_INT(-3, sd_draw_key(&buf, 1, (rgb_t){0, 90, 0},
                                          "W#M@%&W#M\n@%&W#M@%&\nQ8B0g$WMN", fake_write, &dev));
    TEST_ASSERT_EQUAL_INT(1, dev.count); /* no writes after the failing one */
}

static int same(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

static void test_demo_color_palette(void) {
    TEST_ASSERT_TRUE(same(((rgb_t){200, 30, 30}), sd_demo_color(0)));
    TEST_ASSERT_TRUE(same(((rgb_t){30, 160, 60}), sd_demo_color(1)));
    TEST_ASSERT_TRUE(same(((rgb_t){30, 80, 200}), sd_demo_color(2)));
    TEST_ASSERT_TRUE(same(((rgb_t){255, 180, 0}), sd_demo_color(3)));
    TEST_ASSERT_TRUE(same(((rgb_t){140, 50, 180}), sd_demo_color(4)));
    TEST_ASSERT_TRUE(same(((rgb_t){0, 150, 150}), sd_demo_color(5)));
}

static void test_demo_color_wraps(void) {
    TEST_ASSERT_TRUE(same(sd_demo_color(0), sd_demo_color(6)));
    TEST_ASSERT_TRUE(same(sd_demo_color(4), sd_demo_color(6 * 1000 + 4)));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_draw_packets_single_page_text_key);
    RUN_TEST(test_draw_packets_multi_page_busy_key);
    RUN_TEST(test_draw_payload_is_rotated_jpeg);
    RUN_TEST(test_draw_rejects_bad_args);
    RUN_TEST(test_draw_truncated_label_still_draws);
    RUN_TEST(test_draw_stops_on_write_error);
    RUN_TEST(test_demo_color_palette);
    RUN_TEST(test_demo_color_wraps);
    return UNITY_END();
}
