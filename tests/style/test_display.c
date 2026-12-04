#include "base/tbox_arena.h"
#include "base/tbox_string.h"
#include "test_support.h"
#include <stdio.h>
#include <string.h>
#include <tbox/tbox.h>

int tbox_test_style_display_run(void) {
    int failures = 0;
    static const struct { const char *name; tbox_style_display ordinary, blocked; } values[] = {
        { "block", TBOX_STYLE_DISPLAY_BLOCK, TBOX_STYLE_DISPLAY_BLOCK },
        { "inline", TBOX_STYLE_DISPLAY_INLINE, TBOX_STYLE_DISPLAY_BLOCK },
        { "none", TBOX_STYLE_DISPLAY_NONE, TBOX_STYLE_DISPLAY_NONE },
        { "inline-block", TBOX_STYLE_DISPLAY_INLINE_BLOCK, TBOX_STYLE_DISPLAY_BLOCK },
        { "flex", TBOX_STYLE_DISPLAY_FLEX, TBOX_STYLE_DISPLAY_FLEX },
        { "inline-flex", TBOX_STYLE_DISPLAY_INLINE_FLEX, TBOX_STYLE_DISPLAY_FLEX },
        { "grid", TBOX_STYLE_DISPLAY_GRID, TBOX_STYLE_DISPLAY_GRID },
        { "inline-grid", TBOX_STYLE_DISPLAY_INLINE_GRID, TBOX_STYLE_DISPLAY_GRID },
        { "table", TBOX_STYLE_DISPLAY_TABLE, TBOX_STYLE_DISPLAY_TABLE },
        { "inline-table", TBOX_STYLE_DISPLAY_INLINE_TABLE, TBOX_STYLE_DISPLAY_TABLE },
        { "table-caption", TBOX_STYLE_DISPLAY_TABLE_CAPTION, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-column-group", TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-column", TBOX_STYLE_DISPLAY_TABLE_COLUMN, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-row-group", TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-header-group", TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-footer-group", TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-row", TBOX_STYLE_DISPLAY_TABLE_ROW, TBOX_STYLE_DISPLAY_BLOCK },
        { "table-cell", TBOX_STYLE_DISPLAY_TABLE_CELL, TBOX_STYLE_DISPLAY_BLOCK },
    };
    static const char *const contexts[] = {
        "", "#target{float:left}", "#target{position:absolute}", "#target{position:fixed}",
        "#parent{display:flex}", "#parent{display:inline-flex}", "#parent{display:grid}", "#parent{display:inline-grid}", ""
    };
    for (size_t c = 0; c < sizeof(contexts) / sizeof(contexts[0]); c++)
        for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
            const char *html = c == 8 ? "<!doctype html><html id='target'><head></head><body></body></html>" :
                "<div id='parent'><span id='target'></span></div>";
            char css[256];
            snprintf(css, sizeof(css), "#target{display:%s}%s", values[i].name, contexts[c]);
            tbox_html_document *doc = c == 8 ? tbox_html_parse_document(html, strlen(html)) : tbox_html_parse(html, strlen(html));
            TBOX_TEST_REQUIRE(doc != NULL);
            tbox_css_selector_node_set nodes = tbox_css_selector_select(tbox_html_document_root(doc), "#target", 7);
            TBOX_TEST_REQUIRE(nodes.count == 1);
            tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
            tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
            tbox_arena arena = tbox_arena_create(0);
            tbox_style_table table = tbox_style_resolve_tree(&arena, tbox_html_document_root(doc), &source, 1);
            const tbox_style *style = tbox_style_table_find(&table, nodes.items[0]);
            TBOX_TEST_REQUIRE(style != NULL);
            tbox_style_display expected = c == 0 ? values[i].ordinary : values[i].blocked;
            TBOX_TEST_ASSERT_MSG(style->display == expected, css);
            TBOX_TEST_ASSERT_MSG(style->display_before_blockification == values[i].ordinary, css);
            TBOX_TEST_ASSERT_MSG(style->display_blockified == (expected != values[i].ordinary), css);
            TBOX_TEST_ASSERT(style->display_table_override);
            if (values[i].ordinary == TBOX_STYLE_DISPLAY_INLINE_BLOCK && c != 0) TBOX_TEST_ASSERT(!style->display_flow_root);
            tbox_arena_destroy(&arena);
            tbox_css_selector_node_set_destroy(&nodes);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    static const char *const images[] = { "<img id='target'>", "<input id='target' type='IMAGE'>" };
    static const char *const image_contexts[] = { "", "#target{float:left}", "#target{position:absolute}", "#parent{display:flex}" };
    for (size_t image = 0; image < sizeof(images) / sizeof(images[0]); image++)
        for (size_t c = 0; c < sizeof(image_contexts) / sizeof(image_contexts[0]); c++)
            for (size_t i = 10; i < sizeof(values) / sizeof(values[0]); i++) {
                char html[256], css[256];
                snprintf(html, sizeof(html), "<div id='parent'>%s</div>", images[image]);
                snprintf(css, sizeof(css), "#target{display:%s}%s", values[i].name, image_contexts[c]);
                tbox_html_document *doc = tbox_html_parse(html, strlen(html));
                TBOX_TEST_REQUIRE(doc != NULL);
                tbox_css_selector_node_set nodes = tbox_css_selector_select(tbox_html_document_root(doc), "#target", 7);
                TBOX_TEST_REQUIRE(nodes.count == 1);
                tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
                tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
                tbox_arena arena = tbox_arena_create(0);
                tbox_style_table table = tbox_style_resolve_tree(&arena, tbox_html_document_root(doc), &source, 1);
                const tbox_style *style = tbox_style_table_find(&table, nodes.items[0]);
                TBOX_TEST_REQUIRE(style != NULL);
                TBOX_TEST_ASSERT_MSG(style->display == (c == 0 ? TBOX_STYLE_DISPLAY_INLINE : TBOX_STYLE_DISPLAY_BLOCK), css);
                TBOX_TEST_ASSERT(style->display_before_blockification == TBOX_STYLE_DISPLAY_INLINE);
                TBOX_TEST_ASSERT(style->display_blockified == (c != 0));
                tbox_arena_destroy(&arena);
                tbox_css_selector_node_set_destroy(&nodes);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }
    return failures;
}
