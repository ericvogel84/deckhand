#ifndef KEY_FACE_H
#define KEY_FACE_H

#include <stdbool.h>
#include <stdint.h>

#include "key_assets.h"
#include "key_image.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What a key does, which decides how its state is drawn. */
typedef enum {
    KEY_FACE_VALUE,    /* read-only status number (solar, sensor) */
    KEY_FACE_TOGGLE,   /* on/off entity (light, lock, play/pause) */
    KEY_FACE_ACTION,   /* momentary action (scene, next track, volume) */
    KEY_FACE_EMPTY,    /* nothing drawn: the ground only, no tile */
    KEY_FACE_WEATHER,  /* weather: condition icon, temperature, condition label */
    KEY_FACE_CHART,    /* weather chart: temperature line, rain bars, high and low */
    KEY_FACE_BIG       /* giant digits: the thermostat target, one value and an optional label */
} key_face_kind_t;

/* No icon on this key (the label-only layouts). */
#define KEY_FACE_NO_ICON (-1)

typedef struct {
    key_face_kind_t kind;
    key_role_t role;
    bool active;        /* toggle: on; action: the ~150 ms press flash. Ignored for VALUE and WEATHER. */
    bool unavailable;   /* HA entity unavailable/unknown: the icon in faded ink, no fill or ring */
    int icon;           /* key_icon_t, or KEY_FACE_NO_ICON */
    bool icon_only;     /* big 44 px icon, no label (media transport, volume) */
    const char *label;  /* UTF-8, drawn as given (no case change); NULL = none */
    const char *value;  /* VALUE/WEATHER: e.g. "4.2" or "44°" (NULL or "" = "--"); BIG: the giant text */
    bool accent;        /* TOGGLE/ACTION not active and available: the ring look, icon in role[role] */
    const char *unit;   /* VALUE only: drawn small right after the value; NULL or "" = no unit */
    const uint8_t *art; /* ART_SIZE x ART_SIZE RGB for the tile, or NULL */
    bool art_dim;       /* draw the art dimmed, with the face's icon on top */
    int chart_count;          /* CHART only: entries in the chart */
    const int16_t *chart_temp; /* CHART only: whole degrees per entry */
    const uint8_t *chart_rain; /* CHART only: bar heights 0..100 % per entry */
} key_face_t;

/*
 * True if label fits one line of KEY_LABEL_MAX_WIDTH at the smallest label
 * font (LABEL_9), using the renderer's width rules (UTF-8, unknown characters
 * count as '?'). NULL or "" fits.
 */
bool key_face_label_fits(const char *label);

/*
 * True if value (with unit, if unit is non-empty) fits the value line without
 * truncation, by the rules key_face_render uses. NULL or "" value -> true.
 */
bool key_face_value_fits(const char *value, const char *unit);

/*
 * Draw one key image in the docs/design look: ground, anti-aliased rounded
 * tile, tinted icon masks and anti-aliased text. An EMPTY face draws only the
 * ground. Coordinates are before the 180 degree rotation, which stays in
 * deck_draw.
 *
 * Returns 0 if everything fit, 1 if any text was truncated, -1 (drawing
 * nothing) if img, theme or face is NULL.
 */
int key_face_render(key_image_t *img, const key_theme_t *theme, const key_face_t *face);

#ifdef __cplusplus
}
#endif

#endif /* KEY_FACE_H */
