#ifndef NET_WIFI_H
#define NET_WIFI_H

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * T-011: Wi-Fi station glue.
 *
 * Start the station and begin connecting. Call once; this returns after the
 * Wi-Fi stack has started, not after the network is connected.
 */
esp_err_t net_wifi_start(const char *ssid, const char *password);

/*
 * T-023b: setup mode. Start the Wi-Fi stack as AP+STA: the access point
 * deckhand-XXXX (WPA2, channel 1, up to 4 clients) on the default AP netif
 * (192.168.4.1), plus the station netif so /api/wifi/scan works.
 * Never connects the station. 0 when started, else the error (logged).
 */
esp_err_t net_wifi_start_setup(const char *ssid, const char *password);

/* True while the station has an IP address. */
bool net_wifi_is_connected(void);

#ifdef __cplusplus
}
#endif

#endif /* NET_WIFI_H */
