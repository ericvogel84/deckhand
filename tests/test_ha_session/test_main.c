// T-019d acceptance tests: the Home Assistant WebSocket conversation (transport-agnostic).
// Entity IDs and tokens are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "ha_session.h"
#include "ha_ws.h"

static ha_session_t s;
static ha_session_out_t r;
static char out[2048];
static char expect[2048];

static const char *IDS[] = {"sensor.solar_power", "lock.front", "light.porch", "lock.front"};

static int feed(const char *json) {
    memset(out, 'x', sizeof out);
    memset(&r, 0x55, sizeof r);
    return ha_session_on_message(&s, "tok-123", json, strlen(json), out, sizeof out, &r);
}

static int find(const char *entity) {
    for (size_t i = 0; i < s.count; i++) {
        if (strcmp(s.entity_ids[i], entity) == 0) return (int)i;
    }
    return -1;
}

/* Init with IDS, connect, and walk to LIVE. */
static void go_live(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    TEST_ASSERT_EQUAL_INT(0, feed("{\"type\":\"auth_required\",\"ha_version\":\"2026.11.0\"}"));
    TEST_ASSERT_EQUAL_INT(0, feed("{\"type\":\"auth_ok\",\"ha_version\":\"2026.11.0\"}"));
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":1,\"type\":\"result\",\"success\":true,\"result\":null}"));
    TEST_ASSERT_TRUE(r.went_live);
}

void setUp(void) { memset(&s, 0x55, sizeof s); }
void tearDown(void) {}

/* --- init --- */

void test_init_dedups_in_order(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    TEST_ASSERT_EQUAL_UINT(3, s.count);
    TEST_ASSERT_EQUAL_STRING("sensor.solar_power", s.entity_ids[0]);
    TEST_ASSERT_EQUAL_STRING("lock.front", s.entity_ids[1]);
    TEST_ASSERT_EQUAL_STRING("light.porch", s.entity_ids[2]);
    TEST_ASSERT_FALSE(ha_session_live(&s));
    TEST_ASSERT_EQUAL_STRING("", s.states[0].state);
}

void test_init_rejects_bad_input(void) {
    const char *bad[] = {"light.porch", "not an id"};
    TEST_ASSERT_EQUAL_INT(-1, ha_session_init(NULL, IDS, 4));
    TEST_ASSERT_EQUAL_INT(-1, ha_session_init(&s, NULL, 4));
    TEST_ASSERT_EQUAL_INT(-1, ha_session_init(&s, IDS, 0));
    TEST_ASSERT_EQUAL_INT(-1, ha_session_init(&s, bad, 2));

    const char *many[HA_SESSION_MAX_ENTITIES + 1];
    static char names[HA_SESSION_MAX_ENTITIES + 1][32];
    for (int i = 0; i <= HA_SESSION_MAX_ENTITIES; i++) {
        snprintf(names[i], sizeof names[i], "light.l%d", i);
        many[i] = names[i];
    }
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, many, HA_SESSION_MAX_ENTITIES));
    TEST_ASSERT_EQUAL_INT(-1, ha_session_init(&s, many, HA_SESSION_MAX_ENTITIES + 1));
}

/* --- login + subscribe --- */

void test_auth_required_sends_auth(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    TEST_ASSERT_EQUAL_INT(0, feed("{\"type\":\"auth_required\",\"ha_version\":\"2026.11.0\"}"));
    TEST_ASSERT_TRUE(r.send);
    ha_ws_auth_msg("tok-123", expect, sizeof expect);
    TEST_ASSERT_EQUAL_STRING(expect, out);
    TEST_ASSERT_FALSE(r.went_live);
}

void test_auth_ok_sends_subscribe_with_id_1(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    feed("{\"type\":\"auth_required\"}");
    TEST_ASSERT_EQUAL_INT(0, feed("{\"type\":\"auth_ok\"}"));
    TEST_ASSERT_TRUE(r.send);
    const char *uniq[] = {"sensor.solar_power", "lock.front", "light.porch"};
    ha_ws_subscribe_msg(1, uniq, 3, expect, sizeof expect);
    TEST_ASSERT_EQUAL_STRING(expect, out);
    TEST_ASSERT_FALSE(ha_session_live(&s));
}

