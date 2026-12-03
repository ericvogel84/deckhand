#include "art_decode.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "art.h"
#include "../third_party/pngle/pngle.h"
#include "../third_party/tjpgd/tjpgd.h"

#define PNG_READ_CHUNK 1024u
#define JPEG_WORK_SIZE 6144u
#define JPEG_SCALED_MAX 512u

static art_alloc_fn s_alloc;
static art_free_fn s_free_fn;
static bool s_out_of_memory;

void art_decode_set_allocator(art_alloc_fn alloc, art_free_fn free_fn)
{
    if (alloc != NULL && free_fn != NULL) {
        s_alloc = alloc;
        s_free_fn = free_fn;
    } else {
        s_alloc = NULL;
        s_free_fn = NULL;
    }
}

void *art_decode_mem_alloc(size_t size)
{
    if (size == 0) {
        size = 1;
    }
    void *ptr = s_alloc != NULL ? s_alloc(size) : malloc(size);
    if (ptr == NULL) {
        s_out_of_memory = true;
    }
    return ptr;
}

void *art_decode_mem_calloc(size_t count, size_t size)
{
    if (size != 0 && count > SIZE_MAX / size) {
        s_out_of_memory = true;
        return NULL;
    }
    const size_t total = count * size;
    void *ptr = art_decode_mem_alloc(total);

    if (ptr != NULL) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void art_decode_mem_free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
    if (s_free_fn != NULL) {
        s_free_fn(ptr);
    } else {
        free(ptr);
    }
}

void art_decode_mem_reset(void)
{
    s_out_of_memory = false;
}

bool art_decode_mem_failed(void)
{
    return s_out_of_memory;
}

/* --- PNG (pngle) ------------------------------------------------------- */

typedef struct {
    art_scaler_t scaler;
    uint8_t *row;
    uint8_t *out;
    uint32_t width;
    uint32_t height;
    bool started;
    bool done;
    bool format_error;
} png_ctx_t;

static void png_on_init(pngle_t *pngle, uint32_t width, uint32_t height)
{
    png_ctx_t *ctx = pngle_get_user_data(pngle);
    pngle_ihdr_t *header = pngle_get_ihdr(pngle);

    if (ctx->started) {
        return;
    }
    if (header == NULL || header->interlace != 0 || width == 0 || height == 0 ||
        width > ART_MAX_SOURCE || height > ART_MAX_SOURCE) {
        ctx->format_error = true;
        return;
    }
    if (art_scaler_begin(&ctx->scaler, width, height, ctx->out) != 0) {
        ctx->format_error = true;
        return;
    }
    ctx->row = art_decode_mem_alloc((size_t)width * 3);
    if (ctx->row == NULL) {
        return;
    }
    ctx->width = width;
    ctx->height = height;
    ctx->started = true;
}

static void png_on_draw(pngle_t *pngle, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        const uint8_t rgba[4])
{
    png_ctx_t *ctx = pngle_get_user_data(pngle);

    if (!ctx->started || ctx->row == NULL || ctx->format_error) {
        return;
    }

    const uint32_t alpha = rgba[3];
    for (uint32_t row = 0; row < h; row++) {
        const uint32_t py = y + row;

        if (py >= ctx->height) {
            continue;
        }
        for (uint32_t col = 0; col < w; col++) {
            const uint32_t px = x + col;

            if (px >= ctx->width) {
                continue;
            }
            uint8_t *dst = &ctx->row[(size_t)px * 3];
            dst[0] = (uint8_t)((uint32_t)rgba[0] * alpha / 255u);
            dst[1] = (uint8_t)((uint32_t)rgba[1] * alpha / 255u);
            dst[2] = (uint8_t)((uint32_t)rgba[2] * alpha / 255u);
        }
    }

    if (x + w >= ctx->width) {
        art_scaler_row(&ctx->scaler, y + h - 1, ctx->row);
    }
}

static void png_on_done(pngle_t *pngle)
{
    png_ctx_t *ctx = pngle_get_user_data(pngle);

    ctx->done = true;
}

static int png_failure(const png_ctx_t *ctx)
{
    if (ctx->format_error) {
        return ART_ERR_FORMAT;
    }
    if (art_decode_mem_failed()) {
        return ART_ERR_MEMORY;
    }
    return ART_ERR_READ;
}

