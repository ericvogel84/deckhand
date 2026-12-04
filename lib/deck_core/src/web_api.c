#include "web_api.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../third_party/cJSON.h"

/* A slice of the caller's text; not NUL-terminated. */
typedef struct {
    const char *text;
    size_t len;
} span_t;

static bool is_blank(char ch)
{
    return ch == ' ' || ch == '\t';
}

/* Trim spaces and tabs at both ends of a NUL-terminated value. */
static span_t trim(const char *value)
{
    size_t len = strlen(value);
    size_t start = 0;

    while (start < len && is_blank(value[start])) {
        start++;
    }
    while (len > start && is_blank(value[len - 1])) {
        len--;
    }

    const span_t span = {value + start, len - start};
    return span;
}

static bool span_has_control(span_t span)
{
    for (size_t i = 0; i < span.len; i++) {
        if ((unsigned char)span.text[i] < 0x20) {
            return true;
        }
    }
    return false;
}

static bool span_starts_with(span_t span, const char *prefix)
{
    size_t len = strlen(prefix);

    return span.len >= len && memcmp(span.text, prefix, len) == 0;
}

static bool span_equals(span_t span, const char *word)
{
    size_t len = strlen(word);

    return span.len == len && memcmp(span.text, word, len) == 0;
}

/* The span of a NUL-terminated string. */
static span_t span_of(const char *text)
{
    const span_t span = {text, strlen(text)};
    return span;
}

static bool theme_id_from_name(span_t span, key_theme_id_t *theme)
{
    for (int id = 0; id < KEY_THEME_COUNT; id++) {
        const key_theme_t *known = key_theme((key_theme_id_t)id);

        if (known != NULL && span_equals(span, known->id)) {
            *theme = (key_theme_id_t)id;
            return true;
        }
    }
    return false;
}

static void clear_output(char *out, size_t size)
{
    if (out != NULL && size > 0) {
        out[0] = '\0';
    }
}

/* Copy at most dst_size-1 characters and always NUL-terminate. */
static void copy_text(char *dst, size_t dst_size, const char *src)
{
    size_t len = 0;

    while (len + 1 < dst_size && src[len] != '\0') {
        len++;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* Store a span, zero-filling the rest of the field so no old text survives. */
static void write_field(char *dst, size_t dst_size, span_t span)
{
    memcpy(dst, span.text, span.len);
    memset(dst + span.len, 0, dst_size - span.len);
}

static int failf(char *err, size_t err_size, const char *fmt, ...)
{
    if (err != NULL && err_size > 0) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(err, err_size, fmt, args);
        va_end(args);
    }
    return -1;
}

static int fail(char *err, size_t err_size, const char *message)
{
    return failf(err, err_size, "%s", message);
}

/* ---------- settings -> JSON ---------- */

static cJSON *key_to_json(const key_def_t *key)
{
    cJSON *object = cJSON_CreateObject();
    if (object == NULL) {
        return NULL;
    }

    const bool none = key->kind == KEY_NONE;
    const char *kind = key_kind_name(key->kind);
    const char *entity_id = none ? "" : key->entity_id;
    const char *label = none ? "" : key->label;

    if (cJSON_AddStringToObject(object, "kind", kind) == NULL ||
        cJSON_AddStringToObject(object, "entity_id", entity_id) == NULL ||
        cJSON_AddStringToObject(object, "label", label) == NULL) {
        cJSON_Delete(object);
        return NULL;
    }
    return object;
}

static cJSON *config_to_cjson(const deck_config_t *cfg)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return NULL;
    }

    cJSON *keys = NULL;
    const key_theme_t *theme = key_theme(cfg->theme);

    if (theme == NULL) {
        cJSON_Delete(root);
        return NULL;
    }

    bool ok = cJSON_AddStringToObject(root, "ha_url", cfg->ha_url) != NULL &&
              cJSON_AddBoolToObject(root, "ha_token_set", cfg->ha_token[0] != '\0') != NULL &&
              cJSON_AddStringToObject(root, "wifi_ssid", cfg->wifi_ssid) != NULL &&
              cJSON_AddBoolToObject(root, "wifi_password_set", cfg->wifi_password[0] != '\0') !=
                  NULL &&
              cJSON_AddStringToObject(root, "theme", cfg->theme_auto ? "auto" : theme->id) != NULL;

    if (ok) {
        keys = cJSON_AddArrayToObject(root, "keys");
        ok = keys != NULL;
    }

    for (size_t i = 0; ok && i < SD_KEY_COUNT; i++) {
        cJSON *item = key_to_json(&cfg->keys[i]);

        ok = item != NULL && cJSON_AddItemToArray(keys, item);
        if (item != NULL && !ok) {
            cJSON_Delete(item);
        }
    }

    if (!ok) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

