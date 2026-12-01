/*
 * T-019c: ws_probe, the bench WebSocket client as a command-line tool.
 *
 * Connects to the Home Assistant in the settings file, subscribes to the
 * entities the keys need, prints state/call/pong lines, and reconnects with
 * backoff until the requested time is up. No Stream Deck needed.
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
#include "ha_ws.h"
#include "key_view.h"
#include "streamdeck.h"
#include "ws_client.h"

#define PROBE_CONFIG_MAX    (16 * 1024)
#define PROBE_PATH_MAX      1024
#define PROBE_MESSAGE_MAX   8192
#define PROBE_READ_MS       250
#define PROBE_BACKOFF_MIN   1000
#define PROBE_BACKOFF_MAX   30000

typedef struct {
    const char *entity_id; /* points into the config */
    ha_state_t state;
} probe_slot_t;

typedef struct {
    probe_slot_t *slots;
    bool *touched;
    size_t count;
} probe_lookup_ctx_t;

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
static probe_slot_t g_slots[SD_KEY_COUNT];
static size_t g_slot_count;
static bool g_touched[SD_KEY_COUNT];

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

static void sleep_ms(int ms)
{
    struct timespec req;
    struct timespec rem;

    if (ms <= 0) {
        return;
    }
    req.tv_sec = ms / 1000;
    req.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&req, &rem) != 0 && errno == EINTR) {
        req = rem;
    }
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
    g_slot_count = 0;

    for (uint8_t key = 0; key < SD_KEY_COUNT; key++) {
        const key_def_t *def = &g_config.keys[key];

        if (!key_view_needs_state(def)) {
            continue;
        }

        bool seen = false;
        for (size_t i = 0; i < g_slot_count; i++) {
            if (strcmp(g_slots[i].entity_id, def->entity_id) == 0) {
                seen = true;
                break;
            }
        }
        if (seen) {
            continue;
        }

        g_slots[g_slot_count].entity_id = def->entity_id;
        memset(&g_slots[g_slot_count].state, 0, sizeof g_slots[g_slot_count].state);
        g_slot_count++;
    }
}

static ha_state_t *probe_lookup(void *ctx, const char *entity_id)
{
    probe_lookup_ctx_t *lookup = ctx;

    for (size_t i = 0; i < lookup->count; i++) {
        if (strcmp(lookup->slots[i].entity_id, entity_id) == 0) {
            lookup->touched[i] = true;
            return &lookup->slots[i].state;
        }
    }
    return NULL;
}

/* Apply one event, then print every subscribed entity it touched, in key order. */
static void handle_event(const char *json, size_t len)
{
    probe_lookup_ctx_t ctx;

    ctx.slots = g_slots;
    ctx.touched = g_touched;
    ctx.count = g_slot_count;

    memset(g_touched, 0, sizeof g_touched);
    if (ha_ws_apply_event(json, len, probe_lookup, &ctx) < 0) {
        return;
    }

    for (size_t i = 0; i < g_slot_count; i++) {
        if (!g_touched[i]) {
            continue;
        }
        const ha_state_t *state = &g_slots[i].state;

        if (state->unit[0] != '\0') {
            say("state %s %s %s", g_slots[i].entity_id, state->state, state->unit);
        } else {
            say("state %s %s", g_slots[i].entity_id, state->state);
        }
    }
}

static const char *const *entity_ids(void)
{
    static const char *ids[SD_KEY_COUNT];

    for (size_t i = 0; i < g_slot_count; i++) {
        ids[i] = g_slots[i].entity_id;
    }
    return ids;
}

