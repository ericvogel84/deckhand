// T-019 acceptance tests: Home Assistant WebSocket messages. Entity IDs and tokens are made up.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>
#include "ha_ws.h"

static char out[1024];
static ha_ws_msg_t msg;

/* A tiny entity table for ha_ws_apply_event's lookup callback. */
#define N 3
static const char *ids[N] = {"light.porch", "lock.front", "sensor.solar_power"};
static ha_state_t states[N];
static int lookups;

static ha_state_t *lookup(void *ctx, const char *entity_id) {
    TEST_ASSERT_EQUAL_PTR(&lookups, ctx);
    lookups++;
    for (int i = 0; i < N; i++) {
        if (strcmp(ids[i], entity_id) == 0) return &states[i];
    }
    return NULL;
}

void setUp(void) {
    memset(out, 'x', sizeof out);
    memset(&msg, 0x55, sizeof msg);
    memset(states, 0, sizeof states);
    lookups = 0;
}
void tearDown(void) {}

static int parse(const char *json) { return ha_ws_parse(json, strlen(json), &msg); }
static int apply(const char *json) {
    return ha_ws_apply_event(json, strlen(json), lookup, &lookups);
}

/* ---------- building ---------- */

static void test_auth_msg(void) {
    const char *want = "{\"type\":\"auth\",\"access_token\":\"abc.DEF-123\"}";
    TEST_ASSERT_EQUAL_INT((int)strlen(want), ha_ws_auth_msg("abc.DEF-123", out, sizeof out));
    TEST_ASSERT_EQUAL_STRING(want, out);
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_auth_msg("", out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_auth_msg("has space", out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_auth_msg("tok\"en", out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_auth_msg("abc", out, 10));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);
}

static void test_subscribe_msg(void) {
    const char *list[] = {"light.porch", "sensor.solar_power"};
    TEST_ASSERT_GREATER_THAN(0, ha_ws_subscribe_msg(7, list, 2, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING(
        "{\"id\":7,\"type\":\"subscribe_entities\",\"entity_ids\":[\"light.porch\",\"sensor.solar_power\"]}",
        out);
    ha_ws_subscribe_msg(12, list, 1, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(
        "{\"id\":12,\"type\":\"subscribe_entities\",\"entity_ids\":[\"light.porch\"]}", out);
}

static void test_subscribe_msg_errors(void) {
    const char *bad[] = {"light.porch", "Light.Bad"};
    const char *list[] = {"light.porch"};
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_subscribe_msg(1, bad, 2, out, sizeof out));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_subscribe_msg(1, list, 0, out, sizeof out));   /* empty list */
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_subscribe_msg(0, list, 1, out, sizeof out));   /* ids start at 1 */
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_subscribe_msg(1, NULL, 1, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_subscribe_msg(1, list, 1, out, 20));           /* too small */
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);
}

