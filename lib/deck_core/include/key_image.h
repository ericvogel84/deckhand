#ifndef KEY_IMAGE_H
#define KEY_IMAGE_H

#include <stdint.h>

#include "streamdeck.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One Stream Deck key is a square image of this many pixels per side. */
#define KEY_IMAGE_SIZE SD_KEY_IMAGE_SIZE

/* RGB888 color, one byte per channel. */
typedef struct {
    uint8_t r, g, b;
} rgb_t;

/*
 * Raw pixels of one key image.
 *
 * px is RGB888, row by row from the top-left: pixel (x, y) starts at
 * px[(y * KEY_IMAGE_SIZE + x) * 3].
 */
typedef struct {
    uint8_t px[KEY_IMAGE_SIZE * KEY_IMAGE_SIZE * 3];
} key_image_t;

/* Set every pixel of img to color. Does nothing if img is NULL. */
void key_image_fill(key_image_t *img, rgb_t color);

/*
 * Read the pixel at (x, y).
 *
 * Returns {0, 0, 0} if img is NULL or x/y is outside the image.
 */
rgb_t key_image_get(const key_image_t *img, int x, int y);

/*
 * Pick a text color that reads well on bg.
 *
 * Uses luminance L = (299*R + 587*G + 114*B) / 1000: black for L >= 128,
 * white otherwise.
 */
rgb_t key_image_text_color(rgb_t bg);

/*
 * Draw bg plus a short label of 1 to 3 lines, centered.
 *
 * Lines are split on '\n'. At most 3 lines are used and at most
 * KEY_IMAGE_SIZE / (8 * scale) characters per line, where the scale is 2 when
 * there are at most 2 lines of at most 4 characters each, and 1 otherwise.
 * Longer lines are cut off and extra lines dropped. Characters outside
 * 0x20..0x7E are drawn as '?'.
 *
 * Returns 0 if the whole label was drawn, 1 if anything was truncated, and -1
 * (drawing nothing) if img is NULL. A NULL or empty label draws just bg and
 * returns 0.
 */
int key_image_render(key_image_t *img, rgb_t bg, const char *label);

/*
 * Rotate the image 180 degrees in place: the pixel at (x, y) moves to
 * (71 - x, 71 - y). Does nothing if img is NULL.
 */
void key_image_rotate_180(key_image_t *img);

#ifdef __cplusplus
}
#endif

#endif /* KEY_IMAGE_H */
