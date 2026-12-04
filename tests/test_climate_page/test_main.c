// T-048 acceptance tests: the thermostat page (climate_page.h) — 15 faces, presses, debounced sends, idle close —
// and the KEY_FACE_BIG face (giant digits). Keys are numbered 0..14 row by row from the top left.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "climate_page.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_image.h"

static climate_page_t pg;
static ha_climate_t c;
static key_face_look_t f[15];
static climate_cmd_t cmd;

static void base(const char *mode) {
    memset(&c, 0, sizeof c);
    strcpy(c.mode, mode);
    strcpy(c.action, "idle");
    c.has_current = true; c.current_x10 = 680;
    c.has_humidity = true; c.humidity = 44;
    if (strcmp(mode, "heat_cool") == 0) {
        c.has_low = true; c.low_x10 = 660;
        c.has_high = true; c.high_x10 = 740;
    } else if (strcmp(mode, "off") != 0) {
        c.has_target = true; c.target_x10 = 680;
    }
    c.min_x10 = 450; c.max_x10 = 950; c.step_x10 = 10; c.fahrenheit = true;
    c.mode_count = 4;
    strcpy(c.modes[0], "off"); strcpy(c.modes[1], "heat"); strcpy(c.modes[2], "cool"); strcpy(c.modes[3], "heat_cool");
    c.fan_count = 3;
    strcpy(c.fan_modes[0], "Auto low"); strcpy(c.fan_modes[1], "Low"); strcpy(c.fan_modes[2], "Circulation");
    strcpy(c.fan_mode, "Auto low");
    c.preset_count = 3;
    strcpy(c.presets[0], "none"); strcpy(c.presets[1], "Energy heat"); strcpy(c.presets[2], "Energy cool");
    strcpy(c.preset, "none");
}
static void open_with(const char *mode, uint32_t now) {
    climate_page_open(&pg, "climate.hall", now);
    base(mode);
    climate_page_update(&pg, &c, now);
}
static void faces(uint32_t now) { climate_page_faces(&pg, now, f); }

void setUp(void) { memset(&cmd, 0, sizeof cmd); }
void tearDown(void) {}

/* ---- layout ---- */

static void test_layout_heat(void) {
    open_with("heat", 0);
    faces(0);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_BACK, f[0].icon);
    TEST_ASSERT_EQUAL_STRING("BACK", f[0].label);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_WEATHER, f[1].kind);               /* small icon, value, label */
    TEST_ASSERT_EQUAL_INT(KEY_ICON_THERMOSTAT, f[1].icon);
    TEST_ASSERT_EQUAL_STRING("68\xC2\xB0", f[1].value);
    TEST_ASSERT_EQUAL_STRING("INSIDE", f[1].label);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_HUMIDITY, f[2].icon);
    TEST_ASSERT_EQUAL_STRING("44%", f[2].value);
    TEST_ASSERT_EQUAL_STRING("HUMIDITY", f[2].label);
    TEST_ASSERT_EQUAL_STRING("IDLE", f[3].label);
    TEST_ASSERT_FALSE(f[3].active);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_FAN, f[4].icon);
    TEST_ASSERT_EQUAL_STRING("AUTO LOW", f[4].label);
    /* Middle row: minus, the target one digit per key, plus. */
    TEST_ASSERT_EQUAL_INT(KEY_ICON_MINUS, f[5].icon);
    TEST_ASSERT_TRUE(f[5].icon_only);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_BIG, f[6].kind);
    TEST_ASSERT_EQUAL_STRING("6", f[6].value);
    TEST_ASSERT_EQUAL_STRING("8", f[7].value);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB0", f[8].value);
    TEST_ASSERT_EQUAL_STRING("HEAT TO", f[8].label);
    for (int k = 6; k <= 8; k++) {
        TEST_ASSERT_TRUE(f[k].active);                                 /* filled in the mode's color */
        TEST_ASSERT_EQUAL_INT(KEY_ROLE_LIGHT, f[k].role);
    }
    TEST_ASSERT_EQUAL_INT(KEY_ICON_PLUS, f[9].icon);
    /* Bottom row: modes, the current one filled; eco. */
    TEST_ASSERT_EQUAL_INT(KEY_ICON_HEAT, f[10].icon);
    TEST_ASSERT_TRUE(f[10].active);
    TEST_ASSERT_EQUAL_STRING("HEAT", f[10].label);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_COOL, f[11].icon);
    TEST_ASSERT_FALSE(f[11].active);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_AUTO, f[12].icon);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_POWER, f[13].icon);
    TEST_ASSERT_EQUAL_STRING("OFF", f[13].label);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_ECO, f[14].icon);
    TEST_ASSERT_FALSE(f[14].active);
}

