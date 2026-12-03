// T-027 acceptance tests: theme setting in the config text and the config JSON API.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "web_api.h"

void setUp(void) {}
void tearDown(void) {}

static const char *BASE = "ha_url = http://ha.local:8123\nha_token = t0k\nkey1 = light light.porch PORCH\n";
static deck_config_t cfg, out;
static char err[128], text[4096], json[8192];

static void parse_with(const char *extra) {
    snprintf(text, sizeof text, "%s%s", BASE, extra);
}

static void test_parse_default_and_values(void) {
    parse_with("");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, cfg.theme);
    parse_with("theme = riso-paper\n");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, cfg.theme);
    parse_with("theme = north-woods\n");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, cfg.theme);
}

static void test_parse_rejects_unknown_theme(void) {
    parse_with("theme = blue\n");
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, "theme must be north-woods or riso-paper"));
    parse_with("theme =\n");
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(text, &cfg, err, sizeof err));
}

static void test_format_writes_theme_only_when_not_default(void) {
    parse_with("");
    deck_config_parse(text, &cfg, err, sizeof err);
    TEST_ASSERT_TRUE(deck_config_format(&cfg, text, sizeof text) > 0);
    TEST_ASSERT_NULL(strstr(text, "theme"));
    cfg.theme = KEY_THEME_RISO_PAPER;
    TEST_ASSERT_TRUE(deck_config_format(&cfg, text, sizeof text) > 0);
    char *line = strstr(text, "theme = riso-paper\n");
    TEST_ASSERT_NOT_NULL(line);
    TEST_ASSERT_TRUE(line < strstr(text, "key1 = "));
    deck_config_t back;
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &back, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, back.theme);
}

static void test_json_out(void) {
    parse_with("theme = riso-paper\n");
    deck_config_parse(text, &cfg, err, sizeof err);
    TEST_ASSERT_TRUE(web_config_to_json(&cfg, json, sizeof json) > 0);
    TEST_ASSERT_NOT_NULL(strstr(json, "\"theme\":\"riso-paper\""));
    cfg.theme = KEY_THEME_NORTH_WOODS;
    web_config_to_json(&cfg, json, sizeof json);
    TEST_ASSERT_NOT_NULL(strstr(json, "\"theme\":\"north-woods\""));
}

static void test_json_in(void) {
    parse_with("");
    deck_config_parse(text, &cfg, err, sizeof err);
    const char *a = "{\"theme\":\"riso-paper\"}";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(a, strlen(a), &cfg, &out, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, out.theme);
    const char *keep = "{\"ha_url\":\"http://ha.local:8123\"}";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(keep, strlen(keep), &out, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, cfg.theme);          /* missing keeps the current theme */
    const char *bad = "{\"theme\":\"neon\"}";
    deck_config_t untouched = cfg;
    TEST_ASSERT_EQUAL_INT(-1, web_config_from_json(bad, strlen(bad), &cfg, &untouched, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, "theme must be north-woods or riso-paper"));
    const char *num = "{\"theme\":3}";
    TEST_ASSERT_EQUAL_INT(-1, web_config_from_json(num, strlen(num), &cfg, &untouched, err, sizeof err));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_default_and_values);
    RUN_TEST(test_parse_rejects_unknown_theme);
    RUN_TEST(test_format_writes_theme_only_when_not_default);
    RUN_TEST(test_json_out);
    RUN_TEST(test_json_in);
    return UNITY_END();
}
