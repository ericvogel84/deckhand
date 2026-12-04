#include "key_face.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "art.h"
#include "forecast.h"
#include "key_assets.h"
#include "key_image.h"
#include "key_tokens.h"

#define LABEL_MAX_LINES 2
#define REPLACEMENT_CHAR '?'
#define VALUE_PLACEHOLDER "--"
#define VALUE_UNIT_GAP 2          /* space between a value and its unit */
#define TILE_SUBSAMPLES 4
#define TILE_SUBSAMPLES_SQ (TILE_SUBSAMPLES * TILE_SUBSAMPLES)
#define SUBPIXEL_SHIFT 3          /* tile coverage is computed in 1/8 px */
#define SUBPIXEL_ONE (1 << SUBPIXEL_SHIFT)
#define FADED_INK_ALPHA 80        /* blend(tile, ink, 80/255): the unavailable icon */
#define RING_INSET 3              /* the accent ring: tile color inset this far */
#define RING_RADIUS 9

static const key_font_id_t label_fonts[] = {
    KEY_FONT_LABEL_14,
    KEY_FONT_LABEL_12,
    KEY_FONT_LABEL_11,
    KEY_FONT_LABEL_10,
    KEY_FONT_LABEL_9,
};
#define LABEL_FONT_COUNT ((int)(sizeof label_fonts / sizeof label_fonts[0]))

static const key_font_id_t value_fonts[] = {
    KEY_FONT_VALUE_36,
    KEY_FONT_VALUE_30,
    KEY_FONT_VALUE_24,
    KEY_FONT_VALUE_20,
};
#define VALUE_FONT_COUNT ((int)(sizeof value_fonts / sizeof value_fonts[0]))

/* The weather value never grows past 24 px, so the icon keeps its room. */
static const key_font_id_t weather_value_fonts[] = {
    KEY_FONT_VALUE_24,
    KEY_FONT_VALUE_20,
};
#define WEATHER_VALUE_FONT_COUNT ((int)(sizeof weather_value_fonts / sizeof weather_value_fonts[0]))

/* One line of a label, as a slice of the caller's string. */
typedef struct {
    const char *text;
    size_t len;
} face_line_t;

static int role_index(key_role_t role)
{
    int index = (int)role;
    if (index < 0 || index >= KEY_ROLE_COUNT) {
        return KEY_ROLE_NEUTRAL;
    }
    return index;
}

static rgb_t blend(rgb_t bg, rgb_t fg, uint8_t a)
{
    rgb_t out;
    out.r = (uint8_t)(((unsigned)bg.r * (255u - a) + (unsigned)fg.r * a + 127u) / 255u);
    out.g = (uint8_t)(((unsigned)bg.g * (255u - a) + (unsigned)fg.g * a + 127u) / 255u);
    out.b = (uint8_t)(((unsigned)bg.b * (255u - a) + (unsigned)fg.b * a + 127u) / 255u);
    return out;
}

static uint8_t *pixel_at(key_image_t *img, int x, int y)
{
    if (x < 0 || x >= KEY_IMAGE_SIZE || y < 0 || y >= KEY_IMAGE_SIZE) {
        return NULL;
    }
    return &img->px[(y * KEY_IMAGE_SIZE + x) * 3];
}

/* Blend fg over the pixel at (x, y) with 8-bit coverage; clamps at the edges. */
static void blend_pixel(key_image_t *img, int x, int y, rgb_t fg, uint8_t a)
{
    uint8_t *px = pixel_at(img, x, y);
    if (px == NULL || a == 0) {
        return;
    }

    const rgb_t bg = {px[0], px[1], px[2]};
    const rgb_t out = blend(bg, fg, a);
    px[0] = out.r;
    px[1] = out.g;
    px[2] = out.b;
}

/* ---- tile ---- */

/* Is the sub-sample (sx, sy) inside the rounded rectangle? 1/8 px units. */
static bool round_rect_inside(int sx, int sy, int x0, int y0, int x1, int y1, int radius)
{
    if (sx < x0 || sx > x1 || sy < y0 || sy > y1) {
        return false;
    }

    int cx = sx;
    if (cx < x0 + radius) {
        cx = x0 + radius;
    } else if (cx > x1 - radius) {
        cx = x1 - radius;
    }

    int cy = sy;
    if (cy < y0 + radius) {
        cy = y0 + radius;
    } else if (cy > y1 - radius) {
        cy = y1 - radius;
    }

    const int dx = sx - cx;
    const int dy = sy - cy;
    return dx * dx + dy * dy <= radius * radius;
}

