// T-047 acceptance tests: the "thermostat" key (climate.* entity) on the main page, and the climate state the
// thermostat page needs (ha_parse_climate). Entity IDs are made up; the JSON is in the shape the owner's HA returns.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "ha_api.h"
#include "ha_ws.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_view.h"
#include "web_api.h"

static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_action_t act;

static const char *HEAT_JSON =
    "{\"entity_id\":\"climate.hall\",\"state\":\"heat\",\"attributes\":{\"current_humidity\":44,"
    "\"current_temperature\":68,\"fan_mode\":\"Auto low\",\"fan_modes\":[\"Auto low\",\"Low\",\"Circulation\"],"
    "\"fan_state\":\"Idle / off\",\"friendly_name\":\"Thermostat\",\"hvac_action\":\"idle\","
    "\"hvac_modes\":[\"off\",\"heat\",\"cool\",\"heat_cool\"],\"max_temp\":122.0,\"min_temp\":32.0,"
    "\"preset_mode\":\"none\",\"preset_modes\":[\"none\",\"Energy heat\",\"Energy cool\"],\"supported_features\":411,"
    "\"target_temp_high\":null,\"target_temp_low\":null,\"temperature\":68,\"temperature_unit\":\"\\u00b0F\"}}";

static ha_state_t *lookup_hall(void *ctx, const char *id) {
    return strcmp(id, "climate.hall") == 0 ? (ha_state_t *)ctx : NULL;
}

void setUp(void) {
    memset(&def, 0, sizeof def);
    memset(&rt, 0, sizeof rt);
    memset(&act, 0, sizeof act);
    def.kind = KEY_THERMOSTAT;
    strcpy(def.entity_id, "climate.hall");
}
void tearDown(void) {}

/* ---- kind ---- */

static void test_kind(void) {
    TEST_ASSERT_EQUAL_INT(KEY_THERMOSTAT, key_kind_from_name("thermostat"));
    TEST_ASSERT_EQUAL_STRING("thermostat", key_kind_name(KEY_THERMOSTAT));
    TEST_ASSERT_TRUE(KEY_THERMOSTAT > KEY_WEATHER);
    TEST_ASSERT_TRUE(key_kind_allows_entity(KEY_THERMOSTAT, "climate.hall"));
    TEST_ASSERT_FALSE(key_kind_allows_entity(KEY_THERMOSTAT, "sensor.hall"));
    TEST_ASSERT_NOT_NULL(strstr(web_entity_template_body(), "'climate'"));
    TEST_ASSERT_TRUE(key_view_needs_state(&def));
}

static void test_press_opens_the_page(void) {
    rt.have_state = true;
    strcpy(rt.state.state, "heat");
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_PAGE, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_TRUE(rt.flash_active);
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, &rt.state, false, &act));   /* web Try: nothing */
}

/* ---- main-page state: current temperature and what it is doing ---- */

static void test_state_fields(void) {
    ha_state_t s;
    TEST_ASSERT_EQUAL_INT(0, ha_parse_state(HEAT_JSON, strlen(HEAT_JSON), &s));
    TEST_ASSERT_EQUAL_STRING("heat", s.state);
    TEST_ASSERT_EQUAL_STRING("68", s.temperature);                 /* target (T-044 field) */
    TEST_ASSERT_EQUAL_STRING("68", s.current_temperature);
    TEST_ASSERT_EQUAL_STRING("idle", s.action);
    const char *ev = "{\"id\":7,\"type\":\"event\",\"event\":{\"c\":{\"climate.hall\":{\"+\":{\"a\":"
                     "{\"current_temperature\":67.6,\"hvac_action\":\"heating\"}}}}}}";
    /* WebSocket changes follow the same rules as temperature (T-044). */
    TEST_ASSERT_EQUAL_INT(1, ha_ws_apply_event(ev, strlen(ev), lookup_hall, &s));
    TEST_ASSERT_EQUAL_STRING("68", s.current_temperature);          /* 67.6 rounds to 68 */
    TEST_ASSERT_EQUAL_STRING("heating", s.action);
}

/* ---- main-page face ---- */

static void st(const char *mode, const char *target, const char *current, const char *action) {
    rt.have_state = true;
    strcpy(rt.state.state, mode);
    strcpy(rt.state.temperature, target);
    strcpy(rt.state.current_temperature, current);
    strcpy(rt.state.action, action);
    key_view_face(&def, &rt, 0, &lk);
}
static void expect(key_role_t role, int icon, const char *value, const char *label) {
    TEST_ASSERT_EQUAL_INT(KEY_FACE_WEATHER, lk.kind);              /* same layout: small icon, value, label */
    TEST_ASSERT_EQUAL_INT(role, lk.role);
    TEST_ASSERT_EQUAL_INT(icon, lk.icon);
    TEST_ASSERT_EQUAL_STRING(value, lk.value);
    TEST_ASSERT_EQUAL_STRING(label, lk.label);
    TEST_ASSERT_TRUE(key_face_label_fits(lk.label));
}

static void test_faces(void) {
    st("heat", "68", "67", "idle");
    expect(KEY_ROLE_LIGHT, KEY_ICON_HEAT, "67\xC2\xB0", "HEAT 68\xC2\xB0");
    st("heat", "70", "67", "heating");
    expect(KEY_ROLE_LIGHT, KEY_ICON_HEAT, "67\xC2\xB0", "HEATING");
    st("cool", "74", "76", "cooling");
    expect(KEY_ROLE_MEDIA, KEY_ICON_COOL, "76\xC2\xB0", "COOLING");
    st("cool", "74", "73", "idle");
    expect(KEY_ROLE_MEDIA, KEY_ICON_COOL, "73\xC2\xB0", "COOL 74\xC2\xB0");
    st("heat_cool", "", "70", "idle");
    expect(KEY_ROLE_ENERGY, KEY_ICON_AUTO, "70\xC2\xB0", "AUTO");
    st("off", "", "70", "off");
    expect(KEY_ROLE_NEUTRAL, KEY_ICON_POWER, "70\xC2\xB0", "OFF");
    st("dry", "", "", "");
    expect(KEY_ROLE_NEUTRAL, KEY_ICON_THERMOSTAT, "", "DRY");
    rt.have_state = false;
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_TRUE(lk.unavailable);
}

