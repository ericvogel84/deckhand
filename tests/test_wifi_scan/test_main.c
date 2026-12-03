// T-022 acceptance tests: Wi-Fi scan results -> JSON for the setup page. SSIDs are made up.
#include <stdio.h>
#include <string.h>
#include <unity.h>
#include "web_api.h"

static char out[4096];

void setUp(void) { memset(out, 'x', sizeof out); }
void tearDown(void) {}

static web_wifi_net_t net(const char *ssid, int rssi, bool secure) {
    web_wifi_net_t n;
    memset(&n, 0, sizeof n);
    snprintf(n.ssid, sizeof n.ssid, "%s", ssid);
    n.rssi = rssi;
    n.secure = secure;
    return n;
}

static void test_empty_list(void) {
    int len = web_wifi_scan_to_json(NULL, 0, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("{\"networks\":[]}", out);
    TEST_ASSERT_EQUAL_INT((int)strlen(out), len);
}

static void test_sorted_strongest_first(void) {
    web_wifi_net_t n[] = { net("Alpha", -70, true), net("Bravo", -40, false), net("Charlie", -55, true) };
    TEST_ASSERT_GREATER_THAN(0, web_wifi_scan_to_json(n, 3, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("{\"networks\":["
        "{\"ssid\":\"Bravo\",\"rssi\":-40,\"secure\":false},"
        "{\"ssid\":\"Charlie\",\"rssi\":-55,\"secure\":true},"
        "{\"ssid\":\"Alpha\",\"rssi\":-70,\"secure\":true}]}", out);
}

static void test_duplicates_keep_strongest_and_hidden_dropped(void) {
    web_wifi_net_t n[] = { net("Home", -71, false), net("", -30, true), net("Home", -48, true),
                           net("Cafe", -66, false) };
    TEST_ASSERT_GREATER_THAN(0, web_wifi_scan_to_json(n, 4, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("{\"networks\":["
        "{\"ssid\":\"Home\",\"rssi\":-48,\"secure\":true},"
        "{\"ssid\":\"Cafe\",\"rssi\":-66,\"secure\":false}]}", out);
}

static void test_equal_rssi_keep_input_order(void) {
    web_wifi_net_t n[] = { net("Zulu", -60, true), net("Yankee", -60, true), net("Xray", -60, true) };
    TEST_ASSERT_GREATER_THAN(0, web_wifi_scan_to_json(n, 3, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("{\"networks\":["
        "{\"ssid\":\"Zulu\",\"rssi\":-60,\"secure\":true},"
        "{\"ssid\":\"Yankee\",\"rssi\":-60,\"secure\":true},"
        "{\"ssid\":\"Xray\",\"rssi\":-60,\"secure\":true}]}", out);
}

static void test_ssid_is_json_escaped(void) {
    web_wifi_net_t n[] = { net("Bob's \"Net\"\\", -50, true) };
    TEST_ASSERT_GREATER_THAN(0, web_wifi_scan_to_json(n, 1, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("{\"networks\":[{\"ssid\":\"Bob's \\\"Net\\\"\\\\\",\"rssi\":-50,\"secure\":true}]}", out);
}

static void test_caps_at_max_listed(void) {
    web_wifi_net_t n[30];
    for (int i = 0; i < 30; i++) {
        char name[16];
        snprintf(name, sizeof name, "Net%02d", i);
        n[i] = net(name, -30 - i, true);
    }
    TEST_ASSERT_GREATER_THAN(0, web_wifi_scan_to_json(n, 30, out, sizeof out));
    int count = 0;
    for (const char *p = out; (p = strstr(p, "\"ssid\"")) != NULL; p++) {
        count++;
    }
    TEST_ASSERT_EQUAL_INT(WEB_WIFI_MAX_LISTED, count);
    TEST_ASSERT_NOT_NULL(strstr(out, "Net00"));
    TEST_ASSERT_NOT_NULL(strstr(out, "Net19"));
    TEST_ASSERT_NULL(strstr(out, "Net20"));
}

static void test_input_not_modified(void) {
    web_wifi_net_t n[] = { net("B", -70, true), net("A", -40, true) };
    web_wifi_net_t copy[2];
    memcpy(copy, n, sizeof n);
    TEST_ASSERT_GREATER_THAN(0, web_wifi_scan_to_json(n, 2, out, sizeof out));
    TEST_ASSERT_EQUAL_MEMORY(copy, n, sizeof n);
}

static void test_errors(void) {
    web_wifi_net_t n[] = { net("Home", -40, true) };
    TEST_ASSERT_EQUAL_INT(-1, web_wifi_scan_to_json(n, 1, NULL, 10));
    TEST_ASSERT_EQUAL_INT(-1, web_wifi_scan_to_json(NULL, 1, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-2, web_wifi_scan_to_json(n, 1, out, 10));
    TEST_ASSERT_EQUAL_STRING("", out);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_empty_list);
    RUN_TEST(test_sorted_strongest_first);
    RUN_TEST(test_duplicates_keep_strongest_and_hidden_dropped);
    RUN_TEST(test_equal_rssi_keep_input_order);
    RUN_TEST(test_ssid_is_json_escaped);
    RUN_TEST(test_caps_at_max_listed);
    RUN_TEST(test_input_not_modified);
    RUN_TEST(test_errors);
    return UNITY_END();
}
