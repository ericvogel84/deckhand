// T-057a acceptance tests: GET /api/status body (web_status_to_json): Home Assistant live, Wi-Fi name and signal,
// and a boot id the page uses to see the deck restart after Save.
#include <string.h>
#include <unity.h>
#include "../../lib/deck_core/third_party/cJSON.h"
#include "web_api.h"

static char out[256];

void setUp(void) {}
void tearDown(void) {}

static cJSON *parse(int len) {
    TEST_ASSERT_TRUE(len > 0);
    TEST_ASSERT_EQUAL_size_t((size_t)len, strlen(out));
    cJSON *root = cJSON_Parse(out);
    TEST_ASSERT_NOT_NULL(root);
    return root;
}

static void test_connected(void) {
    web_status_t st;
    memset(&st, 0, sizeof st);
    st.ha_live = true;
    strcpy(st.wifi_ssid, "HomeNet");
    st.has_rssi = true;
    st.rssi = -58;
    st.boot_id = 3735928559u;
    cJSON *root = parse(web_status_to_json(&st, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("connected", cJSON_GetObjectItem(root, "ha")->valuestring);
    cJSON *wifi = cJSON_GetObjectItem(root, "wifi");
    TEST_ASSERT_EQUAL_STRING("HomeNet", cJSON_GetObjectItem(wifi, "ssid")->valuestring);
    TEST_ASSERT_EQUAL_INT(-58, cJSON_GetObjectItem(wifi, "rssi")->valueint);
    TEST_ASSERT_EQUAL_DOUBLE(3735928559.0, cJSON_GetObjectItem(root, "boot")->valuedouble);   /* unsigned, whole */
    cJSON_Delete(root);
}

static void test_offline_no_rssi_and_escaping(void) {
    web_status_t st;
    memset(&st, 0, sizeof st);
    strcpy(st.wifi_ssid, "Bob's \"Net\"\\");
    st.boot_id = 7;
    cJSON *root = parse(web_status_to_json(&st, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("offline", cJSON_GetObjectItem(root, "ha")->valuestring);
    cJSON *wifi = cJSON_GetObjectItem(root, "wifi");
    TEST_ASSERT_EQUAL_STRING("Bob's \"Net\"\\", cJSON_GetObjectItem(wifi, "ssid")->valuestring);
    TEST_ASSERT_TRUE(cJSON_IsNull(cJSON_GetObjectItem(wifi, "rssi")));
    TEST_ASSERT_EQUAL_INT(7, cJSON_GetObjectItem(root, "boot")->valueint);
    cJSON_Delete(root);
}

static void test_errors(void) {
    web_status_t st;
    memset(&st, 0, sizeof st);
    TEST_ASSERT_EQUAL_INT(-1, web_status_to_json(NULL, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, web_status_to_json(&st, NULL, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, web_status_to_json(&st, out, 10));            /* does not fit: -1, no overflow */
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_connected);
    RUN_TEST(test_offline_no_rssi_and_escaping);
    RUN_TEST(test_errors);
    return UNITY_END();
}