static void test_call_msg(void) {
    TEST_ASSERT_GREATER_THAN(0, ha_ws_call_msg(3, "light", "toggle", "light.porch", out, sizeof out));
    TEST_ASSERT_EQUAL_STRING(
        "{\"id\":3,\"type\":\"call_service\",\"domain\":\"light\",\"service\":\"toggle\","
        "\"target\":{\"entity_id\":\"light.porch\"}}", out);
    ha_ws_call_msg(41, "media_player", "volume_up", "media_player.guest", out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(
        "{\"id\":41,\"type\":\"call_service\",\"domain\":\"media_player\",\"service\":\"volume_up\","
        "\"target\":{\"entity_id\":\"media_player.guest\"}}", out);
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_call_msg(3, "Light", "toggle", "light.porch", out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_call_msg(3, "light", "", "light.porch", out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_call_msg(3, "light", "toggle", "porch", out, sizeof out));
}

static void test_ping_msg(void) {
    ha_ws_ping_msg(9, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("{\"id\":9,\"type\":\"ping\"}", out);
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_ping_msg(9, out, 5));
}

/* ---------- parsing ---------- */

static void test_parse_auth_flow(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"type\":\"auth_required\",\"ha_version\":\"2026.11.0\"}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_AUTH_REQUIRED, msg.type);
    TEST_ASSERT_EQUAL_INT(0, parse("{\"type\":\"auth_ok\",\"ha_version\":\"2026.11.0\"}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_AUTH_OK, msg.type);
    TEST_ASSERT_EQUAL_INT(0, parse("{\"type\":\"auth_invalid\",\"message\":\"Invalid access token or password\"}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_AUTH_INVALID, msg.type);
    TEST_ASSERT_EQUAL_STRING("Invalid access token or password", msg.error);
}

static void test_parse_result(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"id\":3,\"type\":\"result\",\"success\":true,\"result\":null}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_RESULT, msg.type);
    TEST_ASSERT_EQUAL_INT(3, msg.id);
    TEST_ASSERT_TRUE(msg.success);
    TEST_ASSERT_EQUAL_STRING("", msg.error);

    TEST_ASSERT_EQUAL_INT(0, parse("{\"id\":44,\"type\":\"result\",\"success\":false,"
                                   "\"error\":{\"code\":\"not_found\",\"message\":\"Service light.nope not found.\"}}"));
    TEST_ASSERT_EQUAL_INT(44, msg.id);
    TEST_ASSERT_FALSE(msg.success);
    TEST_ASSERT_EQUAL_STRING("Service light.nope not found.", msg.error);
}

static void test_parse_event_and_pong(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{}}}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_EVENT, msg.type);
    TEST_ASSERT_EQUAL_INT(7, msg.id);
    TEST_ASSERT_EQUAL_INT(0, parse("{\"id\":9,\"type\":\"pong\"}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_PONG, msg.type);
    TEST_ASSERT_EQUAL_INT(9, msg.id);
    TEST_ASSERT_EQUAL_INT(0, parse("{\"type\":\"something_new\"}"));
    TEST_ASSERT_EQUAL_INT(HA_WS_OTHER, msg.type);
    TEST_ASSERT_EQUAL_INT(0, msg.id);                 /* no id -> 0 */
}

static void test_parse_errors(void) {
    TEST_ASSERT_EQUAL_INT(-1, parse("not json"));
    TEST_ASSERT_EQUAL_INT(-1, parse("[1,2]"));
    TEST_ASSERT_EQUAL_INT(-1, parse("{\"id\":1}"));     /* no type */
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_parse(NULL, 3, &msg));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_parse("{}", 2, NULL));
    /* not NUL-terminated: len is respected */
    const char buf[] = "{\"type\":\"auth_ok\"}GARBAGE";
    TEST_ASSERT_EQUAL_INT(0, ha_ws_parse(buf, 18, &msg));
    TEST_ASSERT_EQUAL_INT(HA_WS_AUTH_OK, msg.type);
}

/* ---------- applying subscribe_entities events ---------- */

static void test_apply_added(void) {
    const char *ev =
        "{\"id\":7,\"type\":\"event\",\"event\":{\"a\":{"
        "\"light.porch\":{\"s\":\"on\",\"a\":{\"friendly_name\":\"Porch\",\"brightness\":200},\"c\":\"x\",\"lc\":1.5},"
        "\"sensor.solar_power\":{\"s\":\"1234.5\",\"a\":{\"unit_of_measurement\":\"W\"},\"c\":\"y\",\"lc\":1.5},"
        "\"switch.unrelated\":{\"s\":\"off\",\"a\":{},\"c\":\"z\",\"lc\":1.5}}}}";
    TEST_ASSERT_EQUAL_INT(2, apply(ev));               /* unknown entity ignored */
    TEST_ASSERT_EQUAL_STRING("on", states[0].state);
    TEST_ASSERT_EQUAL_STRING("", states[0].unit);
    TEST_ASSERT_EQUAL_STRING("1234.5", states[2].state);
    TEST_ASSERT_EQUAL_STRING("W", states[2].unit);
    TEST_ASSERT_EQUAL_STRING("", states[1].state);     /* untouched */
}

static void test_apply_added_replaces_unit(void) {
    strcpy(states[2].state, "1");
    strcpy(states[2].unit, "kW");
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"a\":{\"sensor.solar_power\":{\"s\":\"5\",\"a\":{}}}}}");
    TEST_ASSERT_EQUAL_STRING("5", states[2].state);
    TEST_ASSERT_EQUAL_STRING("", states[2].unit);      /* full state: no unit means none */
}

static void test_apply_changed_diff(void) {
    strcpy(states[1].state, "unlocked");
    strcpy(states[2].state, "100");
    strcpy(states[2].unit, "W");
    const char *ev =
        "{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{"
        "\"lock.front\":{\"+\":{\"s\":\"locked\",\"lc\":2.0,\"c\":\"q\"}},"
        "\"sensor.solar_power\":{\"+\":{\"a\":{\"friendly_name\":\"Solar\"},\"lu\":2.0}}}}}";
    TEST_ASSERT_EQUAL_INT(2, apply(ev));
    TEST_ASSERT_EQUAL_STRING("locked", states[1].state);
    TEST_ASSERT_EQUAL_STRING("100", states[2].state);  /* no "s": state kept */
    TEST_ASSERT_EQUAL_STRING("W", states[2].unit);     /* unit not mentioned: kept */
}

static void test_apply_changed_unit_added_and_removed(void) {
    strcpy(states[2].state, "100");
    strcpy(states[2].unit, "W");
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"sensor.solar_power\":"
          "{\"+\":{\"s\":\"2\",\"a\":{\"unit_of_measurement\":\"kW\"}}}}}}");
    TEST_ASSERT_EQUAL_STRING("2", states[2].state);
    TEST_ASSERT_EQUAL_STRING("kW", states[2].unit);
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"sensor.solar_power\":"
          "{\"-\":{\"a\":[\"unit_of_measurement\"]}}}}}");
    TEST_ASSERT_EQUAL_STRING("2", states[2].state);
    TEST_ASSERT_EQUAL_STRING("", states[2].unit);
}