/* Coverage (0..255) of key pixel (x, y) inside the rounded rectangle x0..x1, y0..y1. */
static uint8_t round_rect_coverage(int x, int y, int x0, int y0, int x1, int y1, int radius)
{
    const int sx0 = x0 * SUBPIXEL_ONE;
    const int sy0 = y0 * SUBPIXEL_ONE;
    const int sx1 = x1 * SUBPIXEL_ONE;
    const int sy1 = y1 * SUBPIXEL_ONE;
    const int sr = radius * SUBPIXEL_ONE;
    int inside = 0;

    for (int sy = 0; sy < TILE_SUBSAMPLES; sy++) {
        for (int sx = 0; sx < TILE_SUBSAMPLES; sx++) {
            const int fx = x * SUBPIXEL_ONE + (2 * sx + 1) * (SUBPIXEL_ONE / 8);
            const int fy = y * SUBPIXEL_ONE + (2 * sy + 1) * (SUBPIXEL_ONE / 8);
            if (round_rect_inside(fx, fy, sx0, sy0, sx1, sy1, sr)) {
                inside++;
            }
        }
    }
    return (uint8_t)(inside * 255 / TILE_SUBSAMPLES_SQ);
}

/* Coverage (0..255) of key pixel (x, y) inside the rounded tile. */
static uint8_t tile_coverage(int x, int y)
{
    return round_rect_coverage(x, y, KEY_TILE_X, KEY_TILE_Y, KEY_TILE_X + KEY_TILE_W,
                               KEY_TILE_Y + KEY_TILE_H, KEY_TILE_RADIUS);
}

/* Paint an anti-aliased rounded rectangle over the ground. */
static void draw_rounded_rect(key_image_t *img, rgb_t color, int x0, int y0, int w, int h,
                              int radius)
{
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x0 + w; x++) {
            const uint8_t coverage = round_rect_coverage(x, y, x0, y0, x0 + w, y0 + h, radius);
            if (coverage == 0) {
                continue;
            }
            blend_pixel(img, x, y, color, coverage);
        }
    }
}

/* Paint the rounded tile over the ground, anti-aliasing the corners. */
static void draw_tile(key_image_t *img, rgb_t color)
{
    draw_rounded_rect(img, color, KEY_TILE_X, KEY_TILE_Y, KEY_TILE_W, KEY_TILE_H,
                      KEY_TILE_RADIUS);
}

/* Draw the album art over the tile, with the same rounded corners as draw_tile. */
static void draw_art(key_image_t *img, const uint8_t *art, bool dim)
{
    for (int y = 0; y < ART_SIZE; y++) {
        for (int x = 0; x < ART_SIZE; x++) {
            const uint8_t *src = &art[(y * ART_SIZE + x) * 3];
            rgb_t color = {src[0], src[1], src[2]};

            if (dim) {
                color.r = (uint8_t)(color.r * 45u / 100u);
                color.g = (uint8_t)(color.g * 45u / 100u);
                color.b = (uint8_t)(color.b * 45u / 100u);
            }
            const int kx = KEY_TILE_X + x;
            const int ky = KEY_TILE_Y + y;
            blend_pixel(img, kx, ky, color, tile_coverage(kx, ky));
        }
    }
}

/* ---- text ---- */

/* Decode the next UTF-8 character; returns the bytes consumed (>= 1). */
static size_t utf8_next(const char *text, size_t len, uint32_t *codepoint)
{
    const unsigned char first = (unsigned char)text[0];
    unsigned char extra;
    uint32_t value;

    if (first < 0x80) {
        *codepoint = first;
        return 1;
    }

    if (first >= 0xC2 && first <= 0xDF) {
        extra = 1;
        value = first & 0x1Fu;
    } else if (first >= 0xE0 && first <= 0xEF) {
        extra = 2;
        value = first & 0x0Fu;
    } else if (first >= 0xF0 && first <= 0xF4) {
        extra = 3;
        value = first & 0x07u;
    } else {
        *codepoint = 0xFFFFFFFFu;   /* never in a font: draws as '?' */
        return 1;
    }

    if (len < (size_t)extra + 1) {
        *codepoint = 0xFFFFFFFFu;
        return 1;
    }

    for (unsigned char i = 1; i <= extra; i++) {
        const unsigned char next = (unsigned char)text[i];
        if ((next & 0xC0u) != 0x80u) {
            *codepoint = 0xFFFFFFFFu;
            return 1;
        }
        value = (value << 6) | (next & 0x3Fu);
    }

    *codepoint = value;
    return (size_t)extra + 1;
}

