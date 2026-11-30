#include "streamdeck.h"

#include <limits.h>
#include <string.h>

#define SD_KEY_REPORT_ID     0x01
#define SD_IMAGE_REPORT_ID   0x02
#define SD_IMAGE_CMD_KEY_IMAGE 0x07
#define SD_FEATURE_REPORT_ID 0x03
#define SD_FEATURE_CMD_BRIGHTNESS 0x08
#define SD_FEATURE_CMD_RESET 0x02

/* First byte of the key states within a key report. */
#define SD_KEY_STATE_OFFSET  4

static void put_le16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value & 0xFF);
    dst[1] = (uint8_t)(value >> 8);
}

int sd_parse_key_report(const uint8_t *report, size_t len, bool pressed[SD_KEY_COUNT])
{
    if (report == NULL || pressed == NULL) {
        return -1;
    }
    if (len < SD_KEY_REPORT_MIN_SIZE || report[0] != SD_KEY_REPORT_ID) {
        return -1;
    }

    for (size_t key = 0; key < SD_KEY_COUNT; key++) {
        pressed[key] = report[SD_KEY_STATE_OFFSET + key] != 0;
    }
    return 0;
}

int sd_image_packet_count(size_t image_len)
{
    if (image_len == 0) {
        return -1;
    }

    size_t pages = image_len / SD_IMAGE_PAYLOAD_MAX;
    if (image_len % SD_IMAGE_PAYLOAD_MAX != 0) {
        pages++;
    }
    if (pages > (size_t)INT_MAX) {
        return -1;
    }
    return (int)pages;
}

int sd_build_image_packet(uint8_t key, const uint8_t *image, size_t image_len,
                          unsigned page, uint8_t *out, size_t out_size)
{
    if (image == NULL || out == NULL || image_len == 0 || key >= SD_KEY_COUNT) {
        return -1;
    }
    if (out_size < SD_IMAGE_REPORT_SIZE) {
        return -1;
    }

    int page_count = sd_image_packet_count(image_len);
    if (page_count < 0 || page >= (unsigned)page_count) {
        return -1;
    }

    size_t offset = (size_t)page * SD_IMAGE_PAYLOAD_MAX;
    size_t remaining = image_len - offset;
    size_t payload_len = remaining < SD_IMAGE_PAYLOAD_MAX ? remaining : SD_IMAGE_PAYLOAD_MAX;
    bool is_last = page == (unsigned)page_count - 1;

    memset(out, 0, SD_IMAGE_REPORT_SIZE);
    out[0] = SD_IMAGE_REPORT_ID;
    out[1] = SD_IMAGE_CMD_KEY_IMAGE;
    out[2] = key;
    out[3] = is_last ? 1 : 0;
    put_le16(&out[4], (uint16_t)payload_len);
    put_le16(&out[6], (uint16_t)page);
    memcpy(&out[SD_IMAGE_HEADER_SIZE], &image[offset], payload_len);

    return SD_IMAGE_REPORT_SIZE;
}

int sd_build_brightness_report(uint8_t percent, uint8_t *out, size_t out_size)
{
    if (out == NULL || out_size < SD_FEATURE_REPORT_SIZE) {
        return -1;
    }

    memset(out, 0, SD_FEATURE_REPORT_SIZE);
    out[0] = SD_FEATURE_REPORT_ID;
    out[1] = SD_FEATURE_CMD_BRIGHTNESS;
    out[2] = percent > 100 ? 100 : percent;

    return SD_FEATURE_REPORT_SIZE;
}

int sd_build_reset_report(uint8_t *out, size_t out_size)
{
    if (out == NULL || out_size < SD_FEATURE_REPORT_SIZE) {
        return -1;
    }

    memset(out, 0, SD_FEATURE_REPORT_SIZE);
    out[0] = SD_FEATURE_REPORT_ID;
    out[1] = SD_FEATURE_CMD_RESET;

    return SD_FEATURE_REPORT_SIZE;
}

int sd_diff_keys(const bool prev[SD_KEY_COUNT], const bool cur[SD_KEY_COUNT],
                 sd_key_event_t *events, size_t max_events)
{
    if (prev == NULL || cur == NULL) {
        return -1;
    }
    if (events == NULL) {
        return max_events == 0 ? 0 : -1;
    }

    size_t written = 0;
    for (size_t key = 0; key < SD_KEY_COUNT && written < max_events; key++) {
        if (prev[key] != cur[key]) {
            events[written].key = (uint8_t)key;
            events[written].pressed = cur[key];
            written++;
        }
    }
    return (int)written;
}
