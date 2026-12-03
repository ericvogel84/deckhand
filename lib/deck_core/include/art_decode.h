#ifndef ART_DECODE_H
#define ART_DECODE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Streaming album-art decode (ADR-013): PNG (pngle + miniz) or baseline JPEG
 * (TJpgDec) arrives through a reader and goes straight into the 66x66 RGB
 * picture, one source row at a time, without holding the whole file.
 */

/* Reads up to len bytes: > 0 bytes read, 0 = end of data, < 0 = error. */
typedef int (*art_read_fn)(void *ctx, uint8_t *buf, size_t len);

typedef void *(*art_alloc_fn)(size_t size);
typedef void (*art_free_fn)(void *ptr);

#define ART_OK           0
#define ART_ERR_READ   (-1) /* the reader failed, or the data ended / was corrupt before the picture was done */
#define ART_ERR_FORMAT (-2) /* not PNG or baseline JPEG; interlaced PNG; progressive JPEG; bigger than ART_MAX_SOURCE */
#define ART_ERR_MEMORY (-3) /* an allocation failed */

/* Most heap art_decode holds at once, any format (fits the board's largest block). */
#define ART_DECODE_HEAP_MAX (52 * 1024)

/* NULL, NULL = malloc / free. */
void art_decode_set_allocator(art_alloc_fn alloc, art_free_fn free_fn);

/*
 * Decode the picture read() returns into out (ART_SIZE * ART_SIZE * 3 RGB
 * bytes). Returns ART_OK or one of the ART_ERR_* values; -1 for NULL read/out.
 */
int art_decode(art_read_fn read, void *ctx, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif /* ART_DECODE_H */