/* One connection: subscribe, then report messages until it breaks or time is up. */
static void run_session(int64_t deadline, probe_options_t *options, bool *sent_once)
{
    int subscribe_id = wsc_subscribe(entity_ids(), g_slot_count);
    if (subscribe_id < 0) {
        say("disconnected: cannot send subscribe");
        wsc_close();
        return;
    }

    bool subscribed = false;

    for (;;) {
        int64_t left = deadline - now_ms();
        if (left <= 0) {
            wsc_close();
            return;
        }

        int timeout = left < PROBE_READ_MS ? (int)left : PROBE_READ_MS;
        char message[PROBE_MESSAGE_MAX];
        char err[128];
        size_t len = 0;

        int rc = wsc_read(message, sizeof message, &len, timeout, err, sizeof err);
        if (rc < 0) {
            say("disconnected: %s", err[0] != '\0' ? err : "closed");
            wsc_close();
            return;
        }
        if (rc == 0) {
            continue;
        }

        ha_ws_msg_t msg;
        if (ha_ws_parse(message, len, &msg) != 0) {
            continue;
        }

        if (msg.type == HA_WS_PONG) {
            say("pong");
        } else if (msg.type == HA_WS_EVENT) {
            handle_event(message, len);
        } else if (msg.type == HA_WS_RESULT) {
            if (msg.id == subscribe_id && !subscribed) {
                if (!msg.success) {
                    say("disconnected: subscribe failed: %s",
                        msg.error[0] != '\0' ? msg.error : "unknown");
                    wsc_close();
                    return;
                }
                subscribed = true;
                say("subscribed %zu", g_slot_count);

                if (!*sent_once) {
                    *sent_once = true;
                    if (options->has_call) {
                        int id = wsc_call(options->call_domain, options->call_service,
                                          options->call_entity);
                        if (id < 0) {
                            say("disconnected: cannot send call");
                            wsc_close();
                            return;
                        }
                        options->call_id = id;
                    }
                    if (options->ping && wsc_ping() < 0) {
                        say("disconnected: cannot send ping");
                        wsc_close();
                        return;
                    }
                }
            } else if (options->call_id != 0 && msg.id == options->call_id) {
                if (msg.success) {
                    say("call %s.%s %s: ok", options->call_domain, options->call_service,
                        options->call_entity);
                } else {
                    say("call %s.%s %s: failed: %s", options->call_domain,
                        options->call_service, options->call_entity,
                        msg.error[0] != '\0' ? msg.error : "unknown");
                }
                options->call_id = 0;
            }
        }
    }
}

/* Print the wait and sleep it (or the time left, whichever is shorter).
   Returns false when the deadline passed, so the caller should stop. */
static bool backoff_wait(int ms, int64_t deadline)
{
    say("reconnecting in %d ms", ms);

    int64_t left = deadline - now_ms();
    if (left <= 0) {
        return false;
    }
    sleep_ms((int)((left < ms) ? left : ms));
    return (deadline - now_ms()) > 0;
}

static int next_backoff(int ms)
{
    return ms >= PROBE_BACKOFF_MAX / 2 ? PROBE_BACKOFF_MAX : ms * 2;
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
    if (g_slot_count == 0) {
        fprintf(stderr, "config %s: no keys need a state\n", options.config_path);
        return 1;
    }

    int64_t deadline = now_ms() + (int64_t)options.seconds * 1000;
    int backoff = PROBE_BACKOFF_MIN;
    bool sent_once = false;

    for (;;) {
        if (now_ms() >= deadline) {
            break;
        }

        char err[128];
        int rc = wsc_connect(g_config.ha_url, g_config.ha_token, err, sizeof err);

        if (rc == -3) {
            say("https is not supported by the bench (use http)");
            return 2;
        }
        if (rc == -2) {
            say("auth failed: %s", err[0] != '\0' ? err : "unknown");
            return 1;
        }
        if (rc < 0) {
            say("disconnected: %s", err[0] != '\0' ? err : "closed");
            if (!backoff_wait(backoff, deadline)) {
                break;
            }
            backoff = next_backoff(backoff);
            continue;
        }

        say("connected");
        backoff = PROBE_BACKOFF_MIN;
        run_session(deadline, &options, &sent_once);

        if (now_ms() >= deadline) {
            break;
        }
        if (!backoff_wait(backoff, deadline)) {
            break;
        }
        backoff = next_backoff(backoff);
    }

    wsc_close();
    return 0;
}
