// T-044 acceptance tests: "weather" keys show the temperature and the condition of a weather.* entity.
// Entity IDs are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "ha_api.h"
#include "ha_ws.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_image.h"
#include "key_view.h"
#include "web_api.h"

static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_action_t act;
static ha_state_t wx;

void setUp(void) {
    memset(&def, 0, sizeof def);
    memset(&rt, 0, sizeof rt);
    memset(&act, 0, sizeof act);
    memset(&wx, 0, sizeof wx);
    def.kind = KEY_WEATHER;
    strcpy(def.entity_id, "weather.home");
}
void tearDown(void) {}

static void state(const char *condition, const char *temperature) {
    rt.have_state = true;
    strcpy(rt.state.state, condition);
    strcpy(rt.state.temperature, temperature);
}
static void face(void) { key_view_face(&def, &rt, 0, &lk); }

/* ---- kind, config, entity list ---- */

static void test_kind_word_and_domain(void) {
    TEST_ASSERT_EQUAL_INT(KEY_WEATHER, key_kind_from_name("weather"));
    TEST_ASSERT_EQUAL_STRING("weather", key_kind_name(KEY_WEATHER));
    TEST_ASSERT_TRUE(KEY_WEATHER > KEY_COVER);                     /* appended: saved kinds keep their ids */
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_WEATHER, "weather.home"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_WEATHER, "sensor.outside_temp"));
    deck_config_t cfg;
    char err[160];
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse("ha_url = http://h\nha_token = t\nkey1 = weather weather.home\n",
                                               &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_WEATHER, cfg.keys[0].kind);
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse("ha_url = http://h\nha_token = t\nkey1 = weather sensor.t\n",
                                                &cfg, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, "'sensor.t' is not a weather entity"));
    TEST_ASSERT_NOT_NULL(strstr(web_entity_template_body(), "'weather'"));
}

static void test_display_only_for_now(void) {
    state("cloudy", "44");
    TEST_ASSERT_TRUE(key_view_needs_state(&def));
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, &rt.state, false, &act));
}

/* ---- the temperature attribute ---- */

static void test_rest_temperature(void) {
    const char *j = "{\"state\":\"cloudy\",\"attributes\":{\"temperature\":44,\"temperature_unit\":\"\\u00b0F\","
                    "\"humidity\":70}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(j, strlen(j), &wx));
    TEST_ASSERT_EQUAL_STRING("cloudy", wx.state);
    TEST_ASSERT_EQUAL_STRING("44", wx.temperature);
    const char *k = "{\"state\":\"sunny\",\"attributes\":{\"temperature\":-3.6}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(k, strlen(k), &wx));
    TEST_ASSERT_EQUAL_STRING("-4", wx.temperature);                /* rounded, half away from zero */
    const char *m = "{\"state\":\"sunny\",\"attributes\":{\"temperature\":21.5}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(m, strlen(m), &wx));
    TEST_ASSERT_EQUAL_STRING("22", wx.temperature);
    const char *n = "{\"state\":\"sunny\",\"attributes\":{\"temperature\":\"warm\"}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(n, strlen(n), &wx));
    TEST_ASSERT_EQUAL_STRING("", wx.temperature);                  /* not a number */
    const char *o = "{\"state\":\"on\",\"attributes\":{}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(o, strlen(o), &wx));
    TEST_ASSERT_EQUAL_STRING("", wx.temperature);
}

static ha_state_t *lookup(void *ctx, const char *id) {
    (void)ctx;
    return strcmp(id, "weather.home") == 0 ? &wx : NULL;
}
static void apply(const char *json) { ha_ws_apply_event(json, strlen(json), lookup, NULL); }

static void test_ws_temperature(void) {
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"a\":{\"weather.home\":"
          "{\"s\":\"rainy\",\"a\":{\"temperature\":45.2,\"humidity\":90}}}}}");
    TEST_ASSERT_EQUAL_STRING("rainy", wx.state);
    TEST_ASSERT_EQUAL_STRING("45", wx.temperature);
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"weather.home\":{\"+\":{\"s\":\"cloudy\"}}}}}");
    TEST_ASSERT_EQUAL_STRING("45", wx.temperature);                /* not mentioned: kept */
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"weather.home\":{\"+\":{\"a\":{\"temperature\":39}}}}}}");
    TEST_ASSERT_EQUAL_STRING("39", wx.temperature);
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"weather.home\":{\"-\":{\"a\":[\"temperature\"]}}}}}");
    TEST_ASSERT_EQUAL_STRING("", wx.temperature);
}

