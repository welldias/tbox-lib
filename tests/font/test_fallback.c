#include "font/tbox_font_face_internal.h"
#include "font/tbox_font_fallback.h"
#include "context/tbox_context_internal.h"
#include "base/tbox_string.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tbox/output.h>

static void *read_font(const char *name, size_t *size) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ttf", TBOX_TEST_FONT_DIR, name);
    FILE *file = fopen(path, "rb");
    if (file == NULL) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return NULL; }
    long bytes = ftell(file);
    if (bytes < 0 || fseek(file, 0, SEEK_SET) != 0) { fclose(file); return NULL; }
    void *data = malloc((size_t)bytes);
    if (data == NULL || fread(data, 1, (size_t)bytes, file) != (size_t)bytes) { free(data); fclose(file); return NULL; }
    fclose(file);
    *size = (size_t)bytes;
    return data;
}

static const tbox_font_face *get(tbox_font_face_cache *cache, const char *family) {
    return tbox_font_face_cache_get(cache, tbox_string_view_from_cstr(family), false, false, 24);
}

static bool shape(tbox_arena *arena, const tbox_font_face *face, const char *text, tbox_font_direction direction, tbox_glyph **glyphs, size_t *count, double *width) {
    return tbox_font_shape(arena, face, tbox_string_view_from_cstr(text), 0, direction, 0, 0, glyphs, count, width);
}

typedef struct resolver_state {
    const void *full;
    size_t size;
    int calls, releases;
    bool allowed, bad_query;
} resolver_state;

static void release(void *userdata) { ((resolver_state *)userdata)->releases++; }

static bool resolve(void *userdata, const tbox_font_query *query, const void **data, size_t *size, tbox_font_resolver_release_fn *out_release) {
    resolver_state *state = userdata;
    if (!query->fallback) return false;
    state->calls++;
    state->bad_query = state->bad_query || query->characters.size == 0 || query->weight != 400 || query->stretch != 100 || *out_release != NULL;
    if (!state->allowed) return false;
    *data = state->full;
    *size = state->size;
    *out_release = release;
    return true;
}

static int controls(tbox_font_face_cache *cache) {
    int failures = 0;
    const char *html = "<body><p id='p'>A\xce\xa9" "B</p><input id='i' value='A\xce\xa9" "B'><textarea id='t'>A\xce\xa9" "B</textarea><input id='s' type='password' value='\xce\xa9'></body>";
    const char *css = "body{font-family:ASCII,Full;font-size:24px}input,textarea{font-family:ASCII,Full;font-size:24px;width:200px}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), cache, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 500, 400, &list);
    static const char *const ids[] = { "#p", "#i", "#t" };
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        tbox_html_node *node = tbox_context_query(ctx, ids[i], 2);
        const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
        TBOX_TEST_REQUIRE(box != NULL);
        bool used_fallback = false;
        for (size_t r = 0; r < box->text_run_count; r++) {
            for (size_t g = 0; g < box->text_runs[r].glyph_count; g++) {
                TBOX_TEST_ASSERT(box->text_runs[r].glyphs[g].id != 0);
                used_fallback = used_fallback || box->text_runs[r].glyphs[g].font != NULL;
            }
        }
        TBOX_TEST_ASSERT(used_fallback);
        if (i > 0) {
            TBOX_TEST_ASSERT(tbox_context_control_focus(ctx, node));
            tbox_text_field *field = tbox_context_text_field(ctx, node);
            TBOX_TEST_REQUIRE(field != NULL);
            tbox_context_dispatch_key(ctx, &(tbox_key_event){ .key = TBOX_KEY_LEFT, .pressed = true });
            TBOX_TEST_ASSERT(field->cursor == 3);
            tbox_context_dispatch_key(ctx, &(tbox_key_event){ .key = TBOX_KEY_LEFT, .pressed = true });
            TBOX_TEST_ASSERT(field->cursor == 1);
            const tbox_font_face *face = tbox_layout_style_face(cache, box->style);
            double a = tbox_text_prefix_width(face, 0, tbox_string_view_make("A\xce\xa9" "B", 4), 1);
            double omega = tbox_text_prefix_width(face, 0, tbox_string_view_make("A\xce\xa9" "B", 4), 3);
            double x = box->content_box.x + a + (omega - a) * 0.25;
            size_t cursor = i == 1 ? tbox_context_cursor_at_x(field, box, face, x) : tbox_context_cursor_at_point(field, box, face, x, box->content_box.y + 1);
            TBOX_TEST_ASSERT(cursor == 1);
        }
    }
    const tbox_layout_box *password = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#s", 2));
    TBOX_TEST_REQUIRE(password != NULL && password->text_run_count == 1);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(password->text_runs[0].text, "*"));
    for (size_t g = 0; g < password->text_runs[0].glyph_count; g++) TBOX_TEST_ASSERT(password->text_runs[0].glyphs[g].font == NULL);
    tbox_context_close(ctx);
    return failures;
}