/* Glyph for codepoint, falling back to '?' when the font lacks it. */
static const key_glyph_t *glyph_for(const key_font_t *font, uint32_t codepoint)
{
    if (font == NULL) {
        return NULL;
    }
    const key_glyph_t *glyph = key_font_glyph(font, codepoint);
    if (glyph == NULL) {
        glyph = key_font_glyph(font, REPLACEMENT_CHAR);
    }
    return glyph;
}

static int text_width(const key_font_t *font, const char *text, size_t len)
{
    int width = 0;
    for (size_t i = 0; i < len;) {
        uint32_t codepoint = 0;
        i += utf8_next(text + i, len - i, &codepoint);
        const key_glyph_t *glyph = glyph_for(font, codepoint);
        if (glyph != NULL) {
            width += glyph->advance;
        }
    }
    return width;
}

/*
 * Longest prefix of text that fits max_width px in font. Sets *truncated when
 * characters were dropped.
 */
static size_t fit_prefix(const key_font_t *font, const char *text, size_t len, int max_width,
                         bool *truncated)
{
    int width = 0;
    size_t fit = 0;

    for (size_t i = 0; i < len;) {
        uint32_t codepoint = 0;
        const size_t consumed = utf8_next(text + i, len - i, &codepoint);
        const key_glyph_t *glyph = glyph_for(font, codepoint);
        const int advance = glyph != NULL ? glyph->advance : 0;
        if (width + advance > max_width) {
            *truncated = true;
            break;
        }
        width += advance;
        i += consumed;
        fit = i;
    }
    return fit;
}

/* Draw text starting at pen, first glyph pen-advanced. */
static void draw_text_at(key_image_t *img, const key_font_t *font, const char *text, size_t len,
                         int pen, int baseline, rgb_t color)
{
    if (font == NULL) {
        return;
    }

    for (size_t i = 0; i < len;) {
        uint32_t codepoint = 0;
        i += utf8_next(text + i, len - i, &codepoint);
        const key_glyph_t *glyph = glyph_for(font, codepoint);
        if (glyph == NULL) {
            continue;
        }
        for (int row = 0; row < glyph->h; row++) {
            for (int col = 0; col < glyph->w; col++) {
                const uint32_t offset = glyph->offset + (uint32_t)row * glyph->w + (uint32_t)col;
                const uint8_t a = font->bitmap[offset];
                blend_pixel(img, pen + glyph->left + col, baseline - glyph->top + row, color, a);
            }
        }
        pen += glyph->advance;
    }
}

/* Draw text centered on the key, first glyph pen-advanced from (72 - width) / 2. */
static void draw_text(key_image_t *img, const key_font_t *font, const char *text, size_t len,
                      int baseline, rgb_t color)
{
    if (font == NULL) {
        return;
    }

    const int pen = (KEY_IMAGE_SIZE - text_width(font, text, len)) / 2;
    draw_text_at(img, font, text, len, pen, baseline, color);
}

/* Height of the font's 'H' glyph: the cap height used to center label blocks. */
static int cap_height(const key_font_t *font)
{
    const key_glyph_t *glyph = glyph_for(font, 'H');
    return glyph != NULL ? glyph->h : 0;
}

/* Height of the font's '0' glyph: used to center a value line on the key. */
static int zero_height(const key_font_t *font)
{
    const key_glyph_t *glyph = glyph_for(font, '0');
    return glyph != NULL ? glyph->h : 0;
}

/* Largest label font at which every line fits KEY_LABEL_MAX_WIDTH. */
static const key_font_t *label_font_for(const face_line_t *lines, int count)
{
    for (int i = 0; i < LABEL_FONT_COUNT; i++) {
        const key_font_t *font = key_font(label_fonts[i]);
        if (font == NULL) {
            continue;
        }
        bool fits = true;
        for (int line = 0; line < count; line++) {
            if (text_width(font, lines[line].text, lines[line].len) > KEY_LABEL_MAX_WIDTH) {
                fits = false;
            }
        }
        if (fits) {
            return font;
        }
    }
    return key_font(label_fonts[LABEL_FONT_COUNT - 1]);
}

