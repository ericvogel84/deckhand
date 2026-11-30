// T-007 acceptance tests: config file parser. Entity IDs here are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"

static deck_config_t cfg;
static char err[128];

void setUp(void) { memset(err, 0, sizeof err); }
void tearDown(void) {}

#define BASE "ha_url = http://10.0.0.5:8123\nha_token = tok\n"

static int parse(const char *text) { return deck_config_parse(text, &cfg, err, sizeof err); }

static void expect_error(const char *text, const char *msg) {
    TEST_ASSERT_EQUAL_INT(-1, parse(text));
    TEST_ASSERT_EQUAL_STRING(msg, err);
}

static void test_parse_full_example(void) {
    const char *text =
        "# deckhand\n"
        "\n"
        "ha_url = http://192.168.1.10:8123/\n"
        "ha_token = abc.def=ghi==\n"
        "wifi_ssid = MyNetwork\n"
        "wifi_password = secret words allowed\n"
        "key1 = sensor sensor.solar_power SOLAR\n"
        "key3 = lock lock.front_door FRONT DR\n"
        "key6 = light light.porch\n"
        "key11 = media_prev media_player.speaker\n"
        "key15 = media_vol_up media_player.speaker VOL +";
    TEST_ASSERT_EQUAL_INT(0, parse(text));
    TEST_ASSERT_EQUAL_STRING("http://192.168.1.10:8123", cfg.ha_url);
    TEST_ASSERT_EQUAL_STRING("abc.def=ghi==", cfg.ha_token);
    TEST_ASSERT_EQUAL_STRING("MyNetwork", cfg.wifi_ssid);
    TEST_ASSERT_EQUAL_STRING("secret words allowed", cfg.wifi_password);

    TEST_ASSERT_EQUAL_INT(KEY_SENSOR, cfg.keys[0].kind);
    TEST_ASSERT_EQUAL_STRING("sensor.solar_power", cfg.keys[0].entity_id);
    TEST_ASSERT_EQUAL_STRING("SOLAR", cfg.keys[0].label);
    TEST_ASSERT_EQUAL_INT(KEY_LOCK, cfg.keys[2].kind);
    TEST_ASSERT_EQUAL_STRING("FRONT DR", cfg.keys[2].label);
    TEST_ASSERT_EQUAL_INT(KEY_LIGHT, cfg.keys[5].kind);
    TEST_ASSERT_EQUAL_STRING("light.porch", cfg.keys[5].entity_id);
    TEST_ASSERT_EQUAL_STRING("", cfg.keys[5].label);
    TEST_ASSERT_EQUAL_INT(KEY_MEDIA_PREV, cfg.keys[10].kind);
    TEST_ASSERT_EQUAL_INT(KEY_MEDIA_VOL_UP, cfg.keys[14].kind);
    TEST_ASSERT_EQUAL_STRING("VOL +", cfg.keys[14].label);

    TEST_ASSERT_EQUAL_INT(KEY_NONE, cfg.keys[1].kind);
    TEST_ASSERT_EQUAL_STRING("", cfg.keys[1].entity_id);
}

static void test_all_kinds_and_names(void) {
    const char *text = BASE
        "key1 = sensor sensor.a\nkey2 = light light.b\nkey3 = lock lock.c\n"
        "key4 = media_prev media_player.d\nkey5 = media_play_pause media_player.d\n"
        "key6 = media_next media_player.d\nkey7 = media_vol_down media_player.d\n"
        "key8 = media_vol_up media_player.d\n";
    TEST_ASSERT_EQUAL_INT(0, parse(text));
    const key_kind_t want[8] = {KEY_SENSOR, KEY_LIGHT, KEY_LOCK, KEY_MEDIA_PREV, KEY_MEDIA_PLAY_PAUSE,
                                KEY_MEDIA_NEXT, KEY_MEDIA_VOL_DOWN, KEY_MEDIA_VOL_UP};
    const char *names[8] = {"sensor", "light", "lock", "media_prev", "media_play_pause",
                            "media_next", "media_vol_down", "media_vol_up"};
    for (int i = 0; i < 8; i++) {
        TEST_ASSERT_EQUAL_INT(want[i], cfg.keys[i].kind);
        TEST_ASSERT_EQUAL_STRING(names[i], key_kind_name(want[i]));
    }
    TEST_ASSERT_EQUAL_STRING("none", key_kind_name(KEY_NONE));
    TEST_ASSERT_EQUAL_STRING("none", key_kind_name((key_kind_t)99));
}

static void test_whitespace_and_tabs_trimmed(void) {
    const char *text = "  ha_url\t=\thttps://ha.example:8123//  \n\tha_token=tok  \n"
                       "key2 =  light \t light.x \t  BIG  LAMP \t\n";
    TEST_ASSERT_EQUAL_INT(0, parse(text));
    TEST_ASSERT_EQUAL_STRING("https://ha.example:8123", cfg.ha_url);
    TEST_ASSERT_EQUAL_STRING("tok", cfg.ha_token);
    TEST_ASSERT_EQUAL_STRING("light.x", cfg.keys[1].entity_id);
    TEST_ASSERT_EQUAL_STRING("BIG  LAMP", cfg.keys[1].label);
}

