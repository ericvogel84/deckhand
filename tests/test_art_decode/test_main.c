// T-041 acceptance tests (ADR-013): streaming PNG / JPEG decode into the 66x66 album-art picture (art_decode.h).
// Fixtures (fixtures.h) are synthetic 4-colour quadrant images: top-left red, top-right green, bottom-left blue,
// bottom-right white. No real album art.
#include <stdlib.h>
#include <string.h>
#include <unity.h>
#include "art.h"
#include "art_decode.h"
#include "fixtures.h"

static uint8_t out[ART_SIZE * ART_SIZE * 3];

/* A reader over a byte array that hands out at most `chunk` bytes per call. */
typedef struct { const uint8_t *data; size_t len, pos, chunk; int fail_at; } reader_t;
static int mem_read(void *ctx, uint8_t *buf, size_t len) {
    reader_t *r = ctx;
    if (r->fail_at >= 0 && r->pos >= (size_t)r->fail_at) return -1;
    size_t n = r->len - r->pos;
    if (n > len) n = len;
    if (n > r->chunk) n = r->chunk;
    memcpy(buf, r->data + r->pos, n);
    r->pos += n;
    return (int)n;
}
static int decode(const uint8_t *data, size_t len, size_t chunk) {
    reader_t r = {data, len, 0, chunk, -1};
    memset(out, 0xAB, sizeof out);
    return art_decode(mem_read, &r, out);
}

/* Heap accounting through the allocator hook. */
static size_t live, peak, allocs, limit;
static void *count_alloc(size_t n) {
    if (limit && live + n > limit) return NULL;
    size_t *p = malloc(n + sizeof(size_t));
    if (!p) return NULL;
    *p = n; live += n; allocs++;
    if (live > peak) peak = live;
    return p + 1;
}
static void count_free(void *q) {
    if (!q) return;
    size_t *p = (size_t *)q - 1;
    live -= *p;
    free(p);
}

void setUp(void) { live = peak = allocs = limit = 0; art_decode_set_allocator(count_alloc, count_free); }
void tearDown(void) { art_decode_set_allocator(NULL, NULL); }

static void near(int tol, int r, int g, int b, int x, int y) {
    const uint8_t *p = &out[(y * ART_SIZE + x) * 3];
    TEST_ASSERT_INT_WITHIN(tol, r, p[0]);
    TEST_ASSERT_INT_WITHIN(tol, g, p[1]);
    TEST_ASSERT_INT_WITHIN(tol, b, p[2]);
}
static void quadrants(int tol) {
    near(tol, 220, 40, 40, 10, 10);
    near(tol, 40, 200, 60, 55, 10);
    near(tol, 30, 60, 210, 10, 55);
    near(tol, 240, 240, 240, 55, 55);
}

static void test_png_rgb(void) {
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_png, sizeof fx_quad_png, 4096));
    quadrants(0);
}

static void test_png_in_tiny_chunks(void) {
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_png, sizeof fx_quad_png, 7));
    quadrants(0);
}

static void test_png_palette_and_alpha(void) {
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_pal_png, sizeof fx_quad_pal_png, 100));
    quadrants(12);                                       /* 8-colour palette */
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_rgba_png, sizeof fx_quad_rgba_png, 100));
    quadrants(0);                                        /* fully opaque alpha */
}

static void test_jpeg(void) {
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_jpg, sizeof fx_quad_jpg, 4096));
    quadrants(14);
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_jpg, sizeof fx_quad_jpg, 13));
    quadrants(14);
}

static void test_wide_jpeg_center_cropped(void) {
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_wide_jpg, sizeof fx_wide_jpg, 1000));
    quadrants(14);                                       /* 640x480: the centered 480x480 keeps the quadrants */
}

