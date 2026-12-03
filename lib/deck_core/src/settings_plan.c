#include "settings_plan.h"

#include <stddef.h>

#define FNV_OFFSET_BASIS 0x811C9DC5u
#define FNV_PRIME        0x01000193u

uint32_t settings_text_hash(const char *text)
{
    uint32_t hash = FNV_OFFSET_BASIS;

    if (text == NULL) {
        return hash;
    }
    for (const unsigned char *ch = (const unsigned char *)text; *ch != '\0'; ch++) {
        hash ^= (uint32_t)*ch;
        hash *= FNV_PRIME;
    }
    return hash;
}

settings_plan_t settings_plan(bool have_saved, bool saved_parses, uint32_t saved_seed_hash,
                              uint32_t builtin_hash, bool builtin_parses)
{
    settings_plan_t plan = {SETTINGS_FROM_NONE, false};

    if (builtin_parses && (!have_saved || saved_seed_hash != builtin_hash)) {
        plan.source = SETTINGS_FROM_BUILTIN;
        plan.save_builtin = true;
    } else if (have_saved && saved_parses && saved_seed_hash == builtin_hash) {
        plan.source = SETTINGS_FROM_SAVED;
    } else if (have_saved && !saved_parses && builtin_parses) {
        plan.source = SETTINGS_FROM_BUILTIN;
        plan.save_builtin = true;
    } else if (!builtin_parses && have_saved && saved_parses) {
        plan.source = SETTINGS_FROM_SAVED;
    }
    return plan;
}