/* Split a label on '\n' into at most max_lines; sets *dropped for extra lines. */
static int split_lines(const char *label, int max_lines, face_line_t *lines, bool *dropped)
{
    int count = 0;
    const char *start = label;

    for (;;) {
        const char *end = strchr(start, '\n');
        const size_t len = end != NULL ? (size_t)(end - start) : strlen(start);
        if (count < max_lines) {
            lines[count].text = start;
            lines[count].len = len;
            count++;
        } else {
            *dropped = true;
        }
        if (end == NULL) {
            break;
        }
        start = end + 1;
    }
    return count;
}

/* Draw a label line block centered vertically on the key. */
static bool draw_label_block(key_image_t *img, const face_line_t *lines, int count, rgb_t color)
{
    const key_font_t *font = label_font_for(lines, count);
    if (font == NULL) {
        return false;
    }

    const int pitch = font->px + 3;
    const int first_baseline =
        KEY_IMAGE_SIZE / 2 - (count - 1) * pitch / 2 + cap_height(font) / 2;
    bool truncated = false;

    for (int line = 0; line < count; line++) {
        const size_t len = fit_prefix(font, lines[line].text, lines[line].len, KEY_LABEL_MAX_WIDTH,
                                      &truncated);
        draw_text(img, font, lines[line].text, len, first_baseline + line * pitch, color);
    }
    return truncated;
}

/* Draw one label line at baseline; a second '\n' line counts as truncated. */
static bool draw_label_line(key_image_t *img, const char *label, int baseline, rgb_t color)
{
    if (label == NULL || label[0] == '\0') {
        return false;
    }

    const char *end = strchr(label, '\n');
    const face_line_t line = {
        label,
        end != NULL ? (size_t)(end - label) : strlen(label),
    };
    bool truncated = end != NULL;

    const key_font_t *font = label_font_for(&line, 1);
    if (font == NULL) {
        return truncated;
    }
    const size_t len = fit_prefix(font, line.text, line.len, KEY_LABEL_MAX_WIDTH, &truncated);
    draw_text(img, font, line.text, len, baseline, color);
    return truncated;
}

/* Largest value font at which the text fits KEY_VALUE_MAX_WIDTH, else the smallest. */
static const key_font_t *value_font_for(const char *text, size_t len)
{
    for (int i = 0; i < VALUE_FONT_COUNT; i++) {
        const key_font_t *font = key_font(value_fonts[i]);
        if (font != NULL && text_width(font, text, len) <= KEY_VALUE_MAX_WIDTH) {
            return font;
        }
    }
    return key_font(value_fonts[VALUE_FONT_COUNT - 1]);
}

/* The unit font that goes with the value font at index i of value_fonts. */
static const key_font_t *unit_font_for(int value_index)
{
    const key_font_id_t value_id = value_fonts[value_index];
    const bool large = value_id == KEY_FONT_VALUE_36 || value_id == KEY_FONT_VALUE_30;
    return key_font(large ? KEY_FONT_LABEL_12 : KEY_FONT_LABEL_11);
}

static int value_group_width(const key_font_t *value_font, const char *value, size_t value_len,
                             const key_font_t *unit_font, const char *unit, size_t unit_len)
{
    return text_width(value_font, value, value_len) + VALUE_UNIT_GAP +
           text_width(unit_font, unit, unit_len);
}

/* Index into value_fonts of the largest font at which value + unit fits, or -1. */
static int value_unit_font_index(const char *value, size_t value_len, const char *unit,
                                 size_t unit_len)
{
    for (int i = 0; i < VALUE_FONT_COUNT; i++) {
        const key_font_t *font = key_font(value_fonts[i]);
        const key_font_t *unit_font = unit_font_for(i);
        if (font != NULL && unit_font != NULL &&
            value_group_width(font, value, value_len, unit_font, unit, unit_len) <=
                KEY_VALUE_MAX_WIDTH) {
            return i;
        }
    }
    return -1;
}

/* Draw the value and its unit as one centered line. Returns false when they do not fit. */
static bool draw_value_with_unit(key_image_t *img, const char *value, const char *unit,
                                 rgb_t color)
{
    const size_t value_len = strlen(value);
    const size_t unit_len = strlen(unit);
    const int index = value_unit_font_index(value, value_len, unit, unit_len);
    if (index < 0) {
        return false;
    }

    const key_font_t *font = key_font(value_fonts[index]);
    const key_font_t *unit_font = unit_font_for(index);
    if (font == NULL || unit_font == NULL) {
        return false;
    }

    const int value_width = text_width(font, value, value_len);
    const int group_width =
        value_group_width(font, value, value_len, unit_font, unit, unit_len);
    const int baseline = KEY_VALUE_CENTER_Y + zero_height(font) / 2;
    int pen = (KEY_IMAGE_SIZE - group_width) / 2;

    draw_text_at(img, font, value, value_len, pen, baseline, color);
    draw_text_at(img, unit_font, unit, unit_len, pen + value_width + VALUE_UNIT_GAP, baseline,
                 color);
    return true;
}

