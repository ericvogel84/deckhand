#include "climate_page.h"

#include <stdio.h>
#include <string.h>

#include "key_assets.h"
#include "key_face.h"

#define DEGREE "\xC2\xB0"

static bool deadline_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static void copy_text(char *dst, size_t size, const char *src)
{
    size_t len;

    if (size == 0) {
        return;
    }
    len = strlen(src);
    if (len >= size) {
        len = size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static char lower_ascii(char ch)
{
    return (ch >= 'A' && ch <= 'Z') ? (char)(ch + ('a' - 'A')) : ch;
}

/* Uppercase an ASCII string into dst, truncating; dst_size is always greater than 0. */
static void copy_uppercased(char *dst, size_t size, const char *src)
{
    size_t i = 0;

    for (; src[i] != '\0' && i + 1 < size; i++) {
        const char ch = src[i];
        dst[i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - ('a' - 'A')) : ch;
    }
    dst[i] = '\0';
}

/* True when haystack contains needle, ignoring ASCII case. */
static bool contains_ci(const char *haystack, const char *needle)
{
    const size_t needle_len = strlen(needle);

    for (size_t i = 0; haystack[i] != '\0'; i++) {
        size_t j = 0;
        while (j < needle_len && haystack[i + j] != '\0' &&
               lower_ascii(haystack[i + j]) == lower_ascii(needle[j])) {
            j++;
        }
        if (j == needle_len) {
            return true;
        }
    }
    return false;
}

/* Round tenths of a degree to whole degrees, half away from zero. */
static int round_tenths(int x10)
{
    if (x10 >= 0) {
        return (x10 + 5) / 10;
    }
    return (x10 - 5) / 10;
}

/* "71" for whole values, "21.5" when there is a fraction. */
static void format_tenths(int x10, char *out, size_t size)
{
    const bool negative = x10 < 0;
    const int abs_value = negative ? -x10 : x10;
    const int whole = abs_value / 10;
    const int tenth = abs_value % 10;

    if (tenth == 0) {
        snprintf(out, size, "%s%d", negative ? "-" : "", whole);
    } else {
        snprintf(out, size, "%s%d.%d", negative ? "-" : "", whole, tenth);
    }
}

/* The whole part W and the ".5" style fraction F ("" when the tenths are 0). */
static void split_tenths(int x10, char *whole, size_t whole_size, char *fraction,
                         size_t fraction_size)
{
    const bool negative = x10 < 0;
    const int abs_value = negative ? -x10 : x10;
    const int tenth = abs_value % 10;

    snprintf(whole, whole_size, "%s%d", negative ? "-" : "", abs_value / 10);
    if (tenth == 0) {
        fraction[0] = '\0';
    } else {
        snprintf(fraction, fraction_size, ".%d", tenth);
    }
}

static int clamp_int(int value, int low, int high)
{
    if (value < low) {
        return low;
    }
    if (value > high) {
        return high;
    }
    return value;
}

static bool mode_is_heat(const char *mode)
{
    return strcmp(mode, "heat") == 0;
}

static bool mode_is_cool(const char *mode)
{
    return strcmp(mode, "cool") == 0;
}

static bool mode_is_auto(const char *mode)
{
    return strcmp(mode, "heat_cool") == 0 || strcmp(mode, "auto") == 0;
}

static bool mode_is_off(const char *mode)
{
    return strcmp(mode, "off") == 0;
}

static bool same_mode(const char *a, const char *b)
{
    if (strcmp(a, b) == 0) {
        return true;
    }
    return mode_is_auto(a) && mode_is_auto(b);
}

/* The page has a usable climate state (not the empty, zeroed one from before an update). */
static bool page_has_data(const climate_page_t *p)
{
    if (!p->have_state || p->state.mode[0] == '\0') {
        return false;
    }
    return strcmp(p->state.mode, "unavailable") != 0 && strcmp(p->state.mode, "unknown") != 0;
}

/* ---- shown (optimistic) values ---- */

static bool hold_live(bool held, uint32_t until_ms, uint32_t now_ms)
{
    return held && !deadline_reached(now_ms, until_ms);
}

static const char *shown_mode(const climate_page_t *p, uint32_t now_ms)
{
    if (hold_live(p->mode_held, p->mode_hold_until_ms, now_ms)) {
        return p->held_mode;
    }
    return p->state.mode;
}

static const char *shown_fan(const climate_page_t *p, uint32_t now_ms)
{
    if (hold_live(p->fan_held, p->fan_hold_until_ms, now_ms)) {
        return p->held_fan;
    }
    return p->state.fan_mode;
}

static const char *shown_preset(const climate_page_t *p, uint32_t now_ms)
{
    if (hold_live(p->preset_held, p->preset_hold_until_ms, now_ms)) {
        return p->held_preset;
    }
    return p->state.preset;
}

static bool shown_target(const climate_page_t *p, uint32_t now_ms, int *out)
{
    if (hold_live(p->target_held, p->target_hold_until_ms, now_ms)) {
        *out = p->held_target_x10;
        return true;
    }
    if (p->state.has_target) {
        *out = p->state.target_x10;
        return true;
    }
    return false;
}

static bool shown_low(const climate_page_t *p, uint32_t now_ms, int *out)
{
    if (hold_live(p->low_held, p->low_hold_until_ms, now_ms)) {
        *out = p->held_low_x10;
        return true;
    }
    if (p->state.has_low) {
        *out = p->state.low_x10;
        return true;
    }
    return false;
}

static bool shown_high(const climate_page_t *p, uint32_t now_ms, int *out)
{
    if (hold_live(p->high_held, p->high_hold_until_ms, now_ms)) {
        *out = p->held_high_x10;
        return true;
    }
    if (p->state.has_high) {
        *out = p->state.high_x10;
        return true;
    }
    return false;
}

static int shown_step(const climate_page_t *p)
{
    return p->state.step_x10 > 0 ? p->state.step_x10 : 1;
}

/* True when the shown mode and data give +/- something to change. */
static bool can_change_temperature(const climate_page_t *p, const char *mode, uint32_t now_ms)
{
    if (mode_is_heat(mode) || mode_is_cool(mode)) {
        int target;
        return shown_target(p, now_ms, &target);
    }
    if (mode_is_auto(mode)) {
        int low, high;
        return shown_low(p, now_ms, &low) && shown_high(p, now_ms, &high);
    }
    return false;
}

static bool has_mode(const ha_climate_t *state, const char *mode)
{
    for (uint8_t i = 0; i < state->mode_count; i++) {
        if (strcmp(state->modes[i], mode) == 0) {
            return true;
        }
    }
    return false;
}

/* The mode a bottom-row key selects, or NULL when the thermostat does not list it. */
static const char *mode_key_mode(const climate_page_t *p, int key)
{
    switch (key) {
    case 10:
        return has_mode(&p->state, "heat") ? "heat" : NULL;
    case 11:
        return has_mode(&p->state, "cool") ? "cool" : NULL;
    case 12:
        if (has_mode(&p->state, "heat_cool")) {
            return "heat_cool";
        }
        return has_mode(&p->state, "auto") ? "auto" : NULL;
    case 13:
        return has_mode(&p->state, "off") ? "off" : NULL;
    default:
        return NULL;
    }
}

static bool has_preset_options(const climate_page_t *p)
{
    for (uint8_t i = 0; i < p->state.preset_count; i++) {
        if (strcmp(p->state.presets[i], "none") != 0) {
            return true;
        }
    }
    return false;
}

static const char *first_preset_containing(const climate_page_t *p, const char *word)
{
    for (uint8_t i = 0; i < p->state.preset_count; i++) {
        if (contains_ci(p->state.presets[i], word)) {
            return p->state.presets[i];
        }
    }
    return NULL;
}

static const char *first_preset_not_none(const climate_page_t *p)
{
    for (uint8_t i = 0; i < p->state.preset_count; i++) {
        if (strcmp(p->state.presets[i], "none") != 0) {
            return p->state.presets[i];
        }
    }
    return NULL;
}

/* ---- commands ---- */

static void make_hvac_mode_cmd(const climate_page_t *p, const char *mode, climate_cmd_t *out)
{
    if (out == NULL) {
        return;
    }
    copy_text(out->service, sizeof out->service, "set_hvac_mode");
    snprintf(out->body, sizeof out->body, "{\"entity_id\":\"%s\",\"hvac_mode\":\"%s\"}",
             p->entity_id, mode);
}

static void make_fan_mode_cmd(const climate_page_t *p, const char *fan_mode, climate_cmd_t *out)
{
    if (out == NULL) {
        return;
    }
    copy_text(out->service, sizeof out->service, "set_fan_mode");
    snprintf(out->body, sizeof out->body, "{\"entity_id\":\"%s\",\"fan_mode\":\"%s\"}",
             p->entity_id, fan_mode);
}

static void make_preset_mode_cmd(const climate_page_t *p, const char *preset, climate_cmd_t *out)
{
    if (out == NULL) {
        return;
    }
    copy_text(out->service, sizeof out->service, "set_preset_mode");
    snprintf(out->body, sizeof out->body, "{\"entity_id\":\"%s\",\"preset_mode\":\"%s\"}",
             p->entity_id, preset);
}

static void make_temperature_cmd(const climate_page_t *p, bool auto_mode, int target_x10,
                                 int high_x10, climate_cmd_t *out)
{
    char first[16];
    char second[16];

    if (out == NULL) {
        return;
    }
    copy_text(out->service, sizeof out->service, "set_temperature");
    if (auto_mode) {
        format_tenths(target_x10, first, sizeof first);
        format_tenths(high_x10, second, sizeof second);
        snprintf(out->body, sizeof out->body,
                 "{\"entity_id\":\"%s\",\"target_temp_low\":%s,\"target_temp_high\":%s}",
                 p->entity_id, first, second);
    } else {
        format_tenths(target_x10, first, sizeof first);
        snprintf(out->body, sizeof out->body, "{\"entity_id\":\"%s\",\"temperature\":%s}",
                 p->entity_id, first);
    }
}

/* Send the waiting temperature change (if any) and hold what was sent. */
static bool send_pending_temperature(climate_page_t *p, uint32_t now_ms, climate_cmd_t *out)
{
    if (!p->temp_waiting) {
        return false;
    }
    p->temp_waiting = false;

    if (p->pending_auto) {
        make_temperature_cmd(p, true, p->pending_low_x10, p->pending_high_x10, out);
        p->held_low_x10 = p->pending_low_x10;
        p->low_held = true;
        p->low_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
        p->held_high_x10 = p->pending_high_x10;
        p->high_held = true;
        p->high_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
    } else {
        make_temperature_cmd(p, false, p->pending_target_x10, 0, out);
        p->held_target_x10 = p->pending_target_x10;
        p->target_held = true;
        p->target_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
    }
    return true;
}

/* ---- presses ---- */

static int press_temperature(climate_page_t *p, int direction, uint32_t now_ms)
{
    const char *mode = shown_mode(p, now_ms);
    const int step = shown_step(p);
    const int min = p->state.min_x10;
    const int max = p->state.max_x10;

    if (mode_is_heat(mode) || mode_is_cool(mode)) {
        int target;
        int next;

        if (!shown_target(p, now_ms, &target)) {
            return CP_NONE;
        }
        next = clamp_int(target + direction * step, min, max);
        if (next == target) {
            return CP_NONE;
        }

        p->held_target_x10 = next;
        p->target_held = true;
        p->target_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
        p->pending_auto = false;
        p->pending_target_x10 = next;
        p->temp_waiting = true;
        p->send_at_ms = now_ms + CLIMATE_SEND_DELAY_MS;
        return CP_NONE;
    }

    if (mode_is_auto(mode)) {
        int low;
        int high;

        if (!shown_low(p, now_ms, &low) || !shown_high(p, now_ms, &high)) {
            return CP_NONE;
        }

        if (!p->selected_cool) {
            const int limit = high - step;
            int next = clamp_int(low + direction * step, min, max);
            if (next > limit) {
                next = limit;
            }
            if (next < min) {
                next = min;
            }
            if (next > limit || next == low) {
                return CP_NONE;
            }
            p->held_low_x10 = next;
            p->low_held = true;
            p->low_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
            p->pending_low_x10 = next;
            p->pending_high_x10 = high;
        } else {
            const int limit = low + step;
            int next = clamp_int(high + direction * step, min, max);
            if (next < limit) {
                next = limit;
            }
            if (next > max) {
                next = max;
            }
            if (next < limit || next == high) {
                return CP_NONE;
            }
            p->held_high_x10 = next;
            p->high_held = true;
            p->high_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
            p->pending_low_x10 = low;
            p->pending_high_x10 = next;
        }

        p->pending_auto = true;
        p->temp_waiting = true;
        p->send_at_ms = now_ms + CLIMATE_SEND_DELAY_MS;
    }
    return CP_NONE;
}

static int press_mode_key(climate_page_t *p, int key, uint32_t now_ms, climate_cmd_t *out)
{
    const char *target = mode_key_mode(p, key);
    const char *mode = shown_mode(p, now_ms);

    if (target == NULL || same_mode(mode, target)) {
        return CP_NONE;
    }

    copy_text(p->held_mode, sizeof p->held_mode, target);
    p->mode_held = true;
    p->mode_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
    p->temp_waiting = false;   /* the new mode supersedes a waiting temperature */
    make_hvac_mode_cmd(p, target, out);
    return CP_SEND;
}

static int press_fan(climate_page_t *p, uint32_t now_ms, climate_cmd_t *out)
{
    const char *shown = shown_fan(p, now_ms);
    int index = -1;
    int next;

    if (p->state.fan_count == 0) {
        return CP_NONE;
    }
    for (uint8_t i = 0; i < p->state.fan_count; i++) {
        if (strcmp(p->state.fan_modes[i], shown) == 0) {
            index = (int)i;
        }
    }
    next = (index + 1) % p->state.fan_count;

    copy_text(p->held_fan, sizeof p->held_fan, p->state.fan_modes[next]);
    p->fan_held = true;
    p->fan_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
    make_fan_mode_cmd(p, p->held_fan, out);
    return CP_SEND;
}

static int press_eco(climate_page_t *p, uint32_t now_ms, climate_cmd_t *out)
{
    const char *mode = shown_mode(p, now_ms);
    const char *preset = shown_preset(p, now_ms);
    const char *chosen = NULL;

    if (!has_preset_options(p)) {
        return CP_NONE;
    }

    if (strcmp(preset, "none") != 0) {
        chosen = "none";
    } else {
        if (mode_is_heat(mode)) {
            chosen = first_preset_containing(p, "heat");
        } else if (mode_is_cool(mode)) {
            chosen = first_preset_containing(p, "cool");
        }
        if (chosen == NULL) {
            chosen = first_preset_not_none(p);
        }
    }
    if (chosen == NULL) {
        return CP_NONE;
    }

    copy_text(p->held_preset, sizeof p->held_preset, chosen);
    p->preset_held = true;
    p->preset_hold_until_ms = now_ms + CLIMATE_HOLD_MS;
    make_preset_mode_cmd(p, p->held_preset, out);
    return CP_SEND;
}

/* ---- public API ---- */

void climate_page_open(climate_page_t *p, const char *entity_id, uint32_t now_ms)
{
    if (p == NULL) {
        return;
    }
    memset(p, 0, sizeof *p);
    if (entity_id != NULL) {
        copy_text(p->entity_id, sizeof p->entity_id, entity_id);
    }
    p->last_touch_ms = now_ms;
}

void climate_page_update(climate_page_t *p, const ha_climate_t *c, uint32_t now_ms)
{
    (void)now_ms;

    if (p == NULL || c == NULL) {
        return;
    }
    p->state = *c;
    p->have_state = true;

    if (p->target_held && c->has_target && c->target_x10 == p->held_target_x10) {
        p->target_held = false;
    }
    if (p->low_held && c->has_low && c->low_x10 == p->held_low_x10) {
        p->low_held = false;
    }
    if (p->high_held && c->has_high && c->high_x10 == p->held_high_x10) {
        p->high_held = false;
    }
    if (p->mode_held && strcmp(c->mode, p->held_mode) == 0) {
        p->mode_held = false;
    }
    if (p->fan_held && strcmp(c->fan_mode, p->held_fan) == 0) {
        p->fan_held = false;
    }
    if (p->preset_held && strcmp(c->preset, p->held_preset) == 0) {
        p->preset_held = false;
    }
}

int climate_page_press(climate_page_t *p, int key, uint32_t now_ms, climate_cmd_t *out)
{
    const char *mode;

    if (p == NULL) {
        return CP_NONE;
    }
    if (key < 0 || key >= CLIMATE_PAGE_KEYS) {
        return CP_NONE;
    }
    p->last_touch_ms = now_ms;

    switch (key) {
    case 0:
        if (p->temp_waiting) {
            send_pending_temperature(p, now_ms, out);
            return CP_SEND | CP_CLOSE;
        }
        return CP_CLOSE;

    case 5:
        return press_temperature(p, -1, now_ms);
    case 9:
        return press_temperature(p, +1, now_ms);

    case 6:
    case 7:
    case 8:
        mode = shown_mode(p, now_ms);
        if (mode_is_auto(mode)) {
            if (key == 6) {
                p->selected_cool = false;
            } else if (key == 8) {
                p->selected_cool = true;
            } else {
                p->selected_cool = !p->selected_cool;
            }
        }
        return CP_NONE;

    case 4:
        return press_fan(p, now_ms, out);
    case 10:
    case 11:
    case 12:
    case 13:
        return press_mode_key(p, key, now_ms, out);
    case 14:
        return press_eco(p, now_ms, out);

    default:
        return CP_NONE;
    }
}

int climate_page_tick(climate_page_t *p, uint32_t now_ms, climate_cmd_t *out)
{
    int result = CP_NONE;

    if (p == NULL) {
        return CP_NONE;
    }

    if (p->temp_waiting && deadline_reached(now_ms, p->send_at_ms)) {
        if (send_pending_temperature(p, now_ms, out)) {
            result |= CP_SEND;
        }
    }

    if (deadline_reached(now_ms, p->last_touch_ms + CLIMATE_PAGE_IDLE_MS)) {
        result |= CP_CLOSE;
    }
    return result;
}

/* ---- faces ---- */

static void face_reset(key_face_look_t *face)
{
    memset(face, 0, sizeof *face);
    face->icon = KEY_FACE_NO_ICON;
}

static void middle_unavailable(key_face_look_t *out)
{
    for (int key = 6; key <= 8; key++) {
        out[key].kind = KEY_FACE_BIG;
        out[key].role = KEY_ROLE_NEUTRAL;
        out[key].unavailable = true;
    }
}

static void middle_heat_cool(const char *mode, int target_x10, key_face_look_t *out)
{
    const key_role_t role = mode_is_heat(mode) ? KEY_ROLE_LIGHT : KEY_ROLE_MEDIA;
    char whole[16];
    char fraction[8];
    char value[32];

    split_tenths(target_x10, whole, sizeof whole, fraction, sizeof fraction);
    snprintf(value, sizeof value, "%s" DEGREE, fraction);

    for (int key = 6; key <= 8; key++) {
        out[key].kind = KEY_FACE_BIG;
        out[key].role = role;
        out[key].active = true;
    }

    if (strlen(whole) == 2) {
        char first[2] = {whole[0], '\0'};
        copy_text(out[6].value, sizeof out[6].value, first);
        copy_text(out[7].value, sizeof out[7].value, whole + 1);
    } else {
        copy_text(out[6].value, sizeof out[6].value, whole);
    }
    copy_text(out[8].value, sizeof out[8].value, value);
    copy_text(out[8].label, sizeof out[8].label,
              mode_is_heat(mode) ? "HEAT TO" : "COOL TO");
}

static void middle_auto(const climate_page_t *p, int low_x10, int high_x10, key_face_look_t *out)
{
    char whole[16];
    char fraction[8];
    char value[32];

    split_tenths(low_x10, whole, sizeof whole, fraction, sizeof fraction);
    snprintf(value, sizeof value, "%s%s" DEGREE, whole, fraction);
    copy_text(out[6].value, sizeof out[6].value, value);
    out[6].kind = KEY_FACE_BIG;
    out[6].role = KEY_ROLE_LIGHT;
    out[6].active = !p->selected_cool;
    copy_text(out[6].label, sizeof out[6].label, "HEAT");

    out[7].kind = KEY_FACE_ACTION;
    out[7].role = KEY_ROLE_NEUTRAL;
    out[7].icon = KEY_ICON_SWAP;
    out[7].icon_only = true;

    split_tenths(high_x10, whole, sizeof whole, fraction, sizeof fraction);
    snprintf(value, sizeof value, "%s%s" DEGREE, whole, fraction);
    copy_text(out[8].value, sizeof out[8].value, value);
    out[8].kind = KEY_FACE_BIG;
    out[8].role = KEY_ROLE_MEDIA;
    out[8].active = p->selected_cool;
    copy_text(out[8].label, sizeof out[8].label, "COOL");
}

static void middle_off(key_face_look_t *out)
{
    static const char *const letters[3] = {"O", "F", "F"};

    for (int key = 6; key <= 8; key++) {
        out[key].kind = KEY_FACE_BIG;
        out[key].role = KEY_ROLE_NEUTRAL;
        copy_text(out[key].value, sizeof out[key].value, letters[key - 6]);
    }
}

static void mode_face(const climate_page_t *p, const char *shown, int key, key_face_look_t *out)
{
    const char *target = mode_key_mode(p, key);

    if (target == NULL) {
        out[key].kind = KEY_FACE_EMPTY;
        return;
    }

    out[key].kind = KEY_FACE_TOGGLE;
    switch (key) {
    case 10:
        out[key].icon = KEY_ICON_HEAT;
        out[key].role = KEY_ROLE_LIGHT;
        copy_text(out[key].label, sizeof out[key].label, "HEAT");
        break;
    case 11:
        out[key].icon = KEY_ICON_COOL;
        out[key].role = KEY_ROLE_MEDIA;
        copy_text(out[key].label, sizeof out[key].label, "COOL");
        break;
    case 12:
        out[key].icon = KEY_ICON_AUTO;
        out[key].role = KEY_ROLE_ENERGY;
        copy_text(out[key].label, sizeof out[key].label, "AUTO");
        break;
    default:
        out[key].icon = KEY_ICON_POWER;
        out[key].role = KEY_ROLE_NEUTRAL;
        copy_text(out[key].label, sizeof out[key].label, "OFF");
        break;
    }
    out[key].active = same_mode(shown, target);
    out[key].accent = !out[key].active;   /* inactive modes keep their color (owner's mock-up) */
}

void climate_page_faces(const climate_page_t *p, uint32_t now_ms, key_face_look_t out[CLIMATE_PAGE_KEYS])
{
    const char *mode;

    if (out == NULL) {
        return;
    }
    for (int key = 0; key < CLIMATE_PAGE_KEYS; key++) {
        face_reset(&out[key]);
        out[key].kind = KEY_FACE_EMPTY;
    }
    if (p == NULL) {
        return;
    }

    /* Key 0: Back, the only key that works before the first update. */
    out[0].kind = KEY_FACE_ACTION;
    out[0].role = KEY_ROLE_NEUTRAL;
    out[0].icon = KEY_ICON_BACK;
    copy_text(out[0].label, sizeof out[0].label, "BACK");

    if (!page_has_data(p)) {
        out[1].kind = KEY_FACE_WEATHER;
        out[1].role = KEY_ROLE_NEUTRAL;
        out[1].icon = KEY_ICON_THERMOSTAT;
        out[1].unavailable = true;
        copy_text(out[1].label, sizeof out[1].label, "INSIDE");

        out[2].kind = KEY_FACE_WEATHER;
        out[2].role = KEY_ROLE_MEDIA;
        out[2].icon = KEY_ICON_HUMIDITY;
        out[2].unavailable = true;
        copy_text(out[2].label, sizeof out[2].label, "HUMIDITY");

        out[3].kind = KEY_FACE_TOGGLE;
        out[3].role = KEY_ROLE_NEUTRAL;
        out[3].icon = KEY_ICON_THERMOSTAT;
        out[3].unavailable = true;
        copy_text(out[3].label, sizeof out[3].label, "IDLE");

        middle_unavailable(out);

        for (int key = 5; key <= 9; key += 4) {
            out[key].kind = KEY_FACE_ACTION;
            out[key].role = key == 5 ? KEY_ROLE_MEDIA : KEY_ROLE_LIGHT;
            out[key].icon = key == 5 ? KEY_ICON_MINUS : KEY_ICON_PLUS;
            out[key].icon_only = true;
            out[key].accent = true;
            out[key].unavailable = true;
        }
        return;
    }

    mode = shown_mode(p, now_ms);

    /* Key 1: the inside temperature. */
    out[1].kind = KEY_FACE_WEATHER;
    out[1].role = KEY_ROLE_NEUTRAL;
    out[1].icon = KEY_ICON_THERMOSTAT;
    copy_text(out[1].label, sizeof out[1].label, "INSIDE");
    if (p->state.has_current) {
        snprintf(out[1].value, sizeof out[1].value, "%d" DEGREE,
                 round_tenths(p->state.current_x10));
    } else {
        out[1].unavailable = true;
    }

    /* Key 2: humidity. */
    out[2].kind = KEY_FACE_WEATHER;
    out[2].role = KEY_ROLE_MEDIA;
    out[2].icon = KEY_ICON_HUMIDITY;
    copy_text(out[2].label, sizeof out[2].label, "HUMIDITY");
    if (p->state.has_humidity) {
        snprintf(out[2].value, sizeof out[2].value, "%d%%", p->state.humidity);
    } else {
        out[2].unavailable = true;
    }

    /* Key 3: what the thermostat is doing. */
    out[3].kind = KEY_FACE_TOGGLE;
    if (strcmp(p->state.action, "heating") == 0) {
        out[3].role = KEY_ROLE_LIGHT;
        out[3].icon = KEY_ICON_HEAT;
        out[3].active = true;
        copy_text(out[3].label, sizeof out[3].label, "HEATING");
    } else if (strcmp(p->state.action, "cooling") == 0) {
        out[3].role = KEY_ROLE_MEDIA;
        out[3].icon = KEY_ICON_COOL;
        out[3].active = true;
        copy_text(out[3].label, sizeof out[3].label, "COOLING");
    } else {
        out[3].role = KEY_ROLE_NEUTRAL;
        out[3].icon = KEY_ICON_THERMOSTAT;
        copy_uppercased(out[3].label, sizeof out[3].label,
                        p->state.action[0] != '\0' ? p->state.action : "idle");
    }

    /* Key 4: the fan mode cycles. */
    if (p->state.fan_count > 0) {
        out[4].kind = KEY_FACE_TOGGLE;
        out[4].role = KEY_ROLE_NEUTRAL;
        out[4].icon = KEY_ICON_FAN;
        copy_uppercased(out[4].label, sizeof out[4].label, shown_fan(p, now_ms));
    }

    /* Keys 5 and 9: minus and plus. */
    for (int key = 5; key <= 9; key += 4) {
        out[key].kind = KEY_FACE_ACTION;
        out[key].role = key == 5 ? KEY_ROLE_MEDIA : KEY_ROLE_LIGHT;
        out[key].icon = key == 5 ? KEY_ICON_MINUS : KEY_ICON_PLUS;
        out[key].icon_only = true;
        out[key].accent = true;
        out[key].unavailable = !can_change_temperature(p, mode, now_ms);
    }

    /* Keys 6..8: the target, or what "OFF" means. */
    if (mode_is_off(mode)) {
        middle_off(out);
    } else if (mode_is_heat(mode) || mode_is_cool(mode)) {
        int target;
        if (shown_target(p, now_ms, &target)) {
            middle_heat_cool(mode, target, out);
        } else {
            middle_unavailable(out);
        }
    } else if (mode_is_auto(mode)) {
        int low;
        int high;
        if (shown_low(p, now_ms, &low) && shown_high(p, now_ms, &high)) {
            middle_auto(p, low, high, out);
        } else {
            middle_unavailable(out);
        }
    } else {
        middle_unavailable(out);
    }

    /* Keys 10..13: the modes the thermostat lists. */
    for (int key = 10; key <= 13; key++) {
        mode_face(p, mode, key, out);
    }

    /* Key 14: eco, the preset toggle. */
    if (has_preset_options(p)) {
        const char *preset = shown_preset(p, now_ms);
        out[14].kind = KEY_FACE_TOGGLE;
        out[14].role = KEY_ROLE_ENERGY;
        out[14].icon = KEY_ICON_ECO;
        copy_text(out[14].label, sizeof out[14].label, "ECO");
        out[14].active = preset[0] != '\0' && strcmp(preset, "none") != 0;
        out[14].accent = !out[14].active;
    }
}