/* Copy a JSON text into out; shared by the config and state writers. */
static int write_json(cJSON *root, char *out, size_t size)
{
    char *text = cJSON_PrintUnformatted(root);
    if (text == NULL) {
        return -1;
    }

    int rc = -2;
    size_t len = strlen(text);

    if (len + 1 <= size) {
        memcpy(out, text, len + 1);
        rc = (int)len;
    }

    cJSON_free(text);
    return rc;
}

int web_config_to_json(const deck_config_t *cfg, char *out, size_t size)
{
    clear_output(out, size);
    if (cfg == NULL || out == NULL) {
        return -1;
    }
    if (size == 0) {
        return -2;
    }

    cJSON *root = config_to_cjson(cfg);
    if (root == NULL) {
        return -1;
    }

    int rc = write_json(root, out, size);
    cJSON_Delete(root);

    if (rc < 0) {
        out[0] = '\0';
    }
    return rc;
}

/* ---------- JSON -> settings ---------- */

/* Copy cfg's text into a zeroed struct, so bytes after each NUL stay zero. */
static void copy_config(const deck_config_t *src, deck_config_t *dst)
{
    memset(dst, 0, sizeof *dst);
    copy_text(dst->ha_url, sizeof dst->ha_url, src->ha_url);
    copy_text(dst->ha_token, sizeof dst->ha_token, src->ha_token);
    copy_text(dst->wifi_ssid, sizeof dst->wifi_ssid, src->wifi_ssid);
    copy_text(dst->wifi_password, sizeof dst->wifi_password, src->wifi_password);
    dst->theme = src->theme;
    dst->theme_auto = src->theme_auto;

    for (size_t i = 0; i < SD_KEY_COUNT; i++) {
        dst->keys[i].kind = src->keys[i].kind;
        if (src->keys[i].kind != KEY_NONE) {
            copy_text(dst->keys[i].entity_id, sizeof dst->keys[i].entity_id,
                      src->keys[i].entity_id);
            copy_text(dst->keys[i].label, sizeof dst->keys[i].label, src->keys[i].label);
        }
    }
}

/* A string field of the top-level object, trimmed and validated. */
static int store_field(span_t span, char *dst, size_t dst_size, const char *name, char *err,
                       size_t err_size)
{
    if (span.len >= dst_size) {
        return failf(err, err_size, "%s is too long", name);
    }
    if (span_has_control(span)) {
        return failf(err, err_size, "%s contains invalid characters", name);
    }

    write_field(dst, dst_size, span);
    return 0;
}

static const cJSON *text_item(const cJSON *object, const char *name, char *err, size_t err_size)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);

    if (item == NULL) {
        return NULL;
    }
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        failf(err, err_size, "%s must be text", name);
        return NULL;
    }
    return item;
}

static int apply_text_field(const cJSON *object, const char *name, char *dst, size_t dst_size,
                            char *err, size_t err_size)
{
    if (cJSON_GetObjectItemCaseSensitive(object, name) == NULL) {
        return 0;
    }

    const cJSON *item = text_item(object, name, err, err_size);
    if (item == NULL) {
        return -1;
    }
    return store_field(trim(item->valuestring), dst, dst_size, name, err, err_size);
}

/* Secrets are write-only: missing or "" keeps the current value. */
static int apply_secret_field(const cJSON *object, const char *name, char *dst, size_t dst_size,
                              char *err, size_t err_size)
{
    if (cJSON_GetObjectItemCaseSensitive(object, name) == NULL) {
        return 0;
    }

    const cJSON *item = text_item(object, name, err, err_size);
    if (item == NULL) {
        return -1;
    }

    span_t span = trim(item->valuestring);
    if (span.len == 0) {
        return 0;
    }
    return store_field(span, dst, dst_size, name, err, err_size);
}

