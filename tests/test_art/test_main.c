// T-040 acceptance tests (ADR-013): the album-art box downscaler (art.h) and the art look on a key (key_face).
#include <stdlib.h>
#include <string.h>
#include <unity.h>
#include "art.h"
#include "key_face.h"
#include "key_tokens.h"
#include "key_view.h"

static uint8_t out[ART_SIZE * ART_SIZE * 3];
static art_scaler_t sc;
static uint8_t row[3000 * 3];

void setUp(void) { memset(out, 0xAB, sizeof out); memset(&sc, 0, sizeof sc); }
void tearDown(void) {}

static const uint8_t *px(int x, int y) { return &out[(y * ART_SIZE + x) * 3]; }

/* Feed a w x h source whose pixel (x, y) is f(x, y). */
typedef void (*pixel_fn)(uint32_t x, uint32_t y, uint8_t *rgb);
static void feed(uint32_t w, uint32_t h, pixel_fn f) {
    TEST_ASSERT_EQUAL_INT(0, art_scaler_begin(&sc, w, h, out));
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) f(x, y, &row[x * 3]);
        art_scaler_row(&sc, y, row);
    }
}

static void solid(uint32_t x, uint32_t y, uint8_t *c) { (void)x; (void)y; c[0] = 200; c[1] = 100; c[2] = 50; }
static void halves(uint32_t x, uint32_t y, uint8_t *c) { (void)y; uint8_t v = x < 200 ? 0 : 255; c[0] = c[1] = c[2] = v; }
static void checker(uint32_t x, uint32_t y, uint8_t *c) { uint8_t v = ((x + y) & 1) ? 255 : 0; c[0] = c[1] = c[2] = v; }
static void blocks(uint32_t x, uint32_t y, uint8_t *c) { c[0] = (uint8_t)(x * 7); c[1] = (uint8_t)(y * 7); c[2] = 9; }
static void bars(uint32_t x, uint32_t y, uint8_t *c) { (void)y; uint8_t v = x < 100 ? 255 : 0; c[0] = v; c[1] = 0; c[2] = 0; }

static void test_size_is_the_tile(void) {
    TEST_ASSERT_EQUAL_INT(KEY_TILE_W, ART_SIZE);
    TEST_ASSERT_TRUE(sizeof(art_scaler_t) <= 2048);           /* small: lives on a task stack or static */
}

static void test_solid_400_png_size(void) {
    feed(400, 400, solid);
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    for (int i = 0; i < ART_SIZE * ART_SIZE; i++) {
        TEST_ASSERT_EQUAL_UINT8(200, out[i * 3]);
        TEST_ASSERT_EQUAL_UINT8(100, out[i * 3 + 1]);
        TEST_ASSERT_EQUAL_UINT8(50, out[i * 3 + 2]);
    }
}

static void test_box_filter_averages(void) {
    feed(132, 132, checker);                                   /* 2x2 source pixels per output pixel */
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_UINT8_WITHIN(2, 127, px(10, 10)[0]);           /* not nearest-neighbour black or white */
    TEST_ASSERT_UINT8_WITHIN(2, 127, px(65, 65)[0]);
}

static void test_left_and_right_halves(void) {
    feed(400, 400, halves);
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_EQUAL_UINT8(0, px(0, 30)[0]);
    TEST_ASSERT_EQUAL_UINT8(0, px(31, 30)[0]);
    TEST_ASSERT_EQUAL_UINT8(255, px(34, 30)[0]);
    TEST_ASSERT_EQUAL_UINT8(255, px(65, 30)[0]);
}

static void test_wide_image_center_cropped(void) {
    feed(300, 100, bars);                                      /* crop keeps x 100..199: all black */
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_EQUAL_UINT8(0, px(0, 0)[0]);
    TEST_ASSERT_EQUAL_UINT8(0, px(33, 33)[0]);
    TEST_ASSERT_EQUAL_UINT8(0, px(65, 65)[0]);
}

static void test_tall_image_center_cropped(void) {
    TEST_ASSERT_EQUAL_INT(0, art_scaler_begin(&sc, 66, 198, out));    /* crop keeps rows 66..131 */
    for (uint32_t y = 0; y < 198; y++) {
        for (uint32_t x = 0; x < 66; x++) {
            row[x * 3] = (uint8_t)y; row[x * 3 + 1] = 0; row[x * 3 + 2] = 0;
        }
        art_scaler_row(&sc, y, row);
    }
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_EQUAL_UINT8(66, px(5, 0)[0]);
    TEST_ASSERT_EQUAL_UINT8(131, px(5, 65)[0]);
}

static void test_exact_size_copies(void) {
    feed(66, 66, blocks);
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_EQUAL_UINT8(7 * 13, px(13, 20)[0]);
    TEST_ASSERT_EQUAL_UINT8(7 * 20, px(13, 20)[1]);
}

static void test_small_image_upscaled(void) {
    feed(33, 33, blocks);                                      /* each source pixel becomes 2x2 */
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_EQUAL_UINT8(7 * 5, px(10, 0)[0]);
    TEST_ASSERT_EQUAL_UINT8(7 * 5, px(11, 0)[0]);
    TEST_ASSERT_EQUAL_UINT8(7 * 6, px(12, 0)[0]);
    TEST_ASSERT_EQUAL_UINT8(7 * 20, px(0, 40)[1]);
    TEST_ASSERT_EQUAL_UINT8(7 * 20, px(0, 41)[1]);
}

