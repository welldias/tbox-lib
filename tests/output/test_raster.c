#include <tbox/output.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/tbox_arena.h"
#include "font/tbox_font_measure.h"
#include "test_support.h"

/* Only tbox_raster_* is exercised here -- tbox_backend_wayland_* needs a
 * real Wayland compositor, which isn't available in CI (see
 * docs/dev/historico.md's "Output Display" section and TASKS.md's Tarefa 8). */

static uint32_t tbox_test_raster_xrgb(unsigned char r, unsigned char g, unsigned char b) {
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static uint32_t *tbox_test_raster_make_buffer(int32_t width, int32_t height, uint32_t fill) {
    uint32_t *pixels = malloc(sizeof(uint32_t) * (size_t)width * (size_t)height);
    if (pixels != NULL) {
        for (int32_t i = 0; i < width * height; i++) {
            pixels[i] = fill;
        }
    }
    return pixels;
}

static tbox_string_view tbox_test_raster_view_from_cstr(const char *nul_terminated) {
    return tbox_string_view_make(nul_terminated, strlen(nul_terminated));
}

#ifndef TBOX_TEST_LIBERATION_SANS_PATH
#define TBOX_TEST_LIBERATION_SANS_PATH "external/liberation-sans/LiberationSans-Regular.ttf"
#endif

/* Mirrors tests/font/test_font.c's / tests/layout/test_layout.c's
 * read_file() helper. */
static char *read_file(const char *path, size_t *out_size) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }

    long size = ftell(file);
    if (size < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }

    char *buffer = malloc((size_t)size);
    if (buffer == NULL) {
        fclose(file);
        return NULL;
    }

    size_t bytes_read = fread(buffer, 1, (size_t)size, file);
    fclose(file);
    if (bytes_read != (size_t)size) {
        free(buffer);
        return NULL;
    }

    *out_size = (size_t)size;
    return buffer;
}

static void tbox_test_raster_fill_rect_basic(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 20, height = 20;
    uint32_t background = tbox_test_raster_xrgb(10, 20, 30);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba red = { 255, 0, 0, 255 };
        tbox_rect rect     = { 5, 5, 8, 8 }; /* covers x/y in [5,13) */
        tbox_raster_fill_rect(pixels, width, height, rect, red);

        uint32_t expected = tbox_test_raster_xrgb(255, 0, 0);

        /* Strictly inside the rect: painted red. */
        TBOX_TEST_ASSERT(pixels[7 * (size_t)width + 7] == expected);
        TBOX_TEST_ASSERT(pixels[5 * (size_t)width + 5] == expected);
        TBOX_TEST_ASSERT(pixels[12 * (size_t)width + 12] == expected);

        /* Strictly outside: still the background. */
        TBOX_TEST_ASSERT(pixels[0] == background);
        TBOX_TEST_ASSERT(pixels[4 * (size_t)width + 4] == background);
        TBOX_TEST_ASSERT(pixels[13 * (size_t)width + 13] == background);
        TBOX_TEST_ASSERT(pixels[19 * (size_t)width + 19] == background);

        free(pixels);
    }

    *failures_ptr = failures;
}

static void tbox_test_raster_fill_rect_out_of_bounds(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 10, height = 10;
    uint32_t background = tbox_test_raster_xrgb(0, 0, 0);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba blue = { 0, 0, 255, 255 };

        /* Extends past every edge -- must clip, not crash or write OOB. */
        tbox_rect rect = { -5, -5, 20, 20 };
        tbox_raster_fill_rect(pixels, width, height, rect, blue);

        uint32_t expected = tbox_test_raster_xrgb(0, 0, 255);
        for (int32_t y = 0; y < height; y++) {
            for (int32_t x = 0; x < width; x++) {
                TBOX_TEST_ASSERT(pixels[(size_t)y * (size_t)width + (size_t)x] == expected);
            }
        }

        /* Entirely outside the buffer -- a no-op. */
        tbox_rect far_rect = { 1000, 1000, 5, 5 };
        tbox_raster_fill_rect(pixels, width, height, far_rect, blue);
        for (int32_t y = 0; y < height; y++) {
            for (int32_t x = 0; x < width; x++) {
                TBOX_TEST_ASSERT(pixels[(size_t)y * (size_t)width + (size_t)x] == expected);
            }
        }

        free(pixels);
    }

    *failures_ptr = failures;
}

static void tbox_test_raster_fill_rect_paint_order(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 20, height = 20;
    uint32_t *pixels = tbox_test_raster_make_buffer(width, height, tbox_test_raster_xrgb(0, 0, 0));
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba first_color  = { 255, 0, 0, 255 };
        tbox_css_rgba second_color = { 0, 255, 0, 255 };

        tbox_rect first_rect  = { 0, 0, 12, 12 };
        tbox_rect second_rect = { 6, 6, 12, 12 };

        tbox_raster_fill_rect(pixels, width, height, first_rect, first_color);
        tbox_raster_fill_rect(pixels, width, height, second_rect, second_color);

        uint32_t expected_first  = tbox_test_raster_xrgb(255, 0, 0);
        uint32_t expected_second = tbox_test_raster_xrgb(0, 255, 0);

        /* Only-first region: still red. */
        TBOX_TEST_ASSERT(pixels[2 * (size_t)width + 2] == expected_first);
        /* Overlap region: second (green) wins. */
        TBOX_TEST_ASSERT(pixels[8 * (size_t)width + 8] == expected_second);
        /* Only-second region: green. */
        TBOX_TEST_ASSERT(pixels[16 * (size_t)width + 16] == expected_second);

        free(pixels);
    }

    *failures_ptr = failures;
}

static unsigned char tbox_test_raster_expected_blend_channel(unsigned char src, unsigned char dst, double alpha) {
    double result = (double)src * alpha + (double)dst * (1.0 - alpha);
    return (unsigned char)(result + 0.5);
}

static void tbox_test_raster_fill_rect_alpha_blend(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 10, height = 10;
    unsigned char bg_r = 200, bg_g = 200, bg_b = 200;
    uint32_t background = tbox_test_raster_xrgb(bg_r, bg_g, bg_b);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba overlay = { 10, 20, 30, 128 };
        tbox_rect rect         = { 0, 0, width, height };
        tbox_raster_fill_rect(pixels, width, height, rect, overlay);

        double alpha            = overlay.a / 255.0;
        unsigned char expected_r = tbox_test_raster_expected_blend_channel(overlay.r, bg_r, alpha);
        unsigned char expected_g = tbox_test_raster_expected_blend_channel(overlay.g, bg_g, alpha);
        unsigned char expected_b = tbox_test_raster_expected_blend_channel(overlay.b, bg_b, alpha);

        uint32_t pixel   = pixels[5 * (size_t)width + 5];
        int actual_r     = (int)((pixel >> 16) & 0xFFu);
        int actual_g     = (int)((pixel >> 8) & 0xFFu);
        int actual_b     = (int)(pixel & 0xFFu);

        TBOX_TEST_ASSERT(abs(actual_r - (int)expected_r) <= 2);
        TBOX_TEST_ASSERT(abs(actual_g - (int)expected_g) <= 2);
        TBOX_TEST_ASSERT(abs(actual_b - (int)expected_b) <= 2);
        TBOX_TEST_ASSERT((pixel >> 24) == 0xFFu);

        free(pixels);
    }

    *failures_ptr = failures;
}

static void tbox_test_raster_fill_rect_fully_transparent_noop(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 8, height = 8;
    uint32_t background = tbox_test_raster_xrgb(1, 2, 3);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba transparent = { 255, 255, 255, 0 };
        tbox_rect rect             = { 0, 0, width, height };
        tbox_raster_fill_rect(pixels, width, height, rect, transparent);

        for (int32_t i = 0; i < width * height; i++) {
            TBOX_TEST_ASSERT(pixels[i] == background);
        }

        free(pixels);
    }

    *failures_ptr = failures;
}

/* Reads a big-endian uint32 from `data` (must have >= 4 bytes available). */
static uint32_t tbox_test_raster_read_u32_be(const unsigned char *data) {
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | (uint32_t)data[3];
}

/* Independent (separately transcribed, not reused from src/output/tbox_raster.c)
 * IEEE 802.3 CRC-32, so the round-trip test below cross-checks
 * tbox_raster_write_png's own CRC against a second implementation rather
 * than trivially agreeing with itself. */
static uint32_t tbox_test_raster_crc32(uint32_t crc, const unsigned char *data, size_t length) {
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
        }
    }
    return crc;
}

/* Minimal validating PNG reader, deliberately only as capable as the writer
 * under test needs it to be: tbox_raster_write_png only ever emits IHDR then
 * exactly one IDAT then IEND, and its zlib stream only ever uses
 * uncompressed ("stored") DEFLATE blocks -- so "decoding" the pixel data
 * back out is just concatenating each stored block's literal bytes, no real
 * INFLATE needed. Asserts every chunk's CRC-32 along the way (via
 * tbox_test_raster_crc32 above) and the zlib stream's Adler-32 trailer (via
 * a second, equally independent implementation below), then writes the
 * decoded RGB scanlines (filter byte stripped, assumed 0/"None" -- the only
 * filter this writer ever emits) into `out_rgb` (caller-allocated,
 * width*height*3 bytes). Returns false on any structural mismatch (bad
 * signature, wrong IHDR fields, bad CRC/Adler-32, malformed block framing),
 * without necessarily filling `out_rgb`. */
static bool tbox_test_raster_read_png(const char *path, int32_t expected_width, int32_t expected_height, unsigned char *out_rgb) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }

    unsigned char signature[8];
    static const unsigned char expected_signature[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };
    bool ok                                           = fread(signature, 1, 8, file) == 8 && memcmp(signature, expected_signature, 8) == 0;

    unsigned char *idat   = NULL;
    size_t idat_size      = 0;
    bool saw_ihdr         = false;
    bool saw_iend         = false;

    while (ok && !saw_iend) {
        unsigned char header[8];
        if (fread(header, 1, 8, file) != 8) {
            ok = false;
            break;
        }
        uint32_t length = tbox_test_raster_read_u32_be(header);
        const char type[5] = { (char)header[4], (char)header[5], (char)header[6], (char)header[7], '\0' };

        unsigned char *data = length > 0 ? (unsigned char *)malloc(length) : NULL;
        if (length > 0 && (data == NULL || fread(data, 1, length, file) != length)) {
            free(data);
            ok = false;
            break;
        }

        unsigned char crc_bytes[4];
        uint32_t stored_crc;
        if (fread(crc_bytes, 1, 4, file) != 4) {
            free(data);
            ok = false;
            break;
        }
        stored_crc = tbox_test_raster_read_u32_be(crc_bytes);

        uint32_t computed_crc = tbox_test_raster_crc32(0xFFFFFFFFu, (const unsigned char *)header + 4, 4);
        if (length > 0) {
            computed_crc = tbox_test_raster_crc32(computed_crc, data, length);
        }
        computed_crc ^= 0xFFFFFFFFu;
        if (computed_crc != stored_crc) {
            free(data);
            ok = false;
            break;
        }

        if (strcmp(type, "IHDR") == 0) {
            saw_ihdr = length == 13 && (int32_t)tbox_test_raster_read_u32_be(data) == expected_width && (int32_t)tbox_test_raster_read_u32_be(data + 4) == expected_height && data[8] == 8 /* bit depth */ && data[9] == 2 /* color type: truecolor */;
            free(data);
        } else if (strcmp(type, "IDAT") == 0) {
            idat      = data; /* ownership transferred */
            idat_size = length;
        } else if (strcmp(type, "IEND") == 0) {
            saw_iend = true;
            free(data);
        } else {
            free(data);
        }
    }
    fclose(file);

    if (!ok || !saw_ihdr || !saw_iend || idat == NULL || idat_size < 6 /* 2-byte zlib header + 4-byte Adler-32 trailer, minimum */) {
        free(idat);
        return false;
    }

    /* zlib stream: skip the 2-byte header, walk stored DEFLATE blocks until
     * BFINAL, then verify the 4-byte Adler-32 trailer. */
    size_t row_bytes = 1 + (size_t)expected_width * 3;
    size_t raw_size  = row_bytes * (size_t)expected_height;
    unsigned char *raw = (unsigned char *)malloc(raw_size);
    if (raw == NULL) {
        free(idat);
        return false;
    }

    size_t pos       = 2;
    size_t raw_pos   = 0;
    bool final       = false;
    while (ok && !final && pos < idat_size) {
        if (pos + 5 > idat_size) {
            ok = false;
            break;
        }
        final              = (idat[pos] & 1u) != 0;
        uint16_t block_len = (uint16_t)(idat[pos + 1] | (idat[pos + 2] << 8));
        pos += 5; /* header byte + LEN + NLEN */
        if (pos + block_len > idat_size || raw_pos + block_len > raw_size) {
            ok = false;
            break;
        }
        memcpy(raw + raw_pos, idat + pos, block_len);
        raw_pos += block_len;
        pos += block_len;
    }
    ok = ok && raw_pos == raw_size && pos + 4 <= idat_size;

    if (ok) {
        uint32_t stored_adler = tbox_test_raster_read_u32_be(idat + pos);
        uint32_t a = 1, b = 0;
        for (size_t i = 0; i < raw_size; i++) {
            a = (a + raw[i]) % 65521u;
            b = (b + a) % 65521u;
        }
        ok = ((b << 16) | a) == stored_adler;
    }

    if (ok) {
        for (int32_t y = 0; y < expected_height; y++) {
            const unsigned char *row = raw + (size_t)y * row_bytes;
            ok                       = ok && row[0] == 0; /* filter: None */
            memcpy(out_rgb + (size_t)y * (size_t)expected_width * 3, row + 1, (size_t)expected_width * 3);
        }
    }

    free(raw);
    free(idat);
    return ok;
}

