#ifndef FORECAST_H
#define FORECAST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The hours shown on the weather chart. */
#define FORECAST_HOURS 12

/* The next hours of an hourly weather forecast, as the chart needs them. */
typedef struct {
    uint8_t count;                          /* entries kept, 0..FORECAST_HOURS */
    int16_t temp[FORECAST_HOURS];           /* whole degrees, rounded half away from zero */
    uint16_t rain_amount[FORECAST_HOURS];   /* "precipitation" in hundredths of its unit, rounded; missing -> 0 */
    uint8_t rain_chance[FORECAST_HOURS];    /* "precipitation_probability" %, clamped 0..100; missing -> 0 */
    bool has_chance;                        /* every kept entry had precipitation_probability */
} forecast_t;

/*
 * Streaming scanner for Home Assistant's weather.get_forecasts response.
 * Small and heap-free: feed it the body in any chunks, even one byte at a
 * time. Internal fields; use the functions below.
 */
typedef struct {
    forecast_t *out;
    uint32_t object_mask;       /* which nesting depths are JSON objects */
    char key[32];               /* the last key, or a key being read */
    char num[24];               /* a JSON number being read */
    uint8_t key_len;
    uint8_t num_len;
    uint8_t num_target;         /* which entry field the current number fills */
    int16_t entry_temp;
    uint16_t entry_precip;
    uint8_t entry_chance;
    int depth;
    int forecast_depth;         /* depth of the forecast array, or -1 */
    int entry_depth;            /* depth of the entry object being read */
    bool in_string;
    bool string_is_key;
    bool escape;
    bool key_valid;
    bool key_overflow;
    bool value_pending;
    bool found_forecast;
    bool in_forecast;
    bool entry_active;
    bool entry_has_temp;
    bool entry_has_chance;
    bool all_have_chance;
    bool num_active;
    bool num_valid;
} forecast_parser_t;

/* Clear *out and start a parser writing into it. NULL p: no-op. */
void forecast_parse_begin(forecast_parser_t *p, forecast_t *out);

/* Scan the next chunk of the response body. NULL p or data: no-op. */
void forecast_parse_feed(forecast_parser_t *p, const char *data, size_t len);

/* 0 when at least one complete, temperature-bearing entry was kept; else -1. -1 for NULL. */
int forecast_parse_finish(forecast_parser_t *p);

/* HA request for an entity's hourly forecast: POST path with JSON body. 0 on success; -1 for NULL/empty
 * entity_id, NULL outputs, an entity_id containing '"' or '\\' or a control character, or output that does not fit. */
int forecast_request(const char *entity_id, char *path, size_t path_size, char *body, size_t body_size);

#ifdef __cplusplus
}
#endif

#endif /* FORECAST_H */
