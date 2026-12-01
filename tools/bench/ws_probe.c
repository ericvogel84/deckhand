/*
 * T-019e: ws_probe, the bench WebSocket client as a command-line tool.
 *
 * Connects to the Home Assistant in the settings file, subscribes to the
 * entities the keys need, prints state/call/pong lines, and reconnects with
 * backoff until the requested time is up. No Stream Deck needed. All the
 * connect/retry/subscribe work lives in ws_link.
 *
 * Usage: ws_probe [config_path] [--seconds N] [--call <domain>.<service> <entity_id>] [--ping]
 */
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "deck_config.h"
#include "ha_api.h"
#include "key_view.h"
#include "streamdeck.h"
#include "ws_link.h"

#define PROBE_CONFIG_MAX  (16 * 1024)
#define PROBE_PATH_MAX    1024
#define PROBE_READ_MS     250

typedef struct {
    const char *config_path;
    long seconds;
    bool has_call;
    bool ping;
    char call_domain[16];
    char call_service[32];
    char call_entity[CFG_ENTITY_MAX];
    int call_id; /* 0 until the call is sent, then its message id */
} probe_options_t;

static deck_config_t g_config;
static const char *g_entity_ids[SD_KEY_COUNT];
static size_t g_entity_count;

/* Print one line and flush at once: the tests read the output from a file. */
static void say(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    putchar('\n');
    fflush(stdout);
}

static int64_t now_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000 + (int64_t)ts.tv_nsec / 1000000;
}

/* Read and parse the whole settings file, the same way the Mac bench does. */
static int load_config(const char *path)
{
    static char text[PROBE_CONFIG_MAX + 1];
    char err[128];
    FILE *file = fopen(path, "rb");

    if (file == NULL) {
        fprintf(stderr, "config %s: %s\n", path, strerror(errno));
        return -1;
    }

    size_t len = fread(text, 1, sizeof text, file);
    if (ferror(file)) {
        fprintf(stderr, "config %s: read failed\n", path);
        fclose(file);
        return -1;
    }
    if (fclose(file) != 0) {
        fprintf(stderr, "config %s: close failed\n", path);
        return -1;
    }
    if (len > PROBE_CONFIG_MAX) {
        fprintf(stderr, "config too large\n");
        return -1;
    }
    text[len] = '\0';

    if (deck_config_parse(text, &g_config, err, sizeof err) != 0) {
        fprintf(stderr, "config %s: %s\n", path, err);
        return -1;
    }
    return 0;
}

/* Every key that needs a state, in key order, without duplicate entities. */
static void collect_entities(void)
{
    g_entity_count = 0;

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        const key_def_t *def = &g_config.keys[key];

        if (!key_view_needs_state(def)) {
            continue;
        }

        bool seen = false;
        for (size_t i = 0; i < g_entity_count; i++) {
            if (strcmp(g_entity_ids[i], def->entity_id) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }
        g_entity_ids[g_entity_count++] = def->entity_id;
    }
}

static void print_state(const char *entity_id, const ha_state_t *state)
{
    if (state->unit[0] != '\0') {
        say("state %s %s %s", entity_id, state->state, state->unit);
    } else {
        say("state %s %s", entity_id, state->state);
    }
}

static void on_line(void *ctx, const char *line)
{
    (void)ctx;
    say("%s", line);
}

static void on_state(void *ctx, const char *entity_id, const ha_state_t *state)
{
    (void)ctx;
    print_state(entity_id, state);
}

static void on_result(void *ctx, int id, bool success, const char *error)
{
    probe_options_t *options = ctx;

    if (options->call_id == 0 || id != options->call_id) {
        return;
    }

    if (success) {
        say("call %s.%s %s: ok", options->call_domain, options->call_service,
            options->call_entity);
    } else {
        say("call %s.%s %s: failed: %s", options->call_domain, options->call_service,
            options->call_entity, error[0] != '\0' ? error : "unknown");
    }
    options->call_id = 0;
}

static void on_pong(void *ctx)
{
    (void)ctx;
    say("pong");
}