static void tbox_test_raster_write_png_round_trip(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 3, height = 2;
    const uint32_t pixels[6] = {
        tbox_test_raster_xrgb(255, 0, 0), tbox_test_raster_xrgb(0, 255, 0), tbox_test_raster_xrgb(0, 0, 255),
        tbox_test_raster_xrgb(255, 255, 0), tbox_test_raster_xrgb(0, 255, 255), tbox_test_raster_xrgb(17, 34, 51),
    };

    const char *path = "tbox_test_raster_write_png_round_trip.png";
    TBOX_TEST_ASSERT_MSG(tbox_raster_write_png(path, pixels, width, height), "tbox_raster_write_png must succeed for a small valid buffer");

    unsigned char decoded[6 * 3];
    bool decoded_ok = tbox_test_raster_read_png(path, width, height, decoded);
    TBOX_TEST_ASSERT_MSG(decoded_ok, "the written PNG must be structurally valid (signature, IHDR, CRC-32s, Adler-32) and decode back via stored DEFLATE blocks");

    if (decoded_ok) {
        for (int32_t i = 0; i < width * height; i++) {
            unsigned char expected_r = (unsigned char)((pixels[i] >> 16) & 0xFFu);
            unsigned char expected_g = (unsigned char)((pixels[i] >> 8) & 0xFFu);
            unsigned char expected_b = (unsigned char)(pixels[i] & 0xFFu);
            TBOX_TEST_ASSERT(decoded[i * 3 + 0] == expected_r);
            TBOX_TEST_ASSERT(decoded[i * 3 + 1] == expected_g);
            TBOX_TEST_ASSERT(decoded[i * 3 + 2] == expected_b);
        }
    }

    remove(path);

    *failures_ptr = failures;
}

static void tbox_test_raster_write_png_invalid_args(int *failures_ptr) {
    int failures = *failures_ptr;

    uint32_t pixel = tbox_test_raster_xrgb(1, 2, 3);
    TBOX_TEST_ASSERT(!tbox_raster_write_png(NULL, &pixel, 1, 1));
    TBOX_TEST_ASSERT(!tbox_raster_write_png("tbox_test_raster_write_png_invalid.png", NULL, 1, 1));
    TBOX_TEST_ASSERT(!tbox_raster_write_png("tbox_test_raster_write_png_invalid.png", &pixel, 0, 1));
    TBOX_TEST_ASSERT(!tbox_raster_write_png("tbox_test_raster_write_png_invalid.png", &pixel, 1, -1));

    *failures_ptr = failures;
}

static void tbox_test_raster_text_run_basic(int *failures_ptr, const void *font_data, size_t font_size) {
    int failures = *failures_ptr;

    tbox_font_face *face = tbox_font_face_load(font_data, font_size, 16.0);
    TBOX_TEST_ASSERT(face != NULL);

    if (face != NULL) {
        const int32_t width = 120, height = 60;
        uint32_t background  = 0xFFFFFFFFu; /* opaque white */
        uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
        TBOX_TEST_ASSERT(pixels != NULL);

        if (pixels != NULL) {
            tbox_string_view text = tbox_test_raster_view_from_cstr("Hi!");
            tbox_css_rgba black    = { 0, 0, 0, 255 };
            tbox_rect origin       = { 5.0, 5.0, 0.0, 0.0 };

            tbox_raster_text_run(pixels, width, height, origin, text, face, black);

            double text_width  = tbox_font_measure_text(face, text);
            double line_height = tbox_font_face_line_height(face);
            const double pad   = 6.0;

            int32_t span_x0 = (int32_t)(origin.x - pad);
            int32_t span_x1 = (int32_t)(origin.x + text_width + pad);
            int32_t span_y0 = (int32_t)(origin.y - pad);
            int32_t span_y1 = (int32_t)(origin.y + line_height + pad);

            if (span_x0 < 0) span_x0 = 0;
            if (span_y0 < 0) span_y0 = 0;
            if (span_x1 > width) span_x1 = width;
            if (span_y1 > height) span_y1 = height;

            bool found_inside  = false;
            bool found_outside = false;

            for (int32_t y = 0; y < height; y++) {
                for (int32_t x = 0; x < width; x++) {
                    uint32_t pixel = pixels[(size_t)y * (size_t)width + (size_t)x];
                    bool inside_span = x >= span_x0 && x < span_x1 && y >= span_y0 && y < span_y1;
                    if (pixel != background) {
                        if (inside_span) {
                            found_inside = true;
                        } else {
                            found_outside = true;
                        }
                    }
                }
            }

            TBOX_TEST_ASSERT_MSG(found_inside, "expected some painted pixel within the text's expected span");
            TBOX_TEST_ASSERT_MSG(!found_outside, "expected no painted pixel outside the padded text span");

            free(pixels);
        }

        tbox_font_face_destroy(face);
    }

    *failures_ptr = failures;
}

static void tbox_test_raster_display_list_matches_direct_calls(int *failures_ptr, const void *font_data, size_t font_size) {
    int failures = *failures_ptr;

    tbox_font_face *face = tbox_font_face_load(font_data, font_size, 16.0);
    TBOX_TEST_ASSERT(face != NULL);

    if (face != NULL) {
        const int32_t width = 60, height = 40;
        tbox_string_view text = tbox_test_raster_view_from_cstr("Ab");
        tbox_css_rgba bg_color = { 240, 240, 240, 255 };
        tbox_css_rgba fg_color = { 0, 0, 0, 255 };

        tbox_paint_op ops[2] = { 0 };
        ops[0].kind  = TBOX_PAINT_FILL_RECT;
        ops[0].rect  = (tbox_rect){ 0, 0, width, height };
        ops[0].color = bg_color;
        ops[0].text  = tbox_string_view_make(NULL, 0);
        ops[0].face  = NULL;

        ops[1].kind  = TBOX_PAINT_TEXT_RUN;
        ops[1].rect  = (tbox_rect){ 3, 3, 0, 0 };
        ops[1].color = fg_color;
        ops[1].text  = text;
        ops[1].face  = face;

        tbox_display_list list = { ops, 2 };

        uint32_t *via_list = tbox_test_raster_make_buffer(width, height, 0);
        uint32_t *via_direct = tbox_test_raster_make_buffer(width, height, 0);
        TBOX_TEST_ASSERT(via_list != NULL && via_direct != NULL);

        if (via_list != NULL && via_direct != NULL) {
            tbox_raster_display_list(via_list, width, height, &list);

            tbox_raster_fill_rect(via_direct, width, height, ops[0].rect, ops[0].color);
            tbox_raster_text_run(via_direct, width, height, ops[1].rect, ops[1].text, ops[1].face, ops[1].color);

            TBOX_TEST_ASSERT(memcmp(via_list, via_direct, sizeof(uint32_t) * (size_t)width * (size_t)height) == 0);
        }

        free(via_list);
        free(via_direct);
        tbox_font_face_destroy(face);
    }

    *failures_ptr = failures;
}

