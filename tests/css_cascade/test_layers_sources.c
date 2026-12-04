#include <string.h>
#include <tbox/css_cascade.h>
#include <tbox/style.h>

#include "base/tbox_string.h"
#include "css_cascade/tbox_css_cascade_internal.h"
#include "css_parser/tbox_css_stylesheet.h"
#include "test_support.h"

int tbox_test_css_layers_sources_run(void) {
    int failures = 0;
    tbox_html_document *doc = tbox_html_parse("<p id='x'>Text</p>", 18);
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    static const struct { const char *first, *second, *color; } cases[] = {
        { "@layer base,theme;", "@layer theme {p{color:red}} @layer base {p{color:blue}}", "red" },
        { "@layer base,theme; @layer theme {p{color:red}}", "@layer theme {p{color:blue}} @layer base {p{color:green}}", "blue" },
        { "@layer base,theme;", "@layer theme {p{color:red!important}} @layer base {p{color:blue!important}}", "blue" },
        { "@layer a {p{color:red}}", "@layer b {p{color:blue}}", "blue" },
        { "@layer a {p{color:red!important}}", "@layer b {p{color:blue!important}}", "red" },
        { "@layer a {p{color:red}}", "@layer a.b {p{color:blue}}", "red" },
        { "@layer a {p{color:red!important}}", "@layer a.b {p{color:blue!important}}", "blue" },
        { "@layer a.x,a.y;", "@layer a.y {p{color:red}} @layer a.x {p{color:blue}}", "red" },
        { "@layer {p{color:red}}", "@layer {p{color:blue}}", "blue" },
        { "@layer {p{color:red!important}}", "@layer {p{color:blue!important}}", "red" },
        { "@layer {@layer x {p{color:red}}}", "@layer {@layer x {p{color:blue}}}", "blue" },
        { "@layer a {@layer {p{color:red}}}", "@layer a {@layer {p{color:blue}}}", "blue" },
        { "@layer a {@layer {p{color:red!important}}}", "@layer a {@layer {p{color:blue!important}}}", "red" },
        { "@layer a,A; @layer A {p{color:red}}", "@layer a {p{color:blue}}", "red" },
        { "@layer last,first;", "@layer first {p{color:red}} @layer last {p{color:blue}}", "red" },
        { "@layer base,theme; @layer theme {p{color:red}}", "@layer base {#x{color:blue}}", "red" },
        { "@layer a {p{color:red}}", "p{color:blue}", "blue" },
        { "@layer a {p{color:red!important}}", "p{color:blue!important}", "red" },
        { "@layer a; p{color:red}", "@layer a{p{color:blue}}", "red" },
        { "", "@layer a{p{color:blue}}", "blue" },
        { "@layer a{p{color:red}}", "", "red" },
        { "@layer a,b;", "@layer b {p{&{color:red}}} @layer a{p{color:blue}}", "red" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_css_stylesheet *a = tbox_css_parse(cases[i].first, strlen(cases[i].first));
        tbox_css_stylesheet *b = tbox_css_parse(cases[i].second, strlen(cases[i].second));
        TBOX_TEST_REQUIRE(a != NULL && b != NULL);
        tbox_css_cascade_source sources[] = {{a, TBOX_CSS_ORIGIN_AUTHOR}, {NULL, TBOX_CSS_ORIGIN_USER}, {b, TBOX_CSS_ORIGIN_AUTHOR}};
        tbox_arena arena = tbox_arena_create(0);
        const tbox_css_cascade_source *prepared = tbox_css_cascade_prepare_layers(&arena, sources, 3, 0, 0, false);
        for (int path = 0; path < 2; path++) {
            tbox_css_computed_style style = tbox_css_cascade_resolve(path ? prepared : sources, 3, node);
            const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
            TBOX_TEST_ASSERT_MSG(color != NULL && tbox_string_view_equal_cstr(color->value, cases[i].color), cases[i].second);
            bool original_rule = false;
            for (size_t r = 0; r < a->ruleset_count; r++) original_rule |= color != NULL && color->ruleset == &a->rulesets[r];
            for (size_t r = 0; r < b->ruleset_count; r++) original_rule |= color != NULL && color->ruleset == &b->rulesets[r];
            TBOX_TEST_ASSERT(original_rule);
            tbox_css_computed_style_destroy(&style);
        }
        tbox_style_table table = tbox_style_resolve_tree(&arena, tbox_html_document_root(doc), sources, 3);
        const tbox_style *resolved = tbox_style_table_find(&table, node);
        TBOX_TEST_REQUIRE(resolved != NULL);
        if (strcmp(cases[i].color, "red") == 0) TBOX_TEST_ASSERT(resolved->color.r == 255 && resolved->color.b == 0);
        else if (strcmp(cases[i].color, "blue") == 0) TBOX_TEST_ASSERT(resolved->color.r == 0 && resolved->color.b == 255);
        TBOX_TEST_ASSERT(a->linked_layers == NULL && b->linked_layers == NULL);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(a);
        tbox_css_stylesheet_destroy(b);
    }
    /* Reuse the same immutable sheets in another order and origin. */
    const char *one = "@layer base,theme; @layer theme{p{color:red}}";
    const char *two = "@layer theme{p{color:blue}} @layer base{p{color:green}}";
    tbox_css_stylesheet *a = tbox_css_parse(one, strlen(one)), *b = tbox_css_parse(two, strlen(two));
    TBOX_TEST_REQUIRE(a != NULL && b != NULL);
    unsigned rank_a = a->rulesets[0].layer, rank_b = b->rulesets[0].layer;
    tbox_css_cascade_source orders[][2] = {
        {{a, TBOX_CSS_ORIGIN_AUTHOR},{b,TBOX_CSS_ORIGIN_AUTHOR}},
        {{b, TBOX_CSS_ORIGIN_AUTHOR},{a,TBOX_CSS_ORIGIN_AUTHOR}},
        {{a, TBOX_CSS_ORIGIN_AUTHOR},{b,TBOX_CSS_ORIGIN_USER}},
    };
    const char *expected[] = {"blue", "green", "red"};
    for (size_t i = 0; i < 3; i++) {
        tbox_css_computed_style style = tbox_css_cascade_resolve(orders[i], 2, node);
        const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
        TBOX_TEST_ASSERT(color != NULL && tbox_string_view_equal_cstr(color->value, expected[i]));
        tbox_css_computed_style_destroy(&style);
        TBOX_TEST_ASSERT(a->rulesets[0].layer == rank_a && b->rulesets[0].layer == rank_b);
    }
    tbox_css_stylesheet_destroy(a); tbox_css_stylesheet_destroy(b);
    /* A user's empty layer declarations cannot order author layers. */
    one = "@layer a,b;";
    two = "@layer b{p{color:red}}";
    tbox_css_stylesheet *user = tbox_css_parse(one, strlen(one));
    a = tbox_css_parse(two, strlen(two));
    const char *last = "@layer a{p{color:blue}}";
    b = tbox_css_parse(last, strlen(last));
    tbox_css_cascade_source origins[] = {{user,TBOX_CSS_ORIGIN_USER},{a,TBOX_CSS_ORIGIN_AUTHOR},{b,TBOX_CSS_ORIGIN_AUTHOR}};
    tbox_css_computed_style isolated = tbox_css_cascade_resolve(origins, 3, node);
    const tbox_css_resolved_declaration *author = tbox_css_computed_style_find(&isolated, tbox_string_view_from_cstr("color"));
    TBOX_TEST_ASSERT(author != NULL && tbox_string_view_equal_cstr(author->value, "blue"));
    tbox_css_computed_style_destroy(&isolated);
    tbox_css_stylesheet_destroy(user); tbox_css_stylesheet_destroy(a); tbox_css_stylesheet_destroy(b);
    /* The same rank map applies to pseudo-element cascades. */
    one = "@layer base,theme;";
    two = "@layer theme{p::before{color:red}} @layer base{p::before{color:blue}}";
    a = tbox_css_parse(one, strlen(one)); b = tbox_css_parse(two, strlen(two));
    tbox_css_cascade_source sources[] = {{a,TBOX_CSS_ORIGIN_AUTHOR},{b,TBOX_CSS_ORIGIN_AUTHOR}};
    tbox_css_computed_style style = tbox_css_cascade_resolve_pseudo_element(sources, 2, node, "before");
    const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
    TBOX_TEST_ASSERT(color != NULL && tbox_string_view_equal_cstr(color->value, "red") && color->layer_order > 0);
    tbox_css_computed_style_destroy(&style);
    tbox_css_stylesheet_destroy(a); tbox_css_stylesheet_destroy(b);
    tbox_html_document_destroy(doc);
    return failures;
}