static void test_big_jpeg_size(void) {
    feed(3000, 3000, solid);                                   /* no overflow in the sums */
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    TEST_ASSERT_EQUAL_UINT8(200, px(40, 40)[0]);
}

static void test_early_stop_reports_failure(void) {
    TEST_ASSERT_EQUAL_INT(0, art_scaler_begin(&sc, 400, 400, out));
    for (uint32_t y = 0; y < 200; y++) {
        for (uint32_t x = 0; x < 400; x++) solid(x, y, &row[x * 3]);
        art_scaler_row(&sc, y, row);
    }
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_finish(&sc));         /* the decode stopped half way */
}

static void test_rows_out_of_order_ignored(void) {
    TEST_ASSERT_EQUAL_INT(0, art_scaler_begin(&sc, 66, 66, out));
    for (uint32_t x = 0; x < 66; x++) blocks(x, 5, &row[x * 3]);
    art_scaler_row(&sc, 5, row);
    art_scaler_row(&sc, 3, row);                               /* going back: ignored, no crash */
    art_scaler_row(&sc, 66, row);                              /* past the end: ignored */
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_finish(&sc));
}

static void test_bad_arguments(void) {
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_begin(NULL, 10, 10, out));
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_begin(&sc, 0, 10, out));
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_begin(&sc, 10, 0, out));
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_begin(&sc, 10, 10, NULL));
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_begin(&sc, 20000, 10, out));     /* wider than ART_MAX_SOURCE */
    art_scaler_row(NULL, 0, row);
    TEST_ASSERT_EQUAL_INT(-1, art_scaler_finish(NULL));
}

/* ---------- the art on a key ---------- */

static key_image_t img;
static const uint8_t *ipx(int x, int y) { return &img.px[(y * KEY_IMAGE_SIZE + x) * 3]; }

static void art_face(bool dim) {
    feed(66, 66, solid);
    TEST_ASSERT_EQUAL_INT(0, art_scaler_finish(&sc));
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_TOGGLE;
    f.role = KEY_ROLE_MEDIA;
    f.icon = KEY_ICON_PLAY;
    f.icon_only = true;
    f.art = out;
    f.art_dim = dim;
    key_face_render(&img, key_theme(KEY_THEME_RISO_PAPER), &f);
}

static void test_art_fills_the_rounded_tile(void) {
    const key_theme_t *t = key_theme(KEY_THEME_RISO_PAPER);
    art_face(false);
    TEST_ASSERT_EQUAL_UINT8(200, ipx(36, 36)[0]);              /* playing: the art as is, no icon */
    TEST_ASSERT_EQUAL_UINT8(100, ipx(36, 36)[1]);
    TEST_ASSERT_EQUAL_UINT8(200, ipx(10, 36)[0]);
    TEST_ASSERT_EQUAL_UINT8(t->ground.r, ipx(0, 0)[0]);        /* outside the tile: ground */
    TEST_ASSERT_EQUAL_UINT8(t->ground.g, ipx(4, 4)[1]);        /* rounded corner: ground */
    TEST_ASSERT_EQUAL_UINT8(t->ground.b, ipx(71, 71)[2]);
}

static void test_dimmed_art_with_play_icon(void) {
    art_face(true);
    const uint8_t *edge = ipx(10, 36);
    TEST_ASSERT_TRUE(edge[0] < 150 && edge[0] > 0);            /* dimmed */
    const uint8_t *mid = ipx(36, 36);                          /* the play icon covers the center */
    TEST_ASSERT_FALSE(mid[0] == edge[0] && mid[1] == edge[1] && mid[2] == edge[2]);
}

static void test_art_dim_rule(void) {
    key_runtime_t rt;
    memset(&rt, 0, sizeof rt);
    rt.have_state = true;
    strcpy(rt.state.state, "playing");
    TEST_ASSERT_FALSE(key_view_art_dim(&rt));
    strcpy(rt.state.state, "paused");
    TEST_ASSERT_TRUE(key_view_art_dim(&rt));
    strcpy(rt.state.state, "idle");
    TEST_ASSERT_TRUE(key_view_art_dim(&rt));
    TEST_ASSERT_TRUE(key_view_art_dim(NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_size_is_the_tile);
    RUN_TEST(test_solid_400_png_size);
    RUN_TEST(test_box_filter_averages);
    RUN_TEST(test_left_and_right_halves);
    RUN_TEST(test_wide_image_center_cropped);
    RUN_TEST(test_tall_image_center_cropped);
    RUN_TEST(test_exact_size_copies);
    RUN_TEST(test_small_image_upscaled);
    RUN_TEST(test_big_jpeg_size);
    RUN_TEST(test_early_stop_reports_failure);
    RUN_TEST(test_rows_out_of_order_ignored);
    RUN_TEST(test_bad_arguments);
    RUN_TEST(test_art_fills_the_rounded_tile);
    RUN_TEST(test_dimmed_art_with_play_icon);
    RUN_TEST(test_art_dim_rule);
    return UNITY_END();
}
