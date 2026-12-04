#include "forecast.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* POST target for a weather entity's hourly forecast; "?return_response" asks HA for the data back. */
#define FORECAST_REQUEST_PATH "/api/services/weather/get_forecasts?return_response"

/* Which entry field the number being read fills. */
#define NUM_NONE     0
#define NUM_TEMP     1
#define NUM_PRECIP   2
#define NUM_CHANCE   3

#define KEY_BUFFER_SIZE ((uint8_t)sizeof(((forecast_parser_t *)0)->key))
#define NUM_BUFFER_SIZE ((uint8_t)sizeof(((forecast_parser_t *)0)->num))

static bool object_at(const forecast_parser_t *p, int depth)
{
    return depth >= 0 && depth < 32 && (p->object_mask & (1u << depth)) != 0;
}

static void set_object_at(forecast_parser_t *p, int depth, bool is_object)
{
    if (depth < 0 || depth >= 32) {
        return;
    }
    if (is_object) {
        p->object_mask |= 1u << depth;
    } else {
        p->object_mask &= ~(1u << depth);
    }
}

static bool key_is(const forecast_parser_t *p, const char *name)
{
    const size_t len = strlen(name);

    return p->key_valid && p->key_len == len && memcmp(p->key, name, len) == 0;
}

/* Round half away from zero; v is finite and within long's range. */
static long round_half_away(double v)
{
    return (long)(v >= 0.0 ? v + 0.5 : v - 0.5);
}

static int16_t round_temp(double v)
{
    if (v >= (double)INT16_MAX) {
        return INT16_MAX;
    }
    if (v <= (double)INT16_MIN) {
        return INT16_MIN;
    }
    return (int16_t)round_half_away(v);
}

static uint16_t round_rain_amount(double v)
{
    const double scaled = v * 100.0;

    if (scaled <= 0.0) {
        return 0;
    }
    if (scaled >= (double)UINT16_MAX) {
        return UINT16_MAX;
    }
    return (uint16_t)round_half_away(scaled);
}

static uint8_t round_chance(double v)
{
    if (v <= 0.0) {
        return 0;
    }
    if (v >= 100.0) {
        return 100;
    }
    return (uint8_t)round_half_away(v);
}

/* A JSON number starts with '-' or a digit; e/E/+/./- may follow. */
static bool is_number_start(char c)
{
    return c == '-' || (c >= '0' && c <= '9');
}