static bool draw_value(key_image_t *img, const char *value, rgb_t color)
{
    const size_t len = strlen(value);
    const key_font_t *font = value_font_for(value, len);
    if (font == NULL) {
        return false;
    }

    bool truncated = false;
    const size_t fit = fit_prefix(font, value, len, KEY_VALUE_MAX_WIDTH, &truncated);
    const int baseline = KEY_VALUE_CENTER_Y + zero_height(font) / 2;
    draw_text(img, font, value, fit, baseline, color);
    return truncated;
}

/* Largest font no larger than 24 px at which the text fits KEY_VALUE_MAX_WIDTH, else the smallest. */
static const key_font_t *weather_value_font_for(const char *text, size_t len)
{
    for (int i = 0; i < WEATHER_VALUE_FONT_COUNT; i++) {
        const key_font_t *font = key_font(weather_value_fonts[i]);
        if (font != NULL && text_width(font, text, len) <= KEY_VALUE_MAX_WIDTH) {
            return font;
        }
    }
    return key_font(weather_value_fonts[WEATHER_VALUE_FONT_COUNT - 1]);
}

/* Draw the weather value centered on center_y, as draw_value centers on KEY_VALUE_CENTER_Y. */
static bool draw_weather_value(key_image_t *img, const char *value, int center_y, rgb_t color)
{
    const size_t len = strlen(value);
    const key_font_t *font = weather_value_font_for(value, len);
    if (font == NULL) {
        return false;
    }

    bool truncated = false;
    const size_t fit = fit_prefix(font, value, len, KEY_VALUE_MAX_WIDTH, &truncated);
    const int baseline = center_y + zero_height(font) / 2;
    draw_text(img, font, value, fit, baseline, color);
    return truncated;
}

/* The giant value, biggest first; KEY_FACE_BIG draws the first that fits. */
static const key_font_id_t big_value_fonts[] = {
    KEY_FONT_BIG_56,
    KEY_FONT_VALUE_36,
    KEY_FONT_VALUE_30,
    KEY_FONT_VALUE_24,
    KEY_FONT_VALUE_20,
};
#define BIG_VALUE_FONT_COUNT ((int)(sizeof big_value_fonts / sizeof big_value_fonts[0]))

/* Without a label the giant value sits a little lower than a normal value line. */
#define BIG_VALUE_CENTER_Y 36

static const key_font_t *big_value_font_for(const char *text, size_t len)
{
    for (int i = 0; i < BIG_VALUE_FONT_COUNT; i++) {
        const key_font_t *font = key_font(big_value_fonts[i]);
        if (font != NULL && text_width(font, text, len) <= KEY_VALUE_MAX_WIDTH) {
            return font;
        }
    }
    return key_font(big_value_fonts[BIG_VALUE_FONT_COUNT - 1]);
}

/* Draw the giant value centered on y 36 without a label, on KEY_VALUE_CENTER_Y with one. */
static bool draw_big_value(key_image_t *img, const char *value, bool has_label, rgb_t color)
{
    const size_t len = strlen(value);
    const key_font_t *font = big_value_font_for(value, len);
    if (font == NULL) {
        return false;
    }

    bool truncated = false;
    const size_t fit = fit_prefix(font, value, len, KEY_VALUE_MAX_WIDTH, &truncated);
    const int center_y = has_label ? KEY_VALUE_CENTER_Y : BIG_VALUE_CENTER_Y;
    const int baseline = center_y + zero_height(font) / 2;
    draw_text(img, font, value, fit, baseline, color);
    return truncated;
}

bool key_face_label_fits(const char *label)
{
    if (label == NULL || label[0] == '\0') {
        return true;
    }

    const key_font_t *font = key_font(label_fonts[LABEL_FONT_COUNT - 1]);
    return font != NULL && text_width(font, label, strlen(label)) <= KEY_LABEL_MAX_WIDTH;
}

