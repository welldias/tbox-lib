#include <string.h>
#include <tbox/css_cascade.h>
#include <tbox/css_selector.h>

#include "base/tbox_string.h"
#include "css_selector/tbox_css_selector_match.h"
#include "test_support.h"

int tbox_test_css_functional_run(void) {
    int failures = 0;
    const char *html = "<main id='root'><section id='a' class='card selected'>"
        "<p id='p1' class='item hot' data-value='a,b'>One</p><p id='p2' class='item'><span id='s1'>Two</span></p>"
        "</section><section id='b' class='card'><p id='p3' class='item'>Three</p></section>"
        "<aside id='c' class='card'>Aside</aside></main>";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *root = tbox_html_document_root(doc);
    static const struct { const char *selector; const char *ids; } cases[] = {
        { ":is(main > section.selected, aside)", "a c" },
        { ":where(main > section.selected, aside)", "a c" },
        { "section:not(.selected, #missing)", "b" },
        { "section:not(main > section.selected)", "b" },
        { "section:not(:not(.selected))", "a" },
        { ":is(section, aside):not(#a)", "b c" },
        { ":is(:unknown, section.selected, :unknown(foo))", "a" },
        { ":where(> .bad, #a, ::before)", "a" },
        { ":is([data-value='a,b'], :not(.hot).item)", "p1 p2 p3" },
        { ":is()", "" },
        { ":where(, :unknown,)", "" },
        { "section:not(:is())", "a b" },
        { "section:has(.hot)", "a" },
        { "section:has(> p > span)", "a" },
        { "section:has(> span)", "" },
        { "section:has(+ section)", "a" },
        { "section:has(+ section > p)", "a" },
        { "section:has(+ section + aside)", "a" },
        { "section:has(+ aside)", "b" },
        { "section:has(~ aside)", "a b" },
        { "#a:has(+ #c)", "" },
        { "#a:has(+ #missing, .hot)", "a" },
        { "section:not(:has(.hot))", "b" },
        { "section:has(:is(:has(.bad), .hot))", "a" },
        { "#p1:has(~ #p2 > span)", "p1" },
        { "#p2:has(+ p)", "" },
        { ":is(section:has(.hot), #c)", "a c" },
        { "p:is(:first-child, :last-child)", "p1 p2 p3" },
        { "section:not(:nth-child(2))", "a" },
        { "p:not(:visited)", "p1 p2 p3" },
        { ":nth-child(2 of section, aside)", "b" },
        { "p:nth-child(2 of .item)", "p2" },
        { "p:nth-last-child(1 of p)", "p2 p3" },
        { ":nth-child(odd of .item, #c)", "p1 p3 c" },
        { "p:nth-child(n of :is())", "" },
        { "p:nth-child(2/**/of/**/.item)", "p2" },
        { "p:nth-child(-n + 1 of section > p)", "p1 p3" },
        { "section:nth-child(1 of :has(.hot))", "a" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_css_selector_query *query = tbox_css_selector_compile(cases[i].selector, strlen(cases[i].selector), NULL);
        TBOX_TEST_REQUIRE(query != NULL);
        tbox_css_selector_node_set set = tbox_css_selector_query_evaluate(query, root);
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder ids;
        tbox_string_builder_init(&ids, &arena, 32);
        for (size_t j = 0; j < set.count; j++) {
            const tbox_html_attribute *id = tbox_html_node_get_attribute(set.items[j], tbox_string_view_from_cstr("id"));
            TBOX_TEST_REQUIRE(id != NULL);
            if (j > 0) tbox_string_builder_append_byte(&ids, ' ');
            tbox_string_builder_append_view(&ids, id->value);
        }
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(tbox_string_builder_finish(&ids), cases[i].ids), cases[i].selector);
        TBOX_TEST_ASSERT(tbox_css_selector_query_first(query, root) == (set.count > 0 ? set.items[0] : NULL));
        tbox_css_selector_node_set_destroy(&set);
        tbox_css_selector_query_destroy(query);
        tbox_arena_destroy(&arena);
    }
    static const char *const invalid[] = {
        ":not()", ":not(.item,)", ":not(:unknown)", ":not(::before)", ":not(> p)",
        ":has()", ":has(> p,)", ":has(:unknown)", ":has(::before)", ":has(:has(p))",
        ":has(:not(:has(p)))", ":not(:nth-child(bogus))", ":not(:first-child())", ":not(:is)",
        ":nth-child(2 of)", ":nth-child(2 of p,)", ":nth-child(2 of :unknown)",
        ":nth-child(2 of ::before)", ":nth-child(2of p)", ":nth-of-type(2 of p)",
        ":nth-child(2 n)", ":nth-child(+ n)", ":nth-child(1 2)", ":nth-child(n 1)",
        ":is", ":where", ":not", ":has", ".a:has b", ":lang", ":nth-child",
        ":first-child()", ":hover(foo)", ":scope()", ":lang()",
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        tbox_css_selector_query *query = tbox_css_selector_compile(invalid[i], strlen(invalid[i]), NULL);
        TBOX_TEST_ASSERT_MSG(query == NULL, invalid[i]);
        tbox_css_selector_query_destroy(query);
    }
    for (size_t depth = 64; depth <= 65; depth++) {
        char input[512];
        size_t size = 0;
        for (size_t i = 0; i < depth; i++) { memcpy(input + size, ":not(", 5); size += 5; }
        memcpy(input + size, ".item", 5); size += 5;
        for (size_t i = 0; i < depth; i++) input[size++] = ')';
        tbox_css_selector_query *query = tbox_css_selector_compile(input, size, NULL);
        TBOX_TEST_ASSERT((query != NULL) == (depth == 64));
        /* None of the nested strings may borrow the input buffer. */
        memset(input, '?', size);
        if (query != NULL) {
            tbox_css_selector_node_set set = tbox_css_selector_query_evaluate(query, root);
            TBOX_TEST_ASSERT(set.count == 3);
            tbox_css_selector_node_set_destroy(&set);
        }
        tbox_css_selector_query_destroy(query);
    }
    /* Scope references inside functions remain references to the scope
     * root, while positional/relational dependencies reach style guards. */
    static const struct { const char *selector; bool root_match; } traces[] = {
        { ":is(:scope, .missing)", true },
        { ":not(:scope)", false },
        { ":is(.missing, :first-child)", false },
        { ":has(.hot)", false },
    };
    const tbox_html_node *main = root->first_child;
    for (size_t i = 0; i < sizeof(traces) / sizeof(traces[0]); i++) {
        char css[128];
        size_t length = strlen(traces[i].selector);
        memcpy(css, traces[i].selector, length);
        memcpy(css + length, "{}", 3);
        tbox_css_stylesheet *sheet = tbox_css_parse(css, length + 2);
        TBOX_TEST_REQUIRE(sheet != NULL && tbox_css_stylesheet_ruleset_count(sheet) == 1);
        const tbox_css_selector *selector = &tbox_css_stylesheet_rulesets(sheet)[0].selectors[0];
        bool contextual = false;
        TBOX_TEST_ASSERT(tbox_css_selector_matches_traced(selector, main, main, &contextual) == traces[i].root_match);
        contextual = false;
        tbox_css_selector_matches_traced(selector, main->first_child, NULL, &contextual);
        if (i >= 2) TBOX_TEST_ASSERT(contextual);
        tbox_css_stylesheet_destroy(sheet);
    }
    /* Complex relative matching must backtrack past a nearer .inner that
     * fails the anchor's child constraint. */
    const char *deep = "<div id='d'><section class='inner'><section class='inner'><span class='leaf'></span></section></section></div>";
    tbox_html_document *nested = tbox_html_parse(deep, strlen(deep));
    const char *relative = "#d:has(> .inner .leaf)";
    tbox_css_selector_node_set set = tbox_css_selector_select(tbox_html_document_root(nested), relative, strlen(relative));
    TBOX_TEST_ASSERT(set.count == 1);
    tbox_css_selector_node_set_destroy(&set);
    tbox_html_document_destroy(nested);

    static const struct { const char *selector; unsigned a, b, c; } specificities[] = {
        { ":is(.item, #absent)", 1, 0, 0 },
        { ":where(#absent).item", 0, 1, 0 },
        { ":not(section > .item, #absent)", 1, 0, 0 },
        { ":is(.item:not(#missing), main p)", 1, 1, 0 },
        { ":is(:unknown#id, .item)", 0, 1, 0 },
        { ":where(#id):has(> p.hot)", 0, 1, 1 },
        { ":has(> #id, p.hot)", 1, 0, 0 },
        { ":is(.item, #missing)::before", 1, 0, 1 },
        { ":is()", 0, 0, 0 },
        { ".item:nth-child(2 of .item, #absent)", 1, 2, 0 },
        { ":nth-last-child(2 of :where(#absent), p)", 0, 1, 1 },
    };
    for (size_t i = 0; i < sizeof(specificities) / sizeof(specificities[0]); i++) {
        char css[128];
        size_t length = strlen(specificities[i].selector);
        memcpy(css, specificities[i].selector, length);
        memcpy(css + length, "{}", 3);
        tbox_css_stylesheet *sheet = tbox_css_parse(css, length + 2);
        TBOX_TEST_REQUIRE(sheet != NULL && tbox_css_stylesheet_ruleset_count(sheet) == 1);
        tbox_css_specificity spec = tbox_css_cascade_specificity(&tbox_css_stylesheet_rulesets(sheet)[0].selectors[0]);
        TBOX_TEST_ASSERT(spec.a == specificities[i].a && spec.b == specificities[i].b && spec.c == specificities[i].c);
        tbox_css_stylesheet_destroy(sheet);
    }
    const char *css = ".item:is(.item, #absent) { color: red; } .item.item { color: blue; }"
        ":where(#p1) { width: 9px; } p { width: 2px; }"
        ":is(:unknown#id, .hot) { height: 9px; } p.hot { height: 2px; }";
    tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
    const tbox_html_node *p1 = main->first_child->first_child;
    tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p1);
    const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
    const tbox_css_resolved_declaration *width = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("width"));
    const tbox_css_resolved_declaration *height = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("height"));
    TBOX_TEST_ASSERT(color != NULL && tbox_string_view_equal_cstr(color->value, "red"));
    TBOX_TEST_ASSERT(width != NULL && tbox_string_view_equal_cstr(width->value, "2px"));
    TBOX_TEST_ASSERT(height != NULL && tbox_string_view_equal_cstr(height->value, "2px"));
    tbox_css_computed_style_destroy(&style);
    tbox_css_stylesheet_destroy(sheet);

    static const struct { const char *selector; bool valid; } supports[] = {
        { "selector(:is(.hot, :unknown))", true }, { "selector(:not(:unknown))", false },
        { "selector(:has(> p + span))", true }, { "selector(:has(:has(p)))", false },
        { "selector(:not(:lang()))", false }, { "selector(:not(:nth-child(2 n)))", false },
        { "selector(:nth-child(2 of .item))", true }, { "selector(:nth-of-type(2 of p))", false },
    };
    for (size_t i = 0; i < sizeof(supports) / sizeof(supports[0]); i++)
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_from_cstr(supports[i].selector)) == supports[i].valid);

    tbox_html_document_destroy(doc);
    return failures;
}
