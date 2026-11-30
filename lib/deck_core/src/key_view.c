#include "key_view.h"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#define TITLE_DEFAULT_MAX 9

static const rgb_t COLOR_NONE = {0, 0, 0};
static const rgb_t COLOR_WAIT = {40, 40, 40};
static const rgb_t COLOR_NA = {60, 60, 60};
static const rgb_t COLOR_SENSOR = {0, 40, 90};
static const rgb_t COLOR_LIGHT_ON = {255, 190, 40};
static const rgb_t COLOR_OFF = {30, 30, 30};
static const rgb_t COLOR_LOCKED = {20, 140, 50};
static const rgb_t COLOR_UNLOCKED = {190, 30, 30};
static const rgb_t COLOR_BUSY = {230, 140, 0};
static const rgb_t COLOR_CONFIRM = {255, 150, 0};
static const rgb_t COLOR_PLAYING = {20, 140, 50};
static const rgb_t COLOR_MEDIA = {50, 50, 80};

static void copy_truncated(char *dst, size_t dst_size, const char *src)
{
    size_t len = strlen(src);

    if (len >= dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static char upper_ascii(char ch)
{
    return (ch >= 'a' && ch <= 'z') ? (char)(ch - ('a' - 'A')) : ch;
}

/* Uppercase src into dst, truncating; dst_size is always greater than 0. */
static void copy_uppercased(char *dst, size_t dst_size, const char *src)
{
    size_t i = 0;

    for (; src[i] != '\0' && i + 1 < dst_size; i++) {
        dst[i] = upper_ascii(src[i]);
    }
    dst[i] = '\0';
}

/* def->label, or the default title for the kind (empty for KEY_NONE). */
static void build_title(const key_def_t *def, char *out, size_t size)
{
    if (def->label[0] != '\0') {
        copy_truncated(out, size, def->label);
        return;
    }

    switch (def->kind) {
    case KEY_SENSOR:
    case KEY_LIGHT:
    case KEY_LOCK: {
        const char *dot = strrchr(def->entity_id, '.');
        const char *name = (dot != NULL) ? dot + 1 : def->entity_id;
        size_t i = 0;

        for (; name[i] != '\0' && i < TITLE_DEFAULT_MAX && i + 1 < size; i++) {
            out[i] = upper_ascii(name[i]);
        }
        out[i] = '\0';
        return;
    }
    case KEY_MEDIA_PREV:
        copy_truncated(out, size, "|<<");
        return;
    case KEY_MEDIA_PLAY_PAUSE:
        copy_truncated(out, size, "PLAY");
        return;
    case KEY_MEDIA_NEXT:
        copy_truncated(out, size, ">>|");
        return;
    case KEY_MEDIA_VOL_DOWN:
        copy_truncated(out, size, "VOL -");
        return;
    case KEY_MEDIA_VOL_UP:
        copy_truncated(out, size, "VOL +");
        return;
    case KEY_NONE:
    default:
        out[0] = '\0';
        return;
    }
}

/* label = title, or title + '\n' + line2 when line2 is non-empty. */
static void set_label(key_look_t *out, const char *title, const char *line2)
{
    if (line2[0] == '\0') {
        snprintf(out->label, sizeof out->label, "%s", title);
    } else {
        snprintf(out->label, sizeof out->label, "%s\n%s", title, line2);
    }
}

static void set_look(key_look_t *out, rgb_t bg, const char *title, const char *line2)
{
    out->bg = bg;
    set_label(out, title, line2);
}

static bool deadline_reached(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static bool state_is(const ha_state_t *state, const char *value)
{
    return strcmp(state->state, value) == 0;
}

static bool state_is_unavailable(const ha_state_t *state)
{
    return state_is(state, "unavailable") || state_is(state, "unknown");
}

/*
 * Render the sensor value: a numeric state is shown with one decimal below
 * 100 (none above), and watts are shown in kW from 1000 up. Anything else is
 * passed through untouched. The unit follows with no space.
 */
static void format_sensor_value(const ha_state_t *state, char *out, size_t size)
{
    char *end = NULL;
    double value = strtod(state->state, &end);
    bool numeric = end != state->state && *end == '\0' && state->state[0] != '\0' &&
                   isfinite(value);
    const char *unit = state->unit;

    if (!numeric) {
        snprintf(out, size, "%s%s", state->state, unit);
        return;
    }

    if (strcmp(unit, "W") == 0) {
        double magnitude = value < 0.0 ? -value : value;

        if (magnitude >= 1000.0) {
            value /= 1000.0;
            unit = "kW";
        }
    }

    double magnitude = value < 0.0 ? -value : value;

    if (magnitude < 100.0) {
        snprintf(out, size, "%.1f%s", value, unit);
    } else {
        snprintf(out, size, "%.0f%s", value, unit);
    }
}

static void look_sensor(const key_runtime_t *rt, const char *title, key_look_t *out)
{
    char value[KEY_LABEL_MAX];

    format_sensor_value(&rt->state, value, sizeof value);
    set_look(out, COLOR_SENSOR, title, value);
}

static void look_light(const key_runtime_t *rt, const char *title, key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (state_is(&rt->state, "on")) {
        set_look(out, COLOR_LIGHT_ON, title, "ON");
    } else if (state_is(&rt->state, "off")) {
        set_look(out, COLOR_OFF, title, "OFF");
    } else {
        copy_uppercased(state, sizeof state, rt->state.state);
        set_look(out, COLOR_NA, title, state);
    }
}

static void look_lock(const key_runtime_t *rt, uint32_t now_ms, const char *title,
                      key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms)) {
        set_look(out, COLOR_CONFIRM, title, "UNLOCK?");
    } else if (state_is(&rt->state, "locked")) {
        set_look(out, COLOR_LOCKED, title, "LOCKED");
    } else if (state_is(&rt->state, "unlocked")) {
        set_look(out, COLOR_UNLOCKED, title, "UNLOCKED");
    } else {
        copy_uppercased(state, sizeof state, rt->state.state);
        set_look(out, COLOR_BUSY, title, state);
    }
}

static void look_media_play_pause(const key_runtime_t *rt, const char *title, key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (state_is(&rt->state, "playing")) {
        set_look(out, COLOR_PLAYING, title, "PLAYING");
    } else {
        copy_uppercased(state, sizeof state, rt->state.state);
        set_look(out, COLOR_MEDIA, title, state);
    }
}

bool key_view_needs_state(const key_def_t *def)
{
    if (def == NULL) {
        return false;
    }

    switch (def->kind) {
    case KEY_SENSOR:
    case KEY_LIGHT:
    case KEY_LOCK:
    case KEY_MEDIA_PLAY_PAUSE:
        return true;
    default:
        return false;
    }
}

void key_view_look(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                   key_look_t *out)
{
    char title[KEY_LABEL_MAX];

    if (def == NULL || rt == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);

    build_title(def, title, sizeof title);

    switch (def->kind) {
    case KEY_NONE:
        out->bg = COLOR_NONE;
        return;

    case KEY_MEDIA_PREV:
    case KEY_MEDIA_NEXT:
    case KEY_MEDIA_VOL_DOWN:
    case KEY_MEDIA_VOL_UP:
        set_look(out, COLOR_MEDIA, title, "");
        return;

    case KEY_MEDIA_PLAY_PAUSE:
        if (!rt->have_state) {
            set_look(out, COLOR_WAIT, title, "...");
        } else if (state_is_unavailable(&rt->state)) {
            set_look(out, COLOR_NA, title, "N/A");
        } else {
            look_media_play_pause(rt, title, out);
        }
        return;

    case KEY_SENSOR:
    case KEY_LIGHT:
    case KEY_LOCK:
        if (!rt->have_state) {
            set_look(out, COLOR_WAIT, title, "...");
        } else if (state_is_unavailable(&rt->state)) {
            set_look(out, COLOR_NA, title, "N/A");
        } else if (def->kind == KEY_SENSOR) {
            look_sensor(rt, title, out);
        } else if (def->kind == KEY_LIGHT) {
            look_light(rt, title, out);
        } else {
            look_lock(rt, now_ms, title, out);
        }
        return;

    default:
        out->bg = COLOR_NONE;
        return;
    }
}

static int set_action(key_action_t *out, const char *domain, const char *service)
{
    copy_truncated(out->domain, sizeof out->domain, domain);
    copy_truncated(out->service, sizeof out->service, service);
    return 1;
}

static int press_lock(key_runtime_t *rt, uint32_t now_ms, key_action_t *out)
{
    if (!rt->have_state) {
        return 0;
    }

    if (state_is(&rt->state, "unlocked")) {
        rt->confirm_active = false;
        return set_action(out, "lock", "lock");
    }

    if (state_is(&rt->state, "locked")) {
        if (rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms)) {
            rt->confirm_active = false;
            return set_action(out, "lock", "unlock");
        }
        /* First press (or a late second one): ask for confirmation again. */
        rt->confirm_active = true;
        rt->confirm_until_ms = now_ms + KEY_CONFIRM_MS;
        return 0;
    }

    return 0;
}

int key_view_press(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms, key_action_t *out)
{
    if (def == NULL || rt == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);

    switch (def->kind) {
    case KEY_NONE:
    case KEY_SENSOR:
        return 0;
    case KEY_LIGHT:
        return set_action(out, "light", "toggle");
    case KEY_LOCK:
        return press_lock(rt, now_ms, out);
    case KEY_MEDIA_PREV:
        return set_action(out, "media_player", "media_previous_track");
    case KEY_MEDIA_PLAY_PAUSE:
        return set_action(out, "media_player", "media_play_pause");
    case KEY_MEDIA_NEXT:
        return set_action(out, "media_player", "media_next_track");
    case KEY_MEDIA_VOL_DOWN:
        return set_action(out, "media_player", "volume_down");
    case KEY_MEDIA_VOL_UP:
        return set_action(out, "media_player", "volume_up");
    default:
        return 0;
    }
}

bool key_view_confirm_expired(key_runtime_t *rt, uint32_t now_ms)
{
    if (rt == NULL || !rt->confirm_active) {
        return false;
    }
    if (!deadline_reached(now_ms, rt->confirm_until_ms)) {
        return false;
    }

    rt->confirm_active = false;
    return true;
}