void test_subscribe_result_goes_live(void) {
    go_live();
    TEST_ASSERT_TRUE(ha_session_live(&s));
    TEST_ASSERT_FALSE(r.send);
    TEST_ASSERT_FALSE(r.disconnect);
}

void test_subscribe_failure_asks_to_disconnect(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    feed("{\"type\":\"auth_required\"}");
    feed("{\"type\":\"auth_ok\"}");
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":1,\"type\":\"result\",\"success\":false,"
                                  "\"error\":{\"code\":\"x\",\"message\":\"Nope.\"}}"));
    TEST_ASSERT_TRUE(r.disconnect);
    TEST_ASSERT_EQUAL_STRING("Nope.", r.error);
    TEST_ASSERT_FALSE(ha_session_live(&s));
}

void test_auth_invalid_is_final(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    feed("{\"type\":\"auth_required\"}");
    TEST_ASSERT_EQUAL_INT(0, feed("{\"type\":\"auth_invalid\",\"message\":\"Invalid access token or password\"}"));
    TEST_ASSERT_TRUE(r.auth_failed);
    TEST_ASSERT_EQUAL_STRING("Invalid access token or password", r.error);
    TEST_ASSERT_TRUE(ha_session_auth_failed(&s));

    /* A new connection does not undo it, and later messages are ignored. */
    ha_session_connected(&s);
    TEST_ASSERT_TRUE(ha_session_auth_failed(&s));
    TEST_ASSERT_EQUAL_INT(0, feed("{\"type\":\"auth_required\"}"));
    TEST_ASSERT_FALSE(r.send);
}

/* --- events --- */

void test_added_event_fills_states_and_touched(void) {
    go_live();
    TEST_ASSERT_EQUAL_INT(0, feed(
        "{\"id\":1,\"type\":\"event\",\"event\":{\"a\":{"
        "\"light.porch\":{\"s\":\"off\",\"a\":{}},"
        "\"sensor.solar_power\":{\"s\":\"1534\",\"a\":{\"unit_of_measurement\":\"W\"}},"
        "\"switch.unrelated\":{\"s\":\"on\",\"a\":{}}}}}"));
    TEST_ASSERT_TRUE(r.states_changed);
    TEST_ASSERT_FALSE(r.send);
    int light = find("light.porch"), solar = find("sensor.solar_power"), lock = find("lock.front");
    TEST_ASSERT_EQUAL_STRING("off", s.states[light].state);
    TEST_ASSERT_EQUAL_STRING("1534", s.states[solar].state);
    TEST_ASSERT_EQUAL_STRING("W", s.states[solar].unit);
    TEST_ASSERT_TRUE(s.touched[light]);
    TEST_ASSERT_TRUE(s.touched[solar]);
    TEST_ASSERT_FALSE(s.touched[lock]);
}

void test_change_event_resets_touched(void) {
    go_live();
    feed("{\"id\":1,\"type\":\"event\",\"event\":{\"a\":{"
         "\"light.porch\":{\"s\":\"off\",\"a\":{}},\"lock.front\":{\"s\":\"locked\",\"a\":{}}}}}");
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":1,\"type\":\"event\",\"event\":{\"c\":{"
                                  "\"lock.front\":{\"+\":{\"s\":\"unlocked\"}}}}}"));
    TEST_ASSERT_TRUE(r.states_changed);
    TEST_ASSERT_EQUAL_STRING("unlocked", s.states[find("lock.front")].state);
    TEST_ASSERT_EQUAL_STRING("off", s.states[find("light.porch")].state);
    TEST_ASSERT_FALSE(s.touched[find("light.porch")]);
    TEST_ASSERT_TRUE(s.touched[find("lock.front")]);
}

void test_event_for_unknown_entity_changes_nothing(void) {
    go_live();
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":1,\"type\":\"event\",\"event\":{\"c\":{"
                                  "\"switch.other\":{\"+\":{\"s\":\"on\"}}}}}"));
    TEST_ASSERT_FALSE(r.states_changed);
}

/* --- calls --- */

void test_call_only_when_live(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    TEST_ASSERT_EQUAL_INT(-1, ha_session_call(&s, 5, "light", "toggle", "light.porch", 100, out, sizeof out));
}

