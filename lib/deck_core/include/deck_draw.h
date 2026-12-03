#ifndef DECK_DRAW_H
#define DECK_DRAW_H

#include <stddef.h>
#include <stdint.h>

#include "key_face.h"
#include "key_image.h"
#include "key_jpeg.h"
#include "streamdeck.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sends one finished report to the device. Return 0 on success, non-zero on failure. */
typedef int (*sd_write_fn)(void *ctx, const uint8_t *data, size_t len);

/* Scratch memory for drawing (~41 KB). Callers keep it static/global, never on a small stack. */
typedef struct {
    key_image_t image;
    uint8_t jpeg[KEY_JPEG_MAX_SIZE];
    uint8_t packet[SD_IMAGE_REPORT_SIZE];
} sd_draw_buf_t;

/*
 * Draw one key: render bg + label (key_image_render), rotate 180, encode JPEG,
 * then split into image packets (sd_build_image_packet) and call
 * write(ctx, packet, SD_IMAGE_REPORT_SIZE) once per packet, pages in order.
 *
 * Returns 0 on success.
 * Returns -1 (and calls write zero times) if buf or write is NULL or
 * key >= SD_KEY_COUNT.
 * Returns -2 if JPEG encoding fails (write not called).
 * Returns -3 if a write fails: stops immediately, does not send the remaining
 * packets.
 * A truncated label is NOT an error (draw what fits, return 0).
 */
int sd_draw_key(sd_draw_buf_t *buf, uint8_t key, rgb_t bg, const char *label,
                sd_write_fn write, void *ctx);

/*
 * Like sd_draw_key, but renders face with key_face_render(theme). Same return
 * codes as sd_draw_key; returns -1 (and calls write zero times) also when theme
 * or face is NULL. Truncated text is not an error.
 */
int sd_draw_face(sd_draw_buf_t *buf, uint8_t key, const key_theme_t *theme, const key_face_t *face,
                 sd_write_fn write, void *ctx);

/*
 * Demo palette for the M1 demo: returns color number (n % 6) of:
 * red {200,30,30}, green {30,160,60}, blue {30,80,200}, amber {255,180,0},
 * purple {140,50,180}, teal {0,150,150}.
 */
rgb_t sd_demo_color(unsigned n);

#ifdef __cplusplus
}
#endif

#endif /* DECK_DRAW_H */
