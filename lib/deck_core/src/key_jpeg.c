#include "key_jpeg.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
/*
 * The vendored encoder logs with puts() only on platforms it knows; on ESP-IDF
 * it warns that tje_log is undefined. NDEBUG, as the header itself suggests,
 * drops that debug logger (and the encoder's internal asserts).
 */
#ifndef NDEBUG
#define KEY_JPEG_SET_NDEBUG 1
#define NDEBUG 1
#endif
#define TJE_IMPLEMENTATION
#include "../third_party/tiny_jpeg.h"
#ifdef KEY_JPEG_SET_NDEBUG
#undef NDEBUG
#undef KEY_JPEG_SET_NDEBUG
#endif
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#define KEY_JPEG_QUALITY     3
#define KEY_JPEG_RGB_CHANNELS 3

/* Destination for the encoder's output chunks, with overflow tracking. */
typedef struct {
    uint8_t *buf;
    size_t size;
    size_t len;
    bool overflow;
} jpeg_sink_t;

static void jpeg_sink_write(void *context, void *data, int size)
{
    jpeg_sink_t *sink = (jpeg_sink_t *)context;

    if (size <= 0) {
        return;
    }

    size_t chunk = (size_t)size;
    if (sink->overflow || chunk > sink->size - sink->len) {
        sink->overflow = true;
        return;
    }

    memcpy(&sink->buf[sink->len], data, chunk);
    sink->len += chunk;
}

int key_image_to_jpeg(const key_image_t *img, uint8_t *out, size_t out_size, size_t *out_len)
{
    if (img == NULL || out == NULL || out_len == NULL) {
        return -1;
    }

    jpeg_sink_t sink = {
        .buf = out,
        .size = out_size,
        .len = 0,
        .overflow = false,
    };

    int encoded = tje_encode_with_func(jpeg_sink_write, &sink, KEY_JPEG_QUALITY,
                                       KEY_IMAGE_SIZE, KEY_IMAGE_SIZE, KEY_JPEG_RGB_CHANNELS,
                                       img->px);

    if (sink.overflow) {
        *out_len = 0;
        return -2;
    }
    if (!encoded) {
        *out_len = 0;
        return -3;
    }

    *out_len = sink.len;
    return 0;
}
