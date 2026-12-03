/*
 * T-025 preview: render the design's example layout (15 keys, 5 x 3) to a PPM
 * file the tech lead can compare with docs/design/previews/.
 *
 * Build and run through tools/preview/run.sh, which converts the PPM to PNG.
 *
 *   preview <theme-id> <out.ppm>
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "key_assets.h"
#include "key_face.h"
#include "key_image.h"
#include "key_tokens.h"

#define PREVIEW_COLS 5
#define PREVIEW_ROWS 3
#define PREVIEW_GAP 18
#define PREVIEW_MARGIN 18

#define CANVAS_W (PREVIEW_COLS * KEY_PX + (PREVIEW_COLS - 1) * PREVIEW_GAP + 2 * PREVIEW_MARGIN)
#define CANVAS_H (PREVIEW_ROWS * KEY_PX + (PREVIEW_ROWS - 1) * PREVIEW_GAP + 2 * PREVIEW_MARGIN)
#define CANVAS_BYTES ((size_t)CANVAS_W * CANVAS_H * 3)

/* Neutral backdrop between the keys, as in docs/design/previews/. */
static const uint8_t CANVAS_BACKDROP[3] = {20, 20, 20};

#if KEY_PX != KEY_IMAGE_SIZE
#error "key_tokens.h and streamdeck.h disagree on the key size"
#endif

/* The design example, row by row (docs/design/DESIGN.md, T-025). */
static const key_face_t example_keys[PREVIEW_COLS * PREVIEW_ROWS] = {
    /* Row 1 */
    {.kind = KEY_FACE_VALUE, .role = KEY_ROLE_ENERGY, .icon = KEY_FACE_NO_ICON,
     .label = "kW NOW", .value = "4.2"},
    {.kind = KEY_FACE_VALUE, .role = KEY_ROLE_ENERGY, .icon = KEY_FACE_NO_ICON,
     .label = "kWh DAY", .value = "18.6"},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_ALERT, .icon = KEY_ICON_LOCK, .label = "FRONT"},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_ALERT, .active = true, .icon = KEY_ICON_LOCK_OPEN,
     .label = "BACK"},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_LIGHT, .active = true, .icon = KEY_ICON_LIGHTBULB,
     .label = "PORCH"},
    /* Row 2 */
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_LIGHT, .active = true, .icon = KEY_ICON_LIGHTBULB,
     .label = "KITCHEN"},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_LIGHT, .icon = KEY_ICON_LIGHTBULB, .label = "LIVING"},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_LIGHT, .icon = KEY_ICON_LIGHTBULB, .label = "OFFICE"},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_LIGHT, .icon = KEY_ICON_LIGHTBULB, .label = "DECK"},
    {.kind = KEY_FACE_ACTION, .role = KEY_ROLE_NEUTRAL, .icon = KEY_ICON_LIGHT_GROUP,
     .label = "ALL OFF"},
    /* Row 3 */
    {.kind = KEY_FACE_ACTION, .role = KEY_ROLE_MEDIA, .icon = KEY_ICON_SKIP_PREVIOUS,
     .icon_only = true},
    {.kind = KEY_FACE_TOGGLE, .role = KEY_ROLE_MEDIA, .active = true, .icon = KEY_ICON_PAUSE,
     .icon_only = true},
    {.kind = KEY_FACE_ACTION, .role = KEY_ROLE_MEDIA, .icon = KEY_ICON_SKIP_NEXT, .icon_only = true},
    {.kind = KEY_FACE_ACTION, .role = KEY_ROLE_MEDIA, .icon = KEY_ICON_VOLUME_DOWN,
     .icon_only = true},
    {.kind = KEY_FACE_ACTION, .role = KEY_ROLE_MEDIA, .icon = KEY_ICON_VOLUME_UP, .icon_only = true},
};

static key_image_t key_image;
static uint8_t canvas[CANVAS_BYTES];

static const key_theme_t *theme_by_id(const char *id)
{
    for (int i = 0; i < KEY_THEME_COUNT; i++) {
        const key_theme_t *theme = key_theme((key_theme_id_t)i);
        if (theme != NULL && theme->id != NULL && strcmp(theme->id, id) == 0) {
            return theme;
        }
    }
    return NULL;
}

static void paste_key(int index, const key_image_t *img)
{
    const int col = index % PREVIEW_COLS;
    const int row = index / PREVIEW_COLS;
    const int x0 = PREVIEW_MARGIN + col * (KEY_PX + PREVIEW_GAP);
    const int y0 = PREVIEW_MARGIN + row * (KEY_PX + PREVIEW_GAP);

    for (int y = 0; y < KEY_IMAGE_SIZE; y++) {
        for (int x = 0; x < KEY_IMAGE_SIZE; x++) {
            const uint8_t *src = &img->px[(y * KEY_IMAGE_SIZE + x) * 3];
            uint8_t *dst = &canvas[((size_t)(y0 + y) * CANVAS_W + (size_t)(x0 + x)) * 3];
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
        }
    }
}

static int write_ppm(const char *path)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        fprintf(stderr, "preview: cannot open %s for writing\n", path);
        return -1;
    }

    const int header_ok = fprintf(file, "P6\n%d %d\n255\n", CANVAS_W, CANVAS_H) > 0;
    const int data_ok = fwrite(canvas, 1, CANVAS_BYTES, file) == CANVAS_BYTES;
    const int close_ok = fclose(file) == 0;
    if (!header_ok || !data_ok || !close_ok) {
        fprintf(stderr, "preview: failed to write %s\n", path);
        return -1;
    }

    printf("wrote %s (%d x %d)\n", path, CANVAS_W, CANVAS_H);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s <theme-id> <out.ppm>\n", argv[0]);
        return 2;
    }

    const key_theme_t *theme = theme_by_id(argv[1]);
    if (theme == NULL) {
        fprintf(stderr, "preview: unknown theme '%s' (known:", argv[1]);
        for (int i = 0; i < KEY_THEME_COUNT; i++) {
            const key_theme_t *known = key_theme((key_theme_id_t)i);
            if (known != NULL) {
                fprintf(stderr, " %s", known->id);
            }
        }
        fprintf(stderr, ")\n");
        return 2;
    }

    for (size_t i = 0; i < CANVAS_W * CANVAS_H; i++) {
        canvas[i * 3] = CANVAS_BACKDROP[0];
        canvas[i * 3 + 1] = CANVAS_BACKDROP[1];
        canvas[i * 3 + 2] = CANVAS_BACKDROP[2];
    }

    for (int key = 0; key < PREVIEW_COLS * PREVIEW_ROWS; key++) {
        const int status = key_face_render(&key_image, theme, &example_keys[key]);
        if (status < 0) {
            fprintf(stderr, "preview: key %d failed to render\n", key + 1);
            return 1;
        }
        if (status == 1) {
            fprintf(stderr, "preview: key %d has truncated text\n", key + 1);
        }
        paste_key(key, &key_image);
    }

    return write_ppm(argv[2]) == 0 ? 0 : 1;
}
