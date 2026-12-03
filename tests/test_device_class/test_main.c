// T-037a acceptance tests: ha_state_t carries attributes.device_class (door, motion, ...), from the REST state
// (ha_parse_state) and from WebSocket subscribe_entities events (adds, changes, removed attributes).
// Entity IDs are made up.
#include <string.h>
#include <unity.h>
#include "ha_api.h"
#include "ha_ws.h"

static ha_state_t st;
static ha_state_t door;
static ha_state_t *lookup(void *ctx, const char *entity_id) {
    (void)ctx;
    return strcmp(entity_id, "binary_sensor.back_door") == 0 ? &door : NULL;
}
static int apply(const char *json) { return ha_ws_apply_event(json, strlen(json), lookup, NULL); }

void setUp(void) { memset(&st, 0, sizeof st); memset(&door, 0, sizeof door); }
void tearDown(void) {}

static void test_rest_reads_device_class(void) {
    const char *j = "{\"entity_id\":\"binary_sensor.back_door\",\"state\":\"on\","
                    "\"attributes\":{\"device_class\":\"door\",\"friendly_name\":\"Back door\"}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(j, strlen(j), &st));
    TEST_ASSERT_EQUAL_STRING("on", st.state);
    TEST_ASSERT_EQUAL_STRING("door", st.device_class);
    TEST_ASSERT_EQUAL_STRING("", st.unit);
}

static void test_rest_missing_or_wrong_type_is_empty(void) {
    strcpy(st.device_class, "stale");
    const char *j = "{\"state\":\"off\",\"attributes\":{\"device_class\":5}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(j, strlen(j), &st));
    TEST_ASSERT_EQUAL_STRING("", st.device_class);
    strcpy(st.device_class, "stale");
    const char *k = "{\"state\":\"off\"}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(k, strlen(k), &st));
    TEST_ASSERT_EQUAL_STRING("", st.device_class);
}

static void test_rest_long_device_class_truncated(void) {
    const char *j = "{\"state\":\"1\",\"attributes\":{\"device_class\":"
                    "\"volatile_organic_compounds_parts_and_then_some_more\",\"unit_of_measurement\":\"ppb\"}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(j, strlen(j), &st));
    TEST_ASSERT_EQUAL_UINT(HA_DEVICE_CLASS_MAX - 1, strlen(st.device_class));
    TEST_ASSERT_EQUAL_INT(0, strncmp(st.device_class, "volatile_organic", 16));
    TEST_ASSERT_EQUAL_STRING("ppb", st.unit);
}

static void test_ws_added_sets_and_clears(void) {
    TEST_ASSERT_EQUAL_INT(1, apply("{\"id\":7,\"type\":\"event\",\"event\":{\"a\":{\"binary_sensor.back_door\":"
                                   "{\"s\":\"off\",\"a\":{\"device_class\":\"door\"}}}}}"));
    TEST_ASSERT_EQUAL_STRING("off", door.state);
    TEST_ASSERT_EQUAL_STRING("door", door.device_class);
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"a\":{\"binary_sensor.back_door\":{\"s\":\"on\",\"a\":{}}}}}");
    TEST_ASSERT_EQUAL_STRING("", door.device_class);     /* a full state without it means none */
}

static void test_ws_changed_keeps_adds_and_removes(void) {
    strcpy(door.state, "off");
    strcpy(door.device_class, "door");
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"binary_sensor.back_door\":{\"+\":{\"s\":\"on\"}}}}}");
    TEST_ASSERT_EQUAL_STRING("on", door.state);
    TEST_ASSERT_EQUAL_STRING("door", door.device_class);   /* not mentioned: kept */
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"binary_sensor.back_door\":"
          "{\"+\":{\"a\":{\"device_class\":\"window\"}}}}}}");
    TEST_ASSERT_EQUAL_STRING("window", door.device_class);
    apply("{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"binary_sensor.back_door\":"
          "{\"-\":{\"a\":[\"friendly_name\",\"device_class\"]}}}}}");
    TEST_ASSERT_EQUAL_STRING("", door.device_class);
    TEST_ASSERT_EQUAL_STRING("on", door.state);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_rest_reads_device_class);
    RUN_TEST(test_rest_missing_or_wrong_type_is_empty);
    RUN_TEST(test_rest_long_device_class_truncated);
    RUN_TEST(test_ws_added_sets_and_clears);
    RUN_TEST(test_ws_changed_keeps_adds_and_removes);
    return UNITY_END();
}
