// T-052 acceptance tests: "vacuum" keys (robot vacuum): a press starts cleaning, or sends it home while it cleans.
// No confirm. Entity IDs are made up.
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "key_assets.h"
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
    def.kind = KEY_VACUUM;
    strcpy(def.entity_id, entity);
    strcpy(def.label, label);
}
static void state(const char *s) {
    rt.have_state = true;
    strcpy(rt.state.state, s);
}
static void face(uint32_t now) { key_view_face(&def, &rt, now, &lk); }
static int press(uint32_t now) { return key_view_press(&def, &rt, now, &act); }

static void test_kind(void) {
    TEST_ASSERT_EQUAL_INT(KEY_VACUUM, key_kind_from_name("vacuum"));
    TEST_ASSERT_EQUAL_STRING("vacuum", key_kind_name(KEY_VACUUM));
    TEST_ASSERT_TRUE(KEY_VACUUM > KEY_THERMOSTAT);
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_VACUUM, "vacuum.robot"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_VACUUM, "switch.robot"));
    TEST_ASSERT_NOT_NULL(strstr(web_entity_template_body(), "'vacuum'"));
    mk("vacuum.robot", "");
    TEST_ASSERT_TRUE(key_view_needs_state(&def));
}

static void test_press_starts_or_sends_home(void) {
    mk("vacuum.robot", "ROBOT");
    const char *starts[] = {"docked", "idle", "paused", "returning", "error"};
    for (int i = 0; i < 5; i++) {
        memset(&rt, 0, sizeof rt);
        memset(&act, 0, sizeof act);
        state(starts[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, press(1000), starts[i]);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("vacuum", act.domain, starts[i]);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("start", act.service, starts[i]);
    }
    memset(&rt, 0, sizeof rt);
    state("cleaning");
    TEST_ASSERT_EQUAL_INT(1, press(1000));                       /* one press, no confirm */
    TEST_ASSERT_EQUAL_STRING("return_to_base", act.service);
    TEST_ASSERT_FALSE(rt.confirm_active);
    memset(&rt, 0, sizeof rt);
    state("unavailable");
    TEST_ASSERT_EQUAL_INT(0, press(1000));
    memset(&rt, 0, sizeof rt);
    TEST_ASSERT_EQUAL_INT(0, press(1000));                       /* no state yet */
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, NULL, false, &act));
}

static void test_faces(void) {
    mk("vacuum.robot", "ROBOT");
    state("docked");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_TOGGLE, lk.kind);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_LIGHT, lk.role);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_VACUUM, lk.icon);
    TEST_ASSERT_FALSE(lk.icon_only);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_FALSE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("ROBOT", lk.label);
    state("idle");
    face(0);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_EQUAL_STRING("ROBOT", lk.label);
    state("cleaning");
    face(0);
    TEST_ASSERT_TRUE(lk.active);
    TEST_ASSERT_EQUAL_STRING("CLEANING", lk.label);
    state("returning");
    face(0);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("DOCKING", lk.label);
    state("paused");
    face(0);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_EQUAL_STRING("PAUSED", lk.label);
    state("error");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_ALERT, lk.role);
    TEST_ASSERT_TRUE(lk.active);
    TEST_ASSERT_EQUAL_STRING("STUCK", lk.label);
    TEST_ASSERT_FALSE(lk.unavailable);
    state("unavailable");
    face(0);
    TEST_ASSERT_TRUE(lk.unavailable);
    memset(&rt, 0, sizeof rt);
    face(0);
    TEST_ASSERT_TRUE(lk.unavailable);
    mk("vacuum.living_room_robot", "");
    state("docked");
    face(0);
    TEST_ASSERT_NOT_EQUAL(0, strlen(lk.label));                  /* default title from the entity id */
}

static void test_pending_then_state(void) {
    mk("vacuum.robot", "ROBOT");
    state("docked");
    press(1000);
    face(1100);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("STARTING", lk.label);
    strcpy(rt.state.state, "cleaning");                          /* HA reports it */
    face(1200);
    TEST_ASSERT_TRUE(lk.active);
    TEST_ASSERT_EQUAL_STRING("CLEANING", lk.label);
    press(5000);                                                 /* send it home */
    face(5100);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("DOCKING", lk.label);
    strcpy(rt.state.state, "docked");
    face(60000);
    TEST_ASSERT_FALSE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("ROBOT", lk.label);
}

static void test_old_look(void) {
    mk("vacuum.robot", "ROBOT");
    state("docked");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("ROBOT\nDOCKED", look.label);
    state("cleaning");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("ROBOT\nCLEANING", look.label);
    state("error");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("ROBOT\nSTUCK", look.label);
}

/* Try press on the settings page: no question, just does it. */
static void test_web_press(void) {
    mk("vacuum.robot", "");
    state("docked");
    TEST_ASSERT_TRUE(web_press_needs_state(&def));
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CALL, web_press_action(&def, &rt.state, false, &act));
    TEST_ASSERT_EQUAL_STRING("start", act.service);
    TEST_ASSERT_EQUAL_STRING("", web_press_confirm_word(&def));
    TEST_ASSERT_EQUAL_INT(-1, web_press_action(&def, NULL, false, &act));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_kind);
    RUN_TEST(test_press_starts_or_sends_home);
    RUN_TEST(test_faces);
    RUN_TEST(test_pending_then_state);
    RUN_TEST(test_old_look);
    RUN_TEST(test_web_press);
    return UNITY_END();
}
