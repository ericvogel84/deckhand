// T-013 acceptance tests: web API JSON. Entity IDs here are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "ha_api.h"
#include "web_api.h"
#include "../../lib/deck_core/third_party/cJSON.h"

static deck_config_t cur;
static deck_config_t out;
static deck_config_t snapshot;
static char buf[4096];
static char err[128];

static const char *BASE_TEXT =
    "ha_url = http://10.0.0.5:8123\n"
    "ha_token = SECRET.TOKEN.123\n"
    "wifi_ssid = HomeNet\n"
    "wifi_password = hunter2pass\n"
    "key1 = sensor sensor.solar_power SOLAR\n"
    "key3 = lock lock.front_door FRONT\n"
    "key6 = light light.porch\n";

void setUp(void) {
    memset(&cur, 0, sizeof cur);
    memset(&out, 0, sizeof out);
    memset(err, 0, sizeof err);
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(BASE_TEXT, &cur, err, sizeof err));
}
void tearDown(void) {}

/* 15 key objects; slot n (1-based) gets item, others none. */
static void keys_json(char *dst, size_t size, int n, const char *item) {
    size_t pos = (size_t)snprintf(dst, size, "[");
    for (int i = 1; i <= 15; i++) {
        pos += (size_t)snprintf(dst + pos, size - pos, "%s%s", i > 1 ? "," : "",
                                i == n ? item : "{\"kind\":\"none\"}");
    }
    snprintf(dst + pos, size - pos, "]");
}

static int from(const char *json) {
    return web_config_from_json(json, strlen(json), &cur, &out, err, sizeof err);
}

static void expect_err(const char *json, const char *msg) {
    memset(&out, 0xAB, sizeof out);
    memcpy(&snapshot, &out, sizeof out);
    TEST_ASSERT_EQUAL_INT(-1, from(json));
    TEST_ASSERT_EQUAL_STRING(msg, err);
    TEST_ASSERT_EQUAL_MEMORY(&snapshot, &out, sizeof out);   /* untouched */
}

static void expect_key_err(int n, const char *item, const char *msg) {
    char keys[2048], json[2300];
    keys_json(keys, sizeof keys, n, item);
    snprintf(json, sizeof json, "{\"keys\":%s}", keys);
    expect_err(json, msg);
}

/* ---------- to JSON ---------- */

static cJSON *to_json_parsed(const deck_config_t *cfg) {
    int len = web_config_to_json(cfg, buf, sizeof buf);
    TEST_ASSERT_GREATER_THAN_INT(0, len);
    TEST_ASSERT_EQUAL_size_t((size_t)len, strlen(buf));
    cJSON *root = cJSON_Parse(buf);
    TEST_ASSERT_NOT_NULL(root);
    return root;
}

static void test_to_json_fields(void) {
    cJSON *root = to_json_parsed(&cur);
    TEST_ASSERT_EQUAL_STRING("http://10.0.0.5:8123", cJSON_GetObjectItem(root, "ha_url")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "ha_token_set")));
    TEST_ASSERT_EQUAL_STRING("HomeNet", cJSON_GetObjectItem(root, "wifi_ssid")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(root, "wifi_password_set")));
    cJSON *keys = cJSON_GetObjectItem(root, "keys");
    TEST_ASSERT_TRUE(cJSON_IsArray(keys));
    TEST_ASSERT_EQUAL_INT(15, cJSON_GetArraySize(keys));
    cJSON *k1 = cJSON_GetArrayItem(keys, 0);
    TEST_ASSERT_EQUAL_STRING("sensor", cJSON_GetObjectItem(k1, "kind")->valuestring);
    TEST_ASSERT_EQUAL_STRING("sensor.solar_power", cJSON_GetObjectItem(k1, "entity_id")->valuestring);
    TEST_ASSERT_EQUAL_STRING("SOLAR", cJSON_GetObjectItem(k1, "label")->valuestring);
    cJSON *k6 = cJSON_GetArrayItem(keys, 5);
    TEST_ASSERT_EQUAL_STRING("light", cJSON_GetObjectItem(k6, "kind")->valuestring);
    TEST_ASSERT_EQUAL_STRING("", cJSON_GetObjectItem(k6, "label")->valuestring);
    cJSON *k2 = cJSON_GetArrayItem(keys, 1);
    TEST_ASSERT_EQUAL_STRING("none", cJSON_GetObjectItem(k2, "kind")->valuestring);
    TEST_ASSERT_EQUAL_STRING("", cJSON_GetObjectItem(k2, "entity_id")->valuestring);
    cJSON_Delete(root);
}

