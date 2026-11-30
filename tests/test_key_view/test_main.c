// T-009 acceptance tests: key looks and press actions. Entity IDs are made up.
#include <string.h>
#include <unity.h>
#include "key_view.h"

static key_def_t def;
static key_runtime_t rt;
static key_look_t look;
static key_action_t act;

void setUp(void) { memset(&def, 0, sizeof def); memset(&rt, 0, sizeof rt); memset(&look, 0x55, sizeof look); }
void tearDown(void) {}

static void mk(key_kind_t kind, const char *entity, const char *label) {
    def.kind = kind;
    strcpy(def.entity_id, entity);
    strcpy(def.label, label);
}
static void state(const char *s, const char *unit) {
    rt.have_state = true;
    strcpy(rt.state.state, s);
    strcpy(rt.state.unit, unit);
}
static void assert_look(rgb_t bg, const char *label) {
    TEST_ASSERT_EQUAL_UINT8(bg.r, look.bg.r);
    TEST_ASSERT_EQUAL_UINT8(bg.g, look.bg.g);
    TEST_ASSERT_EQUAL_UINT8(bg.b, look.bg.b);
    TEST_ASSERT_EQUAL_STRING(label, look.label);
}
#define C(r, g, b) ((rgb_t){r, g, b})

/* ---------- looks ---------- */

static void test_look_none_and_zeroed(void) {
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(0, 0, 0), "");
    key_look_t zero;
    memset(&zero, 0, sizeof zero);
    TEST_ASSERT_EQUAL_MEMORY(&zero, &look, sizeof look); /* whole struct zeroed, padding included */
}

static void test_look_waiting_and_na(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(40, 40, 40), "PORCH\n...");
    state("unavailable", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(60, 60, 60), "PORCH\nN/A");
    state("unknown", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(60, 60, 60), "PORCH\nN/A");
}

static void test_look_default_titles(void) {
    mk(KEY_LIGHT, "light.front_porch", "");
    state("on", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(255, 190, 40), "FRONT_POR\nON");
    const struct { key_kind_t k; const char *t; } media[] = {
        {KEY_MEDIA_PREV, "|<<"}, {KEY_MEDIA_NEXT, ">>|"}, {KEY_MEDIA_VOL_DOWN, "VOL -"}, {KEY_MEDIA_VOL_UP, "VOL +"}};
    for (int i = 0; i < 4; i++) {
        mk(media[i].k, "media_player.spk", "");
        key_view_look(&def, &rt, 0, &look);
        assert_look(C(50, 50, 80), media[i].t);
    }
}

static void test_look_light(void) {
    mk(KEY_LIGHT, "light.a", "LAMP");
    state("off", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(30, 30, 30), "LAMP\nOFF");
    state("weird", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(60, 60, 60), "LAMP\nWEIRD");
}

static void test_look_lock(void) {
    mk(KEY_LOCK, "lock.front_door", "FRONT");
    state("locked", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(20, 140, 50), "FRONT\nLOCKED");
    state("unlocked", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(190, 30, 30), "FRONT\nUNLOCKED");
    state("jammed", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(230, 140, 0), "FRONT\nJAMMED");
}

static void test_look_media_play_pause(void) {
    mk(KEY_MEDIA_PLAY_PAUSE, "media_player.spk", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(40, 40, 40), "PLAY\n...");
    state("playing", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(20, 140, 50), "PLAY\nPLAYING");
    state("paused", "");
    key_view_look(&def, &rt, 0, &look);
    assert_look(C(50, 50, 80), "PLAY\nPAUSED");
}

static void test_look_null_args_safe(void) {
    key_view_look(NULL, &rt, 0, &look);
    key_view_look(&def, NULL, 0, &look);
    key_view_look(&def, &rt, 0, NULL);
}

/* ---------- sensor formatting ---------- */

static void sensor(const char *s, const char *unit) {
    mk(KEY_SENSOR, "sensor.x", "SOLAR");
    state(s, unit);
    key_view_look(&def, &rt, 0, &look);
    TEST_ASSERT_EQUAL_UINT8(0, look.bg.r);
    TEST_ASSERT_EQUAL_UINT8(40, look.bg.g);
    TEST_ASSERT_EQUAL_UINT8(90, look.bg.b);
}

