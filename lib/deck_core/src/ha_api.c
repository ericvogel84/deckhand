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

/* Copy attributes.temperature as whole degrees, or clear dst when absent or not a number. */
static void copy_temperature_or_clear(char *dst, size_t dst_size, const cJSON *attributes)
{
    const cJSON *value = find_attribute(attributes, "temperature");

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
            copy_temperature_or_clear(out->temperature, sizeof out->temperature, attributes);
            rc = 0;
        }
    }

    cJSON_Delete(root);

    if (rc != 0) {
        out->state[0] = '\0';
        out->unit[0] = '\0';
        out->device_class[0] = '\0';
        out->temperature[0] = '\0';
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
