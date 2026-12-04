#include "deck_config.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* A slice of the caller's text. */
typedef struct {
    const char *text;
    size_t len;
} span_t;

/* Longest list is four domains, plus a NULL sentinel. */
#define KIND_DOMAIN_MAX 5

typedef struct {
    const char *name;                      /* config-file word */
    const char *domains[KIND_DOMAIN_MAX];  /* allowed entity id domains, NULL-terminated */
    key_kind_t kind;
} kind_info_t;

static const kind_info_t KINDS[] = {
    {"sensor", {"sensor"}, KEY_SENSOR},
    {"light", {"light"}, KEY_LIGHT},
    {"lock", {"lock"}, KEY_LOCK},
    {"media_prev", {"media_player"}, KEY_MEDIA_PREV},
    {"media_play_pause", {"media_player"}, KEY_MEDIA_PLAY_PAUSE},
    {"media_next", {"media_player"}, KEY_MEDIA_NEXT},
    {"media_vol_down", {"media_player"}, KEY_MEDIA_VOL_DOWN},
    {"media_vol_up", {"media_player"}, KEY_MEDIA_VOL_UP},
    {"switch", {"switch", "input_boolean", "fan", "automation"}, KEY_SWITCH},
    {"run", {"scene", "script", "button", "input_button"}, KEY_RUN},
    {"status", {"binary_sensor", "person", "device_tracker"}, KEY_STATUS},
    {"cover", {"cover"}, KEY_COVER},
    {"weather", {"weather"}, KEY_WEATHER},
    {"thermostat", {"climate"}, KEY_THERMOSTAT},
    {"vacuum", {"vacuum"}, KEY_VACUUM},
};

#define KIND_COUNT (sizeof KINDS / sizeof KINDS[0])

static bool is_blank(char ch)
{
    return ch == ' ' || ch == '\t';
}

static span_t trim_span(const char *text, size_t len)
{
    size_t start = 0;

    while (start < len && is_blank(text[start])) {
        start++;
    }
    while (len > start && is_blank(text[len - 1])) {
        len--;
    }

    const span_t trimmed = {text + start, len - start};
    return trimmed;
}

static bool span_equals(span_t span, const char *word)
{
    size_t len = strlen(word);

    return span.len == len && memcmp(span.text, word, len) == 0;
}

static bool span_starts_with(span_t span, const char *prefix)
{
    size_t len = strlen(prefix);

    return span.len >= len && memcmp(span.text, prefix, len) == 0;
}

static int set_error(char *err, size_t err_size, const char *message)
{
    if (err != NULL && err_size > 0) {
        snprintf(err, err_size, "%s", message);
    }
    return -1;
}

static int line_error(char *err, size_t err_size, unsigned line_no, const char *fmt, ...)
{
    if (err != NULL && err_size > 0) {
        int written = snprintf(err, err_size, "line %u: ", line_no);

        if (written > 0 && (size_t)written < err_size) {
            va_list args;
            va_start(args, fmt);
            vsnprintf(err + written, err_size - (size_t)written, fmt, args);
            va_end(args);
        }
    }
    return -1;
}

/* Copy a value into a NUL-terminated field, or fail if it does not fit. */
static int copy_value(span_t value, char *dst, size_t dst_size, char *err, size_t err_size,
                      unsigned line_no)
{
    if (value.len >= dst_size) {
        return line_error(err, err_size, line_no, "value too long");
    }

    memcpy(dst, value.text, value.len);
    dst[value.len] = '\0';
    return 0;
}

static int set_ha_url(span_t value, deck_config_t *cfg, char *err, size_t err_size,
                      unsigned line_no)
{
    while (value.len > 0 && value.text[value.len - 1] == '/') {
        value.len--;
    }

    if (!span_starts_with(value, "http://") && !span_starts_with(value, "https://")) {
        return line_error(err, err_size, line_no, "ha_url must start with http:// or https://");
    }

    return copy_value(value, cfg->ha_url, sizeof cfg->ha_url, err, err_size, line_no);
}

static bool find_theme(span_t value, key_theme_id_t *theme)
{
    for (int id = 0; id < KEY_THEME_COUNT; id++) {
        const key_theme_t *known = key_theme((key_theme_id_t)id);

        if (known != NULL && span_equals(value, known->id)) {
            *theme = (key_theme_id_t)id;
            return true;
        }
    }
    return false;
}

static int set_theme(span_t value, deck_config_t *cfg, char *err, size_t err_size,
                     unsigned line_no)
{
    if (span_equals(value, "auto")) {
        cfg->theme = KEY_THEME_RISO_PAPER;
        cfg->theme_auto = true;
        return 0;
    }

    key_theme_id_t theme;

    if (!find_theme(value, &theme)) {
        return line_error(err, err_size, line_no, "theme must be riso-paper, north-woods or auto");
    }
    cfg->theme = theme;
    cfg->theme_auto = false;
    return 0;
}

