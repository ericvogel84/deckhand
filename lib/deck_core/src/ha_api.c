#include "ha_api.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../third_party/cJSON.h"

static bool is_lower_alnum(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
}

/* Entity ids: [a-z0-9_.], exactly one '.' and it is neither first nor last. */
bool ha_valid_entity_id(const char *entity_id)
{
    if (entity_id == NULL || entity_id[0] == '\0') {
        return false;
    }

    size_t len = 0;
    size_t dots = 0;

    for (const char *ch = entity_id; *ch != '\0'; ch++) {
        if (*ch == '.') {
            dots++;
        } else if (!is_lower_alnum(*ch) && *ch != '_') {
            return false;
        }
        len++;
    }

    return dots == 1 && entity_id[0] != '.' && entity_id[len - 1] != '.';
}

/* Domain and service names: non-empty [a-z0-9_]. */
static bool valid_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }

    for (const char *ch = name; *ch != '\0'; ch++) {
        if (!is_lower_alnum(*ch) && *ch != '_') {
            return false;
        }
    }
    return true;
}

/* Tokens: non-empty printable ASCII without spaces. */
static bool valid_token(const char *token)
{
    if (token == NULL || token[0] == '\0') {
        return false;
    }

    for (const char *ch = token; *ch != '\0'; ch++) {
        if (*ch < 0x21 || *ch > 0x7E) {
            return false;
        }
    }
    return true;
}

static void clear_output(char *out, size_t size)
{
    if (out != NULL && size > 0) {
        out[0] = '\0';
    }
}