/* Stroke order, hollow interiors, shaping equivalence and clipping. */
static void tbox_test_raster_text_stroke(int *failures_ptr, const void *font_data, size_t font_size) {
    int failures = *failures_ptr;
    tbox_font_face *face = tbox_font_face_load(font_data, font_size, 48.0);
    TBOX_TEST_ASSERT(face != NULL);
    if (face == NULL) { *failures_ptr = failures; return; }
    enum { WIDTH = 180, HEIGHT = 100, PIXELS = WIDTH * HEIGHT };
    uint32_t normal[PIXELS], first[PIXELS], hollow[PIXELS], fill[PIXELS];
    for (size_t i = 0; i < PIXELS; i++) normal[i] = first[i] = hollow[i] = fill[i] = 0xFFFFFFFFu;
    tbox_paint_op op = {0};
    op.kind = TBOX_PAINT_TEXT_RUN;
    op.rect = (tbox_rect){ 25, 10, 95, 60 };
    op.face = face;
    op.text = tbox_test_raster_view_from_cstr("HO");
    op.color = (tbox_css_rgba){ 255, 255, 0, 255 };
    op.text_stroke_color = (tbox_css_rgba){ 204, 0, 0, 255 };
    op.text_stroke_width = 3.0;
    tbox_display_list list = { &op, 1 };
    tbox_raster_display_list(normal, WIDTH, HEIGHT, &list);
    op.text_stroke_first = true;
    tbox_raster_display_list(first, WIDTH, HEIGHT, &list);
    TBOX_TEST_ASSERT(memcmp(normal, first, sizeof(first)) != 0);
    size_t normal_yellow = 0, first_yellow = 0;
    for (size_t i = 0; i < PIXELS; i++) {
        normal_yellow += normal[i] == 0xFFFFFF00u;
        first_yellow += first[i] == 0xFFFFFF00u;
    }
    TBOX_TEST_ASSERT(first_yellow > normal_yellow && normal_yellow > 0);

    op.text_stroke_width = 1.0;
    op.color.a = 0;
    tbox_raster_display_list(hollow, WIDTH, HEIGHT, &list);
    op.color = (tbox_css_rgba){ 204, 0, 0, 255 };
    op.text_stroke_width = 0;
    tbox_raster_display_list(fill, WIDTH, HEIGHT, &list);
    size_t hollow_pixels = 0, fill_pixels = 0, hollow_interiors = 0, outside = 0;
    for (size_t i = 0; i < PIXELS; i++) {
        hollow_pixels += hollow[i] != 0xFFFFFFFFu;
        fill_pixels += fill[i] != 0xFFFFFFFFu;
        hollow_interiors += fill[i] == 0xFFCC0000u && hollow[i] == 0xFFFFFFFFu;
        outside += fill[i] == 0xFFFFFFFFu && hollow[i] != 0xFFFFFFFFu;
    }
    TBOX_TEST_ASSERT(hollow_pixels > 0 && hollow_pixels < fill_pixels && hollow_interiors > 0 && outside > 0);

    /* The positioned glyph path and on-demand shaping paint the same ring. */
    tbox_arena arena = tbox_arena_create(0);
    tbox_glyph *glyphs = NULL;
    size_t count = 0;
    TBOX_TEST_ASSERT(tbox_font_shape(&arena, face, op.text, 0, TBOX_FONT_DIRECTION_AUTO, 0, 0, &glyphs, &count, NULL));
    op.glyphs = glyphs; op.glyph_count = count;
    op.color.a = 0; op.text_stroke_width = 1.0;
    for (size_t i = 0; i < PIXELS; i++) first[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(first, WIDTH, HEIGHT, &list);
    TBOX_TEST_ASSERT(memcmp(first, hollow, sizeof(first)) == 0);
    if (count > 0) {
        tbox_font_glyph_bitmap plain = tbox_font_rasterize_glyph_id(face, glyphs[0].id);
        double advance = plain.advance;
        tbox_font_glyph_bitmap stroke = tbox_font_rasterize_glyph_stroke(face, glyphs[0].id, 3.0);
        TBOX_TEST_ASSERT(stroke.alpha != NULL && stroke.advance == advance && stroke.width > plain.width);
        TBOX_TEST_ASSERT(tbox_font_rasterize_glyph_stroke(face, glyphs[0].id, 0).alpha == NULL);
        TBOX_TEST_ASSERT(tbox_font_rasterize_glyph_stroke(face, glyphs[0].id, NAN).alpha == NULL);
    }

    op.text_stroke_width = 8.0;
    op.has_clip = true; op.clip = (tbox_rect){ 35, 15, 25, 35 };
    for (size_t i = 0; i < PIXELS; i++) first[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(first, WIDTH, HEIGHT, &list);
    size_t clipped_pixels = 0, leaked_pixels = 0;
    for (int y = 0; y < HEIGHT; y++) for (int x = 0; x < WIDTH; x++) {
        if (first[y * WIDTH + x] != 0xFFFFFFFFu) {
            clipped_pixels++;
            if (x < 35 || x >= 60 || y < 15 || y >= 50) leaked_pixels++;
        }
    }
    TBOX_TEST_ASSERT(clipped_pixels > 0 && leaked_pixels == 0);
    tbox_arena_destroy(&arena);
    tbox_font_face_destroy(face);
    *failures_ptr = failures;
}

/* A TEXT_RUN paints its glyphs as given (docs/08-layout-e-pintura.md,
 * "Texto como glifos posicionados"): shaped glyphs paint exactly like the
 * text-only fallback, moving a glyph moves its pixels, the op's text is
 * not re-read when glyphs are present, and the damage tracker sees a
 * glyph that moved with the same text. */
static void tbox_test_raster_glyph_runs(int *failures_ptr, const void *font_data, size_t font_size) {
    int failures         = *failures_ptr;
    tbox_font_face *face = tbox_font_face_load(font_data, font_size, 16.0);
    TBOX_TEST_ASSERT(face != NULL);
    if (face != NULL) {
        const int32_t width = 80, height = 30;
        size_t bytes        = sizeof(uint32_t) * (size_t)width * (size_t)height;
        tbox_arena arena    = tbox_arena_create(0);
        tbox_string_view text = tbox_test_raster_view_from_cstr("Ab\xc3\xa9");
        tbox_glyph *glyphs;
        size_t count;
        double shaped_width;
        TBOX_TEST_ASSERT(tbox_font_shape(&arena, face, text, 0.5, TBOX_FONT_DIRECTION_AUTO, 0.0, 0, &glyphs, &count, &shaped_width));
        TBOX_TEST_ASSERT(count == 3 && glyphs[0].cluster == 0 && glyphs[1].cluster == 1 && glyphs[2].cluster == 2);
        TBOX_TEST_ASSERT(shaped_width == tbox_font_measure_text_spaced(face, text, 0.5));
        TBOX_TEST_ASSERT(count == 3 && glyphs[2].x + glyphs[2].advance == shaped_width);

        tbox_paint_op op         = { 0 };
        op.kind                  = TBOX_PAINT_TEXT_RUN;
        op.rect                  = (tbox_rect){ 4, 4, 60, 20 };
        op.color                 = (tbox_css_rgba){ 0, 0, 0, 255 };
        op.text                  = text;
        op.face                  = face;
        op.letter_spacing        = 0.5;
        tbox_display_list list   = { &op, 1 };
        uint32_t *fallback       = tbox_test_raster_make_buffer(width, height, 0xFFFFFFFFu);
        uint32_t *shaped         = tbox_test_raster_make_buffer(width, height, 0xFFFFFFFFu);
        uint32_t *moved          = tbox_test_raster_make_buffer(width, height, 0xFFFFFFFFu);
        uint32_t *other_text     = tbox_test_raster_make_buffer(width, height, 0xFFFFFFFFu);
        TBOX_TEST_ASSERT(fallback != NULL && shaped != NULL && moved != NULL && other_text != NULL);
        if (fallback != NULL && shaped != NULL && moved != NULL && other_text != NULL && count == 3) {
            tbox_raster_display_list(fallback, width, height, &list);
            op.glyphs      = glyphs;
            op.glyph_count = count;
            tbox_raster_display_list(shaped, width, height, &list);
            TBOX_TEST_ASSERT(memcmp(fallback, shaped, bytes) == 0);

            op.text = tbox_test_raster_view_from_cstr("zzz");
            tbox_raster_display_list(other_text, width, height, &list);
            TBOX_TEST_ASSERT(memcmp(other_text, shaped, bytes) == 0);
            op.text = text;

            tbox_damage_tracker *tracker = tbox_damage_tracker_create();
            TBOX_TEST_ASSERT(tracker != NULL);
            tbox_damage_tracker_update(tracker, &list, width, height);
            tbox_glyph shifted[3] = { glyphs[0], glyphs[1], glyphs[2] };
            shifted[1].x += 12.0;
            op.glyphs = shifted;
            tbox_raster_display_list(moved, width, height, &list);
            TBOX_TEST_ASSERT(memcmp(moved, shaped, bytes) != 0);
            tbox_damage damage = tbox_damage_tracker_update(tracker, &list, width, height);
            TBOX_TEST_ASSERT(damage.full || damage.count > 0);
            damage = tbox_damage_tracker_update(tracker, &list, width, height);
            TBOX_TEST_ASSERT(!damage.full && damage.count == 0);
            tbox_damage_tracker_destroy(tracker);
        }
        free(fallback);
        free(shaped);
        free(moved);
        free(other_text);
        tbox_arena_destroy(&arena);
        tbox_font_face_destroy(face);
    }
    *failures_ptr = failures;
}

/* NOVO (image support): tbox_raster_image, 1:1 -- a 2x2 opaque RGBA source
 * painted into a matching 2x2 dest_rect must copy each source pixel
 * exactly, with no scaling/blending involved (full alpha). */
static void tbox_test_raster_image_basic(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 10, height = 10;
    uint32_t background = tbox_test_raster_xrgb(200, 200, 200);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        /* 2x2 RGBA8, row-major: top-left red, top-right green, bottom-left
         * blue, bottom-right opaque black. */
        unsigned char source_pixels[2 * 2 * 4] = {
            255, 0, 0, 255,   0, 255, 0, 255,
            0, 0, 255, 255,   0, 0, 0, 255,
        };
        tbox_image image = { 2, 2, source_pixels };

        tbox_rect dest_rect = { 3, 3, 2, 2 };
        tbox_raster_image(pixels, width, height, dest_rect, &image);

        TBOX_TEST_ASSERT_MSG(pixels[3 * (size_t)width + 3] == tbox_test_raster_xrgb(255, 0, 0), "top-left source pixel must land at dest_rect's top-left");
        TBOX_TEST_ASSERT_MSG(pixels[3 * (size_t)width + 4] == tbox_test_raster_xrgb(0, 255, 0), "top-right source pixel must land at dest_rect's top-right");
        TBOX_TEST_ASSERT_MSG(pixels[4 * (size_t)width + 3] == tbox_test_raster_xrgb(0, 0, 255), "bottom-left source pixel must land at dest_rect's bottom-left");
        TBOX_TEST_ASSERT_MSG(pixels[4 * (size_t)width + 4] == tbox_test_raster_xrgb(0, 0, 0), "bottom-right source pixel must land at dest_rect's bottom-right");

        /* Strictly outside dest_rect: untouched. */
        TBOX_TEST_ASSERT(pixels[0] == background);
        TBOX_TEST_ASSERT(pixels[9 * (size_t)width + 9] == background);

        free(pixels);
    }

    *failures_ptr = failures;
}

/* Upscaling: the SAME 2x2 source painted into a 4x4 dest_rect goes through
 * stb_image_resize2's real (Mitchell/cubic, sRGB-aware) resampling, not a
 * flat nearest-neighbor block per source pixel -- the interior blends
 * between neighboring source colors. What's still exactly predictable
 * (edge-clamped resampling anchors here) is each of the FOUR CORNER pixels
 * of the destination, which must stay close to their one nearest source
 * pixel's color -- proving both that real scaling happened (dest is 4x4,
 * not silently left at 2x2 or some other size) and that source-to-dest
 * orientation/mapping is correct (top-left dest corner is red, not e.g.
 * bottom-right's black). */
static void tbox_test_raster_image_scaling(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 10, height = 10;
    uint32_t *pixels = tbox_test_raster_make_buffer(width, height, tbox_test_raster_xrgb(0, 0, 0));
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        unsigned char source_pixels[2 * 2 * 4] = {
            255, 0, 0, 255,   0, 255, 0, 255,
            0, 0, 255, 255,   0, 0, 0, 255,
        };
        tbox_image image = { 2, 2, source_pixels };

        tbox_rect dest_rect = { 0, 0, 4, 4 };
        tbox_raster_image(pixels, width, height, dest_rect, &image);

        const int tolerance = 30;
        uint32_t top_left     = pixels[0 * (size_t)width + 0];
        uint32_t top_right    = pixels[0 * (size_t)width + 3];
        uint32_t bottom_left  = pixels[3 * (size_t)width + 0];
        uint32_t bottom_right = pixels[3 * (size_t)width + 3];

        TBOX_TEST_ASSERT_MSG(abs((int)((top_left >> 16) & 0xFF) - 255) <= tolerance && abs((int)((top_left >> 8) & 0xFF) - 0) <= tolerance && abs((int)(top_left & 0xFF) - 0) <= tolerance, "top-left dest corner must stay close to red, the nearest source pixel");
        TBOX_TEST_ASSERT_MSG(abs((int)((top_right >> 16) & 0xFF) - 0) <= tolerance && abs((int)((top_right >> 8) & 0xFF) - 255) <= tolerance && abs((int)(top_right & 0xFF) - 0) <= tolerance, "top-right dest corner must stay close to green, the nearest source pixel");
        TBOX_TEST_ASSERT_MSG(abs((int)((bottom_left >> 16) & 0xFF) - 0) <= tolerance && abs((int)((bottom_left >> 8) & 0xFF) - 0) <= tolerance && abs((int)(bottom_left & 0xFF) - 255) <= tolerance, "bottom-left dest corner must stay close to blue, the nearest source pixel");
        TBOX_TEST_ASSERT_MSG(abs((int)((bottom_right >> 16) & 0xFF) - 0) <= tolerance && abs((int)((bottom_right >> 8) & 0xFF) - 0) <= tolerance && abs((int)(bottom_right & 0xFF) - 0) <= tolerance, "bottom-right dest corner must stay close to black, the nearest source pixel");

        /* Untouched outside the 4x4 dest_rect. */
        TBOX_TEST_ASSERT(pixels[9 * (size_t)width + 9] == tbox_test_raster_xrgb(0, 0, 0));

        free(pixels);
    }

    *failures_ptr = failures;
}

/* Pixelated enlargement maps each destination block to exactly one source
 * pixel, while preserving image op clipping and opacity. */
static void tbox_test_raster_image_pixelated(int *failures_ptr) {
    int failures = *failures_ptr;
    unsigned char source_pixels[2 * 2 * 4] = {
        255, 0, 0, 255,   0, 255, 0, 255,
        0, 0, 255, 255,   255, 255, 0, 255,
    };
    tbox_image source = { 2, 2, source_pixels };
    tbox_paint_op op = { 0 };
    op.kind = TBOX_PAINT_IMAGE;
    op.rect = (tbox_rect){ 0, 0, 4, 4 };
    op.image = &source;
    op.image_pixelated = true;
    op.color.a = 255;
    tbox_display_list list = { &op, 1 };
    uint32_t pixels[4 * 4] = { 0 };
    tbox_raster_display_list(pixels, 4, 4, &list);
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            uint32_t expected = y < 2 ? (x < 2 ? tbox_test_raster_xrgb(255, 0, 0) : tbox_test_raster_xrgb(0, 255, 0)) :
                                        (x < 2 ? tbox_test_raster_xrgb(0, 0, 255) : tbox_test_raster_xrgb(255, 255, 0));
            TBOX_TEST_ASSERT(pixels[y * 4 + x] == expected);
        }
    }
    op.has_clip = true;
    op.clip = (tbox_rect){ 2, 0, 2, 4 };
    memset(pixels, 0, sizeof(pixels));
    tbox_raster_display_list(pixels, 4, 4, &list);
    TBOX_TEST_ASSERT(pixels[0] == 0 && pixels[2] == tbox_test_raster_xrgb(0, 255, 0));
    *failures_ptr = failures;
}

/* A source rect paints only that part of the image (a border-image
 * slice), scaled into the destination. */
static void tbox_test_raster_image_source_rect(int *failures_ptr) {
    int failures = *failures_ptr;
    unsigned char source_pixels[4 * 1 * 4] = {
        255, 0, 0, 255,   0, 255, 0, 255,   0, 0, 255, 255,   255, 255, 0, 255,
    };
    tbox_image source = { 4, 1, source_pixels };
    tbox_paint_op op = { 0 };
    op.kind = TBOX_PAINT_IMAGE;
    op.rect = (tbox_rect){ 0, 0, 4, 1 };
    op.image = &source;
    op.image_pixelated = true;
    op.has_source_rect = true;
    op.source_rect = (tbox_rect){ 1, 0, 2, 1 };
    op.color.a = 255;
    tbox_display_list list = { &op, 1 };
    uint32_t pixels[4] = { 0 };
    tbox_raster_display_list(pixels, 4, 1, &list);
    TBOX_TEST_ASSERT(pixels[0] == tbox_test_raster_xrgb(0, 255, 0) && pixels[1] == tbox_test_raster_xrgb(0, 255, 0));
    TBOX_TEST_ASSERT(pixels[2] == tbox_test_raster_xrgb(0, 0, 255) && pixels[3] == tbox_test_raster_xrgb(0, 0, 255));
    /* same size: copied as is */
    op.rect = (tbox_rect){ 1, 0, 2, 1 };
    op.image_pixelated = false;
    memset(pixels, 0, sizeof(pixels));
    tbox_raster_display_list(pixels, 4, 1, &list);
    TBOX_TEST_ASSERT(pixels[0] == 0 && pixels[1] == tbox_test_raster_xrgb(0, 255, 0) && pixels[2] == tbox_test_raster_xrgb(0, 0, 255) && pixels[3] == 0);
    *failures_ptr = failures;
}