void test_call_builds_message_with_next_id(void) {
    go_live();
    int n = ha_session_call(&s, 5, "light", "toggle", "light.porch", 1000, out, sizeof out);
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    ha_ws_call_msg(2, "light", "toggle", "light.porch", expect, sizeof expect);
    TEST_ASSERT_EQUAL_STRING(expect, out);
    TEST_ASSERT_EQUAL_INT((int)strlen(expect), n);

    n = ha_session_call(&s, 2, "lock", "unlock", "lock.front", 1001, out, sizeof out);
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    ha_ws_call_msg(3, "lock", "unlock", "lock.front", expect, sizeof expect);
    TEST_ASSERT_EQUAL_STRING(expect, out);
}

void test_call_result_ok_reports_key_and_time(void) {
    go_live();
    ha_session_call(&s, 5, "light", "toggle", "light.porch", 1000, out, sizeof out);
    ha_session_call(&s, 9, "light", "toggle", "light.porch", 1500, out, sizeof out);
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":3,\"type\":\"result\",\"success\":true,\"result\":{\"context\":{}}}"));
    TEST_ASSERT_TRUE(r.call_done);
    TEST_ASSERT_TRUE(r.call_ok);
    TEST_ASSERT_EQUAL_UINT8(9, r.call_key);
    TEST_ASSERT_EQUAL_UINT32(1500, r.call_sent_ms);

    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":2,\"type\":\"result\",\"success\":true,\"result\":null}"));
    TEST_ASSERT_TRUE(r.call_done);
    TEST_ASSERT_EQUAL_UINT8(5, r.call_key);
    TEST_ASSERT_EQUAL_UINT32(1000, r.call_sent_ms);

    /* Each result is reported once. */
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":2,\"type\":\"result\",\"success\":true,\"result\":null}"));
    TEST_ASSERT_FALSE(r.call_done);
}

void test_call_result_failure_carries_message(void) {
    go_live();
    ha_session_call(&s, 2, "lock", "lock", "lock.front", 50, out, sizeof out);
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":2,\"type\":\"result\",\"success\":false,"
                                  "\"error\":{\"code\":\"not_found\",\"message\":\"Service not found.\"}}"));
    TEST_ASSERT_TRUE(r.call_done);
    TEST_ASSERT_FALSE(r.call_ok);
    TEST_ASSERT_EQUAL_UINT8(2, r.call_key);
    TEST_ASSERT_EQUAL_STRING("Service not found.", r.error);
}

void test_unknown_result_id_is_ignored(void) {
    go_live();
    TEST_ASSERT_EQUAL_INT(0, feed("{\"id\":42,\"type\":\"result\",\"success\":true,\"result\":null}"));
    TEST_ASSERT_FALSE(r.call_done);
    TEST_ASSERT_FALSE(r.send);
    TEST_ASSERT_TRUE(ha_session_live(&s));
}

void test_pending_calls_overflow_drops_oldest(void) {
    go_live();
    for (int i = 0; i < HA_SESSION_MAX_CALLS + 1; i++) {   /* ids 2 .. MAX+2 */
        TEST_ASSERT_GREATER_THAN_INT(0, ha_session_call(&s, (uint8_t)i, "light", "toggle", "light.porch",
                                                        (uint32_t)(100 + i), out, sizeof out));
    }
    char msg[96];
    snprintf(msg, sizeof msg, "{\"id\":2,\"type\":\"result\",\"success\":true,\"result\":null}");
    feed(msg);
    TEST_ASSERT_FALSE(r.call_done);   /* the oldest (id 2) was dropped */
    snprintf(msg, sizeof msg, "{\"id\":%d,\"type\":\"result\",\"success\":true,\"result\":null}",
             HA_SESSION_MAX_CALLS + 2);
    feed(msg);
    TEST_ASSERT_TRUE(r.call_done);
    TEST_ASSERT_EQUAL_UINT8(HA_SESSION_MAX_CALLS, r.call_key);
}

/* --- reconnect --- */

