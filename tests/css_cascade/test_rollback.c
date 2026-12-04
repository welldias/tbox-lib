#include <string.h>
#include <tbox/css_cascade.h>
#include "base/tbox_string.h"
#include "css_cascade/tbox_css_cascade_internal.h"
#include "test_support.h"

int tbox_test_css_rollback_run(void) {
    int failures = 0;
    static const struct { const char *ua, *user, *author, *inline_style, *color; } cases[] = {
        { "p{color:red}", "p{color:blue}", "p{color:green}", "", "green" },
        { "p{color:red}", "p{color:blue}", "p{color:green;color:revert}", "", "blue" },
        { "p{color:red}", "p{color:blue}", "p{color:revert!important}", "", "blue" },
        { "p{color:red}", "p{color:revert!important}", "p{color:green!important}", "", "red" },
        { "p{color:revert!important}", "p{color:blue}", "p{color:green}", "", "unset" },
        { "p{color:red}", "p{color:blue}", "p{color:green}", "color:revert", "blue" },
        { "p{color:red}", "p{color:blue}", "p{color:green}", "color:revert-layer", "green" },
        { "p{color:red}", "p{color:blue}", "p{color:green!important}", "color:revert-layer!important", "green" },
        { "p{color:red}", "", "@layer a,b; @layer a{p{color:blue}} @layer b{p{color:green;color:revert-layer}}", "", "blue" },
        { "p{color:red}", "", "@layer a,b,c; @layer a{p{color:blue}} @layer b{p{color:revert-layer!important}} @layer c{p{color:green!important}}", "", "blue" },
        { "p{color:red}", "", "@layer a{p{color:blue}} p{color:green;color:ReVeRt-LaYeR}", "", "blue" },
        { "p{color:red}", "", "@layer a{p{color:blue}} @layer b{p{color:revert-layer}} p{color:revert-layer}", "", "blue" },
        { "p{color:red}", "p{color:blue}", "@layer a{p{color:green}} @layer b{p{color:revert}}", "", "blue" },
        { "p{color:red}", "", "p{color:green;color:revert;color:blue}", "", "blue" },
        { "p{color:red}", "", "p{color:revert!important;color:blue}", "", "red" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder html;
        tbox_string_builder_init(&html, &arena, 64);
        tbox_string_builder_append_view(&html, tbox_string_view_from_cstr("<p style='"));
        tbox_string_builder_append_view(&html, tbox_string_view_from_cstr(cases[i].inline_style));
        tbox_string_builder_append_view(&html, tbox_string_view_from_cstr("'>Text</p>"));
        tbox_string_view source = tbox_string_builder_finish(&html);
        tbox_html_document *doc = tbox_html_parse(source.data, source.size);
        tbox_arena_destroy(&arena);
        TBOX_TEST_REQUIRE(doc != NULL);
        tbox_css_stylesheet *ua = tbox_css_parse(cases[i].ua, strlen(cases[i].ua));
        tbox_css_stylesheet *user = tbox_css_parse(cases[i].user, strlen(cases[i].user));
        tbox_css_stylesheet *author = tbox_css_parse(cases[i].author, strlen(cases[i].author));
        TBOX_TEST_REQUIRE(ua != NULL && user != NULL && author != NULL);
        tbox_css_cascade_source sources[] = {{ua,TBOX_CSS_ORIGIN_USER_AGENT},{user,TBOX_CSS_ORIGIN_USER},{author,TBOX_CSS_ORIGIN_AUTHOR}};
        tbox_css_computed_style result = tbox_css_cascade_resolve(sources, 3, tbox_html_document_root(doc)->first_child);
        const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&result, tbox_string_view_from_cstr("color"));
        TBOX_TEST_ASSERT_MSG(color != NULL && tbox_string_view_equal_cstr(color->value, cases[i].color), cases[i].author);
        tbox_css_cascade_history history = tbox_css_cascade_history_of(&result);
        if (i > 0) TBOX_TEST_ASSERT(history.count > 0 && history.items != NULL);
        tbox_css_computed_style_destroy(&result);
        tbox_css_stylesheet_destroy(ua);
        tbox_css_stylesheet_destroy(user);
        tbox_css_stylesheet_destroy(author);
        tbox_html_document_destroy(doc);
    }
    return failures;
}
