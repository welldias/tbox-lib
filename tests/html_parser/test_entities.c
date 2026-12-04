#include <string.h>

#include "base/tbox_string.h"
#include "html_parser/tbox_html_entities.h"
#include "test_support.h"

int tbox_test_html_entities_run(void) {
    int failures = 0;
    static const struct { const char *source; const char *text; const char *attribute; } cases[] = {
        { "&NotEqualTilde;", "\xe2\x89\x82\xcc\xb8", "\xe2\x89\x82\xcc\xb8" },
        { "&fjlig;", "fj", "fj" },
        { "&AMP;&LT;&GT;", "&<>", "&<>" },
        { "&#128;&#x9F;", "\xe2\x82\xac\xc5\xb8", "\xe2\x82\xac\xc5\xb8" },
        { "&#65 &#x42!", "A B!", "A B!" },
        { "&notin; &notit;", "\xe2\x88\x89 \xc2\xacit;", "\xe2\x88\x89 &notit;" },
        { "&copy &copy= &copyx", "\xc2\xa9 \xc2\xa9= \xc2\xa9x", "\xc2\xa9 &copy= &copyx" },
        { "?a=1&not=2&amp;b=3", "?a=1\xc2\xac=2&b=3", "?a=1&not=2&b=3" },
        { "&bogus; &#; &#x;", "&bogus; &#; &#x;", "&bogus; &#; &#x;" },
        { "&#0 &#55296 &#1114112", "\xef\xbf\xbd \xef\xbf\xbd \xef\xbf\xbd", "\xef\xbf\xbd \xef\xbf\xbd \xef\xbf\xbd" },
    };
    tbox_arena arena = tbox_arena_create(0);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_string_view source = tbox_string_view_from_cstr(cases[i].source);
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(tbox_html_decode_entities(&arena, source), cases[i].text), cases[i].source);
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(tbox_html_decode_attribute_entities(&arena, source), cases[i].attribute), cases[i].source);
    }
    /* Exercise every WHATWG spelling, including the ends and prefixes of
     * the sorted index. This catches lookup errors and dropped second
     * codepoints that a few common references would miss. */
    static const struct { const char *name; int first; int second; } references[] = {
#include "html_parser/tbox_html_entities.inc"
    };
    for (size_t i = 0; i < sizeof(references) / sizeof(references[0]); i++) {
        tbox_string_builder input, expected;
        tbox_string_builder_init(&input, &arena, 40);
        tbox_string_builder_append_byte(&input, '&');
        tbox_string_builder_append_view(&input, tbox_string_view_from_cstr(references[i].name));
        tbox_string_builder_init(&expected, &arena, 8);
        tbox_string_builder_append_codepoint(&expected, references[i].first);
        if (references[i].second != 0) tbox_string_builder_append_codepoint(&expected, references[i].second);
        tbox_string_view value = tbox_html_decode_entities(&arena, tbox_string_builder_finish(&input));
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal(value, tbox_string_builder_finish(&expected)), references[i].name);
    }
    tbox_arena_destroy(&arena);
    return failures;
}