static const kind_info_t *find_kind(span_t name)
{
    for (size_t i = 0; i < KIND_COUNT; i++) {
        if (span_equals(name, KINDS[i].name)) {
            return &KINDS[i];
        }
    }
    return NULL;
}

static const kind_info_t *kind_info_for(key_kind_t kind)
{
    for (size_t i = 0; i < KIND_COUNT; i++) {
        if (KINDS[i].kind == kind) {
            return &KINDS[i];
        }
    }
    return NULL;
}

bool key_kind_allows_entity(key_kind_t kind, const char *entity_id)
{
    if (entity_id == NULL) {
        return false;
    }

    const kind_info_t *info = kind_info_for(kind);
    if (info == NULL) {
        return false;
    }

    const char *dot = strchr(entity_id, '.');
    if (dot == NULL || dot == entity_id || dot[1] == '\0') {
        return false;
    }

    size_t domain_len = (size_t)(dot - entity_id);

    for (size_t i = 0; info->domains[i] != NULL; i++) {
        const char *domain = info->domains[i];

        if (strlen(domain) == domain_len && memcmp(entity_id, domain, domain_len) == 0) {
            return true;
        }
    }
    return false;
}

/* Append text, truncating at size - 1; always leaves out NUL-terminated. */
static size_t append_bounded(char *out, size_t size, size_t used, const char *text)
{
    size_t len = strlen(text);

    if (used + len >= size) {
        len = size - 1 - used;
    }
    memcpy(out + used, text, len);
    used += len;
    out[used] = '\0';
    return used;
}

void key_kind_domain_choices(key_kind_t kind, char *out, size_t size)
{
    if (out == NULL || size == 0) {
        return;
    }
    out[0] = '\0';

    const kind_info_t *info = kind_info_for(kind);
    if (info == NULL) {
        return;
    }

    size_t used = 0;
    for (size_t i = 0; info->domains[i] != NULL; i++) {
        if (i > 0) {
            used = append_bounded(out, size, used, info->domains[i + 1] == NULL ? " or " : ", ");
        }
        used = append_bounded(out, size, used, info->domains[i]);
    }
}

/*
 * Returns the 1-based key number for a "keyN" name with N in 1..15, or 0 if
 * name is not a key setting.
 */
static int parse_key_number(span_t name)
{
    if (name.len < 4 || memcmp(name.text, "key", 3) != 0) {
        return 0;
    }

    int number = 0;
    for (size_t i = 3; i < name.len; i++) {
        char ch = name.text[i];

        if (ch < '0' || ch > '9') {
            return 0;
        }
        number = number * 10 + (ch - '0');
        if (number > SD_KEY_COUNT) {
            return 0;
        }
    }
    return number;
}

static int set_key(span_t value, key_def_t *key, char *err, size_t err_size, unsigned line_no)
{
    size_t pos = 0;

    while (pos < value.len && is_blank(value.text[pos])) {
        pos++;
    }
    size_t kind_start = pos;
    while (pos < value.len && !is_blank(value.text[pos])) {
        pos++;
    }
    const span_t kind_name = {value.text + kind_start, pos - kind_start};

    const kind_info_t *info = find_kind(kind_name);
    if (info == NULL) {
        return line_error(err, err_size, line_no, "unknown key type '%.*s'", (int)kind_name.len,
                          kind_name.text);
    }

    while (pos < value.len && is_blank(value.text[pos])) {
        pos++;
    }
    size_t entity_start = pos;
    while (pos < value.len && !is_blank(value.text[pos])) {
        pos++;
    }
    const span_t entity = {value.text + entity_start, pos - entity_start};
    if (entity.len == 0) {
        return line_error(err, err_size, line_no, "missing entity id");
    }

    const span_t label = trim_span(value.text + pos, value.len - pos);
    if (entity.len >= sizeof key->entity_id || label.len >= sizeof key->label) {
        return line_error(err, err_size, line_no, "value too long");
    }

    char entity_id[CFG_ENTITY_MAX];
    memcpy(entity_id, entity.text, entity.len);
    entity_id[entity.len] = '\0';

    if (!key_kind_allows_entity(info->kind, entity_id)) {
        char choices[64];

        key_kind_domain_choices(info->kind, choices, sizeof choices);
        return line_error(err, err_size, line_no, "'%.*s' is not a %s entity", (int)entity.len,
                          entity.text, choices);
    }

    key->kind = info->kind;
    memcpy(key->entity_id, entity.text, entity.len);
    key->entity_id[entity.len] = '\0';
    memcpy(key->label, label.text, label.len);
    key->label[label.len] = '\0';
    return 0;
}

