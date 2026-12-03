#ifndef SETUP_MODE_H
#define SETUP_MODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SETUP_PASSWORD_LEN 8
#define SETUP_SSID_MAX     16      /* incl. NUL */
#define SETUP_HOLD_MS      5000
#define SETUP_KEY_TEXT_MAX 16      /* incl. NUL, per key */

/* Password from random bytes: SETUP_PASSWORD_LEN chars, char i = ALPHABET[random[i] % 31] where ALPHABET is
 * "ABCDEFGHJKMNPQRSTUVWXYZ23456789" (no 0/O/1/I/L, upper case so it reads well on a key). out needs
 * SETUP_PASSWORD_LEN + 1. Returns 0, or -1 if random/out is NULL or random_len < SETUP_PASSWORD_LEN. */
int setup_password(const uint8_t *random, size_t random_len, char *out, size_t out_size);

/* "deckhand-XXXX" from the last two MAC bytes as upper-case hex (mac[4], mac[5]). -1 on NULL/too small. */
int setup_ssid(const uint8_t mac[6], char *out, size_t out_size);

/* Texts for the 15 keys while in setup mode (keys[0] = key 1, top-left). '\n' separates lines.
 *   key 1  "SETUP"          key 2  "JOIN\nWI-FI"      key 3  ssid first 8 chars   key 4  ssid rest ("" if none)
 *   key 6  "PASS-\nWORD"    key 7  password[0..3]     key 8  password[4..7]
 *   key 11 "OPEN"           key 12 "192.\n168.4.1"
 *   all other keys ""  (drawn blank)
 * Returns 0, or -1 for NULL args or an ssid/password that is not the expected length (ssid 1..15, password 8). */
int setup_key_texts(const char *ssid, const char *password, char keys[15][SETUP_KEY_TEXT_MAX]);

/* Keys 1 + 15 held together for SETUP_HOLD_MS. Call it on every key event AND periodically (the main loop tick),
 * since the hold completes with no new event. */
typedef struct {
    bool k1;
    bool k15;
    bool timing;
    bool fired;
    uint32_t since_ms;
} setup_hold_t;

void setup_hold_init(setup_hold_t *h);

/* pressed[] = current state of all 15 keys at now_ms. Returns true exactly once when both have been down
 * continuously for >= SETUP_HOLD_MS (with wrap-safe uint32 time math); releasing either key resets it, and it
 * can fire again after both were released. Any other key being down does not matter. */
bool setup_hold_update(setup_hold_t *h, const bool pressed[15], uint32_t now_ms);

/* True when a press of key (0-based) should run no action because it starts the 1 + 15 hold: key 1 pressed while
 * key 15 is down, or key 15 while key 1 is down. False for other keys, key >= 15 or NULL pressed. */
bool setup_combo_blocks_press(uint8_t key, const bool pressed[15]);

/* Boot choice: setup mode when the saved settings are unusable, have no Wi-Fi name, or the "setup requested" flag
 * (set by the key hold, cleared when settings are saved) is on. */
bool setup_needed(bool settings_ok, const char *wifi_ssid, bool setup_requested);

#ifdef __cplusplus
}
#endif

#endif /* SETUP_MODE_H */
