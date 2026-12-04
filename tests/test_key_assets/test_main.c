// T-024 acceptance tests: generated key assets (themes from tokens.json, fonts, icons) and their lookups.
#include <stdint.h>
#include <string.h>
#include <unity.h>
#include "key_assets.h"

void setUp(void) {}
void tearDown(void) {}

static void assert_rgb(uint8_t r, uint8_t g, uint8_t b, rgb_t c) {
    TEST_ASSERT_EQUAL_HEX8(r, c.r);
    TEST_ASSERT_EQUAL_HEX8(g, c.g);
    TEST_ASSERT_EQUAL_HEX8(b, c.b);
}

static void test_themes_match_tokens(void) {
    const key_theme_t *nw = key_theme(KEY_THEME_NORTH_WOODS);
    const key_theme_t *rp = key_theme(KEY_THEME_RISO_PAPER);
    TEST_ASSERT_NOT_NULL(nw);
    TEST_ASSERT_NOT_NULL(rp);
    TEST_ASSERT_EQUAL_STRING("north-woods", nw->id);
    TEST_ASSERT_EQUAL_STRING("North Woods", nw->name);
    TEST_ASSERT_EQUAL_STRING("riso-paper", rp->id);
    assert_rgb(0x0B, 0x11, 0x0F, nw->ground);
    assert_rgb(0x22, 0x30, 0x2B, nw->tile);
    assert_rgb(0xED, 0xE6, 0xD3, nw->ink);
    assert_rgb(0x8B, 0xD1, 0x7C, nw->role[KEY_ROLE_ENERGY]);
    assert_rgb(0xF2, 0xC1, 0x4E, nw->role[KEY_ROLE_LIGHT]);
    assert_rgb(0xF0, 0x6A, 0x57, nw->role[KEY_ROLE_ALERT]);
    assert_rgb(0x7C, 0xC6, 0xEE, nw->role[KEY_ROLE_MEDIA]);
    assert_rgb(0xAE, 0xBB, 0xB4, nw->role[KEY_ROLE_NEUTRAL]);
    assert_rgb(0x0B, 0x11, 0x0F, nw->on_role[KEY_ROLE_MEDIA]);
    assert_rgb(0xF7, 0xE5, 0xC0, rp->ground);                    /* owner picks on the deck, 2026-12-04 */
    assert_rgb(0xEA, 0xCF, 0xA0, rp->tile);
    assert_rgb(0xF0, 0x7C, 0x1A, rp->role[KEY_ROLE_LIGHT]);
    assert_rgb(0x2B, 0x27, 0x24, rp->on_role[KEY_ROLE_LIGHT]);
    assert_rgb(0x00, 0x80, 0x5A, rp->role[KEY_ROLE_ENERGY]);
    assert_rgb(0xD0, 0x2A, 0x20, rp->role[KEY_ROLE_ALERT]);
    assert_rgb(0x57, 0x51, 0x4A, rp->role[KEY_ROLE_NEUTRAL]);
    assert_rgb(0xFF, 0xFD, 0xF7, rp->on_role[KEY_ROLE_ENERGY]);
    TEST_ASSERT_NULL(key_theme(KEY_THEME_COUNT));
    TEST_ASSERT_NULL(key_theme((key_theme_id_t)-1));
}

static void test_geometry_from_tokens(void) {
    TEST_ASSERT_EQUAL_INT(72, KEY_PX);
    TEST_ASSERT_EQUAL_INT(3, KEY_TILE_X);
    TEST_ASSERT_EQUAL_INT(66, KEY_TILE_W);
    TEST_ASSERT_EQUAL_INT(12, KEY_TILE_RADIUS);
    TEST_ASSERT_EQUAL_INT(6, KEY_SAFE_INSET);
    TEST_ASSERT_EQUAL_INT(36, KEY_ICON_LABEL_SIZE);
    TEST_ASSERT_EQUAL_INT(18, KEY_ICON_LABEL_X);
    TEST_ASSERT_EQUAL_INT(8, KEY_ICON_LABEL_Y);
    TEST_ASSERT_EQUAL_INT(44, KEY_ICON_ONLY_SIZE);
    TEST_ASSERT_EQUAL_INT(14, KEY_ICON_ONLY_X);
    TEST_ASSERT_EQUAL_INT(62, KEY_LABEL_BASELINE_Y);
    TEST_ASSERT_EQUAL_INT(58, KEY_LABEL_MAX_WIDTH);
    TEST_ASSERT_EQUAL_INT(30, KEY_VALUE_CENTER_Y);
    TEST_ASSERT_EQUAL_INT(60, KEY_VALUE_MAX_WIDTH);
}

