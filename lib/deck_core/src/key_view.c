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
    case KEY_LOCK:
    case KEY_SWITCH:
    case KEY_RUN:
    case KEY_STATUS:
    case KEY_COVER:
    case KEY_WEATHER:
    case KEY_THERMOSTAT:
    case KEY_VACUUM: {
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

static bool entity_domain_is(const char *entity_id, const char *domain)
{
    size_t len = strlen(domain);

    return strncmp(entity_id, domain, len) == 0 && entity_id[len] == '.';
}

/* True when a binary sensor state is one of the two on/off values. */
static bool state_is_on_or_off(const ha_state_t *state)
{
    return state_is(state, "on") || state_is(state, "off");
}

/* The binary sensor device classes whose on/off reads as open/closed. */
static bool class_is_door(const ha_state_t *state)
{
    static const char *const classes[] = {"door", "garage_door", "window", "opening"};

    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        if (strcmp(state->device_class, classes[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* The cover device classes where opening the house asks for a second press. */
static bool cover_asks_first(const ha_state_t *state)
{
    static const char *const classes[] = {"garage", "gate", "door"};

    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        if (strcmp(state->device_class, classes[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* The weather conditions Home Assistant reports, as the key shows them. */
typedef struct {
    const char *condition;
    key_icon_t icon;
    key_role_t role;
    const char *label;
} weather_condition_t;

static const weather_condition_t WEATHER_CONDITIONS[] = {
    {"sunny", KEY_ICON_WX_SUNNY, KEY_ROLE_LIGHT, "SUNNY"},
    {"clear-night", KEY_ICON_WX_CLEAR_NIGHT, KEY_ROLE_MEDIA, "CLEAR"},
    {"partlycloudy", KEY_ICON_WX_PARTLY_CLOUDY, KEY_ROLE_LIGHT, "SOME SUN"},
    {"cloudy", KEY_ICON_WX_CLOUDY, KEY_ROLE_NEUTRAL, "CLOUDY"},
    {"fog", KEY_ICON_WX_FOG, KEY_ROLE_NEUTRAL, "FOG"},
    {"hail", KEY_ICON_WX_HAIL, KEY_ROLE_ALERT, "HAIL"},
    {"lightning", KEY_ICON_WX_LIGHTNING, KEY_ROLE_ALERT, "STORM"},
    {"lightning-rainy", KEY_ICON_WX_LIGHTNING, KEY_ROLE_ALERT, "STORM"},
    {"pouring", KEY_ICON_WX_POURING, KEY_ROLE_MEDIA, "POURING"},
    {"rainy", KEY_ICON_WX_RAINY, KEY_ROLE_MEDIA, "RAIN"},
    {"snowy", KEY_ICON_WX_SNOWY, KEY_ROLE_MEDIA, "SNOW"},
    {"snowy-rainy", KEY_ICON_WX_SNOWY_RAINY, KEY_ROLE_MEDIA, "SLEET"},
    {"windy", KEY_ICON_WX_WINDY, KEY_ROLE_NEUTRAL, "WINDY"},
    {"windy-variant", KEY_ICON_WX_WINDY, KEY_ROLE_NEUTRAL, "WINDY"},
    {"exceptional", KEY_ICON_WX_EXCEPTIONAL, KEY_ROLE_ALERT, "ALERT"},
};

/* The table row for a weather state, or NULL for a condition we do not know. */
static const weather_condition_t *weather_condition(const char *condition)
{
    for (size_t i = 0; i < sizeof WEATHER_CONDITIONS / sizeof WEATHER_CONDITIONS[0]; i++) {
        if (strcmp(WEATHER_CONDITIONS[i].condition, condition) == 0) {
            return &WEATHER_CONDITIONS[i];
        }
    }
    return NULL;
}

/* The condition word: the table's label, or the state uppercased. */
static void weather_condition_text(const ha_state_t *state, char *out, size_t size)
{
    const weather_condition_t *known = weather_condition(state->state);

    if (known != NULL) {
        copy_truncated(out, size, known->label);
    } else {
        copy_uppercased(out, size, state->state);
    }
}

/* The old look's temperature: whole degrees with the degree sign, or "--" when unknown. */
static void weather_value(const ha_state_t *state, char *out, size_t size)
{
    if (state->temperature[0] == '\0') {
        copy_truncated(out, size, "--");
        return;
    }
    snprintf(out, size, "%s\xC2\xB0", state->temperature);
}

/* The binary sensor device classes that read as detected/clear. */
static bool class_is_motion(const ha_state_t *state)
{
    static const char *const classes[] = {"motion", "occupancy", "presence"};

    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        if (strcmp(state->device_class, classes[i]) == 0) {
            return true;
        }
    }
    return false;
}

/* A status key for a person or a phone tracker rather than a binary sensor. */
static bool status_is_person(const key_def_t *def)
{
    return entity_domain_is(def->entity_id, "person") ||
           entity_domain_is(def->entity_id, "device_tracker");
}

static int status_icon(const ha_state_t *state)
{
    if (class_is_door(state)) {
        return state_is(state, "on") ? KEY_ICON_DOOR_OPEN : KEY_ICON_DOOR;
    }
    if (class_is_motion(state)) {
        return KEY_ICON_MOTION;
    }
    return KEY_ICON_SENSOR;
}

/*
 * Render the sensor number: a numeric state is shown with one decimal below
 * 100 (none above), and watts are shown in kW from 1000 up; *unit_out points
 * at the (possibly converted) unit. A non-numeric state is copied as given
 * and returns false.
 */
static bool format_sensor_number(const ha_state_t *state, char *out, size_t size,
                                 const char **unit_out)
{
    char *end = NULL;
    double value = strtod(state->state, &end);
    bool numeric = end != state->state && *end == '\0' && state->state[0] != '\0' &&
                   isfinite(value);
    const char *unit = state->unit;

    if (!numeric) {
        copy_truncated(out, size, state->state);
        *unit_out = unit;
        return false;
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
        snprintf(out, size, "%.1f", value);
    } else {
        snprintf(out, size, "%.0f", value);
    }
    *unit_out = unit;
    return true;
}

/* The old look's sensor text: the number, then the unit with no space. */
static void format_sensor_value(const ha_state_t *state, char *out, size_t size)
{
    char number[KEY_LABEL_MAX];
    const char *unit = "";

    format_sensor_number(state, number, sizeof number, &unit);
    snprintf(out, size, "%s%s", number, unit);
}

static void look_sensor(const key_runtime_t *rt, const char *title, key_look_t *out)
{
    char value[KEY_LABEL_MAX];

    format_sensor_value(&rt->state, value, sizeof value);
    set_look(out, COLOR_SENSOR, title, value);
}

static void look_status(const key_def_t *def, const key_runtime_t *rt, const char *title,
                        key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (status_is_person(def)) {
        if (state_is(&rt->state, "home")) {
            set_look(out, COLOR_LIGHT_ON, title, "HOME");
        } else if (state_is(&rt->state, "not_home")) {
            set_look(out, COLOR_OFF, title, "AWAY");
        } else {
            copy_uppercased(state, sizeof state, rt->state.state);
            set_look(out, COLOR_OFF, title, state);
        }
        return;
    }

    if (!state_is_on_or_off(&rt->state)) {
        set_look(out, COLOR_NA, title, "N/A");
        return;
    }

    const bool active = state_is(&rt->state, "on");
    const char *word;

    if (class_is_door(&rt->state)) {
        word = active ? "OPEN" : "CLOSED";
    } else if (class_is_motion(&rt->state)) {
        word = active ? "DETECTED" : "CLEAR";
    } else {
        word = active ? "ON" : "OFF";
    }
    set_look(out, active ? COLOR_LIGHT_ON : COLOR_OFF, title, word);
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

static void look_cover(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                       const char *title, key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms)) {
        set_look(out, COLOR_CONFIRM, title, "OPEN?");
    } else if (pending_visible(def, rt, now_ms)) {
        look_pending(rt, title, out);
    } else if (state_is(&rt->state, "open")) {
        set_look(out, COLOR_UNLOCKED, title, "OPEN");
    } else if (state_is(&rt->state, "closed")) {
        set_look(out, COLOR_LOCKED, title, "CLOSED");
    } else if (state_is(&rt->state, "opening")) {
        set_look(out, COLOR_BUSY, title, "OPENING");
    } else if (state_is(&rt->state, "closing")) {
        set_look(out, COLOR_BUSY, title, "CLOSING");
    } else {
        copy_uppercased(state, sizeof state, rt->state.state);
        set_look(out, COLOR_BUSY, title, state);
    }
}

static void look_vacuum(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                        const char *title, key_look_t *out)
{
    char state[HA_STATE_MAX];

    if (pending_visible(def, rt, now_ms)) {
        look_pending(rt, title, out);
    } else if (state_is(&rt->state, "docked")) {
        set_look(out, COLOR_OFF, title, "DOCKED");
    } else if (state_is(&rt->state, "idle")) {
        set_look(out, COLOR_OFF, title, "IDLE");
    } else if (state_is(&rt->state, "cleaning")) {
        set_look(out, COLOR_LIGHT_ON, title, "CLEANING");
    } else if (state_is(&rt->state, "returning")) {
        set_look(out, COLOR_BUSY, title, "DOCKING");
    } else if (state_is(&rt->state, "paused")) {
        set_look(out, COLOR_OFF, title, "PAUSED");
    } else if (state_is(&rt->state, "error")) {
        set_look(out, COLOR_UNLOCKED, title, "STUCK");
    } else {
        copy_uppercased(state, sizeof state, rt->state.state);
        set_look(out, COLOR_NA, title, state);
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

/* The weather key has no title of its own: the value and the condition share the label. */
static void look_weather(const key_runtime_t *rt, key_look_t *out)
{
    char value[KEY_LABEL_MAX];
    char condition[HA_STATE_MAX];

    weather_value(&rt->state, value, sizeof value);
    weather_condition_text(&rt->state, condition, sizeof condition);
    set_look(out, COLOR_SENSOR, value, condition);
}

/* The HVAC mode as the key shows it: a known word, or the state uppercased. */
static void thermostat_word(const ha_state_t *state, char *out, size_t size)
{
    if (state_is(state, "heat")) {
        copy_truncated(out, size, "HEAT");
    } else if (state_is(state, "cool")) {
        copy_truncated(out, size, "COOL");
    } else if (state_is(state, "heat_cool") || state_is(state, "auto")) {
        copy_truncated(out, size, "AUTO");
    } else if (state_is(state, "off")) {
        copy_truncated(out, size, "OFF");
    } else {
        copy_uppercased(out, size, state->state);
    }
}

/* What the thermostat is doing, or "<WORD> <target>°" for heat/cool with a target. */
static void thermostat_label(const ha_state_t *state, const char *word, char *out, size_t size)
{
    if (strcmp(state->action, "heating") == 0) {
        copy_truncated(out, size, "HEATING");
    } else if (strcmp(state->action, "cooling") == 0) {
        copy_truncated(out, size, "COOLING");
    } else if ((state_is(state, "heat") || state_is(state, "cool")) &&
               state->temperature[0] != '\0') {
        snprintf(out, size, "%s %s\xC2\xB0", word, state->temperature);
    } else {
        copy_truncated(out, size, word);
    }
}

/* The old look's thermostat text: the inside temperature over the mode line, like weather. */
static void look_thermostat(const key_runtime_t *rt, key_look_t *out)
{
    char value[KEY_LABEL_MAX];
    char label[KEY_LABEL_MAX];
    char word[HA_STATE_MAX];

    thermostat_word(&rt->state, word, sizeof word);
    thermostat_label(&rt->state, word, label, sizeof label);
    if (rt->state.current_temperature[0] != '\0') {
        snprintf(value, sizeof value, "%s\xC2\xB0", rt->state.current_temperature);
    } else {
        copy_truncated(value, sizeof value, "--");
    }
    set_look(out, COLOR_SENSOR, value, label);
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
    case KEY_SWITCH:
    case KEY_STATUS:
    case KEY_COVER:
    case KEY_WEATHER:
    case KEY_THERMOSTAT:
    case KEY_VACUUM:
        return true;
    default:
        return false;
    }
}

bool key_view_art_dim(const key_runtime_t *rt)
{
    if (rt == NULL || !rt->have_state) {
        return true;
    }
    return strcmp(rt->state.state, "playing") != 0;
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
    case KEY_RUN:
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
    case KEY_SWITCH:
    case KEY_STATUS:
    case KEY_COVER:
    case KEY_WEATHER:
    case KEY_THERMOSTAT:
    case KEY_VACUUM:
        if (!rt->have_state) {
            set_look(out, COLOR_WAIT, title, "...");
        } else if (state_is_unavailable(&rt->state)) {
            set_look(out, COLOR_NA, title, "N/A");
        } else if (def->kind == KEY_SENSOR) {
            look_sensor(rt, title, out);
        } else if (def->kind == KEY_STATUS) {
            look_status(def, rt, title, out);
        } else if (def->kind == KEY_LIGHT || def->kind == KEY_SWITCH) {
            look_light(def, rt, now_ms, title, out);
        } else if (def->kind == KEY_COVER) {
            look_cover(def, rt, now_ms, title, out);
        } else if (def->kind == KEY_WEATHER) {
            look_weather(rt, out);
        } else if (def->kind == KEY_VACUUM) {
            look_vacuum(def, rt, now_ms, title, out);
        } else if (def->kind == KEY_LOCK) {
            look_lock(def, rt, now_ms, title, out);
        } else {
            look_thermostat(rt, out);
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

/* Copy the first len bytes of src, truncated to fit dst. */
static void copy_prefix(char *dst, size_t dst_size, const char *src, size_t len)
{
    if (len >= dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* The pending word without its trailing dots: "ON..." -> "ON". */
static void pending_label(const key_runtime_t *rt, char *out, size_t size)
{
    size_t len = strlen(rt->pending_word);

    while (len > 0 && rt->pending_word[len - 1] == '.') {
        len--;
    }
    copy_prefix(out, size, rt->pending_word, len);
}

static bool unit_is_energy(const char *unit)
{
    return strcmp(unit, "W") == 0 || strcmp(unit, "kW") == 0 || strcmp(unit, "Wh") == 0 ||
           strcmp(unit, "kWh") == 0 || strcmp(unit, "MWh") == 0;
}

/* "<unit> <title>" when it still fits the value line, else just the title. */
static void sensor_label(const char *unit, const char *title, char *out, size_t size)
{
    if (unit[0] != '\0') {
        char with_unit[KEY_LABEL_MAX];
        const int len = snprintf(with_unit, sizeof with_unit, "%s %s", unit, title);

        if (len > 0 && (size_t)len < sizeof with_unit && key_face_label_fits(with_unit)) {
            copy_truncated(out, size, with_unit);
            return;
        }
    }
    copy_truncated(out, size, title);
}

static void face_sensor(const key_runtime_t *rt, const char *title, key_face_look_t *out)
{
    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->kind = KEY_FACE_VALUE;
        out->role = KEY_ROLE_ENERGY;
        out->unavailable = true;
        copy_truncated(out->label, sizeof out->label, title);
        return;
    }

    char number[KEY_LABEL_MAX];
    const char *unit = "";

    if (!format_sensor_number(&rt->state, number, sizeof number, &unit)) {
        char state[HA_STATE_MAX];

        copy_uppercased(state, sizeof state, rt->state.state);
        out->kind = KEY_FACE_TOGGLE;
        out->role = KEY_ROLE_NEUTRAL;
        /* "TITLE\nSTATE", cut short when long (the renderer shrinks/truncates it anyway). */
        copy_truncated(out->label, sizeof out->label, title);
        const size_t used = strlen(out->label);
        if (used + 1 < sizeof out->label) {
            out->label[used] = '\n';
            copy_truncated(out->label + used + 1, sizeof out->label - used - 1, state);
        }
        return;
    }

    out->kind = KEY_FACE_VALUE;
    out->role = unit_is_energy(unit) ? KEY_ROLE_ENERGY : KEY_ROLE_NEUTRAL;
    copy_truncated(out->value, sizeof out->value, number);
    copy_truncated(out->unit, sizeof out->unit, unit);
    if (out->unit[0] != '\0' && key_face_value_fits(out->value, out->unit)) {
        copy_truncated(out->label, sizeof out->label, title);
    } else {
        out->unit[0] = '\0';
        sensor_label(unit, title, out->label, sizeof out->label);
    }
}

static void face_light(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                       const char *title, key_face_look_t *out)
{
    out->kind = KEY_FACE_TOGGLE;
    out->role = KEY_ROLE_LIGHT;
    out->icon = KEY_ICON_LIGHTBULB;
    copy_truncated(out->label, sizeof out->label, title);

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->unavailable = true;
    } else if (pending_visible(def, rt, now_ms)) {
        out->accent = true;
        pending_label(rt, out->label, sizeof out->label);
    } else if (state_is(&rt->state, "on")) {
        out->active = true;
    } else if (!state_is(&rt->state, "off")) {
        out->unavailable = true;
    }
}

/* A switch looks like a light (same states, pending label, role) with a power icon. */
static void face_switch(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                        const char *title, key_face_look_t *out)
{
    face_light(def, rt, now_ms, title, out);
    out->icon = KEY_ICON_POWER;
}

static void face_run(const char *title, key_face_look_t *out)
{
    out->kind = KEY_FACE_ACTION;
    out->role = KEY_ROLE_LIGHT;
    out->icon = KEY_ICON_SCENE;
    out->icon_only = false;
    copy_truncated(out->label, sizeof out->label, title);
}

/* Display-only: a binary sensor, a person or a phone tracker; nothing happens on press. */
static void face_status(const key_def_t *def, const key_runtime_t *rt, const char *title,
                        key_face_look_t *out)
{
    out->kind = KEY_FACE_TOGGLE;
    out->icon_only = false;
    copy_truncated(out->label, sizeof out->label, title);

    if (status_is_person(def)) {
        out->role = KEY_ROLE_LIGHT;
        out->icon = KEY_ICON_PERSON;
        if (!rt->have_state || state_is_unavailable(&rt->state)) {
            out->unavailable = true;
        } else if (state_is(&rt->state, "home")) {
            out->active = true;
        }
        return;
    }

    out->role = KEY_ROLE_ALERT;
    out->icon = status_icon(&rt->state);
    if (!rt->have_state || state_is_unavailable(&rt->state) || !state_is_on_or_off(&rt->state)) {
        out->unavailable = true;
        return;
    }
    out->active = state_is(&rt->state, "on");
}

/* The confirm look: filled for one blink, the ring for the next, for the whole confirm window. */
static void face_confirm(const key_runtime_t *rt, uint32_t now_ms, const char *label,
                         key_face_look_t *out)
{
    const uint32_t started_ms = rt->confirm_until_ms - KEY_CONFIRM_MS;
    const uint32_t elapsed_ms = now_ms - started_ms;
    const bool filled = (elapsed_ms / KEY_CONFIRM_BLINK_MS) % 2u == 0;

    out->active = filled;
    out->accent = !filled;
    copy_truncated(out->label, sizeof out->label, label);
}

static void face_lock(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                      const char *title, key_face_look_t *out)
{
    out->kind = KEY_FACE_TOGGLE;
    out->role = KEY_ROLE_ALERT;
    out->icon = KEY_ICON_LOCK;
    copy_truncated(out->label, sizeof out->label, title);

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->unavailable = true;
        return;
    }
    if (rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms)) {
        out->icon = KEY_ICON_LOCK_OPEN;
        face_confirm(rt, now_ms, "UNLOCK?", out);
        return;
    }
    if (pending_visible(def, rt, now_ms)) {
        out->accent = true;
        pending_label(rt, out->label, sizeof out->label);
        return;
    }
    if (state_is(&rt->state, "locked")) {
        return;
    }
    if (state_is(&rt->state, "unlocked")) {
        out->icon = KEY_ICON_LOCK_OPEN;
        out->active = true;
        return;
    }
    if (state_is(&rt->state, "jammed")) {
        out->active = true;
        copy_truncated(out->label, sizeof out->label, "JAMMED");
        return;
    }

    char state[HA_STATE_MAX];

    copy_uppercased(state, sizeof state, rt->state.state);
    out->accent = true;
    copy_truncated(out->label, sizeof out->label, state);
}

static void face_cover(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                       const char *title, key_face_look_t *out)
{
    const bool asks_first = cover_asks_first(&rt->state);
    const bool open = state_is(&rt->state, "open");
    const bool moving = state_is(&rt->state, "opening") || state_is(&rt->state, "closing");

    out->kind = KEY_FACE_TOGGLE;
    out->role = asks_first ? KEY_ROLE_ALERT : KEY_ROLE_LIGHT;
    out->icon_only = false;
    if (asks_first) {
        out->icon = (open || moving) ? KEY_ICON_GARAGE_OPEN : KEY_ICON_GARAGE;
    } else {
        out->icon = (open || moving) ? KEY_ICON_BLINDS_OPEN : KEY_ICON_BLINDS;
    }
    copy_truncated(out->label, sizeof out->label, title);

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->unavailable = true;
        return;
    }
    if (rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms)) {
        face_confirm(rt, now_ms, "OPEN?", out);
        return;
    }
    if (pending_visible(def, rt, now_ms)) {
        out->accent = true;
        pending_label(rt, out->label, sizeof out->label);
        return;
    }
    if (moving) {
        out->accent = true;
        copy_truncated(out->label, sizeof out->label,
                       state_is(&rt->state, "opening") ? "OPENING" : "CLOSING");
        return;
    }
    if (open) {
        out->active = true;
        return;
    }
    if (!state_is(&rt->state, "closed")) {
        out->unavailable = true;
    }
}

/*
 * The vacuum key: a press starts cleaning, or sends the robot home while it
 * cleans. The pending look turns into CLEANING as soon as HA reports it.
 */
static void face_vacuum(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                        const char *title, key_face_look_t *out)
{
    out->kind = KEY_FACE_TOGGLE;
    out->role = KEY_ROLE_LIGHT;
    out->icon = KEY_ICON_VACUUM;
    out->icon_only = false;
    copy_truncated(out->label, sizeof out->label, title);

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->unavailable = true;
        return;
    }
    if (pending_visible(def, rt, now_ms)) {
        out->accent = true;
        pending_label(rt, out->label, sizeof out->label);
        return;
    }
    if (state_is(&rt->state, "cleaning")) {
        out->active = true;
        copy_truncated(out->label, sizeof out->label, "CLEANING");
        return;
    }
    if (state_is(&rt->state, "returning")) {
        out->accent = true;
        copy_truncated(out->label, sizeof out->label, "DOCKING");
        return;
    }
    if (state_is(&rt->state, "paused")) {
        copy_truncated(out->label, sizeof out->label, "PAUSED");
        return;
    }
    if (state_is(&rt->state, "error")) {
        out->role = KEY_ROLE_ALERT;
        out->active = true;
        copy_truncated(out->label, sizeof out->label, "STUCK");
        return;
    }
    if (!state_is(&rt->state, "docked") && !state_is(&rt->state, "idle")) {
        out->unavailable = true;
    }
}

/*
 * The weather key: the condition icon and role, the temperature as the value
 * and the condition as the label. No state, unavailable or unknown shows the
 * cloudy icon greyed with no text.
 */
static void face_weather(const key_runtime_t *rt, key_face_look_t *out)
{
    out->kind = KEY_FACE_WEATHER;

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->role = KEY_ROLE_NEUTRAL;
        out->icon = KEY_ICON_WX_CLOUDY;
        out->unavailable = true;
        return;
    }

    const weather_condition_t *known = weather_condition(rt->state.state);

    out->role = known != NULL ? known->role : KEY_ROLE_NEUTRAL;
    out->icon = known != NULL ? known->icon : KEY_ICON_WX_CLOUDY;
    weather_condition_text(&rt->state, out->label, sizeof out->label);
    if (rt->state.temperature[0] != '\0') {
        snprintf(out->value, sizeof out->value, "%s\xC2\xB0", rt->state.temperature);
    }
}

/*
 * The thermostat key: the mode icon and role, the inside temperature as the
 * value and what the thermostat is doing as the label. The weather layout.
 */
static void face_thermostat(const key_runtime_t *rt, key_face_look_t *out)
{
    out->kind = KEY_FACE_WEATHER;

    if (!rt->have_state || state_is_unavailable(&rt->state)) {
        out->role = KEY_ROLE_NEUTRAL;
        out->icon = KEY_ICON_THERMOSTAT;
        out->unavailable = true;
        return;
    }

    char word[HA_STATE_MAX];

    thermostat_word(&rt->state, word, sizeof word);
    if (state_is(&rt->state, "heat")) {
        out->role = KEY_ROLE_LIGHT;
        out->icon = KEY_ICON_HEAT;
    } else if (state_is(&rt->state, "cool")) {
        out->role = KEY_ROLE_MEDIA;
        out->icon = KEY_ICON_COOL;
    } else if (state_is(&rt->state, "heat_cool") || state_is(&rt->state, "auto")) {
        out->role = KEY_ROLE_ENERGY;
        out->icon = KEY_ICON_AUTO;
    } else if (state_is(&rt->state, "off")) {
        out->role = KEY_ROLE_NEUTRAL;
        out->icon = KEY_ICON_POWER;
    } else {
        out->role = KEY_ROLE_NEUTRAL;
        out->icon = KEY_ICON_THERMOSTAT;
    }

    if (rt->state.current_temperature[0] != '\0') {
        snprintf(out->value, sizeof out->value, "%s\xC2\xB0", rt->state.current_temperature);
    }
    thermostat_label(&rt->state, word, out->label, sizeof out->label);
}

/* The weather chart: the first hours of the forecast as temperatures, rain bars and a title. */
static void face_chart(const key_runtime_t *rt, key_face_look_t *out)
{
    const forecast_t *f = &rt->forecast;
    const uint8_t count = f->count > FORECAST_HOURS ? FORECAST_HOURS : f->count;

    out->kind = KEY_FACE_CHART;
    out->role = KEY_ROLE_NEUTRAL;
    snprintf(out->label, sizeof out->label, "NEXT %u H", (unsigned)count);
    out->chart_count = count;

    uint16_t largest = 0;

    if (!f->has_chance) {
        for (uint8_t i = 0; i < count; i++) {
            if (f->rain_amount[i] > largest) {
                largest = f->rain_amount[i];
            }
        }
    }
    const uint32_t scale = largest < 4 ? 4 : largest;   /* floor: 4 hundredths, so a drizzle is not a full bar */

    for (uint8_t i = 0; i < count; i++) {
        out->chart_temp[i] = f->temp[i];
        if (f->has_chance) {
            out->chart_rain[i] = f->rain_chance[i] > 100 ? 100 : f->rain_chance[i];
        } else {
            out->chart_rain[i] = (uint8_t)((uint32_t)f->rain_amount[i] * 100u / scale);
        }
    }
}

static void face_media(key_kind_t kind, const key_runtime_t *rt, const char *title,
                       key_face_look_t *out)
{
    copy_truncated(out->label, sizeof out->label, title);

    out->role = KEY_ROLE_MEDIA;
    out->icon_only = true;

    switch (kind) {
    case KEY_MEDIA_PREV:
        out->kind = KEY_FACE_ACTION;
        out->icon = KEY_ICON_SKIP_PREVIOUS;
        return;
    case KEY_MEDIA_NEXT:
        out->kind = KEY_FACE_ACTION;
        out->icon = KEY_ICON_SKIP_NEXT;
        return;
    case KEY_MEDIA_VOL_DOWN:
        out->kind = KEY_FACE_ACTION;
        out->icon = KEY_ICON_VOLUME_DOWN;
        return;
    case KEY_MEDIA_VOL_UP:
        out->kind = KEY_FACE_ACTION;
        out->icon = KEY_ICON_VOLUME_UP;
        return;
    case KEY_MEDIA_PLAY_PAUSE:
    default:
        out->kind = KEY_FACE_TOGGLE;
        out->icon = KEY_ICON_PLAY;
        if (!rt->have_state || state_is_unavailable(&rt->state)) {
            out->unavailable = true;
        } else if (state_is(&rt->state, "playing")) {
            out->icon = KEY_ICON_PAUSE;
            out->active = true;
        }
        return;
    }
}

static void build_face_look(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                            const char *title, key_face_look_t *out)
{
    switch (def->kind) {
    case KEY_NONE:
        out->kind = KEY_FACE_EMPTY;
        return;

    case KEY_SENSOR:
        face_sensor(rt, title, out);
        return;

    case KEY_LIGHT:
        face_light(def, rt, now_ms, title, out);
        return;

    case KEY_LOCK:
        face_lock(def, rt, now_ms, title, out);
        return;

    case KEY_COVER:
        face_cover(def, rt, now_ms, title, out);
        return;

    case KEY_VACUUM:
        face_vacuum(def, rt, now_ms, title, out);
        return;

    case KEY_SWITCH:
        face_switch(def, rt, now_ms, title, out);
        return;

    case KEY_RUN:
        face_run(title, out);
        return;

    case KEY_STATUS:
        face_status(def, rt, title, out);
        return;

    case KEY_WEATHER:
        if (rt->chart_active) {
            face_chart(rt, out);
        } else {
            face_weather(rt, out);
        }
        return;

    case KEY_THERMOSTAT:
        face_thermostat(rt, out);
        return;

    case KEY_MEDIA_PREV:
    case KEY_MEDIA_PLAY_PAUSE:
    case KEY_MEDIA_NEXT:
    case KEY_MEDIA_VOL_DOWN:
    case KEY_MEDIA_VOL_UP:
        face_media(def->kind, rt, title, out);
        return;

    default:
        out->kind = KEY_FACE_EMPTY;
        return;
    }
}

/* The press flash lights any key except NONE, SENSOR, STATUS and WEATHER. */
static void apply_face_flash(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                             key_face_look_t *out)
{
    if (def->kind == KEY_NONE || def->kind == KEY_SENSOR || def->kind == KEY_STATUS ||
        def->kind == KEY_WEATHER) {
        return;
    }
    if (rt->flash_active && !deadline_reached(now_ms, rt->flash_until_ms)) {
        out->active = true;
    }
}

void key_view_face(const key_def_t *def, const key_runtime_t *rt, uint32_t now_ms,
                   key_face_look_t *out)
{
    char title[KEY_LABEL_MAX];

    if (def == NULL || rt == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof *out);
    out->icon = KEY_FACE_NO_ICON;

    build_title(def, title, sizeof title);
    build_face_look(def, rt, now_ms, title, out);
    apply_face_flash(def, rt, now_ms, out);
}

void key_face_from_look(const key_face_look_t *look, key_face_t *face)
{
    if (look == NULL || face == NULL) {
        return;
    }

    memset(face, 0, sizeof *face);
    face->kind = look->kind;
    face->role = look->role;
    face->active = look->active;
    face->unavailable = look->unavailable;
    face->accent = look->accent;
    face->icon = look->icon;
    face->icon_only = look->icon_only;
    face->label = look->label[0] != '\0' ? look->label : NULL;
    face->value = look->value[0] != '\0' ? look->value : NULL;
    face->unit = look->unit[0] != '\0' ? look->unit : NULL;
    face->chart_count = look->chart_count;
    face->chart_temp = look->chart_temp;
    face->chart_rain = look->chart_rain;
}

static int set_action(key_action_t *out, const char *domain, const char *service)
{
    copy_truncated(out->domain, sizeof out->domain, domain);
    copy_truncated(out->service, sizeof out->service, service);
    return KEY_ACTION_CALL;
}

/* set_action with the domain taken from entity_id (the text before the first '.'). */
static int set_entity_action(key_action_t *out, const char *entity_id, const char *service)
{
    const char *dot = strchr(entity_id, '.');
    size_t domain_len = dot != NULL ? (size_t)(dot - entity_id) : strlen(entity_id);

    copy_prefix(out->domain, sizeof out->domain, entity_id, domain_len);
    copy_truncated(out->service, sizeof out->service, service);
    return KEY_ACTION_CALL;
}

static bool confirm_in_time(const key_runtime_t *rt, uint32_t now_ms)
{
    return rt->confirm_active && !deadline_reached(now_ms, rt->confirm_until_ms);
}

int key_view_action(const key_def_t *def, const ha_state_t *state, bool confirmed,
                    key_action_t *out)
{
    if (def == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);

    switch (def->kind) {
    case KEY_NONE:
    case KEY_SENSOR:
    case KEY_STATUS:
    case KEY_WEATHER:
    case KEY_THERMOSTAT:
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
            return confirmed ? set_action(out, "lock", "unlock") : KEY_ACTION_CONFIRM;
        }
        return KEY_ACTION_NONE;
    case KEY_COVER:
        if (state == NULL) {
            return KEY_ACTION_NONE;
        }
        if (state_is(state, "closed")) {
            if (cover_asks_first(state) && !confirmed) {
                return KEY_ACTION_CONFIRM;
            }
            return set_action(out, "cover", "open_cover");
        }
        if (state_is(state, "open")) {
            return set_action(out, "cover", "close_cover");
        }
        if (state_is(state, "opening") || state_is(state, "closing")) {
            return set_action(out, "cover", "stop_cover");
        }
        return KEY_ACTION_NONE;
    case KEY_VACUUM:
        if (state == NULL) {
            return KEY_ACTION_NONE;
        }
        if (state_is(state, "cleaning")) {
            return set_action(out, "vacuum", "return_to_base");
        }
        if (state_is(state, "docked") || state_is(state, "idle") || state_is(state, "paused") ||
            state_is(state, "returning") || state_is(state, "error")) {
            return set_action(out, "vacuum", "start");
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
    case KEY_SWITCH:
        if (!key_kind_allows_entity(def->kind, def->entity_id)) {
            return KEY_ACTION_NONE;
        }
        return set_entity_action(out, def->entity_id, "toggle");
    case KEY_RUN:
        if (!key_kind_allows_entity(def->kind, def->entity_id)) {
            return KEY_ACTION_NONE;
        }
        if (entity_domain_is(def->entity_id, "scene") ||
            entity_domain_is(def->entity_id, "script")) {
            return set_entity_action(out, def->entity_id, "turn_on");
        }
        if (entity_domain_is(def->entity_id, "button") ||
            entity_domain_is(def->entity_id, "input_button")) {
            return set_entity_action(out, def->entity_id, "press");
        }
        return KEY_ACTION_NONE;
    default:
        return KEY_ACTION_NONE;
    }
}

static void start_flash(const key_def_t *def, key_runtime_t *rt, uint32_t now_ms)
{
    if (def->kind == KEY_NONE || def->kind == KEY_SENSOR || def->kind == KEY_STATUS ||
        def->kind == KEY_WEATHER) {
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

    if (def->kind == KEY_LIGHT || def->kind == KEY_SWITCH) {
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
    } else if (def->kind == KEY_COVER) {
        if (strcmp(action->service, "open_cover") == 0) {
            word = "OPENING...";
            timeout_ms = KEY_PENDING_LOCK_MS;
        } else if (strcmp(action->service, "close_cover") == 0) {
            word = "CLOSING...";
            timeout_ms = KEY_PENDING_LOCK_MS;
        }
    } else if (def->kind == KEY_VACUUM) {
        if (strcmp(action->service, "start") == 0) {
            word = "STARTING...";
            timeout_ms = KEY_PENDING_LOCK_MS;
        } else if (strcmp(action->service, "return_to_base") == 0) {
            word = "DOCKING...";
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

    if (def->kind == KEY_WEATHER) {
        if (rt->chart_active) {
            rt->chart_active = false;
            return KEY_ACTION_NONE;
        }
        rt->pending_active = false;
        rt->flash_active = true;
        rt->flash_until_ms = now_ms + KEY_FLASH_MS;
        copy_truncated(out->domain, sizeof out->domain, "weather");
        copy_truncated(out->service, sizeof out->service, "get_forecasts");
        return KEY_ACTION_FORECAST;
    }

    if (def->kind == KEY_THERMOSTAT) {
        memset(out, 0, sizeof *out);
        rt->pending_active = false;
        rt->flash_active = true;
        rt->flash_until_ms = now_ms + KEY_FLASH_MS;
        return KEY_ACTION_PAGE;
    }

    /* A new press retires whatever the last one was waiting for. */
    rt->pending_active = false;
    start_flash(def, rt, now_ms);

    const ha_state_t *state = rt->have_state ? &rt->state : NULL;
    int action = key_view_action(def, state, confirm_in_time(rt, now_ms), out);

    if (action == KEY_ACTION_CONFIRM) {
        rt->confirm_active = true;
        rt->confirm_until_ms = now_ms + KEY_CONFIRM_MS;
        return 0;
    }
    if (action != KEY_ACTION_CALL) {
        return 0;
    }

    /* The service call settles any press confirmation either way. */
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
    if (rt->chart_active && deadline_reached(now_ms, rt->chart_until_ms)) {
        rt->chart_active = false;
        cleared = true;
    }
    if (key_view_confirm_expired(rt, now_ms)) {
        cleared = true;
    }
    return cleared;
}

void key_view_show_forecast(const key_def_t *def, key_runtime_t *rt, const forecast_t *f,
                            uint32_t now_ms)
{
    if (def == NULL || rt == NULL || f == NULL) {
        return;
    }
    if (def->kind != KEY_WEATHER || f->count == 0) {
        return;
    }

    rt->forecast = *f;
    rt->chart_active = true;
    rt->chart_until_ms = now_ms + KEY_CHART_MS;
}
