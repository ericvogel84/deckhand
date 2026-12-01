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
static const rgb_t COLOR_PENDING = {120, 90, 0};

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

/* True while the pending look is in time and the real state has not moved on. */
static bool pending_visible(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms)
{
    if (!rt->pending_active || deadline_reached(now_ms, rt->pending_until_ms)) {
        return false;
    }
    if (!rt->have_state) {
        return false;
    }
    if (strcmp(rt->state.state, rt->press_state.state) == 0) {
        return true;
    }
    /* A lock may move through HA's own in-between states on the way. */
    return def->kind == KEY_LOCK && (state_is(&rt->state, "locking") ||
                                     state_is(&rt->state, "unlocking"));
}

static void look_pending(const key_runtime_t *rt, const char *title, key_look_t *out)
{
    set_look(out, COLOR_PENDING, title, rt->pending_word);
}

static void look_light(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                       const char *title, key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (pending_visible(def, rt, now_ms)) {
        look_pending(rt, title, out);
    } else if (state_is(&rt->state, "on")) {
        set_look(out, COLOR_LIGHT_ON, title, "ON");
    } else if (state_is(&rt->state, "off")) {
        set_look(out, COLOR_OFF, title, "OFF");
    } else {
        copy_uppercased(state, sizeof state, rt->state.state);
        set_look(out, COLOR_NA, title, state);
    }
}

static void look_lock(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                      const char *title, key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms)) {
        set_look(out, COLOR_CONFIRM, title, "UNLOCK?");
    } else if (pending_visible(def, rt, now_ms)) {
        look_pending(rt, title, out);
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

/* c lightened halfway to white. */
static uint8_t lighten(uint8_t c)
{
    return (uint8_t)(c + (255 - c) / 2);
}

static void apply_flash(const key_runtime_t *rt, uint32_t now_ms, key_look_t *out)
{
    if (!rt->flash_active || deadline_reached(now_ms, rt->flash_until_ms)) {
        return;
    }
    out->bg.r = lighten(out->bg.r);
    out->bg.g = lighten(out->bg.g);
    out->bg.b = lighten(out->bg.b);
}

static void build_look(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                       const char *title, key_look_t *out)
{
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
            look_light(def, rt, now_ms, title, out);
        } else {
            look_lock(def, rt, now_ms, title, out);
        }
        return;

    default:
        out->bg = COLOR_NONE;
        return;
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
    build_look(def, rt, now_ms, title, out);
    apply_flash(rt, now_ms, out);
}

static int set_action(key_action_t *out, const char *domain, const char *service)
{
    copy_truncated(out->domain, sizeof out->domain, domain);
    copy_truncated(out->service, sizeof out->service, service);
    return KEY_ACTION_CALL;
}

static bool unlock_confirmed(const key_runtime_t *rt, uint32_t now_ms)
{
    return rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms);
}

int key_view_action(const key_def_t *def, const ha_state_t *state, bool unlock_is_confirmed,
                    key_action_t *out)
{
    if (def == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);

    switch (def->kind) {
    case KEY_NONE:
    case KEY_SENSOR:
        return KEY_ACTION_NONE;
    case KEY_LIGHT:
        return set_action(out, "light", "toggle");
    case KEY_LOCK:
        if (state == NULL) {
            return KEY_ACTION_NONE;
        }
        if (state_is(state, "unlocked")) {
            return set_action(out, "lock", "lock");
        }
        if (state_is(state, "locked")) {
            return unlock_is_confirmed ? set_action(out, "lock", "unlock") : KEY_ACTION_CONFIRM;
        }
        return KEY_ACTION_NONE;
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
        return KEY_ACTION_NONE;
    }
}

static void start_flash(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms)
{
    if (def->kind == KEY_NONE || def->kind == KEY_SENSOR) {
        return;
    }
    rt->flash_active = true;
    rt->flash_until_ms = now_ms + KEY_FLASH_MS;
}

/* Start the waiting look for a press that calls Home Assistant, when we know
   what the key is about to change. Unknown/unavailable states get none. */
static void start_pending(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms,
                          const key_action_t *action)
{
    const char *word = NULL;
    uint32_t timeout_ms = 0;

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        return;
    }

    if (def->kind == KEY_LIGHT) {
        if (state_is(&rt->state, "off")) {
            word = "ON...";
            timeout_ms = KEY_PENDING_LIGHT_MS;
        } else if (state_is(&rt->state, "on")) {
            word = "OFF...";
            timeout_ms = KEY_PENDING_LIGHT_MS;
        }
    } else if (def->kind == KEY_LOCK) {
        if (strcmp(action->service, "lock") == 0) {
            word = "LOCKING...";
            timeout_ms = KEY_PENDING_LOCK_MS;
        } else if (strcmp(action->service, "unlock") == 0) {
            word = "UNLOCKING...";
            timeout_ms = KEY_PENDING_LOCK_MS;
        }
    }

    if (word == NULL) {
        return;
    }

    copy_truncated(rt->pending_word, sizeof rt->pending_word, word);
    rt->press_state = rt->state;
    rt->pending_until_ms = now_ms + timeout_ms;
    rt->pending_active = true;
}

int key_view_press(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms, key_action_t *out)
{
    if (def == NULL || rt == NULL || out == NULL) {
        return -1;
    }

    /* A new press retires whatever the last one was waiting for. */
    rt->pending_active = false;
    start_flash(def, rt, now_ms);

    const ha_state_t *state = rt->have_state ? &rt->state : NULL;
    int action = key_view_action(def, state, unlock_confirmed(rt, now_ms), out);

    if (action == KEY_ACTION_CONFIRM) {
        rt->confirm_active = true;
        rt->confirm_until_ms = now_ms + KEY_CONFIRM_MS;
        return 0;
    }
    if (action != KEY_ACTION_CALL) {
        return 0;
    }

    /* The service call settles any unlock confirmation either way. */
    rt->confirm_active = false;
    start_pending(def, rt, now_ms, out);
    return 1;
}

void key_view_press_failed(key_runtime_t *rt)
{
    if (rt == NULL) {
        return;
    }
    rt->pending_active = false;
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

bool key_view_expire(key_runtime_t *rt, uint32_t now_ms)
{
    if (rt == NULL) {
        return false;
    }

    bool cleared = false;

    if (rt->flash_active && deadline_reached(now_ms, rt->flash_until_ms)) {
        rt->flash_active = false;
        cleared = true;
    }
    if (rt->pending_active && deadline_reached(now_ms, rt->pending_until_ms)) {
        rt->pending_active = false;
        cleared = true;
    }
    if (key_view_confirm_expired(rt, now_ms)) {
        cleared = true;
    }
    return cleared;
}
