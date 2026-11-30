// T-001 acceptance test: the hardware-free core library builds and runs on the Mac.
#include <string.h>
#include <unity.h>
#include "deck_core.h"

void setUp(void) {}
void tearDown(void) {}

static void test_version_is_0_1_0(void) {
    TEST_ASSERT_EQUAL_STRING("0.1.0", deck_core_version());
}

static void test_boot_banner_mentions_name_and_version(void) {
    char buf[64];
    int n = deck_core_boot_banner(buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("deckhand 0.1.0 booting", buf);
    TEST_ASSERT_EQUAL_INT((int)strlen(buf), n);
}

static void test_boot_banner_truncates_safely(void) {
    char buf[9];
    memset(buf, 'X', sizeof buf);
    int n = deck_core_boot_banner(buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("deckhand", buf); /* 8 chars + NUL */
    TEST_ASSERT_EQUAL_INT(-1, n);              /* -1 signals truncation */
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_version_is_0_1_0);
    RUN_TEST(test_boot_banner_mentions_name_and_version);
    RUN_TEST(test_boot_banner_truncates_safely);
    return UNITY_END();
}
