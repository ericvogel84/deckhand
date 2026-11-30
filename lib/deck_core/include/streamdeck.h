#ifndef STREAMDECK_H
#define STREAMDECK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Elgato Stream Deck MK.2 (original V2) USB HID identifiers. */
#define SD_VENDOR_ID              0x0FD9
#define SD_MK2_PRODUCT_ID         0x0080
/* Stream Deck "Original V2": same 15-key hardware and protocol as the MK.2. */
#define SD_ORIGINAL_V2_PRODUCT_ID 0x006D
#define SD_KEY_COUNT              15     /* 5 columns x 3 rows, index 0 = top-left, row by row */
#define SD_KEY_COLS               5
#define SD_KEY_ROWS               3
#define SD_KEY_IMAGE_SIZE         72     /* pixels, square */
#define SD_IMAGE_REPORT_SIZE      1024   /* every image packet is exactly this long */
#define SD_IMAGE_HEADER_SIZE      8
#define SD_IMAGE_PAYLOAD_MAX      (SD_IMAGE_REPORT_SIZE - SD_IMAGE_HEADER_SIZE)  /* 1016 */
#define SD_FEATURE_REPORT_SIZE    32
#define SD_KEY_REPORT_MIN_SIZE    (4 + SD_KEY_COUNT)  /* 19 */

/* One key changing state. pressed is the state after the change. */
typedef struct {
    uint8_t key;
    bool pressed;
} sd_key_event_t;

/*
 * Parse a key input report into per-key states.
 *
 * report[0] must be the key report ID (0x01); bytes 4..18 hold one byte per
 * key, where any non-zero value means pressed. Bytes after the key states are
 * ignored, since real reports are longer than the key data.
 *
 * Returns 0 and fills all SD_KEY_COUNT entries of pressed on success.
 * Returns -1 and leaves pressed untouched if report or pressed is NULL,
 * len is less than SD_KEY_REPORT_MIN_SIZE, or report[0] is not 0x01.
 */
int sd_parse_key_report(const uint8_t *report, size_t len, bool pressed[SD_KEY_COUNT]);

/*
 * Number of image packets needed to send an image of image_len bytes, i.e.
 * ceil(image_len / SD_IMAGE_PAYLOAD_MAX).
 *
 * Returns the packet count, or -1 if image_len is 0.
 */
int sd_image_packet_count(size_t image_len);

/*
 * Build packet number page (0-based) of the image for key.
 *
 * Writes exactly SD_IMAGE_REPORT_SIZE bytes: an 8 byte header
 * (report ID, set-image command, key, last-packet flag, payload length,
 * page number) followed by the payload slice and zero padding.
 *
 * Returns SD_IMAGE_REPORT_SIZE on success. Returns -1 and writes nothing if
 * image or out is NULL, image_len is 0, key is not a valid key index, page is
 * past the last packet of the image, or out_size is smaller than one packet.
 */
int sd_build_image_packet(uint8_t key, const uint8_t *image, size_t image_len,
                          unsigned page, uint8_t *out, size_t out_size);

/*
 * Build the brightness feature report for percent (clamped to 100).
 *
 * Writes SD_FEATURE_REPORT_SIZE bytes and returns that size on success.
 * Returns -1 and writes nothing if out is NULL or out_size is too small.
 */
int sd_build_brightness_report(uint8_t percent, uint8_t *out, size_t out_size);

/*
 * Build the reset feature report.
 *
 * Writes SD_FEATURE_REPORT_SIZE bytes and returns that size on success.
 * Returns -1 and writes nothing if out is NULL or out_size is too small.
 */
int sd_build_reset_report(uint8_t *out, size_t out_size);

/*
 * List the keys whose state changed between prev and cur, in ascending key
 * order, writing their new states to events.
 *
 * Returns the number of events written. If more than max_events keys changed,
 * the first max_events are written and max_events is returned. Returns -1 if
 * prev or cur is NULL, or if events is NULL while max_events is non-zero.
 */
int sd_diff_keys(const bool prev[SD_KEY_COUNT], const bool cur[SD_KEY_COUNT],
                 sd_key_event_t *events, size_t max_events);

#ifdef __cplusplus
}
#endif

#endif /* STREAMDECK_H */
