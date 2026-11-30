// T-003 acceptance tests: key image rendering (color + text label) and 180° rotation.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "key_image.h"

void setUp(void) {}
void tearDown(void) {}

static key_image_t img, ref;

static const rgb_t BLACK = {0, 0, 0};
static const rgb_t WHITE = {255, 255, 255};
static const rgb_t NAVY = {0, 0, 128};

/* Glyph 'H' from font8x8_basic (public domain), copied here so the test checks real pixels. LSB = leftmost. */
static const uint8_t GLYPH_H[8] = {0x33, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x33, 0x00};

static int same(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

/* Expected-image builder: background plus 'H' glyphs at given positions/scale. */
static void expect_bg(rgb_t bg) {
    for (int i = 0; i < KEY_IMAGE_SIZE * KEY_IMAGE_SIZE; i++) {
        ref.px[i * 3] = bg.r; ref.px[i * 3 + 1] = bg.g; ref.px[i * 3 + 2] = bg.b;
    }
}
static void expect_H(int x0, int y0, int scale, rgb_t fg) {
    for (int row = 0; row < 8; row++)
        for (int col = 0; col < 8; col++)
            if (GLYPH_H[row] & (1u << col))
                for (int dy = 0; dy < scale; dy++)
                    for (int dx = 0; dx < scale; dx++) {
                        int x = x0 + col * scale + dx, y = y0 + row * scale + dy;
                        uint8_t *p = &ref.px[(y * KEY_IMAGE_SIZE + x) * 3];
                        p[0] = fg.r; p[1] = fg.g; p[2] = fg.b;
                    }
}
static void assert_matches_ref(void) {
    for (int y = 0; y < KEY_IMAGE_SIZE; y++)
        for (int x = 0; x < KEY_IMAGE_SIZE; x++) {
            const uint8_t *e = &ref.px[(y * KEY_IMAGE_SIZE + x) * 3];
            rgb_t g = key_image_get(&img, x, y);
            if (!(g.r == e[0] && g.g == e[1] && g.b == e[2])) {
                char msg[80];
                snprintf(msg, sizeof msg, "pixel (%d,%d) got %u,%u,%u want %u,%u,%u", x, y,
                         g.r, g.g, g.b, e[0], e[1], e[2]);
                TEST_FAIL_MESSAGE(msg);
            }
        }
}

/* ---------- fill / get ---------- */

static void test_fill_sets_every_pixel(void) {
    rgb_t c = {10, 200, 30};
    key_image_fill(&img, c);
    TEST_ASSERT_TRUE(same(c, key_image_get(&img, 0, 0)));
    TEST_ASSERT_TRUE(same(c, key_image_get(&img, 71, 71)));
    TEST_ASSERT_TRUE(same(c, key_image_get(&img, 35, 12)));
    TEST_ASSERT_EQUAL_UINT8(10, img.px[0]);
    TEST_ASSERT_EQUAL_UINT8(30, img.px[sizeof img.px - 1]);
}

static void test_get_layout_and_out_of_range(void) {
    key_image_fill(&img, WHITE);
    img.px[(5 * 72 + 7) * 3 + 1] = 99; /* pixel (7,5) green channel */
    TEST_ASSERT_EQUAL_UINT8(99, key_image_get(&img, 7, 5).g);
    TEST_ASSERT_TRUE(same(BLACK, key_image_get(&img, -1, 0)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_get(&img, 72, 0)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_get(&img, 0, 72)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_get(NULL, 0, 0)));
}

/* ---------- text color ---------- */

static void test_text_color_by_luminance(void) {
    TEST_ASSERT_TRUE(same(WHITE, key_image_text_color(BLACK)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_text_color(WHITE)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_text_color((rgb_t){255, 255, 0})));  /* yellow L=225 */
    TEST_ASSERT_TRUE(same(WHITE, key_image_text_color(NAVY)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_text_color((rgb_t){128, 128, 128}))); /* L=128 */
    TEST_ASSERT_TRUE(same(WHITE, key_image_text_color((rgb_t){127, 127, 127}))); /* L=127 */
}

/* ---------- render ---------- */

static void test_render_single_char_scale2_centered(void) {
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, NAVY, "H"));
    expect_bg(NAVY);
    expect_H(28, 28, 2, WHITE); /* 16x16 block centered */
    assert_matches_ref();
}

static void test_render_four_chars_scale2_black_on_light(void) {
    rgb_t yellow = {255, 255, 0};
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, yellow, "HHHH"));
    expect_bg(yellow);
    for (int i = 0; i < 4; i++) expect_H(4 + i * 16, 28, 2, BLACK); /* 64 wide: x0=4 */
    assert_matches_ref();
}

static void test_render_five_chars_drops_to_scale1(void) {
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, BLACK, "HHHHH"));
    expect_bg(BLACK);
    for (int i = 0; i < 5; i++) expect_H(16 + i * 8, 32, 1, WHITE); /* 40 wide: x0=16, y0=32 */
    assert_matches_ref();
}

