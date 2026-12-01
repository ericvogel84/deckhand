#include "press_timing.h"

#include <stdio.h>

uint32_t press_timing_elapsed(uint32_t start_ms, uint32_t end_ms)
{
    return end_ms - start_ms;
}

int press_timing_format(const press_timing_t *t, char *out, size_t size)
{
    uint32_t queued_ms;
    uint32_t ha_ms;
    uint32_t total_ms;
    int written;

    if (t == NULL || out == NULL || size == 0) {
        return -1;
    }

    queued_ms = press_timing_elapsed(t->pressed_ms, t->sent_ms);
    ha_ms = press_timing_elapsed(t->sent_ms, t->replied_ms);
    total_ms = press_timing_elapsed(t->pressed_ms, t->replied_ms);

    if (t->http_status < 0) {
        written = snprintf(out, size,
                           "key %u: %s.%s -> failed (queued %u ms, HA %u ms, total %u ms)",
                           (unsigned)t->key + 1u, t->domain, t->service,
                           (unsigned)queued_ms, (unsigned)ha_ms, (unsigned)total_ms);
    } else {
        written = snprintf(out, size,
                           "key %u: %s.%s -> HTTP %d (queued %u ms, HA %u ms, total %u ms)",
                           (unsigned)t->key + 1u, t->domain, t->service, t->http_status,
                           (unsigned)queued_ms, (unsigned)ha_ms, (unsigned)total_ms);
    }

    if (written < 0 || (size_t)written >= size) {
        out[size - 1] = '\0';
        return -1;
    }
    return written;
}