static void test_sensor_format_numbers(void) {
    sensor("3.21", "kW");     TEST_ASSERT_EQUAL_STRING("SOLAR\n3.2kW", look.label);
    sensor("965", "W");       TEST_ASSERT_EQUAL_STRING("SOLAR\n965W", look.label);
    sensor("1534", "W");      TEST_ASSERT_EQUAL_STRING("SOLAR\n1.5kW", look.label);
    sensor("15.732", "kWh");  TEST_ASSERT_EQUAL_STRING("SOLAR\n15.7kWh", look.label);
    sensor("0.0", "kW");      TEST_ASSERT_EQUAL_STRING("SOLAR\n0.0kW", look.label);
    sensor("250.4", "kWh");   TEST_ASSERT_EQUAL_STRING("SOLAR\n250kWh", look.label);
    sensor("12000", "W");     TEST_ASSERT_EQUAL_STRING("SOLAR\n12.0kW", look.label);
    sensor("7", "");          TEST_ASSERT_EQUAL_STRING("SOLAR\n7.0", look.label);
}

static void test_sensor_format_negative(void) {
    sensor("-2.25", "kW");
    TEST_ASSERT_TRUE(strcmp(look.label, "SOLAR\n-2.2kW") == 0 || strcmp(look.label, "SOLAR\n-2.3kW") == 0);
}

static void test_sensor_format_non_numeric(void) {
    sensor("sunny", "");      TEST_ASSERT_EQUAL_STRING("SOLAR\nsunny", look.label);
    sensor("12abc", "W");     TEST_ASSERT_EQUAL_STRING("SOLAR\n12abcW", look.label);
}

/* ---------- presses ---------- */

static void assert_action(const char *domain, const char *service) {
    TEST_ASSERT_EQUAL_STRING(domain, act.domain);
    TEST_ASSERT_EQUAL_STRING(service, act.service);
}

static void test_press_none_and_sensor(void) {
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 0, &act));
    mk(KEY_SENSOR, "sensor.x", "");
    state("1", "");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 0, &act));
    TEST_ASSERT_EQUAL_INT(-1, key_view_press(NULL, &rt, 0, &act));
    TEST_ASSERT_EQUAL_INT(-1, key_view_press(&def, NULL, 0, &act));
    TEST_ASSERT_EQUAL_INT(-1, key_view_press(&def, &rt, 0, NULL));
}

static void test_press_light_toggles(void) {
    mk(KEY_LIGHT, "light.a", "");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 0, &act)); /* even before first state */
    assert_action("light", "toggle");
}

static void test_press_media(void) {
    const struct { key_kind_t k; const char *s; } m[] = {
        {KEY_MEDIA_PREV, "media_previous_track"}, {KEY_MEDIA_PLAY_PAUSE, "media_play_pause"},
        {KEY_MEDIA_NEXT, "media_next_track"}, {KEY_MEDIA_VOL_DOWN, "volume_down"}, {KEY_MEDIA_VOL_UP, "volume_up"}};
    for (int i = 0; i < 5; i++) {
        mk(m[i].k, "media_player.spk", "");
        TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 0, &act));
        assert_action("media_player", m[i].s);
    }
}

static void test_press_lock_when_unlocked_locks_at_once(void) {
    mk(KEY_LOCK, "lock.d", "D");
    state("unlocked", "");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 100, &act));
    assert_action("lock", "lock");
    TEST_ASSERT_FALSE(rt.confirm_active);
}

static void test_press_lock_other_states_do_nothing(void) {
    mk(KEY_LOCK, "lock.d", "D");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 100, &act)); /* no state yet */
    TEST_ASSERT_FALSE(rt.confirm_active);
    state("jammed", "");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 100, &act));
    TEST_ASSERT_FALSE(rt.confirm_active);
}