/* Alpha compositing: a fully-transparent source pixel must leave the
 * destination untouched (same "alpha == 0 is a no-op" contract
 * tbox_raster_fill_rect already has), and a half-transparent one must blend
 * with the "over" formula rather than overwrite. */
static void tbox_test_raster_image_alpha_blend(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 4, height = 1;
    uint32_t background = tbox_test_raster_xrgb(100, 100, 100);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        /* 2x1: fully transparent red, then half-alpha (128) opaque-red-ish
         * source over the same grey background. */
        unsigned char source_pixels[2 * 1 * 4] = {
            255, 0, 0, 0,
            255, 0, 0, 128,
        };
        tbox_image image = { 2, 1, source_pixels };

        tbox_rect dest_rect = { 0, 0, 2, 1 };
        tbox_raster_image(pixels, width, height, dest_rect, &image);

        TBOX_TEST_ASSERT_MSG(pixels[0] == background, "alpha == 0 source pixel must leave the destination untouched");

        unsigned char blended_r = (unsigned char)(255.0 * (128.0 / 255.0) + 100.0 * (1.0 - 128.0 / 255.0) + 0.5);
        unsigned char blended_g = (unsigned char)(0.0 * (128.0 / 255.0) + 100.0 * (1.0 - 128.0 / 255.0) + 0.5);
        uint32_t expected       = tbox_test_raster_xrgb(blended_r, blended_g, blended_g);
        TBOX_TEST_ASSERT_MSG(pixels[1] == expected, "half-alpha source pixel must alpha-blend over the destination, not overwrite it");

        free(pixels);
    }

    *failures_ptr = failures;
}

/* A dest_rect partially/fully outside the buffer's bounds must clip cleanly
 * (no crash, no out-of-bounds write) -- same expectation tbox_raster_fill_rect
 * already has (tbox_test_raster_fill_rect_out_of_bounds above). */
static void tbox_test_raster_image_out_of_bounds(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 5, height = 5;
    uint32_t background = tbox_test_raster_xrgb(1, 2, 3);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        unsigned char source_pixels[1 * 1 * 4] = { 255, 255, 255, 255 };
        tbox_image image                       = { 1, 1, source_pixels };

        /* Entirely outside (past the right/bottom edge) -- must be a no-op,
         * not a crash. */
        tbox_rect far_rect = { 100, 100, 10, 10 };
        tbox_raster_image(pixels, width, height, far_rect, &image);
        TBOX_TEST_ASSERT(pixels[0] == background);

        /* Straddles the top-left corner -- only the visible portion paints. */
        tbox_rect corner_rect = { -1, -1, 3, 3 };
        tbox_raster_image(pixels, width, height, corner_rect, &image);
        TBOX_TEST_ASSERT_MSG(pixels[1 * (size_t)width + 1] == tbox_test_raster_xrgb(255, 255, 255), "the visible portion of a straddling dest_rect must still paint");

        free(pixels);
    }

    *failures_ptr = failures;
}

/* NULL image, non-positive buffer dims, and non-positive dest_rect
 * width/height are all no-ops -- same "tolerate bad input silently"
 * contract every other tbox_raster_* function already has. */
static void tbox_test_raster_image_invalid_args(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 4, height = 4;
    uint32_t background = tbox_test_raster_xrgb(9, 9, 9);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        unsigned char source_pixels[1 * 1 * 4] = { 255, 255, 255, 255 };
        tbox_image image                       = { 1, 1, source_pixels };
        tbox_rect rect                         = { 0, 0, 4, 4 };

        tbox_raster_image(pixels, width, height, rect, NULL);
        tbox_raster_image(NULL, width, height, rect, &image);
        tbox_raster_image(pixels, 0, height, rect, &image);
        tbox_raster_image(pixels, width, 0, rect, &image);
        tbox_raster_image(pixels, width, height, (tbox_rect){ 0, 0, 0, 4 }, &image);
        tbox_raster_image(pixels, width, height, (tbox_rect){ 0, 0, 4, 0 }, &image);

        TBOX_TEST_ASSERT_MSG(pixels[0] == background, "every invalid-argument call above must be a no-op");

        free(pixels);
    }

    *failures_ptr = failures;
}

/* NOVO (visual fidelity): tbox_raster_fill_rounded_rect -- corners are
 * actually cut (a pixel deep in a corner's RADIUSxRADIUS square, outside
 * its circle, stays untouched), while the "cross" region (center, straight
 * edges away from any corner) paints exactly like a plain rect fill. */
static void tbox_test_raster_rounded_rect_corners(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 20, height = 20;
    uint32_t background = tbox_test_raster_xrgb(0, 0, 0);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba white = { 255, 255, 255, 255 };
        tbox_rect rect       = { 0, 0, 20, 20 };
        tbox_raster_fill_rounded_rect(pixels, width, height, rect, 5.0, white);

        uint32_t painted = tbox_test_raster_xrgb(255, 255, 255);

        /* The extreme corner pixel is well outside the radius-5 circle
         * (inset (5,5) from that corner) -- must stay background. */
        TBOX_TEST_ASSERT_MSG(pixels[0 * (size_t)width + 0] == background, "the extreme top-left corner pixel must be cut by the radius");

        /* The dead center of the rect is always inside (the "cross"
         * region), far from every corner. */
        TBOX_TEST_ASSERT_MSG(pixels[10 * (size_t)width + 10] == painted, "the center must always be painted");

        /* The middle of the top edge (away from both top corners) is in
         * neither corner's x-band, so it must paint flat, same as a plain
         * rect fill would. */
        TBOX_TEST_ASSERT_MSG(pixels[0 * (size_t)width + 10] == painted, "the middle of a straight edge must paint flat, same as tbox_raster_fill_rect");

        /* A pixel exactly at the inset circle's own center (5,5) is
         * trivially inside that circle (distance 0) -- must paint. */
        TBOX_TEST_ASSERT_MSG(pixels[5 * (size_t)width + 5] == painted, "the corner circle's own center must be painted");

        free(pixels);
    }

    *failures_ptr = failures;
}

/* radius <= 0.0 (after clamping) must produce BYTE-IDENTICAL output to
 * tbox_raster_fill_rect -- the documented degenerate case. */
static void tbox_test_raster_rounded_rect_zero_radius_matches_fill_rect(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 12, height = 12;
    uint32_t *via_rounded = tbox_test_raster_make_buffer(width, height, tbox_test_raster_xrgb(9, 9, 9));
    uint32_t *via_plain   = tbox_test_raster_make_buffer(width, height, tbox_test_raster_xrgb(9, 9, 9));
    TBOX_TEST_ASSERT(via_rounded != NULL && via_plain != NULL);

    if (via_rounded != NULL && via_plain != NULL) {
        tbox_css_rgba color = { 1, 2, 3, 200 };
        tbox_rect rect       = { 2, 2, 8, 8 };

        tbox_raster_fill_rounded_rect(via_rounded, width, height, rect, 0.0, color);
        tbox_raster_fill_rect(via_plain, width, height, rect, color);

        TBOX_TEST_ASSERT(memcmp(via_rounded, via_plain, sizeof(uint32_t) * (size_t)width * (size_t)height) == 0);

        free(via_rounded);
        free(via_plain);
    }

    *failures_ptr = failures;
}

/* A radius larger than half the smaller rect dimension must clamp (a
 * "stadium"/circle shape, never a broken self-intersecting one) -- checked
 * by confirming a corner pixel that a NAIVE (unclamped) radius would still
 * consider "inside a straight cross region" is correctly cut once the
 * radius is clamped down to fit. */
static void tbox_test_raster_rounded_rect_radius_clamped(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 40, height = 40;
    uint32_t background = tbox_test_raster_xrgb(0, 0, 0);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba white = { 255, 255, 255, 255 };
        /* rect is 20x10 -- max_radius clamps to min(20,10)/2 = 5, even
         * though 1000.0 was requested. */
        tbox_rect rect = { 0, 0, 20, 10 };
        tbox_raster_fill_rounded_rect(pixels, width, height, rect, 1000.0, white);

        uint32_t painted = tbox_test_raster_xrgb(255, 255, 255);

        /* Vertical center of the short (height=10) edge: with the radius
         * correctly clamped to 5 (== half the height), EVERY point along
         * x is within the corners' y-band, so this becomes a full
         * capsule/stadium shape -- the middle of the left edge (x=0,y=5)
         * sits exactly on the inset circle's own vertical center, always
         * inside. */
        TBOX_TEST_ASSERT_MSG(pixels[5 * (size_t)width + 0] == painted, "clamped radius must still paint the short edge's own vertical center");

        /* The far corners stay cut, exactly like the unclamped case. */
        TBOX_TEST_ASSERT_MSG(pixels[0 * (size_t)width + 0] == background, "the extreme corner must still be cut after clamping");

        free(pixels);
    }

    *failures_ptr = failures;
}

/* A rect straddling the buffer's bounds must clip cleanly -- no crash, no
 * out-of-bounds write, same expectation every other tbox_raster_* function
 * already has. */
static void tbox_test_raster_rounded_rect_out_of_bounds(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 10, height = 10;
    uint32_t background = tbox_test_raster_xrgb(3, 3, 3);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba white = { 255, 255, 255, 255 };
        tbox_rect far_rect   = { 1000, 1000, 20, 20 };
        tbox_raster_fill_rounded_rect(pixels, width, height, far_rect, 4.0, white);
        TBOX_TEST_ASSERT(pixels[0] == background);

        tbox_rect straddling = { -5, -5, 15, 15 };
        tbox_raster_fill_rounded_rect(pixels, width, height, straddling, 3.0, white);
        TBOX_TEST_ASSERT_MSG(pixels[8 * (size_t)width + 8] == tbox_test_raster_xrgb(255, 255, 255), "the visible portion of a straddling rect must still paint (deep in the cross region, away from the clipped corner)");

        free(pixels);
    }

    *failures_ptr = failures;
}

/* NULL pixels, non-positive buffer dims, non-positive rect.width/height,
 * and color.a == 0 are all no-ops -- same "tolerate bad input silently"
 * contract every other tbox_raster_* function already has. */
static void tbox_test_raster_rounded_rect_invalid_args(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 8, height = 8;
    uint32_t background = tbox_test_raster_xrgb(5, 5, 5);
    uint32_t *pixels     = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);

    if (pixels != NULL) {
        tbox_css_rgba white           = { 255, 255, 255, 255 };
        tbox_css_rgba transparent     = { 255, 255, 255, 0 };
        tbox_rect rect                 = { 0, 0, 8, 8 };

        tbox_raster_fill_rounded_rect(NULL, width, height, rect, 2.0, white);
        tbox_raster_fill_rounded_rect(pixels, 0, height, rect, 2.0, white);
        tbox_raster_fill_rounded_rect(pixels, width, 0, rect, 2.0, white);
        tbox_raster_fill_rounded_rect(pixels, width, height, (tbox_rect){ 0, 0, 0, 8 }, 2.0, white);
        tbox_raster_fill_rounded_rect(pixels, width, height, (tbox_rect){ 0, 0, 8, 0 }, 2.0, white);
        tbox_raster_fill_rounded_rect(pixels, width, height, rect, 2.0, transparent);

        TBOX_TEST_ASSERT_MSG(pixels[0] == background, "every invalid-argument call above must be a no-op");

        free(pixels);
    }

    *failures_ptr = failures;
}

static void tbox_test_raster_individual_corners(int *failures_ptr) {
    int failures = *failures_ptr;
    const int32_t width = 20, height = 20;
    uint32_t background = tbox_test_raster_xrgb(0, 0, 0);
    uint32_t painted = tbox_test_raster_xrgb(255, 255, 255);
    uint32_t *pixels = tbox_test_raster_make_buffer(width, height, background);
    TBOX_TEST_ASSERT(pixels != NULL);
    if (pixels != NULL) {
        tbox_paint_op op = {0};
        op.kind = TBOX_PAINT_FILL_RECT;
        op.rect = (tbox_rect){0, 0, 20, 20};
        op.color = (tbox_css_rgba){255, 255, 255, 255};
        op.corner_radii[0] = 8.0;
        tbox_display_list list = {&op, 1};
        tbox_raster_display_list(pixels, width, height, &list);
        TBOX_TEST_ASSERT(pixels[0] == background);
        TBOX_TEST_ASSERT(pixels[19] == painted);
        TBOX_TEST_ASSERT(pixels[19 * (size_t)width] == painted);
        TBOX_TEST_ASSERT(pixels[19 * (size_t)width + 19] == painted);
        TBOX_TEST_ASSERT(pixels[8 * (size_t)width + 8] == painted);
        free(pixels);
    }
    *failures_ptr = failures;
}