static void test_apply_removed(void) {
    strcpy(states[0].state, "on");
    TEST_ASSERT_EQUAL_INT(1, apply("{\"id\":7,\"type\":\"event\",\"event\":{\"r\":[\"light.porch\",\"light.gone\"]}}"));
    TEST_ASSERT_EQUAL_STRING("unavailable", states[0].state);
}

static void test_apply_truncates_long_values(void) {
    char ev[512];
    snprintf(ev, sizeof ev,
             "{\"id\":7,\"type\":\"event\",\"event\":{\"a\":{\"light.porch\":{\"s\":\"%s\",\"a\":{}}}}}",
             "abcdefghijklmnopqrstuvwxyz0123456789ABCDEF");
    apply(ev);
    TEST_ASSERT_EQUAL_INT(HA_STATE_MAX - 1, (int)strlen(states[0].state));
}

static void test_apply_not_an_event(void) {
    TEST_ASSERT_EQUAL_INT(0, apply("{\"id\":3,\"type\":\"result\",\"success\":true}"));
    TEST_ASSERT_EQUAL_INT(0, lookups);
    TEST_ASSERT_EQUAL_INT(-1, apply("{broken"));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_apply_event(NULL, 4, lookup, &lookups));
    TEST_ASSERT_EQUAL_INT(-1, ha_ws_apply_event("{}", 2, NULL, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_auth_msg);
    RUN_TEST(test_subscribe_msg);
    RUN_TEST(test_subscribe_msg_errors);
    RUN_TEST(test_call_msg);
    RUN_TEST(test_ping_msg);
    RUN_TEST(test_parse_auth_flow);
    RUN_TEST(test_parse_result);
    RUN_TEST(test_parse_event_and_pong);
    RUN_TEST(test_parse_errors);
    RUN_TEST(test_apply_added);
    RUN_TEST(test_apply_added_replaces_unit);
    RUN_TEST(test_apply_changed_diff);
    RUN_TEST(test_apply_changed_unit_added_and_removed);
    RUN_TEST(test_apply_removed);
    RUN_TEST(test_apply_truncates_long_values);
    RUN_TEST(test_apply_not_an_event);
    return UNITY_END();
}