static int apply_ha_url(const cJSON *object, deck_config_t *cfg, char *err, size_t err_size)
{
    if (cJSON_GetObjectItemCaseSensitive(object, "ha_url") == NULL) {
        return 0;
    }

    const cJSON *item = text_item(object, "ha_url", err, err_size);
    if (item == NULL) {
        return -1;
    }

    span_t span = trim(item->valuestring);
    while (span.len > 0 && span.text[span.len - 1] == '/') {
        span.len--;
    }

    int rc = store_field(span, cfg->ha_url, sizeof cfg->ha_url, "ha_url", err, err_size);
    if (rc != 0) {
        return rc;
    }
    if (!span_starts_with(span, "http://") && !span_starts_with(span, "https://")) {
        return fail(err, err_size, "ha_url must start with http:// or https://");
    }
    return 0;
}

static int apply_theme(const cJSON *object, deck_config_t *cfg, char *err, size_t err_size)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, "theme");

    if (item == NULL) {
        return 0;
    }

    if (cJSON_IsString(item) && item->valuestring != NULL) {
        span_t value = trim(item->valuestring);

        if (span_equals(value, "auto")) {
            cfg->theme = KEY_THEME_RISO_PAPER;
            cfg->theme_auto = true;
            return 0;
        }

        key_theme_id_t theme;
        if (theme_id_from_name(value, &theme)) {
            cfg->theme = theme;
            cfg->theme_auto = false;
            return 0;
        }
    }
    return fail(err, err_size, "theme must be riso-paper, north-woods or auto");
}

/* An input buffer big enough for the longest kind word ("media_play_pause"). */
#define KIND_WORD_MAX 24

/*
 * Validate a trimmed entity id for kind and store it in key->entity_id.
 * prefix is "" for the settings page press or "key N: " for a save, and starts
 * every message.
 */
static int store_entity(span_t entity, key_kind_t kind, key_def_t *key, const char *prefix,
                        char *err, size_t err_size)
{
    if (entity.len == 0) {
        return failf(err, err_size, "%smissing entity", prefix);
    }
    if (entity.len >= sizeof key->entity_id) {
        return failf(err, err_size, "%sentity_id is too long", prefix);
    }
    if (span_has_control(entity)) {
        return failf(err, err_size, "%sentity_id contains invalid characters", prefix);
    }

    char entity_id[CFG_ENTITY_MAX];
    memcpy(entity_id, entity.text, entity.len);
    entity_id[entity.len] = '\0';

    if (!ha_valid_entity_id(entity_id) || !key_kind_allows_entity(kind, entity_id)) {
        char choices[64];

        key_kind_domain_choices(kind, choices, sizeof choices);
        return failf(err, err_size, "%s'%.*s' is not a %s entity", prefix, (int)entity.len,
                     entity.text, choices);
    }

    write_field(key->entity_id, sizeof key->entity_id, entity);
    return 0;
}

/* The kind for a trimmed kind word; prefix leads every message like store_entity. */
static int store_kind(span_t kind_span, key_kind_t *kind, const char *prefix, char *err,
                      size_t err_size)
{
    char kind_word[KIND_WORD_MAX];

    if (span_equals(kind_span, "none")) {
        *kind = KEY_NONE;
        return 0;
    }
    if (kind_span.len >= sizeof kind_word) {
        return failf(err, err_size, "%sunknown type '%.*s'", prefix, (int)kind_span.len,
                     kind_span.text);
    }
    memcpy(kind_word, kind_span.text, kind_span.len);
    kind_word[kind_span.len] = '\0';

    *kind = key_kind_from_name(kind_word);
    if (*kind == KEY_NONE) {
        return failf(err, err_size, "%sunknown type '%s'", prefix, kind_word);
    }
    return 0;
}

