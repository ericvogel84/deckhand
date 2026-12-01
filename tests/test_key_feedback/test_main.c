// T-018 acceptance tests: press flash, pending looks, shared press rules. Entity IDs are made up.
#include <string.h>
#include <unity.h>
#include "key_view.h"

static key_def_t def;
static key_runtime_t rt;
static key_look_t look;
static key_action_t act;

void setUp(void) { memset(&def, 0, sizeof def); memset(&rt, 0, sizeof rt); }
void tearDown(void) {}

static void mk(key_kind_t kind, const char *entity, const char *label) {
    def.kind = kind;
    strcpy(def.entity_id, entity);
    strcpy(def.label, label);
}
static void state(const char *s) {
    rt.have_state = true;
    strcpy(rt.state.state, s);
}
static void look_at(uint32_t now) { key_view_look(&def, &rt, now, &look); }
static void assert_look(uint8_t r, uint8_t g, uint8_t b, const char *label) {
    TEST_ASSERT_EQUAL_UINT8(r, look.bg.r);
    TEST_ASSERT_EQUAL_UINT8(g, look.bg.g);
    TEST_ASSERT_EQUAL_UINT8(b, look.bg.b);
    TEST_ASSERT_EQUAL_STRING(label, look.label);
}

/* ---------- flash ---------- */

static void test_flash_lightens_then_ends(void) {
    mk(KEY_MEDIA_NEXT, "media_player.guest", "");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 1000, &act));
    look_at(1000);
    /* media bg {50,50,80} lightened halfway to white: c + (255 - c) / 2 */
    assert_look(152, 152, 167, ">>|");
    look_at(1000 + KEY_FLASH_MS - 1);
    assert_look(152, 152, 167, ">>|");
    look_at(1000 + KEY_FLASH_MS);
    assert_look(50, 50, 80, ">>|");
}

static void test_no_flash_for_sensor_or_none(void) {
    mk(KEY_SENSOR, "sensor.solar_power", "SOLAR");
    state("500");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 1000, &act));
    look_at(1010);
    TEST_ASSERT_EQUAL_UINT8(0, look.bg.r);  /* sensor blue {0,40,90} unchanged */
    TEST_ASSERT_EQUAL_UINT8(40, look.bg.g);
}

static void test_flash_on_unlock_confirm_step(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("locked");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 1000, &act));
    look_at(1000);
    assert_look(255, 202, 127, "FRONT\nUNLOCK?");  /* confirm {255,150,0} flashed */
    look_at(1200);
    assert_look(255, 150, 0, "FRONT\nUNLOCK?");
}

/* ---------- pending ---------- */

static void test_light_pending_on_until_confirmed(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("off");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_EQUAL_STRING("toggle", act.service);
    look_at(1500);                       /* after the flash */
    assert_look(120, 90, 0, "PORCH\nON...");
    state("on");                         /* HA confirms */
    look_at(1600);
    assert_look(255, 190, 40, "PORCH\nON");
}

static void test_light_pending_off(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("on");
    key_view_press(&def, &rt, 1000, &act);
    look_at(1500);
    assert_look(120, 90, 0, "PORCH\nOFF...");
}

static void test_light_pending_reverts_after_timeout(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("off");
    key_view_press(&def, &rt, 1000, &act);
    look_at(1000 + KEY_PENDING_LIGHT_MS - 1);
    assert_look(120, 90, 0, "PORCH\nON...");
    look_at(1000 + KEY_PENDING_LIGHT_MS);  /* HA never confirmed: show the real state */
    assert_look(30, 30, 30, "PORCH\nOFF");
}

static void test_light_no_pending_without_known_state(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 1000, &act)); /* still toggles */
    look_at(1500);
    assert_look(40, 40, 40, "PORCH\n...");
    state("unavailable");
    key_view_press(&def, &rt, 2000, &act);
    look_at(2500);
    assert_look(60, 60, 60, "PORCH\nN/A");
}

static void test_lock_pending_locking_survives_transitional_state(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("unlocked");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_EQUAL_STRING("lock", act.service);
    look_at(1500);
    assert_look(120, 90, 0, "FRONT\nLOCKING...");
    state("locking");                    /* HA's own in-between state */
    look_at(5000);
    assert_look(120, 90, 0, "FRONT\nLOCKING...");
    state("locked");
    look_at(6000);
    assert_look(20, 140, 50, "FRONT\nLOCKED");
}

static void test_lock_pending_timeout_is_long(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("unlocked");
    key_view_press(&def, &rt, 1000, &act);
    look_at(1000 + KEY_PENDING_LIGHT_MS + 1000);   /* locks are slow: still pending */
    assert_look(120, 90, 0, "FRONT\nLOCKING...");
    look_at(1000 + KEY_PENDING_LOCK_MS);
    assert_look(190, 30, 30, "FRONT\nUNLOCKED");
}

static void test_unlock_pending_after_confirm(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("locked");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 2000, &act));
    TEST_ASSERT_EQUAL_STRING("unlock", act.service);
    look_at(2500);
    assert_look(120, 90, 0, "FRONT\nUNLOCKING...");
}