static void test_to_json_no_secrets(void) {
    int len = web_config_to_json(&cur, buf, sizeof buf);
    TEST_ASSERT_GREATER_THAN_INT(0, len);
    TEST_ASSERT_NULL(strstr(buf, "SECRET.TOKEN.123"));
    TEST_ASSERT_NULL(strstr(buf, "hunter2pass"));
}

static void test_to_json_secrets_unset_and_none_leftovers(void) {
    cur.ha_token[0] = '\0';
    cur.wifi_password[0] = '\0';
    cur.keys[1].kind = KEY_NONE;
    snprintf(cur.keys[1].entity_id, sizeof cur.keys[1].entity_id, "light.ghost");
    cJSON *root = to_json_parsed(&cur);
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(root, "ha_token_set")));
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(root, "wifi_password_set")));
    cJSON *k2 = cJSON_GetArrayItem(cJSON_GetObjectItem(root, "keys"), 1);
    TEST_ASSERT_EQUAL_STRING("", cJSON_GetObjectItem(k2, "entity_id")->valuestring);
    cJSON_Delete(root);
}

static void test_to_json_escapes(void) {
    snprintf(cur.wifi_ssid, sizeof cur.wifi_ssid, "My \"Net\" \\ 5");
    cJSON *root = to_json_parsed(&cur);
    TEST_ASSERT_EQUAL_STRING("My \"Net\" \\ 5", cJSON_GetObjectItem(root, "wifi_ssid")->valuestring);
    cJSON_Delete(root);
}

static void test_to_json_buffer(void) {
    char small[16] = "ZZZZ";
    TEST_ASSERT_EQUAL_INT(-2, web_config_to_json(&cur, small, sizeof small));
    TEST_ASSERT_EQUAL_CHAR('\0', small[0]);
    TEST_ASSERT_EQUAL_INT(-1, web_config_to_json(NULL, buf, sizeof buf));
    TEST_ASSERT_EQUAL_INT(-1, web_config_to_json(&cur, NULL, sizeof buf));
}

/* ---------- from JSON ---------- */

static void test_from_json_empty_object_keeps_everything(void) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, from("{}"), err);
    TEST_ASSERT_EQUAL_MEMORY(&cur, &out, sizeof cur);
}

static void test_from_json_applies_and_trims(void) {
    char keys[2048], json[2600];
    keys_json(keys, sizeof keys, 4,
              "{\"kind\":\"media_play_pause\",\"entity_id\":\" media_player.kitchen \",\"label\":\"  SONOS \"}");
    snprintf(json, sizeof json,
             "{\"ha_url\":\" https://ha.example.test/// \",\"wifi_ssid\":\"\\tOther Net \",\"keys\":%s,"
             "\"ha_token_set\":true,\"extra\":42}", keys);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, from(json), err);
    TEST_ASSERT_EQUAL_STRING("https://ha.example.test", out.ha_url);
    TEST_ASSERT_EQUAL_STRING("Other Net", out.wifi_ssid);
    TEST_ASSERT_EQUAL_STRING("SECRET.TOKEN.123", out.ha_token);      /* kept */
    TEST_ASSERT_EQUAL_STRING("hunter2pass", out.wifi_password);      /* kept */
    TEST_ASSERT_EQUAL_INT(KEY_MEDIA_PLAY_PAUSE, out.keys[3].kind);
    TEST_ASSERT_EQUAL_STRING("media_player.kitchen", out.keys[3].entity_id);
    TEST_ASSERT_EQUAL_STRING("SONOS", out.keys[3].label);
    TEST_ASSERT_EQUAL_INT(KEY_NONE, out.keys[0].kind);               /* keys replaced */
    TEST_ASSERT_EQUAL_STRING("", out.keys[0].entity_id);
}

static void test_from_json_empty_secrets_keep_new_secrets_replace(void) {
    TEST_ASSERT_EQUAL_INT(0, from("{\"ha_token\":\"\",\"wifi_password\":\"\"}"));
    TEST_ASSERT_EQUAL_STRING("SECRET.TOKEN.123", out.ha_token);
    TEST_ASSERT_EQUAL_STRING("hunter2pass", out.wifi_password);
    TEST_ASSERT_EQUAL_INT(0, from("{\"ha_token\":\"new.tok\",\"wifi_password\":\"new pass words\"}"));
    TEST_ASSERT_EQUAL_STRING("new.tok", out.ha_token);
    TEST_ASSERT_EQUAL_STRING("new pass words", out.wifi_password);
}