static void test_crlf_line_endings(void) {
    TEST_ASSERT_EQUAL_INT(0, parse("ha_url = http://h\r\nha_token = t\r\nkey1 = light light.y L\r\n"));
    TEST_ASSERT_EQUAL_STRING("t", cfg.ha_token);
    TEST_ASSERT_EQUAL_STRING("L", cfg.keys[0].label);
}

static void test_parse_clears_previous_config(void) {
    TEST_ASSERT_EQUAL_INT(0, parse(BASE "key1 = light light.a\nwifi_ssid = old\n"));
    TEST_ASSERT_EQUAL_INT(0, parse(BASE));
    TEST_ASSERT_EQUAL_INT(KEY_NONE, cfg.keys[0].kind);
    TEST_ASSERT_EQUAL_STRING("", cfg.wifi_ssid);
}

static void test_value_length_boundary(void) {
    char text[600];
    char ssid[CFG_SSID_MAX + 1];
    memset(ssid, 'S', CFG_SSID_MAX - 1);
    ssid[CFG_SSID_MAX - 1] = '\0';                      /* exactly 32 chars: fits */
    snprintf(text, sizeof text, BASE "wifi_ssid = %s\n", ssid);
    TEST_ASSERT_EQUAL_INT(0, parse(text));
    TEST_ASSERT_EQUAL_STRING(ssid, cfg.wifi_ssid);

    ssid[CFG_SSID_MAX - 1] = 'S';
    ssid[CFG_SSID_MAX] = '\0';                          /* 33 chars: too long */
    snprintf(text, sizeof text, BASE "wifi_ssid = %s\n", ssid);
    expect_error(text, "line 3: value too long");

    char label[CFG_LABEL_MAX + 1];
    memset(label, 'L', CFG_LABEL_MAX);
    label[CFG_LABEL_MAX] = '\0';                        /* 16 chars: too long for a label */
    snprintf(text, sizeof text, BASE "key1 = light light.a %s\n", label);
    expect_error(text, "line 3: value too long");
}

static void test_err_null(void) {
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(NULL, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_STRING("no config", err);
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(BASE, NULL, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse("bogus\n", &cfg, NULL, 0)); /* NULL err is fine */
}

static void test_err_missing_equals(void)   { expect_error(BASE "just words\n", "line 3: expected name = value"); }
static void test_err_unknown_setting(void)  { expect_error("colour = red\n" BASE, "line 1: unknown setting 'colour'"); }
static void test_err_key_numbers(void) {
    expect_error(BASE "key0 = light light.a\n", "line 3: unknown setting 'key0'");
    expect_error(BASE "key16 = light light.a\n", "line 3: unknown setting 'key16'");
    expect_error(BASE "keyx = light light.a\n", "line 3: unknown setting 'keyx'");
}
static void test_err_duplicate_key(void) {
    expect_error(BASE "key4 = light light.a\n\nkey4 = light light.b\n", "line 5: key 4 defined twice");
}
static void test_err_unknown_kind(void)     { expect_error(BASE "key1 = fan fan.a\n", "line 3: unknown key type 'fan'"); }
static void test_err_missing_entity(void)   { expect_error(BASE "key1 = light\n", "line 3: missing entity id"); }
static void test_err_wrong_domain(void) {
    expect_error(BASE "key1 = light switch.a\n", "line 3: 'switch.a' is not a light entity");
    expect_error(BASE "key2 = media_next light.a\n", "line 3: 'light.a' is not a media_player entity");
    expect_error(BASE "key2 = lock lock.\n", "line 3: 'lock.' is not a lock entity");
}
static void test_err_bad_url(void) {
    expect_error("ha_url = 10.0.0.5:8123\n", "line 1: ha_url must start with http:// or https://");
}
static void test_err_missing_required(void) {
    expect_error("ha_token = t\n", "missing ha_url");
    expect_error("ha_url = http://h\n", "missing ha_token");
    expect_error("", "missing ha_url");
}
static void test_err_message_truncates_safely(void) {
    char small[8];
    memset(small, 'X', sizeof small);
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse("colour = red\n", &cfg, small, sizeof small));
    TEST_ASSERT_EQUAL_STRING("line 1:", small);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_full_example);
    RUN_TEST(test_all_kinds_and_names);
    RUN_TEST(test_whitespace_and_tabs_trimmed);
    RUN_TEST(test_crlf_line_endings);
    RUN_TEST(test_parse_clears_previous_config);
    RUN_TEST(test_value_length_boundary);
    RUN_TEST(test_err_null);
    RUN_TEST(test_err_missing_equals);
    RUN_TEST(test_err_unknown_setting);
    RUN_TEST(test_err_key_numbers);
    RUN_TEST(test_err_duplicate_key);
    RUN_TEST(test_err_unknown_kind);
    RUN_TEST(test_err_missing_entity);
    RUN_TEST(test_err_wrong_domain);
    RUN_TEST(test_err_bad_url);
    RUN_TEST(test_err_missing_required);
    RUN_TEST(test_err_message_truncates_safely);
    return UNITY_END();
}