static void test_unexpected_state_ends_pending(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("unlocked");
    key_view_press(&def, &rt, 1000, &act);
    state("jammed");
    look_at(1500);
    assert_look(230, 140, 0, "FRONT\nJAMMED");  /* never hide a real state */
}

static void test_press_failed_cancels_pending(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("off");
    key_view_press(&def, &rt, 1000, &act);
    key_view_press_failed(&rt);
    look_at(1500);
    assert_look(30, 30, 30, "PORCH\nOFF");
    key_view_press_failed(NULL);         /* no crash */
}

static void test_media_has_no_pending(void) {
    mk(KEY_MEDIA_PLAY_PAUSE, "media_player.guest", "");
    state("paused");
    key_view_press(&def, &rt, 1000, &act);
    look_at(1500);
    assert_look(50, 50, 80, "PLAY\nPAUSED");
}

/* ---------- expire ---------- */

static void test_expire_reports_changes(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("off");
    TEST_ASSERT_FALSE(key_view_expire(&rt, 1000));       /* nothing active */
    key_view_press(&def, &rt, 1000, &act);
    TEST_ASSERT_FALSE(key_view_expire(&rt, 1001));
    TEST_ASSERT_TRUE(key_view_expire(&rt, 1000 + KEY_FLASH_MS));   /* flash ended */
    TEST_ASSERT_FALSE(key_view_expire(&rt, 1000 + KEY_FLASH_MS + 1));
    TEST_ASSERT_TRUE(key_view_expire(&rt, 1000 + KEY_PENDING_LIGHT_MS)); /* pending ended */
    TEST_ASSERT_FALSE(key_view_expire(&rt, 1000 + KEY_PENDING_LIGHT_MS + 1));
    look_at(1000 + KEY_PENDING_LIGHT_MS + 1);
    assert_look(30, 30, 30, "PORCH\nOFF");
    TEST_ASSERT_FALSE(key_view_expire(NULL, 0));
}

static void test_expire_clears_confirm(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("locked");
    key_view_press(&def, &rt, 1000, &act);
    TEST_ASSERT_TRUE(key_view_expire(&rt, 1000 + KEY_CONFIRM_MS));
    TEST_ASSERT_FALSE(rt.confirm_active);
}

static void test_timers_survive_clock_wrap(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("off");
    key_view_press(&def, &rt, 0xFFFFFF00u, &act);
    look_at(0x00000100u);                /* 512 ms later, across the wrap */
    assert_look(120, 90, 0, "PORCH\nON...");
}

/* ---------- shared press rules ---------- */

static void test_action_rules(void) {
    ha_state_t s;
    memset(&s, 0, sizeof s);

    mk(KEY_LIGHT, "light.porch", "");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_action(&def, NULL, false, &act));
    TEST_ASSERT_EQUAL_STRING("light", act.domain);
    TEST_ASSERT_EQUAL_STRING("toggle", act.service);

    mk(KEY_LOCK, "lock.front", "");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, NULL, false, &act));
    strcpy(s.state, "unlocked");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_action(&def, &s, false, &act));
    TEST_ASSERT_EQUAL_STRING("lock", act.service);
    strcpy(s.state, "locked");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CONFIRM, key_view_action(&def, &s, false, &act));
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_action(&def, &s, true, &act));
    TEST_ASSERT_EQUAL_STRING("unlock", act.service);
    strcpy(s.state, "jammed");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, &s, true, &act));

    mk(KEY_MEDIA_VOL_UP, "media_player.guest", "");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_CALL, key_view_action(&def, NULL, false, &act));
    TEST_ASSERT_EQUAL_STRING("media_player", act.domain);
    TEST_ASSERT_EQUAL_STRING("volume_up", act.service);

    mk(KEY_SENSOR, "sensor.solar_power", "");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, NULL, false, &act));

    TEST_ASSERT_EQUAL_INT(-1, key_view_action(NULL, NULL, false, &act));
    TEST_ASSERT_EQUAL_INT(-1, key_view_action(&def, NULL, false, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_flash_lightens_then_ends);
    RUN_TEST(test_no_flash_for_sensor_or_none);
    RUN_TEST(test_flash_on_unlock_confirm_step);
    RUN_TEST(test_light_pending_on_until_confirmed);
    RUN_TEST(test_light_pending_off);
    RUN_TEST(test_light_pending_reverts_after_timeout);
    RUN_TEST(test_light_no_pending_without_known_state);
    RUN_TEST(test_lock_pending_locking_survives_transitional_state);
    RUN_TEST(test_lock_pending_timeout_is_long);
    RUN_TEST(test_unlock_pending_after_confirm);
    RUN_TEST(test_unexpected_state_ends_pending);
    RUN_TEST(test_press_failed_cancels_pending);
    RUN_TEST(test_media_has_no_pending);
    RUN_TEST(test_expire_reports_changes);
    RUN_TEST(test_expire_clears_confirm);
    RUN_TEST(test_timers_survive_clock_wrap);
    RUN_TEST(test_action_rules);
    return UNITY_END();
}
