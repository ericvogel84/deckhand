// T-026a acceptance tests: what each key shows in the docs/design look (key_view_face), key_face additions,
// sd_draw_face. Entity IDs are made up.
#include <string.h>
#include <unity.h>
#include "deck_draw.h"
#include "key_face.h"
#include "key_view.h"

static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_action_t act;

void setUp(void) { memset(&def, 0, sizeof def); memset(&rt, 0, sizeof rt); }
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
static void at(uint32_t now) { key_view_face(&def, &rt, now, &lk); }
static void expect(key_face_kind_t kind, key_role_t role, int icon, bool active, bool unavailable, bool accent,
                   const char *label) {
    TEST_ASSERT_EQUAL_INT(kind, lk.kind);
    TEST_ASSERT_EQUAL_INT(role, lk.role);
    TEST_ASSERT_EQUAL_INT(icon, lk.icon);
    TEST_ASSERT_EQUAL(active, lk.active);
    TEST_ASSERT_EQUAL(unavailable, lk.unavailable);
    TEST_ASSERT_EQUAL(accent, lk.accent);
    TEST_ASSERT_EQUAL_STRING(label, lk.label);
}

/* ---------- sensors ---------- */

static void test_sensor_power_in_kw(void) {
    mk(KEY_SENSOR, "sensor.pv_power", "PV");
    state("4200", "W");
    at(1000);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_VALUE, lk.kind);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_ENERGY, lk.role);
    TEST_ASSERT_EQUAL_STRING("4.2", lk.value);
    TEST_ASSERT_EQUAL_STRING("kW", lk.unit);                    /* T-028: unit on the number */
    TEST_ASSERT_EQUAL_STRING("PV", lk.label);
    TEST_ASSERT_FALSE(lk.unavailable);
}

static void test_sensor_number_rules_match_old_look(void) {
    mk(KEY_SENSOR, "sensor.pv_today", "DAY");
    state("18.62", "kWh");
    at(0);
    TEST_ASSERT_EQUAL_STRING("18.6", lk.value);
    TEST_ASSERT_EQUAL_STRING("kWh", lk.unit);
    TEST_ASSERT_EQUAL_STRING("DAY", lk.label);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_ENERGY, lk.role);
    state("640", "W");
    at(0);
    TEST_ASSERT_EQUAL_STRING("640", lk.value);
    TEST_ASSERT_EQUAL_STRING("W", lk.unit);
    TEST_ASSERT_EQUAL_STRING("DAY", lk.label);
    state("-3", "W");
    at(0);
    TEST_ASSERT_EQUAL_STRING("-3.0", lk.value);
}

static void test_sensor_other_unit_is_neutral(void) {
    mk(KEY_SENSOR, "sensor.den_temp", "DEN");
    state("21.46", "\xC2\xB0" "C");
    at(0);
    TEST_ASSERT_EQUAL_INT(KEY_ROLE_NEUTRAL, lk.role);
    TEST_ASSERT_EQUAL_STRING("21.5", lk.value);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB0" "C", lk.unit);
    TEST_ASSERT_EQUAL_STRING("DEN", lk.label);
    state("55", "");
    at(0);
    TEST_ASSERT_EQUAL_STRING("", lk.unit);
    TEST_ASSERT_EQUAL_STRING("DEN", lk.label);                 /* no unit: just the title */
}

static void test_sensor_long_label_keeps_unit_on_number(void) {
    mk(KEY_SENSOR, "sensor.pv_power", "SOLAR POWER");
    state("4200", "W");
    at(0);
    TEST_ASSERT_EQUAL_STRING("SOLAR POWER", lk.label);
    TEST_ASSERT_EQUAL_STRING("4.2", lk.value);
    TEST_ASSERT_EQUAL_STRING("kW", lk.unit);
}

