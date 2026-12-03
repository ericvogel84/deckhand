// T-020 acceptance tests: settings text hash + which settings to boot with.
#include <stddef.h>
#include <unity.h>
#include "settings_plan.h"

void setUp(void) {}
void tearDown(void) {}

/* ---- hash: 32-bit FNV-1a (published test vectors) ---- */

static void test_hash_empty_and_null_are_offset_basis(void) {
    TEST_ASSERT_EQUAL_HEX32(0x811C9DC5u, settings_text_hash(""));
    TEST_ASSERT_EQUAL_HEX32(0x811C9DC5u, settings_text_hash(NULL));
}

static void test_hash_known_vectors(void) {
    TEST_ASSERT_EQUAL_HEX32(0xE40C292Cu, settings_text_hash("a"));
    TEST_ASSERT_EQUAL_HEX32(0xBF9CF968u, settings_text_hash("foobar"));
}

static void test_hash_differs_for_one_changed_character(void) {
    TEST_ASSERT_NOT_EQUAL(settings_text_hash("key8 = light light.lamp Lamp\n"),
                          settings_text_hash("key8 = light light.lamp Lump\n"));
}

/* ---- plan ---- */

#define H_OLD 0x11111111u
#define H_NEW 0x22222222u

static void expect(settings_plan_t p, settings_source_t src, bool save) {
    TEST_ASSERT_EQUAL_INT(src, p.source);
    TEST_ASSERT_EQUAL(save, p.save_builtin);
}

static void test_first_boot_uses_and_saves_builtin(void) {
    expect(settings_plan(false, false, 0, H_NEW, true), SETTINGS_FROM_BUILTIN, true);
}

static void test_saved_wins_when_builtin_unchanged(void) {
    expect(settings_plan(true, true, H_NEW, H_NEW, true), SETTINGS_FROM_SAVED, false);
}

static void test_reflash_with_changed_file_reseeds(void) {
    expect(settings_plan(true, true, H_OLD, H_NEW, true), SETTINGS_FROM_BUILTIN, true);
}

static void test_broken_saved_is_repaired_from_builtin(void) {
    expect(settings_plan(true, false, H_NEW, H_NEW, true), SETTINGS_FROM_BUILTIN, true);
}

static void test_broken_builtin_falls_back_to_saved_even_if_hash_differs(void) {
    expect(settings_plan(true, true, H_OLD, H_NEW, false), SETTINGS_FROM_SAVED, false);
    expect(settings_plan(true, true, H_NEW, H_NEW, false), SETTINGS_FROM_SAVED, false);
}

static void test_nothing_usable(void) {
    expect(settings_plan(false, false, 0, H_NEW, false), SETTINGS_FROM_NONE, false);
    expect(settings_plan(true, false, H_NEW, H_NEW, false), SETTINGS_FROM_NONE, false);
    expect(settings_plan(true, false, H_OLD, H_NEW, false), SETTINGS_FROM_NONE, false);
}

static void test_saved_parse_flag_ignored_without_saved_text(void) {
    expect(settings_plan(false, true, H_NEW, H_NEW, true), SETTINGS_FROM_BUILTIN, true);
    expect(settings_plan(false, true, H_NEW, H_NEW, false), SETTINGS_FROM_NONE, false);
}

static void test_seed_hash_zero_counts_as_different(void) {
    /* A saved text without a stored seed hash loads as 0: the built-in re-seeds. */
    expect(settings_plan(true, true, 0, H_NEW, true), SETTINGS_FROM_BUILTIN, true);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_hash_empty_and_null_are_offset_basis);
    RUN_TEST(test_hash_known_vectors);
    RUN_TEST(test_hash_differs_for_one_changed_character);
    RUN_TEST(test_first_boot_uses_and_saves_builtin);
    RUN_TEST(test_saved_wins_when_builtin_unchanged);
    RUN_TEST(test_reflash_with_changed_file_reseeds);
    RUN_TEST(test_broken_saved_is_repaired_from_builtin);
    RUN_TEST(test_broken_builtin_falls_back_to_saved_even_if_hash_differs);
    RUN_TEST(test_nothing_usable);
    RUN_TEST(test_saved_parse_flag_ignored_without_saved_text);
    RUN_TEST(test_seed_hash_zero_counts_as_different);
    return UNITY_END();
}
