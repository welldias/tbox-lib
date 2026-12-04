#include <tbox/css_cascade.h>

#include <stdio.h>
#include <string.h>

#include "test_support.h"

static bool text_eq(tbox_string_view view, const char *expected) {
    size_t expected_len = strlen(expected);
    return view.size == expected_len && memcmp(view.data, expected, expected_len) == 0;
}

static tbox_string_view view_cstr(const char *s) {
    return tbox_string_view_make(s, strlen(s));
}

static tbox_html_document *parse_html_cstr(const char *html) {
    return tbox_html_parse(html, strlen(html));
}

static tbox_css_stylesheet *parse_css_cstr(const char *css) {
    return tbox_css_parse(css, strlen(css));
}

static const tbox_css_resolved_declaration *find_cstr(const tbox_css_computed_style *style, const char *property) {
    return tbox_css_computed_style_find(style, view_cstr(property));
}

int tbox_test_css_scope_run(void);
int tbox_test_css_nesting_run(void);
int tbox_test_css_layers_sources_run(void);
int tbox_test_css_layers_conditional_run(void);
int tbox_test_css_rollback_run(void);

int tbox_test_css_cascade_run(void) {
    int failures = tbox_test_css_scope_run() + tbox_test_css_nesting_run() + tbox_test_css_layers_sources_run() + tbox_test_css_layers_conditional_run() + tbox_test_css_rollback_run();

    /* 1: distinct properties from different rulesets coexist in the result. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p class=\"lead\">x</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("p { color: red; } .lead { font-weight: bold; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        TBOX_TEST_ASSERT(style.count == 2);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "red"));
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "font-weight")->value, "bold"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 2: same property, different specificity (ID beats type), in both source orders. */
    {
        tbox_html_document *doc = parse_html_cstr("<p id=\"x\">a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        tbox_css_stylesheet *sheet_a   = parse_css_cstr("p { color: red; } #x { color: blue; }");
        tbox_css_computed_style style_a = tbox_css_cascade_resolve_stylesheet(sheet_a, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style_a, "color")->value, "blue"));
        tbox_css_computed_style_destroy(&style_a);
        tbox_css_stylesheet_destroy(sheet_a);

        tbox_css_stylesheet *sheet_b   = parse_css_cstr("#x { color: blue; } p { color: red; }");
        tbox_css_computed_style style_b = tbox_css_cascade_resolve_stylesheet(sheet_b, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style_b, "color")->value, "blue"));
        tbox_css_computed_style_destroy(&style_b);
        tbox_css_stylesheet_destroy(sheet_b);

        tbox_html_document_destroy(doc);
    }

    /* 3: same specificity ties by source order, between rulesets and within one ruleset. */
    {
        tbox_html_document *doc = parse_html_cstr("<p>a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        tbox_css_stylesheet *between   = parse_css_cstr("p { color: red; } p { color: blue; }");
        tbox_css_computed_style style1 = tbox_css_cascade_resolve_stylesheet(between, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style1, "color")->value, "blue"));
        tbox_css_computed_style_destroy(&style1);
        tbox_css_stylesheet_destroy(between);

        tbox_css_stylesheet *within    = parse_css_cstr("p { color: red; color: green; }");
        tbox_css_computed_style style2 = tbox_css_cascade_resolve_stylesheet(within, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style2, "color")->value, "green"));
        tbox_css_computed_style_destroy(&style2);
        tbox_css_stylesheet_destroy(within);

        tbox_html_document_destroy(doc);
    }

    /* 4: !important beats higher specificity, whichever position it's declared in. */
    {
        tbox_html_document *doc = parse_html_cstr("<p id=\"x\">a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        tbox_css_stylesheet *sheet_a   = parse_css_cstr("#x { color: blue; } p { color: red !important; }");
        tbox_css_computed_style style_a = tbox_css_cascade_resolve_stylesheet(sheet_a, p);
        const tbox_css_resolved_declaration *color_a = find_cstr(&style_a, "color");
        TBOX_TEST_ASSERT(color_a != NULL && text_eq(color_a->value, "red") && color_a->important);
        tbox_css_computed_style_destroy(&style_a);
        tbox_css_stylesheet_destroy(sheet_a);

        tbox_css_stylesheet *sheet_b   = parse_css_cstr("p { color: red !important; color: blue; }");
        tbox_css_computed_style style_b = tbox_css_cascade_resolve_stylesheet(sheet_b, p);
        const tbox_css_resolved_declaration *color_b = find_cstr(&style_b, "color");
        TBOX_TEST_ASSERT(color_b != NULL && text_eq(color_b->value, "red") && color_b->important);
        tbox_css_computed_style_destroy(&style_b);
        tbox_css_stylesheet_destroy(sheet_b);

        tbox_html_document_destroy(doc);
    }

    /* 5: a comma-separated branch's own specificity decides, not the first branch of the group. */
    {
        tbox_html_document *doc    = parse_html_cstr("<h1 class=\"title\">a</h1>");
        const tbox_html_node *h1   = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("h1 { color: red; } span, h1.title { color: blue; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, h1);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "blue"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 6: :first-child/:last-child contribute to specificity bucket b. */
    {
        tbox_html_document *doc     = parse_html_cstr("<ul><li>a</li><li>b</li></ul>");
        const tbox_html_node *ul    = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *li1   = ul->first_child;
        const tbox_html_node *li2   = li1->next_sibling;
        tbox_css_stylesheet *sheet  = parse_css_cstr("li { color: black; } li:first-child { color: red; }");

        tbox_css_computed_style style1 = tbox_css_cascade_resolve_stylesheet(sheet, li1);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style1, "color")->value, "red"));
        tbox_css_computed_style_destroy(&style1);

        tbox_css_computed_style style2 = tbox_css_cascade_resolve_stylesheet(sheet, li2);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style2, "color")->value, "black"));
        tbox_css_computed_style_destroy(&style2);

        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 7: the universal selector contributes no specificity at all. */
    {
        tbox_html_document *doc     = parse_html_cstr("<p>a</p><span>b</span>");
        const tbox_html_node *p     = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *span  = p->next_sibling;
        tbox_css_stylesheet *sheet  = parse_css_cstr("* { color: black; } p { color: red; }");

        tbox_css_computed_style style_p = tbox_css_cascade_resolve_stylesheet(sheet, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style_p, "color")->value, "red"));
        tbox_css_computed_style_destroy(&style_p);

        tbox_css_computed_style style_span = tbox_css_cascade_resolve_stylesheet(sheet, span);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style_span, "color")->value, "black"));
        tbox_css_computed_style_destroy(&style_span);

        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 8: specificity sums the entire selector chain, not just the last compound. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div class=\"a\"><span id=\"b\">x</span></div>");
        const tbox_html_node *div  = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *span = div->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("div.a > span#b { color: purple; } span { color: red; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, span);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "purple"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 9: tbox_css_cascade_specificity, one simple selector kind at a time. */
    {
        struct {
            const char *selector_text;
            unsigned int a, b, c;
        } cases[] = {
            {"div",           0, 0, 1},
            {"#id",           1, 0, 0},
            {".cls",          0, 1, 0},
            {"[attr]",        0, 1, 0},
            {":first-child",  0, 1, 0},
            {":hover",        0, 1, 0}, /* unknown pseudo -- classified as pseudo-class */
            {":before",       0, 0, 1}, /* known pseudo-element name */
            {"p::after",      0, 0, 2},
            {"li::marker",    0, 0, 2},
            {"*",             0, 0, 0},
        };

        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            char css[64];
            snprintf(css, sizeof(css), "%s { color: red; }", cases[i].selector_text);
            tbox_css_stylesheet *sheet = parse_css_cstr(css);
            TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(sheet) == 1);

            const tbox_css_selector *selector = &tbox_css_stylesheet_rulesets(sheet)[0].selectors[0];
            tbox_css_specificity spec         = tbox_css_cascade_specificity(selector);
            TBOX_TEST_ASSERT(spec.a == cases[i].a && spec.b == cases[i].b && spec.c == cases[i].c);

            tbox_css_stylesheet_destroy(sheet);
        }

        /* combinator chain: contributions sum across every compound. */
        tbox_css_stylesheet *sheet        = parse_css_cstr("div.a > span#b { color: red; }");
        const tbox_css_selector *selector = &tbox_css_stylesheet_rulesets(sheet)[0].selectors[0];
        tbox_css_specificity spec         = tbox_css_cascade_specificity(selector);
        TBOX_TEST_ASSERT(spec.a == 1 && spec.b == 1 && spec.c == 2);
        tbox_css_stylesheet_destroy(sheet);

        TBOX_TEST_ASSERT(tbox_css_cascade_specificity(NULL).a == 0);
    }

    /* 10: tbox_css_cascade_strip_important. */
    {
        struct {
            const char *input;
            const char *expected_value;
            bool expected_important;
        } cases[] = {
            {"red",                  "red",           false},
            {"red !important",       "red",           true},
            {"red!important",        "red",           true},
            {"red ! IMPORTANT",      "red",           true},
            {"red   !   important",  "red",           true},
            {"veryimportant",        "veryimportant", false},
            {"!important",           "",              true},
            {"",                     "",              false},
        };

        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            bool important          = false;
            tbox_string_view result = tbox_css_cascade_strip_important(view_cstr(cases[i].input), &important);
            TBOX_TEST_ASSERT(text_eq(result, cases[i].expected_value));
            TBOX_TEST_ASSERT(important == cases[i].expected_important);
        }
    }

    /* 11: NULL-safety. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>a</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("p { color: red; }");

        tbox_css_computed_style empty1 = tbox_css_cascade_resolve(NULL, 0, p);
        TBOX_TEST_ASSERT(empty1.count == 0);
        tbox_css_computed_style_destroy(&empty1);

        tbox_css_computed_style empty2 = tbox_css_cascade_resolve_stylesheet(NULL, p);
        TBOX_TEST_ASSERT(empty2.count == 0);
        tbox_css_computed_style_destroy(&empty2);

        tbox_css_cascade_source one_source = {.stylesheet = sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR};
        tbox_css_computed_style empty3     = tbox_css_cascade_resolve(&one_source, 1, NULL);
        TBOX_TEST_ASSERT(empty3.count == 0);
        tbox_css_computed_style_destroy(&empty3);

        tbox_css_cascade_source sources_with_null[] = {
            {.stylesheet = NULL,  .origin = TBOX_CSS_ORIGIN_AUTHOR},
            {.stylesheet = sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR},
        };
        tbox_css_computed_style style = tbox_css_cascade_resolve(sources_with_null, 2, p);
        TBOX_TEST_ASSERT(style.count == 1);
        tbox_css_computed_style_destroy(&style);

        TBOX_TEST_ASSERT(tbox_css_computed_style_find(NULL, view_cstr("color")) == NULL);

        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 12: tbox_css_computed_style_find is ASCII case-insensitive. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>a</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("p { color: red; }");

        tbox_css_computed_style style        = tbox_css_cascade_resolve_stylesheet(sheet, p);
        const tbox_css_resolved_declaration *found = tbox_css_computed_style_find(&style, view_cstr("COLOR"));
        TBOX_TEST_ASSERT(found != NULL && text_eq(found->value, "red"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 13: origin dominates specificity -- a low-specificity author rule beats a
     * high-specificity user-agent rule. */
    {
        tbox_html_document *doc = parse_html_cstr("<p id=\"x\">a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        tbox_css_stylesheet *ua_sheet     = parse_css_cstr("#x { color: blue; }");
        tbox_css_stylesheet *author_sheet = parse_css_cstr("* { color: red; }");

        tbox_css_cascade_source sources[] = {
            {.stylesheet = ua_sheet,     .origin = TBOX_CSS_ORIGIN_USER_AGENT},
            {.stylesheet = author_sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR},
        };
        tbox_css_computed_style style = tbox_css_cascade_resolve(sources, 2, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "red"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(ua_sheet);
        tbox_css_stylesheet_destroy(author_sheet);
        tbox_html_document_destroy(doc);
    }

    /* 14: author !important beats author normal; user !important beats author !important. */
    {
        tbox_html_document *doc = parse_html_cstr("<p id=\"x\">a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        {
            tbox_css_stylesheet *sheet     = parse_css_cstr("#x { color: blue; } p { color: red !important; }");
            tbox_css_computed_style style  = tbox_css_cascade_resolve_stylesheet(sheet, p);
            TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "red"));
            tbox_css_computed_style_destroy(&style);
            tbox_css_stylesheet_destroy(sheet);
        }

        {
            tbox_css_stylesheet *author_sheet = parse_css_cstr("p { color: red !important; }");
            tbox_css_stylesheet *user_sheet   = parse_css_cstr("p { color: green !important; }");
            tbox_css_cascade_source sources[] = {
                {.stylesheet = author_sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR},
                {.stylesheet = user_sheet,   .origin = TBOX_CSS_ORIGIN_USER},
            };
            tbox_css_computed_style style = tbox_css_cascade_resolve(sources, 2, p);
            TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "green"));
            tbox_css_computed_style_destroy(&style);
            tbox_css_stylesheet_destroy(author_sheet);
            tbox_css_stylesheet_destroy(user_sheet);
        }

        tbox_html_document_destroy(doc);
    }

    /* 15: user-agent !important beats everything, including user !important --
     * the CSS Cascading Level 4 extension this module adopts. */
    {
        tbox_html_document *doc = parse_html_cstr("<p>a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        tbox_css_stylesheet *ua_sheet     = parse_css_cstr("p { color: black !important; }");
        tbox_css_stylesheet *user_sheet   = parse_css_cstr("p { color: green !important; }");
        tbox_css_stylesheet *author_sheet = parse_css_cstr("p { color: red !important; }");

        tbox_css_cascade_source sources[] = {
            {.stylesheet = author_sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR},
            {.stylesheet = user_sheet,   .origin = TBOX_CSS_ORIGIN_USER},
            {.stylesheet = ua_sheet,     .origin = TBOX_CSS_ORIGIN_USER_AGENT},
        };
        tbox_css_computed_style style = tbox_css_cascade_resolve(sources, 3, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "black"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(ua_sheet);
        tbox_css_stylesheet_destroy(user_sheet);
        tbox_css_stylesheet_destroy(author_sheet);
        tbox_html_document_destroy(doc);
    }

    /* 16: multiple stylesheets of the same origin concatenate -- the one later
     * in the `sources` array wins a tie. */
    {
        tbox_html_document *doc = parse_html_cstr("<p>a</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;

        tbox_css_stylesheet *first_sheet  = parse_css_cstr("p { color: red; }");
        tbox_css_stylesheet *second_sheet = parse_css_cstr("p { color: blue; }");

        tbox_css_cascade_source sources[] = {
            {.stylesheet = first_sheet,  .origin = TBOX_CSS_ORIGIN_AUTHOR},
            {.stylesheet = second_sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR},
        };
        tbox_css_computed_style style = tbox_css_cascade_resolve(sources, 2, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "blue"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(first_sheet);
        tbox_css_stylesheet_destroy(second_sheet);
        tbox_html_document_destroy(doc);
    }

    /* 17: tbox_css_cascade_resolve_stylesheet matches the general form with one AUTHOR source. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p id=\"x\" class=\"lead\">a</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("p { color: red; } #x { color: blue; } .lead { font-weight: bold; }");

        tbox_css_computed_style via_convenience = tbox_css_cascade_resolve_stylesheet(sheet, p);

        tbox_css_cascade_source source        = {.stylesheet = sheet, .origin = TBOX_CSS_ORIGIN_AUTHOR};
        tbox_css_computed_style via_general    = tbox_css_cascade_resolve(&source, 1, p);

        TBOX_TEST_ASSERT(via_convenience.count == via_general.count);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&via_convenience, "color")->value, "blue"));
        TBOX_TEST_ASSERT(text_eq(find_cstr(&via_general, "color")->value, "blue"));
        TBOX_TEST_ASSERT(text_eq(find_cstr(&via_convenience, "font-weight")->value, "bold"));
        TBOX_TEST_ASSERT(text_eq(find_cstr(&via_general, "font-weight")->value, "bold"));

        tbox_css_computed_style_destroy(&via_convenience);
        tbox_css_computed_style_destroy(&via_general);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 18: style="" inline, no stylesheet at all -- resolves straight from the
     * attribute. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p style=\"color: red;\">x</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        const tbox_css_resolved_declaration *color = find_cstr(&style, "color");
        TBOX_TEST_ASSERT(color != NULL && text_eq(color->value, "red") && color->origin == TBOX_CSS_ORIGIN_AUTHOR_INLINE);

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 19: style="" inline beats an author rule of the highest possible
     * per-selector specificity (an ID selector). */
    {
        tbox_html_document *doc    = parse_html_cstr("<p id=\"x\" style=\"color: red;\">x</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("#x { color: blue; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "red"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 20: style="" inline !important beats an author !important rule of a
     * strong selector. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p id=\"x\" style=\"color: red !important;\">x</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("#x { color: blue !important; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        const tbox_css_resolved_declaration *color = find_cstr(&style, "color");
        TBOX_TEST_ASSERT(color != NULL && text_eq(color->value, "red") && color->important);

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 21: regression -- a <p> with no style="" attribute at all resolves
     * exactly as before. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p id=\"x\">x</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("#x { color: blue; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "blue"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 22: regression -- style="" present but empty contributes nothing, same
     * as not having the attribute at all. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p id=\"x\" style=\"\">x</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("#x { color: blue; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        TBOX_TEST_ASSERT(style.count == 1);
        TBOX_TEST_ASSERT(text_eq(find_cstr(&style, "color")->value, "blue"));

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 23: regression for a real use-after-free -- style="" inline on a node
     * that ALSO has several other winning declarations from an author
     * stylesheet (mirrors a <h1> against the UA stylesheet's own
     * display/font-size/font-weight/margin rule, which is exactly the
     * shape a real report came in as: `<h1 style="text-align:center;">`
     * silently ignored, only when h1 also had several UA declarations of
     * its own -- <li>/<div> with just the one inline declaration never
     * showed it). Root cause: tbox_css_cascade_resolve used to build the
     * synthetic `style=""` stylesheet, offer its declarations into
     * `winners`, destroy that synthetic stylesheet, and only THEN copy
     * `winners` into the returned tbox_css_computed_style -- the inline
     * declaration's `property`/`value` views ended up aliasing already-
     * freed memory, silently corrupted by any allocation that happened to
     * reuse that address before this test (or any real caller) ever read
     * the value back. Several OTHER declarations winning first (from the
     * five-rule author stylesheet below) reproduce the amount of
     * intervening allocation that made the corruption reliably visible.
     * Fixed by deep-copying `property`/`value` before the synthetic
     * stylesheet is destroyed (see tbox_css_cascade_copy_view). */
    {
        tbox_html_document *doc = parse_html_cstr("<h1 style=\"text-align: center;\">x</h1>");
        const tbox_html_node *h1 = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr(
            "h1 { display: block; }"
            "h1 { font-size: 2em; }"
            "h1 { font-weight: bold; }"
            "h1 { margin: 21px 0px; }"
            "h1 { color: black; }");

        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, h1);
        TBOX_TEST_ASSERT(style.count == 6);
        const tbox_css_resolved_declaration *text_align = find_cstr(&style, "text-align");
        TBOX_TEST_ASSERT_MSG(text_align != NULL, "text-align must still be present among 6 winning declarations");
        TBOX_TEST_ASSERT_MSG(text_align != NULL && text_eq(text_align->value, "center"), "text-align's value must read back exactly \"center\", not corrupted/freed memory");
        TBOX_TEST_ASSERT(text_align != NULL && text_align->origin == TBOX_CSS_ORIGIN_AUTHOR_INLINE);

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* :not() contributes the specificity of its argument, not an extra
     * pseudo-class point. */
    {
        tbox_css_stylesheet *sheet = parse_css_cstr(".item:not(#special) { color: red; } p:not(span) { color: blue; }");
        const tbox_css_ruleset *rules = tbox_css_stylesheet_rulesets(sheet);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(sheet) == 2);
        if (tbox_css_stylesheet_ruleset_count(sheet) == 2) {
            tbox_css_specificity a = tbox_css_cascade_specificity(&rules[0].selectors[0]);
            tbox_css_specificity b = tbox_css_cascade_specificity(&rules[1].selectors[0]);
            TBOX_TEST_ASSERT(a.a == 1 && a.b == 1 && a.c == 0);
            TBOX_TEST_ASSERT(b.a == 0 && b.b == 0 && b.c == 2);
        }
        tbox_css_stylesheet_destroy(sheet);
    }

    /* Media features of the fixed desktop environment: light scheme, a
     * hovering fine pointer, 1dppx, 8-bit color, no scripting; ratios. */
    {
        static const struct {
            const char *query;
            bool expected;
        } cases[] = {
            { "(prefers-color-scheme: light)", true },  { "(prefers-color-scheme: dark)", false },
            { "(hover: hover)", true },                 { "(any-pointer: coarse)", false },
            { "(pointer: fine)", true },                { "(hover)", true },
            { "(min-resolution: 2dppx)", false },       { "(resolution: 96dpi)", true },
            { "(min-aspect-ratio: 16/9)", false },      { "(max-aspect-ratio: 4 / 3)", true },
            { "(aspect-ratio: 4/3)", true },            { "(min-color: 8)", true },
            { "(monochrome)", false },                  { "(scripting: none)", true },
            { "(forced-colors: active)", false },       { "(prefers-contrast: no-preference)", true },
            { "(min-width: 600px) and (pointer: fine)", true },
        };
        tbox_html_document *doc = parse_html_cstr("<p>x</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            char css[160];
            snprintf(css, sizeof(css), "@media %s { p { color: red; } }", cases[i].query);
            tbox_css_stylesheet *sheet     = parse_css_cstr(css);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_css_computed_style style  = tbox_css_cascade_resolve_in_viewport(&source, 1, p, 800.0, 600.0, false, NULL);
            TBOX_TEST_ASSERT_MSG((find_cstr(&style, "color") != NULL) == cases[i].expected, cases[i].query);
            tbox_css_computed_style_destroy(&style);
            tbox_css_stylesheet_destroy(sheet);
        }
        tbox_html_document_destroy(doc);
    }

    /* Cascade layers: an unlayered rule beats a more specific layered one,
     * a later layer beats an earlier one; !important reverses the layer
     * order, and a layered !important beats an unlayered one. */
    {
        tbox_html_document *doc = parse_html_cstr("<p id=\"x\" class=\"c\">t</p>");
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr(
            "@layer low, high;"
            "@layer high { p { color: blue; margin: 1px !important; } }"
            "@layer low { #x.c { color: green; background: red; margin: 2px !important; padding: 3px !important; } }"
            "p { color: red; padding: 4px; }"
            "@layer high { p { background: lime; } }");
        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        TBOX_TEST_ASSERT(find_cstr(&style, "color") != NULL && text_eq(find_cstr(&style, "color")->value, "red"));
        TBOX_TEST_ASSERT(find_cstr(&style, "background") != NULL && text_eq(find_cstr(&style, "background")->value, "lime"));
        TBOX_TEST_ASSERT(find_cstr(&style, "margin") != NULL && text_eq(find_cstr(&style, "margin")->value, "2px"));
        TBOX_TEST_ASSERT(find_cstr(&style, "padding") != NULL && text_eq(find_cstr(&style, "padding")->value, "3px"));
        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* @starting-style rules only take part in the starting-style cascade. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>t</p>");
        const tbox_html_node *p        = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { opacity: 1; } @starting-style { p { opacity: 0; } }");
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_css_computed_style normal   = tbox_css_cascade_resolve_in_viewport(&source, 1, p, 800.0, 600.0, false, NULL);
        tbox_css_computed_style starting = tbox_css_cascade_resolve_starting_style_in_viewport(&source, 1, p, 800.0, 600.0, false, NULL);
        TBOX_TEST_ASSERT(find_cstr(&normal, "opacity") != NULL && text_eq(find_cstr(&normal, "opacity")->value, "1"));
        TBOX_TEST_ASSERT(find_cstr(&starting, "opacity") != NULL && text_eq(find_cstr(&starting, "opacity")->value, "0"));
        tbox_css_computed_style_destroy(&normal);
        tbox_css_computed_style_destroy(&starting);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* find's property filter: present properties are found, absent ones
     * are not, and a style without a built filter is still scanned. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>a</p>");
        const tbox_html_node *p    = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("p { color: red; margin-top: 1px; --x: 2; border-left-color: blue; z-index: 3; }");
        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, p);
        static const char *const present[] = { "color", "margin-top", "--x", "border-left-color", "Z-INDEX" };
        static const char *const absent[]  = { "colour", "margin", "--y", "border-left-width", "padding", "c" };
        for (size_t i = 0; i < sizeof(present) / sizeof(present[0]); i++)
            TBOX_TEST_ASSERT(find_cstr(&style, present[i]) != NULL);
        for (size_t i = 0; i < sizeof(absent) / sizeof(absent[0]); i++)
            TBOX_TEST_ASSERT(find_cstr(&style, absent[i]) == NULL);

        tbox_css_computed_style unbuilt = { style.items, style.count, NULL, { 0 } };
        TBOX_TEST_ASSERT(find_cstr(&unbuilt, "z-index") != NULL && text_eq(find_cstr(&unbuilt, "z-index")->value, "3"));
        TBOX_TEST_ASSERT(find_cstr(&unbuilt, "padding") == NULL);

        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Pseudo-element cascade only visits rulesets naming a pseudo-element,
     * keeping their order; a sheet without any resolves to nothing. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><p class=\"a\">a</p></div>");
        const tbox_html_node *div  = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *p    = div->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("p { color: red; } .a::before { content: 'x'; color: green; } div { color: blue; } "
                                                    "p::before { color: olive; } p::after { color: lime; }");
        tbox_css_computed_style before = tbox_css_cascade_resolve_pseudo_element(&(tbox_css_cascade_source){ sheet, TBOX_CSS_ORIGIN_AUTHOR }, 1, p, "before");
        TBOX_TEST_ASSERT(before.count == 2);
        TBOX_TEST_ASSERT(find_cstr(&before, "content") != NULL && text_eq(find_cstr(&before, "content")->value, "'x'"));
        TBOX_TEST_ASSERT(find_cstr(&before, "color") != NULL && text_eq(find_cstr(&before, "color")->value, "green"));
        tbox_css_computed_style after = tbox_css_cascade_resolve_pseudo_element(&(tbox_css_cascade_source){ sheet, TBOX_CSS_ORIGIN_AUTHOR }, 1, p, "after");
        TBOX_TEST_ASSERT(after.count == 1 && text_eq(find_cstr(&after, "color")->value, "lime"));
        tbox_css_computed_style none = tbox_css_cascade_resolve_pseudo_element(&(tbox_css_cascade_source){ sheet, TBOX_CSS_ORIGIN_AUTHOR }, 1, div, "before");
        TBOX_TEST_ASSERT(none.count == 0);
        tbox_css_computed_style_destroy(&before);
        tbox_css_computed_style_destroy(&after);
        tbox_css_computed_style_destroy(&none);

        tbox_css_stylesheet *plain   = parse_css_cstr("p { color: red; }");
        tbox_css_computed_style empty = tbox_css_cascade_resolve_pseudo_element(&(tbox_css_cascade_source){ plain, TBOX_CSS_ORIGIN_AUTHOR }, 1, p, "before");
        TBOX_TEST_ASSERT(empty.count == 0 && find_cstr(&empty, "color") == NULL);
        tbox_css_computed_style_destroy(&empty);

        tbox_css_stylesheet_destroy(plain);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* The rule index (rulesets by the id, class or tag of their rightmost
     * compound) keeps source order across buckets -- a tie between a class
     * and an attribute selector (the universal bucket) goes to the later
     * one either way -- compares ids and classes case-sensitively, and
     * lets :where() rules through as universal ones. */
    {
        tbox_html_document *doc = parse_html_cstr("<div class='b a' id='x'>t</div><div class='A'>u</div><p class='q'>v</p>");
        const tbox_html_node *div = tbox_html_document_root(doc)->first_child, *upper = div->next_sibling, *p = upper->next_sibling;
        tbox_css_stylesheet *sheet = parse_css_cstr(
            ".b { color: red; } div { color: blue; } .a { color: green; }"
            ".a { width: 1px; } [id] { width: 2px; } [id] { left: 2px; } .a { left: 1px; }"
            ":where(#x) { height: 1px; } div { height: 2px; }"
            "#X { margin: 9px; } #x { margin: 3px; } .a { padding: 9px; } .A { padding: 4px; }"
            "span, .q { color: purple; }"
            "div::before { content: 'tag'; } .a::before { content: 'class'; }");
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_css_computed_style style  = tbox_css_cascade_resolve(&source, 1, div);
        const tbox_css_resolved_declaration *color = find_cstr(&style, "color"), *width = find_cstr(&style, "width");
        const tbox_css_resolved_declaration *height = find_cstr(&style, "height"), *margin = find_cstr(&style, "margin"), *left = find_cstr(&style, "left");
        TBOX_TEST_ASSERT(color != NULL && text_eq(color->value, "green"));
        TBOX_TEST_ASSERT(width != NULL && text_eq(width->value, "2px"));
        TBOX_TEST_ASSERT(left != NULL && text_eq(left->value, "1px"));
        TBOX_TEST_ASSERT(height != NULL && text_eq(height->value, "2px"));
        TBOX_TEST_ASSERT(margin != NULL && text_eq(margin->value, "3px"));
        tbox_css_computed_style_destroy(&style);
        style = tbox_css_cascade_resolve(&source, 1, upper);
        const tbox_css_resolved_declaration *padding = find_cstr(&style, "padding");
        TBOX_TEST_ASSERT(padding != NULL && text_eq(padding->value, "4px"));
        tbox_css_computed_style_destroy(&style);
        style = tbox_css_cascade_resolve(&source, 1, p);
        color = find_cstr(&style, "color");
        TBOX_TEST_ASSERT(color != NULL && text_eq(color->value, "purple"));
        tbox_css_computed_style_destroy(&style);
        style = tbox_css_cascade_resolve_pseudo_element(&source, 1, div, "before");
        const tbox_css_resolved_declaration *content = find_cstr(&style, "content");
        TBOX_TEST_ASSERT(content != NULL && text_eq(content->value, "'class'"));
        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    return failures;
}