static int parse_line(const char *text, size_t len, unsigned line_no, deck_config_t *cfg,
                      bool seen_key[SD_KEY_COUNT], char *err, size_t err_size)
{
    if (len > 0 && text[len - 1] == '\r') {
        len--;
    }

    const span_t line = trim_span(text, len);
    if (line.len == 0 || line.text[0] == '#') {
        return 0;
    }

    const char *equals = memchr(line.text, '=', line.len);
    if (equals == NULL) {
        return line_error(err, err_size, line_no, "expected name = value");
    }

    const span_t name = trim_span(line.text, (size_t)(equals - line.text));
    const span_t value = trim_span(equals + 1, line.len - (size_t)(equals + 1 - line.text));

    if (span_equals(name, "ha_url")) {
        return set_ha_url(value, cfg, err, err_size, line_no);
    }
    if (span_equals(name, "ha_token")) {
        return copy_value(value, cfg->ha_token, sizeof cfg->ha_token, err, err_size, line_no);
    }
    if (span_equals(name, "wifi_ssid")) {
        return copy_value(value, cfg->wifi_ssid, sizeof cfg->wifi_ssid, err, err_size, line_no);
    }
    if (span_equals(name, "wifi_password")) {
        return copy_value(value, cfg->wifi_password, sizeof cfg->wifi_password, err, err_size,
                          line_no);
    }
    if (span_equals(name, "theme")) {
        return set_theme(value, cfg, err, err_size, line_no);
    }

    int key_number = parse_key_number(name);
    if (key_number > 0) {
        if (seen_key[key_number - 1]) {
            return line_error(err, err_size, line_no, "key %d defined twice", key_number);
        }

        int rc = set_key(value, &cfg->keys[key_number - 1], err, err_size, line_no);
        if (rc != 0) {
            return rc;
        }
        seen_key[key_number - 1] = true;
        return 0;
    }

    return line_error(err, err_size, line_no, "unknown setting '%.*s'", (int)name.len, name.text);
}

int deck_config_parse(const char *text, deck_config_t *cfg, char *err, size_t err_size)
{
    if (err != NULL && err_size > 0) {
        err[0] = '\0';
    }
    if (text == NULL || cfg == NULL) {
        return set_error(err, err_size, "no config");
    }

    memset(cfg, 0, sizeof *cfg);
    cfg->theme = KEY_THEME_RISO_PAPER; /* T-031: Riso Paper is the default look */
    cfg->theme_auto = false;

    bool seen_key[SD_KEY_COUNT] = {false};
    unsigned line_no = 0;
    const char *cursor = text;

    while (*cursor != '\0') {
        const char *newline = strchr(cursor, '\n');
        size_t len = newline != NULL ? (size_t)(newline - cursor) : strlen(cursor);

        line_no++;
        int rc = parse_line(cursor, len, line_no, cfg, seen_key, err, err_size);
        if (rc != 0) {
            return rc;
        }

        if (newline == NULL) {
            break;
        }
        cursor = newline + 1;
    }

    if (cfg->ha_url[0] == '\0') {
        return set_error(err, err_size, "missing ha_url");
    }
    if (cfg->ha_token[0] == '\0') {
        return set_error(err, err_size, "missing ha_token");
    }
    return 0;
}

key_theme_id_t deck_theme_for_sun(const deck_config_t *cfg, const char *sun_state)
{
    if (cfg == NULL) {
        return KEY_THEME_RISO_PAPER;
    }
    if (!cfg->theme_auto) {
        return cfg->theme;
    }
    if (sun_state != NULL && strcmp(sun_state, "below_horizon") == 0) {
        return KEY_THEME_NORTH_WOODS;
    }
    return KEY_THEME_RISO_PAPER;
}

const char *key_kind_name(key_kind_t kind)
{
    for (size_t i = 0; i < KIND_COUNT; i++) {
        if (KINDS[i].kind == kind) {
            return KINDS[i].name;
        }
    }
    return "none";
}

key_kind_t key_kind_from_name(const char *name)
{
    if (name == NULL) {
        return KEY_NONE;
    }

    for (size_t i = 0; i < KIND_COUNT; i++) {
        if (strcmp(KINDS[i].name, name) == 0) {
            return KINDS[i].kind;
        }
    }
    return KEY_NONE;
}

const char *key_kind_domain(key_kind_t kind)
{
    const kind_info_t *info = kind_info_for(kind);

    return info != NULL ? info->domains[0] : "";
}

/*
 * A value reads back as written when it is NUL-terminated within its field,
 * does not start or end with a blank (the parser trims those) and holds no
 * line break (the parser stops at one).
 */
static bool value_writable(const char *field, size_t size)
{
    const char *nul = memchr(field, '\0', size);

    if (nul == NULL) {
        return false;
    }

    size_t len = (size_t)(nul - field);
    if (len == 0) {
        return true;
    }
    if (is_blank(field[0]) || is_blank(field[len - 1])) {
        return false;
    }

    for (size_t i = 0; i < len; i++) {
        if (field[i] == '\r' || field[i] == '\n') {
            return false;
        }
    }
    return true;
}

