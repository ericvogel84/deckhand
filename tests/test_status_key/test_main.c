// T-037b acceptance tests: display-only "status" keys for binary_sensor (door/window, motion, other),
// person and device_tracker. Entity IDs are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "key_view.h"
#include "web_api.h"

static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_look_t look;
static key_action_t act;

void setUp(void) { memset(&def, 0, sizeof def); memset(&rt, 0, sizeof rt); memset(&act, 0, sizeof act); }
void tearDown(void) {}

static void mk(const char *entity, const char *label) {
    def.kind = KEY_STATUS;
    strcpy(def.entity_id, entity);
    strcpy(def.label, label);
}
static void state(const char *s, const char *device_class) {
    rt.have_state = true;
    strcpy(rt.state.state, s);
    strcpy(rt.state.device_class, device_class);
}
static void face(void) { key_view_face(&def, &rt, 0, &lk); }
static void expect(key_role_t role, int icon, bool active, bool unavailable, const char *label) {
    TEST_ASSERT_EQUAL_INT(KEY_FACE_TOGGLE, lk.kind);
    TEST_ASSERT_EQUAL_INT(role, lk.role);
    TEST_ASSERT_EQUAL_INT(icon, lk.icon);
    TEST_ASSERT_EQUAL(active, lk.active);
    TEST_ASSERT_EQUAL(unavailable, lk.unavailable);
    TEST_ASSERT_FALSE(lk.icon_only);
    TEST_ASSERT_EQUAL_STRING(label, lk.label);
}

static void test_kind_word_and_domains(void) {
    TEST_ASSERT_EQUAL_INT(KEY_STATUS, key_kind_from_name("status"));
    TEST_ASSERT_EQUAL_STRING("status", key_kind_name(KEY_STATUS));
    TEST_ASSERT_TRUE(KEY_STATUS > KEY_RUN);                        /* appended: saved kinds keep their ids */
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_STATUS, "binary_sensor.back_door"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_STATUS, "person.alex"));
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_STATUS, "device_tracker.phone"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_STATUS, "sensor.temp"));
    deck_config_t cfg;
    char err[160];
    TEST_ASSERT_EQUAL_INT(-1, deck_config_parse("ha_url = http://h\nha_token = t\nkey1 = status light.porch\n",
                                                &cfg, err, sizeof err));
    TEST_ASSERT_NOT_NULL(strstr(err, "'light.porch' is not a binary_sensor, person or device_tracker entity"));
}

static void test_entity_list_offers_status_domains(void) {
    const char *body = web_entity_template_body();
    TEST_ASSERT_NOT_NULL(strstr(body, "'binary_sensor'"));
    TEST_ASSERT_NOT_NULL(strstr(body, "'person'"));
    TEST_ASSERT_NOT_NULL(strstr(body, "'device_tracker'"));
}

static void test_display_only(void) {
    mk("binary_sensor.back_door", "");
    state("on", "door");
    TEST_ASSERT_TRUE(key_view_needs_state(&def));
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, &rt.state, false, &act));
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_FALSE(rt.flash_active);                             /* nothing happens, so no flash */
}

static void test_door_open_and_closed(void) {
    mk("binary_sensor.back_door", "BACK");
    state("on", "door");
    face();
    expect(KEY_ROLE_ALERT, KEY_ICON_DOOR_OPEN, true, false, "BACK");
    state("off", "door");
    face();
    expect(KEY_ROLE_ALERT, KEY_ICON_DOOR, false, false, "BACK");
    const char *same[] = {"garage_door", "window", "opening"};
    for (int i = 0; i < 3; i++) {
        state("on", same[i]);
        face();
        expect(KEY_ROLE_ALERT, KEY_ICON_DOOR_OPEN, true, false, "BACK");
    }
}

static void test_motion_like(void) {
    mk("binary_sensor.hall_motion", "HALL");
    const char *classes[] = {"motion", "occupancy", "presence"};
    for (int i = 0; i < 3; i++) {
        state("on", classes[i]);
        face();
        expect(KEY_ROLE_ALERT, KEY_ICON_MOTION, true, false, "HALL");
        state("off", classes[i]);
        face();
        expect(KEY_ROLE_ALERT, KEY_ICON_MOTION, false, false, "HALL");
    }
}

static void test_other_binary_sensor(void) {
    mk("binary_sensor.washer_running", "");
    state("on", "");
    face();
    expect(KEY_ROLE_ALERT, KEY_ICON_SENSOR, true, false, "WASHER_RU");    /* default title, 9 letters */
    state("off", "running");
    face();
    expect(KEY_ROLE_ALERT, KEY_ICON_SENSOR, false, false, "WASHER_RU");
}

static void test_person_home_and_away(void) {
    mk("person.alex", "ALEX");
    state("home", "");
    face();
    expect(KEY_ROLE_LIGHT, KEY_ICON_PERSON, true, false, "ALEX");
    state("not_home", "");
    face();
    expect(KEY_ROLE_LIGHT, KEY_ICON_PERSON, false, false, "ALEX");
    state("Work", "");                                              /* another zone: away from home */
    face();
    expect(KEY_ROLE_LIGHT, KEY_ICON_PERSON, false, false, "ALEX");
    mk("device_tracker.phone", "PHONE");
    state("home", "");
    face();
    expect(KEY_ROLE_LIGHT, KEY_ICON_PERSON, true, false, "PHONE");
}

static void test_unavailable(void) {
    mk("binary_sensor.back_door", "BACK");
    face();                                                         /* no state yet */
    TEST_ASSERT_TRUE(lk.unavailable);
    state("unavailable", "door");
    face();
    TEST_ASSERT_TRUE(lk.unavailable);
    state("unknown", "door");
    face();
    TEST_ASSERT_TRUE(lk.unavailable);
    mk("person.alex", "ALEX");
    state("unavailable", "");
    face();
    TEST_ASSERT_TRUE(lk.unavailable);
}

/* The older look (Mac bench) spells the state out. */
static void test_old_look_words(void) {
    mk("binary_sensor.back_door", "BACK");
    state("on", "door");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("BACK\nOPEN", look.label);
    state("off", "garage_door");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("BACK\nCLOSED", look.label);
    state("on", "motion");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("BACK\nDETECTED", look.label);
    state("off", "occupancy");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("BACK\nCLEAR", look.label);
    state("on", "");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("BACK\nON", look.label);
    mk("person.alex", "ALEX");
    state("home", "");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("ALEX\nHOME", look.label);
    state("not_home", "");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("ALEX\nAWAY", look.label);
    state("Work", "");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("ALEX\nWORK", look.label);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_kind_word_and_domains);
    RUN_TEST(test_entity_list_offers_status_domains);
    RUN_TEST(test_display_only);
    RUN_TEST(test_door_open_and_closed);
    RUN_TEST(test_motion_like);
    RUN_TEST(test_other_binary_sensor);
    RUN_TEST(test_person_home_and_away);
    RUN_TEST(test_unavailable);
    RUN_TEST(test_old_look_words);
    return UNITY_END();
}