static void test_from_json_none_ignores_other_fields(void) {
    expect_key_err(1, "{\"kind\":\"bogus\"}", "key 1: unknown type 'bogus'");
    char keys[2048], json[2300];
    keys_json(keys, sizeof keys, 2, "{\"kind\":\"none\",\"entity_id\":\"BAD ID\",\"label\":\"x\"}");
    snprintf(json, sizeof json, "{\"keys\":%s}", keys);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, from(json), err);
    TEST_ASSERT_EQUAL_INT(KEY_NONE, out.keys[1].kind);
    TEST_ASSERT_EQUAL_STRING("", out.keys[1].entity_id);
    TEST_ASSERT_EQUAL_STRING("", out.keys[1].label);
}

static void test_from_json_in_place(void) {
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json("{\"wifi_ssid\":\"X\"}", 17, &cur, &cur, err, sizeof err));
    TEST_ASSERT_EQUAL_STRING("X", cur.wifi_ssid);
    TEST_ASSERT_EQUAL_STRING("SECRET.TOKEN.123", cur.ha_token);
}

static void test_from_json_len_respected(void) {
    /* Only the first len bytes are JSON; trailing garbage must not be read. */
    const char *json = "{\"wifi_ssid\":\"Y\"}GARBAGE";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(json, 17, &cur, &out, err, sizeof err));
    TEST_ASSERT_EQUAL_STRING("Y", out.wifi_ssid);
}

static void test_from_json_round_trip(void) {
    char keys[2048], json[2600];
    keys_json(keys, sizeof keys, 15, "{\"kind\":\"lock\",\"entity_id\":\"lock.back_door\",\"label\":\"BACK DR\"}");
    snprintf(json, sizeof json, "{\"ha_url\":\"http://h.local:8123/\",\"wifi_ssid\":\"A B\",\"keys\":%s}", keys);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, from(json), err);
    static char text[CFG_TEXT_MAX];
    TEST_ASSERT_GREATER_THAN_INT(0, deck_config_format(&out, text, sizeof text));
    deck_config_t back;
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, deck_config_parse(text, &back, err, sizeof err), err);
    TEST_ASSERT_EQUAL_MEMORY(&out, &back, sizeof out);
}

static void test_from_json_zero_filled_after_strings(void) {
    /* current has bytes after its NULs; the result must still memcmp-equal a parsed config. */
    memset(cur.wifi_ssid, 'Q', sizeof cur.wifi_ssid);
    memcpy(cur.wifi_ssid, "Net\0", 4);
    TEST_ASSERT_EQUAL_INT(0, from("{}"));
    static char text[CFG_TEXT_MAX];
    TEST_ASSERT_GREATER_THAN_INT(0, deck_config_format(&out, text, sizeof text));
    deck_config_t back;
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &back, err, sizeof err));
    TEST_ASSERT_EQUAL_MEMORY(&back, &out, sizeof out);
}

/* ---------- errors ---------- */

static void test_err_bad_json(void) {
    expect_err("not json", "bad JSON");
    expect_err("[1,2]", "bad JSON");
    expect_err("", "bad JSON");
    TEST_ASSERT_EQUAL_INT(-1, web_config_from_json(NULL, 0, &cur, &out, err, sizeof err));
    TEST_ASSERT_EQUAL_STRING("bad JSON", err);
}

static void test_err_top_level_types_and_values(void) {
    expect_err("{\"ha_url\":5}", "ha_url must be text");
    expect_err("{\"wifi_ssid\":null}", "wifi_ssid must be text");
    expect_err("{\"ha_url\":\"ftp://x\"}", "ha_url must start with http:// or https://");
    expect_err("{\"wifi_ssid\":\"a\\nb\"}", "wifi_ssid contains invalid characters");
    expect_err("{\"wifi_ssid\":\"123456789012345678901234567890123\"}", "wifi_ssid is too long");
    /* exactly MAX-1 is fine */
    TEST_ASSERT_EQUAL_INT(0, from("{\"wifi_ssid\":\"12345678901234567890123456789012\"}"));
    /* order: ha_url is checked before wifi_ssid */
    expect_err("{\"wifi_ssid\":5,\"ha_url\":5}", "ha_url must be text");
}

static void test_err_keys_shape(void) {
    expect_err("{\"keys\":[]}", "keys must be a list of 15");
    expect_err("{\"keys\":{}}", "keys must be a list of 15");
    expect_key_err(7, "\"light.x\"", "key 7 is not valid");
    expect_key_err(2, "{\"entity_id\":\"light.x\"}", "key 2: kind must be text");
    expect_key_err(2, "{\"kind\":\"light\",\"entity_id\":3}", "key 2: entity_id must be text");
    expect_key_err(2, "{\"kind\":\"light\",\"entity_id\":\"light.x\",\"label\":\"12345678901234567\"}",
                   "key 2: label is too long");
    expect_key_err(2, "{\"kind\":\"light\",\"entity_id\":\"light.x\",\"label\":\"a\\u0001\"}",
                   "key 2: label contains invalid characters");
}