/* An entity id is the second word of a key value: non-empty, no blanks. */
static bool entity_writable(const char *field, size_t size)
{
    const char *nul = memchr(field, '\0', size);

    if (nul == NULL || nul == field) {
        return false;
    }

    for (const char *ch = field; ch < nul; ch++) {
        if (is_blank(*ch) || *ch == '\r' || *ch == '\n') {
            return false;
        }
    }
    return true;
}

static bool kind_is_known(key_kind_t kind)
{
    for (size_t i = 0; i < KIND_COUNT; i++) {
        if (KINDS[i].kind == kind) {
            return true;
        }
    }
    return false;
}

static bool config_writable(const deck_config_t *cfg)
{
    if (!value_writable(cfg->ha_url, sizeof cfg->ha_url) ||
        !value_writable(cfg->ha_token, sizeof cfg->ha_token) ||
        !value_writable(cfg->wifi_ssid, sizeof cfg->wifi_ssid) ||
        !value_writable(cfg->wifi_password, sizeof cfg->wifi_password)) {
        return false;
    }
    if (key_theme(cfg->theme) == NULL) {
        return false;
    }

    for (size_t i = 0; i < SD_KEY_COUNT; i++) {
        const key_def_t *key = &cfg->keys[i];

        if (key->kind == KEY_NONE) {
            continue; /* Text left over in an unused key is not written. */
        }
        if (!kind_is_known(key->kind) ||
            !entity_writable(key->entity_id, sizeof key->entity_id) ||
            !value_writable(key->label, sizeof key->label)) {
            return false;
        }
    }
    return true;
}

/* Appends to the caller's buffer without ever writing past size. */
typedef struct {
    char *out;
    size_t size;
    size_t len;
    bool overflow;
} writer_t;

static void writer_put(writer_t *writer, const char *text, size_t len)
{
    if (writer->overflow) {
        return;
    }
    if (len >= writer->size || writer->len > writer->size - 1 - len) {
        writer->overflow = true;
        return;
    }

    memcpy(writer->out + writer->len, text, len);
    writer->len += len;
}

static void writer_puts(writer_t *writer, const char *text)
{
    writer_put(writer, text, strlen(text));
}

static void put_setting(writer_t *writer, const char *name, const char *value)
{
    writer_puts(writer, name);
    writer_puts(writer, " = ");
    writer_puts(writer, value);
    writer_puts(writer, "\n");
}

static void put_key(writer_t *writer, int number, const key_def_t *key)
{
    char name[8];
    int name_len = snprintf(name, sizeof name, "key%d", number);

    if (name_len < 0 || (size_t)name_len >= sizeof name) {
        writer->overflow = true;
        return;
    }

    writer_put(writer, name, (size_t)name_len);
    writer_puts(writer, " = ");
    writer_puts(writer, key_kind_name(key->kind));
    writer_puts(writer, " ");
    writer_puts(writer, key->entity_id);
    if (key->label[0] != '\0') {
        writer_puts(writer, " ");
        writer_puts(writer, key->label);
    }
    writer_puts(writer, "\n");
}

int deck_config_format(const deck_config_t *cfg, char *out, size_t size)
{
    if (out != NULL && size > 0) {
        out[0] = '\0';
    }
    if (cfg == NULL || out == NULL || !config_writable(cfg)) {
        return -1;
    }
    if (size == 0) {
        return -2;
    }

    writer_t writer = {out, size, 0, false};

    writer_puts(&writer, "# deckhand settings\n");
    if (cfg->ha_url[0] != '\0') {
        put_setting(&writer, "ha_url", cfg->ha_url);
    }
    if (cfg->ha_token[0] != '\0') {
        put_setting(&writer, "ha_token", cfg->ha_token);
    }
    if (cfg->wifi_ssid[0] != '\0') {
        put_setting(&writer, "wifi_ssid", cfg->wifi_ssid);
    }
    if (cfg->wifi_password[0] != '\0') {
        put_setting(&writer, "wifi_password", cfg->wifi_password);
    }
    if (cfg->theme_auto) {
        put_setting(&writer, "theme", "auto");
    } else if (cfg->theme != KEY_THEME_RISO_PAPER) {
        put_setting(&writer, "theme", key_theme(cfg->theme)->id);
    }

    for (int number = 1; number <= SD_KEY_COUNT; number++) {
        const key_def_t *key = &cfg->keys[number - 1];

        if (key->kind != KEY_NONE) {
            put_key(&writer, number, key);
        }
    }

    if (writer.overflow) {
        out[0] = '\0';
        return -2;
    }

    out[writer.len] = '\0';
    return (int)writer.len;
}
