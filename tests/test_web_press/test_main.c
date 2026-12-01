// T-016 acceptance tests: "Try press" logic. Entity IDs here are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "web_api.h"

static key_def_t def;
static bool confirm;
static key_action_t act;
static char err[128];

void setUp(void) {
    memset(&def, 0, sizeof def);
    memset(&act, 0, sizeof act);
    memset(err, 0, sizeof err);
    confirm = true;
}
void tearDown(void) {}

static int from(const char *json) { return web_press_from_json(json, strlen(json), &def, &confirm, err, sizeof err); }

static void expect_err(const char *json, const char *msg) {
    TEST_ASSERT_EQUAL_INT(-1, from(json));
    TEST_ASSERT_EQUAL_STRING(msg, err);
}

static ha_state_t st(const char *s) {
    ha_state_t x;
    memset(&x, 0, sizeof x);
    snprintf(x.state, sizeof x.state, "%s", s);
    return x;
}

static void test_from_json_ok(void) {
    TEST_ASSERT_EQUAL_INT(0, from("{\"kind\":\"light\",\"entity_id\":\" light.porch \"}"));
    TEST_ASSERT_EQUAL_INT(KEY_LIGHT, def.kind);
    TEST_ASSERT_EQUAL_STRING("light.porch", def.entity_id);
    TEST_ASSERT_FALSE(confirm);                       /* missing confirm = false */
    TEST_ASSERT_EQUAL_INT(0, from("{\"kind\":\"lock\",\"entity_id\":\"lock.a\",\"confirm\":true,\"label\":\"x\"}"));
    TEST_ASSERT_EQUAL_INT(KEY_LOCK, def.kind);
    TEST_ASSERT_TRUE(confirm);
}

static void test_from_json_errors(void) {
    expect_err("nope", "bad JSON");
    expect_err("[]", "bad JSON");
    expect_err("{\"entity_id\":\"light.a\"}", "kind must be text");
    expect_err("{\"kind\":\"bogus\",\"entity_id\":\"light.a\"}", "unknown type 'bogus'");
    expect_err("{\"kind\":\"none\"}", "nothing to press");
    expect_err("{\"kind\":\"sensor\",\"entity_id\":\"sensor.a\"}", "nothing to press");
    expect_err("{\"kind\":\"light\"}", "missing entity");
    expect_err("{\"kind\":\"light\",\"entity_id\":\"switch.a\"}", "'switch.a' is not a light entity");
    expect_err("{\"kind\":\"media_next\",\"entity_id\":\"light.a\"}", "'light.a' is not a media_player entity");
    expect_err("{\"kind\":\"light\",\"entity_id\":\"light.a\",\"confirm\":\"yes\"}", "confirm must be true or false");
    TEST_ASSERT_EQUAL_INT(-1, web_press_from_json(NULL, 0, &def, &confirm, err, sizeof err));
    TEST_ASSERT_EQUAL_STRING("bad JSON", err);
}

static void test_needs_state(void) {
    def.kind = KEY_LOCK;
    TEST_ASSERT_TRUE(web_press_needs_state(&def));
    def.kind = KEY_LIGHT;
    TEST_ASSERT_FALSE(web_press_needs_state(&def));
    def.kind = KEY_MEDIA_PLAY_PAUSE;
    TEST_ASSERT_FALSE(web_press_needs_state(&def));
    TEST_ASSERT_FALSE(web_press_needs_state(NULL));
}

static void expect_call(key_kind_t kind, const char *domain, const char *service) {
    def.kind = kind;
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CALL, web_press_action(&def, NULL, false, &act));
    TEST_ASSERT_EQUAL_STRING(domain, act.domain);
    TEST_ASSERT_EQUAL_STRING(service, act.service);
}

static void test_action_simple_kinds(void) {
    expect_call(KEY_LIGHT, "light", "toggle");
    expect_call(KEY_MEDIA_PREV, "media_player", "media_previous_track");
    expect_call(KEY_MEDIA_PLAY_PAUSE, "media_player", "media_play_pause");
    expect_call(KEY_MEDIA_NEXT, "media_player", "media_next_track");
    expect_call(KEY_MEDIA_VOL_DOWN, "media_player", "volume_down");
    expect_call(KEY_MEDIA_VOL_UP, "media_player", "volume_up");
}

static void test_action_lock(void) {
    def.kind = KEY_LOCK;
    ha_state_t s = st("unlocked");
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CALL, web_press_action(&def, &s, false, &act));
    TEST_ASSERT_EQUAL_STRING("lock", act.domain);
    TEST_ASSERT_EQUAL_STRING("lock", act.service);

    s = st("locked");
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CONFIRM, web_press_action(&def, &s, false, &act));
    TEST_ASSERT_EQUAL_STRING("", act.domain);         /* out zeroed when no call */
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CALL, web_press_action(&def, &s, true, &act));
    TEST_ASSERT_EQUAL_STRING("lock", act.domain);
    TEST_ASSERT_EQUAL_STRING("unlock", act.service);

    s = st("jammed");
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_NOTHING, web_press_action(&def, &s, true, &act));
    s = st("unavailable");
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_NOTHING, web_press_action(&def, &s, false, &act));
    TEST_ASSERT_EQUAL_INT(-1, web_press_action(&def, NULL, false, &act));   /* lock needs a state */
}

static void test_action_nothing_and_null(void) {
    def.kind = KEY_SENSOR;
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_NOTHING, web_press_action(&def, NULL, false, &act));
    def.kind = KEY_NONE;
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_NOTHING, web_press_action(&def, NULL, false, &act));
    TEST_ASSERT_EQUAL_INT(-1, web_press_action(NULL, NULL, false, &act));
    def.kind = KEY_LIGHT;
    TEST_ASSERT_EQUAL_INT(-1, web_press_action(&def, NULL, false, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_from_json_ok);
    RUN_TEST(test_from_json_errors);
    RUN_TEST(test_needs_state);
    RUN_TEST(test_action_simple_kinds);
    RUN_TEST(test_action_lock);
    RUN_TEST(test_action_nothing_and_null);
    return UNITY_END();
}