static int coverage_pct(const uint8_t *m, int n) {
    int on = 0;
    for (int i = 0; i < n * n; i++) on += m[i] >= 128;
    return on * 100 / (n * n);
}

static void test_icons(void) {
    for (int i = 0; i < KEY_ICON_COUNT; i++) {
        const uint8_t *a = key_icon_mask((key_icon_t)i, 36);
        const uint8_t *b = key_icon_mask((key_icon_t)i, 44);
        TEST_ASSERT_NOT_NULL(a);
        TEST_ASSERT_NOT_NULL(b);
        int ca = coverage_pct(a, 36), cb = coverage_pct(b, 44);
        TEST_ASSERT_TRUE_MESSAGE(ca >= 8 && ca <= 85, "36 px icon coverage out of range");
        TEST_ASSERT_TRUE_MESSAGE(cb >= 8 && cb <= 85, "44 px icon coverage out of range");
        TEST_ASSERT_INT_WITHIN(12, ca, cb);         /* same icon, similar share of its box */
        const uint8_t *s = key_icon_mask((key_icon_t)i, KEY_ICON_SMALL_SIZE);   /* T-044: 24 px */
        TEST_ASSERT_NOT_NULL(s);
        TEST_ASSERT_INT_WITHIN(12, ca, coverage_pct(s, KEY_ICON_SMALL_SIZE));
    }
    TEST_ASSERT_EQUAL_INT(3, KEY_ICON_SIZE_COUNT);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(key_icon_mask(KEY_ICON_LOCK, 36), key_icon_mask(KEY_ICON_LOCK_OPEN, 36), 36 * 36));
    TEST_ASSERT_NOT_EQUAL(0, memcmp(key_icon_mask(KEY_ICON_PLAY, 44), key_icon_mask(KEY_ICON_PAUSE, 44), 44 * 44));
    TEST_ASSERT_NULL(key_icon_mask(KEY_ICON_LOCK, 40));
    TEST_ASSERT_NULL(key_icon_mask(KEY_ICON_COUNT, 36));
}

static void test_icons_are_antialiased(void) {
    const uint8_t *m = key_icon_mask(KEY_ICON_LIGHTBULB, 36);
    int mid = 0;
    for (int i = 0; i < 36 * 36; i++) mid += m[i] > 20 && m[i] < 235;
    TEST_ASSERT_TRUE(mid > 10);
}

static void check_glyph_bounds(const key_font_t *f) {
    for (uint16_t i = 0; i < f->count; i++) {
        const key_glyph_t *g = &f->glyphs[i];
        TEST_ASSERT_TRUE((uint32_t)g->offset + (uint32_t)g->w * g->h <= f->bitmap_size);
        if (i > 0) TEST_ASSERT_TRUE(f->glyphs[i - 1].codepoint < g->codepoint);
    }
}

