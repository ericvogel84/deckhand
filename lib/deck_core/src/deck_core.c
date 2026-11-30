#include "deck_core.h"

#include <string.h>

#define DECK_CORE_VERSION_STRING "0.1.0"

static const char BOOT_BANNER[] =
    "deckhand " DECK_CORE_VERSION_STRING " booting";

const char *deck_core_version(void)
{
    return DECK_CORE_VERSION_STRING;
}

int deck_core_boot_banner(char *buf, size_t size)
{
    if (buf == NULL || size == 0) {
        return -1;
    }

    size_t banner_len = strlen(BOOT_BANNER);

    if (banner_len < size) {
        memcpy(buf, BOOT_BANNER, banner_len + 1);
        return (int)banner_len;
    }

    size_t truncated_len = size - 1;
    memcpy(buf, BOOT_BANNER, truncated_len);
    buf[truncated_len] = '\0';
    return -1;
}