static void copy_truncated(char *dst, size_t dst_size, const char *src)
{
    size_t len = strlen(src);

    if (len >= dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static const cJSON *find_attribute(const cJSON *attributes, const char *name)
{
    return cJSON_IsObject(attributes) ? cJSON_GetObjectItemCaseSensitive(attributes, name) : NULL;
}

/* Copy an attribute string to dst, or clear dst when absent or not a string. */
static void copy_attribute_or_clear(char *dst, size_t dst_size, const cJSON *attributes,
                                    const char *name)
{
    const cJSON *value = find_attribute(attributes, name);

    if (cJSON_IsString(value) && value->valuestring != NULL) {
        copy_truncated(dst, dst_size, value->valuestring);
    } else {
        dst[0] = '\0';
    }
}

/* Whole degrees as text, rounded half away from zero: 21.5 -> "22", -3.6 -> "-4". */
static void format_temperature(char *dst, size_t dst_size, double temperature)
{
    /* NaN fails both compares; huge values cannot be a reading. */
    if (!(temperature > -1e9 && temperature < 1e9)) {
        dst[0] = '\0';
        return;
    }

    const long long rounded = temperature >= 0.0 ? (long long)(temperature + 0.5)
                                                 : (long long)(temperature - 0.5);
    snprintf(dst, dst_size, "%lld", rounded);
}

/* Copy attributes.<name> as whole degrees, or clear dst when absent or not a number. */
static void copy_temperature_or_clear(char *dst, size_t dst_size, const cJSON *attributes,
                                      const char *name)
{
    const cJSON *value = find_attribute(attributes, name);

    if (cJSON_IsNumber(value)) {
        format_temperature(dst, dst_size, value->valuedouble);
    } else {
        dst[0] = '\0';
    }
}

/* Write prefix + middle + suffix into out, or -1 if it does not fit. */
static int build(char *out, size_t size, const char *first, const char *second,
                 const char *third)
{
    size_t first_len = strlen(first);
    size_t second_len = strlen(second);
    size_t third_len = strlen(third);
    size_t total = first_len + second_len + third_len;

    if (total + 1 > size) {
        return -1;
    }

    memcpy(out, first, first_len);
    memcpy(out + first_len, second, second_len);
    memcpy(out + first_len + second_len, third, third_len);
    out[total] = '\0';
    return (int)total;
}

int ha_parse_state(const char *json, size_t len, ha_state_t *out)
{
    if (out != NULL) {
        out->state[0] = '\0';
        out->unit[0] = '\0';
        out->device_class[0] = '\0';
        out->temperature[0] = '\0';
        out->current_temperature[0] = '\0';
        out->action[0] = '\0';
    }
    if (json == NULL || out == NULL || len == 0) {
        return -1;
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        return -1;
    }

    int rc = -1;
    if (cJSON_IsObject(root)) {
        const cJSON *state = cJSON_GetObjectItemCaseSensitive(root, "state");

        if (cJSON_IsString(state) && state->valuestring != NULL) {
            copy_truncated(out->state, sizeof out->state, state->valuestring);

            const cJSON *attributes = cJSON_GetObjectItemCaseSensitive(root, "attributes");
            copy_attribute_or_clear(out->unit, sizeof out->unit, attributes,
                                    "unit_of_measurement");
            copy_attribute_or_clear(out->device_class, sizeof out->device_class, attributes,
                                    "device_class");
            copy_temperature_or_clear(out->temperature, sizeof out->temperature, attributes,
                                      "temperature");
            copy_temperature_or_clear(out->current_temperature,
                                      sizeof out->current_temperature, attributes,
                                      "current_temperature");
            copy_attribute_or_clear(out->action, sizeof out->action, attributes, "hvac_action");
            rc = 0;
        }
    }

    cJSON_Delete(root);

    if (rc != 0) {
        out->state[0] = '\0';
        out->unit[0] = '\0';
        out->device_class[0] = '\0';
        out->temperature[0] = '\0';
        out->current_temperature[0] = '\0';
        out->action[0] = '\0';
    }
    return rc;
}

/* Rounded number for a climate field: half away from zero, false if not a finite number. */
static bool number_rounded(const cJSON *value, double scale, int *out)
{
    if (!cJSON_IsNumber(value)) {
        return false;
    }

    const double scaled = value->valuedouble * scale;

    /* NaN fails both compares; huge values cannot be a reading. */
    if (!(scaled > -1e8 && scaled < 1e8)) {
        return false;
    }
    *out = (int)(scaled >= 0.0 ? (long long)(scaled + 0.5) : (long long)(scaled - 0.5));
    return true;
}

static bool copy_tenths_attribute(const cJSON *attributes, const char *name, int *out)
{
    return number_rounded(find_attribute(attributes, name), 10.0, out);
}

static void copy_string_attribute(const cJSON *attributes, const char *name, char *dst,
                                  size_t dst_size)
{
    copy_attribute_or_clear(dst, dst_size, attributes, name);
}

/*
 * Copy string entries that fit CLIMATE_NAME_MAX into list, keeping at most
 * CLIMATE_LIST_MAX of them. Entries that are not strings or do not fit are
 * skipped. Returns the number kept.
 */
static uint8_t copy_name_list(const cJSON *array,
                              char list[CLIMATE_LIST_MAX][CLIMATE_NAME_MAX])
{
    uint8_t count = 0;
    const cJSON *item = NULL;

    if (!cJSON_IsArray(array)) {
        return 0;
    }

    cJSON_ArrayForEach(item, array) {
        if (count >= CLIMATE_LIST_MAX) {
            break;
        }
        if (!cJSON_IsString(item) || item->valuestring == NULL) {
            continue;
        }

        size_t len = strlen(item->valuestring);
        if (len >= CLIMATE_NAME_MAX) {
            continue;
        }
        memcpy(list[count], item->valuestring, len + 1);
        count++;
    }
    return count;
}

int ha_parse_climate(const char *json, size_t len, ha_climate_t *out)
{
    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);

    if (json == NULL || len == 0) {
        return -1;
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        return -1;
    }

    int rc = -1;
    if (cJSON_IsObject(root)) {
        const cJSON *state = cJSON_GetObjectItemCaseSensitive(root, "state");

        if (cJSON_IsString(state) && state->valuestring != NULL) {
            copy_truncated(out->mode, sizeof out->mode, state->valuestring);

            const cJSON *attributes = cJSON_GetObjectItemCaseSensitive(root, "attributes");

            copy_string_attribute(attributes, "hvac_action", out->action, sizeof out->action);
            out->has_current = copy_tenths_attribute(attributes, "current_temperature",
                                                     &out->current_x10);
            out->has_humidity = number_rounded(find_attribute(attributes, "current_humidity"),
                                               1.0, &out->humidity);
            out->has_target = copy_tenths_attribute(attributes, "temperature", &out->target_x10);
            out->has_low = copy_tenths_attribute(attributes, "target_temp_low", &out->low_x10);
            out->has_high = copy_tenths_attribute(attributes, "target_temp_high", &out->high_x10);

            char unit[HA_UNIT_MAX] = "";

            copy_string_attribute(attributes, "temperature_unit", unit, sizeof unit);
            out->fahrenheit = strcmp(unit, "\xC2\xB0" "F") == 0;

            out->step_x10 = out->fahrenheit ? 10 : 5;
            copy_tenths_attribute(attributes, "target_temp_step", &out->step_x10);

            out->min_x10 = out->fahrenheit ? 450 : 70;
            out->max_x10 = out->fahrenheit ? 950 : 350;
            copy_tenths_attribute(attributes, "min_temp", &out->min_x10);
            copy_tenths_attribute(attributes, "max_temp", &out->max_x10);

            out->mode_count = copy_name_list(find_attribute(attributes, "hvac_modes"), out->modes);
            out->fan_count = copy_name_list(find_attribute(attributes, "fan_modes"),
                                            out->fan_modes);
            out->preset_count = copy_name_list(find_attribute(attributes, "preset_modes"),
                                               out->presets);
            copy_string_attribute(attributes, "fan_mode", out->fan_mode, sizeof out->fan_mode);
            copy_string_attribute(attributes, "preset_mode", out->preset, sizeof out->preset);
            rc = 0;
        }
    }

    cJSON_Delete(root);

    if (rc != 0) {
        memset(out, 0, sizeof *out);
    }
    return rc;
}

int ha_state_path(const char *entity_id, char *out, size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || !ha_valid_entity_id(entity_id)) {
        return -1;
    }

    return build(out, size, "/api/states/", entity_id, "");
}