static void test_render_two_lines_scale2(void) {
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, BLACK, "H\nHH"));
    expect_bg(BLACK);
    /* block = 2*16 + 4 = 36 -> y0 = 18; line 2 top = 18 + 20 = 38 */
    expect_H(28, 18, 2, WHITE);
    expect_H(20, 38, 2, WHITE);
    expect_H(36, 38, 2, WHITE);
    assert_matches_ref();
}

static void test_render_three_lines_scale1(void) {
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, BLACK, "H\nH\nH"));
    expect_bg(BLACK);
    /* block = 3*8 + 2*2 = 28 -> y0 = 22; lines at 22, 32, 42; x0 = 32 */
    expect_H(32, 22, 1, WHITE);
    expect_H(32, 32, 1, WHITE);
    expect_H(32, 42, 1, WHITE);
    assert_matches_ref();
}

static void test_render_full_width_nine_chars(void) {
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, BLACK, "HHHHHHHHH"));
    expect_bg(BLACK);
    for (int i = 0; i < 9; i++) expect_H(i * 8, 32, 1, WHITE);
    assert_matches_ref();
}

static void test_render_truncates_long_line(void) {
    TEST_ASSERT_EQUAL_INT(1, key_image_render(&img, BLACK, "HHHHHHHHHHHH"));
    expect_bg(BLACK);
    for (int i = 0; i < 9; i++) expect_H(i * 8, 32, 1, WHITE);
    assert_matches_ref();
}

static void test_render_truncates_extra_lines(void) {
    TEST_ASSERT_EQUAL_INT(1, key_image_render(&img, BLACK, "H\nH\nH\nH"));
    expect_bg(BLACK);
    expect_H(32, 22, 1, WHITE);
    expect_H(32, 32, 1, WHITE);
    expect_H(32, 42, 1, WHITE);
    assert_matches_ref();
}

static void test_render_unprintable_as_question_mark(void) {
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, BLACK, "?"));
    memcpy(ref.px, img.px, sizeof ref.px);
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, BLACK, "\x01"));
    assert_matches_ref();
    /* and '?' is not blank */
    int lit = 0;
    for (int y = 0; y < 72; y++) for (int x = 0; x < 72; x++) lit += same(WHITE, key_image_get(&img, x, y));
    TEST_ASSERT_TRUE(lit > 0);
}

static void test_render_empty_and_null_label_is_plain_fill(void) {
    rgb_t c = {1, 2, 3};
    expect_bg(c);
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, c, ""));
    assert_matches_ref();
    key_image_fill(&img, WHITE);
    TEST_ASSERT_EQUAL_INT(0, key_image_render(&img, c, NULL));
    assert_matches_ref();
}

static void test_render_null_image(void) {
    TEST_ASSERT_EQUAL_INT(-1, key_image_render(NULL, BLACK, "H"));
}

/* ---------- rotation ---------- */

static void test_rotate_moves_pixels(void) {
    key_image_fill(&img, BLACK);
    uint8_t *p = &img.px[(3 * 72 + 10) * 3]; /* pixel (10,3) */
    p[0] = 200; p[1] = 100; p[2] = 50;
    key_image_rotate_180(&img);
    TEST_ASSERT_TRUE(same(((rgb_t){200, 100, 50}), key_image_get(&img, 61, 68)));
    TEST_ASSERT_TRUE(same(BLACK, key_image_get(&img, 10, 3)));
}

static void test_rotate_twice_is_identity(void) {
    key_image_render(&img, NAVY, "Hi!\nok");
    memcpy(ref.px, img.px, sizeof ref.px);
    key_image_rotate_180(&img);
    TEST_ASSERT_FALSE(memcmp(ref.px, img.px, sizeof ref.px) == 0); /* asymmetric label really moved */
    key_image_rotate_180(&img);
    assert_matches_ref();
    key_image_rotate_180(NULL); /* must not crash */
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_fill_sets_every_pixel);
    RUN_TEST(test_get_layout_and_out_of_range);
    RUN_TEST(test_text_color_by_luminance);
    RUN_TEST(test_render_single_char_scale2_centered);
    RUN_TEST(test_render_four_chars_scale2_black_on_light);
    RUN_TEST(test_render_five_chars_drops_to_scale1);
    RUN_TEST(test_render_two_lines_scale2);
    RUN_TEST(test_render_three_lines_scale1);
    RUN_TEST(test_render_full_width_nine_chars);
    RUN_TEST(test_render_truncates_long_line);
    RUN_TEST(test_render_truncates_extra_lines);
    RUN_TEST(test_render_unprintable_as_question_mark);
    RUN_TEST(test_render_empty_and_null_label_is_plain_fill);
    RUN_TEST(test_render_null_image);
    RUN_TEST(test_rotate_moves_pixels);
    RUN_TEST(test_rotate_twice_is_identity);
    return UNITY_END();
}
