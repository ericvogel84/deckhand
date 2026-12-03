#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "deck_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* T-020: the device settings kept in NVS, so changes survive a reboot.
 * The text is the same format deck_config_parse() reads, stored as a blob
 * (including its NUL) together with the built-in hash it was seeded from.
 * The text holds the HA token and the Wi-Fi password: never log it. */

/* Init NVS (erase + retry on NO_FREE_PAGES / NEW_VERSION_FOUND). ESP_OK or the error. */
esp_err_t settings_store_init(void);

/* Read the saved text into text[size] (NUL-terminated) and its seed hash.
 * Returns 1 if found, 0 if nothing is saved, -1 on an error (logged) or if it doesn't fit. */
int settings_store_load(char *text, size_t size, uint32_t *seed_hash);

/* Save text + seed_hash (one nvs_commit). 0 on success, -1 on error (logged). */
int settings_store_save(const char *text, uint32_t seed_hash);

/* For T-021: format cfg (deck_config_format), save it keeping the current seed hash, then restart the
 * device ~1 s later (esp_timer one-shot -> esp_restart) so the HTTP reply can go out first.
 * Also clears the "setup requested" flag. 0 if saved and the restart is scheduled;
 * -1 on any error (nothing restarts). */
int settings_store_apply(const deck_config_t *cfg);

/* T-023b: the "setup requested" flag (key hold 1+15). Stored as NVS u8 "setup" in the deckhand
 * namespace and committed. 0 on success, -1 on error (logged). */
int settings_store_request_setup(bool on);

/* T-023b: true only when the flag is present and set; false when missing or unreadable. */
bool settings_store_setup_requested(void);

#ifdef __cplusplus
}
#endif

#endif /* SETTINGS_STORE_H */
