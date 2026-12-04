#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const tbox_layout_box *tbox_test_empty_inline_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        const tbox_layout_box *child = tbox_test_empty_inline_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_empty_inline_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const char *const doctypes[] = {
        "<!doctype html>", "",
        "<!DOCTYPE HTML PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN' 'http://www.w3.org/TR/html4/loose.dtd'>"
    };
    static const struct { const char *open, *close; } wrappers[] = {
        { "<div id='target'>", "</div>" },
        { "<p id='target'>", "</p>" },
        { "<table><tr><td id='target'>", "</td></tr></table>" }
    };
    static const struct { const char *css, *content; double normal, quirky; } cases[] = {
        { "margin:1px", "", 20, 0 },
        { "padding:1px 0", "", 0, 0 },
        { "margin:0 1px;padding:1px 0", "", 20, 0 },
        { "border-top:1px solid", "", 0, 0 },
        { "border-left:1px solid", "", 20, 20 },
        { "padding-right:1px", "", 20, 20 },
        { "margin:1px;line-height:80px", "", 80, 0 },
        { "margin:1px;height:100px", "", 20, 0 },
        { "margin:1px", "   ", 20, 0 },
        { "margin:1px", "x", 20, 20 },
        { "margin:1px;display:none", "", 0, 0 },
        { "width:100px", "", 0, 0 },
        { "padding-left:5%", "", 20, 20 },
        { "margin-left:5%", "", 20, 0 },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t w = 0; w < sizeof(wrappers) / sizeof(wrappers[0]); w++)
            for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
                char html[768], css[384];
                snprintf(html, sizeof(html), "%s<html><head></head><body>%s<span>%s</span>%s</body></html>", doctypes[mode], wrappers[w].open, cases[i].content, wrappers[w].close);
                snprintf(css, sizeof(css), "body{margin:0;font:16px/20px sans-serif}p{margin:0}table{width:200px;border-spacing:0}td{padding:0}#target{width:200px}span{%s}", cases[i].css);
                tbox_context_options options = tbox_context_options_default();
                options.html_document_mode = true;
                tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
                TBOX_TEST_REQUIRE(ctx != NULL);
                tbox_display_list list;
                tbox_context_run_frame(ctx, 400, 250, &list);
                const tbox_layout_box *box = tbox_test_empty_inline_find(ctx->root, "target");
                TBOX_TEST_REQUIRE(box != NULL);
                TBOX_TEST_ASSERT_MSG(fabs(box->content_box.height - (mode == 0 ? cases[i].normal : cases[i].quirky)) < 1e-6, cases[i].css);
                tbox_context_close(ctx);
            }
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (int rtl = 0; rtl < 2; rtl++) {
            char html[512], css[384];
            snprintf(html, sizeof(html), "%s<html><head></head><body><span id='target'><span class='empty'></span><i id='marker'></i></span></body></html>", doctypes[mode]);
            snprintf(css, sizeof(css), "body{margin:0;font:16px/20px sans-serif}#target{display:inline-block;direction:%s}"
                ".empty{margin:0 8px;padding:0 3px;border-left:2px solid}i{display:inline-block;width:40px;height:1px}", rtl ? "rtl" : "ltr");
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode = true;
            tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *target = tbox_test_empty_inline_find(ctx->root, "target");
            const tbox_layout_box *marker = tbox_test_empty_inline_find(ctx->root, "marker");
            TBOX_TEST_REQUIRE(target != NULL && marker != NULL);
            TBOX_TEST_ASSERT(fabs(target->content_box.width - 64) < 1e-6);
            TBOX_TEST_ASSERT(fabs(marker->border_box.x - target->content_box.x - (rtl ? 0 : 24)) < 1e-6);
            tbox_context_close(ctx);
        }
    return failures;
}