static void test_unlock_needs_two_presses(void) {
    mk(KEY_LOCK, "lock.d", "D");
    state("locked", "");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_TRUE(rt.confirm_active);
    key_view_look(&def, &rt, 1500, &look);
    assert_look(C(255, 150, 0), "D\nUNLOCK?");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 3999, &act)); /* 2999 ms later: still in time */
    assert_action("lock", "unlock");
    TEST_ASSERT_FALSE(rt.confirm_active);
}

static void test_unlock_late_second_press_restarts_confirm(void) {
    mk(KEY_LOCK, "lock.d", "D");
    state("locked", "");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 1000, &act));
    key_view_look(&def, &rt, 4000, &look);                          /* deadline reached */
    assert_look(C(20, 140, 50), "D\nLOCKED");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 4000, &act)); /* too late: new confirm */
    TEST_ASSERT_TRUE(rt.confirm_active);
    TEST_ASSERT_EQUAL_UINT32(7000, rt.confirm_until_ms);
}

static void test_unlock_expiry_helper(void) {
    mk(KEY_LOCK, "lock.d", "D");
    state("locked", "");
    TEST_ASSERT_FALSE(key_view_confirm_expired(&rt, 0));             /* nothing active */
    key_view_press(&def, &rt, 1000, &act);
    TEST_ASSERT_FALSE(key_view_confirm_expired(&rt, 3999));
    TEST_ASSERT_TRUE(rt.confirm_active);
    TEST_ASSERT_TRUE(key_view_confirm_expired(&rt, 4000));
    TEST_ASSERT_FALSE(rt.confirm_active);
    TEST_ASSERT_FALSE(key_view_confirm_expired(&rt, 5000));          /* only reported once */
}

static void test_unlock_clock_wraparound(void) {
    mk(KEY_LOCK, "lock.d", "D");
    state("locked", "");
    uint32_t t0 = 0xFFFFF000u;                                       /* 4096 ms before wrap */
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, t0, &act));
    TEST_ASSERT_FALSE(key_view_confirm_expired(&rt, t0 + 2000u));    /* wrapped past 0 */
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, t0 + 2500u, &act));
    assert_action("lock", "unlock");
}

static void test_needs_state(void) {
    def.kind = KEY_SENSOR;           TEST_ASSERT_TRUE(key_view_needs_state(&def));
    def.kind = KEY_LIGHT;            TEST_ASSERT_TRUE(key_view_needs_state(&def));
    def.kind = KEY_LOCK;             TEST_ASSERT_TRUE(key_view_needs_state(&def));
    def.kind = KEY_MEDIA_PLAY_PAUSE; TEST_ASSERT_TRUE(key_view_needs_state(&def));
    def.kind = KEY_MEDIA_NEXT;       TEST_ASSERT_FALSE(key_view_needs_state(&def));
    def.kind = KEY_NONE;             TEST_ASSERT_FALSE(key_view_needs_state(&def));
    TEST_ASSERT_FALSE(key_view_needs_state(NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_look_none_and_zeroed);
    RUN_TEST(test_look_waiting_and_na);
    RUN_TEST(test_look_default_titles);
    RUN_TEST(test_look_light);
    RUN_TEST(test_look_lock);
    RUN_TEST(test_look_media_play_pause);
    RUN_TEST(test_look_null_args_safe);
    RUN_TEST(test_sensor_format_numbers);
    RUN_TEST(test_sensor_format_negative);
    RUN_TEST(test_sensor_format_non_numeric);
    RUN_TEST(test_press_none_and_sensor);
    RUN_TEST(test_press_light_toggles);
    RUN_TEST(test_press_media);
    RUN_TEST(test_press_lock_when_unlocked_locks_at_once);
    RUN_TEST(test_press_lock_other_states_do_nothing);
    RUN_TEST(test_unlock_needs_two_presses);
    RUN_TEST(test_unlock_late_second_press_restarts_confirm);
    RUN_TEST(test_unlock_expiry_helper);
    RUN_TEST(test_unlock_clock_wraparound);
    RUN_TEST(test_needs_state);
    return UNITY_END();
}