static void test_unsupported_formats(void) {
    TEST_ASSERT_EQUAL_INT(ART_ERR_FORMAT, decode(fx_quad_prog_jpg, sizeof fx_quad_prog_jpg, 4096));
    TEST_ASSERT_EQUAL_INT(ART_ERR_FORMAT, decode(fx_quad_interlaced_png, sizeof fx_quad_interlaced_png, 4096));
    static const uint8_t gif[] = "GIF89a\x01\x00\x01\x00\x00\x00\x00;";
    TEST_ASSERT_EQUAL_INT(ART_ERR_FORMAT, decode(gif, sizeof gif - 1, 4096));
    static const uint8_t html[] = "<html><body>404</body></html>";
    TEST_ASSERT_EQUAL_INT(ART_ERR_FORMAT, decode(html, sizeof html - 1, 4096));
}

static void test_truncated_and_broken(void) {
    TEST_ASSERT_EQUAL_INT(ART_ERR_READ, decode(fx_quad_png, sizeof fx_quad_png / 2, 4096));
    TEST_ASSERT_EQUAL_INT(ART_ERR_READ, decode(fx_quad_jpg, sizeof fx_quad_jpg / 2, 4096));
    TEST_ASSERT_EQUAL_INT(ART_ERR_READ, decode(fx_quad_png, 0, 4096));
    reader_t r = {fx_quad_png, sizeof fx_quad_png, 0, 100, 300};    /* the network fails mid-way */
    TEST_ASSERT_EQUAL_INT(ART_ERR_READ, art_decode(mem_read, &r, out));
    uint8_t broken[sizeof fx_quad_png];
    memcpy(broken, fx_quad_png, sizeof broken);
    for (size_t i = 60; i < sizeof broken - 20; i++) broken[i] ^= 0x5A;   /* corrupt the image data */
    TEST_ASSERT_NOT_EQUAL(ART_OK, decode(broken, sizeof broken, 4096));
    TEST_ASSERT_EQUAL_INT(-1, art_decode(NULL, &r, out));
    TEST_ASSERT_EQUAL_INT(-1, art_decode(mem_read, &r, NULL));
}

static void test_memory_bounded_and_freed(void) {
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_png, sizeof fx_quad_png, 1000));
    TEST_ASSERT_EQUAL_UINT(0, live);                     /* everything freed */
    TEST_ASSERT_TRUE(allocs > 0);                        /* and it went through the hook */
    TEST_ASSERT_TRUE(peak <= ART_DECODE_HEAP_MAX);
    size_t png_peak = peak;
    peak = 0;
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_wide_jpg, sizeof fx_wide_jpg, 1000));
    TEST_ASSERT_EQUAL_UINT(0, live);
    TEST_ASSERT_TRUE(peak <= ART_DECODE_HEAP_MAX);
    TEST_ASSERT_TRUE(ART_DECODE_HEAP_MAX <= 52 * 1024);  /* fits the board's 56 KB largest block */
    TEST_ASSERT_TRUE(png_peak > 32 * 1024);              /* sanity: the inflate window is counted */
    live = 0; peak = 0;
    TEST_ASSERT_EQUAL_INT(ART_OK, decode(fx_quad_prog_jpg, sizeof fx_quad_prog_jpg, 1000) == ART_ERR_FORMAT ? ART_OK : -9);
    TEST_ASSERT_EQUAL_UINT(0, live);                     /* freed on failure too */
}

static void test_out_of_memory(void) {
    limit = 8 * 1024;                                    /* too little for the PNG inflate window */
    TEST_ASSERT_EQUAL_INT(ART_ERR_MEMORY, decode(fx_quad_png, sizeof fx_quad_png, 1000));
    TEST_ASSERT_EQUAL_UINT(0, live);
    limit = 1;
    TEST_ASSERT_EQUAL_INT(ART_ERR_MEMORY, decode(fx_quad_jpg, sizeof fx_quad_jpg, 1000));
    TEST_ASSERT_EQUAL_UINT(0, live);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_png_rgb);
    RUN_TEST(test_png_in_tiny_chunks);
    RUN_TEST(test_png_palette_and_alpha);
    RUN_TEST(test_jpeg);
    RUN_TEST(test_wide_jpeg_center_cropped);
    RUN_TEST(test_unsupported_formats);
    RUN_TEST(test_truncated_and_broken);
    RUN_TEST(test_memory_bounded_and_freed);
    RUN_TEST(test_out_of_memory);
    return UNITY_END();
}
