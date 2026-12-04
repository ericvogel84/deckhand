// T-045 acceptance tests: tapping a weather key shows the next 12 hours as a small chart (temperature line,
// rain bars, high / low), for 10 seconds. The forecast comes from HA's weather.get_forecasts (hourly) response,
// parsed as a stream. Fixture data is synthetic, in the shape met.no returns through Home Assistant.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "deck_config.h"
#include "forecast.h"
#include "key_assets.h"
#include "key_face.h"
#include "key_image.h"
#include "key_view.h"

static char body[16384];
static forecast_t fc;

/* {"changed_states":[],"service_response":{"weather.home":{"forecast":[ n hourly entries ]}}} */
static size_t make_body(int n, int t0, int step, double rain_every_third, bool chance) {
    size_t len = (size_t)snprintf(body, sizeof body,
                                  "{\"changed_states\":[],\"service_response\":{\"weather.home\":{\"forecast\":[");
    for (int i = 0; i < n; i++) {
        double rain = (i % 3 == 2) ? rain_every_third : 0;
        len += (size_t)snprintf(body + len, sizeof body - len,
                                "%s{\"condition\":\"rainy\",\"datetime\":\"2026-12-04T%02d:00:00+00:00\","
                                "\"wind_bearing\":65.3,\"cloud_coverage\":100,\"uv_index\":0,\"temperature\":%d,"
                                "\"wind_speed\":10.94,\"precipitation\":%.2f,\"humidity\":70",
                                i ? "," : "", i % 24, t0 + i * step, rain);
        if (chance) len += (size_t)snprintf(body + len, sizeof body - len, ",\"precipitation_probability\":%d", i * 5);
        len += (size_t)snprintf(body + len, sizeof body - len, "}");
    }
    len += (size_t)snprintf(body + len, sizeof body - len, "]}}}");
    return len;
}

static int parse_in_chunks(const char *data, size_t len, size_t chunk) {
    forecast_parser_t p;
    forecast_parse_begin(&p, &fc);
    for (size_t at = 0; at < len; at += chunk) forecast_parse_feed(&p, data + at, len - at < chunk ? len - at : chunk);
    return forecast_parse_finish(&p);
}

void setUp(void) { memset(&fc, 0xA5, sizeof fc); }
void tearDown(void) {}

/* ---- parser ---- */

static void test_parser_is_small(void) {
    TEST_ASSERT_EQUAL_INT(12, FORECAST_HOURS);
    TEST_ASSERT_TRUE(sizeof(forecast_parser_t) <= 256);
    TEST_ASSERT_TRUE(sizeof(forecast_t) <= 96);
}

static void test_parse_first_12_hours(void) {
    size_t len = make_body(48, 40, 1, 0.02, false);
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(body, len, len));
    TEST_ASSERT_EQUAL_UINT8(12, fc.count);
    for (int i = 0; i < 12; i++) {
        TEST_ASSERT_EQUAL_INT16(40 + i, fc.temp[i]);
        TEST_ASSERT_EQUAL_UINT16(i % 3 == 2 ? 2 : 0, fc.rain_amount[i]);   /* hundredths: 0.02 -> 2 */
    }
    TEST_ASSERT_FALSE(fc.has_chance);
}

static void test_parse_byte_by_byte_and_odd_chunks(void) {
    size_t len = make_body(20, 50, -2, 0.13, true);
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(body, len, 1));
    TEST_ASSERT_EQUAL_UINT8(12, fc.count);
    TEST_ASSERT_EQUAL_INT16(50, fc.temp[0]);
    TEST_ASSERT_EQUAL_INT16(28, fc.temp[11]);
    TEST_ASSERT_EQUAL_UINT16(13, fc.rain_amount[2]);
    TEST_ASSERT_TRUE(fc.has_chance);
    TEST_ASSERT_EQUAL_UINT8(55, fc.rain_chance[11]);
    forecast_t first = fc;
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(body, len, 7));
    TEST_ASSERT_EQUAL_MEMORY(first.temp, fc.temp, sizeof fc.temp);
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(body, len, 1000));
    TEST_ASSERT_EQUAL_MEMORY(first.rain_chance, fc.rain_chance, sizeof fc.rain_chance);
}

