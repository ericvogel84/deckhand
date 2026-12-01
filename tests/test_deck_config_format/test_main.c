// T-012 acceptance tests: settings writer. Entity IDs here are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"

static deck_config_t cfg;
static deck_config_t back;
static char text[CFG_TEXT_MAX];
static char err[128];

void setUp(void) {
    memset(&cfg, 0, sizeof cfg);
    memset(&back, 0, sizeof back);
    memset(text, 'Z', sizeof text);
    memset(err, 0, sizeof err);
}
void tearDown(void) {}

static void set_key(int n, key_kind_t kind, const char *entity, const char *label) {
    key_def_t *k = &cfg.keys[n - 1];
    k->kind = kind;
    snprintf(k->entity_id, sizeof k->entity_id, "%s", entity);
    snprintf(k->label, sizeof k->label, "%s", label);
}

static void base_cfg(void) {
    snprintf(cfg.ha_url, sizeof cfg.ha_url, "http://10.0.0.5:8123");
    snprintf(cfg.ha_token, sizeof cfg.ha_token, "abc.def=ghi==");
}

static void expect_round_trip(void) {
    int len = deck_config_format(&cfg, text, sizeof text);
    TEST_ASSERT_GREATER_THAN_INT(0, len);
    TEST_ASSERT_EQUAL_size_t((size_t)len, strlen(text));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, deck_config_parse(text, &back, err, sizeof err), err);
    TEST_ASSERT_EQUAL_MEMORY(&cfg, &back, sizeof cfg);
}

static void expect_fail(int code) {
    TEST_ASSERT_EQUAL_INT(code, deck_config_format(&cfg, text, sizeof text));
    TEST_ASSERT_EQUAL_CHAR('\0', text[0]);
}

static void test_format_exact_full(void) {
    base_cfg();
    snprintf(cfg.wifi_ssid, sizeof cfg.wifi_ssid, "My Network");
    snprintf(cfg.wifi_password, sizeof cfg.wifi_password, "secret words = ok");
    set_key(1, KEY_SENSOR, "sensor.solar_power", "SOLAR");
    set_key(3, KEY_LOCK, "lock.front_door", "FRONT DR");
    set_key(6, KEY_LIGHT, "light.porch", "");
    set_key(11, KEY_MEDIA_PREV, "media_player.speaker", "");
    set_key(12, KEY_MEDIA_PLAY_PAUSE, "media_player.speaker", "PLAY");
    set_key(13, KEY_MEDIA_NEXT, "media_player.speaker", "");
    set_key(14, KEY_MEDIA_VOL_DOWN, "media_player.speaker", "");
    set_key(15, KEY_MEDIA_VOL_UP, "media_player.speaker", "VOL +");
    const char *expected =
        "# deckhand settings\n"
        "ha_url = http://10.0.0.5:8123\n"
        "ha_token = abc.def=ghi==\n"
        "wifi_ssid = My Network\n"
        "wifi_password = secret words = ok\n"
        "key1 = sensor sensor.solar_power SOLAR\n"
        "key3 = lock lock.front_door FRONT DR\n"
        "key6 = light light.porch\n"
        "key11 = media_prev media_player.speaker\n"
        "key12 = media_play_pause media_player.speaker PLAY\n"
        "key13 = media_next media_player.speaker\n"
        "key14 = media_vol_down media_player.speaker\n"
        "key15 = media_vol_up media_player.speaker VOL +\n";
    int len = deck_config_format(&cfg, text, sizeof text);
    TEST_ASSERT_EQUAL_STRING(expected, text);
    TEST_ASSERT_EQUAL_INT((int)strlen(expected), len);
}

static void test_format_exact_omits_empty_and_none(void) {
    base_cfg();
    set_key(2, KEY_LIGHT, "light.den", "");
    /* KEY_NONE with leftover text must not be written. */
    set_key(5, KEY_NONE, "light.ghost", "GHOST");
    int len = deck_config_format(&cfg, text, sizeof text);
    TEST_ASSERT_EQUAL_STRING(
        "# deckhand settings\n"
        "ha_url = http://10.0.0.5:8123\n"
        "ha_token = abc.def=ghi==\n"
        "key2 = light light.den\n", text);
    TEST_ASSERT_EQUAL_INT((int)strlen(text), len);
}

static void test_format_exact_nothing_set(void) {
    /* All empty: only the header (parsing it fails, but writing is allowed). */
    TEST_ASSERT_EQUAL_INT(20, deck_config_format(&cfg, text, sizeof text));
    TEST_ASSERT_EQUAL_STRING("# deckhand settings\n", text);
}

static void test_round_trip_parsed_example(void) {
    const char *src =
        "ha_url = https://ha.example.test/\n"
        "ha_token = x.y.z\n"
        "wifi_ssid = Net\n"
        "key1 = sensor sensor.solar_power SOLAR NOW\n"
        "key7 = lock lock.back\n"
        "key15 = media_vol_up media_player.kitchen V+\n";
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(src, &cfg, err, sizeof err));
    expect_round_trip();
}

