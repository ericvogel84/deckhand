// T-046 acceptance tests: the HA request that fetches a weather key's hourly forecast (forecast.h).
#include <string.h>
#include <unity.h>
#include "forecast.h"

void setUp(void) {}
void tearDown(void) {}

static void test_request(void) {
    char path[96], body[160];
    TEST_ASSERT_EQUAL_INT(0, forecast_request("weather.forecast_demo", path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_STRING("/api/services/weather/get_forecasts?return_response", path);
    TEST_ASSERT_EQUAL_STRING("{\"entity_id\":\"weather.forecast_demo\",\"type\":\"hourly\"}", body);
}

static void test_request_bounds(void) {
    char path[96], body[160], tiny[8];
    TEST_ASSERT_EQUAL_INT(-1, forecast_request("weather.forecast_demo", tiny, sizeof tiny, body, sizeof body));
    TEST_ASSERT_EQUAL_INT(-1, forecast_request("weather.forecast_demo", path, sizeof path, tiny, sizeof tiny));
    TEST_ASSERT_EQUAL_INT(-1, forecast_request(NULL, path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_INT(-1, forecast_request("", path, sizeof path, body, sizeof body));
    TEST_ASSERT_EQUAL_INT(-1, forecast_request("weather.a\"b", path, sizeof path, body, sizeof body));  /* never JSON-unsafe */
    TEST_ASSERT_EQUAL_INT(-1, forecast_request("weather.x", NULL, 0, body, sizeof body));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_request);
    RUN_TEST(test_request_bounds);
    return UNITY_END();
}
