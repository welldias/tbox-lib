#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <tbox/tbox.h>

static const tbox_layout_box *tbox_test_quirks_color_box(const tbox_layout_box *box) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node != NULL && box->node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_cstr(box->node->element.tag_name, "table"))
            return box;
        const tbox_layout_box *child = tbox_test_quirks_color_box(box->first_child);
        if (child != NULL)
            return child;
    }
    return NULL;
}

int tbox_test_quirks_color_run(tbox_font_face_cache *fonts) {
    int failures                        = 0;
    static const char *const doctypes[] = { "<!doctype html>", "", "<!DOCTYPE HTML PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN' 'http://www.w3.org/TR/html4/loose.dtd'>" };
    enum {
        parent_red,
        body_color,
        blue,
        black
    };
    static const struct {
        const char *css;
        int normal, quirky;
    } cases[] = {
        { "",                                                        parent_red, body_color },
        { "table{color:#2563eb}",                                    blue,       blue       },
        { "table{color:inherit}",                                    parent_red, parent_red },
        { "table{color:unset}",                                      parent_red, parent_red },
        { "table{color:currentColor}",                               parent_red, parent_red },
        { "table{color:initial}",                                    black,      body_color },
        { "table{color:var(--missing,initial)}",                     black,      body_color },
        { "table{color:var(--missing,inherit)}",                     parent_red, parent_red },
        { "table{color:var(--missing)}",                             parent_red, parent_red },
        { "@layer a{table{color:#2563eb}}table{color:revert}",       parent_red, body_color },
        { "@layer a{table{color:#2563eb}}table{color:revert-layer}", blue,       blue       },
        { "table{color:revert-layer}",                               parent_red, body_color },
        { "table{all:initial;display:block}",                        black,      body_color },
    };
    static const tbox_css_rgba colors[] = {
        { 0xc4, 0x3e, 0x3e, 255 },
        { 0x12, 0x34, 0x56, 255 },
        { 0x25, 0x63, 0xeb, 255 },
        { 0,    0,    0,    255 }
    };
    for (size_t mode = 0; mode < 3; mode++)
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            char html[512], css[768];
            snprintf(html, sizeof(html), "%s<html><body><article><table><tr><td>A</td></tr></table></article></body></html>", doctypes[mode]);
            snprintf(css, sizeof(css), "html{--c:#123456}body{margin:0;color:var(--c)}article{color:#c43e3e}%s", cases[i].css);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode   = true;
            tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *table = tbox_test_quirks_color_box(ctx->root);
            TBOX_TEST_REQUIRE(table != NULL);
            tbox_css_rgba color = table->style->color, expected = colors[mode == 1 ? cases[i].quirky : cases[i].normal];
            TBOX_TEST_ASSERT_MSG(color.r == expected.r && color.g == expected.g && color.b == expected.b && color.a == expected.a, cases[i].css);
            tbox_context_close(ctx);
        }
    /* The document body, rather than the table's ancestry or walk order,
     * supplies the default after DOM moves and body removal/reinsertion. */
    const char *html             = "<html><body><article><table><tr><td>A</td></tr></table></article></body></html>";
    const char *css              = "body{margin:0;color:#123456}article{color:#c43e3e}";
    tbox_context_options options = tbox_context_options_default();
    options.html_document_mode   = true;
    tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 250, &list);
    const tbox_layout_box *table = tbox_test_quirks_color_box(ctx->root);
    TBOX_TEST_REQUIRE(table != NULL);
    tbox_html_node *table_node = (tbox_html_node *)table->node;
    tbox_html_node *article = table_node->parent, *body = article->parent, *root = body->parent;
    tbox_html_node_insert_before(root, article, body);
    for (int step = 0; step < 4; step++) {
        if (step == 1)
            tbox_html_node_remove(body);
        if (step == 2)
            tbox_html_node_append_child(root, body);
        if (step == 3)
            tbox_html_node_set_attribute(ctx->document, body, tbox_string_view_from_cstr("style"), tbox_string_view_from_cstr("color:#abcdef"));
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_style *style = tbox_style_table_find(&ctx->styles, table_node);
        TBOX_TEST_REQUIRE(style != NULL);
        tbox_css_rgba expected = step == 1 ? colors[black] : step == 3 ? (tbox_css_rgba){ 0xab, 0xcd, 0xef, 255 } : colors[body_color];
        TBOX_TEST_ASSERT(style->color.r == expected.r && style->color.g == expected.g && style->color.b == expected.b);
        TBOX_TEST_ASSERT(table_node->parent == article);
    }
    tbox_context_close(ctx);
    return failures;
}