/* ---- the full climate state for the page ---- */

static void test_parse_climate(void) {
    ha_climate_t c;
    TEST_ASSERT_EQUAL_INT(0, ha_parse_climate(HEAT_JSON, strlen(HEAT_JSON), &c));
    TEST_ASSERT_EQUAL_STRING("heat", c.mode);
    TEST_ASSERT_EQUAL_STRING("idle", c.action);
    TEST_ASSERT_TRUE(c.has_current);
    TEST_ASSERT_EQUAL_INT(680, c.current_x10);                     /* tenths of a degree */
    TEST_ASSERT_EQUAL_INT(44, c.humidity);
    TEST_ASSERT_TRUE(c.has_target);
    TEST_ASSERT_EQUAL_INT(680, c.target_x10);
    TEST_ASSERT_FALSE(c.has_low);
    TEST_ASSERT_FALSE(c.has_high);
    TEST_ASSERT_EQUAL_INT(320, c.min_x10);
    TEST_ASSERT_EQUAL_INT(1220, c.max_x10);
    TEST_ASSERT_EQUAL_INT(10, c.step_x10);                         /* no target_temp_step, Fahrenheit: 1 */
    TEST_ASSERT_TRUE(c.fahrenheit);
    TEST_ASSERT_EQUAL_UINT8(4, c.mode_count);
    TEST_ASSERT_EQUAL_STRING("heat_cool", c.modes[3]);
    TEST_ASSERT_EQUAL_UINT8(3, c.fan_count);
    TEST_ASSERT_EQUAL_STRING("Circulation", c.fan_modes[2]);
    TEST_ASSERT_EQUAL_STRING("Auto low", c.fan_mode);
    TEST_ASSERT_EQUAL_UINT8(3, c.preset_count);
    TEST_ASSERT_EQUAL_STRING("Energy heat", c.presets[1]);
    TEST_ASSERT_EQUAL_STRING("none", c.preset);
}

static void test_parse_climate_auto_celsius_and_limits(void) {
    const char *j = "{\"state\":\"heat_cool\",\"attributes\":{\"current_temperature\":21.4,\"target_temp_low\":19.5,"
                    "\"target_temp_high\":24,\"temperature\":null,\"temperature_unit\":\"\\u00b0C\","
                    "\"hvac_modes\":[\"off\",\"heat\",\"cool\",\"heat_cool\",\"dry\",\"fan_only\",\"auto\",\"x\"],"
                    "\"fan_modes\":[\"a-very-long-fan-mode-name-that-does-not-fit\",\"low\"]}}";
    ha_climate_t c;
    TEST_ASSERT_EQUAL_INT(0, ha_parse_climate(j, strlen(j), &c));
    TEST_ASSERT_EQUAL_INT(214, c.current_x10);
    TEST_ASSERT_FALSE(c.has_target);
    TEST_ASSERT_TRUE(c.has_low && c.has_high);
    TEST_ASSERT_EQUAL_INT(195, c.low_x10);
    TEST_ASSERT_EQUAL_INT(240, c.high_x10);
    TEST_ASSERT_FALSE(c.fahrenheit);
    TEST_ASSERT_EQUAL_INT(5, c.step_x10);                          /* Celsius default: 0.5 */
    TEST_ASSERT_EQUAL_UINT8(CLIMATE_LIST_MAX, c.mode_count);       /* extra modes dropped */
    TEST_ASSERT_EQUAL_UINT8(1, c.fan_count);                       /* names that do not fit are dropped */
    TEST_ASSERT_EQUAL_STRING("low", c.fan_modes[0]);
    TEST_ASSERT_FALSE(c.has_humidity);
    TEST_ASSERT_EQUAL_INT(70, c.min_x10);                          /* HA defaults when missing: 7..35 C */
    TEST_ASSERT_EQUAL_INT(350, c.max_x10);
    const char *s = "{\"state\":\"cool\",\"attributes\":{\"target_temp_step\":0.5,\"temperature\":74,"
                    "\"temperature_unit\":\"\\u00b0F\"}}";
    TEST_ASSERT_EQUAL_INT(0, ha_parse_climate(s, strlen(s), &c));
    TEST_ASSERT_EQUAL_INT(5, c.step_x10);
    TEST_ASSERT_EQUAL_INT(450, c.min_x10);                         /* HA defaults: 45..95 F */
    TEST_ASSERT_EQUAL_INT(950, c.max_x10);
    TEST_ASSERT_EQUAL_INT(-1, ha_parse_climate("{\"attributes\":{}}", 17, &c));
    TEST_ASSERT_EQUAL_INT(-1, ha_parse_climate(NULL, 0, &c));
    TEST_ASSERT_TRUE(sizeof(ha_climate_t) <= 512);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_kind);
    RUN_TEST(test_press_opens_the_page);
    RUN_TEST(test_state_fields);
    RUN_TEST(test_faces);
    RUN_TEST(test_parse_climate);
    RUN_TEST(test_parse_climate_auto_celsius_and_limits);
    return UNITY_END();
}
