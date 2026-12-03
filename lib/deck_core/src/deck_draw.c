#include "deck_draw.h"

#define SD_DEMO_COLOR_COUNT 6

/* Rotate the rendered image, encode it, and send its packets in page order. */
static int send_rendered(sd_draw_buf_t *buf, uint8_t key, sd_write_fn write, void *ctx)
{
    key_image_rotate_180(&buf->image);

    size_t jpeg_len = 0;
    if (key_image_to_jpeg(&buf->image, buf->jpeg, sizeof buf->jpeg, &jpeg_len) != 0) {
        return -2;
    }

    int page_count = sd_image_packet_count(jpeg_len);
    if (page_count < 0) {
        return -2;
    }

    for (unsigned page = 0; page < (unsigned)page_count; page++) {
        int packet_len = sd_build_image_packet(key, buf->jpeg, jpeg_len, page,
                                               buf->packet, sizeof buf->packet);
        if (packet_len != SD_IMAGE_REPORT_SIZE) {
            return -2;
        }
        if (write(ctx, buf->packet, (size_t)packet_len) != 0) {
            return -3;
        }
    }

    return 0;
}

int sd_draw_key(sd_draw_buf_t *buf, uint8_t key, rgb_t bg, const char *label,
                sd_write_fn write, void *ctx)
{
    if (buf == NULL || write == NULL || key >= SD_KEY_COUNT) {
        return -1;
    }

    /* Truncation (1) is expected for long labels and is not an error. */
    if (key_image_render(&buf->image, bg, label) < 0) {
        return -1;
    }

    return send_rendered(buf, key, write, ctx);
}

int sd_draw_face(sd_draw_buf_t *buf, uint8_t key, const key_theme_t *theme, const key_face_t *face,
                 sd_write_fn write, void *ctx)
{
    if (buf == NULL || write == NULL || key >= SD_KEY_COUNT || theme == NULL || face == NULL) {
        return -1;
    }

    /* Truncation (1) is expected for long text and is not an error. */
    if (key_face_render(&buf->image, theme, face) < 0) {
        return -1;
    }

    return send_rendered(buf, key, write, ctx);
}

rgb_t sd_demo_color(unsigned n)
{
    static const rgb_t palette[SD_DEMO_COLOR_COUNT] = {
        {200, 30, 30},   /* red */
        {30, 160, 60},   /* green */
        {30, 80, 200},   /* blue */
        {255, 180, 0},   /* amber */
        {140, 50, 180},  /* purple */
        {0, 150, 150},   /* teal */
    };

    return palette[n % SD_DEMO_COLOR_COUNT];
}
