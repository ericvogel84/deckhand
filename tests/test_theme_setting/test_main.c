// T-027 + T-031 acceptance tests: theme setting in the config text and the config JSON API.
// T-031: Riso Paper is the default; "auto" follows sun.sun (light by day, dark after sunset).
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "web_api.h"

void setUp(void) {}
void tearDown(void) {}

static const char *BASE = "ha_url = http://ha.local:8123\nha_token = t0k\nkey1 = light light.porch PORCH\n";
static const char *THEME_ERR = "theme must be riso-paper, north-woods or auto";
static deck_config_t cfg, out;
static char err[128], text[4096], json[8192];

static void parse_with(const char *extra) {
    snprintf(text, sizeof text, "%s%s", BASE, extra);
}

static void test_parse_default_and_values(void) {
    parse_with("");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, cfg.theme);           /* T-031: new default */
    TEST_ASSERT_FALSE(cfg.theme_auto);
    parse_with("theme = north-woods\n");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, cfg.theme);
    TEST_ASSERT_FALSE(cfg.theme_auto);
    parse_with("theme = riso-paper\n");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, cfg.theme);
    parse_with("theme = auto\n");
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_TRUE(cfg.theme_auto);
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, cfg.theme);           /* auto: the fixed theme stays the default */
    parse_with("theme = auto\ntheme = north-woods\n");                 /* the last line wins */
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_FALSE(cfg.theme_auto);
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, cfg.theme);
}

static void test_parse_rejects_unknown_theme(void) {
    parse_with("theme = blue\n");
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(text, &cfg, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, THEME_ERR));
    parse_with("theme =\n");
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(text, &cfg, err, sizeof err));
    parse_with("theme = AUTO\n");                                      /* exact, lower case */
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse(text, &cfg, err, sizeof err));
}

static void test_format_writes_theme_only_when_not_default(void) {
    parse_with("");
    deck_config_parse(text, &cfg, err, sizeof err);
    TEST_ASSERT_TRUE(deck_config_format(&cfg, text, sizeof text) > 0);
    TEST_ASSERT_NULL(strstr(text, "theme"));                           /* riso-paper is not written */
    cfg.theme = KEY_THEME_NORTH_WOODS;
    TEST_ASSERT_TRUE(deck_config_format(&cfg, text, sizeof text) > 0);
    char *line = strstr(text, "theme = north-woods\n");
    TEST_ASSERT_NOT_NULL(line);
    TEST_ASSERT_TRUE(line < strstr(text, "key1 = "));
    deck_config_t back;
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &back, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, back.theme);
    cfg.theme_auto = true;                                             /* auto wins over the fixed theme */
    TEST_ASSERT_TRUE(deck_config_format(&cfg, text, sizeof text) > 0);
    TEST_ASSERT_NOT_NULL(strstr(text, "theme = auto\n"));
    TEST_ASSERT_NULL(strstr(text, "north-woods"));
    TEST_ASSERT_EQUAL_INT(0, deck_config_parse(text, &back, err, sizeof err));
    TEST_ASSERT_TRUE(back.theme_auto);
}

static void test_json_out(void) {
    parse_with("theme = north-woods\n");
    deck_config_parse(text, &cfg, err, sizeof err);
    TEST_ASSERT_TRUE(web_config_to_json(&cfg, json, sizeof json) > 0);
    TEST_ASSERT_NOT_NULL(strstr(json, "\"theme\":\"north-woods\""));
    cfg.theme = KEY_THEME_RISO_PAPER;
    web_config_to_json(&cfg, json, sizeof json);
    TEST_ASSERT_NOT_NULL(strstr(json, "\"theme\":\"riso-paper\""));
    cfg.theme_auto = true;
    web_config_to_json(&cfg, json, sizeof json);
    TEST_ASSERT_NOT_NULL(strstr(json, "\"theme\":\"auto\""));
}

static void test_json_in(void) {
    parse_with("");
    deck_config_parse(text, &cfg, err, sizeof err);
    const char *a = "{\"theme\":\"north-woods\"}";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(a, strlen(a), &cfg, &out, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, out.theme);
    TEST_ASSERT_FALSE(out.theme_auto);
    const char *keep = "{\"ha_url\":\"http://ha.local:8123\"}";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(keep, strlen(keep), &out, &cfg, err, sizeof err));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, cfg.theme);          /* missing keeps the current theme */
    const char *autom = "{\"theme\":\"auto\"}";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(autom, strlen(autom), &cfg, &out, err, sizeof err));
    TEST_ASSERT_TRUE(out.theme_auto);
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(keep, strlen(keep), &out, &cfg, err, sizeof err));
    TEST_ASSERT_TRUE(cfg.theme_auto);                                  /* missing keeps auto too */
    const char *fixed = "{\"theme\":\"riso-paper\"}";
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(fixed, strlen(fixed), &cfg, &out, err, sizeof err));
    TEST_ASSERT_FALSE(out.theme_auto);                                 /* a fixed theme turns auto off */
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, out.theme);
    const char *bad = "{\"theme\":\"neon\"}";
    deck_config_t untouched = cfg;
    TEST_ASSERT_EQUAL_INT(-1, web_config_from_json(bad, strlen(bad), &cfg, &untouched, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, THEME_ERR));
    const char *num = "{\"theme\":3}";
    TEST_ASSERT_EQUAL_INT(-1, web_config_from_json(num, strlen(num), &cfg, &untouched, err, sizeof err));
}

static void test_theme_for_sun(void) {
    parse_with("theme = north-woods\n");
    deck_config_parse(text, &cfg, err, sizeof err);
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, deck_theme_for_sun(&cfg, "above_horizon"));  /* fixed: sun ignored */
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, deck_theme_for_sun(&cfg, NULL));
    cfg.theme = KEY_THEME_RISO_PAPER;
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, deck_theme_for_sun(&cfg, "below_horizon"));
    cfg.theme_auto = true;
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, deck_theme_for_sun(&cfg, "above_horizon"));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_NORTH_WOODS, deck_theme_for_sun(&cfg, "below_horizon"));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, deck_theme_for_sun(&cfg, NULL));          /* not known yet: light */
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, deck_theme_for_sun(&cfg, "unavailable"));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, deck_theme_for_sun(&cfg, ""));
    TEST_ASSERT_EQUAL_INT(KEY_THEME_RISO_PAPER, deck_theme_for_sun(NULL, "below_horizon"));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_default_and_values);
    RUN_TEST(test_parse_rejects_unknown_theme);
    RUN_TEST(test_format_writes_theme_only_when_not_default);
    RUN_TEST(test_json_out);
    RUN_TEST(test_json_in);
    RUN_TEST(test_theme_for_sun);
    return UNITY_END();
}