/* T-028: number + unit too wide even at the smallest size: the unit goes back to the label (old rule). */
static void test_sensor_wide_number_moves_unit_to_label(void) {
    mk(KEY_SENSOR, "sensor.pv_total", "DAY");
    state("1234.4", "kWh");
    at(0);
    TEST_ASSERT_EQUAL_STRING("1234", lk.value);
    TEST_ASSERT_EQUAL_STRING("", lk.unit);
    TEST_ASSERT_EQUAL_STRING("kWh DAY", lk.label);
    mk(KEY_SENSOR, "sensor.pv_total", "SOLAR POWER");          /* label too long for the unit too */
    at(0);
    TEST_ASSERT_EQUAL_STRING("", lk.unit);
    TEST_ASSERT_EQUAL_STRING("SOLAR POWER", lk.label);
    mk(KEY_SENSOR, "sensor.pv_total", "DAY");                  /* the same number with a narrow unit fits */
    state("1234.4", "W");
    at(0);
    TEST_ASSERT_EQUAL_STRING("1.2", lk.value);
    TEST_ASSERT_EQUAL_STRING("kW", lk.unit);
    TEST_ASSERT_EQUAL_STRING("DAY", lk.label);
}

static void test_sensor_unavailable_and_waiting(void) {
    mk(KEY_SENSOR, "sensor.pv_power", "PV");
    at(0);                                                      /* no state yet */
    expect(KEY_FACE_VALUE, KEY_ROLE_ENERGY, lk.icon, false, true, false, "PV");
    TEST_ASSERT_EQUAL_STRING("", lk.value);
    state("unavailable", "W");
    at(0);
    TEST_ASSERT_TRUE(lk.unavailable);
    TEST_ASSERT_EQUAL_STRING("", lk.value);
    TEST_ASSERT_EQUAL_STRING("", lk.unit);
    state("unknown", "W");
    at(0);
    TEST_ASSERT_TRUE(lk.unavailable);
    TEST_ASSERT_EQUAL_STRING("", lk.unit);
}

static void test_sensor_text_state(void) {
    mk(KEY_SENSOR, "sensor.washer", "WASHER");
    state("running", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_NEUTRAL, KEY_FACE_NO_ICON, false, false, false, "WASHER\nRUNNING");
}

static void test_sensor_never_flashes(void) {
    mk(KEY_SENSOR, "sensor.pv_power", "PV");
    state("4200", "W");
    key_view_press(&def, &rt, 1000, &act);
    at(1000);
    TEST_ASSERT_FALSE(lk.active);
}

/* ---------- lights ---------- */

static void test_light_on_off(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("on", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, true, false, false, "PORCH");
    state("off", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, false, false, false, "PORCH");
    TEST_ASSERT_EQUAL_STRING("", lk.unit);                      /* units are for sensor values only */
}

static void test_light_unavailable_cases(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, false, true, false, "PORCH");
    state("unavailable", "");
    at(0);
    TEST_ASSERT_TRUE(lk.unavailable);
    state("weird", "");
    at(0);
    TEST_ASSERT_TRUE(lk.unavailable);
}

static void test_light_default_title(void) {
    mk(KEY_LIGHT, "light.porch", "");
    state("on", "");
    at(0);
    TEST_ASSERT_EQUAL_STRING("PORCH", lk.label);
}

static void test_light_flash_then_pending_then_confirmed(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("off", "");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 1000, &act));
    at(1000);                                                   /* flash */
    TEST_ASSERT_TRUE(lk.active);
    at(1000 + KEY_FLASH_MS);                                    /* pending */
    expect(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, false, false, true, "ON");
    state("on", "");
    at(1600);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, true, false, false, "PORCH");
}

static void test_light_pending_off_word(void) {
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("on", "");
    key_view_press(&def, &rt, 1000, &act);
    at(1500);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_LIGHT, KEY_ICON_LIGHTBULB, false, false, true, "OFF");
}

/* ---------- locks ---------- */

static void test_lock_locked_unlocked(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("locked", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK, false, false, false, "FRONT");
    state("unlocked", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK_OPEN, true, false, false, "FRONT");
}

static void test_lock_confirm_then_pending(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("locked", "");
    TEST_ASSERT_EQUAL_INT(0, key_view_press(&def, &rt, 1000, &act));
    at(1200);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK_OPEN, true, false, false, "UNLOCK?");
    TEST_ASSERT_EQUAL_INT(1, key_view_press(&def, &rt, 2000, &act));
    at(2500);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK, false, false, true, "UNLOCKING");
}

