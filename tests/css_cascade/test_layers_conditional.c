#include <string.h>
#include <tbox/css_cascade.h>
#include <tbox/style.h>

#include "base/tbox_string.h"
#include "css_cascade/tbox_css_cascade_internal.h"
#include "css_parser/tbox_css_stylesheet.h"
#include "test_support.h"

int tbox_test_css_layers_conditional_run(void) {
    int failures = 0;
    tbox_html_document *doc = tbox_html_parse("<p>Text</p>", 11);
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    static const struct { const char *first, *second; const char *colors[4]; } cases[] = {
        { "@media(min-width:600px){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","blue","blue","red"} },
        { "@media(min-width:600px){@layer a{p{color:red}}} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","blue","blue","red"} },
        { "@media(min-width:600px){@layer a;} @layer b,a; @layer a{p{color:red!important}} @layer b{p{color:blue!important}}", NULL, {"blue","red","red","blue"} },
        { "@media(min-width:600px){@layer a.x;} @layer a.y,a.x; @layer a.x{p{color:red}} @layer a.y{p{color:blue}}", NULL, {"red","blue","blue","red"} },
        { "@media(min-width:600px){@layer a.x;} @layer b,a; @layer a.x{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","blue","blue","red"} },
        { "@layer a{@media(min-width:600px){@layer x;} @layer y,x; @layer x{p{color:red}} @layer y{p{color:blue}}}", NULL, {"red","blue","blue","red"} },
        { "@media(min-width:600px){@layer {p{color:red!important}}} @layer {p{color:blue!important}}", NULL, {"blue","red","red","blue"} },
        { "@container(min-width:999999px){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"blue","blue","blue","blue"} },
        { "@media(min-width:600px){@container(min-width:999999px){@layer a;}} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","blue","blue","red"} },
        { "@container(min-width:999999px){@media(min-width:600px){@layer a;}} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","blue","blue","red"} },
        { "@supports not (color:red){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","red","red","red"} },
        { "@supports (color:red){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"blue","blue","blue","blue"} },
        { "@media(prefers-reduced-motion:reduce){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","red","blue","blue"} },
        { "@media(min-height:800px){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","red","red","blue"} },
        { "@media(min-width:600px){@media(prefers-reduced-motion:reduce){@layer a;}} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","red","blue","red"} },
        { "@media(min-width:600px),(prefers-reduced-motion:reduce){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"red","blue","blue","blue"} },
        { "@scope (.absent){@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"blue","blue","blue","blue"} },
        { ".absent{@layer a;} @layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", NULL, {"blue","blue","blue","blue"} },
        { "@media(min-width:600px){@layer a;}", "@layer b,a; @layer a{p{color:red}} @layer b{p{color:blue}}", {"red","blue","blue","red"} },
        { "@media(min-width:600px){@layer a.x;}", "@layer a.y,a.x; @layer a.x{p{color:red}} @layer a.y{p{color:blue}}", {"red","blue","blue","red"} },
        { "@media(min-width:600px){@layer a;}", "@layer b,a; @layer a{p{color:red!important}} @layer b{p{color:blue!important}}", {"blue","red","red","blue"} },
        { "@media(min-width:600px){@layer a{p{color:red}}}", NULL, {NULL,"red","red",NULL} },
    };
    static const struct { double width, height; bool motion; } views[] = {
        {400,600,false}, {800,600,false}, {800,600,true}, {400,900,true}, {400,600,false}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_css_stylesheet *a = tbox_css_parse(cases[i].first, strlen(cases[i].first));
        tbox_css_stylesheet *b = cases[i].second != NULL ? tbox_css_parse(cases[i].second, strlen(cases[i].second)) : NULL;
        TBOX_TEST_REQUIRE(a != NULL && (cases[i].second == NULL || b != NULL));
        tbox_css_cascade_source sources[] = {{a,TBOX_CSS_ORIGIN_AUTHOR},{b,TBOX_CSS_ORIGIN_AUTHOR}};
        size_t count = b != NULL ? 2 : 1;
        tbox_arena arena = tbox_arena_create(0);
        const tbox_css_cascade_source *previous = sources;
        for (size_t v = 0; v < sizeof(views) / sizeof(views[0]); v++) {
            double width = views[v].width, height = views[v].height;
            bool motion = views[v].motion;
            const char *expected = cases[i].colors[v % 4];
            /* Reprepare the previous private copies at a different viewport
             * as well as starting from the original immutable sheets. */
            const tbox_css_cascade_source *prepared = tbox_css_cascade_prepare_layers(&arena, previous, count, width, height, motion);
            TBOX_TEST_ASSERT(tbox_css_cascade_prepare_layers(&arena, prepared, count, width, height, motion) == prepared);
            for (int path = 0; path < 2; path++) {
                tbox_css_computed_style style = tbox_css_cascade_resolve_in_viewport(path ? prepared : sources, count, node, width, height, motion, NULL);
                const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
                TBOX_TEST_ASSERT_MSG(expected == NULL ? color == NULL : color != NULL && tbox_string_view_equal_cstr(color->value, expected), cases[i].first);
                tbox_css_computed_style_destroy(&style);
            }
            previous = prepared;
            tbox_style_table table = tbox_style_resolve_tree_in_viewport_with_preferences(&arena, tbox_html_document_root(doc), sources, count, width, height, motion, NULL, 0, NULL);
            const tbox_style *style = tbox_style_table_find(&table, node);
            TBOX_TEST_REQUIRE(style != NULL);
            if (expected != NULL) {
                bool red = strcmp(expected, "red") == 0;
                TBOX_TEST_ASSERT_MSG(style->color.r == (red ? 255 : 0) && style->color.b == (red ? 0 : 255), cases[i].first);
            }
            TBOX_TEST_ASSERT(a->linked_layers == NULL && (b == NULL || b->linked_layers == NULL));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(a);
        tbox_css_stylesheet_destroy(b);
    }
    /* Pseudo-elements use the same effective ordering and keep pointers to
     * the original rules even after the private map arena is destroyed. */
    const char *declaration = "@media(min-width:600px){@layer a;}";
    const char *rules = "@layer b,a; @layer a{p::before{color:red}} @layer b{p::before{color:blue}}";
    tbox_css_stylesheet *a = tbox_css_parse(declaration, strlen(declaration));
    tbox_css_stylesheet *b = tbox_css_parse(rules, strlen(rules));
    TBOX_TEST_REQUIRE(a != NULL && b != NULL);
    tbox_css_cascade_source sources[] = {{a,TBOX_CSS_ORIGIN_AUTHOR},{b,TBOX_CSS_ORIGIN_AUTHOR}};
    for (size_t v = 0; v < 2; v++) {
        tbox_arena arena = tbox_arena_create(0);
        double width = v == 0 ? 400 : 800;
        const tbox_css_cascade_source *prepared = tbox_css_cascade_prepare_layers(&arena, sources, 2, width, 600, false);
        tbox_css_computed_style style = tbox_css_cascade_resolve_pseudo_element_in_viewport(prepared, 2, node, "before", 0, width, 600, false, NULL);
        tbox_arena_destroy(&arena);
        const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
        TBOX_TEST_REQUIRE(color != NULL);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(color->value, v == 0 ? "red" : "blue"));
        bool original = false;
        for (size_t i = 0; i < b->ruleset_count; i++) original |= color->ruleset == &b->rulesets[i];
        TBOX_TEST_ASSERT(original && color->layer_order > 0);
        tbox_css_computed_style_destroy(&style);
    }
    tbox_css_stylesheet_destroy(a);
    tbox_css_stylesheet_destroy(b);
    tbox_html_document_destroy(doc);
    return failures;
}