/* ---- the face ---- */

static void expect(key_role_t role, int icon, const char *value, const char *label) {
    TEST_ASSERT_EQUAL_INT(KEY_FACE_WEATHER, lk.kind);
    TEST_ASSERT_EQUAL_INT(role, lk.role);
    TEST_ASSERT_EQUAL_INT(icon, lk.icon);
    TEST_ASSERT_FALSE(lk.unavailable);
    TEST_ASSERT_EQUAL_STRING(value, lk.value);
    TEST_ASSERT_EQUAL_STRING(label, lk.label);
}

static void test_conditions(void) {
    struct { const char *cond; key_role_t role; int icon; const char *label; } t[] = {
        {"sunny", KEY_ROLE_LIGHT, KEY_ICON_WX_SUNNY, "SUNNY"},
        {"clear-night", KEY_ROLE_MEDIA, KEY_ICON_WX_CLEAR_NIGHT, "CLEAR"},
        {"partlycloudy", KEY_ROLE_LIGHT, KEY_ICON_WX_PARTLY_CLOUDY, "SOME SUN"},
        {"cloudy", KEY_ROLE_NEUTRAL, KEY_ICON_WX_CLOUDY, "CLOUDY"},
        {"fog", KEY_ROLE_NEUTRAL, KEY_ICON_WX_FOG, "FOG"},
        {"hail", KEY_ROLE_ALERT, KEY_ICON_WX_HAIL, "HAIL"},
        {"lightning", KEY_ROLE_ALERT, KEY_ICON_WX_LIGHTNING, "STORM"},
        {"lightning-rainy", KEY_ROLE_ALERT, KEY_ICON_WX_LIGHTNING, "STORM"},
        {"pouring", KEY_ROLE_MEDIA, KEY_ICON_WX_POURING, "POURING"},
        {"rainy", KEY_ROLE_MEDIA, KEY_ICON_WX_RAINY, "RAIN"},
        {"snowy", KEY_ROLE_MEDIA, KEY_ICON_WX_SNOWY, "SNOW"},
        {"snowy-rainy", KEY_ROLE_MEDIA, KEY_ICON_WX_SNOWY_RAINY, "SLEET"},
        {"windy", KEY_ROLE_NEUTRAL, KEY_ICON_WX_WINDY, "WINDY"},
        {"windy-variant", KEY_ROLE_NEUTRAL, KEY_ICON_WX_WINDY, "WINDY"},
        {"exceptional", KEY_ROLE_ALERT, KEY_ICON_WX_EXCEPTIONAL, "ALERT"},
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        state(t[i].cond, "44");
        face();
        expect(t[i].role, t[i].icon, "44\xC2\xB0", t[i].label);
        TEST_ASSERT_TRUE_MESSAGE(key_face_label_fits(lk.label), t[i].label);
    }
}

static void test_unknown_condition_and_missing_temperature(void) {
    state("volcanic", "-12");
    face();
    expect(KEY_ROLE_NEUTRAL, KEY_ICON_WX_CLOUDY, "-12\xC2\xB0", "VOLCANIC");
    state("sunny", "");
    face();
    expect(KEY_ROLE_LIGHT, KEY_ICON_WX_SUNNY, "", "SUNNY");        /* "" draws "--" */
}

static void test_unavailable(void) {
    face();                                                         /* no state yet */
    TEST_ASSERT_EQUAL_INT(KEY_FACE_WEATHER, lk.kind);
    TEST_ASSERT_TRUE(lk.unavailable);
    state("unavailable", "44");
    face();
    TEST_ASSERT_TRUE(lk.unavailable);
    TEST_ASSERT_EQUAL_STRING("", lk.value);
    state("unknown", "");
    face();
    TEST_ASSERT_TRUE(lk.unavailable);
}

