// T-008 acceptance tests: Home Assistant REST helpers. Entity IDs are made up.
#include <string.h>
#include <unity.h>
#include "ha_api.h"

static ha_state_t st;

void setUp(void) { memset(&st, 'X', sizeof st); }
void tearDown(void) {}

static int parse(const char *json) { return ha_parse_state(json, strlen(json), &st); }

static void test_parse_numeric_sensor_with_unit(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"entity_id\":\"sensor.sun_power\",\"state\":\"3.21\","
        "\"attributes\":{\"unit_of_measurement\":\"kW\",\"friendly_name\":\"Sun\"},\"last_changed\":\"2026-11-30T10:00:00Z\"}"));
    TEST_ASSERT_EQUAL_STRING("3.21", st.state);
    TEST_ASSERT_EQUAL_STRING("kW", st.unit);
}

static void test_parse_light_without_unit(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"entity_id\":\"light.porch\",\"state\":\"on\",\"attributes\":{\"brightness\":255}}"));
    TEST_ASSERT_EQUAL_STRING("on", st.state);
    TEST_ASSERT_EQUAL_STRING("", st.unit);
}

static void test_parse_no_attributes_and_unavailable(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"state\":\"unavailable\"}"));
    TEST_ASSERT_EQUAL_STRING("unavailable", st.state);
    TEST_ASSERT_EQUAL_STRING("", st.unit);
}

static void test_parse_non_string_unit_ignored(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"state\":\"5\",\"attributes\":{\"unit_of_measurement\":5}}"));
    TEST_ASSERT_EQUAL_STRING("", st.unit);
}

static void test_parse_long_state_truncated(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("{\"state\":\"0123456789012345678901234567890123456789\","
        "\"attributes\":{\"unit_of_measurement\":\"abcdefghijklmnopqrstuvwxyz\"}}"));
    TEST_ASSERT_EQUAL_STRING("0123456789012345678901234567890", st.state); /* 31 chars */
    TEST_ASSERT_EQUAL_STRING("abcdefghijklmno", st.unit);                  /* 15 chars */
}

static void test_parse_not_nul_terminated(void) {
    const char buf[] = "{\"state\":\"off\"}GARBAGE-NOT-JSON";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(buf, 15, &st));
    TEST_ASSERT_EQUAL_STRING("off", st.state);
}

static void test_parse_rejects_bad_input(void) {
    TEST_ASSERT_EQUAL_INT(-1, parse("{\"state\":"));
    TEST_ASSERT_EQUAL_STRING("", st.state);
    TEST_ASSERT_EQUAL_STRING("", st.unit);
    TEST_ASSERT_EQUAL_INT(-1, parse("{\"entity_id\":\"light.x\"}"));
    TEST_ASSERT_EQUAL_INT(-1, parse("{\"state\":42}"));
    TEST_ASSERT_EQUAL_INT(-1, parse("[\"state\",\"on\"]"));
    TEST_ASSERT_EQUAL_INT(-1, parse("401: Unauthorized"));
    TEST_ASSERT_EQUAL_INT(-1, ha_parse_state(NULL, 5, &st));
    TEST_ASSERT_EQUAL_INT(-1, ha_parse_state("{\"state\":\"on\"}", 0, &st));
    TEST_ASSERT_EQUAL_INT(-1, ha_parse_state("{\"state\":\"on\"}", 14, NULL));
}

static void test_path_builds(void) {
    char p[HA_PATH_MAX];
    TEST_ASSERT_EQUAL_INT(23, ha_state_path("light.porch", p, sizeof p));
    TEST_ASSERT_EQUAL_STRING("/api/states/light.porch", p);
    TEST_ASSERT_EQUAL_INT(32, ha_state_path("sensor.solar_power_2", p, sizeof p));
    TEST_ASSERT_EQUAL_STRING("/api/states/sensor.solar_power_2", p);
}

static void test_path_rejects_unsafe_ids(void) {
    char p[HA_PATH_MAX];
    const char *bad[] = {"", "light", ".porch", "light.", "light..porch", "light.porch.x", "Light.porch",
                         "light.por ch", "light/../x", "light.porch\"", "light.porch?x=1"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        p[0] = 'Z';
        TEST_ASSERT_EQUAL_INT_MESSAGE(-1, ha_state_path(bad[i], p, sizeof p), bad[i]);
        TEST_ASSERT_EQUAL_CHAR('\0', p[0]);
    }
    TEST_ASSERT_EQUAL_INT(-1, ha_state_path(NULL, p, sizeof p));
}

