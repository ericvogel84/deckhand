// T-023 acceptance tests: setup mode logic (password, SSID, key texts, hold detector, boot choice).
#include <stdint.h>
#include <string.h>
#include <unity.h>
#include "setup_mode.h"

void setUp(void) {}
void tearDown(void) {}

static const char *ALPHA = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";

/* ---- password ---- */

static void test_password_maps_bytes_through_alphabet(void) {
    uint8_t r[8] = {0, 1, 30, 31, 62, 255, 8, 9};
    char out[SETUP_PASSWORD_LEN + 1];
    TEST_ASSERT_EQUAL_INT(0, setup_password(r, sizeof r, out, sizeof out));
    char want[9];
    for (int i = 0; i < 8; i++) want[i] = ALPHA[r[i] % 31];
    want[8] = '\0';
    TEST_ASSERT_EQUAL_STRING(want, out);
    TEST_ASSERT_EQUAL_STRING("AB9AAHJK", out);
}

static void test_password_has_no_confusable_chars(void) {
    char out[SETUP_PASSWORD_LEN + 1];
    for (int b = 0; b < 256; b++) {
        uint8_t r[8];
        memset(r, b, sizeof r);
        TEST_ASSERT_EQUAL_INT(0, setup_password(r, sizeof r, out, sizeof out));
        TEST_ASSERT_NULL(strpbrk(out, "0O1IL"));
        TEST_ASSERT_EQUAL_size_t(8, strlen(out));
    }
}

static void test_password_errors(void) {
    uint8_t r[8] = {0};
    char out[SETUP_PASSWORD_LEN + 1];
    TEST_ASSERT_EQUAL_INT(-1, setup_password(NULL, 8, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, setup_password(r, 7, out, sizeof out));
    TEST_ASSERT_EQUAL_INT(-1, setup_password(r, 8, NULL, 9));
    TEST_ASSERT_EQUAL_INT(-1, setup_password(r, 8, out, 8));
}

/* ---- ssid ---- */

static void test_ssid_from_mac(void) {
    const uint8_t mac[6] = {0x9c, 0xcc, 0x01, 0xe1, 0xec, 0x0b};
    char out[SETUP_SSID_MAX];
    TEST_ASSERT_EQUAL_INT(0, setup_ssid(mac, out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("deckhand-EC0B", out);
    TEST_ASSERT_EQUAL_INT(-1, setup_ssid(mac, out, 13));
    TEST_ASSERT_EQUAL_INT(-1, setup_ssid(NULL, out, sizeof out));
}

/* ---- key texts ---- */

static void test_key_texts_layout(void) {
    char keys[15][SETUP_KEY_TEXT_MAX];
    memset(keys, 'x', sizeof keys);
    TEST_ASSERT_EQUAL_INT(0, setup_key_texts("deckhand-EC0B", "AB9AAQJK", keys));
    TEST_ASSERT_EQUAL_STRING("SETUP", keys[0]);
    TEST_ASSERT_EQUAL_STRING("JOIN\nWI-FI", keys[1]);
    TEST_ASSERT_EQUAL_STRING("deckhand", keys[2]);
    TEST_ASSERT_EQUAL_STRING("-EC0B", keys[3]);
    TEST_ASSERT_EQUAL_STRING("PASS-\nWORD", keys[5]);
    TEST_ASSERT_EQUAL_STRING("AB9A", keys[6]);
    TEST_ASSERT_EQUAL_STRING("AQJK", keys[7]);
    TEST_ASSERT_EQUAL_STRING("OPEN", keys[10]);
    TEST_ASSERT_EQUAL_STRING("192.\n168.4.1", keys[11]);
    const int blank[] = {4, 8, 9, 12, 13, 14};
    for (size_t i = 0; i < sizeof blank / sizeof blank[0]; i++) {
        TEST_ASSERT_EQUAL_STRING("", keys[blank[i]]);
    }
}

static void test_key_texts_short_ssid(void) {
    char keys[15][SETUP_KEY_TEXT_MAX];
    TEST_ASSERT_EQUAL_INT(0, setup_key_texts("deck", "ABCDEFGH", keys));
    TEST_ASSERT_EQUAL_STRING("deck", keys[2]);
    TEST_ASSERT_EQUAL_STRING("", keys[3]);
}

static void test_key_texts_errors(void) {
    char keys[15][SETUP_KEY_TEXT_MAX];
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts(NULL, "ABCDEFGH", keys));
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts("deck", NULL, keys));
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts("deck", "ABCDEFGH", NULL));
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts("", "ABCDEFGH", keys));
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts("deckhand-EC0B-toolong", "ABCDEFGH", keys));
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts("deck", "ABCDEFG", keys));
    TEST_ASSERT_EQUAL_INT(-1, setup_key_texts("deck", "ABCDEFGHI", keys));
}