static void test_parse_rounding_and_fewer_hours(void) {
    const char *j = "{\"service_response\":{\"weather.home\":{\"forecast\":["
                    "{\"datetime\":\"a\",\"temperature\":-3.6,\"precipitation\":0.125},"
                    "{\"datetime\":\"b\",\"temperature\":21.5,\"precipitation\":1.6e0},"
                    "{\"datetime\":\"c\",\"temperature\":7}]}}}";
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(j, strlen(j), 5));
    TEST_ASSERT_EQUAL_UINT8(3, fc.count);
    TEST_ASSERT_EQUAL_INT16(-4, fc.temp[0]);
    TEST_ASSERT_EQUAL_INT16(22, fc.temp[1]);
    TEST_ASSERT_EQUAL_UINT16(13, fc.rain_amount[0]);
    TEST_ASSERT_EQUAL_UINT16(160, fc.rain_amount[1]);
    TEST_ASSERT_EQUAL_UINT16(0, fc.rain_amount[2]);                  /* missing: no rain */
    TEST_ASSERT_FALSE(fc.has_chance);                                 /* not every entry had a chance */
}

static void test_parse_ignores_lookalikes(void) {
    /* Keys inside strings, nested objects and other arrays must not be taken for forecast values. */
    const char *j = "{\"changed_states\":[{\"temperature\":99}],\"service_response\":{\"weather.home\":{"
                    "\"note\":\"\\\"forecast\\\":[{\\\"temperature\\\": 77}]\",\"forecast\":["
                    "{\"condition\":\"temperature\",\"datetime\":\"x\",\"temperature\":10,"
                    "\"extra\":{\"temperature\":88,\"list\":[1,2,{\"precipitation\":9}]},\"precipitation\":0},"
                    "{\"datetime\":\"y\",\"temperature\":11}]}}}";
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(j, strlen(j), 3));
    TEST_ASSERT_EQUAL_UINT8(2, fc.count);
    TEST_ASSERT_EQUAL_INT16(10, fc.temp[0]);
    TEST_ASSERT_EQUAL_INT16(11, fc.temp[1]);
    TEST_ASSERT_EQUAL_UINT16(0, fc.rain_amount[0]);
}

static void test_parse_failures(void) {
    const char *err = "{\"message\":\"Service weather.get_forecasts not found.\"}";
    TEST_ASSERT_EQUAL_INT(-1, parse_in_chunks(err, strlen(err), 10));
    TEST_ASSERT_EQUAL_UINT8(0, fc.count);
    const char *empty = "{\"service_response\":{\"weather.home\":{\"forecast\":[]}}}";
    TEST_ASSERT_EQUAL_INT(-1, parse_in_chunks(empty, strlen(empty), 10));
    size_t len = make_body(5, 40, 1, 0, false);
    size_t cut = (size_t)(strstr(body, "T03:00") - body);              /* stops inside the 4th entry */
    TEST_ASSERT_EQUAL_INT(0, parse_in_chunks(body, cut, 64));
    TEST_ASSERT_EQUAL_UINT8(3, fc.count);                              /* only whole entries */
    (void)len;
    const char *no_temp = "{\"forecast\":[{\"datetime\":\"x\",\"precipitation\":1}]}";
    TEST_ASSERT_EQUAL_INT(-1, parse_in_chunks(no_temp, strlen(no_temp), 4));   /* entries need a temperature */
    forecast_parser_t p;
    forecast_parse_begin(&p, &fc);
    forecast_parse_feed(&p, NULL, 5);                                  /* NULL-safe */
    forecast_parse_feed(NULL, "x", 1);
    TEST_ASSERT_EQUAL_INT(-1, forecast_parse_finish(&p));
    TEST_ASSERT_EQUAL_INT(-1, forecast_parse_finish(NULL));
}

/* ---- key behaviour ---- */

static key_def_t def;
static key_runtime_t rt;
static key_face_look_t lk;
static key_action_t act;

static void weather_key(void) {
    memset(&def, 0, sizeof def);
    memset(&rt, 0, sizeof rt);
    def.kind = KEY_WEATHER;
    strcpy(def.entity_id, "weather.home");
    rt.have_state = true;
    strcpy(rt.state.state, "cloudy");
    strcpy(rt.state.temperature, "44");
}
static void sample(forecast_t *f, int n) {
    memset(f, 0, sizeof *f);
    f->count = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        f->temp[i] = (int16_t)(44 + (i > 5 ? 2 : 0));
        f->rain_amount[i] = (uint16_t)(i >= 4 && i <= 9 ? 2 * (1 + i % 3) : 0);   /* 4,6,2,4,6,2 */
    }
}

static void test_tap_asks_for_the_forecast(void) {
    weather_key();
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_FORECAST, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_EQUAL_STRING("weather", act.domain);
    TEST_ASSERT_EQUAL_STRING("get_forecasts", act.service);
    TEST_ASSERT_TRUE(rt.flash_active);                                 /* feedback while it loads */
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_action(&def, &rt.state, false, &act));   /* web Try: nothing */
}

