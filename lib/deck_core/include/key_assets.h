#ifndef KEY_ASSETS_H
#define KEY_ASSETS_H

#include <stddef.h>
#include <stdint.h>

#include "key_image.h"   /* rgb_t */
#include "key_tokens.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KEY_ROLE_ENERGY,
    KEY_ROLE_LIGHT,
    KEY_ROLE_ALERT,
    KEY_ROLE_MEDIA,
    KEY_ROLE_NEUTRAL,
    KEY_ROLE_COUNT
} key_role_t;

typedef enum {
    KEY_THEME_RISO_PAPER,    /* first: a zeroed config gets the default look (T-031) */
    KEY_THEME_NORTH_WOODS,
    KEY_THEME_COUNT
} key_theme_id_t;

typedef struct {
    const char *id;      /* "north-woods" */
    const char *name;    /* "North Woods" */
    rgb_t ground, tile, ink;
    rgb_t role[KEY_ROLE_COUNT];
    rgb_t on_role[KEY_ROLE_COUNT];
} key_theme_t;

typedef enum {
    KEY_ICON_LOCK,
    KEY_ICON_LOCK_OPEN,
    KEY_ICON_LIGHTBULB,
    KEY_ICON_LIGHT_GROUP,
    KEY_ICON_SKIP_PREVIOUS,
    KEY_ICON_SKIP_NEXT,
    KEY_ICON_PLAY,
    KEY_ICON_PAUSE,
    KEY_ICON_VOLUME_DOWN,
    KEY_ICON_VOLUME_UP,
    KEY_ICON_SOLAR_POWER,
    KEY_ICON_POWER,      /* T-035: switch keys */
    KEY_ICON_SCENE,      /* T-035: run keys */
    KEY_ICON_DOOR,       /* T-037b: status keys */
    KEY_ICON_DOOR_OPEN,
    KEY_ICON_MOTION,
    KEY_ICON_PERSON,
    KEY_ICON_SENSOR,
    KEY_ICON_GARAGE,     /* T-039: cover keys */
    KEY_ICON_GARAGE_OPEN,
    KEY_ICON_BLINDS,
    KEY_ICON_BLINDS_OPEN,
    KEY_ICON_WX_SUNNY,   /* T-044: weather keys */
    KEY_ICON_WX_CLEAR_NIGHT,
    KEY_ICON_WX_PARTLY_CLOUDY,
    KEY_ICON_WX_CLOUDY,
    KEY_ICON_WX_FOG,
    KEY_ICON_WX_HAIL,
    KEY_ICON_WX_LIGHTNING,
    KEY_ICON_WX_POURING,
    KEY_ICON_WX_RAINY,
    KEY_ICON_WX_SNOWY,
    KEY_ICON_WX_SNOWY_RAINY,
    KEY_ICON_WX_WINDY,
    KEY_ICON_WX_EXCEPTIONAL,
    KEY_ICON_HEAT,       /* T-047/T-048: thermostat key and page */
    KEY_ICON_COOL,
    KEY_ICON_AUTO,
    KEY_ICON_THERMOSTAT,
    KEY_ICON_BACK,
    KEY_ICON_HUMIDITY,
    KEY_ICON_FAN,
    KEY_ICON_ECO,
    KEY_ICON_MINUS,
    KEY_ICON_PLUS,
    KEY_ICON_SWAP,
    KEY_ICON_VACUUM,
    KEY_ICON_COUNT
} key_icon_t;

typedef struct {
    uint16_t codepoint;
    uint8_t w, h;        /* bitmap size; 0 x 0 for space */
    int8_t left;         /* bitmap x relative to the pen */
    int8_t top;          /* rows from the baseline up to the first bitmap row */
    uint8_t advance;     /* pen advance in px */
    uint32_t offset;     /* into the font's bitmap */
} key_glyph_t;

typedef struct {
    uint8_t px, ascent, descent;
    uint16_t count;      /* glyphs, sorted by codepoint */
    const key_glyph_t *glyphs;
    const uint8_t *bitmap;
    uint32_t bitmap_size;
} key_font_t;

typedef enum {
    KEY_FONT_LABEL_14,
    KEY_FONT_LABEL_12,
    KEY_FONT_LABEL_11,
    KEY_FONT_VALUE_36,
    KEY_FONT_VALUE_30,
    KEY_FONT_VALUE_24,
    KEY_FONT_VALUE_20,
    KEY_FONT_LABEL_10,   /* T-029: last-resort label sizes, appended so the ids above keep their values */
    KEY_FONT_LABEL_9,
    KEY_FONT_BIG_56,     /* T-048: giant digits (0-9 . - space O F degree sign) */
    KEY_FONT_COUNT
} key_font_id_t;

/* Theme by id, or NULL if out of range. */
const key_theme_t *key_theme(key_theme_id_t id);

/*
 * Alpha mask (size * size bytes, row by row from the top-left) of an icon
 * rasterized at that pixel size, or NULL for an unknown icon or size.
 * Supported sizes are KEY_ICON_SMALL_SIZE (24, weather face), KEY_ICON_LABEL_SIZE and KEY_ICON_ONLY_SIZE.
 */
const uint8_t *key_icon_mask(key_icon_t icon, int size);

/* Font by id, or NULL if out of range. */
const key_font_t *key_font(key_font_id_t id);

/* Glyph for a Unicode codepoint, or NULL if f is NULL or cp is not in the font. */
const key_glyph_t *key_font_glyph(const key_font_t *f, uint32_t cp);

#ifdef __cplusplus
}
#endif

#endif /* KEY_ASSETS_H */