static void test_lock_pending_survives_locking_state(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("unlocked", "");
    key_view_press(&def, &rt, 1000, &act);
    at(1500);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK, false, false, true, "LOCKING");
    state("locking", "");
    at(5000);
    TEST_ASSERT_EQUAL_STRING("LOCKING", lk.label);
}

static void test_lock_other_states(void) {
    mk(KEY_LOCK, "lock.front", "FRONT");
    state("jammed", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK, true, false, false, "JAMMED");   /* T-054: filled */
    state("unavailable", "");
    at(0);
    expect(KEY_FACE_TOGGLE, KEY_ROLE_ALERT, KEY_ICON_LOCK, false, true, false, "FRONT");
    memset(&rt, 0, sizeof rt);
    at(0);
    TEST_ASSERT_TRUE(lk.unavailable);
}

/* ---------- media ---------- */

static void test_media_transport(void) {
    const key_kind_t kinds[] = {KEY_MEDIA_PREV, KEY_MEDIA_NEXT, KEY_MEDIA_VOL_DOWN, KEY_MEDIA_VOL_UP};
    const int icons[] = {KEY_ICON_SKIP_PREVIOUS, KEY_ICON_SKIP_NEXT, KEY_ICON_VOLUME_DOWN, KEY_ICON_VOLUME_UP};
    for (int i = 0; i < 4; i++) {
        setUp();
        mk(kinds[i], "media_player.den", "");
        at(0);
        TEST_ASSERT_EQUAL_INT(KEY_FACE_ACTION, lk.kind);
        TEST_ASSERT_EQUAL_INT(KEY_ROLE_MEDIA, lk.role);
        TEST_ASSERT_EQUAL_INT(icons[i], lk.icon);
        TEST_ASSERT_TRUE(lk.icon_only);
        TEST_ASSERT_FALSE(lk.active);
        key_view_press(&def, &rt, 1000, &act);
        at(1000);
        TEST_ASSERT_TRUE(lk.active);                            /* flash */
        at(1000 + KEY_FLASH_MS);
        TEST_ASSERT_FALSE(lk.active);
    }
}

static void test_media_play_pause(void) {
    mk(KEY_MEDIA_PLAY_PAUSE, "media_player.den", "SONOS");
    state("playing", "");
    at(0);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_TOGGLE, lk.kind);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_PAUSE, lk.icon);
    TEST_ASSERT_TRUE(lk.icon_only);
    TEST_ASSERT_TRUE(lk.active);
    TEST_ASSERT_EQUAL_STRING("SONOS", lk.label);
    state("paused", "");
    at(0);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_PLAY, lk.icon);
    TEST_ASSERT_FALSE(lk.active);
    state("unavailable", "");
    at(0);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_PLAY, lk.icon);
    TEST_ASSERT_TRUE(lk.unavailable);
}

/* ---------- empty, NULLs, plain data ---------- */

static void test_none_is_empty(void) {
    at(0);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_EMPTY, lk.kind);
}

static void test_null_args_and_zeroing(void) {
    memset(&lk, 0x5A, sizeof lk);
    key_view_face(NULL, &rt, 0, &lk);
    key_view_face(&def, NULL, 0, &lk);
    key_view_face(&def, &rt, 0, NULL);
    TEST_ASSERT_EQUAL_HEX8(0x5A, ((uint8_t *)&lk)[0]);
    mk(KEY_LIGHT, "light.porch", "PORCH");
    state("on", "");
    key_face_look_t a, b;
    memset(&a, 0x11, sizeof a);
    memset(&b, 0x77, sizeof b);
    key_view_face(&def, &rt, 0, &a);
    key_view_face(&def, &rt, 0, &b);
    TEST_ASSERT_EQUAL_MEMORY(&a, &b, sizeof a);                 /* zeroed first: comparable with memcmp */
}

