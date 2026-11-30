// T-004 acceptance tests: key image -> JPEG. Decoded with the test-only stb_image to check real output.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>
#include "key_jpeg.h"

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

void setUp(void) {}
void tearDown(void) {}

static key_image_t img, img2;
static uint8_t jpg[KEY_JPEG_MAX_SIZE + 64];
static uint8_t jpg2[KEY_JPEG_MAX_SIZE];

/* Decode jpg[0..len) and return pixels (caller frees), asserting 72x72x3. */
static uint8_t *decode(const uint8_t *data, size_t len) {
    int w = 0, h = 0, n = 0;
    uint8_t *px = stbi_load_from_memory(data, (int)len, &w, &h, &n, 3);
    TEST_ASSERT_NOT_NULL_MESSAGE(px, "output did not decode as JPEG");
    TEST_ASSERT_EQUAL_INT(72, w);
    TEST_ASSERT_EQUAL_INT(72, h);
    return px;
}

static double mean_abs_error(const uint8_t *a, const uint8_t *b) {
    long sum = 0;
    for (size_t i = 0; i < sizeof img.px; i++) sum += abs((int)a[i] - (int)b[i]);
    return (double)sum / (double)sizeof img.px;
}

static void test_jpeg_valid_markers_and_size(void) {
    key_image_render(&img, (rgb_t){0, 0, 128}, "Hi");
    size_t len = 12345;
    TEST_ASSERT_EQUAL_INT(0, key_image_to_jpeg(&img, jpg, sizeof jpg, &len));
    TEST_ASSERT_TRUE(len > 100);
    TEST_ASSERT_TRUE(len <= sizeof jpg);
    TEST_ASSERT_EQUAL_HEX8(0xFF, jpg[0]);
    TEST_ASSERT_EQUAL_HEX8(0xD8, jpg[1]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, jpg[len - 2]);
    TEST_ASSERT_EQUAL_HEX8(0xD9, jpg[len - 1]);
    free(decode(jpg, len));
}

static void test_jpeg_solid_color_roundtrip(void) {
    key_image_fill(&img, (rgb_t){220, 30, 40});
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(0, key_image_to_jpeg(&img, jpg, sizeof jpg, &len));
    uint8_t *px = decode(jpg, len);
    for (int i = 0; i < 72 * 72; i++) {
        TEST_ASSERT_INT_WITHIN(10, 220, px[i * 3]);
        TEST_ASSERT_INT_WITHIN(10, 30, px[i * 3 + 1]);
        TEST_ASSERT_INT_WITHIN(10, 40, px[i * 3 + 2]);
    }
    free(px);
}

static void test_jpeg_text_roundtrip(void) {
    key_image_render(&img, (rgb_t){0, 0, 0}, "SOLAR\n3.2kW");
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(0, key_image_to_jpeg(&img, jpg, sizeof jpg, &len));
    uint8_t *px = decode(jpg, len);
    TEST_ASSERT_TRUE_MESSAGE(mean_abs_error(px, img.px) < 8.0, "decoded image differs too much from source");
    free(px);
}

static void test_jpeg_differs_per_image(void) {
    key_image_render(&img, (rgb_t){0, 0, 0}, "ON");
    key_image_render(&img2, (rgb_t){0, 0, 0}, "OFF");
    size_t a = 0, b = 0;
    TEST_ASSERT_EQUAL_INT(0, key_image_to_jpeg(&img, jpg, sizeof jpg, &a));
    TEST_ASSERT_EQUAL_INT(0, key_image_to_jpeg(&img2, jpg2, sizeof jpg2, &b));
    TEST_ASSERT_FALSE(a == b && memcmp(jpg, jpg2, a) == 0);
}

static void test_jpeg_busy_image_fits_max(void) {
    key_image_render(&img, (rgb_t){0, 90, 0}, "W#M@%&W#M\n@%&W#M@%&\nQ8B0g$WMN");
    /* add noise for a worst-ish case */
    for (size_t i = 0; i < sizeof img.px; i += 7) img.px[i] ^= (uint8_t)(i * 31);
    size_t len = 0;
    TEST_ASSERT_EQUAL_INT(0, key_image_to_jpeg(&img, jpg2, KEY_JPEG_MAX_SIZE, &len));
    TEST_ASSERT_TRUE(len <= KEY_JPEG_MAX_SIZE);
}

static void test_jpeg_rejects_small_buffer(void) {
    key_image_render(&img, (rgb_t){0, 0, 128}, "Hi");
    memset(jpg, 0xAA, sizeof jpg);
    size_t len = 999;
    TEST_ASSERT_EQUAL_INT(-2, key_image_to_jpeg(&img, jpg, 100, &len));
    TEST_ASSERT_EQUAL_UINT(0, len);
    for (size_t i = 100; i < sizeof jpg; i++) TEST_ASSERT_EQUAL_HEX8(0xAA, jpg[i]); /* no overrun */
}

static void test_jpeg_rejects_null(void) {
    size_t len = 7;
    TEST_ASSERT_EQUAL_INT(-1, key_image_to_jpeg(NULL, jpg, sizeof jpg, &len));
    TEST_ASSERT_EQUAL_INT(-1, key_image_to_jpeg(&img, NULL, sizeof jpg, &len));
    TEST_ASSERT_EQUAL_INT(-1, key_image_to_jpeg(&img, jpg, sizeof jpg, NULL));
    TEST_ASSERT_EQUAL_UINT(7, len);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_jpeg_valid_markers_and_size);
    RUN_TEST(test_jpeg_solid_color_roundtrip);
    RUN_TEST(test_jpeg_text_roundtrip);
    RUN_TEST(test_jpeg_differs_per_image);
    RUN_TEST(test_jpeg_busy_image_fits_max);
    RUN_TEST(test_jpeg_rejects_small_buffer);
    RUN_TEST(test_jpeg_rejects_null);
    return UNITY_END();
}