static void test_err_key_entity(void) {
    expect_key_err(3, "{\"kind\":\"light\"}", "key 3: missing entity");
    expect_key_err(3, "{\"kind\":\"light\",\"entity_id\":\"  \"}", "key 3: missing entity");
    expect_key_err(3, "{\"kind\":\"light\",\"entity_id\":\"switch.porch\"}", "key 3: 'switch.porch' is not a light entity");
    expect_key_err(3, "{\"kind\":\"media_next\",\"entity_id\":\"light.porch\"}",
                   "key 3: 'light.porch' is not a media_player entity");
    expect_key_err(3, "{\"kind\":\"lock\",\"entity_id\":\"lock.Front Door\"}",
                   "key 3: 'lock.Front Door' is not a lock entity");
    expect_key_err(3, "{\"kind\":\"sensor\",\"entity_id\":\"sensor.\"}", "key 3: 'sensor.' is not a sensor entity");
}

static void test_err_required_at_end(void) {
    memset(&cur, 0, sizeof cur);
    expect_err("{\"ha_token\":\"t\"}", "ha_url is required");
    expect_err("{\"ha_url\":\"http://x\"}", "ha_token is required");
    expect_err("{\"ha_url\":\"http:///\",\"ha_token\":\"t\"}", "ha_url must start with http:// or https://");
    TEST_ASSERT_EQUAL_INT(0, from("{\"ha_url\":\"http://x\",\"ha_token\":\"t\"}"));
}

/* ---------- template + state ---------- */

static void test_template_body(void) {
    const char *body = web_entity_template_body();
    TEST_ASSERT_NOT_NULL(body);
    cJSON *root = cJSON_Parse(body);
    TEST_ASSERT_NOT_NULL(root);
    const cJSON *t = cJSON_GetObjectItem(root, "template");
    TEST_ASSERT_TRUE(cJSON_IsString(t));
    const char *domains[] = {"'sensor'", "'light'", "'lock'", "'media_player'", "entity_id", "states"};
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(t->valuestring, domains[i]), domains[i]);
    }
    TEST_ASSERT_NOT_NULL(strchr(t->valuestring, '\t'));   /* real tab separates id and name */
    TEST_ASSERT_NOT_NULL(strchr(t->valuestring, '\n'));   /* real newline ends a line */
    cJSON_Delete(root);
}

static void test_state_json(void) {
    ha_state_t st;
    memset(&st, 0, sizeof st);
    snprintf(st.state, sizeof st.state, "21.5 \"x\"");
    snprintf(st.unit, sizeof st.unit, "kW");
    int len = web_state_to_json(&st, buf, sizeof buf);
    TEST_ASSERT_GREATER_THAN_INT(0, len);
    cJSON *root = cJSON_Parse(buf);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_EQUAL_STRING("21.5 \"x\"", cJSON_GetObjectItem(root, "state")->valuestring);
    TEST_ASSERT_EQUAL_STRING("kW", cJSON_GetObjectItem(root, "unit")->valuestring);
    cJSON_Delete(root);
    char small[4] = "ZZZ";
    TEST_ASSERT_EQUAL_INT(-2, web_state_to_json(&st, small, sizeof small));
    TEST_ASSERT_EQUAL_CHAR('\0', small[0]);
    TEST_ASSERT_EQUAL_INT(-1, web_state_to_json(NULL, buf, sizeof buf));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_to_json_fields);
    RUN_TEST(test_to_json_no_secrets);
    RUN_TEST(test_to_json_secrets_unset_and_none_leftovers);
    RUN_TEST(test_to_json_escapes);
    RUN_TEST(test_to_json_buffer);
    RUN_TEST(test_from_json_empty_object_keeps_everything);
    RUN_TEST(test_from_json_applies_and_trims);
    RUN_TEST(test_from_json_empty_secrets_keep_new_secrets_replace);
    RUN_TEST(test_from_json_none_ignores_other_fields);
    RUN_TEST(test_from_json_in_place);
    RUN_TEST(test_from_json_len_respected);
    RUN_TEST(test_from_json_round_trip);
    RUN_TEST(test_from_json_zero_filled_after_strings);
    RUN_TEST(test_err_bad_json);
    RUN_TEST(test_err_top_level_types_and_values);
    RUN_TEST(test_err_keys_shape);
    RUN_TEST(test_err_key_entity);
    RUN_TEST(test_err_required_at_end);
    RUN_TEST(test_template_body);
    RUN_TEST(test_state_json);
    return UNITY_END();
}
