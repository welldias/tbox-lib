#include <string.h>
#include <tbox/css_cascade.h>
#include <tbox/css_selector.h>

#include "base/tbox_string.h"
#include "test_support.h"

int tbox_test_css_quirks_run(void) {
    int failures = 0;
    static const struct { const char *html; bool quirks; } cases[] = {
        { "<p id='Thing' class='Widget \xC3\x85'>Text</p>", true },
        { "<!doctype html><p id='Thing' class='Widget \xC3\x85'>Text</p>", false },
        { "<!doctype html PUBLIC '-//W3C//DTD XHTML 1.0 Transitional//EN'><p id='Thing' class='Widget \xC3\x85'>Text</p>", false },
    };
    const char *css = ".widget{color:red}.WIDGET{padding:1px}.widget{padding:2px}"
        "#thing{height:6px} [id='Thing']{width:5px} [id=thing]{left:9px}"
        "[class~='widget']{top:9px} [class~='widget' i]{right:3px}"
        ".widget::before{content:'class'}#THING::before{content:'id'}";
    static const struct { const char *selector; bool exact; } queries[] = {
        { "#thing", false }, { ".widget", false }, { ":is(#THING, .widget)", false },
        { "[id=thing]", false }, { "[class~=widget]", false }, { "[id=thing i]", true },
        { "#Thing.Widget", true }, { ".\xC3\x85", true }, { ".\xC3\xA5", false },
    };
    for (size_t mode = 0; mode < sizeof(cases) / sizeof(cases[0]); mode++) {
        tbox_html_document *doc = tbox_html_parse_document(cases[mode].html, strlen(cases[mode].html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *root = tbox_html_document_root(doc);
        const tbox_html_node *element = root->last_child->last_child->first_child;
        TBOX_TEST_REQUIRE(element != NULL && element->type == TBOX_HTML_NODE_ELEMENT);
        for (size_t i = 0; i < sizeof(queries) / sizeof(queries[0]); i++) {
            bool folded = i < 3;
            tbox_css_selector_node_set set = tbox_css_selector_select(root, queries[i].selector, strlen(queries[i].selector));
            TBOX_TEST_ASSERT_MSG(set.count == (size_t)(queries[i].exact || (folded && cases[mode].quirks)), queries[i].selector);
            tbox_css_selector_node_set_destroy(&set);
        }
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        TBOX_TEST_REQUIRE(sheet != NULL);
        tbox_css_computed_style style = tbox_css_cascade_resolve_stylesheet(sheet, element);
        const tbox_css_resolved_declaration *color = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("color"));
        const tbox_css_resolved_declaration *height = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("height"));
        const tbox_css_resolved_declaration *width = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("width"));
        const tbox_css_resolved_declaration *padding = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("padding"));
        TBOX_TEST_ASSERT((color != NULL) == cases[mode].quirks && (height != NULL) == cases[mode].quirks);
        TBOX_TEST_ASSERT(width != NULL && tbox_string_view_equal_cstr(width->value, "5px"));
        TBOX_TEST_ASSERT((padding != NULL) == cases[mode].quirks);
        if (padding != NULL) TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(padding->value, "2px"));
        TBOX_TEST_ASSERT(tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("left")) == NULL);
        TBOX_TEST_ASSERT(tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("top")) == NULL);
        tbox_css_computed_style_destroy(&style);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        style = tbox_css_cascade_resolve_pseudo_element(&source, 1, element, "before");
        const tbox_css_resolved_declaration *content = tbox_css_computed_style_find(&style, tbox_string_view_from_cstr("content"));
        TBOX_TEST_ASSERT((content != NULL) == cases[mode].quirks);
        if (content != NULL) TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(content->value, "'id'"));
        tbox_css_computed_style_destroy(&style);
        tbox_css_stylesheet_destroy(sheet);
        /* DOM class APIs keep their exact comparison in quirks too. */
        TBOX_TEST_ASSERT(tbox_html_node_has_class(element, tbox_string_view_from_cstr("Widget")));
        TBOX_TEST_ASSERT(!tbox_html_node_has_class(element, tbox_string_view_from_cstr("widget")));
        tbox_html_document_destroy(doc);
    }
    return failures;
}