static void test_label_fonts(void) {
    const key_font_id_t ids[] = {KEY_FONT_LABEL_14, KEY_FONT_LABEL_12, KEY_FONT_LABEL_11,
                                 KEY_FONT_LABEL_10, KEY_FONT_LABEL_9};   /* 10, 9: T-029 */
    const int nfonts = (int)(sizeof ids / sizeof ids[0]);
    const int px[] = {14, 12, 11, 10, 9};
    for (int k = 0; k < nfonts; k++) {
        const key_font_t *f = key_font(ids[k]);
        TEST_ASSERT_NOT_NULL(f);
        TEST_ASSERT_EQUAL_INT(px[k], f->px);
        TEST_ASSERT_EQUAL_INT(96, f->count);       /* 0x20..0x7E + degree sign */
        for (uint32_t cp = 0x20; cp <= 0x7E; cp++) TEST_ASSERT_NOT_NULL(key_font_glyph(f, cp));
        TEST_ASSERT_NOT_NULL(key_font_glyph(f, 0xB0));
        TEST_ASSERT_NULL(key_font_glyph(f, 0xE9));
        TEST_ASSERT_NULL(key_font_glyph(f, 0x1F));
        check_glyph_bounds(f);
        const key_glyph_t *sp = key_font_glyph(f, ' ');
        TEST_ASSERT_EQUAL_INT(0, sp->w);
        TEST_ASSERT_TRUE(sp->advance > 0);
        const key_glyph_t *H = key_font_glyph(f, 'H');
        TEST_ASSERT_TRUE(H->advance > key_font_glyph(f, 'I')->advance);
        TEST_ASSERT_TRUE(key_font_glyph(f, 'W')->w > key_font_glyph(f, 'I')->w);
        /* capitals sit on the baseline and are roughly 0.7 em tall */
        TEST_ASSERT_INT_WITHIN(1, H->top, H->h);
        TEST_ASSERT_TRUE(H->h >= px[k] * 6 / 10 && H->h <= px[k] * 8 / 10);
        /* 'g' descends below the baseline */
        const key_glyph_t *g = key_font_glyph(f, 'g');
        TEST_ASSERT_TRUE(g->h > g->top);
    }
    TEST_ASSERT_TRUE(key_font_glyph(key_font(KEY_FONT_LABEL_14), 'M')->advance >
                     key_font_glyph(key_font(KEY_FONT_LABEL_11), 'M')->advance);
}

static void test_value_fonts(void) {
    const key_font_id_t ids[] = {KEY_FONT_VALUE_36, KEY_FONT_VALUE_30, KEY_FONT_VALUE_24, KEY_FONT_VALUE_20};
    const int px[] = {36, 30, 24, 20};
    const char *charset = "0123456789.,-:%kWh ";
    int prev_zero = 1000;
    for (int k = 0; k < 4; k++) {
        const key_font_t *f = key_font(ids[k]);
        TEST_ASSERT_NOT_NULL(f);
        TEST_ASSERT_EQUAL_INT(px[k], f->px);
        TEST_ASSERT_EQUAL_INT((int)strlen(charset) + 1, f->count);
        for (const char *c = charset; *c; c++) TEST_ASSERT_NOT_NULL(key_font_glyph(f, (uint8_t)*c));
        TEST_ASSERT_NOT_NULL(key_font_glyph(f, 0xB0));
        TEST_ASSERT_NULL(key_font_glyph(f, 'A'));
        check_glyph_bounds(f);
        const key_glyph_t *z = key_font_glyph(f, '0');
        TEST_ASSERT_TRUE(z->advance < prev_zero);
        prev_zero = z->advance;
        TEST_ASSERT_TRUE(z->h >= px[k] / 2);        /* Anton digits are tall */
        TEST_ASSERT_INT_WITHIN(1, z->top, z->h);    /* sits on the baseline */
    }
    TEST_ASSERT_NULL(key_font(KEY_FONT_COUNT));
    TEST_ASSERT_NULL(key_font_glyph(NULL, '0'));
}

static void test_glyph_bitmaps_have_ink(void) {
    const key_font_t *f = key_font(KEY_FONT_VALUE_36);
    const key_glyph_t *g = key_font_glyph(f, '8');
    int sum = 0;
    for (uint32_t i = 0; i < (uint32_t)g->w * g->h; i++) sum += f->bitmap[g->offset + i] >= 128;
    TEST_ASSERT_TRUE(sum > g->w * g->h / 4);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_themes_match_tokens);
    RUN_TEST(test_geometry_from_tokens);
    RUN_TEST(test_icons);
    RUN_TEST(test_icons_are_antialiased);
    RUN_TEST(test_label_fonts);
    RUN_TEST(test_value_fonts);
    RUN_TEST(test_glyph_bitmaps_have_ink);
    return UNITY_END();
}