int ha_service_request(const char *domain, const char *service, const char *entity_id,
                       char *path, size_t path_size, char *body, size_t body_size)
{
    clear_output(path, path_size);
    clear_output(body, body_size);

    if (path == NULL || path_size == 0 || body == NULL || body_size == 0 ||
        !valid_name(domain) || !valid_name(service) || !ha_valid_entity_id(entity_id)) {
        return -1;
    }

    const char *path_prefix = "/api/services/";
    const char *body_prefix = "{\"entity_id\":\"";
    const char *body_suffix = "\"}";
    size_t domain_len = strlen(domain);
    size_t service_len = strlen(service);
    size_t entity_len = strlen(entity_id);
    size_t path_len = strlen(path_prefix) + domain_len + 1 + service_len;
    size_t body_len = strlen(body_prefix) + entity_len + strlen(body_suffix);

    if (path_len + 1 > path_size || body_len + 1 > body_size) {
        return -1;
    }

    size_t pos = 0;
    memcpy(path + pos, path_prefix, strlen(path_prefix));
    pos += strlen(path_prefix);
    memcpy(path + pos, domain, domain_len);
    pos += domain_len;
    path[pos++] = '/';
    memcpy(path + pos, service, service_len);
    pos += service_len;
    path[pos] = '\0';

    pos = 0;
    memcpy(body + pos, body_prefix, strlen(body_prefix));
    pos += strlen(body_prefix);
    memcpy(body + pos, entity_id, entity_len);
    pos += entity_len;
    memcpy(body + pos, body_suffix, strlen(body_suffix));
    pos += strlen(body_suffix);
    body[pos] = '\0';

    return (int)path_len;
}

int ha_auth_header(const char *token, char *out, size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || !valid_token(token)) {
        return -1;
    }

    return build(out, size, "Bearer ", token, "");
}
