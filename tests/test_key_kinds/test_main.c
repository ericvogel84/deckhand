// T-035 acceptance tests: new key kinds "switch" (toggle a switch / input_boolean / fan / automation) and
// "run" (scene, script, button, input_button), through config, JSON, entity list, press and look.
// Entity IDs are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "key_view.h"
#include "web_api.h"

#define BASE "ha_url = http://10.0.0.5:8123\nha_token = tok\n"

static deck_config_t cfg;
static char err[160];
static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_action_t act;

void setUp(void) {
    memset(&cfg, 0, sizeof cfg);
    memset(err, 0, sizeof err);
    memset(&def, 0, sizeof def);
    memset(&rt, 0, sizeof rt);
    memset(&act, 0, sizeof act);
}
void tearDown(void) {}

static int parse_key(const char *line) {
    char text[256];
    snprintf(text, sizeof text, BASE "%s\n", line);
    return deck_config_parse(text, &cfg, err, sizeof err);
}
static void mk(key_kind_t kind, const char *entity, const char *label) {
    def.kind = kind;
    strcpy(def.entity_id, entity);
    strcpy(def.label, label);
}
static void state(const char *s) {
    rt.have_state = true;
    strcpy(rt.state.state, s);
}
static void expect_call(const char *domain, const char *service) {
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_action(&def, rt.have_state ? &rt.state : NULL, false, &act));
    TEST_ASSERT_EQUAL_STRING(domain, act.domain);
    TEST_ASSERT_EQUAL_STRING(service, act.service);
}

/* ---------- names ---------- */

static void test_kind_names_round_trip(void) {
    TEST_ASSERT_EQUAL_INT(KEY_SWITCH, key_kind_from_name("switch"));
    TEST_ASSERT_EQUAL_INT(KEY_RUN, key_kind_from_name("run"));
    TEST_ASSERT_EQUAL_STRING("switch", key_kind_name(KEY_SWITCH));
    TEST_ASSERT_EQUAL_STRING("run", key_kind_name(KEY_RUN));
    TEST_ASSERT_EQUAL_INT(KEY_NONE, key_kind_from_name("Switch"));
    TEST_ASSERT_EQUAL_INT(KEY_NONE, key_kind_from_name("scene"));
}

/* Ids of existing kinds keep their values (saved settings store the word, but be safe). */
static void test_existing_kind_values_unchanged(void) {
    TEST_ASSERT_EQUAL_INT(0, KEY_NONE);
    TEST_ASSERT_EQUAL_INT(1, KEY_SENSOR);
    TEST_ASSERT_EQUAL_INT(2, KEY_LIGHT);
    TEST_ASSERT_EQUAL_INT(3, KEY_LOCK);
    TEST_ASSERT_EQUAL_INT(8, KEY_MEDIA_VOL_UP);
}

static void test_kind_allows_entity(void) {
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_SWITCH, "switch.coffee"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_SWITCH, "input_boolean.guest_mode"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_SWITCH, "fan.attic"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_SWITCH, "automation.porch_at_dusk"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_SWITCH, "light.porch"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_SWITCH, "switchx.coffee"));    /* domain must match exactly */
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_SWITCH, "switch."));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_RUN, "scene.movie_night"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_RUN, "script.good_night"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_RUN, "button.restart_router"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_RUN, "input_button.doorbell_test"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_RUN, "automation.porch_at_dusk"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_LIGHT, "light.porch"));          /* old kinds unchanged */
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_LIGHT, "switch.porch"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_MEDIA_NEXT, "media_player.den"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_NONE, "light.porch"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_SWITCH, NULL));
}

/* ---------- config file ---------- */

static void test_config_accepts_new_kinds(void) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, parse_key("key2 = switch input_boolean.guest_mode GUESTS"), err);
    TEST_ASSERT_EQUAL_INT(KEY_SWITCH, cfg.keys[1].kind);
    TEST_ASSERT_EQUAL_STRING("input_boolean.guest_mode", cfg.keys[1].entity_id);
    TEST_ASSERT_EQUAL_STRING("GUESTS", cfg.keys[1].label);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, parse_key("key15 = run scene.movie_night MOVIE"), err);
    TEST_ASSERT_EQUAL_INT(KEY_RUN, cfg.keys[14].kind);
}

