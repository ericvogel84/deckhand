// T-025 acceptance tests: key renderer v2 (key_face_render) following docs/design.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unity.h>
#include "key_face.h"

void setUp(void) {}
void tearDown(void) {}

static key_image_t img, img2;
static const key_theme_t *NW, *RP;

static bool eq(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
/* T-054: unavailable icons are faded ink, blend(tile, ink, 80/255). */
static rgb_t faded(const key_theme_t *th) {
    rgb_t c = { (uint8_t)((th->tile.r * 175u + th->ink.r * 80u + 127u) / 255u),
                (uint8_t)((th->tile.g * 175u + th->ink.g * 80u + 127u) / 255u),
                (uint8_t)((th->tile.b * 175u + th->ink.b * 80u + 127u) / 255u) };
    return c;
}
static rgb_t px(const key_image_t *im, int x, int y) { return key_image_get(im, x, y); }

typedef struct { int n, x0, y0, x1, y1; } box_t;
/* Bounding box of pixels exactly equal to c inside [x0..x1] x [y0..y1]. */
static box_t find(const key_image_t *im, rgb_t c, int x0, int y0, int x1, int y1) {
    box_t b = {0, 99, 99, -1, -1};
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (eq(px(im, x, y), c)) {
                b.n++;
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x > b.x1) b.x1 = x;
                if (y > b.y1) b.y1 = y;
            }
    return b;
}
static box_t find_all(const key_image_t *im, rgb_t c) { return find(im, c, 0, 0, 71, 71); }

static key_face_t face(key_face_kind_t kind, key_role_t role, int icon, const char *label) {
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = kind;
    f.role = role;
    f.icon = icon;
    f.label = label;
    return f;
}

/* Every icon pixel with mask 255 is exactly fg; every mask 0 pixel is exactly fill. */
static void assert_icon(const key_image_t *im, key_icon_t icon, int size, int ox, int oy, rgb_t fg, rgb_t fill) {
    const uint8_t *m = key_icon_mask(icon, size);
    int full = 0;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            uint8_t a = m[y * size + x];
            if (a == 255) { full++; TEST_ASSERT_TRUE(eq(px(im, ox + x, oy + y), fg)); }
            if (a == 0) TEST_ASSERT_TRUE(eq(px(im, ox + x, oy + y), fill));
        }
    TEST_ASSERT_TRUE(full > 20);
}

static void init_themes(void) {
    NW = key_theme(KEY_THEME_NORTH_WOODS);
    RP = key_theme(KEY_THEME_RISO_PAPER);
}

/* ---- tile ---- */

static void test_ground_and_tile(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_FACE_NO_ICON, NULL);
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    TEST_ASSERT_TRUE(eq(px(&img, 0, 0), NW->ground));
    TEST_ASSERT_TRUE(eq(px(&img, 71, 71), NW->ground));
    TEST_ASSERT_TRUE(eq(px(&img, 2, 36), NW->ground));
    TEST_ASSERT_TRUE(eq(px(&img, 69, 36), NW->ground));
    TEST_ASSERT_TRUE(eq(px(&img, 3, 36), NW->tile));
    TEST_ASSERT_TRUE(eq(px(&img, 68, 36), NW->tile));
    TEST_ASSERT_TRUE(eq(px(&img, 36, 3), NW->tile));
    TEST_ASSERT_TRUE(eq(px(&img, 36, 36), NW->tile));
    /* rounded corner: the corner pixel is outside, and some pixels on the arc are blends */
    TEST_ASSERT_TRUE(eq(px(&img, 3, 3), NW->ground));
    TEST_ASSERT_TRUE(eq(px(&img, 68, 68), NW->ground));
    int mixed = 0;
    for (int y = 3; y < 15; y++)
        for (int x = 3; x < 15; x++) {
            rgb_t c = px(&img, x, y);
            if (!eq(c, NW->ground) && !eq(c, NW->tile)) mixed++;
        }
    TEST_ASSERT_TRUE(mixed >= 6);
    /* the four corners are mirror images */
    for (int y = 0; y < 15; y++)
        for (int x = 0; x < 15; x++) {
            TEST_ASSERT_TRUE(eq(px(&img, x, y), px(&img, 71 - x, y)));
            TEST_ASSERT_TRUE(eq(px(&img, x, y), px(&img, x, 71 - y)));
        }
}