bool key_face_value_fits(const char *value, const char *unit)
{
    if (value == NULL || value[0] == '\0') {
        return true;
    }

    const size_t value_len = strlen(value);
    if (unit != NULL && unit[0] != '\0') {
        return value_unit_font_index(value, value_len, unit, strlen(unit)) >= 0;
    }

    const key_font_t *font = key_font(value_fonts[VALUE_FONT_COUNT - 1]);
    if (font == NULL) {
        return false;
    }
    bool truncated = false;
    fit_prefix(font, value, value_len, KEY_VALUE_MAX_WIDTH, &truncated);
    return !truncated;
}

/* ---- icons ---- */

/* Blend an icon mask at (x, y). Returns false when the icon or size is unknown. */
static bool draw_icon(key_image_t *img, int icon, int size, int x, int y, rgb_t color)
{
    if (icon < 0 || icon >= KEY_ICON_COUNT) {
        return false;
    }

    const uint8_t *mask = key_icon_mask((key_icon_t)icon, size);
    if (mask == NULL) {
        return false;
    }

    for (int row = 0; row < size; row++) {
        for (int col = 0; col < size; col++) {
            const uint8_t a = mask[row * size + col];
            blend_pixel(img, x + col, y + row, color, a);
        }
    }
    return true;
}

/* ---- chart ---- */

/* Entries drawn, bounded by the look's arrays. */
static int chart_count_of(const key_face_t *face)
{
    if (face->chart_count <= 0) {
        return 0;
    }
    return face->chart_count > FORECAST_HOURS ? FORECAST_HOURS : face->chart_count;
}

/* Column of entry i: evenly spread over the plot area. */
static int chart_x(int index, int count)
{
    if (count <= 1) {
        return (KEY_CHART_X0 + KEY_CHART_X1) / 2;
    }
    return KEY_CHART_X0 + index * (KEY_CHART_X1 - KEY_CHART_X0) / (count - 1);
}

static bool chart_in_plot(int x, int y)
{
    return x >= KEY_CHART_X0 && x <= KEY_CHART_X1 && y >= KEY_CHART_Y0 && y <= KEY_CHART_Y1;
}

static void plot_pixel(key_image_t *img, int x, int y, rgb_t color)
{
    if (chart_in_plot(x, y)) {
        blend_pixel(img, x, y, color, 255);
    }
}

/* Bars first: 3 px wide, standing on the bottom of the plot, 0 % draws nothing. */
static void draw_rain_bars(key_image_t *img, const key_face_t *face, int count, rgb_t color)
{
    const int span = KEY_CHART_Y1 - KEY_CHART_Y0;

    for (int i = 0; i < count; i++) {
        const int pct = face->chart_rain[i];
        if (pct <= 0) {
            continue;
        }

        int height = pct * span / 100;
        if (height < 1) {
            height = 1;
        }
        if (height > span) {
            height = span;
        }

        const int x = chart_x(i, count);
        const int top = KEY_CHART_Y1 - height;
        for (int px = x - 1; px <= x + 1; px++) {
            for (int y = top; y <= KEY_CHART_Y1; y++) {
                plot_pixel(img, px, y, color);
            }
        }
    }
}

/* A 2 px thick straight segment between two points, clipped to the plot. */
static void draw_segment(key_image_t *img, int x0, int y0, int x1, int y1, rgb_t color)
{
    /* Step along the longer axis and stamp a 2x2 block, so steep segments stay solid. */
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    const int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    const int steps = dx > dy ? dx : dy;
    for (int s = 0; s <= steps; s++) {
        const int x = steps == 0 ? x0 : x0 + (x1 - x0) * s / steps;
        const int y = steps == 0 ? y0 : y0 + (y1 - y0) * s / steps;
        plot_pixel(img, x, y, color);
        plot_pixel(img, x + 1, y, color);
        plot_pixel(img, x, y + 1, color);
        plot_pixel(img, x + 1, y + 1, color);
    }
}

/* The temperature line on top of the bars; one entry is a single 3x3 dot. */
static void draw_temp_line(key_image_t *img, const key_face_t *face, int count, rgb_t color)
{
    const int span = KEY_CHART_Y1 - KEY_CHART_Y0;
    const int middle = (KEY_CHART_Y0 + KEY_CHART_Y1) / 2;

    if (count <= 1) {
        const int x = chart_x(0, count);
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                plot_pixel(img, x + dx, middle + dy, color);
            }
        }
        return;
    }

    int16_t lo = face->chart_temp[0];
    int16_t hi = face->chart_temp[0];
    for (int i = 1; i < count; i++) {
        if (face->chart_temp[i] < lo) {
            lo = face->chart_temp[i];
        }
        if (face->chart_temp[i] > hi) {
            hi = face->chart_temp[i];
        }
    }
    const int range = (int)hi - (int)lo;

    int prev_x = chart_x(0, count);
    int prev_y;
    if (range == 0) {
        prev_y = middle;
    } else {
        prev_y = KEY_CHART_Y1 - ((int)face->chart_temp[0] - lo) * span / range;
    }

    for (int i = 1; i < count; i++) {
        const int x = chart_x(i, count);
        const int y = range == 0 ? middle
                                 : KEY_CHART_Y1 - ((int)face->chart_temp[i] - lo) * span / range;
        draw_segment(img, prev_x, prev_y, x, y, color);
        prev_x = x;
        prev_y = y;
    }
}

