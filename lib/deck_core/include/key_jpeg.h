#ifndef KEY_JPEG_H
#define KEY_JPEG_H

#include <stddef.h>
#include <stdint.h>

#include "key_image.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Recommended output buffer size for one key image.
 *
 * Any 72x72 image fits in this many bytes, even pure noise (~22 KB). Text
 * keys compress to about 2.5 KB.
 */
#define KEY_JPEG_MAX_SIZE 24576

/*
 * Encode img (72x72 RGB, as stored) as a baseline JPEG at TinyJPEG quality 3
 * (highest) into out.
 *
 * On success returns 0 and sets *out_len to the number of bytes written.
 * Returns -1 if img, out or out_len is NULL (out_len untouched).
 * Returns -2 if the JPEG does not fit in out_size bytes (*out_len set to 0);
 * never writes past out_size.
 * Returns -3 if the encoder itself reports failure (*out_len set to 0).
 *
 * Note: the encoder keeps ~4.5 KB of state on the stack; call from a task with
 * at least 8 KB of stack.
 */
int key_image_to_jpeg(const key_image_t *img, uint8_t *out, size_t out_size, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif /* KEY_JPEG_H */