/* Feed the sniffed bytes and then the stream, keeping pngle's leftovers. */
static int png_stream(pngle_t *pngle, png_ctx_t *ctx, art_read_fn read, void *read_ctx,
                      const uint8_t *sniff, size_t sniff_len)
{
    int fed = pngle_feed(pngle, sniff, sniff_len);

    if (fed < 0) {
        return png_failure(ctx);
    }
    if ((size_t)fed != sniff_len) {
        return ART_ERR_READ;
    }

    uint8_t buf[PNG_READ_CHUNK];
    size_t len = 0;
    bool eof = false;

    while (!ctx->done) {
        if (!eof && len < sizeof buf) {
            const int got = read(read_ctx, buf + len, sizeof buf - len);

            if (got < 0) {
                return ART_ERR_READ;
            }
            if (got == 0) {
                eof = true;
            } else {
                len += (size_t)got;
            }
        }
        if (len > 0) {
            fed = pngle_feed(pngle, buf, len);
            if (fed < 0) {
                return png_failure(ctx);
            }
            if (fed == 0 && (eof || len == sizeof buf)) {
                return png_failure(ctx);
            }
            memmove(buf, buf + fed, len - (size_t)fed);
            len -= (size_t)fed;
        }
        if (ctx->format_error) {
            return ART_ERR_FORMAT;
        }
        if (eof && len == 0) {
            break;
        }
    }

    return ctx->done ? ART_OK : ART_ERR_READ;
}

static int decode_png(art_read_fn read, void *read_ctx, const uint8_t *sniff, size_t sniff_len,
                      uint8_t *out)
{
    pngle_t *pngle = pngle_new();

    if (pngle == NULL) {
        return ART_ERR_MEMORY;
    }

    png_ctx_t ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.out = out;

    pngle_set_user_data(pngle, &ctx);
    pngle_set_init_callback(pngle, png_on_init);
    pngle_set_draw_callback(pngle, png_on_draw);
    pngle_set_done_callback(pngle, png_on_done);

    int status = png_stream(pngle, &ctx, read, read_ctx, sniff, sniff_len);

    if (status == ART_OK && ctx.row == NULL) {
        status = art_decode_mem_failed() ? ART_ERR_MEMORY : ART_ERR_READ;
    }
    if (status == ART_OK && art_scaler_finish(&ctx.scaler) != 0) {
        status = ART_ERR_READ;
    }

    art_decode_mem_free(ctx.row);
    pngle_destroy(pngle);
    return status;
}

/* --- JPEG (TJpgDec) ---------------------------------------------------- */

typedef struct {
    art_read_fn read;
    void *read_ctx;
    const uint8_t *sniff;
    size_t sniff_len;
    size_t sniff_pos;
    art_scaler_t scaler;
    uint8_t *band;
    uint32_t scaled_w;
    uint32_t scaled_h;
    uint32_t band_rows;
    uint32_t band_top;
    bool band_open;
} jpeg_ctx_t;

/* Fill buf completely (or until the data ends), replaying sniffed bytes first. */
static size_t jpeg_fill(jpeg_ctx_t *ctx, uint8_t *buf, size_t len)
{
    size_t got = 0;

    if (ctx->sniff_pos < ctx->sniff_len) {
        size_t n = ctx->sniff_len - ctx->sniff_pos;

        if (n > len) {
            n = len;
        }
        memcpy(buf, ctx->sniff + ctx->sniff_pos, n);
        ctx->sniff_pos += n;
        got = n;
    }
    while (got < len) {
        const int n = ctx->read(ctx->read_ctx, buf + got, len - got);

        if (n <= 0) {
            break;
        }
        got += (size_t)n;
    }
    return got;
}

/* TJpgDec asks for exactly n bytes, or with a NULL buffer to skip n bytes. */
static size_t jpeg_read(JDEC *jd, uint8_t *buf, size_t len)
{
    jpeg_ctx_t *ctx = jd->device;

    if (len == 0) {
        return 0;
    }
    if (buf != NULL) {
        return jpeg_fill(ctx, buf, len);
    }

    uint8_t discard[128];
    size_t skipped = 0;

    while (skipped < len) {
        size_t n = len - skipped;

        if (n > sizeof discard) {
            n = sizeof discard;
        }
        n = jpeg_fill(ctx, discard, n);
        if (n == 0) {
            break;
        }
        skipped += n;
    }
    return skipped;
}

static uint8_t jpeg_pick_scale(uint32_t width, uint32_t height)
{
    uint8_t best = 0;

    for (uint8_t scale = 0; scale <= 3; scale++) {
        if ((width >> scale) >= ART_SIZE && (height >> scale) >= ART_SIZE) {
            best = scale;
        }
    }
    return best;
}

static void jpeg_flush_band(jpeg_ctx_t *ctx)
{
    if (!ctx->band_open) {
        return;
    }
    for (uint32_t row = 0; row < ctx->band_rows; row++) {
        const uint32_t y = ctx->band_top + row;

        if (y >= ctx->scaled_h) {
            break;
        }
        art_scaler_row(&ctx->scaler, y, ctx->band + (size_t)row * ctx->scaled_w * 3);
    }
    ctx->band_open = false;
}