static void test_chart_shows_then_expires(void) {
    weather_key();
    forecast_t f;
    sample(&f, 12);
    key_view_show_forecast(&def, &rt, &f, 5000);
    TEST_ASSERT_TRUE(rt.chart_active);
    key_view_face(&def, &rt, 5000, &lk);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_CHART, lk.kind);
    TEST_ASSERT_EQUAL_STRING("NEXT 12 H", lk.label);
    TEST_ASSERT_EQUAL_UINT8(12, lk.chart_count);
    TEST_ASSERT_EQUAL_INT16(44, lk.chart_temp[0]);
    TEST_ASSERT_EQUAL_INT16(46, lk.chart_temp[11]);
    TEST_ASSERT_EQUAL_UINT8(0, lk.chart_rain[0]);
    TEST_ASSERT_EQUAL_UINT8(100, lk.chart_rain[5]);                    /* 6 hundredths = the biggest: full bar */
    TEST_ASSERT_EQUAL_UINT8(33, lk.chart_rain[6]);                     /* 2 of 6, rounded down */
    TEST_ASSERT_FALSE(key_view_expire(&rt, 14999));
    TEST_ASSERT_TRUE(rt.chart_active);
    TEST_ASSERT_TRUE(key_view_expire(&rt, 15000));                     /* KEY_CHART_MS = 10 s */
    TEST_ASSERT_FALSE(rt.chart_active);
    key_view_face(&def, &rt, 15000, &lk);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_WEATHER, lk.kind);
    TEST_ASSERT_EQUAL_INT(10000, KEY_CHART_MS);
}

static void test_rain_scale_floor_and_chance(void) {
    weather_key();
    forecast_t f;
    sample(&f, 12);
    for (int i = 0; i < 12; i++) f.rain_amount[i] = 0;
    f.rain_amount[3] = 1;                                              /* a drizzle is not a full bar */
    key_view_show_forecast(&def, &rt, &f, 0);
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_EQUAL_UINT8(25, lk.chart_rain[3]);                     /* scale floor: 4 hundredths */
    f.has_chance = true;
    for (int i = 0; i < 12; i++) f.rain_chance[i] = (uint8_t)(i * 9);
    key_view_show_forecast(&def, &rt, &f, 0);
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_EQUAL_UINT8(99, lk.chart_rain[11]);                    /* chance is used as is */
    TEST_ASSERT_EQUAL_UINT8(27, lk.chart_rain[3]);
}

static void test_tap_again_closes_and_short_forecasts(void) {
    weather_key();
    forecast_t f;
    sample(&f, 5);
    key_view_show_forecast(&def, &rt, &f, 0);
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_EQUAL_STRING("NEXT 5 H", lk.label);
    TEST_ASSERT_EQUAL_INT(KEY_ACTION_NONE, key_view_press(&def, &rt, 1000, &act));
    TEST_ASSERT_FALSE(rt.chart_active);                                /* closed at once */
    sample(&f, 0);
    key_view_show_forecast(&def, &rt, &f, 2000);
    TEST_ASSERT_FALSE(rt.chart_active);                                /* nothing to show */
    key_view_show_forecast(&def, NULL, &f, 0);
    key_view_show_forecast(NULL, &rt, &f, 0);
    key_view_show_forecast(&def, &rt, NULL, 0);
    /* Charts are for weather keys only. */
    def.kind = KEY_SENSOR;
    sample(&f, 12);
    key_view_show_forecast(&def, &rt, &f, 0);
    TEST_ASSERT_FALSE(rt.chart_active);
}

static void test_chart_survives_unavailable(void) {
    weather_key();
    forecast_t f;
    sample(&f, 12);
    key_view_show_forecast(&def, &rt, &f, 0);
    strcpy(rt.state.state, "unavailable");
    key_view_face(&def, &rt, 0, &lk);
    TEST_ASSERT_EQUAL_INT(KEY_FACE_CHART, lk.kind);
}

/* ---- rendering ---- */

static key_image_t img;
static bool eq(rgb_t a, rgb_t b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
typedef struct { int n, x0, y0, x1, y1; } box_t;
static box_t find(rgb_t c, int x0, int y0, int x1, int y1) {
    box_t b = {0, 99, 99, -1, -1};
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (eq(key_image_get(&img, x, y), c)) {
                b.n++;
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x > b.x1) b.x1 = x;
                if (y > b.y1) b.y1 = y;
            }
    return b;
}
/* Topmost pixel of color c in column x, or 99. */
static int top_in_column(rgb_t c, int x) {
    for (int y = 0; y < 72; y++)
        if (eq(key_image_get(&img, x, y), c)) return y;
    return 99;
}