int tbox_test_font_fallback_run(const void *full, size_t full_size) {
    int failures = 0;
    size_t ascii_size = 0, accent_size = 0, mark_size = 0, variant_size = 0;
    void *ascii = read_font("TboxFallbackASCII", &ascii_size);
    void *accent = read_font("TboxFallbackAccent", &accent_size);
    void *mark = read_font("TboxFallbackMark", &mark_size);
    void *variant = read_font("TboxFallbackVariant", &variant_size);
    TBOX_TEST_REQUIRE(ascii != NULL && accent != NULL && mark != NULL && variant != NULL);
    tbox_font_face_cache *cache = tbox_font_face_cache_create(ascii, ascii_size, NULL, 0, NULL, NULL, NULL);
    TBOX_TEST_REQUIRE(cache != NULL);
    TBOX_TEST_ASSERT(tbox_font_face_cache_register(cache, tbox_string_view_make("ASCII", 5), 400, false, ascii, ascii_size));
    TBOX_TEST_ASSERT(tbox_font_face_cache_register(cache, tbox_string_view_make("Accent", 6), 400, false, accent, accent_size));
    TBOX_TEST_ASSERT(tbox_font_face_cache_register(cache, tbox_string_view_make("Full", 4), 400, false, full, full_size));
    TBOX_TEST_ASSERT(tbox_font_face_cache_register(cache, tbox_string_view_make("Mark", 4), 400, false, mark, mark_size));
    TBOX_TEST_ASSERT(tbox_font_face_cache_register(cache, tbox_string_view_make("Variant", 7), 400, false, variant, variant_size));
    const tbox_font_face *cascade = get(cache, "ASCII, Accent, Full");
    const tbox_font_face *full_face = get(cache, "Full");
    const tbox_font_face *accent_face = get(cache, "Accent");
    TBOX_TEST_REQUIRE(cascade != NULL && full_face != NULL && accent_face != NULL);
    tbox_arena arena = tbox_arena_create(0);
    tbox_glyph *glyphs;
    size_t count;
    double width;
    TBOX_TEST_ASSERT(shape(&arena, cascade, "A\xce\xa9" "Be\xcc\x81", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    bool greek = false, composed = false;
    for (size_t g = 0; g < count; g++) {
        TBOX_TEST_ASSERT(glyphs[g].id != 0);
        if (glyphs[g].cluster == 1) { greek = true; TBOX_TEST_ASSERT(glyphs[g].font == full_face); }
        if (glyphs[g].cluster >= 4) { composed = true; TBOX_TEST_ASSERT(glyphs[g].font == accent_face); }
        if (glyphs[g].cluster == 0 || glyphs[g].cluster == 3) TBOX_TEST_ASSERT(glyphs[g].font == NULL);
    }
    TBOX_TEST_ASSERT(greek && composed);
    double expected = tbox_font_measure_text(cascade, tbox_string_view_make("A", 1)) + tbox_font_measure_text(full_face, tbox_string_view_make("\xce\xa9", 2)) +
        tbox_font_measure_text(cascade, tbox_string_view_make("B", 1)) + tbox_font_measure_text(accent_face, tbox_string_view_make("e\xcc\x81", 3));
    TBOX_TEST_ASSERT(fabs(width - expected) < 1e-6);
    /* Two lists sharing the primary file keep independent fallback caches. */
    const tbox_font_face *other = get(cache, "ASCII, Full");
    TBOX_TEST_REQUIRE(other != NULL && other != cascade && other->font_data == cascade->font_data);
    TBOX_TEST_ASSERT(shape(&arena, other, "e\xcc\x81", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    for (size_t g = 0; g < count; g++) TBOX_TEST_ASSERT(glyphs[g].font == full_face);
    TBOX_TEST_ASSERT(shape(&arena, cascade, "e\xcc\x81", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    for (size_t g = 0; g < count; g++) TBOX_TEST_ASSERT(glyphs[g].font == accent_face);
    /* No single face covers e + acute: retain base and match the mark. */
    const tbox_font_face *partial = get(cache, "ASCII, Mark");
    TBOX_TEST_REQUIRE(partial != NULL);
    TBOX_TEST_ASSERT(tbox_font_shape(&arena, partial, tbox_string_view_make("e\xcc\x81", 3), 2, TBOX_FONT_DIRECTION_LTR, 0, 0, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(count == 2 && glyphs[0].font == NULL && glyphs[1].font == get(cache, "Mark"));
    TBOX_TEST_ASSERT(glyphs[0].id != 0 && glyphs[1].id != 0);
    TBOX_TEST_ASSERT(fabs(width - tbox_font_measure_text(partial, tbox_string_view_make("e", 1)) - 2) < 1e-6);
    /* A format-14 variant is matched before accepting the base glyph. */
    const tbox_font_face *variation = get(cache, "ASCII, Variant");
    const tbox_font_face *variant_face = get(cache, "Variant");
    TBOX_TEST_REQUIRE(variation != NULL && variant_face != NULL);
    TBOX_TEST_ASSERT(shape(&arena, variation, "0\xef\xb8\x8f", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(count == 1 && glyphs[0].font == variant_face && glyphs[0].id == FT_Get_Char_Index(variant_face->ft_face, 'B'));
    /* Visual span order and byte clusters survive RTL. */
    TBOX_TEST_ASSERT(shape(&arena, other, "A\xce\xa9" "B", TBOX_FONT_DIRECTION_RTL, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(count == 3 && glyphs[0].cluster == 3 && glyphs[1].cluster == 1 && glyphs[2].cluster == 0);
    TBOX_TEST_ASSERT(glyphs[1].font == full_face && glyphs[0].x < glyphs[1].x && glyphs[1].x < glyphs[2].x);
    /* Raster uses the glyph's face, with the common run baseline. */
    uint32_t actual[80 * 48] = {0}, golden[80 * 48] = {0};
    tbox_rect origin = { 2, 2, 70, 40 };
    tbox_css_rgba color = { 255, 255, 255, 255 };
    tbox_raster_text_run(actual, 80, 48, origin, tbox_string_view_make("\xce\xa9", 2), other, color);
    tbox_raster_text_run(golden, 80, 48, origin, tbox_string_view_make("\xce\xa9", 2), full_face, color);
    TBOX_TEST_ASSERT(memcmp(actual, golden, sizeof(actual)) == 0);
    /* A font change with the same glyph id and positions still damages. */
    TBOX_TEST_ASSERT(shape(&arena, other, "\xce\xa9", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    tbox_paint_op op = { .kind = TBOX_PAINT_TEXT_RUN, .rect = origin, .text = tbox_string_view_make("\xce\xa9", 2),
        .face = other, .glyphs = glyphs, .glyph_count = count, .color = color };
    tbox_display_list list = { .items = &op, .count = 1 };
    tbox_damage_tracker *tracker = tbox_damage_tracker_create();
    TBOX_TEST_REQUIRE(tracker != NULL && count > 0);
    tbox_damage_tracker_update(tracker, &list, 80, 48);
    tbox_damage unchanged = tbox_damage_tracker_update(tracker, &list, 80, 48);
    TBOX_TEST_ASSERT(!unchanged.full && unchanged.count == 0);
    glyphs[0].font = cascade;
    tbox_damage changed = tbox_damage_tracker_update(tracker, &list, 80, 48);
    TBOX_TEST_ASSERT(changed.full || changed.count > 0);
    tbox_damage_tracker_destroy(tracker);
    failures += controls(cache);
    tbox_arena_destroy(&arena);
    tbox_font_face_cache_destroy(cache);

    resolver_state state = { .full = full, .size = full_size, .allowed = true };
    cache = tbox_font_face_cache_create(ascii, ascii_size, NULL, 0, resolve, &state, NULL);
    TBOX_TEST_REQUIRE(cache != NULL);
    tbox_font_face_cache_register(cache, tbox_string_view_make("ASCII", 5), 400, false, ascii, ascii_size);
    cascade = get(cache, "ASCII");
    TBOX_TEST_REQUIRE(cascade != NULL);
    arena = tbox_arena_create(0);
    TBOX_TEST_ASSERT(shape(&arena, cascade, "\xce\xa9Z", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(state.calls == 1 && state.releases == 1 && !state.bad_query);
    TBOX_TEST_ASSERT(count == 2 && glyphs[0].id != 0 && glyphs[0].font != NULL);
    TBOX_TEST_ASSERT(shape(&arena, cascade, "\xce\xa9Y", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(state.calls == 1); /* matching cache, beyond the whole-run cache */
    TBOX_TEST_ASSERT(shape(&arena, cascade, "\xf4\x8f\xbf\xbfX", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    int calls = state.calls;
    TBOX_TEST_ASSERT(shape(&arena, cascade, "\xf4\x8f\xbf\xbfY", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(state.calls == calls); /* remembered missing glyph */
    TBOX_TEST_ASSERT(tbox_font_face_cache_register(cache, tbox_string_view_make("ASCII", 5), 400, false, full, full_size));
    TBOX_TEST_ASSERT(shape(&arena, cascade, "\xce\xa9Z", TBOX_FONT_DIRECTION_LTR, &glyphs, &count, &width));
    TBOX_TEST_ASSERT(glyphs[0].id != 0 && glyphs[0].font != NULL && state.calls == calls);
    tbox_arena_destroy(&arena);
    tbox_font_face_cache_destroy(cache);
    free(ascii); free(accent); free(mark); free(variant);
    return failures;
}
