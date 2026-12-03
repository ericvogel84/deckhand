#ifndef ART_H
#define ART_H

#include <stdbool.h>
#include <stdint.h>

#include "key_tokens.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The picture fills the rounded key tile. */
#define ART_SIZE KEY_TILE_W
/* Widest/tallest source accepted (one row is streamed at a time). */
#define ART_MAX_SOURCE 4096

/*
 * Streaming box downscaler for album art (ADR-013): decoded source rows arrive
 * one at a time, in increasing y, and come out as a center-cropped
 * ART_SIZE x ART_SIZE RGB picture.
 *
 * out points at ART_SIZE * ART_SIZE * 3 bytes written by art_scaler_finish
 * (and by rows as they complete). The struct holds only the per-output-column
 * sums for the current output row, so it fits in at most 2 KB.
 */
typedef struct {
    uint32_t src_w;
    uint32_t src_h;
    uint32_t side;      /* min(src_w, src_h): the centered square's side */
    uint32_t crop_x;
    uint32_t crop_y;
    uint8_t *out;
    uint32_t last_row;  /* last accepted source row */
    bool have_last;
    bool upscale;       /* side < ART_SIZE: output rows share source rows */
    uint32_t out_row;   /* next output row to write */
    uint32_t rows;      /* source rows summed into the current output row */
    uint32_t written;   /* output rows written so far */
    uint16_t col_count[ART_SIZE];   /* source columns per output column */
    uint32_t sums[ART_SIZE][3];     /* per-output-column RGB sums */
} art_scaler_t;

/*
 * Start a picture from a src_w x src_h source, writing ART_SIZE x ART_SIZE
 * RGB pixels to out. Returns 0 on success, -1 for NULL s or out, a zero
 * size, or a size above ART_MAX_SOURCE.
 */
int art_scaler_begin(art_scaler_t *s, uint32_t src_w, uint32_t src_h, uint8_t *out);

/*
 * Feed source row y (src_w RGB pixels). Rows must arrive in increasing y
 * (0 .. src_h-1); a row that is not after the last accepted one, or is
 * >= src_h, is ignored. Rows outside the crop are accepted and skipped.
 * NULL s or rgb: no-op.
 */
void art_scaler_row(art_scaler_t *s, uint32_t y, const uint8_t *rgb);

/*
 * Write any output row still pending. Returns 0 only if all ART_SIZE output
 * rows were written, else -1 (the decode stopped early). -1 for NULL.
 */
int art_scaler_finish(art_scaler_t *s);

#ifdef __cplusplus
}
#endif

#endif /* ART_H */