static void test_config_rejects_wrong_domain_with_choices(void) {
    TEST_ASSERT_EQUAL_INT(-1, parse_key("key2 = switch light.porch"));
    TEST_ASSERT_NOT_NULL(strstr(err, "'light.porch' is not a switch, input_boolean, fan or automation entity"));
    TEST_ASSERT_EQUAL_INT(-1, parse_key("key2 = run switch.coffee"));
    TEST_ASSERT_NOT_NULL(strstr(err, "'switch.coffee' is not a scene, script, button or input_button entity"));
    TEST_ASSERT_EQUAL_INT(-1, parse_key("key2 = light switch.coffee"));
    TEST_ASSERT_NOT_NULL(strstr(err, "'switch.coffee' is not a light entity"));      /* old message unchanged */
}

static void test_format_round_trips_new_kinds(void) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, deck_config_parse(BASE "key1 = switch fan.attic ATTIC\nkey2 = run script.good_night\n",
                                                       &cfg, err, sizeof err), err);
    char text[2048];
    TEST_ASSERT_TRUE(deck_config_format(&cfg, text, sizeof text) > 0);
    TEST_ASSERT_NOT_NULL(strstr(text, "key1 = switch fan.attic ATTIC"));
    TEST_ASSERT_NOT_NULL(strstr(text, "key2 = run script.good_night"));
}

/* ---------- JSON (settings page) ---------- */

static void keys_json(char *dst, size_t size, const char *item) {
    size_t pos = (size_t)snprintf(dst, size, "{\"keys\":[%s", item);
    for (int i = 2; i <= 15; i++) {
        pos += (size_t)snprintf(dst + pos, size - pos, ",{\"kind\":\"none\"}");
    }
    snprintf(dst + pos, size - pos, "]}");
}

static void test_json_accepts_and_rejects(void) {
    deck_config_t cur, out;
    char json[1024];
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, deck_config_parse(BASE, &cur, err, sizeof err), err);

    keys_json(json, sizeof json, "{\"kind\":\"switch\",\"entity_id\":\"automation.porch_at_dusk\",\"label\":\"DUSK\"}");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, web_config_from_json(json, strlen(json), &cur, &out, err, sizeof err), err);
    TEST_ASSERT_EQUAL_INT(KEY_SWITCH, out.keys[0].kind);

    keys_json(json, sizeof json, "{\"kind\":\"run\",\"entity_id\":\"button.restart_router\",\"label\":\"\"}");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, web_config_from_json(json, strlen(json), &cur, &out, err, sizeof err), err);
    TEST_ASSERT_EQUAL_INT(KEY_RUN, out.keys[0].kind);

    keys_json(json, sizeof json, "{\"kind\":\"run\",\"entity_id\":\"light.porch\",\"label\":\"\"}");
    TEST_ASSERT_EQUAL_INT(-1, web_config_from_json(json, strlen(json), &cur, &out, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, "'light.porch' is not a scene, script, button or input_button entity"));

    char back[4096];
    keys_json(json, sizeof json, "{\"kind\":\"switch\",\"entity_id\":\"fan.attic\",\"label\":\"\"}");
    TEST_ASSERT_EQUAL_INT(0, web_config_from_json(json, strlen(json), &cur, &out, err, sizeof err));
    TEST_ASSERT_TRUE(web_config_to_json(&out, back, sizeof back) > 0);
    TEST_ASSERT_NOT_NULL(strstr(back, "\"kind\":\"switch\""));
}

static void test_entity_list_offers_new_domains(void) {
    const char *body = web_entity_template_body();
    const char *domains[] = {"'sensor'", "'light'", "'lock'", "'media_player'", "'switch'", "'input_boolean'",
                             "'fan'", "'automation'", "'scene'", "'script'", "'button'", "'input_button'"};
    for (size_t i = 0; i < sizeof domains / sizeof domains[0]; i++) {
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(body, domains[i]), domains[i]);
    }
}

/* ---------- press ---------- */

static void test_switch_toggles_in_its_own_domain(void) {
    mk(KEY_SWITCH, "switch.coffee", "");
    state("off");
    expect_call("switch", "toggle");
    mk(KEY_SWITCH, "input_boolean.guest_mode", "");
    expect_call("input_boolean", "toggle");
    mk(KEY_SWITCH, "fan.attic", "");
    expect_call("fan", "toggle");
    mk(KEY_SWITCH, "automation.porch_at_dusk", "");
    expect_call("automation", "toggle");
}