/* High left in ink, low right in the neutral role, label font, above the plot. */
static void draw_high_low(key_image_t *img, const key_face_t *face, int count,
                          const key_theme_t *theme)
{
    const key_font_t *font = key_font(KEY_FONT_LABEL_12);
    if (font == NULL) {
        return;
    }

    int16_t lo = face->chart_temp[0];
    int16_t hi = face->chart_temp[0];
    for (int i = 1; i < count; i++) {
        if (face->chart_temp[i] < lo) {
            lo = face->chart_temp[i];
        }
        if (face->chart_temp[i] > hi) {
            hi = face->chart_temp[i];
        }
    }

    char text[12];
    int len = snprintf(text, sizeof text, "%d\xC2\xB0", (int)hi);
    if (len > 0 && (size_t)len < sizeof text) {
        draw_text_at(img, font, text, (size_t)len, KEY_CHART_X0, KEY_CHART_TEXT_BASELINE_Y,
                     theme->ink);
    }

    len = snprintf(text, sizeof text, "%d\xC2\xB0", (int)lo);
    if (len > 0 && (size_t)len < sizeof text) {
        const int width = text_width(font, text, (size_t)len);
        draw_text_at(img, font, text, (size_t)len, KEY_CHART_X1 - width,
                     KEY_CHART_TEXT_BASELINE_Y, theme->role[KEY_ROLE_NEUTRAL]);
    }
}

/* ---- key ---- */