/* ---- rendering ---- */

static key_image_t img;
static bool eq(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
static int count(rgb_t c, int x0, int y0, int x1, int y1, int *top, int *bottom) {
    int n = 0;
    *top = 99;
    *bottom = -1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (eq(key_image_get(&img, x, y), c)) {
                n++;
                if (y < *top) *top = y;
                if (y > *bottom) *bottom = y;
            }
    return n;
}

static void test_render_layout(void) {
    const key_theme_t *th = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_WEATHER;
    f.role = KEY_ROLE_LIGHT;
    f.icon = KEY_ICON_WX_SUNNY;
    f.value = "44\xC2\xB0";
    f.label = "SUNNY";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
    TEST_ASSERT_TRUE(eq(key_image_get(&img, 36, 4), th->tile));
    /* The 24 px icon, in the role color, exactly where the tokens put it. */
    const uint8_t *m = key_icon_mask(KEY_ICON_WX_SUNNY, KEY_ICON_SMALL_SIZE);
    int full = 0;
    for (int y = 0; y < KEY_ICON_SMALL_SIZE; y++)
        for (int x = 0; x < KEY_ICON_SMALL_SIZE; x++)
            if (m[y * KEY_ICON_SMALL_SIZE + x] == 255) {
                full++;
                TEST_ASSERT_TRUE(eq(key_image_get(&img, KEY_WEATHER_ICON_X + x, KEY_WEATHER_ICON_Y + y),
                                    th->role[KEY_ROLE_LIGHT]));
            }
    TEST_ASSERT_TRUE(full > 20);
    int top, bottom;
    /* Nothing in the role color outside the icon box. */
    TEST_ASSERT_EQUAL_INT(0, count(th->role[KEY_ROLE_LIGHT], 0, KEY_WEATHER_ICON_Y + KEY_ICON_SMALL_SIZE, 71, 71,
                                   &top, &bottom));
    /* The temperature in ink, centered on KEY_WEATHER_VALUE_CENTER_Y, at most 24 px Anton (below the icon). */
    TEST_ASSERT_TRUE(count(th->ink, 0, 30, 71, 52, &top, &bottom) > 40);
    TEST_ASSERT_TRUE(top >= KEY_WEATHER_ICON_Y + KEY_ICON_SMALL_SIZE);
    TEST_ASSERT_INT_WITHIN(3, KEY_WEATHER_VALUE_CENTER_Y, (top + bottom + 1) / 2);
    /* The label in ink near the usual baseline. */
    TEST_ASSERT_TRUE(count(th->ink, 0, 53, 71, 66, &top, &bottom) > 15);
    TEST_ASSERT_INT_WITHIN(2, KEY_LABEL_BASELINE_Y - 1, bottom);
}

static void test_render_unavailable_and_dashes(void) {
    const key_theme_t *th = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_WEATHER;
    f.role = KEY_ROLE_LIGHT;
    f.icon = KEY_ICON_WX_SUNNY;
    f.unavailable = true;
    f.label = "SUNNY";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
    int top, bottom;
    TEST_ASSERT_EQUAL_INT(0, count(th->role[KEY_ROLE_LIGHT], 0, 0, 71, 71, &top, &bottom));   /* greyed */
    TEST_ASSERT_TRUE(count(th->role[KEY_ROLE_NEUTRAL], 0, 0, 71, 29, &top, &bottom) > 20);
    f.unavailable = false;
    f.value = NULL;                                                 /* "--" */
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
    TEST_ASSERT_TRUE(count(th->ink, 0, 30, 71, 52, &top, &bottom) > 10);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_kind_word_and_domain);
    RUN_TEST(test_display_only_for_now);
    RUN_TEST(test_rest_temperature);
    RUN_TEST(test_ws_temperature);
    RUN_TEST(test_conditions);
    RUN_TEST(test_unknown_condition_and_missing_temperature);
    RUN_TEST(test_unavailable);
    RUN_TEST(test_render_layout);
    RUN_TEST(test_render_unavailable_and_dashes);
    return UNITY_END();
}
