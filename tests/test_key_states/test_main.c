// T-054 acceptance tests: the designer's state looks (docs/design/DESIGN.md "States", PR #3).
// filled = it is so, ring = on its way, blinking = needs you, faded = can't tell.
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_image.h"
#include "key_tokens.h"
#include "key_view.h"

static key_image_t img;
static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_action_t act;

void setUp(void) { memset(&def, 0, sizeof def); memset(&rt, 0, sizeof rt); }
void tearDown(void) {}

static bool eq(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
static rgb_t px(int x, int y) { return key_image_get(&img, x, y); }
static key_face_t toggle(key_role_t role, int icon, const char *label) {
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_TOGGLE; f.role = role; f.icon = icon; f.label = label;
    return f;
}
/* The faded ink: blend(tile, ink, 80/255), rounded to nearest. */
static rgb_t faded(const key_theme_t *th) {
    rgb_t c;
    c.r = (uint8_t)((th->tile.r * 175u + th->ink.r * 80u + 127u) / 255u);
    c.g = (uint8_t)((th->tile.g * 175u + th->ink.g * 80u + 127u) / 255u);
    c.b = (uint8_t)((th->tile.b * 175u + th->ink.b * 80u + 127u) / 255u);
    return c;
}
static int count(rgb_t c, int x0, int y0, int x1, int y1) {
    int n = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) n += eq(px(x, y), c);
    return n;
}

/* Pending / moving: a 3 px ring in the role color just inside the tile edge; inside it, the tile color. */
static void test_ring_for_on_its_way(void) {
    for (int t = 0; t < KEY_THEME_COUNT; t++) {
        const key_theme_t *th = key_theme((key_theme_id_t)t);
        key_face_t f = toggle(KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "ON");
        const int mid = KEY_TILE_Y + KEY_TILE_H / 2;
        const int cx = KEY_TILE_X + KEY_TILE_W / 2;

        TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));            /* off: no ring */
        TEST_ASSERT_TRUE(eq(px(KEY_TILE_X + 1, mid), th->tile));

        f.accent = true;
        TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
        for (int d = 0; d < 3; d++) {                                         /* left, right, top, bottom */
            TEST_ASSERT_TRUE(eq(px(KEY_TILE_X + d, mid), th->role[KEY_ROLE_LIGHT]));
            TEST_ASSERT_TRUE(eq(px(KEY_TILE_X + KEY_TILE_W - 1 - d, mid), th->role[KEY_ROLE_LIGHT]));
            TEST_ASSERT_TRUE(eq(px(cx, KEY_TILE_Y + d), th->role[KEY_ROLE_LIGHT]));
            TEST_ASSERT_TRUE(eq(px(cx, KEY_TILE_Y + KEY_TILE_H - 1 - d), th->role[KEY_ROLE_LIGHT]));
        }
        TEST_ASSERT_TRUE(eq(px(KEY_TILE_X + 3, mid), th->tile));             /* inside the ring: tile */
        TEST_ASSERT_TRUE(eq(px(KEY_TILE_X + 6, mid), th->tile));
        TEST_ASSERT_TRUE(eq(px(0, 0), th->ground));                          /* outside: ground */
        TEST_ASSERT_TRUE(count(th->role[KEY_ROLE_LIGHT], 18, 8, 53, 43) > 50);   /* icon in the role color */
        TEST_ASSERT_TRUE(count(th->ink, 6, 50, 65, 66) > 10);                /* label in ink */
    }
}

/* Unavailable: the icon is faded ink (not neutral), the label stays ink. */
static void test_faded_when_unavailable(void) {
    for (int t = 0; t < KEY_THEME_COUNT; t++) {
        const key_theme_t *th = key_theme((key_theme_id_t)t);
        key_face_t f = toggle(KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, "DECK");
        f.unavailable = true;
        f.active = true;                                                      /* ignored when unavailable */
        TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
        TEST_ASSERT_TRUE(count(faded(th), 18, 8, 53, 43) > 100);
        TEST_ASSERT_EQUAL_INT(0, count(th->role[KEY_ROLE_NEUTRAL], 18, 8, 53, 43));
        TEST_ASSERT_EQUAL_INT(0, count(th->ink, 0, 0, 71, 45));
        TEST_ASSERT_TRUE(count(th->ink, 0, 46, 71, 71) > 10);
        TEST_ASSERT_TRUE(eq(px(KEY_TILE_X + 1, KEY_TILE_Y + KEY_TILE_H / 2), th->tile));  /* no ring, no fill */

        key_face_t a = toggle(KEY_ROLE_NEUTRAL, KEY_ICON_LIGHT_GROUP, "ALL OFF");
        a.kind = KEY_FACE_ACTION;
        a.unavailable = true;
        TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &a));
        TEST_ASSERT_TRUE(count(faded(th), 18, 8, 53, 43) > 50);
    }
}

/* Jammed: filled alert, static. */
static void test_jammed_is_filled(void) {
    def.kind = KEY_LOCK;
    strcpy(def.entity_id, "lock.front");
    strcpy(def.label, "FRONT");
    rt.have_state = true;
    strcpy(rt.state.state, "jammed");
    for (uint32_t now = 0; now < 2000; now += 100) {
        key_view_face(&def, &rt, now, &lk);
        TEST_ASSERT_TRUE(lk.active);
        TEST_ASSERT_FALSE(lk.accent);
        TEST_ASSERT_EQUAL_INT(KEY_ROLE_ALERT, lk.role);
        TEST_ASSERT_EQUAL_STRING("JAMMED", lk.label);
    }
}

/* Confirm: alternates filled / ring every KEY_CONFIRM_BLINK_MS (400) for the whole confirm window. */
static void check_blink(uint32_t t0, const char *word) {
    for (uint32_t e = 0; e < KEY_CONFIRM_MS; e += 50) {
        key_view_face(&def, &rt, t0 + e, &lk);
        const bool filled = (e / KEY_CONFIRM_BLINK_MS) % 2 == 0;
        TEST_ASSERT_EQUAL_STRING(word, lk.label);
        TEST_ASSERT_EQUAL_INT(filled, lk.active);
        TEST_ASSERT_EQUAL_INT(!filled, lk.accent);
        TEST_ASSERT_FALSE(lk.unavailable);
    }
    key_view_face(&def, &rt, t0 + KEY_CONFIRM_MS + 10, &lk);                  /* window over: back to normal */
    TEST_ASSERT_NOT_EQUAL(0, strcmp(word, lk.label));
}

static void test_confirm_blinks(void) {
    TEST_ASSERT_EQUAL_INT(400, KEY_CONFIRM_BLINK_MS);
    def.kind = KEY_LOCK;
    strcpy(def.entity_id, "lock.front");
    strcpy(def.label, "FRONT");
    rt.have_state = true;
    strcpy(rt.state.state, "locked");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 5000, &act));
    check_blink(5000, "UNLOCK?");

    memset(&rt, 0, sizeof rt);
    def.kind = KEY_COVER;
    strcpy(def.entity_id, "cover.garage_door");
    strcpy(def.label, "GARAGE");
    rt.have_state = true;
    strcpy(rt.state.state, "closed");
    strcpy(rt.state.device_class, "garage");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 123457, &act));
    check_blink(123457, "OPEN?");
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_ring_for_on_its_way);
    RUN_TEST(test_faded_when_unavailable);
    RUN_TEST(test_jammed_is_filled);
    RUN_TEST(test_confirm_blinks);
    return UNITY_END();
}