static void test_bad_args(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "X");
    memset(&img, 0xAB, sizeof img);
    TEST_ASSERT_EQUAL_INT(-1, key_face_render(NULL, NW, &f));
    TEST_ASSERT_EQUAL_INT(-1, key_face_render(&img, NULL, &f));
    TEST_ASSERT_EQUAL_INT(-1, key_face_render(&img, NW, NULL));
    TEST_ASSERT_EQUAL_HEX8(0xAB, img.px[0]);
}

/* ---- toggles ---- */

static void test_toggle_off(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "LIVING");
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    assert_icon(&img, KEY_ICON_LIGHTBULB, 36, 18, 8, NW->ink, NW->tile);
    TEST_ASSERT_EQUAL_INT(0, find_all(&img, NW->role[KEY_ROLE_LIGHT]).n);
    box_t lab = find(&img, NW->ink, 0, 46, 71, 71);
    TEST_ASSERT_TRUE(lab.n > 20);
    TEST_ASSERT_TRUE(lab.y1 == 61 || lab.y1 == 62);          /* sits on baseline 62, no descenders */
    TEST_ASSERT_INT_WITHIN(1, 36, (lab.x0 + lab.x1 + 1) / 2);   /* centered */
}

static void test_toggle_on(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "PORCH");
    f.active = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    TEST_ASSERT_TRUE(eq(px(&img, 36, 4), NW->role[KEY_ROLE_LIGHT]));
    assert_icon(&img, KEY_ICON_LIGHTBULB, 36, 18, 8, NW->on_role[KEY_ROLE_LIGHT], NW->role[KEY_ROLE_LIGHT]);
    TEST_ASSERT_EQUAL_INT(0, find_all(&img, NW->ink).n);
    TEST_ASSERT_EQUAL_INT(0, find_all(&img, NW->tile).n);
    TEST_ASSERT_TRUE(find(&img, NW->on_role[KEY_ROLE_LIGHT], 0, 46, 71, 71).n > 20);
}

static void test_toggle_unavailable(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "DECK");
    f.active = true;
    f.unavailable = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    assert_icon(&img, KEY_ICON_LIGHTBULB, 36, 18, 8, faded(NW), NW->tile);
    TEST_ASSERT_EQUAL_INT(0, find(&img, NW->ink, 0, 0, 71, 45).n);
    TEST_ASSERT_TRUE(find(&img, NW->ink, 0, 46, 71, 71).n > 10);
}

/* ---- actions ---- */

static void test_action_media_icon_only(void) {
    key_face_t f = face(KEY_FACE_ACTION, KEY_ROLE_MEDIA, KEY_ICON_SKIP_NEXT, "NEXT");
    f.icon_only = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    assert_icon(&img, KEY_ICON_SKIP_NEXT, 44, 14, 14, NW->role[KEY_ROLE_MEDIA], NW->tile);
    TEST_ASSERT_EQUAL_INT(0, find_all(&img, NW->ink).n);    /* label not drawn */
    for (int y = 59; y <= 66; y++)
        for (int x = 16; x <= 55; x++) TEST_ASSERT_TRUE(eq(px(&img, x, y), NW->tile));
}

static void test_action_neutral_and_flash(void) {
    key_face_t f = face(KEY_FACE_ACTION, KEY_ROLE_NEUTRAL, KEY_ICON_LIGHT_GROUP, "ALL OFF");
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    assert_icon(&img, KEY_ICON_LIGHT_GROUP, 36, 18, 8, NW->ink, NW->tile);
    f.active = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    assert_icon(&img, KEY_ICON_LIGHT_GROUP, 36, 18, 8, NW->on_role[KEY_ROLE_NEUTRAL], NW->role[KEY_ROLE_NEUTRAL]);
    f.active = false;
    f.unavailable = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    assert_icon(&img, KEY_ICON_LIGHT_GROUP, 36, 18, 8, faded(NW), NW->tile);
}

/* ---- values ---- */

