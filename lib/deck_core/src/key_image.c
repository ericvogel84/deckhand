#include "key_image.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "../third_party/font8x8_basic.h"

#define KEY_IMAGE_MAX_LINES   3
#define KEY_FONT_WIDTH        8
#define KEY_FONT_HEIGHT       8
#define KEY_LINE_GAP(scale)   (2 * (scale))
#define KEY_PRINTABLE_FIRST   0x20
#define KEY_PRINTABLE_LAST    0x7E
#define KEY_REPLACEMENT_CHAR  '?'

/* A line of the label, as a slice of the caller's string. */
typedef struct {
    const char *text;
    size_t len;
} label_line_t;

static void put_pixel(key_image_t *img, int x, int y, rgb_t color)
{
    if (x < 0 || x >= KEY_IMAGE_SIZE || y < 0 || y >= KEY_IMAGE_SIZE) {
        return;
    }

    uint8_t *px = &img->px[(y * KEY_IMAGE_SIZE + x) * 3];
    px[0] = color.r;
    px[1] = color.g;
    px[2] = color.b;
}

static void put_block(key_image_t *img, int x, int y, int scale, rgb_t color)
{
    for (int dy = 0; dy < scale; dy++) {
        for (int dx = 0; dx < scale; dx++) {
            put_pixel(img, x + dx, y + dy, color);
        }
    }
}

void key_image_fill(key_image_t *img, rgb_t color)
{
    if (img == NULL) {
        return;
    }

    for (int i = 0; i < KEY_IMAGE_SIZE * KEY_IMAGE_SIZE; i++) {
        img->px[i * 3] = color.r;
        img->px[i * 3 + 1] = color.g;
        img->px[i * 3 + 2] = color.b;
    }
}

rgb_t key_image_get(const key_image_t *img, int x, int y)
{
    const rgb_t black = {0, 0, 0};

    if (img == NULL || x < 0 || x >= KEY_IMAGE_SIZE || y < 0 || y >= KEY_IMAGE_SIZE) {
        return black;
    }

    const uint8_t *px = &img->px[(y * KEY_IMAGE_SIZE + x) * 3];
    const rgb_t color = {px[0], px[1], px[2]};
    return color;
}

rgb_t key_image_text_color(rgb_t bg)
{
    const rgb_t black = {0, 0, 0};
    const rgb_t white = {255, 255, 255};

    int luminance = (299 * bg.r + 587 * bg.g + 114 * bg.b) / 1000;
    return luminance >= 128 ? black : white;
}

/*
 * Split label on '\n' into at most KEY_IMAGE_MAX_LINES entries in lines,
 * writing the number of kept lines to line_count. Returns true if the label
 * had more lines than fit.
 */
static bool split_label(const char *label, label_line_t lines[KEY_IMAGE_MAX_LINES],
                        size_t *line_count)
{
    size_t count = 0;
    bool dropped = false;
    const char *start = label;

    for (;;) {
        const char *end = strchr(start, '\n');
        size_t len = end != NULL ? (size_t)(end - start) : strlen(start);

        if (count < KEY_IMAGE_MAX_LINES) {
            lines[count].text = start;
            lines[count].len = len;
            count++;
        } else {
            dropped = true;
        }

        if (end == NULL) {
            break;
        }
        start = end + 1;
    }

    *line_count = count;
    return dropped;
}

/* Text is drawn twice as large only for a short label of at most two lines. */
static int render_scale(const label_line_t *lines, size_t line_count)
{
    if (line_count > 2) {
        return 1;
    }

    for (size_t i = 0; i < line_count; i++) {
        if (lines[i].len > 4) {
            return 1;
        }
    }
    return 2;
}

static void draw_glyph(key_image_t *img, char ch, int x0, int y0, int scale, rgb_t color)
{
    unsigned idx = (unsigned char)ch;
    if (idx < KEY_PRINTABLE_FIRST || idx > KEY_PRINTABLE_LAST) {
        idx = KEY_REPLACEMENT_CHAR;
    }

    const unsigned char *glyph = font8x8_basic[idx];

    for (int row = 0; row < KEY_FONT_HEIGHT; row++) {
        for (int col = 0; col < KEY_FONT_WIDTH; col++) {
            if ((glyph[row] & (1u << col)) != 0) {
                put_block(img, x0 + col * scale, y0 + row * scale, scale, color);
            }
        }
    }
}

int key_image_render(key_image_t *img, rgb_t bg, const char *label)
{
    if (img == NULL) {
        return -1;
    }

    key_image_fill(img, bg);

    if (label == NULL || label[0] == '\0') {
        return 0;
    }

    label_line_t lines[KEY_IMAGE_MAX_LINES];
    size_t line_count = 0;
    bool truncated = split_label(label, lines, &line_count);

    int scale = render_scale(lines, line_count);
    int max_chars = KEY_IMAGE_SIZE / (KEY_FONT_WIDTH * scale);
    int glyph_w = KEY_FONT_WIDTH * scale;
    int glyph_h = KEY_FONT_HEIGHT * scale;
    int gap = KEY_LINE_GAP(scale);

    int block_height = (int)line_count * glyph_h + (int)(line_count - 1) * gap;
    int y0 = (KEY_IMAGE_SIZE - block_height) / 2;
    rgb_t text_color = key_image_text_color(bg);

    for (size_t i = 0; i < line_count; i++) {
        size_t chars = lines[i].len;
        if (chars > (size_t)max_chars) {
            chars = (size_t)max_chars;
            truncated = true;
        }

        int x0 = (KEY_IMAGE_SIZE - (int)chars * glyph_w) / 2;
        int line_y = y0 + (int)i * (glyph_h + gap);

        for (size_t ch = 0; ch < chars; ch++) {
            draw_glyph(img, lines[i].text[ch], x0 + (int)ch * glyph_w, line_y, scale,
                       text_color);
        }
    }

    return truncated ? 1 : 0;
}

void key_image_rotate_180(key_image_t *img)
{
    if (img == NULL) {
        return;
    }

    for (int y = 0; y < KEY_IMAGE_SIZE; y++) {
        for (int x = 0; x < KEY_IMAGE_SIZE; x++) {
            int from = y * KEY_IMAGE_SIZE + x;
            int to = (KEY_IMAGE_SIZE - 1 - y) * KEY_IMAGE_SIZE + (KEY_IMAGE_SIZE - 1 - x);

            if (from >= to) {
                return;
            }

            uint8_t *a = &img->px[from * 3];
            uint8_t *b = &img->px[to * 3];
            for (int channel = 0; channel < 3; channel++) {
                uint8_t tmp = a[channel];
                a[channel] = b[channel];
                b[channel] = tmp;
            }
        }
    }
}