static void test_layout_cool_heating_and_off(void) {
    open_with("cool", 0);
    c.target_x10 = 740;
    strcpy(c.action, "cooling");
    climate_page_update(&pg, &c, 0);
    faces(0);
    TEST_ASSERT_EQUAL_STRING("7", f[6].value);
    TEST_ASSERT_EQUAL_STRING("4", f[7].value);
    TEST_ASSERT_EQUAL_STRING("COOL TO", f[8].label);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_MEDIA, f[6].role);
    TEST_ASSERT_TRUE(f[11].active);
    TEST_ASSERT_TRUE(f[3].active);                                     /* cooling now */
    TEST_ASSERT_EQUAL_STRING("COOLING", f[3].label);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_COOL, f[3].icon);
    open_with("off", 0);
    faces(0);
    TEST_ASSERT_EQUAL_STRING("O", f[6].value);                         /* "OFF" across the three keys */
    TEST_ASSERT_EQUAL_STRING("F", f[7].value);
    TEST_ASSERT_EQUAL_STRING("F", f[8].value);
    TEST_ASSERT_TRUE(f[5].unavailable);                                /* nothing to change */
    TEST_ASSERT_TRUE(f[9].unavailable);
    TEST_ASSERT_TRUE(f[13].active);
}

static void test_layout_auto(void) {
    open_with("heat_cool", 0);
    faces(0);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_BIG, f[6].kind);
    TEST_ASSERT_EQUAL_STRING("66\xC2\xB0", f[6].value);
    TEST_ASSERT_EQUAL_STRING("HEAT", f[6].label);
    TEST_ASSERT_TRUE(f[6].active);                                     /* heat selected first */
    TEST_ASSERT_EQUAL_INT(KEY_ICON_SWAP, f[7].icon);
    TEST_ASSERT_EQUAL_STRING("74\xC2\xB0", f[8].value);
    TEST_ASSERT_EQUAL_STRING("COOL", f[8].label);
    TEST_ASSERT_FALSE(f[8].active);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_MEDIA, f[8].role);
    TEST_ASSERT_TRUE(f[12].active);
}

static void test_unsupported_modes_are_empty_and_no_data(void) {
    climate_page_open(&pg, "climate.hall", 0);
    faces(0);                                                          /* nothing from HA yet */
    TEST_ASSERT_EQUAL_INT(KEY_ICON_BACK, f[0].icon);
    TEST_ASSERT_TRUE(f[1].unavailable);
    TEST_ASSERT_TRUE(f[6].unavailable);
    base("heat");
    c.mode_count = 2;                                                  /* off, heat only */
    c.preset_count = 0;
    c.fan_count = 0;
    climate_page_update(&pg, &c, 0);
    faces(0);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_EMPTY, f[11].kind);                 /* no cool */
    TEST_ASSERT_EQUAL_INT(KEY_FACE_EMPTY, f[12].kind);                 /* no auto */
    TEST_ASSERT_EQUAL_INT(KEY_FACE_EMPTY, f[14].kind);                 /* no presets */
    TEST_ASSERT_EQUAL_INT(KEY_FACE_EMPTY, f[4].kind);                  /* no fan modes */
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(&pg, 11, 10, &cmd));
}

/* ---- changing the temperature ---- */

static void test_plus_minus_debounced(void) {
    open_with("heat", 0);
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(&pg, 9, 1000, &cmd));
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(&pg, 9, 1300, &cmd));
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(&pg, 9, 1600, &cmd));
    faces(1600);
    TEST_ASSERT_EQUAL_STRING("7", f[6].value);                         /* shows 71 at once */
    TEST_ASSERT_EQUAL_STRING("1", f[7].value);
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_tick(&pg, 1600 + CLIMATE_SEND_DELAY_MS - 1, &cmd));
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_tick(&pg, 1600 + CLIMATE_SEND_DELAY_MS, &cmd));
    TEST_ASSERT_EQUAL_STRING("set_temperature", cmd.service);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"temperature\":71}", cmd.body);
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_tick(&pg, 5000, &cmd));    /* sent once */
    faces(5000);
    TEST_ASSERT_EQUAL_STRING("1", f[7].value);                         /* HA has not caught up: keep 71 */
    c.target_x10 = 710;
    climate_page_update(&pg, &c, 5100);
    faces(5100);
    TEST_ASSERT_EQUAL_STRING("1", f[7].value);
    c.target_x10 = 700;                                                /* someone else changed it later */
    climate_page_update(&pg, &c, 9000);
    faces(9000);
    TEST_ASSERT_EQUAL_STRING("0", f[7].value);
    climate_page_press(&pg, 5, 10000, &cmd);
    climate_page_tick(&pg, 20000, &cmd);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"temperature\":69}", cmd.body);
}