static bool is_number_char(char c)
{
    return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Start a number token, remembering which entry field (if any) it fills. */
static void begin_number(forecast_parser_t *p)
{
    p->num_active = true;
    p->num_valid = true;
    p->num_len = 0;
    p->num_target = NUM_NONE;

    if (p->entry_active && p->depth == p->entry_depth && p->value_pending && p->key_valid) {
        if (key_is(p, "temperature")) {
            p->num_target = NUM_TEMP;
        } else if (key_is(p, "precipitation")) {
            p->num_target = NUM_PRECIP;
        } else if (key_is(p, "precipitation_probability")) {
            p->num_target = NUM_CHANCE;
        }
    }
    p->value_pending = false;
}

static void append_number_char(forecast_parser_t *p, char c)
{
    if (p->num_len < NUM_BUFFER_SIZE) {
        p->num[p->num_len++] = c;
    } else {
        p->num_valid = false;
    }
}

/* Stop the number token and, when it filled an entry field, store it. */
static void finish_number(forecast_parser_t *p)
{
    if (!p->num_active) {
        return;
    }
    p->num_active = false;

    const uint8_t target = p->num_target;
    p->num_target = NUM_NONE;

    if (target == NUM_NONE || !p->num_valid) {
        return;
    }

    p->num[p->num_len] = '\0';
    char *end = NULL;
    const double value = strtod(p->num, &end);
    if (end == p->num || *end != '\0' || !isfinite(value)) {
        return;
    }

    if (target == NUM_TEMP) {
        p->entry_temp = round_temp(value);
        p->entry_has_temp = true;
    } else if (target == NUM_PRECIP) {
        p->entry_precip = round_rain_amount(value);
    } else if (target == NUM_CHANCE) {
        p->entry_chance = round_chance(value);
        p->entry_has_chance = true;
    }
}

static void begin_entry(forecast_parser_t *p, uint8_t *slot_count)
{
    if (!p->entry_active && p->in_forecast && p->depth == p->forecast_depth + 1 &&
        slot_count != NULL && *slot_count < FORECAST_HOURS) {
        p->entry_active = true;
        p->entry_depth = p->depth;
        p->entry_has_temp = false;
        p->entry_has_chance = false;
        p->entry_temp = 0;
        p->entry_precip = 0;
        p->entry_chance = 0;
    }
}

static void complete_entry(forecast_parser_t *p, uint8_t *slot_count)
{
    if (!p->entry_active) {
        return;
    }
    p->entry_active = false;

    if (!p->entry_has_temp || p->out == NULL || slot_count == NULL ||
        *slot_count >= FORECAST_HOURS) {
        return;
    }

    const uint8_t slot = *slot_count;
    p->out->temp[slot] = p->entry_temp;
    p->out->rain_amount[slot] = p->entry_precip;
    p->out->rain_chance[slot] = p->entry_chance;
    *slot_count = (uint8_t)(slot + 1);
    p->out->count = *slot_count;

    p->all_have_chance = p->all_have_chance && p->entry_has_chance;
    p->out->has_chance = p->all_have_chance;
}

static void begin_string(forecast_parser_t *p)
{
    const bool is_key = !p->value_pending && object_at(p, p->depth);

    p->in_string = true;
    p->escape = false;
    p->string_is_key = is_key;

    if (is_key) {
        p->key_len = 0;
        p->key_valid = false;
        p->key_overflow = false;
    } else {
        p->value_pending = false;
    }
}

static void append_key_char(forecast_parser_t *p, char c)
{
    if (!p->string_is_key) {
        return;
    }
    if (p->key_len < KEY_BUFFER_SIZE) {
        p->key[p->key_len++] = c;
    } else {
        p->key_overflow = true;
    }
}

static void feed_char(forecast_parser_t *p, char c, uint8_t *slot_count)
{
    if (p->in_string) {
        if (p->escape) {
            p->escape = false;
            append_key_char(p, c);
            return;
        }
        if (c == '\\') {
            p->escape = true;
            return;
        }
        if (c == '"') {
            p->in_string = false;
            if (p->string_is_key) {
                p->key_valid = !p->key_overflow;
                p->key_overflow = false;
            }
            return;
        }
        append_key_char(p, c);
        return;
    }

    if (c == '"') {
        begin_string(p);
        return;
    }

    if (c == '{') {
        p->depth++;
        set_object_at(p, p->depth, true);
        p->value_pending = false;
        begin_entry(p, slot_count);
        return;
    }

    if (c == '[') {
        p->depth++;
        set_object_at(p, p->depth, false);
        if (p->value_pending && !p->found_forecast && key_is(p, "forecast")) {
            p->found_forecast = true;
            p->in_forecast = true;
            p->forecast_depth = p->depth;
        }
        p->value_pending = false;
        return;
    }

    if (c == '}') {
        if (p->entry_active && p->depth == p->entry_depth) {
            complete_entry(p, slot_count);
        }
        if (p->depth > 0) {
            p->depth--;
        }
        p->value_pending = false;
        return;
    }

    if (c == ']') {
        if (p->in_forecast && p->depth == p->forecast_depth) {
            p->in_forecast = false;
            p->entry_active = false;
        }
        if (p->depth > 0) {
            p->depth--;
        }
        p->value_pending = false;
        return;
    }

    if (c == ':') {
        p->value_pending = true;
        return;
    }

    if (c == ',') {
        p->value_pending = false;
        return;
    }

    if (is_space(c)) {
        return;
    }

    p->value_pending = false;
}

void forecast_parse_begin(forecast_parser_t *p, forecast_t *out)
{
    if (p == NULL) {
        return;
    }

    memset(p, 0, sizeof *p);
    p->out = out;
    p->forecast_depth = -1;
    p->entry_depth = -1;
    p->num_target = NUM_NONE;
    p->all_have_chance = true;

    if (out != NULL) {
        memset(out, 0, sizeof *out);
    }
}

void forecast_parse_feed(forecast_parser_t *p, const char *data, size_t len)
{
    if (p == NULL || data == NULL || p->out == NULL) {
        return;
    }

    uint8_t *slot_count = &p->out->count;

    for (size_t i = 0; i < len; i++) {
        const char c = data[i];

        if (p->num_active) {
            if (is_number_char(c)) {
                append_number_char(p, c);
                continue;
            }
            finish_number(p);
        }

        if (!p->in_string && is_number_start(c)) {
            begin_number(p);
            append_number_char(p, c);
            continue;
        }

        feed_char(p, c, slot_count);
    }
}

int forecast_parse_finish(forecast_parser_t *p)
{
    if (p == NULL || p->out == NULL || p->out->count == 0) {
        return -1;
    }
    return 0;
}

/* An entity id may go into a JSON string only when it needs no escaping. */
static bool request_safe_entity_id(const char *entity_id)
{
    if (entity_id == NULL || entity_id[0] == '\0') {
        return false;
    }
    for (const unsigned char *c = (const unsigned char *)entity_id; *c != '\0'; c++) {
        if (*c == '"' || *c == '\\' || *c < 0x20 || *c == 0x7f) {
            return false;
        }
    }
    return true;
}

int forecast_request(const char *entity_id, char *path, size_t path_size, char *body,
                     size_t body_size)
{
    int written;

    if (path != NULL && path_size > 0) {
        path[0] = '\0';
    }
    if (body != NULL && body_size > 0) {
        body[0] = '\0';
    }
    if (!request_safe_entity_id(entity_id) || path == NULL || path_size == 0 ||
        body == NULL || body_size == 0) {
        return -1;
    }

    written = snprintf(path, path_size, "%s", FORECAST_REQUEST_PATH);
    if (written < 0 || (size_t)written >= path_size) {
        path[0] = '\0';
        return -1;
    }

    written = snprintf(body, body_size, "{\"entity_id\":\"%s\",\"type\":\"hourly\"}", entity_id);
    if (written < 0 || (size_t)written >= body_size) {
        path[0] = '\0';
        body[0] = '\0';
        return -1;
    }
    return 0;
}