static int apply_key_entity(const cJSON *item, int number, key_kind_t kind, key_def_t *key,
                            char *err, size_t err_size)
{
    const cJSON *entity_item = cJSON_GetObjectItemCaseSensitive(item, "entity_id");
    char prefix[16];

    if (entity_item != NULL && (!cJSON_IsString(entity_item) || entity_item->valuestring == NULL)) {
        return failf(err, err_size, "key %d: entity_id must be text", number);
    }

    (void)snprintf(prefix, sizeof prefix, "key %d: ", number);

    span_t entity = {NULL, 0};
    if (entity_item != NULL) {
        entity = trim(entity_item->valuestring);
    }
    return store_entity(entity, kind, key, prefix, err, err_size);
}

static int apply_key_label(const cJSON *item, int number, key_def_t *key, char *err,
                           size_t err_size)
{
    const cJSON *label_item = cJSON_GetObjectItemCaseSensitive(item, "label");

    if (label_item != NULL && (!cJSON_IsString(label_item) || label_item->valuestring == NULL)) {
        return failf(err, err_size, "key %d: label must be text", number);
    }
    if (label_item == NULL) {
        return 0; /* optional, default "" */
    }

    span_t label = trim(label_item->valuestring);
    if (label.len >= sizeof key->label) {
        return failf(err, err_size, "key %d: label is too long", number);
    }
    if (span_has_control(label)) {
        return failf(err, err_size, "key %d: label contains invalid characters", number);
    }

    write_field(key->label, sizeof key->label, label);
    return 0;
}

static int apply_key(const cJSON *item, int number, key_def_t *key, char *err, size_t err_size)
{
    char prefix[16];

    if (!cJSON_IsObject(item)) {
        return failf(err, err_size, "key %d is not valid", number);
    }

    const cJSON *kind_item = cJSON_GetObjectItemCaseSensitive(item, "kind");
    if (!cJSON_IsString(kind_item) || kind_item->valuestring == NULL) {
        return failf(err, err_size, "key %d: kind must be text", number);
    }

    memset(key, 0, sizeof *key);
    (void)snprintf(prefix, sizeof prefix, "key %d: ", number);

    int rc = store_kind(trim(kind_item->valuestring), &key->kind, prefix, err, err_size);
    if (rc != 0 || key->kind == KEY_NONE) {
        return rc;
    }

    rc = apply_key_entity(item, number, key->kind, key, err, err_size);
    if (rc != 0) {
        return rc;
    }
    return apply_key_label(item, number, key, err, err_size);
}

static int apply_keys(const cJSON *object, deck_config_t *cfg, char *err, size_t err_size)
{
    const cJSON *keys = cJSON_GetObjectItemCaseSensitive(object, "keys");

    if (keys == NULL) {
        return 0;
    }
    if (!cJSON_IsArray(keys) || cJSON_GetArraySize(keys) != SD_KEY_COUNT) {
        return fail(err, err_size, "keys must be a list of 15");
    }

    memset(cfg->keys, 0, sizeof cfg->keys);
    for (int i = 0; i < SD_KEY_COUNT; i++) {
        int rc = apply_key(cJSON_GetArrayItem(keys, i), i + 1, &cfg->keys[i], err, err_size);

        if (rc != 0) {
            return rc;
        }
    }
    return 0;
}

int web_config_from_json(const char *json, size_t len, const deck_config_t *current,
                         deck_config_t *out, char *err, size_t err_size)
{
    if (err != NULL && err_size > 0) {
        err[0] = '\0';
    }
    if (json == NULL || current == NULL || out == NULL || len == 0) {
        return fail(err, err_size, "bad JSON");
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        return fail(err, err_size, "bad JSON");
    }
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return fail(err, err_size, "bad JSON");
    }

    deck_config_t result;
    copy_config(current, &result);

    int rc = apply_ha_url(root, &result, err, err_size);
    if (rc == 0) {
        rc = apply_secret_field(root, "ha_token", result.ha_token, sizeof result.ha_token, err,
                                err_size);
    }
    if (rc == 0) {
        rc = apply_text_field(root, "wifi_ssid", result.wifi_ssid, sizeof result.wifi_ssid, err,
                              err_size);
    }
    if (rc == 0) {
        rc = apply_secret_field(root, "wifi_password", result.wifi_password,
                                sizeof result.wifi_password, err, err_size);
    }
    if (rc == 0) {
        rc = apply_theme(root, &result, err, err_size);
    }
    if (rc == 0) {
        rc = apply_keys(root, &result, err, err_size);
    }
    if (rc == 0 && result.ha_url[0] == '\0') {
        rc = fail(err, err_size, "ha_url is required");
    }
    if (rc == 0 && result.ha_token[0] == '\0') {
        rc = fail(err, err_size, "ha_token is required");
    }

    cJSON_Delete(root);

    if (rc != 0) {
        return -1;
    }
    *out = result;
    return 0;
}

