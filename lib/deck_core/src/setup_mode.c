#include "setup_mode.h"

#include <stdio.h>
#include <string.h>

/* No 0/O/1/I/L: they are hard to tell apart when read from a key. 31 characters, so `% 31` spreads well. */
#define SETUP_ALPHABET      "ABCDEFGHJKMNPQRSTUVWXYZ23456789"
#define SETUP_ALPHABET_LEN  31
#define SETUP_SSID_PREFIX   "deckhand-"
#define SETUP_SSID_PREFIX_LEN (sizeof(SETUP_SSID_PREFIX) - 1)
#define SETUP_SSID_HEX_LEN  4
#define SETUP_SSID_LEN      (SETUP_SSID_PREFIX_LEN + SETUP_SSID_HEX_LEN)
#define SETUP_PASSWORD_HALF 4   /* chars shown on each of keys 7 and 8 */
#define SETUP_SSID_HALF     8   /* chars shown on each of keys 3 and 4 */

int setup_password(const uint8_t *random, size_t random_len, char *out, size_t out_size)
{
    if (random == NULL || out == NULL || random_len < SETUP_PASSWORD_LEN ||
        out_size < SETUP_PASSWORD_LEN + 1) {
        return -1;
    }
    for (size_t i = 0; i < SETUP_PASSWORD_LEN; i++) {
        out[i] = SETUP_ALPHABET[random[i] % SETUP_ALPHABET_LEN];
    }
    out[SETUP_PASSWORD_LEN] = '\0';
    return 0;
}

int setup_ssid(const uint8_t mac[6], char *out, size_t out_size)
{
    if (mac == NULL || out == NULL || out_size < SETUP_SSID_LEN + 1) {
        return -1;
    }
    snprintf(out, out_size, SETUP_SSID_PREFIX "%02X%02X", (unsigned)mac[4], (unsigned)mac[5]);
    return 0;
}

/* Copy exactly len chars of src into dst (size bytes incl. NUL). Callers keep len < size. */
static void copy_span(char *dst, size_t size, const char *src, size_t len)
{
    if (len >= size) {
        len = size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void set_key(char keys[15][SETUP_KEY_TEXT_MAX], size_t key, const char *text)
{
    copy_span(keys[key], SETUP_KEY_TEXT_MAX, text, strlen(text));
}

int setup_key_texts(const char *ssid, const char *password, char keys[15][SETUP_KEY_TEXT_MAX])
{
    size_t ssid_len;
    size_t password_len;
    size_t ssid_first;
    size_t ssid_rest;

    if (ssid == NULL || password == NULL || keys == NULL) {
        return -1;
    }
    ssid_len = strlen(ssid);
    password_len = strlen(password);
    if (ssid_len < 1 || ssid_len >= SETUP_SSID_MAX ||
        password_len != SETUP_PASSWORD_LEN) {
        return -1;
    }

    for (size_t i = 0; i < 15; i++) {
        keys[i][0] = '\0';
    }

    set_key(keys, 0, "SETUP");
    set_key(keys, 1, "JOIN\nWI-FI");

    ssid_first = ssid_len < SETUP_SSID_HALF ? ssid_len : SETUP_SSID_HALF;
    ssid_rest = ssid_len > SETUP_SSID_HALF ? ssid_len - SETUP_SSID_HALF : 0;
    copy_span(keys[2], SETUP_KEY_TEXT_MAX, ssid, ssid_first);
    copy_span(keys[3], SETUP_KEY_TEXT_MAX, ssid + ssid_first, ssid_rest);

    set_key(keys, 5, "PASS-\nWORD");
    copy_span(keys[6], SETUP_KEY_TEXT_MAX, password, SETUP_PASSWORD_HALF);
    copy_span(keys[7], SETUP_KEY_TEXT_MAX, password + SETUP_PASSWORD_HALF, SETUP_PASSWORD_HALF);

    set_key(keys, 10, "OPEN");
    set_key(keys, 11, "192.\n168.4.1");

    return 0;
}

void setup_hold_init(setup_hold_t *h)
{
    if (h == NULL) {
        return;
    }
    h->k1 = false;
    h->k15 = false;
    h->timing = false;
    h->fired = false;
    h->since_ms = 0;
}

bool setup_combo_blocks_press(uint8_t key, const bool pressed[15])
{
    if (pressed == NULL) {
        return false;
    }
    return (key == 0 && pressed[14]) || (key == 14 && pressed[0]);
}

bool setup_hold_update(setup_hold_t *h, const bool pressed[15], uint32_t now_ms)
{
    if (h == NULL || pressed == NULL) {
        return false;
    }
    h->k1 = pressed[0];
    h->k15 = pressed[14];

    if (!(h->k1 && h->k15)) {
        h->timing = false;
        h->fired = false;
        h->since_ms = 0;
        return false;
    }
    if (!h->timing) {
        h->timing = true;
        h->fired = false;
        h->since_ms = now_ms;
        return false;
    }
    if (!h->fired && (uint32_t)(now_ms - h->since_ms) >= SETUP_HOLD_MS) {
        h->fired = true;
        return true;
    }
    return false;
}

bool setup_needed(bool settings_ok, const char *wifi_ssid, bool setup_requested)
{
    if (setup_requested || !settings_ok) {
        return true;
    }
    return wifi_ssid == NULL || wifi_ssid[0] == '\0';
}