static void test_face_from_look(void) {
    mk(KEY_SENSOR, "sensor.pv_power", "PV");
    at(0);                                                      /* unavailable: value "" */
    key_face_t f;
    key_face_from_look(&lk, &f);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_VALUE, f.kind);
    TEST_ASSERT_TRUE(f.unavailable);
    TEST_ASSERT_NULL(f.value);
    TEST_ASSERT_NULL(f.unit);
    TEST_ASSERT_EQUAL_STRING("PV", f.label);
    state("4200", "W");
    at(0);
    key_face_from_look(&lk, &f);
    TEST_ASSERT_EQUAL_STRING("4.2", f.value);
    TEST_ASSERT_EQUAL_STRING("kW", f.unit);
    TEST_ASSERT_TRUE(f.unit == lk.unit);                        /* points into the look */
    state("55", "");
    at(0);
    key_face_from_look(&lk, &f);
    TEST_ASSERT_NULL(f.unit);
    mk(KEY_MEDIA_NEXT, "media_player.den", "");
    def.label[0] = '\0';
    at(0);
    key_face_from_look(&lk, &f);
    TEST_ASSERT_TRUE(f.icon_only);
    TEST_ASSERT_EQUAL_INT(KEY_ICON_SKIP_NEXT, f.icon);
}

/* ---------- key_face additions ---------- */

static key_image_t img, img2;

static void test_face_empty_is_ground_only(void) {
    const key_theme_t *t = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_EMPTY;
    f.icon = KEY_ICON_LOCK;
    f.label = "X";
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, t, &f));
    for (int y = 0; y < 72; y++)
        for (int x = 0; x < 72; x++) {
            rgb_t c = key_image_get(&img, x, y);
            TEST_ASSERT_TRUE(c.r == t->ground.r && c.g == t->ground.g && c.b == t->ground.b);
        }
}

static void test_face_accent_icon(void) {
    const key_theme_t *t = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_TOGGLE;
    f.role = KEY_ROLE_LIGHT;
    f.icon = KEY_ICON_LIGHTBULB;
    f.label = "ON";
    f.accent = true;
    key_face_render(&img, t, &f);
    const uint8_t *m = key_icon_mask(KEY_ICON_LIGHTBULB, 36);
    int full = 0;
    for (int i = 0; i < 36 * 36; i++)
        if (m[i] == 255) {
            rgb_t c = key_image_get(&img, 18 + i % 36, 8 + i / 36);
            TEST_ASSERT_TRUE(c.r == t->role[KEY_ROLE_LIGHT].r && c.g == t->role[KEY_ROLE_LIGHT].g &&
                             c.b == t->role[KEY_ROLE_LIGHT].b);
            full++;
        }
    TEST_ASSERT_TRUE(full > 20);
    /* label stays ink */
    int ink = 0;
    for (int y = 46; y < 72; y++)
        for (int x = 0; x < 72; x++) {
            rgb_t c = key_image_get(&img, x, y);
            ink += c.r == t->ink.r && c.g == t->ink.g && c.b == t->ink.b;
        }
    TEST_ASSERT_TRUE(ink > 5);
    /* accent does nothing when active or unavailable */
    f.active = true;
    key_face_render(&img, t, &f);
    f.accent = false;
    key_face_render(&img2, t, &f);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
    f.active = false;
    f.unavailable = true;
    f.accent = true;
    key_face_render(&img, t, &f);
    f.accent = false;
    key_face_render(&img2, t, &f);
    TEST_ASSERT_EQUAL_MEMORY(img2.px, img.px, sizeof img.px);
}

static void test_label_fits(void) {
    TEST_ASSERT_TRUE(key_face_label_fits(NULL));
    TEST_ASSERT_TRUE(key_face_label_fits(""));
    TEST_ASSERT_TRUE(key_face_label_fits("KITCHEN"));
    TEST_ASSERT_TRUE(key_face_label_fits("kW PV"));
    TEST_ASSERT_TRUE(key_face_label_fits("ENTRANCE"));          /* T-029: fits at 9 px */
    TEST_ASSERT_TRUE(key_face_label_fits("DEN DOOR"));
    TEST_ASSERT_FALSE(key_face_label_fits("BACK DOOR"));        /* 61 px even at 9 px */
    TEST_ASSERT_FALSE(key_face_label_fits("kW SOLAR POWER"));
}