static void tbox_test_raster_wavy_line(int *failures_ptr) {
    int failures = *failures_ptr;
    uint32_t pixels[8 * 8];
    for (size_t i = 0; i < 8u * 8u; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_paint_op op = {0};
    op.kind = TBOX_PAINT_WAVY_LINE;
    op.rect = (tbox_rect){0, 1, 8, 1};
    op.color = (tbox_css_rgba){255, 0, 0, 255};
    tbox_display_list list = {&op, 1};
    tbox_raster_display_list(pixels, 8, 8, &list);
    TBOX_TEST_ASSERT(pixels[1 * 8 + 0] == 0xFFFF0000u);
    TBOX_TEST_ASSERT(pixels[2 * 8 + 2] == 0xFFFF0000u);
    TBOX_TEST_ASSERT(pixels[1 * 8 + 2] == 0xFFFFFFFFu);
    *failures_ptr = failures;
}

/* Linear and radial gradients: stop colors at the ends, interpolation in
 * between, repeating stops, and an elliptical rounded clip. */
static void tbox_test_raster_gradient(int *failures_ptr) {
    int failures = *failures_ptr;
    uint32_t pixels[20 * 10];
    for (size_t i = 0; i < 20u * 10u; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_style_gradient gradient = { 0 };
    gradient.kind                = TBOX_STYLE_GRADIENT_LINEAR;
    gradient.angle               = 90.0; /* to right */
    gradient.stop_count          = 2;
    gradient.stops[0]            = (tbox_style_gradient_stop){ { 255, 0, 0, 255 }, { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 } };
    gradient.stops[1]            = (tbox_style_gradient_stop){ { 0, 0, 255, 255 }, { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 } };
    tbox_paint_op op             = { 0 };
    op.kind                      = TBOX_PAINT_GRADIENT;
    op.rect                      = (tbox_rect){ 0, 0, 20, 10 };
    op.color                     = (tbox_css_rgba){ 0, 0, 0, 255 };
    op.gradient                  = &gradient;
    tbox_display_list list       = { &op, 1 };
    tbox_raster_display_list(pixels, 20, 10, &list);
    uint32_t left = pixels[5 * 20 + 0], right = pixels[5 * 20 + 19], middle = pixels[5 * 20 + 10];
    TBOX_TEST_ASSERT(((left >> 16) & 0xFFu) > 230 && (left & 0xFFu) < 25);
    TBOX_TEST_ASSERT((right & 0xFFu) > 230 && ((right >> 16) & 0xFFu) < 25);
    TBOX_TEST_ASSERT(((middle >> 16) & 0xFFu) > 100 && ((middle >> 16) & 0xFFu) < 155 && (middle & 0xFFu) > 100 && (middle & 0xFFu) < 155);

    /* Repeating: 0-5px red, 5-10px blue, every 10px. */
    gradient.repeating = true;
    gradient.stop_count = 4;
    gradient.stops[0]   = (tbox_style_gradient_stop){ { 255, 0, 0, 255 }, { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 } };
    gradient.stops[1]   = (tbox_style_gradient_stop){ { 255, 0, 0, 255 }, { TBOX_STYLE_LENGTH_PX, 5.0, 0.0, 0, 0.0, 0.0 } };
    gradient.stops[2]   = (tbox_style_gradient_stop){ { 0, 0, 255, 255 }, { TBOX_STYLE_LENGTH_PX, 5.0, 0.0, 0, 0.0, 0.0 } };
    gradient.stops[3]   = (tbox_style_gradient_stop){ { 0, 0, 255, 255 }, { TBOX_STYLE_LENGTH_PX, 10.0, 0.0, 0, 0.0, 0.0 } };
    tbox_raster_display_list(pixels, 20, 10, &list);
    TBOX_TEST_ASSERT(pixels[2 * 20 + 2] == 0xFFFF0000u && pixels[2 * 20 + 12] == 0xFFFF0000u);
    TBOX_TEST_ASSERT(pixels[2 * 20 + 7] == 0xFF0000FFu && pixels[2 * 20 + 17] == 0xFF0000FFu);

    /* Radial: center color in the middle, last stop at the corners. */
    for (size_t i = 0; i < 20u * 10u; i++) pixels[i] = 0xFFFFFFFFu;
    gradient            = (tbox_style_gradient){ 0 };
    gradient.kind       = TBOX_STYLE_GRADIENT_RADIAL;
    gradient.center[0]  = gradient.center[1] = (tbox_style_length){ TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 };
    gradient.stop_count = 2;
    gradient.stops[0]   = (tbox_style_gradient_stop){ { 0, 255, 0, 255 }, { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 } };
    gradient.stops[1]   = (tbox_style_gradient_stop){ { 0, 0, 0, 255 }, { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 } };
    tbox_raster_display_list(pixels, 20, 10, &list);
    TBOX_TEST_ASSERT(((pixels[5 * 20 + 10] >> 8) & 0xFFu) > 230);
    TBOX_TEST_ASSERT(((pixels[0] >> 8) & 0xFFu) < 40);

    /* A rounded clip leaves the corner untouched. */
    for (size_t i = 0; i < 20u * 10u; i++) pixels[i] = 0xFFFFFFFFu;
    op.has_rounded_clip = true;
    op.rounded_clip     = op.rect;
    for (size_t i = 0; i < 4; i++) {
        op.rounded_clip_radii[i]   = 8.0;
        op.rounded_clip_radii_y[i] = 4.0;
    }
    tbox_raster_display_list(pixels, 20, 10, &list);
    TBOX_TEST_ASSERT(pixels[0] == 0xFFFFFFFFu && pixels[5 * 20 + 10] != 0xFFFFFFFFu);
    *failures_ptr = failures;
}

/* Elliptical corners: a pixel inside the horizontal radius but outside the
 * ellipse stays clear; large radii regions may overlap (leaf shape). */
static void tbox_test_raster_elliptical_corners(int *failures_ptr) {
    int failures = *failures_ptr;
    uint32_t pixels[40 * 20];
    for (size_t i = 0; i < 40u * 20u; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_paint_op op = { 0 };
    op.kind          = TBOX_PAINT_FILL_RECT;
    op.rect          = (tbox_rect){ 0, 0, 40, 20 };
    op.color         = (tbox_css_rgba){ 255, 0, 0, 255 };
    op.elliptical    = true;
    op.corner_radii[0] = op.corner_radii[2] = 40.0;
    op.corner_radii_y[0] = op.corner_radii_y[2] = 20.0;
    tbox_display_list list = { &op, 1 };
    tbox_raster_display_list(pixels, 40, 20, &list);
    TBOX_TEST_ASSERT(pixels[0] == 0xFFFFFFFFu);              /* top-left corner cut */
    TBOX_TEST_ASSERT(pixels[19 * 40 + 39] == 0xFFFFFFFFu);   /* bottom-right cut too */
    TBOX_TEST_ASSERT(pixels[10 * 40 + 20] == 0xFFFF0000u);   /* the middle is filled */
    TBOX_TEST_ASSERT(pixels[0 * 40 + 39] == 0xFFFF0000u);    /* square top-right corner */
    *failures_ptr = failures;
}


/* ---- partial repaint (tbox_damage_tracker) ---- */

static tbox_paint_op tbox_test_damage_rect_op(double x, double y, double w, double h, tbox_css_rgba color) {
    tbox_paint_op op;
    memset(&op, 0, sizeof(op));
    op.kind  = TBOX_PAINT_FILL_RECT;
    op.rect  = (tbox_rect){ x, y, w, h };
    op.color = color;
    return op;
}

static bool tbox_test_damage_covers(const tbox_damage *damage, tbox_rect r) {
    /* Every pixel of `r` lies in some damage rect. */
    for (int32_t y = (int32_t)r.y; y < (int32_t)(r.y + r.height); y++)
        for (int32_t x = (int32_t)r.x; x < (int32_t)(r.x + r.width); x++) {
            bool inside = false;
            for (size_t i = 0; i < damage->count && !inside; i++) {
                tbox_rect d = damage->rects[i];
                inside      = x >= d.x && x < d.x + d.width && y >= d.y && y < d.y + d.height;
            }
            if (!inside)
                return false;
        }
    return true;
}

static double tbox_test_damage_area(const tbox_damage *damage) {
    double area = 0.0;
    for (size_t i = 0; i < damage->count; i++)
        area += damage->rects[i].width * damage->rects[i].height;
    return area;
}

static void tbox_test_raster_damage_tracker(int *failures_ptr) {
    int failures = *failures_ptr;

    const int32_t width = 200, height = 200;
    tbox_css_rgba red = { 255, 0, 0, 255 }, blue = { 0, 0, 255, 255 }, green = { 0, 128, 0, 255 };
    tbox_damage_tracker *tracker = tbox_damage_tracker_create();
    TBOX_TEST_ASSERT(tracker != NULL);
    if (tracker != NULL) {
        tbox_paint_op ops[3] = {
            tbox_test_damage_rect_op(10, 10, 20, 20, red),
            tbox_test_damage_rect_op(50, 50, 20, 20, blue),
            tbox_test_damage_rect_op(100, 100, 20, 20, green),
        };
        tbox_display_list list = { ops, 3 };

        tbox_damage damage = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(damage.full);

        damage = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(!damage.full && damage.count == 0);

        /* Recolor: exactly that op's bounds. */
        ops[1].color = red;
        damage       = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(!damage.full && damage.count == 1);
        TBOX_TEST_ASSERT(damage.count == 1 && damage.rects[0].x == 50.0 && damage.rects[0].y == 50.0 && damage.rects[0].width == 20.0 && damage.rects[0].height == 20.0);

        /* Move: old and new position. */
        ops[1].rect = (tbox_rect){ 140, 20, 20, 20 };
        damage      = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(!damage.full);
        TBOX_TEST_ASSERT(tbox_test_damage_covers(&damage, (tbox_rect){ 50, 50, 20, 20 }));
        TBOX_TEST_ASSERT(tbox_test_damage_covers(&damage, (tbox_rect){ 140, 20, 20, 20 }));
        TBOX_TEST_ASSERT(tbox_test_damage_area(&damage) == 800.0);

        /* Remove the last op, then add it back. */
        list.count = 2;
        damage     = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(!damage.full && damage.count == 1 && tbox_test_damage_covers(&damage, (tbox_rect){ 100, 100, 20, 20 }));
        list.count = 3;
        damage     = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(!damage.full && damage.count == 1 && tbox_test_damage_covers(&damage, (tbox_rect){ 100, 100, 20, 20 }));

        /* Swapping the paint order of two overlapping ops damages both. */
        ops[1].rect = (tbox_rect){ 15, 15, 20, 20 };
        tbox_damage_tracker_update(tracker, &list, width, height);
        tbox_paint_op swap = ops[0];
        ops[0]             = ops[1];
        // list.items points at ops, so the update below reads it.
        // cppcheck-suppress unreadVariable
        ops[1]             = swap;
        damage             = tbox_damage_tracker_update(tracker, &list, width, height);
        TBOX_TEST_ASSERT(!damage.full && tbox_test_damage_covers(&damage, (tbox_rect){ 10, 10, 25, 25 }));

        /* Invalidation and a size change force a full repaint. */
        tbox_damage_tracker_invalidate(tracker);
        TBOX_TEST_ASSERT(tbox_damage_tracker_update(tracker, &list, width, height).full);
        TBOX_TEST_ASSERT(tbox_damage_tracker_update(tracker, &list, width + 1, height).full);

        /* Changes covering most of the buffer fall back to full. */
        tbox_paint_op big = tbox_test_damage_rect_op(0, 0, 190, 190, red);
        tbox_display_list big_list = { &big, 1 };
        tbox_damage_tracker_update(tracker, &big_list, width, height);
        big.color = blue;
        TBOX_TEST_ASSERT(tbox_damage_tracker_update(tracker, &big_list, width, height).full);

        /* Many scattered changes stay within the rect budget. */
        tbox_paint_op grid[64];
        for (int i = 0; i < 64; i++)
            grid[i] = tbox_test_damage_rect_op((i % 8) * 25.0, (i / 8) * 25.0, 4, 4, red);
        tbox_display_list grid_list = { grid, 64 };
        tbox_damage_tracker_update(tracker, &grid_list, width, height);
        for (int i = 0; i < 64; i++)
            grid[i].color = blue;
        damage = tbox_damage_tracker_update(tracker, &grid_list, width, height);
        TBOX_TEST_ASSERT(damage.full || damage.count <= TBOX_DAMAGE_MAX_RECTS);
        for (int i = 0; i < 64 && !damage.full; i++)
            TBOX_TEST_ASSERT(tbox_test_damage_covers(&damage, grid[i].rect));

        TBOX_TEST_ASSERT(tbox_damage_tracker_update(NULL, &list, width, height).full);
        tbox_damage_tracker_destroy(tracker);
    }

    *failures_ptr = failures;
}

/* Repainting B's damage over a buffer holding A must equal painting B from
 * scratch, pixel for pixel. */
static void tbox_test_damage_expect_equivalent(int *failures_ptr, const tbox_display_list *a, const tbox_display_list *b, int32_t width, int32_t height, const char *label) {
    int failures             = *failures_ptr;
    uint32_t *partial        = tbox_test_raster_make_buffer(width, height, 0xFFFFFFFFu);
    uint32_t *full           = tbox_test_raster_make_buffer(width, height, 0xFFFFFFFFu);
    tbox_damage_tracker *tracker = tbox_damage_tracker_create();
    TBOX_TEST_ASSERT(partial != NULL && full != NULL && tracker != NULL);
    if (partial != NULL && full != NULL && tracker != NULL) {
        tbox_damage first = tbox_damage_tracker_update(tracker, a, width, height);
        tbox_raster_display_list_damaged(partial, width, height, a, &first);
        tbox_damage damage = tbox_damage_tracker_update(tracker, b, width, height);
        TBOX_TEST_ASSERT_MSG(!damage.full, label);
        tbox_raster_display_list_damaged(partial, width, height, b, &damage);
        tbox_raster_display_list(full, width, height, b);
        TBOX_TEST_ASSERT_MSG(memcmp(partial, full, sizeof(uint32_t) * (size_t)width * (size_t)height) == 0, label);
    }
    tbox_damage_tracker_destroy(tracker);
    free(partial);
    free(full);
    *failures_ptr = failures;
}

static void tbox_test_raster_damage_pixel_equivalence(int *failures_ptr, const void *font_data, size_t font_size) {
    int failures = *failures_ptr;

    tbox_font_face *face = tbox_font_face_load(font_data, font_size, 16.0);
    TBOX_TEST_ASSERT(face != NULL);
    if (face != NULL) {
        const int32_t width = 240, height = 160;
        tbox_css_rgba red = { 220, 30, 30, 255 }, blue = { 20, 40, 200, 160 }, black = { 0, 0, 0, 255 };

        unsigned char image_pixels[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 128, 255, 255, 0, 255 };
        tbox_image image = { 2, 2, image_pixels };

        tbox_style_gradient gradient;
        memset(&gradient, 0, sizeof(gradient));
        gradient.kind       = TBOX_STYLE_GRADIENT_LINEAR;
        gradient.angle      = 90.0;
        gradient.stop_count = 2;
        gradient.stops[0]   = (tbox_style_gradient_stop){ { 255, 200, 0, 255 }, { TBOX_STYLE_LENGTH_PERCENT, 0.0, 0.0, 0, 0.0, 0.0 } };
        gradient.stops[1]   = (tbox_style_gradient_stop){ { 0, 120, 255, 255 }, { TBOX_STYLE_LENGTH_PERCENT, 100.0, 0.0, 0, 0.0, 0.0 } };

        enum { COUNT = 7 };
        tbox_paint_op a[COUNT];
        a[0]         = tbox_test_damage_rect_op(0.0, 0.0, 240.0, 160.0, (tbox_css_rgba){ 245, 245, 245, 255 });
        a[1]         = tbox_test_damage_rect_op(10.3, 12.7, 60.5, 30.2, red);
        a[2]         = tbox_test_damage_rect_op(40.0, 30.0, 50.0, 40.0, blue);
        a[2].radius  = 8.0;
        a[3]         = tbox_test_damage_rect_op(120.0, 10.0, 80.0, 50.0, black);
        a[3].kind    = TBOX_PAINT_FILL_RING;
        a[3].inner_rect = (tbox_rect){ 124.0, 14.0, 72.0, 42.0 };
        for (int i = 0; i < 4; i++)
            a[3].corner_radii[i] = 10.0, a[3].inner_corner_radii[i] = 6.0;
        a[4]          = tbox_test_damage_rect_op(20.0, 80.0, 0.0, 20.0, black);
        a[4].kind     = TBOX_PAINT_TEXT_RUN;
        a[4].text     = tbox_test_raster_view_from_cstr("Partial gjy");
        a[4].face     = face;
        a[4].rect.width = tbox_font_measure_text(face, a[4].text);
        a[4].rect.height = tbox_font_face_line_height(face);
        a[5]          = tbox_test_damage_rect_op(150.5, 90.5, 30.0, 30.0, (tbox_css_rgba){ 0, 0, 0, 200 });
        a[5].kind     = TBOX_PAINT_IMAGE;
        a[5].image    = &image;
        a[6]          = tbox_test_damage_rect_op(100.0, 120.0, 120.0, 30.0, (tbox_css_rgba){ 0, 0, 0, 255 });
        a[6].kind     = TBOX_PAINT_GRADIENT;
        a[6].gradient = &gradient;
        a[6].has_clip = true;
        a[6].clip     = (tbox_rect){ 110.4, 118.0, 90.0, 40.0 };
        tbox_display_list list_a = { a, COUNT };

        tbox_paint_op b[COUNT];
        tbox_display_list list_b = { b, COUNT };

        memcpy(b, a, sizeof(a));
        b[1].color = blue;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "recolored fractional rect");

        memcpy(b, a, sizeof(a));
        b[2].rect.x += 13.0, b[2].rect.y -= 5.0;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "moved rounded rect over others");

        memcpy(b, a, sizeof(a));
        b[4].text       = tbox_test_raster_view_from_cstr("Changed text");
        b[4].rect.width = tbox_font_measure_text(face, b[4].text);
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "changed text run");

        /* Stroke changes must invalidate even when fill and text stay the
         * same; wide outlines extend beyond the old text damage bounds. */
        a[4].text_stroke_width = 3.0;
        a[4].text_stroke_color = red;
        memcpy(b, a, sizeof(a));
        b[4].text_stroke_color = blue;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "stroke recolor");
        memcpy(b, a, sizeof(a));
        b[4].text_stroke_first = true;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "stroke paint order");
        memcpy(b, a, sizeof(a));
        b[4].text_stroke_width = 50;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "wide stroke growth");
        memcpy(b, a, sizeof(a));
        b[4].text_stroke_width = 0;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "stroke removal");
        a[4].text_stroke_width = 0;

        memcpy(b, a, sizeof(a));
        b[5].rect = (tbox_rect){ 60.2, 100.8, 18.0, 24.0 };
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "moved and resized image");

        memcpy(b, a, sizeof(a));
        b[6].clip.width -= 25.0;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "narrowed gradient clip");

        memcpy(b, a, sizeof(a));
        b[3].color = red;
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "recolored ring");

        memcpy(b, a, sizeof(a));
        b[1] = a[2], b[2] = a[1];
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "swapped overlapping ops");

        list_b.count = COUNT - 1;
        memcpy(b, a, sizeof(a));
        tbox_test_damage_expect_equivalent(&failures, &list_a, &list_b, width, height, "removed last op");

        tbox_font_face_destroy(face);
    }

    *failures_ptr = failures;
}