static void test_render_chart(void) {
    const key_theme_t *th = key_theme(KEY_THEME_NORTH_WOODS);
    int16_t temps[12] = {40, 40, 40, 40, 40, 40, 50, 50, 50, 50, 50, 50};
    uint8_t rain[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 100, 100, 100};
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_CHART;
    f.label = "NEXT 12 H";
    f.chart_count = 12;
    f.chart_temp = temps;
    f.chart_rain = rain;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
    TEST_ASSERT_TRUE(eq(key_image_get(&img, 36, 4), th->tile));
    rgb_t line = th->role[KEY_ROLE_LIGHT], bars = th->role[KEY_ROLE_MEDIA];
    /* The line spans the plot area, left to right. */
    box_t l = find(line, 0, 0, 71, 71);
    TEST_ASSERT_TRUE(l.n > 60);
    TEST_ASSERT_INT_WITHIN(2, KEY_CHART_X0, l.x0);
    TEST_ASSERT_INT_WITHIN(2, KEY_CHART_X1, l.x1);
    TEST_ASSERT_TRUE(l.y0 >= KEY_CHART_Y0 - 2 && l.y1 <= KEY_CHART_Y1 + 2);
    /* Low on the left (the minimum sits on the bottom), high on the right (the maximum on the top). */
    TEST_ASSERT_INT_WITHIN(2, KEY_CHART_Y1, top_in_column(line, KEY_CHART_X0 + 2));
    TEST_ASSERT_INT_WITHIN(2, KEY_CHART_Y0, top_in_column(line, KEY_CHART_X1 - 2));
    /* Rain bars only on the right quarter, standing on the bottom of the plot. */
    box_t b = find(bars, 0, 0, 71, 71);
    TEST_ASSERT_TRUE(b.n > 30);
    TEST_ASSERT_TRUE(b.x0 > (KEY_CHART_X0 + KEY_CHART_X1) / 2);
    TEST_ASSERT_INT_WITHIN(1, KEY_CHART_Y1, b.y1);
    /* High "50°" top left in ink, low "40°" top right in the neutral role color; label at the bottom. */
    TEST_ASSERT_TRUE(find(th->ink, 0, 0, 35, KEY_CHART_Y0 - 3).n > 10);
    TEST_ASSERT_TRUE(find(th->role[KEY_ROLE_NEUTRAL], 36, 0, 71, KEY_CHART_Y0 - 3).n > 10);
    TEST_ASSERT_TRUE(find(th->ink, 0, KEY_CHART_Y1 + 3, 71, 71).n > 15);
}

static void test_render_flat_and_single(void) {
    const key_theme_t *th = key_theme(KEY_THEME_NORTH_WOODS);
    int16_t flat[12] = {44, 44, 44, 44, 44, 44, 44, 44, 44, 44, 44, 44};
    uint8_t dry[12] = {0};
    key_face_t f;
    memset(&f, 0, sizeof f);
    f.kind = KEY_FACE_CHART;
    f.chart_count = 12;
    f.chart_temp = flat;
    f.chart_rain = dry;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
    box_t l = find(th->role[KEY_ROLE_LIGHT], 0, 0, 71, 71);
    TEST_ASSERT_TRUE(l.n > 40);
    TEST_ASSERT_INT_WITHIN(3, (KEY_CHART_Y0 + KEY_CHART_Y1) / 2, (l.y0 + l.y1) / 2);   /* flat: in the middle */
    TEST_ASSERT_EQUAL_INT(0, find(th->role[KEY_ROLE_MEDIA], 0, 0, 71, 71).n);          /* dry: no bars */
    f.chart_count = 1;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));                           /* no crash, no div by 0 */
    TEST_ASSERT_TRUE(find(th->role[KEY_ROLE_LIGHT], 0, 0, 71, 71).n > 0);
    f.chart_count = 0;
    f.chart_temp = NULL;
    TEST_ASSERT_EQUAL_INT(0, key_face_render(&img, th, &f));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_parser_is_small);
    RUN_TEST(test_parse_first_12_hours);
    RUN_TEST(test_parse_byte_by_byte_and_odd_chunks);
    RUN_TEST(test_parse_rounding_and_fewer_hours);
    RUN_TEST(test_parse_ignores_lookalikes);
    RUN_TEST(test_parse_failures);
    RUN_TEST(test_tap_asks_for_the_forecast);
    RUN_TEST(test_chart_shows_then_expires);
    RUN_TEST(test_rain_scale_floor_and_chance);
    RUN_TEST(test_tap_again_closes_and_short_forecasts);
    RUN_TEST(test_chart_survives_unavailable);
    RUN_TEST(test_render_chart);
    RUN_TEST(test_render_flat_and_single);
    return UNITY_END();
}