/* ---- hold detector ---- */

static bool keys_down[15];
static void press(int key, bool down) { keys_down[key - 1] = down; }

static void test_hold_fires_once_after_5s(void) {
    setup_hold_t h;
    memset(keys_down, 0, sizeof keys_down);
    setup_hold_init(&h);
    press(1, true); press(15, true);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 1000));
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 5999));
    TEST_ASSERT_TRUE(setup_hold_update(&h, keys_down, 6000));
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 7000));
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 20000));
}

static void test_hold_needs_both_and_resets_on_release(void) {
    setup_hold_t h;
    memset(keys_down, 0, sizeof keys_down);
    setup_hold_init(&h);
    press(1, true);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 0));
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 9000));      /* only key 1 */
    press(15, true);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 10000));     /* both from 10000 */
    press(15, false);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 13000));
    press(15, true);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 14000));     /* restarts at 14000 */
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 18999));
    TEST_ASSERT_TRUE(setup_hold_update(&h, keys_down, 19000));
}

static void test_hold_can_fire_again_after_release(void) {
    setup_hold_t h;
    memset(keys_down, 0, sizeof keys_down);
    setup_hold_init(&h);
    press(1, true); press(15, true);
    setup_hold_update(&h, keys_down, 0);
    TEST_ASSERT_TRUE(setup_hold_update(&h, keys_down, 5000));
    press(1, false); press(15, false);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 6000));
    press(1, true); press(15, true);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 7000));
    TEST_ASSERT_TRUE(setup_hold_update(&h, keys_down, 12000));
}

static void test_hold_other_keys_ignored_and_time_wraps(void) {
    setup_hold_t h;
    memset(keys_down, 0, sizeof keys_down);
    setup_hold_init(&h);
    press(1, true); press(15, true); press(8, true);
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 0xFFFFF000u));
    TEST_ASSERT_FALSE(setup_hold_update(&h, keys_down, 0x00000100u));   /* 4352 ms later (wrapped) */
    TEST_ASSERT_TRUE(setup_hold_update(&h, keys_down, 0x00000388u));    /* 5000 ms later */
}

/* ---- boot choice ---- */

/* T-030: a press of key 1 or 15 while the other one is down starts the hold, so it runs no action. */
static void test_combo_blocks_press(void) {
    bool p[15] = {false};
    TEST_ASSERT_FALSE(setup_combo_blocks_press(14, p));        /* key 15 alone: normal press */
    TEST_ASSERT_FALSE(setup_combo_blocks_press(0, p));
    p[0] = true;
    TEST_ASSERT_TRUE(setup_combo_blocks_press(14, p));         /* key 1 held, key 15 pressed */
    TEST_ASSERT_FALSE(setup_combo_blocks_press(0, p));         /* key 1's own press: key 15 not down */
    TEST_ASSERT_FALSE(setup_combo_blocks_press(5, p));         /* other keys are never blocked */
    p[0] = false;
    p[14] = true;
    TEST_ASSERT_TRUE(setup_combo_blocks_press(0, p));          /* the other order */
    TEST_ASSERT_FALSE(setup_combo_blocks_press(14, p));
    p[0] = true;
    TEST_ASSERT_FALSE(setup_combo_blocks_press(15, p));        /* out of range */
    TEST_ASSERT_FALSE(setup_combo_blocks_press(0, NULL));
}

static void test_setup_needed(void) {
    TEST_ASSERT_FALSE(setup_needed(true, "HomeNet", false));
    TEST_ASSERT_TRUE(setup_needed(false, "HomeNet", false));
    TEST_ASSERT_TRUE(setup_needed(true, "", false));
    TEST_ASSERT_TRUE(setup_needed(true, NULL, false));
    TEST_ASSERT_TRUE(setup_needed(true, "HomeNet", true));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_password_maps_bytes_through_alphabet);
    RUN_TEST(test_password_has_no_confusable_chars);
    RUN_TEST(test_password_errors);
    RUN_TEST(test_ssid_from_mac);
    RUN_TEST(test_key_texts_layout);
    RUN_TEST(test_key_texts_short_ssid);
    RUN_TEST(test_key_texts_errors);
    RUN_TEST(test_hold_fires_once_after_5s);
    RUN_TEST(test_hold_needs_both_and_resets_on_release);
    RUN_TEST(test_hold_can_fire_again_after_release);
    RUN_TEST(test_hold_other_keys_ignored_and_time_wraps);
    RUN_TEST(test_combo_blocks_press);
    RUN_TEST(test_setup_needed);
    return UNITY_END();
}
