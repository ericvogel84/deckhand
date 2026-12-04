#include "ha_ws.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../third_party/cJSON.h"

static void clear_output(char *out, size_t size)
{
    if (out != NULL && size > 0) {
        out[0] = '\0';
    }
}

/* Copy at most dst_size-1 characters and always NUL-terminate. */
static void copy_truncated(char *dst, size_t dst_size, const char *src)
{
    size_t len = strlen(src);

    if (len >= dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* Domain and service names: non-empty [a-z0-9_]. */
static bool valid_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }

    for (const char *ch = name; *ch != '\0'; ch++) {
        if ((*ch < 'a' || *ch > 'z') && (*ch < '0' || *ch > '9') && *ch != '_') {
            return false;
        }
    }
    return true;
}

/* Tokens: non-empty printable ASCII without quotes or backslashes. */
static bool valid_token(const char *token)
{
    if (token == NULL || token[0] == '\0') {
        return false;
    }

    for (const char *ch = token; *ch != '\0'; ch++) {
        if (*ch < 0x21 || *ch > 0x7E || *ch == '"' || *ch == '\\') {
            return false;
        }
    }
    return true;
}

/* Append text to out at *pos, leaving room for the NUL. */
static bool append(char *out, size_t size, size_t *pos, const char *text)
{
    size_t len = strlen(text);

    if (*pos >= size || len >= size - *pos) {
        return false;
    }
    memcpy(out + *pos, text, len);
    *pos += len;
    out[*pos] = '\0';
    return true;
}

static bool append_string(char *out, size_t size, size_t *pos, const char *text)
{
    return append(out, size, pos, "\"") && append(out, size, pos, text) &&
           append(out, size, pos, "\"");
}

static bool build_subscribe(int id, const char *const *entity_ids, size_t count, char *out,
                            size_t size)
{
    char number[12];
    size_t pos = 0;

    snprintf(number, sizeof number, "%d", id);

    if (!append(out, size, &pos, "{\"id\":") || !append(out, size, &pos, number) ||
        !append(out, size, &pos, ",\"type\":\"subscribe_entities\",\"entity_ids\":[")) {
        return false;
    }

    for (size_t i = 0; i < count; i++) {
        if ((i > 0 && !append(out, size, &pos, ",")) ||
            !append_string(out, size, &pos, entity_ids[i])) {
            return false;
        }
    }

    return append(out, size, &pos, "]}");
}

static bool build_call(int id, const char *domain, const char *service, const char *entity_id,
                       char *out, size_t size)
{
    char number[12];
    size_t pos = 0;

    snprintf(number, sizeof number, "%d", id);

    if (!append(out, size, &pos, "{\"id\":") || !append(out, size, &pos, number) ||
        !append(out, size, &pos, ",\"type\":\"call_service\",\"domain\":") ||
        !append_string(out, size, &pos, domain) || !append(out, size, &pos, ",\"service\":") ||
        !append_string(out, size, &pos, service) ||
        !append(out, size, &pos, ",\"target\":{\"entity_id\":") ||
        !append_string(out, size, &pos, entity_id) || !append(out, size, &pos, "}}")) {
        return false;
    }
    return true;
}

int ha_ws_auth_msg(const char *token, char *out, size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || !valid_token(token)) {
        return -1;
    }

    size_t pos = 0;
    if (!append(out, size, &pos, "{\"type\":\"auth\",\"access_token\":") ||
        !append_string(out, size, &pos, token) || !append(out, size, &pos, "}")) {
        clear_output(out, size);
        return -1;
    }
    return (int)pos;
}

int ha_ws_subscribe_msg(int id, const char *const *entity_ids, size_t count, char *out,
                        size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || id < 1 || entity_ids == NULL || count == 0) {
        return -1;
    }
    for (size_t i = 0; i < count; i++) {
        if (!ha_valid_entity_id(entity_ids[i])) {
            return -1;
        }
    }
    if (!build_subscribe(id, entity_ids, count, out, size)) {
        clear_output(out, size);
        return -1;
    }
    return (int)strlen(out);
}

int ha_ws_call_msg(int id, const char *domain, const char *service, const char *entity_id,
                   char *out, size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || id < 1 || !valid_name(domain) || !valid_name(service) ||
        !ha_valid_entity_id(entity_id)) {
        return -1;
    }
    if (!build_call(id, domain, service, entity_id, out, size)) {
        clear_output(out, size);
        return -1;
    }
    return (int)strlen(out);
}

