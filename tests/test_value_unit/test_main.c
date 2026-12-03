// T-028 acceptance tests: the unit drawn beside the number on value keys (key_face_render, key_face_value_fits).
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unity.h>
#include "key_face.h"
#include "key_tokens.h"

void setUp(void) {}
void tearDown(void) {}

static key_image_t img, img2;
static const key_theme_t *NW;

static bool eq(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

typedef struct { int n, x0, y0, x1, y1; } box_t;
/* Bounding box of pixels exactly equal to c inside [x0..x1] x [y0..y1]. */
static box_t find(const key_image_t *im, rgb_t c, int x0, int y0, int x1, int y1) {
    box_t b = {0, 99, 99, -1, -1};
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (eq(key_image_get(im, x, y), c)) {
                b.n++;
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x > b.x1) b.x1 = x;
                if (y > b.y1) b.y1 = y;
            }
    return b;
}

/* Sum of advances of an ASCII string in a font. */
static int width(key_font_id_t id, const char *s) {
    const key_font_t *f = key_font(id);
    int w = 0;
    for (; *s; s++) w += key_font_glyph(f, (uint32_t)(unsigned char)*s)->advance;
    return w;
}

static key_face_t value_face(const char *value, const char *unit, const char *label) {
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_VALUE;
    f.role = KEY_ROLE_ENERGY;
    f.icon = KEY_FACE_NO_ICON;
    f.value = value;
    f.unit = unit;
    f.label = label;
    return f;
}

static void test_unit_beside_number(void) {
    /* "4.2" + "kW": too wide at 36 px, fits at 30 px with the unit at LABEL_12 and a 2 px gap. */
    const int wv = width(KEY_FONT_VALUE_30, "4.2");
    const int total = wv + 2 + width(KEY_FONT_LABEL_12, "kW");
    TEST_ASSERT_TRUE(width(KEY_FONT_VALUE_36, "4.2") + 2 + width(KEY_FONT_LABEL_12, "kW") > KEY_VALUE_MAX_WIDTH);
    TEST_ASSERT_TRUE(total <= KEY_VALUE_MAX_WIDTH);
    const int pen = (72 - total) / 2;

    key_face_t f = value_face("4.2", "kW", "SOLAR");
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    const rgb_t c = NW->role[KEY_ROLE_ENERGY];
    box_t all = find(&img, c, 0, 0, 71, 71);
    TEST_ASSERT_TRUE(all.x0 >= pen && all.x1 < pen + total);    /* the group is centered as one line */
    box_t num = find(&img, c, 0, 0, pen + wv - 1, 71);
    box_t unit = find(&img, c, pen + wv + 2, 0, 71, 71);
    TEST_ASSERT_TRUE(num.n > 60);
    TEST_ASSERT_TRUE(unit.n > 10);
    TEST_ASSERT_INT_WITHIN(1, num.y1, unit.y1);                 /* same baseline */
    TEST_ASSERT_TRUE(unit.y1 - unit.y0 + 1 <= 10);              /* small unit text */
    TEST_ASSERT_TRUE(num.y1 - num.y0 + 1 >= 20);                /* big number */
    TEST_ASSERT_INT_WITHIN(2, KEY_VALUE_CENTER_Y, (num.y0 + num.y1 + 1) / 2);
    TEST_ASSERT_TRUE(find(&img, NW->ink, 0, 46, 71, 71).n > 20);  /* label still below */

    /* a different unit draws differently (not ignored) */
    key_face_t g = value_face("4.2", "W", "SOLAR");
    key_face_render(&img2, NW, &g);
    TEST_ASSERT_FALSE(memcmp(img.px, img2.px, sizeof img.px) == 0);
}

