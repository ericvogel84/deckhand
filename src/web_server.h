#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "deck_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * T-021: the settings page and JSON API the device serves on the home network.
 *
 * The same URLs, status codes and JSON as the Mac dev server
 * (tools/webdev/webdev.c), on top of ESP-IDF's esp_http_server:
 *   GET  /              settings.html
 *   GET  /settings.js   settings.js
 *   GET  /api/config    the settings, never the token or Wi-Fi password
 *   POST /api/config    validate, then save and restart (settings_store_apply)
 *   POST /api/press     what a key press would do
 *   GET  /api/state     one entity's state from Home Assistant
 *   GET  /api/entities  not implemented yet (T-021b)
 *
 * The settings (including the secrets) are copied when the server starts.
 * They only change with a restart, and the caller starts the server after
 * loading them, so requests read the copy without a lock.
 *
 * Returns 0 when serving, -1 if the server could not start (logged).
 */
int web_server_start(const deck_config_t *config);

#ifdef __cplusplus
}
#endif

#endif /* WEB_SERVER_H */