/* BACKDROP_FILTER recolors only what is already inside its shape: an
 * invert matrix turns red into cyan, corners outside the radius and pixels
 * outside the rect keep their color, and color.a halves the effect. */
static void tbox_test_raster_backdrop_filter(int *failures_ptr) {
    int failures = *failures_ptr;
    uint32_t pixels[20 * 10];
    for (size_t i = 0; i < 20u * 10u; i++) pixels[i] = 0xFFFF0000u;
    const double invert[20] = { -1, 0, 0, 0, 1, 0, -1, 0, 0, 1, 0, 0, -1, 0, 1, 0, 0, 0, 1, 0 };
    tbox_style_filter_list filters = { 0 };
    filters.count          = 1;
    filters.ops[0].kind    = TBOX_STYLE_FILTER_MATRIX;
    memcpy(filters.ops[0].matrix, invert, sizeof(invert));
    tbox_paint_op op = { 0 };
    op.kind          = TBOX_PAINT_BACKDROP_FILTER;
    op.rect          = (tbox_rect){ 0, 0, 10, 10 };
    op.color         = (tbox_css_rgba){ 0, 0, 0, 255 };
    op.filters       = &filters;
    op.elliptical    = true;
    op.corner_radii[0] = op.corner_radii_y[0] = 5.0;
    tbox_display_list list = { &op, 1 };
    tbox_raster_display_list(pixels, 20, 10, &list);
    TBOX_TEST_ASSERT(pixels[5 * 20 + 5] == 0xFF00FFFFu);
    TBOX_TEST_ASSERT(pixels[0] == 0xFFFF0000u && pixels[5 * 20 + 15] == 0xFFFF0000u);
    for (size_t i = 0; i < 20u * 10u; i++) pixels[i] = 0xFFFF0000u;
    op.color.a = 128;
    tbox_raster_display_list(pixels, 20, 10, &list);
    uint32_t half = pixels[5 * 20 + 5];
    TBOX_TEST_ASSERT(((half >> 16) & 0xFFu) > 115 && ((half >> 16) & 0xFFu) < 140 && (half & 0xFFu) > 115 && (half & 0xFFu) < 140);
    *failures_ptr = failures;
}

/* Blend modes on a GRADIENT op over an opaque backdrop: multiply and
 * screen per channel, difference, and luminosity keeping the backdrop's
 * hue; NORMAL is plain compositing. */
static void tbox_test_raster_blend_modes(int *failures_ptr) {
    int failures = *failures_ptr;
    tbox_style_gradient gradient = { 0 };
    gradient.kind       = TBOX_STYLE_GRADIENT_LINEAR;
    gradient.stop_count = 2;
    gradient.stops[0]   = (tbox_style_gradient_stop){ { 128, 255, 0, 255 }, { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 } };
    gradient.stops[1]   = gradient.stops[0];
    const tbox_style_blend_mode modes[5] = { TBOX_STYLE_BLEND_NORMAL, TBOX_STYLE_BLEND_MULTIPLY, TBOX_STYLE_BLEND_SCREEN, TBOX_STYLE_BLEND_DIFFERENCE, TBOX_STYLE_BLEND_LUMINOSITY };
    const uint32_t expected[4] = { 0xFF80FF00u, 0xFF80FF00u, 0xFFFFFFFFu, 0xFF7F00FFu };
    for (int m = 0; m < 5; m++) {
        uint32_t pixels[4 * 4];
        /* white backdrop, except luminosity: pure blue */
        for (size_t i = 0; i < 16; i++) pixels[i] = m == 4 ? 0xFF0000FFu : 0xFFFFFFFFu;
        if (m == 2) for (size_t i = 0; i < 16; i++) pixels[i] = 0xFF000000u;
        tbox_paint_op op = { 0 };
        op.kind          = TBOX_PAINT_GRADIENT;
        op.rect          = (tbox_rect){ 0, 0, 4, 4 };
        op.color         = (tbox_css_rgba){ 0, 0, 0, 255 };
        op.gradient      = &gradient;
        op.blend_mode    = modes[m];
        tbox_display_list list = { &op, 1 };
        tbox_raster_display_list(pixels, 4, 4, &list);
        uint32_t p = pixels[5];
        if (m == 0) TBOX_TEST_ASSERT(p == 0xFF80FF00u);
        else if (m == 1) TBOX_TEST_ASSERT(p == expected[1]); /* white * c = c */
        else if (m == 2) TBOX_TEST_ASSERT(p == 0xFF80FF00u); /* screen over black = c */
        else if (m == 3) TBOX_TEST_ASSERT(p == expected[3]); /* |white - c| */
        else {
            /* luminosity of (128,255,0) on blue: still bluest, brighter */
            unsigned r = (p >> 16) & 0xFFu, g = (p >> 8) & 0xFFu, b = p & 0xFFu;
            TBOX_TEST_ASSERT(b == 255 && r < b && g < b && r == g && r > 100);
        }
    }
    (void)expected[0];
    (void)expected[2];
    *failures_ptr = failures;
}

static tbox_paint_op tbox_test_layer_op(tbox_paint_op_kind kind) {
    tbox_paint_op op = { 0 };
    op.kind          = kind;
    op.color         = (tbox_css_rgba){ 0, 0, 0, 255 };
    return op;
}

static tbox_paint_op tbox_test_fill_op(tbox_rect rect, tbox_css_rgba color) {
    tbox_paint_op op = { 0 };
    op.kind          = TBOX_PAINT_FILL_RECT;
    op.rect          = rect;
    op.color         = color;
    return op;
}

static unsigned tbox_test_channel(uint32_t pixel, int shift) {
    return (pixel >> shift) & 0xFFu;
}

/* Compositing layers: group opacity (overlapping ops inside don't show
 * through each other), blur spreading past the content, a drop shadow
 * from the content's shape, alpha and luminance masks, mix-blend-mode,
 * and the clip of the composite. */