static void test_path_small_buffer(void) {
    char p[23]; /* needs 24 incl. NUL */
    TEST_ASSERT_EQUAL_INT(-1, ha_state_path("light.porch", p, sizeof p));
    TEST_ASSERT_EQUAL_CHAR('\0', p[0]);
    TEST_ASSERT_EQUAL_INT(-1, ha_state_path("light.porch", p, 0));
    TEST_ASSERT_EQUAL_INT(-1, ha_state_path("light.porch", NULL, 10));
}

static void test_service_builds(void) {
    char path[HA_PATH_MAX], body[HA_BODY_MAX];
    TEST_ASSERT_TRUE(ha_service_request("media_player", "media_play_pause", "media_player.guest_speaker",
                                        path, sizeof path, body, sizeof body) > 0);
    TEST_ASSERT_EQUAL_STRING("/api/services/media_player/media_play_pause", path);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"media_player.guest_speaker\"}", body);
    TEST_ASSERT_TRUE(ha_service_request("lock", "unlock", "lock.front_door", path, sizeof path, body, sizeof body) > 0);
    TEST_ASSERT_EQUAL_STRING("/api/services/lock/unlock", path);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"lock.front_door\"}", body);
}

static void test_service_rejects_bad_input(void) {
    char path[HA_PATH_MAX], body[HA_BODY_MAX];
    path[0] = body[0] = 'Z';
    TEST_ASSERT_EQUAL_INT(-1, ha_service_request("light", "turn/on", "light.a", path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_CHAR('\0', path[0]);
    TEST_ASSERT_EQUAL_CHAR('\0', body[0]);
    TEST_ASSERT_EQUAL_INT(-1, ha_service_request("li.ght", "toggle", "light.a", path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_INT(-1, ha_service_request("", "toggle", "light.a", path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_INT(-1, ha_service_request("light", "toggle", "light.a\",\"x\":\"y", path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_INT(-1, ha_service_request("light", "toggle", "light.a", path, sizeof path, body, 10));
    TEST_ASSERT_EQUAL_CHAR('\0', path[0]);
    TEST_ASSERT_EQUAL_INT(-1, ha_service_request("light", "toggle", "light.a", path, 10, body, sizeof body));
}

static void test_auth_header(void) {
    char h[64];
    TEST_ASSERT_EQUAL_INT(18, ha_auth_header("abc.DEF-ghi", h, sizeof h));
    TEST_ASSERT_EQUAL_STRING("Bearer abc.DEF-ghi", h);
    TEST_ASSERT_EQUAL_INT(-1, ha_auth_header("", h, sizeof h));
    TEST_ASSERT_EQUAL_INT(-1, ha_auth_header("has space", h, sizeof h));
    TEST_ASSERT_EQUAL_INT(-1, ha_auth_header("line\nbreak", h, sizeof h));
    TEST_ASSERT_EQUAL_INT(-1, ha_auth_header(NULL, h, sizeof h));
    TEST_ASSERT_EQUAL_INT(-1, ha_auth_header("abc", h, 10)); /* "Bearer abc" needs 11 */
    TEST_ASSERT_EQUAL_CHAR('\0', h[0]);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_numeric_sensor_with_unit);
    RUN_TEST(test_parse_light_without_unit);
    RUN_TEST(test_parse_no_attributes_and_unavailable);
    RUN_TEST(test_parse_non_string_unit_ignored);
    RUN_TEST(test_parse_long_state_truncated);
    RUN_TEST(test_parse_not_nul_terminated);
    RUN_TEST(test_parse_rejects_bad_input);
    RUN_TEST(test_path_builds);
    RUN_TEST(test_path_rejects_unsafe_ids);
    RUN_TEST(test_path_small_buffer);
    RUN_TEST(test_service_builds);
    RUN_TEST(test_service_rejects_bad_input);
    RUN_TEST(test_auth_header);
    return UNITY_END();
}