static int jpeg_output(JDEC *jd, void *bitmap, JRECT *rect)
{
    jpeg_ctx_t *ctx = jd->device;
    const uint8_t *src = bitmap;
    const uint32_t w = (uint32_t)(rect->right - rect->left) + 1;
    const uint32_t h = (uint32_t)(rect->bottom - rect->top) + 1;

    if (ctx->band == NULL) {
        return 0;
    }
    if (!ctx->band_open || rect->top != ctx->band_top) {
        jpeg_flush_band(ctx);
        ctx->band_top = rect->top;
        ctx->band_open = true;
    }
    for (uint32_t row = 0; row < h && row < ctx->band_rows; row++) {
        memcpy(ctx->band + ((size_t)row * ctx->scaled_w + rect->left) * 3,
               src + (size_t)row * w * 3, (size_t)w * 3);
    }
    if ((uint32_t)rect->right + 1 >= ctx->scaled_w) {
        jpeg_flush_band(ctx);
    }
    return 1;
}

static int jpeg_failure(JRESULT result)
{
    switch (result) {
    case JDR_INP:
    case JDR_INTR:
        return ART_ERR_READ;
    case JDR_MEM1:
    case JDR_MEM2:
        return ART_ERR_MEMORY;
    default:
        return ART_ERR_FORMAT;
    }
}

static int decode_jpeg(art_read_fn read, void *read_ctx, const uint8_t *sniff, size_t sniff_len,
                       uint8_t *out)
{
    jpeg_ctx_t ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.read = read;
    ctx.read_ctx = read_ctx;
    ctx.sniff = sniff;
    ctx.sniff_len = sniff_len;

    uint8_t *pool = art_decode_mem_alloc(JPEG_WORK_SIZE);

    if (pool == NULL) {
        return ART_ERR_MEMORY;
    }

    JDEC jd;
    JRESULT result = jd_prepare(&jd, jpeg_read, pool, JPEG_WORK_SIZE, &ctx);

    if (result != JDR_OK) {
        art_decode_mem_free(pool);
        return jpeg_failure(result);
    }
    if (jd.width == 0 || jd.height == 0 || jd.width > ART_MAX_SOURCE ||
        jd.height > ART_MAX_SOURCE) {
        art_decode_mem_free(pool);
        return ART_ERR_FORMAT;
    }

    const uint8_t scale = jpeg_pick_scale(jd.width, jd.height);
    const uint32_t scaled_w = (uint32_t)jd.width >> scale;
    const uint32_t scaled_h = (uint32_t)jd.height >> scale;
    uint32_t band_rows = ((uint32_t)jd.msy * 8u) >> scale;

    if (scaled_w == 0 || scaled_h == 0 || scaled_w > JPEG_SCALED_MAX) {
        art_decode_mem_free(pool);
        return ART_ERR_FORMAT;
    }
    if (band_rows == 0) {
        band_rows = 1;
    }
    if (art_scaler_begin(&ctx.scaler, scaled_w, scaled_h, out) != 0) {
        art_decode_mem_free(pool);
        return ART_ERR_FORMAT;
    }

    ctx.scaled_w = scaled_w;
    ctx.scaled_h = scaled_h;
    ctx.band_rows = band_rows;
    ctx.band = art_decode_mem_alloc((size_t)scaled_w * band_rows * 3);
    if (ctx.band == NULL) {
        art_decode_mem_free(pool);
        return ART_ERR_MEMORY;
    }

    result = jd_decomp(&jd, jpeg_output, scale);
    jpeg_flush_band(&ctx);
    art_decode_mem_free(ctx.band);
    art_decode_mem_free(pool);

    if (result != JDR_OK) {
        return jpeg_failure(result);
    }
    if (art_scaler_finish(&ctx.scaler) != 0) {
        return ART_ERR_READ;
    }
    return ART_OK;
}

/* --- entry point ------------------------------------------------------- */

static const uint8_t png_signature[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };

enum { FORMAT_PNG = 1, FORMAT_JPEG };

static int sniff_format(art_read_fn read, void *read_ctx, uint8_t *buf, size_t *len)
{
    size_t got = 0;

    while (got < sizeof png_signature) {
        const int n = read(read_ctx, buf + got, sizeof png_signature - got);

        if (n < 0) {
            return ART_ERR_READ;
        }
        if (n == 0) {
            break;
        }
        got += (size_t)n;
    }
    *len = got;

    if (got == 0) {
        return ART_ERR_READ;
    }
    if (got == sizeof png_signature && memcmp(buf, png_signature, sizeof png_signature) == 0) {
        return FORMAT_PNG;
    }
    if (got >= 2 && buf[0] == 0xFF && buf[1] == 0xD8) {
        return FORMAT_JPEG;
    }
    if (got < sizeof png_signature && memcmp(buf, png_signature, got) == 0) {
        return ART_ERR_READ;
    }
    return ART_ERR_FORMAT;
}

int art_decode(art_read_fn read, void *ctx, uint8_t *out)
{
    if (read == NULL || out == NULL) {
        return -1;
    }

    art_decode_mem_reset();

    uint8_t sniff[8];
    size_t sniff_len = 0;
    const int format = sniff_format(read, ctx, sniff, &sniff_len);

    if (format < 0) {
        return format;
    }
    if (format == FORMAT_PNG) {
        return decode_png(read, ctx, sniff, sniff_len, out);
    }
    return decode_jpeg(read, ctx, sniff, sniff_len, out);
}