static void test_value_basic(void) {
    key_face_t f = face(KEY_FACE_VALUE, KEY_ROLE_ENERGY, KEY_ICON_SOLAR_POWER, "kW NOW");
    f.value = "4.2";
    f.active = true;                                          /* ignored for values */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    TEST_ASSERT_TRUE(eq(px(&img, 36, 4), NW->tile));
    box_t v = find_all(&img, NW->role[KEY_ROLE_ENERGY]);
    TEST_ASSERT_TRUE(v.n > 80);
    TEST_ASSERT_INT_WITHIN(2, 30, (v.y0 + v.y1 + 1) / 2);      /* centered on y = 30 */
    TEST_ASSERT_INT_WITHIN(1, 36, (v.x0 + v.x1 + 1) / 2);
    TEST_ASSERT_TRUE(v.y1 - v.y0 + 1 >= 28);                  /* 36 px Anton digits */
    TEST_ASSERT_TRUE(find(&img, NW->ink, 0, 46, 71, 71).n > 20);
    TEST_ASSERT_EQUAL_INT(0, find(&img, NW->ink, 0, 0, 71, 45).n);  /* the icon is ignored */
}

static void test_value_shrinks_then_truncates(void) {
    key_face_t f = face(KEY_FACE_VALUE, KEY_ROLE_ENERGY, KEY_FACE_NO_ICON, NULL);
    f.value = "4.2";
    key_face_render(&img, NW, &f);
    box_t big = find_all(&img, NW->role[KEY_ROLE_ENERGY]);
    f.value = "1234.5";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    box_t small = find_all(&img, NW->role[KEY_ROLE_ENERGY]);
    TEST_ASSERT_TRUE(small.y1 - small.y0 + 5 < big.y1 - big.y0);
    TEST_ASSERT_TRUE(small.x1 - small.x0 + 1 <= 60);
    TEST_ASSERT_INT_WITHIN(2, 30, (small.y0 + small.y1 + 1) / 2);
    f.value = "123456789012";
    TEST_ASSERT_EQUAL_INT(1, key_face_render(&img, NW, &f));
    box_t cut = find_all(&img, NW->role[KEY_ROLE_ENERGY]);
    TEST_ASSERT_TRUE(cut.x0 >= 6 && cut.x1 <= 65);
}

static void test_value_unavailable(void) {
    key_face_t f = face(KEY_FACE_VALUE, KEY_ROLE_ENERGY, KEY_FACE_NO_ICON, "kW NOW");
    f.value = "4.2";
    f.unavailable = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    TEST_ASSERT_EQUAL_INT(0, find_all(&img, NW->role[KEY_ROLE_ENERGY]).n);
    box_t d = find_all(&img, NW->role[KEY_ROLE_NEUTRAL]);
    TEST_ASSERT_TRUE(d.n > 10);
    TEST_ASSERT_TRUE(d.y1 - d.y0 < 8);                        /* "--" is a flat dash, not digits */
    /* NULL value draws the same dashes */
    f.unavailable = false;
    f.value = NULL;
    f.role = KEY_ROLE_NEUTRAL;
    key_face_render(&img2, NW, &f);
    TEST_ASSERT_EQUAL_MEMORY(img.px, img2.px, sizeof img.px);
}

/* ---- labels ---- */

static void test_label_shrinks_then_truncates(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "LIVING");
    key_face_render(&img, NW, &f);
    box_t a = find(&img, NW->ink, 0, 46, 71, 71);
    f.label = "KITCHEN";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    box_t b = find(&img, NW->ink, 0, 46, 71, 71);
    TEST_ASSERT_TRUE(b.x1 - b.x0 + 1 <= 58);
    TEST_ASSERT_TRUE(b.y1 - b.y0 < a.y1 - a.y0);              /* a smaller size was used */
    f.label = "ENTRANCE LIGHTS";
    TEST_ASSERT_EQUAL_INT(1, key_face_render(&img, NW, &f));
    box_t c = find(&img, NW->ink, 0, 46, 71, 71);
    TEST_ASSERT_TRUE(c.x0 >= 7 && c.x1 <= 64);
}

/* T-029: two more sizes (10, 9 px) before a label is cut off. */
static void test_label_last_resort_sizes(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK, "KITCHEN");
    key_face_render(&img, NW, &f);
    box_t k11 = find(&img, NW->ink, 0, 46, 71, 71);           /* KITCHEN uses 11 px */
    f.label = "DEN DOOR";                                      /* 61 px at 11, fits at 10 */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    box_t d = find(&img, NW->ink, 0, 46, 71, 71);
    TEST_ASSERT_TRUE(d.x1 - d.x0 + 1 <= 58);
    TEST_ASSERT_TRUE(d.y1 - d.y0 < k11.y1 - k11.y0);
    f.label = "ENTRANCE";                                      /* fits at 9 */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    box_t e = find(&img, NW->ink, 0, 46, 71, 71);
    TEST_ASSERT_TRUE(e.x1 - e.x0 + 1 <= 58);
    TEST_ASSERT_TRUE(e.y1 - e.y0 < d.y1 - d.y0);
    f.label = "BACK DOOR";                                     /* too wide even at 9: cut off */
    TEST_ASSERT_EQUAL_INT(1, key_face_render(&img, NW, &f));
}