int ha_ws_ping_msg(int id, char *out, size_t size)
{
    clear_output(out, size);

    if (out == NULL || size == 0 || id < 1) {
        return -1;
    }

    int written = snprintf(out, size, "{\"id\":%d,\"type\":\"ping\"}", id);
    if (written < 0 || (size_t)written >= size) {
        clear_output(out, size);
        return -1;
    }
    return written;
}

static void copy_error_message(const cJSON *container, char *dst, size_t dst_size)
{
    const cJSON *message = cJSON_GetObjectItemCaseSensitive(container, "message");

    if (cJSON_IsString(message) && message->valuestring != NULL) {
        copy_truncated(dst, dst_size, message->valuestring);
    }
}

static ha_ws_type_t classify(const char *type)
{
    if (strcmp(type, "auth_required") == 0) {
        return HA_WS_AUTH_REQUIRED;
    }
    if (strcmp(type, "auth_ok") == 0) {
        return HA_WS_AUTH_OK;
    }
    if (strcmp(type, "auth_invalid") == 0) {
        return HA_WS_AUTH_INVALID;
    }
    if (strcmp(type, "result") == 0) {
        return HA_WS_RESULT;
    }
    if (strcmp(type, "event") == 0) {
        return HA_WS_EVENT;
    }
    if (strcmp(type, "pong") == 0) {
        return HA_WS_PONG;
    }
    return HA_WS_OTHER;
}

int ha_ws_parse(const char *json, size_t len, ha_ws_msg_t *msg)
{
    if (msg == NULL) {
        return -1;
    }
    memset(msg, 0, sizeof *msg);

    if (json == NULL || len == 0) {
        return -1;
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        return -1;
    }

    int rc = -1;
    if (cJSON_IsObject(root)) {
        const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");

        if (cJSON_IsString(type) && type->valuestring != NULL) {
            rc = 0;
            msg->type = classify(type->valuestring);

            const cJSON *id = cJSON_GetObjectItemCaseSensitive(root, "id");
            if (cJSON_IsNumber(id)) {
                msg->id = id->valueint;
            }

            if (msg->type == HA_WS_AUTH_INVALID) {
                copy_error_message(root, msg->error, sizeof msg->error);
            } else if (msg->type == HA_WS_RESULT) {
                const cJSON *success = cJSON_GetObjectItemCaseSensitive(root, "success");
                msg->success = cJSON_IsTrue(success);

                const cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "error");
                if (cJSON_IsObject(error)) {
                    copy_error_message(error, msg->error, sizeof msg->error);
                }
            }
        }
    }

    cJSON_Delete(root);
    return rc;
}