static void test_run_calls_the_domain_service(void) {
    mk(KEY_RUN, "scene.movie_night", "");
    expect_call("scene", "turn_on");
    mk(KEY_RUN, "script.good_night", "");
    expect_call("script", "turn_on");
    mk(KEY_RUN, "button.restart_router", "");
    expect_call("button", "press");
    mk(KEY_RUN, "input_button.doorbell_test", "");
    expect_call("input_button", "press");
    mk(KEY_RUN, "light.porch", "");                               /* not a run entity: nothing */
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, NULL, false, &act));
}

static void test_needs_state(void) {
    mk(KEY_SWITCH, "switch.coffee", "");
    TEST_ASSERT_TRUE(key_view_needs_state(&def));
    mk(KEY_RUN, "scene.movie_night", "");
    TEST_ASSERT_FALSE(key_view_needs_state(&def));
}

static void test_switch_press_shows_pending_then_state(void) {
    mk(KEY_SWITCH, "fan.attic", "ATTIC");
    state("off");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_EQUAL_STRING("fan", act.domain);
    key_view_face(&def, &rt, 1100, &lk);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("ON", lk.label);                     /* like lights: dots trimmed */
}

static void test_run_press_flashes_without_state(void) {
    mk(KEY_RUN, "script.good_night", "NIGHT");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_EQUAL_STRING("script", act.domain);
    TEST_ASSERT_EQUAL_STRING("turn_on", act.service);
    TEST_ASSERT_TRUE(rt.flash_active);
    TEST_ASSERT_FALSE(rt.pending_active);
}

/* ---------- look ---------- */

static void test_switch_face(void) {
    mk(KEY_SWITCH, "switch.coffee", "");
    state("on");
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_TOGGLE, lk.kind);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_LIGHT, lk.role);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_POWER, lk.icon);
    TEST_ASSERT_TRUE(lk.active);
    TEST_ASSERT_FALSE(lk.unavailable);
    TEST_ASSERT_EQUAL_STRING("COFFEE", lk.label);                 /* default title from the entity id */

    state("off");
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_FALSE(lk.unavailable);

    state("unavailable");
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_TRUE(lk.unavailable);

    memset(&rt, 0, sizeof rt);                                    /* no state yet */
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_TRUE(lk.unavailable);
}

static void test_run_face(void) {
    mk(KEY_RUN, "scene.movie_night", "MOVIE");
    key_view_face(&def, &rt, 0, &lk);                             /* no state needed */
    TEST_ASSERT_EQUAL_INT(KEY_FACE_ACTION, lk.kind);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_LIGHT, lk.role);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_SCENE, lk.icon);
    TEST_ASSERT_FALSE(lk.icon_only);
    TEST_ASSERT_FALSE(lk.unavailable);
    TEST_ASSERT_EQUAL_STRING("MOVIE", lk.label);

    mk(KEY_RUN, "script.good_night", "");
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_EQUAL_STRING("GOOD_NIGH", lk.label);              /* default titles stop at 9 letters */
}

/* The older look (Mac bench) shows something sensible too. */
static void test_old_look(void) {
    key_look_t look;
    mk(KEY_SWITCH, "switch.coffee", "");
    state("on");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("COFFEE\nON", look.label);
    mk(KEY_RUN, "scene.movie_night", "MOVIE");
    memset(&rt, 0, sizeof rt);
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("MOVIE", look.label);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_kind_names_round_trip);
    RUN_TEST(test_existing_kind_values_unchanged);
    RUN_TEST(test_kind_allows_entity);
    RUN_TEST(test_config_accepts_new_kinds);
    RUN_TEST(test_config_rejects_wrong_domain_with_choices);
    RUN_TEST(test_format_round_trips_new_kinds);
    RUN_TEST(test_json_accepts_and_rejects);
    RUN_TEST(test_entity_list_offers_new_domains);
    RUN_TEST(test_switch_toggles_in_its_own_domain);
    RUN_TEST(test_run_calls_the_domain_service);
    RUN_TEST(test_needs_state);
    RUN_TEST(test_switch_press_shows_pending_then_state);
    RUN_TEST(test_run_press_flashes_without_state);
    RUN_TEST(test_switch_face);
    RUN_TEST(test_run_face);
    RUN_TEST(test_old_look);
    return UNITY_END();
}
