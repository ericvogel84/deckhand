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

/* True while the station has an IP address. */
bool net_wifi_is_connected(void);

#ifdef __cplusplus
}
#endif

#endif /* NET_WIFI_H */