static void test_round_trip_all_kinds(void) {
    base_cfg();
    const key_kind_t kinds[] = {KEY_SENSOR, KEY_LIGHT, KEY_LOCK, KEY_MEDIA_PREV, KEY_MEDIA_PLAY_PAUSE,
                                KEY_MEDIA_NEXT, KEY_MEDIA_VOL_DOWN, KEY_MEDIA_VOL_UP};
    const char *entities[] = {"sensor.a", "light.b", "lock.c", "media_player.d", "media_player.e",
                              "media_player.f", "media_player.g", "media_player.h"};
    for (int i = 0; i < 8; i++) {
        set_key(i + 1, kinds[i], entities[i], i % 2 ? "" : "L A B");
    }
    expect_round_trip();
}

static void test_round_trip_max_lengths(void) {
    memset(cfg.ha_url, 'u', CFG_URL_MAX - 1);
    memcpy(cfg.ha_url, "http://", 7);
    memset(cfg.ha_token, 't', CFG_TOKEN_MAX - 1);
    memset(cfg.wifi_ssid, 's', CFG_SSID_MAX - 1);
    memset(cfg.wifi_password, 'p', CFG_PASSWORD_MAX - 1);
    for (int n = 1; n <= SD_KEY_COUNT; n++) {
        key_def_t *k = &cfg.keys[n - 1];
        k->kind = KEY_MEDIA_PLAY_PAUSE;
        memset(k->entity_id, 'e', CFG_ENTITY_MAX - 1);
        memcpy(k->entity_id, "media_player.", 13);
        memset(k->label, 'l', CFG_LABEL_MAX - 1);
    }
    expect_round_trip();
}

static void test_reject_null_args(void) {
    TEST_ASSERT_EQUAL_INT(-1, deck_config_format(NULL, text, sizeof text));
    TEST_ASSERT_EQUAL_INT(-1, deck_config_format(&cfg, NULL, sizeof text));
}

static void test_reject_newline_in_value(void) {
    base_cfg();
    snprintf(cfg.wifi_password, sizeof cfg.wifi_password, "pass\nkey1 = light light.evil");
    expect_fail(-1);
}

static void test_reject_carriage_return_in_label(void) {
    base_cfg();
    set_key(4, KEY_LIGHT, "light.a", "AB\rC");
    expect_fail(-1);
}

static void test_reject_leading_or_trailing_space(void) {
    base_cfg();
    snprintf(cfg.wifi_ssid, sizeof cfg.wifi_ssid, " Net");
    expect_fail(-1);
    snprintf(cfg.wifi_ssid, sizeof cfg.wifi_ssid, "Net\t");
    expect_fail(-1);
    snprintf(cfg.wifi_ssid, sizeof cfg.wifi_ssid, "Net");
    set_key(2, KEY_LIGHT, "light.a", "LBL ");
    expect_fail(-1);
}

static void test_reject_bad_key(void) {
    base_cfg();
    set_key(2, KEY_LIGHT, "", "X");
    expect_fail(-1);
    set_key(2, KEY_LIGHT, "light.a b", "");
    expect_fail(-1);
    set_key(2, (key_kind_t)99, "light.a", "");
    expect_fail(-1);
}

static void test_reject_unterminated_field(void) {
    base_cfg();
    memset(cfg.keys[0].label, 'x', CFG_LABEL_MAX);   /* no NUL inside the array */
    cfg.keys[0].kind = KEY_LIGHT;
    snprintf(cfg.keys[0].entity_id, sizeof cfg.keys[0].entity_id, "light.a");
    expect_fail(-1);
}

static void test_buffer_exact_boundary(void) {
    base_cfg();
    set_key(1, KEY_LIGHT, "light.a", "A");
    int len = deck_config_format(&cfg, text, sizeof text);
    TEST_ASSERT_GREATER_THAN_INT(0, len);

    char small[CFG_TEXT_MAX];
    memset(small, 'Z', sizeof small);
    TEST_ASSERT_EQUAL_INT(len, deck_config_format(&cfg, small, (size_t)len + 1));
    TEST_ASSERT_EQUAL_STRING(text, small);

    memset(small, 'Z', sizeof small);
    TEST_ASSERT_EQUAL_INT(-2, deck_config_format(&cfg, small, (size_t)len));
    TEST_ASSERT_EQUAL_CHAR('\0', small[0]);
    TEST_ASSERT_EQUAL_CHAR('Z', small[len]);   /* never writes past size */
}

static void test_buffer_tiny(void) {
    base_cfg();
    char one[1] = {'Z'};
    TEST_ASSERT_EQUAL_INT(-2, deck_config_format(&cfg, one, 1));
    TEST_ASSERT_EQUAL_CHAR('\0', one[0]);
    TEST_ASSERT_EQUAL_INT(-2, deck_config_format(&cfg, one, 0));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_format_exact_full);
    RUN_TEST(test_format_exact_omits_empty_and_none);
    RUN_TEST(test_format_exact_nothing_set);
    RUN_TEST(test_round_trip_parsed_example);
    RUN_TEST(test_round_trip_all_kinds);
    RUN_TEST(test_round_trip_max_lengths);
    RUN_TEST(test_reject_null_args);
    RUN_TEST(test_reject_newline_in_value);
    RUN_TEST(test_reject_carriage_return_in_label);
    RUN_TEST(test_reject_leading_or_trailing_space);
    RUN_TEST(test_reject_bad_key);
    RUN_TEST(test_reject_unterminated_field);
    RUN_TEST(test_buffer_exact_boundary);
    RUN_TEST(test_buffer_tiny);
    return UNITY_END();
}
