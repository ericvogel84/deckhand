#ifndef BOARD_OTG_H
#define BOARD_OTG_H

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ESP32-S3-USB-OTG board power/switch pins for the USB-A host port.
 *
 * Brings the host port up: battery boost off, host port powered from the
 * USB_DEV plug, 500 mA current limiter enabled, ESP32 USB D+/D- routed to the
 * USB-A host port, over-current pin configured as an input.
 *
 * Returns ESP_OK on success, or the first failing gpio_* error.
 */
esp_err_t board_otg_usb_host_power_on(void);

/* True while the host port's OVER_CURRENT pin reads high. */
bool board_otg_overcurrent(void);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_OTG_H */
