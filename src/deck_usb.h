#ifndef DECK_USB_H
#define DECK_USB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"

#include "esp_err.h"

#include "streamdeck.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * T-006: ESP32-S3 USB host glue for the Stream Deck MK.2 / Original V2.
 *
 * Threading rule: the blocking send functions (send_feature, write) must only
 * be called from a task, never from a USB callback and never from the USB
 * client task that runs the callbacks.
 */

/* Install the USB Host library and start its host-lib and client tasks. Call once. */
esp_err_t deck_usb_start(void);

/* True once a deck is opened and its HID interface is claimed. Waits up to timeout. */
bool deck_usb_wait_connected(TickType_t timeout);

/* Send a full HID feature report (including its report-ID first byte). 0 ok, -1 error. */
int deck_usb_send_feature(const uint8_t *report, size_t len);

/* sd_write_fn: send one image packet on the interrupt OUT endpoint. 0 ok, -1 error. */
int deck_usb_write(void *ctx, const uint8_t *data, size_t len);

/* Pop the latest key state report. Returns false on timeout. */
bool deck_usb_next_keys(bool pressed[SD_KEY_COUNT], TickType_t timeout);

#ifdef __cplusplus
}
#endif

#endif /* DECK_USB_H */
