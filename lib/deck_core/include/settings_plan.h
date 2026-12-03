#ifndef SETTINGS_PLAN_H
#define SETTINGS_PLAN_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 32-bit FNV-1a of the bytes of text (up to its NUL). NULL -> the FNV offset basis 0x811C9DC5. */
uint32_t settings_text_hash(const char *text);

typedef enum {
    SETTINGS_FROM_NONE = 0,     /* nothing usable: run without settings */
    SETTINGS_FROM_SAVED,        /* use the text saved in NVS */
    SETTINGS_FROM_BUILTIN       /* use the text compiled into the firmware */
} settings_source_t;

typedef struct {
    settings_source_t source;
    bool save_builtin;          /* true: write the built-in text + its hash to NVS (seed / re-seed / repair) */
} settings_plan_t;

/*
 * Decide which settings to boot with.
 *   have_saved      NVS holds a saved settings text
 *   saved_parses    that text parses (ignored when !have_saved)
 *   saved_seed_hash the built-in hash stored next to it (ignored when !have_saved)
 *   builtin_hash    settings_text_hash() of the built-in text in this firmware
 *   builtin_parses  the built-in text parses
 *
 * Rules, in this order:
 *   1. built-in parses AND (no saved text OR saved_seed_hash != builtin_hash)
 *        -> BUILTIN, save_builtin (first boot, or a re-flash with a different settings file)
 *   2. saved text exists AND parses AND saved_seed_hash == builtin_hash
 *        -> SAVED, no save
 *   3. saved text exists AND does not parse AND built-in parses
 *        -> BUILTIN, save_builtin (repair)
 *   4. built-in does not parse AND saved text exists AND parses
 *        -> SAVED, no save (whatever the hashes)
 *   5. otherwise -> NONE, no save
 */
settings_plan_t settings_plan(bool have_saved, bool saved_parses, uint32_t saved_seed_hash,
                              uint32_t builtin_hash, bool builtin_parses);

#ifdef __cplusplus
}
#endif

#endif /* SETTINGS_PLAN_H */