int key_face_render(key_image_t *img, const key_theme_t *theme, const key_face_t *face)
{
    if (img == NULL || theme == NULL || face == NULL) {
        return -1;
    }

    if (face->art != NULL) {
        key_image_fill(img, theme->ground);
        draw_art(img, face->art, face->art_dim);
        if (face->art_dim) {
            const rgb_t white = {255, 255, 255};
            const int icon_size = face->icon_only ? KEY_ICON_ONLY_SIZE : KEY_ICON_LABEL_SIZE;
            const int icon_x = face->icon_only ? KEY_ICON_ONLY_X : KEY_ICON_LABEL_X;
            const int icon_y = face->icon_only ? KEY_ICON_ONLY_Y : KEY_ICON_LABEL_Y;

            draw_icon(img, face->icon, icon_size, icon_x, icon_y, white);
        }
        return 0;
    }

    if (face->kind == KEY_FACE_EMPTY) {
        key_image_fill(img, theme->ground);
        return 0;
    }

    const int role = role_index(face->role);

    if (face->kind == KEY_FACE_BIG) {
        const bool filled = face->active && !face->unavailable;
        const rgb_t big_fill = filled ? theme->role[role] : theme->tile;
        const rgb_t big_text = filled ? theme->on_role[role]
                                      : (face->unavailable ? theme->role[KEY_ROLE_NEUTRAL]
                                                           : theme->role[role]);
        const bool has_label = face->label != NULL && face->label[0] != '\0';
        bool truncated = false;

        key_image_fill(img, theme->ground);
        draw_tile(img, big_fill);
        if (face->value != NULL && face->value[0] != '\0') {
            truncated |= draw_big_value(img, face->value, has_label, big_text);
        }
        truncated |= draw_label_line(img, face->label, KEY_LABEL_BASELINE_Y, big_text);
        return truncated ? 1 : 0;
    }

    rgb_t fill = theme->tile;
    rgb_t icon_color = theme->ink;
    rgb_t label_color = theme->ink;
    bool ring = false;
    bool truncated = false;

    switch (face->kind) {
    case KEY_FACE_VALUE:
        break;
    case KEY_FACE_TOGGLE:
        if (face->unavailable) {
            icon_color = blend(theme->tile, theme->ink, FADED_INK_ALPHA);
        } else if (face->active) {
            fill = theme->role[role];
            icon_color = theme->on_role[role];
            label_color = theme->on_role[role];
        } else if (face->accent) {
            fill = theme->role[role];
            icon_color = theme->role[role];
            ring = true;
        }
        break;
    case KEY_FACE_ACTION:
        if (face->unavailable) {
            icon_color = blend(theme->tile, theme->ink, FADED_INK_ALPHA);
        } else if (face->active) {
            fill = theme->role[role];
            icon_color = theme->on_role[role];
            label_color = theme->on_role[role];
        } else if (face->accent) {
            fill = theme->role[role];
            icon_color = theme->role[role];
            ring = true;
        } else if (role == KEY_ROLE_MEDIA) {
            icon_color = theme->role[KEY_ROLE_MEDIA];
        }
        break;
    default:
        break;
    }

    key_image_fill(img, theme->ground);
    draw_tile(img, fill);
    if (ring) {
        draw_rounded_rect(img, theme->tile, KEY_TILE_X + RING_INSET, KEY_TILE_Y + RING_INSET,
                          KEY_TILE_W - 2 * RING_INSET, KEY_TILE_H - 2 * RING_INSET, RING_RADIUS);
    }

    if (face->kind == KEY_FACE_CHART) {
        const int count = chart_count_of(face);

        if (count > 0 && face->chart_temp != NULL) {
            if (face->chart_rain != NULL) {
                draw_rain_bars(img, face, count, theme->role[KEY_ROLE_MEDIA]);
            }
            draw_temp_line(img, face, count, theme->role[KEY_ROLE_LIGHT]);
            draw_high_low(img, face, count, theme);
        }
        truncated |= draw_label_line(img, face->label, KEY_LABEL_BASELINE_Y, theme->ink);
        return truncated ? 1 : 0;
    }

    if (face->kind == KEY_FACE_WEATHER) {
        const rgb_t icon_color =
            face->unavailable ? theme->role[KEY_ROLE_NEUTRAL] : theme->role[role];
        const char *value = (face->value != NULL && face->value[0] != '\0') ? face->value
                                                                           : VALUE_PLACEHOLDER;

        draw_icon(img, face->icon, KEY_ICON_SMALL_SIZE, KEY_WEATHER_ICON_X, KEY_WEATHER_ICON_Y,
                  icon_color);
        truncated |= draw_weather_value(img, value, KEY_WEATHER_VALUE_CENTER_Y, theme->ink);
        truncated |= draw_label_line(img, face->label, KEY_LABEL_BASELINE_Y, theme->ink);
        return truncated ? 1 : 0;
    }

    if (face->kind == KEY_FACE_VALUE) {
        const bool has_value = !face->unavailable && face->value != NULL;
        const char *value = has_value ? face->value : VALUE_PLACEHOLDER;
        const char *unit =
            has_value && face->unit != NULL && face->unit[0] != '\0' ? face->unit : NULL;
        const rgb_t value_color =
            face->unavailable ? theme->role[KEY_ROLE_NEUTRAL] : theme->role[role];
        if (unit != NULL) {
            if (!draw_value_with_unit(img, value, unit, value_color)) {
                truncated = true;   /* the unit did not fit: draw the value alone */
                truncated |= draw_value(img, value, value_color);
            }
        } else {
            truncated |= draw_value(img, value, value_color);
        }
        truncated |= draw_label_line(img, face->label, KEY_LABEL_BASELINE_Y, label_color);
        return truncated ? 1 : 0;
    }

    const int icon_size = face->icon_only ? KEY_ICON_ONLY_SIZE : KEY_ICON_LABEL_SIZE;
    const int icon_x = face->icon_only ? KEY_ICON_ONLY_X : KEY_ICON_LABEL_X;
    const int icon_y = face->icon_only ? KEY_ICON_ONLY_Y : KEY_ICON_LABEL_Y;
    if (draw_icon(img, face->icon, icon_size, icon_x, icon_y, icon_color)) {
        if (face->icon_only) {
            return truncated ? 1 : 0;
        }
        truncated |= draw_label_line(img, face->label, KEY_LABEL_BASELINE_Y, label_color);
        return truncated ? 1 : 0;
    }

    if (face->label == NULL || face->label[0] == '\0') {
        return truncated ? 1 : 0;
    }

    face_line_t lines[LABEL_MAX_LINES];
    bool dropped = false;
    const int count = split_lines(face->label, LABEL_MAX_LINES, lines, &dropped);
    truncated |= dropped;
    truncated |= draw_label_block(img, lines, count, label_color);
    return truncated ? 1 : 0;
}
