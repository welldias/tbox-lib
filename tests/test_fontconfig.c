#include <tbox/font.h>
#include "base/tbox_string.h"
#include "font/tbox_font_fallback.h"
#include "test_support.h"
#include <stdio.h>

static int run(void) {
    int failures = 0;
    tbox_font_source *source = tbox_font_source_fontconfig_create();
    TBOX_TEST_REQUIRE(source != NULL);
    const void *data = NULL;
    size_t size = 0;
    tbox_font_query query = { .family = { "sans-serif", 10 }, .weight = 400, .stretch = 100 };
    if (!tbox_font_source_resolve(source, query, &data, &size)) {
        puts("Fontconfig fallback skipped: no installed fonts");
        tbox_font_source_destroy(source);
        return 0;
    }
    tbox_font_face *primary = tbox_font_face_load(data, size, 16);
    tbox_font_source_release(source);
    if (primary == NULL) {
        puts("Fontconfig fallback skipped: no scalable default face");
        tbox_font_source_destroy(source);
        return 0;
    }
    query.family = tbox_string_view_from_cstr("TboxNonexistentFamily7B6B8B1D");
    data = NULL;
    TBOX_TEST_ASSERT(!tbox_font_source_resolve(source, query, &data, &size));
    TBOX_TEST_ASSERT(data == NULL);
    query.characters = tbox_font_face_has_glyph(primary, 0x3A9) ?
        tbox_string_view_from_cstr("A\xce\xa9\xe2\x80\x8d") : tbox_string_view_from_cstr("A\xe2\x80\x8d");
    query.fallback = true;
    TBOX_TEST_ASSERT(tbox_font_source_resolve(source, query, &data, &size));
    tbox_font_face *fallback = data != NULL ? tbox_font_face_load(data, size, 16) : NULL;
    tbox_font_source_release(source);
    TBOX_TEST_REQUIRE(fallback != NULL);
    TBOX_TEST_ASSERT(tbox_font_supports_cluster(fallback, query.characters, true));
    tbox_font_face_destroy(fallback);
    tbox_font_face_destroy(primary);
    tbox_font_source_destroy(source);
    return failures;
}

int main(void) { return run() != 0; }