/* ---------- template body + state JSON ---------- */

/*
 * The template text ends a line with a real newline and separates the entity
 * id from the name with a real tab; in JSON those are "\n" and "\t", and the
 * Jinja replace() arguments need a literal backslash ("\\t", "\\n").
 */
static const char ENTITY_TEMPLATE_BODY[] =
    "{\"template\":\"{% for s in states if s.domain in "
    "['sensor','light','lock','cover','weather','climate','media_player','switch',"
    "'input_boolean','fan',"
    "'automation','scene','script','button','input_button',"
    "'binary_sensor','person','device_tracker','vacuum'] %}"
    "{{ s.entity_id }}\\t"
    "{{ s.name | replace('\\\\t',' ') | replace('\\\\n',' ') }}\\n"
    "{% endfor %}\"}";

const char *web_entity_template_body(void)
{
    return ENTITY_TEMPLATE_BODY;
}

int web_state_to_json(const ha_state_t *state, char *out, size_t size)
{
    clear_output(out, size);
    if (state == NULL || out == NULL) {
        return -1;
    }
    if (size == 0) {
        return -2;
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return -1;
    }
    if (cJSON_AddStringToObject(root, "state", state->state) == NULL ||
        cJSON_AddStringToObject(root, "unit", state->unit) == NULL) {
        cJSON_Delete(root);
        return -1;
    }

    int rc = write_json(root, out, size);
    cJSON_Delete(root);

    if (rc < 0) {
        out[0] = '\0';
    }
    return rc;
}

/* ---------- Wi-Fi scan -> JSON ---------- */

/* Bounded compare: the fields are fixed size and should be NUL-terminated. */
static bool ssid_same(const char *a, const char *b)
{
    return strncmp(a, b, CFG_SSID_MAX) == 0;
}

/*
 * True when nets[index] is the entry that stands for its ssid: the highest
 * rssi, and the earliest one on a tie.
 */
static bool is_strongest_for_ssid(const web_wifi_net_t *nets, size_t count, size_t index)
{
    for (size_t i = 0; i < count; i++) {
        if (i == index || !ssid_same(nets[i].ssid, nets[index].ssid)) {
            continue;
        }
        if (nets[i].rssi > nets[index].rssi) {
            return false;
        }
        if (nets[i].rssi == nets[index].rssi && i < index) {
            return false;
        }
    }
    return true;
}

/* Insert keeping strongest first; an equal rssi goes after the others. */
static void insert_listed(web_wifi_net_t *listed, size_t *count, const web_wifi_net_t *net)
{
    size_t position = 0;

    while (position < *count && listed[position].rssi >= net->rssi) {
        position++;
    }
    if (position >= WEB_WIFI_MAX_LISTED) {
        return;
    }

    size_t last = *count < WEB_WIFI_MAX_LISTED ? *count : WEB_WIFI_MAX_LISTED - 1;

    for (size_t i = last; i > position; i--) {
        listed[i] = listed[i - 1];
    }
    listed[position] = *net;
    if (*count < WEB_WIFI_MAX_LISTED) {
        (*count)++;
    }
}

/* The listed networks: visible, one per ssid, strongest first, bounded. */
static size_t list_visible_networks(const web_wifi_net_t *nets, size_t count,
                                    web_wifi_net_t *listed)
{
    size_t listed_count = 0;

    for (size_t i = 0; i < count; i++) {
        if (nets[i].ssid[0] == '\0' || !is_strongest_for_ssid(nets, count, i)) {
            continue;
        }
        insert_listed(listed, &listed_count, &nets[i]);
    }
    return listed_count;
}