static void test_limits_and_half_degrees(void) {
    open_with("heat", 0);
    c.target_x10 = 950;
    climate_page_update(&pg, &c, 0);
    climate_page_press(&pg, 9, 10, &cmd);
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_tick(&pg, 5000, &cmd));    /* already at max: nothing to send */
    c.fahrenheit = false;
    c.step_x10 = 5;
    c.min_x10 = 70; c.max_x10 = 350;
    c.target_x10 = 210;
    climate_page_update(&pg, &c, 6000);
    climate_page_press(&pg, 9, 6000, &cmd);
    faces(6000);
    TEST_ASSERT_EQUAL_STRING("2", f[6].value);
    TEST_ASSERT_EQUAL_STRING("1", f[7].value);
    TEST_ASSERT_EQUAL_STRING(".5\xC2\xB0", f[8].value);                /* 21.5 */
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_tick(&pg, 9000, &cmd));
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"temperature\":21.5}", cmd.body);
    c.target_x10 = 1000;                                               /* three digits */
    c.max_x10 = 1200;
    c.step_x10 = 10;
    climate_page_update(&pg, &c, 20000);
    faces(20000);
    TEST_ASSERT_EQUAL_STRING("100", f[6].value);
    TEST_ASSERT_EQUAL_STRING("", f[7].value);
}

static void test_auto_two_setpoints(void) {
    open_with("heat_cool", 0);
    climate_page_press(&pg, 9, 100, &cmd);                             /* heat low 66 -> 67 */
    climate_page_press(&pg, 8, 200, &cmd);                             /* pick cool */
    faces(200);
    TEST_ASSERT_TRUE(f[8].active);
    TEST_ASSERT_FALSE(f[6].active);
    TEST_ASSERT_EQUAL_STRING("67\xC2\xB0", f[6].value);
    climate_page_press(&pg, 5, 300, &cmd);                             /* cool high 74 -> 73 */
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_tick(&pg, 300 + CLIMATE_SEND_DELAY_MS, &cmd));
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"target_temp_low\":67,\"target_temp_high\":73}",
                             cmd.body);
    climate_page_press(&pg, 7, 5000, &cmd);                            /* swap key: back to heat */
    faces(5000);
    TEST_ASSERT_TRUE(f[6].active);
    /* Low never reaches high: they stay at least one step apart. */
    for (int i = 0; i < 20; i++) climate_page_press(&pg, 9, 6000 + (uint32_t)i, &cmd);
    faces(6100);
    TEST_ASSERT_EQUAL_STRING("72\xC2\xB0", f[6].value);
}

/* ---- modes, fan, eco ---- */

static void test_mode_fan_eco(void) {
    open_with("heat", 0);
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_press(&pg, 11, 100, &cmd));
    TEST_ASSERT_EQUAL_STRING("set_hvac_mode", cmd.service);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"hvac_mode\":\"cool\"}", cmd.body);
    faces(100);
    TEST_ASSERT_TRUE(f[11].active);                                    /* shows the new mode at once */
    TEST_ASSERT_FALSE(f[10].active);
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_press(&pg, 12, 200, &cmd));
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"hvac_mode\":\"heat_cool\"}", cmd.body);
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(&pg, 12, 300, &cmd));    /* already that mode */
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_press(&pg, 4, 400, &cmd));
    TEST_ASSERT_EQUAL_STRING("set_fan_mode", cmd.service);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"fan_mode\":\"Low\"}", cmd.body);
    faces(400);
    TEST_ASSERT_EQUAL_STRING("LOW", f[4].label);
    climate_page_press(&pg, 4, 500, &cmd);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"fan_mode\":\"Circulation\"}", cmd.body);
    climate_page_press(&pg, 4, 600, &cmd);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"fan_mode\":\"Auto low\"}", cmd.body);   /* wraps */
    /* Eco picks the preset that matches the mode, and turns it off again. */
    open_with("cool", 1000);
    TEST_ASSERT_EQUAL_INT(CP_SEND, climate_page_press(&pg, 14, 1100, &cmd));
    TEST_ASSERT_EQUAL_STRING("set_preset_mode", cmd.service);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"preset_mode\":\"Energy cool\"}", cmd.body);
    faces(1100);
    TEST_ASSERT_TRUE(f[14].active);
    climate_page_press(&pg, 14, 1200, &cmd);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"preset_mode\":\"none\"}", cmd.body);
}

