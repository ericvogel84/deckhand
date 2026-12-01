/* Drives ws_link the way ha_bench does: wsl_step(now, 0) in a fast loop (no waiting inside the link).
   Usage: link_zero_wait <ha_url> <token> <seconds>. Prints the link's lines, "live" once it goes live,
   then sends one light.toggle and prints "result <ok|failed>". Exit 0 when the call result arrived. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "ws_link.h"

static bool g_result;

static void on_line(void *ctx, const char *line) { (void)ctx; printf("%s\n", line); fflush(stdout); }

static void on_result(void *ctx, int id, bool success, const char *error)
{
    (void)ctx; (void)id; (void)error;
    printf("result %s\n", success ? "ok" : "failed");
    fflush(stdout);
    g_result = true;
}

static int64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: %s url token seconds\n", argv[0]);
        return 2;
    }
    const char *ids[] = {"sensor.solar_power", "lock.front", "light.porch"};
    wsl_callbacks_t cb = {on_line, NULL, on_result, NULL, NULL};
    if (wsl_start(argv[1], argv[2], ids, 3, &cb) != 0) {
        return 2;
    }

    int64_t deadline = mono_ms() + atoi(argv[3]) * 1000;
    bool called = false;
    struct timespec nap = {0, 20 * 1000000};   /* like the bench's 50 ms HID read, a bit faster */

    while (mono_ms() < deadline && !g_result) {
        wsl_step(mono_ms(), 0);
        if (!called && wsl_live()) {
            printf("live\n");
            fflush(stdout);
            called = wsl_call("light", "toggle", "light.porch") > 0;
        }
        nanosleep(&nap, NULL);
    }
    wsl_stop();
    return g_result ? 0 : 1;
}