static void tbox_test_raster_layers(int *failures_ptr) {
    int failures = *failures_ptr;
    const int32_t w = 40, h = 20;
    tbox_css_rgba red = { 220, 30, 30, 255 }, white = { 255, 255, 255, 255 }, black = { 0, 0, 0, 255 };
    uint32_t *pixels = tbox_test_raster_make_buffer(w, h, 0xFFFFFFFFu);
    TBOX_TEST_ASSERT(pixels != NULL);
    if (pixels == NULL) return;

    /* group opacity: a white square over red, all at 50%, stays white */
    tbox_paint_op group[4] = { tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN), tbox_test_fill_op((tbox_rect){ 0, 0, 20, 20 }, red),
                               tbox_test_fill_op((tbox_rect){ 5, 5, 10, 10 }, white), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    group[0].color.a = 128;
    tbox_display_list list = { group, 4 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[10 * w + 10] == 0xFFFFFFFFu);
    TBOX_TEST_ASSERT(tbox_test_channel(pixels[2 * w + 2], 16) >= 236 && tbox_test_channel(pixels[2 * w + 2], 16) <= 238 && tbox_test_channel(pixels[2 * w + 2], 8) >= 141 && tbox_test_channel(pixels[2 * w + 2], 8) <= 143);
    TBOX_TEST_ASSERT(pixels[2 * w + 30] == 0xFFFFFFFFu);

    /* blur(2px): the black square bleeds about 3 sigma past its edge */
    tbox_style_filter_list blur = { 0 };
    blur.count = 1, blur.spreads = true;
    blur.ops[0].kind = TBOX_STYLE_FILTER_BLUR, blur.ops[0].radius = 2.0;
    for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_paint_op blurred[3] = { tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN), tbox_test_fill_op((tbox_rect){ 10, 5, 10, 10 }, black), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    blurred[0].filters = &blur;
    list = (tbox_display_list){ blurred, 3 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(tbox_test_channel(pixels[10 * w + 15], 16) < 40);
    TBOX_TEST_ASSERT(tbox_test_channel(pixels[10 * w + 8], 16) > 120 && tbox_test_channel(pixels[10 * w + 8], 16) < 245);
    TBOX_TEST_ASSERT(pixels[10 * w + 2] == 0xFFFFFFFFu && pixels[10 * w + 28] == 0xFFFFFFFFu);

    /* drop-shadow(4px 0 blue): the shadow shows right of the red square */
    tbox_style_filter_list shadow = { 0 };
    shadow.count = 1, shadow.spreads = true;
    shadow.ops[0].kind = TBOX_STYLE_FILTER_DROP_SHADOW;
    shadow.ops[0].shadow = (tbox_style_shadow){ 4.0, 0.0, 0.0, 0.0, { 0, 0, 255, 255 }, false };
    for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_paint_op dropped[3] = { tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN), tbox_test_fill_op((tbox_rect){ 5, 5, 5, 5 }, red), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    dropped[0].filters = &shadow;
    list = (tbox_display_list){ dropped, 3 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[7 * w + 12] == 0xFF0000FFu && pixels[7 * w + 7] == 0xFFDC1E1Eu && pixels[7 * w + 15] == 0xFFFFFFFFu);

    /* masks: alpha keeps the left half; luminance keeps under white only */
    for (int luminance = 0; luminance < 2; luminance++) {
        for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
        tbox_paint_op masked[5] = { tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN), tbox_test_fill_op((tbox_rect){ 0, 0, 40, 20 }, red), tbox_test_layer_op(TBOX_PAINT_LAYER_MASK),
                                    tbox_test_fill_op((tbox_rect){ 0, 0, 20, 20 }, luminance ? white : black), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
        masked[2].mask_luminance = luminance != 0;
        list = (tbox_display_list){ masked, 5 };
        tbox_raster_display_list(pixels, w, h, &list);
        TBOX_TEST_ASSERT(pixels[5 * w + 5] == 0xFFDC1E1Eu && pixels[5 * w + 30] == 0xFFFFFFFFu);
    }
    /* luminance of black is 0: nothing shows */
    for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_paint_op dark[5] = { tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN), tbox_test_fill_op((tbox_rect){ 0, 0, 40, 20 }, red), tbox_test_layer_op(TBOX_PAINT_LAYER_MASK),
                              tbox_test_fill_op((tbox_rect){ 0, 0, 20, 20 }, black), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    dark[2].mask_luminance = true;
    list = (tbox_display_list){ dark, 5 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[5 * w + 5] == 0xFFFFFFFFu);

    /* mix-blend-mode: multiply cyan over yellow is green; clipped to x < 20 */
    tbox_paint_op blended[4] = { tbox_test_fill_op((tbox_rect){ 0, 0, 40, 20 }, (tbox_css_rgba){ 255, 255, 0, 255 }), tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN),
                                 tbox_test_fill_op((tbox_rect){ 0, 0, 40, 20 }, (tbox_css_rgba){ 0, 255, 255, 255 }), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    blended[1].blend_mode = TBOX_STYLE_BLEND_MULTIPLY;
    blended[1].has_clip   = true;
    blended[1].clip       = (tbox_rect){ 0, 0, 20, 20 };
    list = (tbox_display_list){ blended, 4 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[5 * w + 5] == 0xFF00FF00u && pixels[5 * w + 30] == 0xFFFFFF00u);

    free(pixels);
    *failures_ptr = failures;
}

/* Partial repaint with layers matches a full repaint: a square moving
 * inside a blurred layer (the damage spreads with the blur), a layer's
 * opacity changing, and content changing under a blurred backdrop. */
static void tbox_test_raster_layer_damage(int *failures_ptr) {
    const int32_t w = 240, h = 160;
    tbox_css_rgba black = { 0, 0, 0, 255 }, gray = { 120, 120, 120, 255 }, red = { 220, 30, 30, 255 };
    tbox_style_filter_list blur = { 0 };
    blur.count = 1, blur.spreads = true;
    blur.ops[0].kind = TBOX_STYLE_FILTER_BLUR, blur.ops[0].radius = 3.0;

    /* the layer's bounds stay put (the big rect): only the blur reach of
     * the changed square can repaint its halo */
    tbox_paint_op a[6] = { tbox_test_fill_op((tbox_rect){ 0, 0, 240, 20 }, gray), tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN),
                           tbox_test_fill_op((tbox_rect){ 20, 30, 150, 80 }, (tbox_css_rgba){ 200, 200, 200, 255 }),
                           tbox_test_fill_op((tbox_rect){ 60, 50, 20, 20 }, black), tbox_test_layer_op(TBOX_PAINT_LAYER_END),
                           tbox_test_fill_op((tbox_rect){ 200, 120, 10, 10 }, red) };
    a[1].filters = &blur;
    tbox_paint_op b[6];
    memcpy(b, a, sizeof(a));
    b[3].color = red;
    tbox_display_list la = { a, 6 }, lb = { b, 6 };
    tbox_test_damage_expect_equivalent(failures_ptr, &la, &lb, w, h, "square recolored in a blurred layer");

    tbox_paint_op c[6], d[6];
    memcpy(c, a, sizeof(a));
    c[1].filters = NULL;
    c[1].color.a = 200;
    memcpy(d, c, sizeof(c));
    d[1].color.a = 90;
    tbox_display_list lc = { c, 6 }, ld = { d, 6 };
    tbox_test_damage_expect_equivalent(failures_ptr, &lc, &ld, w, h, "layer opacity change");

    tbox_paint_op e[3] = { tbox_test_fill_op((tbox_rect){ 100, 60, 8, 8 }, red), tbox_test_layer_op(TBOX_PAINT_BACKDROP_FILTER), tbox_test_fill_op((tbox_rect){ 0, 150, 10, 10 }, gray) };
    e[1].rect    = (tbox_rect){ 90, 50, 40, 40 };
    e[1].filters = &blur;
    tbox_paint_op f[3];
    memcpy(f, e, sizeof(e));
    f[0].rect.x = 85; /* partly outside the backdrop, still within its blur reach */
    tbox_display_list le = { e, 3 }, lf = { f, 3 };
    tbox_test_damage_expect_equivalent(failures_ptr, &le, &lf, w, h, "content moving under a blurred backdrop");
}

/* Transformed layers: the content paints untransformed and composites
 * through the matrix -- a quarter turn moves a bar from horizontal to
 * vertical, content outside the screen in its own coordinates can turn
 * into view, the layer's clip is in screen coordinates, and partial
 * repaints of a changing rotation match full ones. */
static void tbox_test_raster_transformed_layers(int *failures_ptr) {
    int failures = *failures_ptr;
    const int32_t w = 40, h = 40;
    tbox_css_rgba red = { 220, 30, 30, 255 };
    uint32_t *pixels = tbox_test_raster_make_buffer(w, h, 0xFFFFFFFFu);
    TBOX_TEST_ASSERT(pixels != NULL);
    if (pixels == NULL) return;
    /* a 20x4 bar at (10, 18), turned 90deg around (20, 20): x 18..22, y 10..30 */
    tbox_paint_op turned[3] = { tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN), tbox_test_fill_op((tbox_rect){ 10, 18, 20, 4 }, red), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    turned[0].has_transform = true;
    const double quarter[6] = { 0, 1, -1, 0, 40, 0 };
    memcpy(turned[0].transform, quarter, sizeof(quarter));
    tbox_display_list list = { turned, 3 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[12 * w + 20] == 0xFFDC1E1Eu && pixels[28 * w + 19] == 0xFFDC1E1Eu);
    TBOX_TEST_ASSERT(pixels[20 * w + 12] == 0xFFFFFFFFu && pixels[20 * w + 28] == 0xFFFFFFFFu);
    /* off screen in its own coordinates (y -30), on screen once moved */
    for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
    turned[1].rect = (tbox_rect){ 5, -30, 10, 10 };
    const double down[6] = { 1, 0, 0, 1, 0, 40 };
    memcpy(turned[0].transform, down, sizeof(down));
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[15 * w + 10] == 0xFFDC1E1Eu && pixels[25 * w + 10] == 0xFFFFFFFFu);
    /* the layer clip (screen coordinates) cuts the turned bar at y 20 */
    for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
    turned[1].rect = (tbox_rect){ 10, 18, 20, 4 };
    memcpy(turned[0].transform, quarter, sizeof(quarter));
    turned[0].has_clip = true;
    // list.items points at turned, so the raster call below reads it.
    // cppcheck-suppress unreadVariable
    turned[0].clip = (tbox_rect){ 0, 0, 40, 20 };
    tbox_raster_display_list(pixels, w, h, &list);
    TBOX_TEST_ASSERT(pixels[12 * w + 20] == 0xFFDC1E1Eu && pixels[25 * w + 20] == 0xFFFFFFFFu);
    /* a singular matrix paints nothing */
    for (int32_t i = 0; i < w * h; i++) pixels[i] = 0xFFFFFFFFu;
    // list.items points at turned, so the raster call below reads it.
    // cppcheck-suppress unreadVariable
    turned[0].has_clip = false;
    const double flat[6] = { 1, 0, 0, 0, 0, 0 };
    memcpy(turned[0].transform, flat, sizeof(flat));
    tbox_raster_display_list(pixels, w, h, &list);
    bool untouched = true;
    for (int32_t i = 0; i < w * h; i++) untouched = untouched && pixels[i] == 0xFFFFFFFFu;
    TBOX_TEST_ASSERT(untouched);
    free(pixels);
    *failures_ptr = failures;

    /* damage: the rotation changing, and a square moving inside a turned
     * layer nested in another one */
    tbox_css_rgba gray = { 120, 120, 120, 255 }, blue = { 30, 30, 220, 255 };
    tbox_paint_op a[7] = { tbox_test_fill_op((tbox_rect){ 0, 0, 240, 20 }, gray), tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN),
                           tbox_test_fill_op((tbox_rect){ 60, 50, 80, 30 }, red), tbox_test_layer_op(TBOX_PAINT_LAYER_BEGIN),
                           tbox_test_fill_op((tbox_rect){ 70, 55, 10, 10 }, blue), tbox_test_layer_op(TBOX_PAINT_LAYER_END), tbox_test_layer_op(TBOX_PAINT_LAYER_END) };
    const double turn30[6] = { 0.866, 0.5, -0.5, 0.866, 45.4, -38.3 };
    a[1].has_transform = true;
    memcpy(a[1].transform, turn30, sizeof(turn30));
    a[3].color.a = 160;
    tbox_paint_op b[7];
    memcpy(b, a, sizeof(a));
    b[1].transform[0] = b[1].transform[3] = 0.5;
    tbox_display_list la = { a, 7 }, lb = { b, 7 };
    tbox_test_damage_expect_equivalent(failures_ptr, &la, &lb, 240, 160, "rotation changing");
    memcpy(b, a, sizeof(a));
    b[4].rect.x = 110;
    tbox_test_damage_expect_equivalent(failures_ptr, &la, &lb, 240, 160, "square moving in a turned layer");
}

/* Explicit radii change pixels and must invalidate even when no other
 * field of the gradient/display op changes. */