static void test_label_unknown_char_is_question_mark(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "CAF\xC3\xA9");   /* CAFé */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    f.label = "CAF?";
    key_face_render(&img2, NW, &f);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
    f.label = "CAF\xFF";                                       /* invalid byte */
    key_face_render(&img, NW, &f);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
    f.label = "20\xC2\xB0";                                    /* degree sign is in the font */
    key_face_render(&img, NW, &f);
    f.label = "20?";
    key_face_render(&img2, NW, &f);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(img.px, img2.px, sizeof img.px));
}

static void test_label_only_centered_and_two_lines(void) {
    key_face_t f = face(KEY_FACE_ACTION, KEY_ROLE_NEUTRAL, KEY_FACE_NO_ICON, "SETUP");
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    box_t one = find_all(&img, NW->ink);
    TEST_ASSERT_INT_WITHIN(2, 36, (one.y0 + one.y1 + 1) / 2);
    TEST_ASSERT_INT_WITHIN(1, 36, (one.x0 + one.x1 + 1) / 2);
    f.label = "JOIN\nWI-FI";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, NW, &f));
    box_t two = find_all(&img, NW->ink);
    TEST_ASSERT_INT_WITHIN(2, 36, (two.y0 + two.y1 + 1) / 2);
    TEST_ASSERT_TRUE(two.y1 - two.y0 > 2 * (one.y1 - one.y0));
    f.label = "A\nB\nC";
    TEST_ASSERT_EQUAL_INT(1, key_face_render(&img, NW, &f));
}

static void test_other_theme(void) {
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK_OPEN, "BACK");
    f.active = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, RP, &f));
    TEST_ASSERT_TRUE(eq(px(&img, 0, 0), RP->ground));
    TEST_ASSERT_TRUE(eq(px(&img, 36, 4), RP->role[KEY_ROLE_ALERT]));
    assert_icon(&img, KEY_ICON_LOCK_OPEN, 36, 18, 8, RP->on_role[KEY_ROLE_ALERT], RP->role[KEY_ROLE_ALERT]);
}

static void test_blend_is_rounded(void) {
    /* A partially covered icon pixel is the rounded blend of fg over fill. */
    key_face_t f = face(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, NULL);
    key_face_render(&img, NW, &f);
    const uint8_t *m = key_icon_mask(KEY_ICON_LIGHTBULB, 36);
    int checked = 0;
    for (int i = 0; i < 36 * 36; i++) {
        uint8_t a = m[i];
        if (a == 0 || a == 255) continue;
        rgb_t c = px(&img, 18 + i % 36, 8 + i / 36);
        TEST_ASSERT_EQUAL_UINT8((NW->tile.r * (255 - a) + NW->ink.r * a + 127) / 255, c.r);
        TEST_ASSERT_EQUAL_UINT8((NW->tile.g * (255 - a) + NW->ink.g * a + 127) / 255, c.g);
        TEST_ASSERT_EQUAL_UINT8((NW->tile.b * (255 - a) + NW->ink.b * a + 127) / 255, c.b);
        checked++;
    }
    TEST_ASSERT_TRUE(checked > 10);
}

int main(void) {
    init_themes();
    UNITY_BEGIN();
    RUN_TEST(test_ground_and_tile);
    RUN_TEST(test_bad_args);
    RUN_TEST(test_toggle_off);
    RUN_TEST(test_toggle_on);
    RUN_TEST(test_toggle_unavailable);
    RUN_TEST(test_action_media_icon_only);
    RUN_TEST(test_action_neutral_and_flash);
    RUN_TEST(test_value_basic);
    RUN_TEST(test_value_shrinks_then_truncates);
    RUN_TEST(test_value_unavailable);
    RUN_TEST(test_label_shrinks_then_truncates);
    RUN_TEST(test_label_last_resort_sizes);
    RUN_TEST(test_label_unknown_char_is_question_mark);
    RUN_TEST(test_label_only_centered_and_two_lines);
    RUN_TEST(test_other_theme);
    RUN_TEST(test_blend_is_rounded);
    return UNITY_END();
}