static bool is_event(const cJSON *root)
{
    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");

    return cJSON_IsString(type) && type->valuestring != NULL &&
           strcmp(type->valuestring, "event") == 0;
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

/* Copy an attribute string to dst when present, otherwise leave dst alone. */
static void copy_attribute_if_string(char *dst, size_t dst_size, const cJSON *attributes,
                                     const char *name)
{
    const cJSON *value = find_attribute(attributes, name);

    if (cJSON_IsString(value) && value->valuestring != NULL) {
        copy_truncated(dst, dst_size, value->valuestring);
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

/* Copy attributes.<name> when it is a number, otherwise leave dst alone. */
static void copy_temperature_if_number(char *dst, size_t dst_size, const cJSON *attributes,
                                       const char *name)
{
    const cJSON *value = find_attribute(attributes, name);

    if (cJSON_IsNumber(value)) {
        format_temperature(dst, dst_size, value->valuedouble);
    }
}

static void set_state(ha_state_t *state, const cJSON *value, const char *fallback)
{
    if (cJSON_IsString(value) && value->valuestring != NULL) {
        copy_truncated(state->state, sizeof state->state, value->valuestring);
    } else {
        copy_truncated(state->state, sizeof state->state, fallback);
    }
}

static int apply_added(const cJSON *added, ha_ws_lookup_fn lookup, void *ctx)
{
    int applied = 0;
    const cJSON *entity = NULL;

    cJSON_ArrayForEach(entity, added) {
        if (!cJSON_IsObject(entity) || entity->string == NULL) {
            continue;
        }
        ha_state_t *state = lookup(ctx, entity->string);
        if (state == NULL) {
            continue;
        }

        const cJSON *attributes = cJSON_GetObjectItemCaseSensitive(entity, "a");
        set_state(state, cJSON_GetObjectItemCaseSensitive(entity, "s"), "");
        copy_attribute_or_clear(state->unit, sizeof state->unit, attributes,
                                "unit_of_measurement");
        copy_attribute_or_clear(state->device_class, sizeof state->device_class, attributes,
                                "device_class");
        copy_temperature_or_clear(state->temperature, sizeof state->temperature, attributes,
                                  "temperature");
        copy_temperature_or_clear(state->current_temperature, sizeof state->current_temperature,
                                  attributes, "current_temperature");
        copy_attribute_or_clear(state->action, sizeof state->action, attributes, "hvac_action");
        applied++;
    }
    return applied;
}

static int apply_changed(const cJSON *changed, ha_ws_lookup_fn lookup, void *ctx)
{
    int applied = 0;
    const cJSON *entity = NULL;

    cJSON_ArrayForEach(entity, changed) {
        if (!cJSON_IsObject(entity) || entity->string == NULL) {
            continue;
        }
        ha_state_t *state = lookup(ctx, entity->string);
        if (state == NULL) {
            continue;
        }

        const cJSON *plus = cJSON_GetObjectItemCaseSensitive(entity, "+");
        if (cJSON_IsObject(plus)) {
            const cJSON *value = cJSON_GetObjectItemCaseSensitive(plus, "s");
            if (cJSON_IsString(value) && value->valuestring != NULL) {
                set_state(state, value, "");
            }

            const cJSON *attributes = cJSON_GetObjectItemCaseSensitive(plus, "a");
            copy_attribute_if_string(state->unit, sizeof state->unit, attributes,
                                     "unit_of_measurement");
            copy_attribute_if_string(state->device_class, sizeof state->device_class, attributes,
                                     "device_class");
            copy_temperature_if_number(state->temperature, sizeof state->temperature, attributes,
                                       "temperature");
            copy_temperature_if_number(state->current_temperature,
                                       sizeof state->current_temperature, attributes,
                                       "current_temperature");
            copy_attribute_if_string(state->action, sizeof state->action, attributes,
                                     "hvac_action");
        }

        const cJSON *minus = cJSON_GetObjectItemCaseSensitive(entity, "-");
        const cJSON *removed_attributes =
            cJSON_IsObject(minus) ? cJSON_GetObjectItemCaseSensitive(minus, "a") : NULL;
        if (cJSON_IsArray(removed_attributes)) {
            const cJSON *name = NULL;
            cJSON_ArrayForEach(name, removed_attributes) {
                if (!cJSON_IsString(name) || name->valuestring == NULL) {
                    continue;
                }
                if (strcmp(name->valuestring, "unit_of_measurement") == 0) {
                    state->unit[0] = '\0';
                } else if (strcmp(name->valuestring, "device_class") == 0) {
                    state->device_class[0] = '\0';
                } else if (strcmp(name->valuestring, "temperature") == 0) {
                    state->temperature[0] = '\0';
                } else if (strcmp(name->valuestring, "current_temperature") == 0) {
                    state->current_temperature[0] = '\0';
                } else if (strcmp(name->valuestring, "hvac_action") == 0) {
                    state->action[0] = '\0';
                }
            }
        }
        applied++;
    }
    return applied;
}

static int apply_removed(const cJSON *removed, ha_ws_lookup_fn lookup, void *ctx)
{
    int applied = 0;
    const cJSON *item = NULL;

    cJSON_ArrayForEach(item, removed) {
        if (!cJSON_IsString(item) || item->valuestring == NULL) {
            continue;
        }
        ha_state_t *state = lookup(ctx, item->valuestring);
        if (state == NULL) {
            continue;
        }

        copy_truncated(state->state, sizeof state->state, "unavailable");
        state->unit[0] = '\0';
        state->device_class[0] = '\0';
        state->temperature[0] = '\0';
        state->current_temperature[0] = '\0';
        state->action[0] = '\0';
        applied++;
    }
    return applied;
}

int ha_ws_apply_event(const char *json, size_t len, ha_ws_lookup_fn lookup, void *ctx)
{
    if (json == NULL || lookup == NULL) {
        return -1;
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        return -1;
    }

    int applied = 0;
    if (cJSON_IsObject(root) && is_event(root)) {
        const cJSON *event = cJSON_GetObjectItemCaseSensitive(root, "event");
        if (cJSON_IsObject(event)) {
            const cJSON *added = cJSON_GetObjectItemCaseSensitive(event, "a");
            const cJSON *changed = cJSON_GetObjectItemCaseSensitive(event, "c");
            const cJSON *removed = cJSON_GetObjectItemCaseSensitive(event, "r");

            if (cJSON_IsObject(added)) {
                applied += apply_added(added, lookup, ctx);
            }
            if (cJSON_IsObject(changed)) {
                applied += apply_changed(changed, lookup, ctx);
            }
            if (cJSON_IsArray(removed)) {
                applied += apply_removed(removed, lookup, ctx);
            }
        }
    }

    cJSON_Delete(root);
    return applied;
}