static void tbox_test_raster_explicit_radial(int *failures_ptr) {
    int failures = *failures_ptr;
    tbox_style_gradient a = {0};
    a.kind = TBOX_STYLE_GRADIENT_RADIAL;
    a.circle = true;
    a.center[0] = a.center[1] = (tbox_style_length){TBOX_STYLE_LENGTH_PX, 10.5, 0, 0, 0, 0};
    a.radius[0] = a.radius[1] = (tbox_style_length){TBOX_STYLE_LENGTH_PX, 8, 0, 0, 0, 0};
    a.stop_count = 2;
    a.stops[0] = (tbox_style_gradient_stop){{255, 0, 0, 255}, {TBOX_STYLE_LENGTH_PERCENT, 0, 0, 0, 0, 0}};
    a.stops[1] = (tbox_style_gradient_stop){{0, 0, 255, 255}, {TBOX_STYLE_LENGTH_PERCENT, 100, 0, 0, 0, 0}};
    tbox_paint_op op = {0};
    op.kind = TBOX_PAINT_GRADIENT;
    op.rect = (tbox_rect){0, 0, 40, 24};
    op.color = (tbox_css_rgba){0, 0, 0, 255};
    op.gradient = &a;
    tbox_display_list list = {&op, 1};
    uint32_t pixels[40 * 24];
    for (size_t i = 0; i < 40 * 24; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(pixels, 40, 24, &list);
    TBOX_TEST_ASSERT(pixels[10 * 40 + 10] == 0xFFFF0000u);
    TBOX_TEST_ASSERT(pixels[10 * 40 + 14] == 0xFF800080u);
    TBOX_TEST_ASSERT(pixels[10 * 40 + 18] == 0xFF0000FFu);
    a.circle = false;
    a.radius[0] = (tbox_style_length){TBOX_STYLE_LENGTH_PERCENT, 50, 0, 0, 0, 0};
    a.radius[1] = (tbox_style_length){TBOX_STYLE_LENGTH_PERCENT, 25, 0, 0, 0, 0};
    tbox_raster_display_list(pixels, 40, 24, &list);
    TBOX_TEST_ASSERT(pixels[10 * 40 + 20] == 0xFF800080u); /* rx = 20 */
    TBOX_TEST_ASSERT(pixels[13 * 40 + 10] == 0xFF800080u); /* ry = 6 */
    a.repeating = true;
    tbox_raster_display_list(pixels, 40, 24, &list);
    TBOX_TEST_ASSERT(pixels[10 * 40 + 30] == 0xFFFF0000u);
    a.repeating = false;
    tbox_style_gradient b = a;
    tbox_paint_op other = op;
    other.gradient = &b;
    tbox_display_list changed = {&other, 1};
    b.radius[0].value = 40;
    tbox_test_damage_expect_equivalent(&failures, &list, &changed, 120, 100, "explicit radial rx change");
    b = a;
    b.radius[1].value = 50;
    tbox_test_damage_expect_equivalent(&failures, &list, &changed, 120, 100, "explicit radial ry change");
    b = a;
    b.radius[0].kind = b.radius[1].kind = TBOX_STYLE_LENGTH_AUTO;
    tbox_test_damage_expect_equivalent(&failures, &list, &changed, 120, 100, "explicit radial to automatic");
    *failures_ptr = failures;
}

static void tbox_test_raster_conic_polygon(int *failures_ptr) {
    int failures = *failures_ptr;
    tbox_style_gradient g = {0};
    g.kind = TBOX_STYLE_GRADIENT_CONIC;
    g.center[0] = g.center[1] = (tbox_style_length){TBOX_STYLE_LENGTH_PX, 20.5, 0, 0, 0, 0};
    g.stop_count = 2;
    g.stops[0] = (tbox_style_gradient_stop){{255, 0, 0, 255}, {TBOX_STYLE_LENGTH_PERCENT, 0, 0, 0, 0, 0}};
    g.stops[1] = (tbox_style_gradient_stop){{0, 0, 255, 255}, {TBOX_STYLE_LENGTH_PERCENT, 100, 0, 0, 0, 0}};
    tbox_paint_op op = {0};
    op.kind = TBOX_PAINT_GRADIENT;
    op.rect = (tbox_rect){0, 0, 42, 42};
    op.color.a = 255;
    op.gradient = &g;
    tbox_display_list list = {&op, 1};
    uint32_t pixels[42 * 42];
    for (size_t i = 0; i < 42 * 42; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(pixels, 42, 42, &list);
    TBOX_TEST_ASSERT(pixels[5 * 42 + 20] == 0xFFFF0000u); /* top: 0 */
    TBOX_TEST_ASSERT(pixels[20 * 42 + 35] == 0xFFBF0040u); /* right: .25 */
    TBOX_TEST_ASSERT(pixels[35 * 42 + 20] == 0xFF800080u); /* bottom: .5 */
    TBOX_TEST_ASSERT(pixels[20 * 42 + 5] == 0xFF4000BFu); /* left: .75 */
    g.angle = 90;
    tbox_raster_display_list(pixels, 42, 42, &list);
    TBOX_TEST_ASSERT(pixels[20 * 42 + 35] == 0xFFFF0000u);
    g.angle = 0;
    g.repeating = true;
    g.stops[1].position.value = 25;
    tbox_raster_display_list(pixels, 42, 42, &list);
    TBOX_TEST_ASSERT(pixels[20 * 42 + 35] == 0xFFFF0000u && pixels[35 * 42 + 20] == 0xFFFF0000u);
    TBOX_TEST_ASSERT(pixels[5 * 42 + 35] == pixels[35 * 42 + 35]); /* .125 and .375 */
    g.repeating = false;
    g.stops[1].position.value = 100;
    g.stops[0].color = (tbox_css_rgba){255, 0, 0, 0};
    for (size_t i = 0; i < 42 * 42; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(pixels, 42, 42, &list);
    /* Halfway from transparent red to blue has no red contribution. */
    TBOX_TEST_ASSERT(pixels[35 * 42 + 20] == 0xFF7F7FFFu);
    g.stops[0].color.a = 255;
    tbox_style_gradient other_gradient = g;
    tbox_paint_op other = op;
    other.gradient = &other_gradient;
    tbox_display_list changed = {&other, 1};
    other_gradient.angle = 60;
    tbox_test_damage_expect_equivalent(&failures, &list, &changed, 150, 120, "conic from angle");
    other_gradient = g;
    other_gradient.center[0].value = 10;
    tbox_test_damage_expect_equivalent(&failures, &list, &changed, 150, 120, "conic center");
    other_gradient = g;
    other_gradient.stops[1].position.value = 25;
    other_gradient.repeating = true;
    tbox_test_damage_expect_equivalent(&failures, &list, &changed, 150, 120, "conic repetition and stops");

    /* Fix-up compares against the last explicit stop across omitted ones. */
    {
        tbox_style_gradient automatic = g, explicit = g;
        automatic.stop_count = explicit.stop_count = 4;
        const tbox_css_rgba colors[4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
        const double positions[4] = {80, 0, 20, 100};
        for (size_t i = 0; i < 4; i++) {
            automatic.stops[i] = (tbox_style_gradient_stop){colors[i], {i == 1 ? TBOX_STYLE_LENGTH_AUTO : TBOX_STYLE_LENGTH_PERCENT, positions[i], 0, 0, 0, 0}};
            explicit.stops[i] = (tbox_style_gradient_stop){colors[i], {TBOX_STYLE_LENGTH_PERCENT, i < 3 ? 80 : 100, 0, 0, 0, 0}};
        }
        uint32_t expected[42 * 42];
        for (size_t i = 0; i < 42 * 42; i++) pixels[i] = expected[i] = 0xFFFFFFFFu;
        op.gradient = &automatic;
        tbox_raster_display_list(pixels, 42, 42, &list);
        op.gradient = &explicit;
        tbox_raster_display_list(expected, 42, 42, &list);
        TBOX_TEST_ASSERT(memcmp(pixels, expected, sizeof(pixels)) == 0);
        op.gradient = &g;
    }

    /* A twice-wound square is filled by nonzero and empty by evenodd. */
    tbox_paint_polygon polygon = { .points = {{0, 0}, {30, 0}, {30, 30}, {0, 30}, {0, 0}, {30, 0}, {30, 30}, {0, 30}}, .count = 8 };
    tbox_paint_op ops[3] = {0};
    ops[0].kind = TBOX_PAINT_LAYER_BEGIN;
    ops[0].color.a = 255;
    ops[0].polygon_clip = &polygon;
    ops[0].polygon_clip_origin[0] = ops[0].polygon_clip_origin[1] = 10;
    ops[1].kind = TBOX_PAINT_FILL_RECT;
    ops[1].rect = (tbox_rect){10, 10, 40, 40};
    ops[1].color = (tbox_css_rgba){255, 0, 0, 255};
    ops[2].kind = TBOX_PAINT_LAYER_END;
    tbox_display_list polygon_list = {ops, 3};
    for (size_t i = 0; i < 42 * 42; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(pixels, 42, 42, &polygon_list);
    TBOX_TEST_ASSERT(pixels[20 * 42 + 20] == 0xFFFF0000u && pixels[41 * 42 + 41] == 0xFFFFFFFFu);
    tbox_paint_polygon second = polygon;
    tbox_paint_op second_ops[3];
    memcpy(second_ops, ops, sizeof(ops));
    second_ops[0].polygon_clip = &second;
    tbox_display_list second_list = {second_ops, 3};
    second.evenodd = true;
    tbox_test_damage_expect_equivalent(&failures, &polygon_list, &second_list, 150, 120, "polygon fill rule");
    second = polygon;
    second.points[1][0] = 15;
    tbox_test_damage_expect_equivalent(&failures, &polygon_list, &second_list, 150, 120, "polygon changed vertex");
    second = polygon;
    second.count = 3;
    tbox_test_damage_expect_equivalent(&failures, &polygon_list, &second_list, 150, 120, "polygon vertex count");
    second = polygon;
    second_ops[0].polygon_clip_origin[0] = 20;
    tbox_test_damage_expect_equivalent(&failures, &polygon_list, &second_list, 150, 120, "polygon origin");
    polygon.evenodd = true;
    for (size_t i = 0; i < 42 * 42; i++) pixels[i] = 0xFFFFFFFFu;
    tbox_raster_display_list(pixels, 42, 42, &polygon_list);
    TBOX_TEST_ASSERT(pixels[20 * 42 + 20] == 0xFFFFFFFFu);
    *failures_ptr = failures;
}

int tbox_test_clip_axis_run(void);

int tbox_test_output_raster_run(void) {
    int failures = 0;
    failures += tbox_test_clip_axis_run();

    tbox_test_raster_fill_rect_basic(&failures);
    tbox_test_raster_backdrop_filter(&failures);
    tbox_test_raster_blend_modes(&failures);
    tbox_test_raster_layers(&failures);
    tbox_test_raster_transformed_layers(&failures);
    tbox_test_raster_fill_rect_out_of_bounds(&failures);
    tbox_test_raster_fill_rect_paint_order(&failures);
    tbox_test_raster_fill_rect_alpha_blend(&failures);
    tbox_test_raster_fill_rect_fully_transparent_noop(&failures);
    tbox_test_raster_image_basic(&failures);
    tbox_test_raster_image_scaling(&failures);
    tbox_test_raster_image_pixelated(&failures);
    tbox_test_raster_image_source_rect(&failures);
    tbox_test_raster_image_alpha_blend(&failures);
    tbox_test_raster_image_out_of_bounds(&failures);
    tbox_test_raster_image_invalid_args(&failures);
    tbox_test_raster_rounded_rect_corners(&failures);
    tbox_test_raster_rounded_rect_zero_radius_matches_fill_rect(&failures);
    tbox_test_raster_rounded_rect_radius_clamped(&failures);
    tbox_test_raster_rounded_rect_out_of_bounds(&failures);
    tbox_test_raster_rounded_rect_invalid_args(&failures);
    tbox_test_raster_individual_corners(&failures);
    tbox_test_raster_wavy_line(&failures);
    tbox_test_raster_gradient(&failures);
    tbox_test_raster_explicit_radial(&failures);
    tbox_test_raster_conic_polygon(&failures);
    tbox_test_raster_elliptical_corners(&failures);
    tbox_test_raster_write_png_round_trip(&failures);
    tbox_test_raster_write_png_invalid_args(&failures);
    tbox_test_raster_damage_tracker(&failures);

    size_t font_size = 0;
    char *font_data  = read_file(TBOX_TEST_LIBERATION_SANS_PATH, &font_size);
    TBOX_TEST_ASSERT_MSG(font_data != NULL, "failed to read vendored LiberationSans-Regular.ttf");

    if (font_data != NULL) {
        tbox_test_raster_text_run_basic(&failures, font_data, font_size);
        tbox_test_raster_display_list_matches_direct_calls(&failures, font_data, font_size);
        tbox_test_raster_glyph_runs(&failures, font_data, font_size);
        tbox_test_raster_text_stroke(&failures, font_data, font_size);
        tbox_test_raster_damage_pixel_equivalence(&failures, font_data, font_size);
        tbox_test_raster_layer_damage(&failures);
        free(font_data);
    } else {
        failures++;
    }

    return failures;
}