void test_reconnect_restarts_ids_keeps_states_drops_calls(void) {
    go_live();
    feed("{\"id\":1,\"type\":\"event\",\"event\":{\"a\":{\"lock.front\":{\"s\":\"locked\",\"a\":{}}}}}");
    ha_session_call(&s, 2, "lock", "unlock", "lock.front", 10, out, sizeof out);   /* id 2 */

    ha_session_connected(&s);
    TEST_ASSERT_FALSE(ha_session_live(&s));
    TEST_ASSERT_EQUAL_STRING("locked", s.states[find("lock.front")].state);
    TEST_ASSERT_EQUAL_INT(-1, ha_session_call(&s, 2, "lock", "unlock", "lock.front", 20, out, sizeof out));

    feed("{\"type\":\"auth_required\"}");
    feed("{\"type\":\"auth_ok\"}");
    const char *uniq[] = {"sensor.solar_power", "lock.front", "light.porch"};
    ha_ws_subscribe_msg(1, uniq, 3, expect, sizeof expect);
    TEST_ASSERT_EQUAL_STRING(expect, out);
    feed("{\"id\":1,\"type\":\"result\",\"success\":true,\"result\":null}");
    TEST_ASSERT_TRUE(ha_session_live(&s));

    /* The old call's id 2 now belongs to nobody. */
    feed("{\"id\":2,\"type\":\"result\",\"success\":true,\"result\":null}");
    TEST_ASSERT_FALSE(r.call_done);
}

/* --- errors --- */

void test_bad_json_and_args(void) {
    go_live();
    TEST_ASSERT_EQUAL_INT(-1, feed("{not json"));
    TEST_ASSERT_FALSE(r.send);
    TEST_ASSERT_EQUAL_INT(-1, ha_session_on_message(&s, "tok-123", NULL, 0, out, sizeof out, &r));
    TEST_ASSERT_EQUAL_INT(-1, ha_session_on_message(&s, "tok-123", "{}", 2, out, sizeof out, NULL));
    TEST_ASSERT_TRUE(ha_session_live(&s));
}

void test_reply_that_does_not_fit_is_an_error(void) {
    TEST_ASSERT_EQUAL_INT(0, ha_session_init(&s, IDS, 4));
    ha_session_connected(&s);
    const char *json = "{\"type\":\"auth_required\"}";
    TEST_ASSERT_EQUAL_INT(-1, ha_session_on_message(&s, "tok-123", json, strlen(json), out, 10, &r));
    TEST_ASSERT_FALSE(r.send);
}

void test_message_need_not_be_nul_terminated(void) {
    go_live();
    char buf[] = "{\"id\":1,\"type\":\"event\",\"event\":{\"c\":{\"light.porch\":{\"+\":{\"s\":\"on\"}}}}}GARBAGE";
    size_t len = strlen(buf) - strlen("GARBAGE");
    TEST_ASSERT_EQUAL_INT(0, ha_session_on_message(&s, "tok-123", buf, len, out, sizeof out, &r));
    TEST_ASSERT_EQUAL_STRING("on", s.states[find("light.porch")].state);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_init_dedups_in_order);
    RUN_TEST(test_init_rejects_bad_input);
    RUN_TEST(test_auth_required_sends_auth);
    RUN_TEST(test_auth_ok_sends_subscribe_with_id_1);
    RUN_TEST(test_subscribe_result_goes_live);
    RUN_TEST(test_subscribe_failure_asks_to_disconnect);
    RUN_TEST(test_auth_invalid_is_final);
    RUN_TEST(test_added_event_fills_states_and_touched);
    RUN_TEST(test_change_event_resets_touched);
    RUN_TEST(test_event_for_unknown_entity_changes_nothing);
    RUN_TEST(test_call_only_when_live);
    RUN_TEST(test_call_builds_message_with_next_id);
    RUN_TEST(test_call_result_ok_reports_key_and_time);
    RUN_TEST(test_call_result_failure_carries_message);
    RUN_TEST(test_unknown_result_id_is_ignored);
    RUN_TEST(test_pending_calls_overflow_drops_oldest);
    RUN_TEST(test_reconnect_restarts_ids_keeps_states_drops_calls);
    RUN_TEST(test_bad_json_and_args);
    RUN_TEST(test_reply_that_does_not_fit_is_an_error);
    RUN_TEST(test_message_need_not_be_nul_terminated);
    return UNITY_END();
}