static cJSON *wifi_net_to_json(const web_wifi_net_t *net)
{
    cJSON *object = cJSON_CreateObject();
    if (object == NULL) {
        return NULL;
    }

    if (cJSON_AddStringToObject(object, "ssid", net->ssid) == NULL ||
        cJSON_AddNumberToObject(object, "rssi", net->rssi) == NULL ||
        cJSON_AddBoolToObject(object, "secure", net->secure) == NULL) {
        cJSON_Delete(object);
        return NULL;
    }
    return object;
}

int web_wifi_scan_to_json(const web_wifi_net_t *nets, size_t count, char *out, size_t size)
{
    clear_output(out, size);
    if (out == NULL || (nets == NULL && count > 0)) {
        return -1;
    }
    if (size == 0) {
        return -2;
    }

    web_wifi_net_t listed[WEB_WIFI_MAX_LISTED];
    size_t listed_count = 0;

    if (count > 0) {
        listed_count = list_visible_networks(nets, count, listed);
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return -1;
    }

    cJSON *array = cJSON_AddArrayToObject(root, "networks");
    bool ok = array != NULL;

    for (size_t i = 0; ok && i < listed_count; i++) {
        cJSON *item = wifi_net_to_json(&listed[i]);

        ok = item != NULL && cJSON_AddItemToArray(array, item);
        if (item != NULL && !ok) {
            cJSON_Delete(item);
        }
    }

    if (!ok) {
        cJSON_Delete(root);
        return -1;
    }

    int rc = write_json(root, out, size);
    cJSON_Delete(root);

    if (rc < 0) {
        out[0] = '\0';
    }
    return rc;
}

/* ---------- deck status -> JSON ---------- */

int web_status_to_json(const web_status_t *st, char *out, size_t size)
{
    clear_output(out, size);
    if (st == NULL || out == NULL) {
        return -1;
    }
    if (size == 0) {
        return -1;
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return -1;
    }

    cJSON *wifi = NULL;
    bool ok = cJSON_AddStringToObject(root, "ha", st->ha_live ? "connected" : "offline") != NULL;

    if (ok) {
        wifi = cJSON_AddObjectToObject(root, "wifi");
        ok = wifi != NULL;
    }
    if (ok) {
        ok = cJSON_AddStringToObject(wifi, "ssid", st->wifi_ssid) != NULL;
    }
    if (ok) {
        ok = st->has_rssi ? cJSON_AddNumberToObject(wifi, "rssi", st->rssi) != NULL
                          : cJSON_AddNullToObject(wifi, "rssi") != NULL;
    }
    if (ok) {
        ok = cJSON_AddNumberToObject(root, "boot", (double)st->boot_id) != NULL;
    }

    if (!ok) {
        cJSON_Delete(root);
        return -1;
    }

    int rc = write_json(root, out, size);
    cJSON_Delete(root);

    if (rc < 0) {
        out[0] = '\0';
        return -1;
    }
    return rc;
}

/* ---------- press from the settings page ---------- */

static int read_press_kind(const cJSON *root, key_def_t *key, char *err, size_t err_size)
{
    const cJSON *kind_item = cJSON_GetObjectItemCaseSensitive(root, "kind");

    if (!cJSON_IsString(kind_item) || kind_item->valuestring == NULL) {
        return fail(err, err_size, "kind must be text");
    }

    key_kind_t kind = KEY_NONE;
    int rc = store_kind(trim(kind_item->valuestring), &kind, "", err, err_size);
    if (rc != 0) {
        return rc;
    }
    if (kind == KEY_NONE || kind == KEY_SENSOR || kind == KEY_STATUS || kind == KEY_WEATHER) {
        return fail(err, err_size, "nothing to press");
    }

    key->kind = kind;
    return 0;
}

static int read_press_entity(const cJSON *root, key_def_t *key, char *err, size_t err_size)
{
    const cJSON *entity_item = cJSON_GetObjectItemCaseSensitive(root, "entity_id");

    if (entity_item != NULL && (!cJSON_IsString(entity_item) || entity_item->valuestring == NULL)) {
        return fail(err, err_size, "entity_id must be text");
    }

    span_t entity = {NULL, 0};
    if (entity_item != NULL) {
        entity = trim(entity_item->valuestring);
    }
    return store_entity(entity, key->kind, key, "", err, err_size);
}

