#ifndef PRESS_TIMING_H
#define PRESS_TIMING_H

#include <stddef.h>
#include <stdint.h>

/* Millisecond timestamps of one key press on its way to Home Assistant (monotonic clock, may wrap). */
typedef struct {
    uint8_t key;           /* 0-based; printed 1-based */
    char domain[16];
    char service[32];
    int http_status;       /* HTTP status, or -1 for a transport error */
    uint32_t pressed_ms;   /* key went down (main task) */
    uint32_t sent_ms;      /* HA task started the request */
    uint32_t replied_ms;   /* request returned */
} press_timing_t;

/* Elapsed ms from start to end, correct across a uint32 wrap. */
uint32_t press_timing_elapsed(uint32_t start_ms, uint32_t end_ms);

/* One log line, e.g. "key 3: light.toggle -> HTTP 200 (queued 2 ms, HA 31 ms, total 33 ms)".
   http_status -1 prints "-> failed" instead of "-> HTTP n".
   Returns the length written (like snprintf, without the NUL), or -1 when t/out is NULL, size is 0,
   or the line did not fit (out is then still NUL-terminated, truncated). */
int press_timing_format(const press_timing_t *t, char *out, size_t size);

#endif /* PRESS_TIMING_H */
