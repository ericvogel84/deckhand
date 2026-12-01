// T-017 acceptance tests: press timing math and log line.
#include <string.h>
#include <unity.h>
#include "press_timing.h"

static press_timing_t t;
static char out[128];

void setUp(void) { memset(&t, 0, sizeof t); memset(out, 'x', sizeof out); }
void tearDown(void) {}

static void fill(uint8_t key, const char *dom, const char *svc, int status,
                 uint32_t pressed, uint32_t sent, uint32_t replied) {
    t.key = key;
    strcpy(t.domain, dom);
    strcpy(t.service, svc);
    t.http_status = status;
    t.pressed_ms = pressed;
    t.sent_ms = sent;
    t.replied_ms = replied;
}

static void test_elapsed_simple(void) {
    TEST_ASSERT_EQUAL_UINT32(0, press_timing_elapsed(500, 500));
    TEST_ASSERT_EQUAL_UINT32(31, press_timing_elapsed(1000, 1031));
}

static void test_elapsed_across_wrap(void) {
    TEST_ASSERT_EQUAL_UINT32(21, press_timing_elapsed(0xFFFFFFF0u, 5));
    TEST_ASSERT_EQUAL_UINT32(1, press_timing_elapsed(0xFFFFFFFFu, 0));
}

static void test_format_ok(void) {
    fill(2, "light", "toggle", 200, 1000, 1002, 1033);
    const char *want = "key 3: light.toggle -> HTTP 200 (queued 2 ms, HA 31 ms, total 33 ms)";
    TEST_ASSERT_EQUAL_INT((int)strlen(want), press_timing_format(&t, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING(want, out);
}

static void test_format_other_values(void) {
    /* Different numbers and a wrap: a hard-coded line can't pass this. */
    fill(14, "media_player", "volume_up", 401, 0xFFFFFFFAu, 4, 120);
    press_timing_format(&t, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING(
        "key 15: media_player.volume_up -> HTTP 401 (queued 10 ms, HA 116 ms, total 126 ms)", out);
}

static void test_format_failed(void) {
    fill(0, "lock", "lock", -1, 10, 10, 3010);
    press_timing_format(&t, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING("key 1: lock.lock -> failed (queued 0 ms, HA 3000 ms, total 3000 ms)", out);
}

static void test_format_errors(void) {
    fill(2, "light", "toggle", 200, 1000, 1002, 1033);
    TEST_ASSERT_EQUAL_INT(-1, press_timing_format(NULL, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, press_timing_format(&t, NULL, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, press_timing_format(&t, out, 0));
    TEST_ASSERT_EQUAL_CHAR('x', out[0]); /* size 0: untouched */

    char small[12];
    memset(small, 'x', sizeof small);
    TEST_ASSERT_EQUAL_INT(-1, press_timing_format(&t, small, sizeof small));
    TEST_ASSERT_EQUAL_STRING("key 3: ligh", small); /* truncated, NUL-terminated */
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_elapsed_simple);
    RUN_TEST(test_elapsed_across_wrap);
    RUN_TEST(test_format_ok);
    RUN_TEST(test_format_other_values);
    RUN_TEST(test_format_failed);
    RUN_TEST(test_format_errors);
    return UNITY_END();
}
