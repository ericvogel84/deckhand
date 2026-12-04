// T-039 acceptance tests: "cover" keys (garage door, gate, blinds): press opens / closes / stops; opening a garage
// door, gate or door needs a confirming second press, like unlocking. Entity IDs are made up.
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
    def.kind = KEY_COVER;
    strcpy(def.entity_id, entity);
    strcpy(def.label, label);
}
static void state(const char *s, const char *device_class) {
    rt.have_state = true;
    strcpy(rt.state.state, s);
    strcpy(rt.state.device_class, device_class);
}
static void face(uint32_t now) { key_view_face(&def, &rt, now, &lk); }
static int press(uint32_t now) { return key_view_press(&def, &rt, now, &act); }

static void test_kind(void) {
    TEST_ASSERT_EQUAL_INT(KEY_COVER, key_kind_from_name("cover"));
    TEST_ASSERT_EQUAL_STRING("cover", key_kind_name(KEY_COVER));
    TEST_ASSERT_TRUE(KEY_COVER > KEY_STATUS);
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_COVER, "cover.garage_door"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_COVER, "lock.garage"));
    TEST_ASSERT_NOT_NULL(strstr(web_entity_template_body(), "'cover'"));
    mk("cover.blind", "");
    TEST_ASSERT_TRUE(key_view_needs_state(&def));
}

static void test_blind_press_opens_closes_stops_at_once(void) {
    mk("cover.blind", "BLIND");
    state("closed", "blind");
    TEST_ASSERT_EQUAL_INT(1, press(1000));
    TEST_ASSERT_EQUAL_STRING("cover", act.domain);
    TEST_ASSERT_EQUAL_STRING("open_cover", act.service);
    state("open", "blind");
    TEST_ASSERT_EQUAL_INT(1, press(2000));
    TEST_ASSERT_EQUAL_STRING("close_cover", act.service);
    state("opening", "blind");
    TEST_ASSERT_EQUAL_INT(1, press(3000));
    TEST_ASSERT_EQUAL_STRING("stop_cover", act.service);
    state("closing", "");
    TEST_ASSERT_EQUAL_INT(1, press(4000));
    TEST_ASSERT_EQUAL_STRING("stop_cover", act.service);
    state("unavailable", "blind");
    TEST_ASSERT_EQUAL_INT(0, press(5000));
}

static void test_garage_open_needs_two_presses(void) {
    mk("cover.garage_door", "GARAGE");
    state("closed", "garage");
    TEST_ASSERT_EQUAL_INT(0, press(1000));                      /* first press: asks */
    TEST_ASSERT_TRUE(rt.confirm_active);
    face(1100);                                                 /* T-054: first blink frame is filled */
    TEST_ASSERT_TRUE(lk.active);
    TEST_ASSERT_EQUAL_STRING("OPEN?", lk.label);
    TEST_ASSERT_EQUAL_INT(1, press(2000));                      /* second press within 3 s: opens */
    TEST_ASSERT_EQUAL_STRING("open_cover", act.service);
    TEST_ASSERT_FALSE(rt.confirm_active);
}

static void test_garage_close_is_one_press(void) {
    mk("cover.garage_door", "GARAGE");
    state("open", "garage");
    TEST_ASSERT_EQUAL_INT(1, press(1000));
    TEST_ASSERT_EQUAL_STRING("close_cover", act.service);
}

static void test_confirm_classes(void) {
    const char *ask[] = {"garage", "gate", "door"};
    for (int i = 0; i < 3; i++) {
        memset(&rt, 0, sizeof rt);
        mk("cover.x", "");
        state("closed", ask[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, press(1000), ask[i]);
        TEST_ASSERT_TRUE_MESSAGE(rt.confirm_active, ask[i]);
    }
    const char *direct[] = {"blind", "shade", "curtain", "awning", "shutter", "window", ""};
    for (int i = 0; i < 7; i++) {
        memset(&rt, 0, sizeof rt);
        mk("cover.x", "");
        state("closed", direct[i]);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, press(1000), direct[i]);
    }
}

static void test_late_second_press_asks_again(void) {
    mk("cover.garage_door", "GARAGE");
    state("closed", "garage");
    press(1000);
    TEST_ASSERT_EQUAL_INT(0, press(1000 + KEY_CONFIRM_MS + 1));
    TEST_ASSERT_TRUE(rt.confirm_active);
}

