#include <limits.h>
#include <string.h>
#include <tbox/css_cascade.h>
#include <tbox/css_selector.h>

#include "base/tbox_string.h"
#include "test_support.h"

int tbox_test_css_nesting_run(void) {
    int failures = 0;
    tbox_css_simple_selector legacy = { .kind = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO,
        .name = tbox_string_view_from_cstr("BEFORE") };
    tbox_css_selector legacy_selector = {&legacy, 1};
    tbox_css_specificity legacy_spec = tbox_css_cascade_specificity(&legacy_selector);
    TBOX_TEST_ASSERT(legacy_spec.a == 0 && legacy_spec.b == 0 && legacy_spec.c == 1);
    const char *html = "<div class='outer'><article id='card' class='card hot'><p id='p' class='label' data-symbol='&'>P</p>"
        "<section class='inner'><p id='q' class='label'>Q</p></section></article>"
        "<article id='other' class='card'><p id='r' class='label'>R</p></article></div><p id='outside' class='label' data-symbol='&'>Outside</p>";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *root = tbox_html_document_root(doc);
    const char *ids[] = { "#card", "#p", "#q", "#other", "#r", "#outside" };
    const tbox_html_node *nodes[6];
    for (size_t i = 0; i < 6; i++) {
        tbox_css_selector_query *query = tbox_css_selector_compile(ids[i], strlen(ids[i]), NULL);
        nodes[i] = tbox_css_selector_query_first(query, root);
        tbox_css_selector_query_destroy(query);
        TBOX_TEST_REQUIRE(nodes[i] != NULL);
    }
    static const struct { const char *css; const char *colors[6]; } cases[] = {
        { ".card { .label { color:red; } }", {NULL,"red","red",NULL,"red",NULL} },
        { ".card { > .label { color:red; } }", {NULL,"red",NULL,NULL,"red",NULL} },
        { ".card { &.hot { color:red; } }", {"red",NULL,NULL,NULL,NULL,NULL} },
        { ".card { .outer & { color:red; } }", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".card { :not(&) { color:red; } }", {NULL,"red","red",NULL,"red","red"} },
        { ".card { & > .inner > p { color:red; } }", {NULL,NULL,"red",NULL,NULL,NULL} },
        { ".card { color:red; & { color:blue; } color:green; }", {"green",NULL,NULL,"green",NULL,NULL} },
        { ".card { color:red; @media (min-width:1px) { color:blue; } color:green; }", {"green",NULL,NULL,"green",NULL,NULL} },
        { ".card { @media (min-width:1px) { > p { color:red; } } }", {NULL,"red",NULL,NULL,"red",NULL} },
        { ".card, #absent { p { color:red; } } .card p { color:blue; }", {NULL,"red","red",NULL,"red",NULL} },
        { ".card, #absent {color:red; @media (min-width:1px) {color:blue;} } .card.card {color:green;}", {"green",NULL,NULL,"green",NULL,NULL} },
        { ".card { color:red; :where(&) { color:blue; } }", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".card { &:has(> .inner) { color:red; } }", {"red",NULL,NULL,NULL,NULL,NULL} },
        { ".card { &:nth-child(2 of .card) { color:red; } }", {NULL,NULL,NULL,"red",NULL,NULL} },
        { ".card { & > .inner { > p { color:red; } } }", {NULL,NULL,"red",NULL,NULL,NULL} },
        { ".card { --x:{a:b}; color:red; .label { color:blue; } color:green; }", {"green","blue","blue","green","blue",NULL} },
        { ".card { bogus nonsense; color:red; &b { color:orange; } color:blue; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { ".card { @supports selector(&) { > p { color:red; } } }", {NULL,"red",NULL,NULL,"red",NULL} },
        { ".card { @supports not (color:red) { color:red; } color:blue; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { ".card { @layer low { color:red; } color:blue; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { "@layer a,b; @layer a { .card { @layer inner { color:red; } } } @layer b { .card {color:blue;} }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { ".card { @container (min-width:0px) { color:red; } }", {NULL,NULL,NULL,NULL,NULL,NULL} },
        { ".card { color:red; @starting-style { color:blue; } }", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".card { :is(:unknown(&), .label) { color:red; } }", {NULL,"red","red",NULL,"red","red"} },
        { ".card { [data-symbol='&'] { color:red; } }", {NULL,"red",NULL,NULL,NULL,NULL} },
        { ".card { p:first-child { color:red; } }", {NULL,"red","red",NULL,"red",NULL} },
        { ".card { :is(&.hot, #outside) { color:red; } }", {"red",NULL,NULL,NULL,NULL,"red"} },
        { ".card { + & {color:red;} }", {NULL,NULL,NULL,"red",NULL,NULL} },
        { ".card { @font-face {font-family:x;} @keyframes x {to{color:red;}} color:blue; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { "@scope (.outer) { & > .card { color:red; } }", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".outer { @scope (.card) { > p {color:red;} } }", {NULL,"red",NULL,NULL,"red",NULL} },
        { ".card { @scope (&) { :scope {color:red;} } }", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".card { @scope (&.hot) { color:red; } }", {"red",NULL,NULL,NULL,NULL,NULL} },
        { ".card { @scope (& > .inner) to (& > .label) { color:red; & > p {color:blue;} } }", {NULL,NULL,NULL,NULL,NULL,NULL} },
        { ".outer { @scope (> .card) to (> .inner) { color:blue; p {color:red;} } }", {"blue","red",NULL,"blue","red",NULL} },
        { ".outer { @scope (.card) { p { @scope (&) {color:red;} } } }", {NULL,"red","red",NULL,"red",NULL} },
        { ".card { @scope (&) { @media screen {color:red;} & {color:blue;} color:green;} }", {"green",NULL,NULL,"green",NULL,NULL} },
        { ".card { @scope (&) { &.hot {color:red;} } &.hot {color:blue;} }", {"blue",NULL,NULL,NULL,NULL,NULL} },
        { ".card { @scope (&) { :scope {color:red;} } } .card {color:blue;}", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".card { @scope (&) { color:red; } } :where(.card) {color:blue;}", {"red",NULL,NULL,"red",NULL,NULL} },
        { ".card { @scope (&) { color:red; } } .card {color:blue;}", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { ".card { @scope (&) { & > p {color:red;} } .label {color:blue;} }", {NULL,"blue","blue",NULL,"blue",NULL} },
        { "@scope (.outer) { .card { @scope (&) to (.inner) { & > p {color:red;} } } }", {NULL,"red",NULL,NULL,"red",NULL} },
        { ".card { @scope (&::before) {color:red;} color:blue; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { ".card { @scope (&, :unknown) {color:red;} color:blue; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
        { ".card { @scope (&) to (&) {color:red;} }", {"red",NULL,NULL,"red",NULL,NULL} },
        { "@scope (.outer) { > .card {color:red;} }", {"red",NULL,NULL,"red",NULL,NULL} },
        { "@scope (.outer) { @scope (> .card) to (> .inner) {p {color:red;}} }", {NULL,"red",NULL,NULL,"red",NULL} },

        { "@scope (.outer) { > .card {color:red;} } .card {color:blue;}", {"red",NULL,NULL,"red",NULL,NULL} },
        { "@scope (.outer) { color:red; .card {color:blue;} color:green; }", {"blue",NULL,NULL,"blue",NULL,NULL} },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_css_stylesheet *sheet = tbox_css_parse(cases[i].css, strlen(cases[i].css));
        TBOX_TEST_REQUIRE(sheet != NULL);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        for (size_t j = 0; j < 6; j++) {
            tbox_css_computed_style style = tbox_css_cascade_resolve_in_viewport(&source, 1, nodes[j], 800, 600, false, NULL);
            const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
            TBOX_TEST_ASSERT_MSG(cases[i].colors[j] == NULL ? color == NULL : color != NULL && tbox_string_view_equal_cstr(color->value, cases[i].colors[j]), cases[i].css);
            tbox_css_computed_style_destroy(&style);
        }
        tbox_css_stylesheet_destroy(sheet);
    }
    static const struct { const char *css; const char *element, *pseudo; } pseudos[] = {
        { ".card { &::before {color:red;} }", NULL, "red" },
        { ".card,.card::before {color:red; @media (min-width:1px) {color:blue;} color:green;}", "green", "green" },
        { ".card::before { @media (min-width:1px) {color:blue;} & {color:red;} }", NULL, "blue" },
        { ".card::before { .label {color:red;} }", NULL, NULL },
    };
    for (size_t i = 0; i < sizeof(pseudos) / sizeof(pseudos[0]); i++) {
        tbox_css_stylesheet *sheet = tbox_css_parse(pseudos[i].css, strlen(pseudos[i].css));
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        for (int pseudo = 0; pseudo < 2; pseudo++) {
            tbox_css_computed_style style = pseudo ? tbox_css_cascade_resolve_pseudo_element_in_viewport(&source, 1, nodes[0], "before", 0, 800, 600, false, NULL) :
                tbox_css_cascade_resolve_in_viewport(&source, 1, nodes[0], 800, 600, false, NULL);
            const char *expected = pseudo ? pseudos[i].pseudo : pseudos[i].element;
            const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
            TBOX_TEST_ASSERT_MSG(expected == NULL ? color == NULL : color != NULL && tbox_string_view_equal_cstr(color->value, expected), pseudos[i].css);
            tbox_css_computed_style_destroy(&style);
        }
        tbox_css_stylesheet_destroy(sheet);
    }
    /* Repeated '&' shares a DAG. Specificity saturates, and memoized
     * matching must finish without expanding 2^48 parent references. */
    char deep[1024];
    size_t size = 0;
    memcpy(deep, ".card{", 6); size = 6;
    for (size_t i = 0; i < 48; i++) { memcpy(deep + size, "&&{", 3); size += 3; }
    memcpy(deep + size, "color:red;", 10); size += 10;
    for (size_t i = 0; i < 49; i++) deep[size++] = '}';
    tbox_css_stylesheet *sheet = tbox_css_parse(deep, size);
    TBOX_TEST_REQUIRE(sheet != NULL && tbox_css_stylesheet_ruleset_count(sheet) == 49);
    memset(deep, '?', size);
    const tbox_css_ruleset *rules = tbox_css_stylesheet_rulesets(sheet);
    tbox_css_specificity spec = tbox_css_cascade_specificity(&rules[48].selectors[0]);
    TBOX_TEST_ASSERT(spec.a == 0 && spec.b == UINT_MAX && spec.c == 0);
    tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, nodes[0]);
    const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
    TBOX_TEST_ASSERT(color != NULL && tbox_string_view_equal_cstr(color->value, "red"));
    tbox_css_computed_style_destroy(&style);
    tbox_css_stylesheet_destroy(sheet);
    const char *starting = ".card { color:red; @starting-style {color:blue;} }";
    sheet = tbox_css_parse(starting, strlen(starting));
    tbox_css_cascade_source source = {sheet,TBOX_CSS_ORIGIN_AUTHOR};
    style = tbox_css_cascade_resolve_starting_style_in_viewport(&source, 1, nodes[0], 800, 600, false, NULL);
    color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
    TBOX_TEST_ASSERT(color != NULL && tbox_string_view_equal_cstr(color->value, "blue"));
    tbox_css_computed_style_destroy(&style);
    tbox_css_stylesheet_destroy(sheet);

    /* An over-deep block is skipped without consuming the following rule. */
    size = 0;
    memcpy(deep, ".card{", 6); size = 6;
    for (size_t i = 0; i < 80; i++) { memcpy(deep + size, "&&{", 3); size += 3; }
    memcpy(deep + size, "color:red;", 10); size += 10;
    for (size_t i = 0; i < 81; i++) deep[size++] = '}';
    memcpy(deep + size, "#outside{color:blue;}", 21); size += 21;
    sheet = tbox_css_parse(deep, size);
    TBOX_TEST_REQUIRE(sheet != NULL);
    style = tbox_css_cascade_resolve_stylesheet(sheet, nodes[5]);
    color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
    TBOX_TEST_ASSERT(color != NULL && tbox_string_view_equal_cstr(color->value, "blue"));
    tbox_css_computed_style_destroy(&style);
    tbox_css_stylesheet_destroy(sheet);
    tbox_html_document_destroy(doc);
    return failures;
}
