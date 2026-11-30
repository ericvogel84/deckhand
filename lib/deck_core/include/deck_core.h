#ifndef DECK_CORE_H
#define DECK_CORE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Library version, e.g. "0.1.0". */
const char *deck_core_version(void);

/*
 * Write the boot banner "deckhand <version> booting" into buf.
 *
 * Returns the number of characters written (excluding the NUL terminator)
 * on success. If the banner does not fit in size bytes, buf receives a
 * truncated, NUL-terminated string of size - 1 characters and the function
 * returns -1. If buf is NULL or size is 0, returns -1 and writes nothing.
 */
int deck_core_boot_banner(char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* DECK_CORE_H */