static void test_action_without_runtime(void) {
    mk("cover.garage_door", "");
    state("closed", "garage");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CONFIRM, key_view_action(&def, &rt.state, false, &act));
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_action(&def, &rt.state, true, &act));
    TEST_ASSERT_EQUAL_STRING("open_cover", act.service);
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, NULL, true, &act));
}

static void test_pending_then_moving(void) {
    mk("cover.garage_door", "GARAGE");
    state("open", "garage");
    press(1000);
    face(1100);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("CLOSING", lk.label);
    strcpy(rt.state.state, "closing");                          /* HA reports the move */
    face(1200);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("CLOSING", lk.label);
    strcpy(rt.state.state, "closed");
    face(20000);
    TEST_ASSERT_FALSE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("GARAGE", lk.label);
}

static void test_faces(void) {
    mk("cover.garage_door", "GARAGE");
    state("closed", "garage");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_TOGGLE, lk.kind);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_ALERT, lk.role);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_GARAGE, lk.icon);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_EQUAL_STRING("GARAGE", lk.label);
    state("open", "garage");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_GARAGE_OPEN, lk.icon);
    TEST_ASSERT_TRUE(lk.active);
    state("open", "gate");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_GARAGE_OPEN, lk.icon);

    mk("cover.blind", "");
    state("closed", "blind");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_LIGHT, lk.role);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_BLINDS, lk.icon);
    TEST_ASSERT_FALSE(lk.active);
    TEST_ASSERT_EQUAL_STRING("BLIND", lk.label);
    state("open", "");
    face(0);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_BLINDS_OPEN, lk.icon);
    TEST_ASSERT_TRUE(lk.active);
    state("opening", "blind");
    face(0);
    TEST_ASSERT_TRUE(lk.accent);
    TEST_ASSERT_EQUAL_STRING("OPENING", lk.label);

    state("unavailable", "blind");
    face(0);
    TEST_ASSERT_TRUE(lk.unavailable);
    memset(&rt, 0, sizeof rt);
    face(0);
    TEST_ASSERT_TRUE(lk.unavailable);
}

static void test_old_look(void) {
    mk("cover.garage_door", "GARAGE");
    state("closed", "garage");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("GARAGE\nCLOSED", look.label);
    state("open", "garage");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("GARAGE\nOPEN", look.label);
    state("opening", "garage");
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_STRING("GARAGE\nOPENING", look.label);
    state("closed", "garage");
    press(1000);
    key_view_look(&def, &rt, 1100, &look);
    TEST_ASSERT_EQUAL_STRING("GARAGE\nOPEN?", look.label);
}

/* Try press on the settings page asks before opening, and says what it asks. */
static void test_web_press(void) {
    mk("cover.garage_door", "");
    state("closed", "garage");
    TEST_ASSERT_TRUE(web_press_needs_state(&def));
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CONFIRM, web_press_action(&def, &rt.state, false, &act));
    TEST_ASSERT_EQUAL_STRING("open", web_press_confirm_word(&def));
    TEST_ASSERT_EQUAL_INT(WEB_PRESS_CALL, web_press_action(&def, &rt.state, true, &act));
    TEST_ASSERT_EQUAL_STRING("open_cover", act.service);
    def.kind = KEY_LOCK;
    strcpy(def.entity_id, "lock.front");
    TEST_ASSERT_EQUAL_STRING("unlock", web_press_confirm_word(&def));
    TEST_ASSERT_EQUAL_STRING("", web_press_confirm_word(NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_kind);
    RUN_TEST(test_blind_press_opens_closes_stops_at_once);
    RUN_TEST(test_garage_open_needs_two_presses);
    RUN_TEST(test_garage_close_is_one_press);
    RUN_TEST(test_confirm_classes);
    RUN_TEST(test_late_second_press_asks_again);
    RUN_TEST(test_action_without_runtime);
    RUN_TEST(test_pending_then_moving);
    RUN_TEST(test_faces);
    RUN_TEST(test_old_look);
    RUN_TEST(test_web_press);
    return UNITY_END();
}