static int read_press_confirm(const cJSON *root, bool *confirm, char *err, size_t err_size)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "confirm");

    if (item == NULL) {
        *confirm = false;
        return 0;
    }
    if (!cJSON_IsBool(item)) {
        return fail(err, err_size, "confirm must be true or false");
    }

    *confirm = cJSON_IsTrue(item) != 0;
    return 0;
}

int web_press_from_json(const char *json, size_t len, key_def_t *def, bool *confirm, char *err,
                        size_t err_size)
{
    if (err != NULL && err_size > 0) {
        err[0] = '\0';
    }
    if (json == NULL || def == NULL || confirm == NULL || len == 0) {
        return fail(err, err_size, "bad JSON");
    }

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        return fail(err, err_size, "bad JSON");
    }
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return fail(err, err_size, "bad JSON");
    }

    key_def_t key;
    bool wants_confirm = false;

    memset(&key, 0, sizeof key);
    int rc = read_press_kind(root, &key, err, err_size);
    if (rc == 0) {
        rc = read_press_entity(root, &key, err, err_size);
    }
    if (rc == 0) {
        rc = read_press_confirm(root, &wants_confirm, err, err_size);
    }

    cJSON_Delete(root);

    if (rc != 0) {
        return -1;
    }
    *def = key;
    *confirm = wants_confirm;
    return 0;
}

bool web_press_needs_state(const key_def_t *def)
{
    return def != NULL && (def->kind == KEY_LOCK || def->kind == KEY_COVER ||
                           def->kind == KEY_VACUUM);
}

int web_press_action(const key_def_t *def, const ha_state_t *state, bool confirm,
                     key_action_t *out)
{
    if (def == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof *out);

    if ((def->kind == KEY_LOCK || def->kind == KEY_COVER || def->kind == KEY_VACUUM) &&
        state == NULL) {
        return -1;
    }

    /* The deck and the settings page share one rule function; the KEY_ACTION_*
       and WEB_PRESS_* values are the same numbers. */
    return key_view_action(def, state, confirm, out);
}

const char *web_press_confirm_word(const key_def_t *def)
{
    if (def == NULL) {
        return "";
    }

    switch (def->kind) {
    case KEY_LOCK:
        return "unlock";
    case KEY_COVER:
        return "open";
    default:
        return "";
    }
}

/* ---------- key previews ---------- */