/* ---------- sd_draw_face ---------- */

static int writes;
static uint8_t first_packet[SD_IMAGE_REPORT_SIZE];
static int count_write(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx;
    if (writes == 0) memcpy(first_packet, data, len);
    writes++;
    return len == SD_IMAGE_REPORT_SIZE ? 0 : 1;
}
static int fail_write(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx; (void)data; (void)len;
    writes++;
    return 1;
}

static sd_draw_buf_t buf;

static void test_draw_face(void) {
    const key_theme_t *t = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_TOGGLE;
    f.role = KEY_ROLE_LIGHT;
    f.icon = KEY_ICON_LIGHTBULB;
    f.label = "PORCH";
    f.active = true;
    writes = 0;
    TEST_ASSERT_EQUAL_INT(0, sd_draw_face(&buf, 4, t, &f, count_write, NULL));
    TEST_ASSERT_TRUE(writes >= 1);
    /* the image sent is the rendered face rotated by 180 degrees */
    key_face_render(&img, t, &f);
    for (int y = 0; y < 72; y++)
        for (int x = 0; x < 72; x++) {
            rgb_t a = key_image_get(&img, x, y), b = key_image_get(&buf.image, 71 - x, 71 - y);
            TEST_ASSERT_TRUE(a.r == b.r && a.g == b.g && a.b == b.b);
        }
    TEST_ASSERT_EQUAL_HEX8(0x02, first_packet[0]);
    TEST_ASSERT_EQUAL_HEX8(0x07, first_packet[1]);
    TEST_ASSERT_EQUAL_HEX8(4, first_packet[2]);
}

static void test_draw_face_errors(void) {
    const key_theme_t *t = key_theme(KEY_THEME_NORTH_WOODS);
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_TOGGLE;
    writes = 0;
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_face(NULL, 0, t, &f, count_write, NULL));
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_face(&buf, 15, t, &f, count_write, NULL));
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_face(&buf, 0, NULL, &f, count_write, NULL));
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_face(&buf, 0, t, NULL, count_write, NULL));
    TEST_ASSERT_EQUAL_INT(-1, sd_draw_face(&buf, 0, t, &f, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(0, writes);
    TEST_ASSERT_EQUAL_INT(-3, sd_draw_face(&buf, 0, t, &f, fail_write, NULL));
    TEST_ASSERT_EQUAL_INT(1, writes);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_sensor_power_in_kw);
    RUN_TEST(test_sensor_number_rules_match_old_look);
    RUN_TEST(test_sensor_other_unit_is_neutral);
    RUN_TEST(test_sensor_long_label_keeps_unit_on_number);
    RUN_TEST(test_sensor_wide_number_moves_unit_to_label);
    RUN_TEST(test_sensor_unavailable_and_waiting);
    RUN_TEST(test_sensor_text_state);
    RUN_TEST(test_sensor_never_flashes);
    RUN_TEST(test_light_on_off);
    RUN_TEST(test_light_unavailable_cases);
    RUN_TEST(test_light_default_title);
    RUN_TEST(test_light_flash_then_pending_then_confirmed);
    RUN_TEST(test_light_pending_off_word);
    RUN_TEST(test_lock_locked_unlocked);
    RUN_TEST(test_lock_confirm_then_pending);
    RUN_TEST(test_lock_pending_survives_locking_state);
    RUN_TEST(test_lock_other_states);
    RUN_TEST(test_media_transport);
    RUN_TEST(test_media_play_pause);
    RUN_TEST(test_none_is_empty);
    RUN_TEST(test_null_args_and_zeroing);
    RUN_TEST(test_face_from_look);
    RUN_TEST(test_face_empty_is_ground_only);
    RUN_TEST(test_face_accent_icon);
    RUN_TEST(test_label_fits);
    RUN_TEST(test_draw_face);
    RUN_TEST(test_draw_face_errors);
    return UNITY_END();
}