static void test_small_number_uses_smaller_unit(void) {
    /* "18.6" + "kWh" only fits at 20 px; there the unit is LABEL_11. */
    const int wv = width(KEY_FONT_VALUE_20, "18.6");
    const int total = wv + 2 + width(KEY_FONT_LABEL_11, "kWh");
    TEST_ASSERT_TRUE(total <= KEY_VALUE_MAX_WIDTH);
    TEST_ASSERT_TRUE(wv + 2 + width(KEY_FONT_LABEL_12, "kWh") > KEY_VALUE_MAX_WIDTH);
    const int pen = (72 - total) / 2;

    key_face_t f = value_face("18.6", "kWh", "TODAY");
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    const rgb_t c = NW->role[KEY_ROLE_ENERGY];
    box_t all = find(&img, c, 0, 0, 71, 71);
    TEST_ASSERT_TRUE(all.x0 >= pen && all.x1 < pen + total);
    box_t unit = find(&img, c, pen + wv + 2, 0, 71, 71);
    TEST_ASSERT_TRUE(unit.n > 10);
    TEST_ASSERT_TRUE(key_face_value_fits("18.6", "kWh"));
}

static void test_too_wide_draws_number_alone(void) {
    key_face_t with = value_face("1234.5", "kWh", "DAY");
    key_face_t without = value_face("1234.5", NULL, "DAY");
    TEST_ASSERT_EQUAL_INT(1, key_face_render(&img, NW, &with));   /* the unit was dropped */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img2, NW, &without));
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
}

static void test_unit_ignored_when_no_value(void) {
    key_face_t a = value_face("4.2", "kW", "SOLAR");
    key_face_t b = value_face("4.2", NULL, "SOLAR");
    a.unavailable = b.unavailable = true;                          /* "--", no unit */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &a));
    key_face_render(&img2, NW, &b);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
    a = value_face(NULL, "kW", "SOLAR");                           /* NULL value: "--", no unit */
    b = value_face(NULL, NULL, "SOLAR");
    key_face_render(&img, NW, &a);
    key_face_render(&img2, NW, &b);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
    a = value_face("4.2", "", "SOLAR");                            /* "" unit = no unit */
    b = value_face("4.2", NULL, "SOLAR");
    key_face_render(&img, NW, &a);
    key_face_render(&img2, NW, &b);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
}

static void test_unit_ignored_on_other_kinds(void) {
    key_face_t a;
    memset(&a, 0, sizeof a);
    a.kind = KEY_FACE_TOGGLE;
    a.role = KEY_ROLE_LIGHT;
    a.icon = KEY_ICON_LIGHTBULB;
    a.label = "PORCH";
    key_face_t b = a;
    a.unit = "kW";
    key_face_render(&img, NW, &a);
    key_face_render(&img2, NW, &b);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
}

static void test_value_fits(void) {
    TEST_ASSERT_TRUE(key_face_value_fits("4.2", "kW"));
    TEST_ASSERT_TRUE(key_face_value_fits("18.6", "kWh"));
    TEST_ASSERT_TRUE(key_face_value_fits("21.5", "\xC2\xB0" "C"));
    TEST_ASSERT_FALSE(key_face_value_fits("1235", "kWh"));
    TEST_ASSERT_FALSE(key_face_value_fits("1234.5", "kWh"));
    TEST_ASSERT_TRUE(key_face_value_fits("1234.5", NULL));        /* no unit: the old shrink rule */
    TEST_ASSERT_TRUE(key_face_value_fits("1234.5", ""));
    TEST_ASSERT_FALSE(key_face_value_fits("123456789012", NULL)); /* truncated even at 20 px */
    TEST_ASSERT_TRUE(key_face_value_fits(NULL, "kW"));
    TEST_ASSERT_TRUE(key_face_value_fits("", "kW"));
}

int main(void) {
    NW = key_theme(KEY_THEME_NORTH_WOODS);
    UNITY_BEGIN();
    RUN_TEST(test_unit_beside_number);
    RUN_TEST(test_small_number_uses_smaller_unit);
    RUN_TEST(test_too_wide_draws_number_alone);
    RUN_TEST(test_unit_ignored_when_no_value);
    RUN_TEST(test_unit_ignored_on_other_kinds);
    RUN_TEST(test_value_fits);
    return UNITY_END();
}
