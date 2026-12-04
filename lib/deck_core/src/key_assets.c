#include <stddef.h>
#include <stdint.h>

#include "key_assets.h"

/* Tables emitted by tools/assets/gen_assets.py into key_assets_data.c. */
extern const key_theme_t key_assets_themes[];
extern const key_font_t key_assets_fonts[];
extern const int key_assets_icon_size_count;
extern const int key_assets_icon_sizes[];
extern const uint8_t *const key_assets_icon_masks[][KEY_ICON_SIZE_COUNT];

const key_theme_t *key_theme(key_theme_id_t id) {
    int index = (int)id;
    if (index < 0 || index >= KEY_THEME_COUNT) {
        return NULL;
    }
    return &key_assets_themes[index];
}

const uint8_t *key_icon_mask(key_icon_t icon, int size) {
    int index = (int)icon;
    if (index < 0 || index >= KEY_ICON_COUNT) {
        return NULL;
    }
    for (int i = 0; i < key_assets_icon_size_count; i++) {
        if (key_assets_icon_sizes[i] == size) {
            return key_assets_icon_masks[index][i];
        }
    }
    return NULL;
}

const key_font_t *key_font(key_font_id_t id) {
    int index = (int)id;
    if (index < 0 || index >= KEY_FONT_COUNT) {
        return NULL;
    }
    return &key_assets_fonts[index];
}

const key_glyph_t *key_font_glyph(const key_font_t *f, uint32_t cp) {
    if (f == NULL || f->glyphs == NULL) {
        return NULL;
    }
    size_t lo = 0;
    size_t hi = f->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (f->glyphs[mid].codepoint < cp) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo < f->count && f->glyphs[lo].codepoint == cp) {
        return &f->glyphs[lo];
    }
    return NULL;
}