static int split_call(const char *spec, char *domain, size_t domain_size, char *service,
                      size_t service_size)
{
    const char *dot = strchr(spec, '.');

    if (dot == NULL || dot == spec || dot[1] == '\0') {
        return -1;
    }

    size_t domain_len = (size_t)(dot - spec);
    size_t service_len = strlen(dot + 1);
    if (domain_len >= domain_size || service_len >= service_size) {
        return -1;
    }

    memcpy(domain, spec, domain_len);
    domain[domain_len] = '\0';
    memcpy(service, dot + 1, service_len + 1);
    return 0;
}

static int parse_seconds(const char *text, long *out)
{
    char *end = NULL;

    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 0) {
        return -1;
    }
    *out = value;
    return 0;
}

static void print_usage(const char *program)
{
    fprintf(stderr,
            "usage: %s [config_path] [--seconds N] [--call <domain>.<service> <entity_id>] "
            "[--ping]\n",
            program);
}

static int parse_args(int argc, char **argv, probe_options_t *options, char *path_buf,
                      size_t path_size)
{
    memset(options, 0, sizeof *options);
    options->seconds = 5;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seconds") == 0) {
            if (i + 1 >= argc || parse_seconds(argv[++i], &options->seconds) != 0) {
                print_usage(argv[0]);
                return -1;
            }
        } else if (strcmp(argv[i], "--call") == 0) {
            if (i + 2 >= argc ||
                split_call(argv[i + 1], options->call_domain, sizeof options->call_domain,
                           options->call_service, sizeof options->call_service) != 0 ||
                !ha_valid_entity_id(argv[i + 2])) {
                print_usage(argv[0]);
                return -1;
            }
            snprintf(options->call_entity, sizeof options->call_entity, "%s", argv[i + 2]);
            options->has_call = true;
            i += 2;
        } else if (strcmp(argv[i], "--ping") == 0) {
            options->ping = true;
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            print_usage(argv[0]);
            return -1;
        } else if (options->config_path == NULL) {
            options->config_path = argv[i];
        } else {
            print_usage(argv[0]);
            return -1;
        }
    }

    if (options->config_path != NULL) {
        return 0;
    }

    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0') {
        fprintf(stderr, "HOME is not set; pass the config path\n");
        return -1;
    }
    int written = snprintf(path_buf, path_size, "%s/.config/deckhand/deckhand.conf", home);
    if (written < 0 || (size_t)written >= path_size) {
        fprintf(stderr, "config path too long\n");
        return -1;
    }
    options->config_path = path_buf;
    return 0;
}

/* Send the optional call and ping the first time the link is live. */
static void send_extras_once(probe_options_t *options, bool *sent)
{
    if (*sent || !wsl_live()) {
        return;
    }
    *sent = true;

    if (options->has_call) {
        int id = wsl_call(options->call_domain, options->call_service, options->call_entity);
        if (id > 0) {
            options->call_id = id;
        }
    }
    if (options->ping) {
        (void)wsl_ping();
    }
}

int main(int argc, char **argv)
{
    probe_options_t options;
    char path_buf[PROBE_PATH_MAX];

    if (parse_args(argc, argv, &options, path_buf, sizeof path_buf) != 0) {
        return 2;
    }
    if (load_config(options.config_path) != 0) {
        return 1;
    }

    collect_entities();
    if (g_entity_count == 0) {
        fprintf(stderr, "config %s: no keys need a state\n", options.config_path);
        return 1;
    }

    wsl_callbacks_t callbacks = {
        .on_line = on_line,
        .on_state = on_state,
        .on_result = on_result,
        .on_pong = on_pong,
        .ctx = &options,
    };

    int started = wsl_start(g_config.ha_url, g_config.ha_token, g_entity_ids, g_entity_count,
                            &callbacks);
    if (started == -3) {
        say("https is not supported by the bench (use http)");
        return 2;
    }
    if (started != 0) {
        fprintf(stderr, "cannot start the websocket link\n");
        return 1;
    }

    int64_t deadline = now_ms() + (int64_t)options.seconds * 1000;
    bool sent_once = false;

    for (;;) {
        int64_t left = deadline - now_ms();
        if (left <= 0) {
            break;
        }

        int wait = left < PROBE_READ_MS ? (int)left : PROBE_READ_MS;
        if (wsl_step(now_ms(), wait) == WSL_AUTH_FAILED) {
            wsl_stop();
            return 1;
        }
        send_extras_once(&options, &sent_once);
    }

    wsl_stop();
    return 0;
}
