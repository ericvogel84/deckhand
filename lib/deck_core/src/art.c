#include "art.h"

#include <stddef.h>
#include <string.h>

/* First source column/row (within the crop) of output column/row index. */
static uint32_t box_start(const art_scaler_t *s, uint32_t index)
{
    return index * s->side / ART_SIZE;
}

/* One past the last source column/row of output column/row index. */
static uint32_t box_end(const art_scaler_t *s, uint32_t index)
{
    const uint32_t start = box_start(s, index);
    const uint32_t end = (index + 1) * s->side / ART_SIZE;

    return end > start + 1 ? end : start + 1;
}

/*
 * Sum one source row into the per-output-column boxes. In upscale mode the
 * sums are overwritten (one source row feeds several output rows); otherwise
 * they accumulate into the current output row.
 */
static void scan_row(art_scaler_t *s, const uint8_t *rgb)
{
    for (uint32_t ox = 0; ox < ART_SIZE; ox++) {
        const uint32_t x0 = s->crop_x + box_start(s, ox);
        const uint32_t x1 = s->crop_x + box_end(s, ox);
        uint32_t sum[3] = {0, 0, 0};

        for (uint32_t x = x0; x < x1; x++) {
            const uint8_t *px = &rgb[(size_t)x * 3];
            sum[0] += px[0];
            sum[1] += px[1];
            sum[2] += px[2];
        }

        if (s->upscale) {
            s->sums[ox][0] = sum[0];
            s->sums[ox][1] = sum[1];
            s->sums[ox][2] = sum[2];
        } else {
            s->sums[ox][0] += sum[0];
            s->sums[ox][1] += sum[1];
            s->sums[ox][2] += sum[2];
        }
    }
}

/* Write the current output row as the rounded average of its sums. */
static void write_current_row(art_scaler_t *s)
{
    for (uint32_t ox = 0; ox < ART_SIZE; ox++) {
        const uint32_t total = s->rows * s->col_count[ox];

        if (total == 0) {
            continue;
        }
        uint8_t *px = &s->out[(s->out_row * ART_SIZE + ox) * 3];
        for (int c = 0; c < 3; c++) {
            px[c] = (uint8_t)((s->sums[ox][c] + total / 2) / total);
        }
    }
    s->written++;
}

static void clear_sums(art_scaler_t *s)
{
    memset(s->sums, 0, sizeof s->sums);
}

int art_scaler_begin(art_scaler_t *s, uint32_t src_w, uint32_t src_h, uint8_t *out)
{
    if (s == NULL || out == NULL) {
        return -1;
    }
    if (src_w == 0 || src_h == 0 || src_w > ART_MAX_SOURCE || src_h > ART_MAX_SOURCE) {
        return -1;
    }

    memset(s, 0, sizeof *s);
    s->src_w = src_w;
    s->src_h = src_h;
    s->side = src_w < src_h ? src_w : src_h;
    s->crop_x = (src_w - s->side) / 2;
    s->crop_y = (src_h - s->side) / 2;
    s->out = out;
    s->upscale = s->side < ART_SIZE;

    for (uint32_t ox = 0; ox < ART_SIZE; ox++) {
        s->col_count[ox] = (uint16_t)(box_end(s, ox) - box_start(s, ox));
    }
    return 0;
}

void art_scaler_row(art_scaler_t *s, uint32_t y, const uint8_t *rgb)
{
    if (s == NULL || rgb == NULL) {
        return;
    }
    if (y >= s->src_h) {
        return;
    }
    if (s->have_last && y <= s->last_row) {
        return;
    }
    s->have_last = true;
    s->last_row = y;

    if (y < s->crop_y) {
        return;
    }
    const uint32_t cy = y - s->crop_y;
    if (cy >= s->side) {
        return;
    }

    if (s->upscale) {
        /* Advance past output rows whose only source row never arrived. */
        while (s->out_row < ART_SIZE && box_start(s, s->out_row) < cy) {
            s->out_row++;
        }
        if (s->out_row >= ART_SIZE || box_start(s, s->out_row) != cy) {
            return;
        }
        scan_row(s, rgb);
        s->rows = 1;
        while (s->out_row < ART_SIZE && box_start(s, s->out_row) == cy) {
            write_current_row(s);
            s->out_row++;
        }
        return;
    }

    /* Downscale: close any output rows the missing source rows left behind. */
    while (s->out_row < ART_SIZE && cy >= box_end(s, s->out_row)) {
        if (s->rows > 0) {
            write_current_row(s);
            clear_sums(s);
            s->rows = 0;
        }
        s->out_row++;
    }
    if (s->out_row >= ART_SIZE) {
        return;
    }

    scan_row(s, rgb);
    s->rows++;
    if (cy + 1 == box_end(s, s->out_row)) {
        write_current_row(s);
        clear_sums(s);
        s->rows = 0;
        s->out_row++;
    }
}

int art_scaler_finish(art_scaler_t *s)
{
    if (s == NULL) {
        return -1;
    }

    if (!s->upscale && s->out_row < ART_SIZE && s->rows > 0) {
        write_current_row(s);
        clear_sums(s);
        s->rows = 0;
        s->out_row++;
    }
    return s->written == ART_SIZE ? 0 : -1;
}