static void test_optimistic_mode_gives_way_after_a_while(void) {
    open_with("heat", 0);
    climate_page_press(&pg, 11, 100, &cmd);                            /* asked for cool */
    climate_page_update(&pg, &c, 1000);                                /* HA still says heat */
    faces(1000);
    TEST_ASSERT_TRUE(f[11].active);
    climate_page_update(&pg, &c, 100 + CLIMATE_HOLD_MS);               /* it never changed: believe HA */
    faces(100 + CLIMATE_HOLD_MS);
    TEST_ASSERT_TRUE(f[10].active);
    TEST_ASSERT_FALSE(f[11].active);
}

/* ---- leaving ---- */

static void test_back_and_idle(void) {
    open_with("heat", 0);
    TEST_ASSERT_EQUAL_INT(CP_CLOSE, climate_page_press(&pg, 0, 100, &cmd));
    open_with("heat", 0);
    climate_page_press(&pg, 9, 100, &cmd);
    TEST_ASSERT_EQUAL_INT(CP_SEND | CP_CLOSE, climate_page_press(&pg, 0, 200, &cmd));   /* the change is not lost */
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"climate.hall\",\"temperature\":69}", cmd.body);
    open_with("heat", 0);
    climate_page_press(&pg, 2, 1000, &cmd);                            /* any touch counts */
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_tick(&pg, 1000 + CLIMATE_PAGE_IDLE_MS - 1, &cmd));
    TEST_ASSERT_EQUAL_INT(CP_CLOSE, climate_page_tick(&pg, 1000 + CLIMATE_PAGE_IDLE_MS, &cmd));
    TEST_ASSERT_EQUAL_INT(60000, CLIMATE_PAGE_IDLE_MS);
    TEST_ASSERT_TRUE(CLIMATE_SEND_DELAY_MS >= 800 && CLIMATE_SEND_DELAY_MS <= 1500);
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(NULL, 0, 0, &cmd));
    TEST_ASSERT_EQUAL_INT(CP_NONE, climate_page_press(&pg, 15, 0, &cmd));
}

/* ---- the big face ---- */

static key_image_t img;
static bool eq(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
static int count_box(rgb_t col, int *h, int *w) {
    int n = 0, y0 = 99, y1 = -1, x0 = 99, x1 = -1;
    for (int y = 0; y < 72; y++)
        for (int x = 0; x < 72; x++)
            if (eq(key_image_get(&img, x, y), col)) {
                n++;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
            }
    *h = y1 - y0 + 1;
    *w = x1 - x0 + 1;
    return n;
}

static void test_big_face_render(void) {
    const key_theme_t *th = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t k;
    memset(&k, 0, sizeof k);
    k.kind = KEY_FACE_BIG;
    k.role = KEY_ROLE_LIGHT;
    k.active = true;
    k.value = "6";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &k));
    TEST_ASSERT_TRUE(eq(key_image_get(&img, 36, 5), th->role[KEY_ROLE_LIGHT]));   /* filled tile */
    int h, w;
    TEST_ASSERT_TRUE(count_box(th->on_role[KEY_ROLE_LIGHT], &h, &w) > 200);
    TEST_ASSERT_TRUE(h >= 38);                                         /* a giant 56 px digit */
    k.active = false;
    k.value = "66\xC2\xB0";
    k.label = "HEAT";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &k));
    TEST_ASSERT_TRUE(eq(key_image_get(&img, 36, 5), th->tile));
    TEST_ASSERT_TRUE(count_box(th->role[KEY_ROLE_LIGHT], &h, &w) > 80);   /* text in the role color */
    TEST_ASSERT_TRUE(w <= KEY_VALUE_MAX_WIDTH);                        /* shrunk to fit */
    k.unavailable = true;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &k));
    TEST_ASSERT_EQUAL_INT(0, count_box(th->role[KEY_ROLE_LIGHT], &h, &w));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_layout_heat);
    RUN_TEST(test_layout_cool_heating_and_off);
    RUN_TEST(test_layout_auto);
    RUN_TEST(test_unsupported_modes_are_empty_and_no_data);
    RUN_TEST(test_plus_minus_debounced);
    RUN_TEST(test_limits_and_half_degrees);
    RUN_TEST(test_auto_two_setpoints);
    RUN_TEST(test_mode_fan_eco);
    RUN_TEST(test_optimistic_mode_gives_way_after_a_while);
    RUN_TEST(test_back_and_idle);
    RUN_TEST(test_big_face_render);
    return UNITY_END();
}