static int hex_digit(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

static bool is_continuation(unsigned char ch)
{
    return (ch & 0xC0) == 0x80;
}

/* Strict UTF-8: no overlong forms, surrogates or code points above U+10FFFF. */
static bool is_valid_utf8(const char *text, size_t len)
{
    const unsigned char *bytes = (const unsigned char *)text;
    size_t i = 0;

    while (i < len) {
        unsigned char lead = bytes[i];
        unsigned char low = 0x80;
        unsigned char high = 0xBF;
        size_t tail;

        if (lead < 0x80) {
            i++;
            continue;
        }
        if (lead >= 0xC2 && lead <= 0xDF) {
            tail = 1;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            tail = 2;
            if (lead == 0xE0) {
                low = 0xA0;
            } else if (lead == 0xED) {
                high = 0x9F;
            }
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            tail = 3;
            if (lead == 0xF0) {
                low = 0x90;
            } else if (lead == 0xF4) {
                high = 0x8F;
            }
        } else {
            return false;
        }
        if (i + tail >= len) {
            return false;
        }
        if (bytes[i + 1] < low || bytes[i + 1] > high) {
            return false;
        }
        for (size_t k = 2; k <= tail; k++) {
            if (!is_continuation(bytes[i + k])) {
                return false;
            }
        }
        i += tail + 1;
    }
    return true;
}

/*
 * Decode one query value into dst: '+' is a space and %XX is one byte. The
 * rest of dst is zeroed. Returns -1 on a bad escape, a control character,
 * invalid UTF-8, or a value that does not fit.
 */
static int decode_value(span_t raw, char *dst, size_t dst_size)
{
    size_t used = 0;

    memset(dst, 0, dst_size);
    for (size_t i = 0; i < raw.len; i++) {
        unsigned char ch = (unsigned char)raw.text[i];

        if (ch == '+') {
            ch = ' ';
        } else if (ch == '%') {
            int high;
            int low;

            if (i + 2 >= raw.len) {
                return -1;
            }
            high = hex_digit(raw.text[i + 1]);
            low = hex_digit(raw.text[i + 2]);
            if (high < 0 || low < 0) {
                return -1;
            }
            ch = (unsigned char)(high * 16 + low);
            i += 2;
        }
        if (ch < 0x20 || ch == 0x7F) {
            return -1;
        }
        if (used + 1 >= dst_size) {
            return -1;
        }
        dst[used++] = (char)ch;
    }
    return is_valid_utf8(dst, used) ? 0 : -1;
}

/* True and the raw value when item is "name=value". */
static bool item_value(span_t item, const char *name, span_t *value)
{
    size_t len = strlen(name);

    if (item.len <= len || item.text[len] != '=' || memcmp(item.text, name, len) != 0) {
        return false;
    }
    value->text = item.text + len + 1;
    value->len = item.len - len - 1;
    return true;
}

int web_preview_parse(const char *query, key_def_t *def, int *theme)
{
    char kind_word[KIND_WORD_MAX];
    char theme_word[KIND_WORD_MAX];
    bool have_kind = false;
    bool have_entity = false;
    int parsed_theme = KEY_THEME_RISO_PAPER;

    if (query == NULL || def == NULL || theme == NULL) {
        return -1;
    }
    memset(def, 0, sizeof *def);

    for (const char *p = query; *p != '\0';) {
        const char *amp = strchr(p, '&');
        span_t item = {p, amp == NULL ? strlen(p) : (size_t)(amp - p)};
        span_t value;

        if (item_value(item, "kind", &value)) {
            if (decode_value(value, kind_word, sizeof kind_word) != 0) {
                return -1;
            }
            have_kind = true;
        } else if (item_value(item, "entity_id", &value)) {
            if (decode_value(value, def->entity_id, sizeof def->entity_id) != 0) {
                return -1;
            }
            have_entity = true;
        } else if (item_value(item, "label", &value)) {
            if (decode_value(value, def->label, sizeof def->label) != 0) {
                return -1;
            }
        } else if (item_value(item, "theme", &value)) {
            if (decode_value(value, theme_word, sizeof theme_word) != 0) {
                return -1;
            }
            if (span_equals(span_of(theme_word), "auto")) {
                parsed_theme = -1;
            } else {
                key_theme_id_t id;

                if (!theme_id_from_name(span_of(theme_word), &id)) {
                    return -1;
                }
                parsed_theme = id;
            }
        }

        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }

    if (!have_kind) {
        return -1;
    }

    key_kind_t kind;
    if (span_equals(span_of(kind_word), "none")) {
        kind = KEY_NONE;
    } else {
        kind = key_kind_from_name(kind_word);
        if (kind == KEY_NONE) {
            return -1;
        }
    }

    if (kind == KEY_NONE) {
        memset(def->entity_id, 0, sizeof def->entity_id);
        memset(def->label, 0, sizeof def->label);
    } else {
        if (!have_entity || def->entity_id[0] == '\0') {
            return -1;
        }
        if (!ha_valid_entity_id(def->entity_id) ||
            !key_kind_allows_entity(kind, def->entity_id)) {
            return -1;
        }
    }

    def->kind = kind;
    *theme = parsed_theme;
    return 0;
}

int web_preview_render(const key_def_t *def, const ha_state_t *state, const key_theme_t *theme,
                       key_image_t *img)
{
    if (def == NULL || theme == NULL || img == NULL) {
        return -1;
    }

    key_runtime_t runtime;
    key_face_look_t look;
    key_face_t face;

    memset(&runtime, 0, sizeof runtime);
    if (state != NULL) {
        runtime.have_state = true;
        runtime.state = *state;
    }

    key_view_face(def, &runtime, 0, &look);
    key_face_from_look(&look, &face);
    return key_face_render(img, theme, &face) < 0 ? -1 : 0;
}
