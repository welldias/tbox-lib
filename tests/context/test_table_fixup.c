#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const tbox_layout_box *tbox_test_table_fixup_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        const tbox_layout_box *child = tbox_test_table_fixup_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

static bool tbox_test_table_fixup_text(const tbox_layout_box *box, const char *text) {
    for (; box != NULL; box = box->next_sibling) {
        for (size_t i = 0; i < box->text_run_count; i++)
            if (tbox_string_view_equal_cstr(box->text_runs[i].text, text)) return true;
        if (strcmp(text, "A B") == 0 && box->text_run_count == 2) {
            const tbox_layout_text_run *a = &box->text_runs[0], *b = &box->text_runs[1];
            double space = tbox_font_measure_text(a->font, tbox_string_view_make(" ", 1));
            if (tbox_string_view_equal_cstr(a->text, "A") && tbox_string_view_equal_cstr(b->text, "B") &&
                fabs(b->rect.x - a->rect.x - a->rect.width - space) < 1e-6) return true;
        }
        if (tbox_test_table_fixup_text(box->first_child, text)) return true;
    }
    return false;
}

int tbox_test_table_fixup_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *html; double height; bool horizontal; const char *text; } cases[] = {
        { "<div class='table'><div class='block' id='a'></div><div class='block' id='b'></div></div>", 20, false, NULL },
        { "<div class='table'><div class='cell' id='a'></div><div class='cell' id='b'></div></div>", 10, true, NULL },
        { "<div class='table'><div class='group'><div class='cell' id='a'></div><div class='cell' id='b'></div></div></div>", 10, true, NULL },
        { "<div class='cell' id='a'></div> <div class='cell' id='b'></div>", 10, true, NULL },
        { "<div class='cell' id='a'></div> <i style='display:none'></i> <div class='cell' id='b'></div>", 10, true, NULL },
        { "<div class='row'><div class='cell' id='a'></div><div class='cell' id='b'></div></div>", 10, true, NULL },
        { "<div class='table'><div class='row'><div class='block' id='a'></div><div class='block' id='b'></div></div></div>", 20, false, NULL },
        { "<div class='table'><div class='columns'><div id='hidden'>Hidden</div></div><div class='row'><div class='cell' id='a'></div><div class='cell' id='b'></div></div></div>", 10, true, NULL },
        { "<div class='table'><div class='column'><button id='hidden'>Hidden</button></div><div class='row'><div class='cell' id='a'></div><div class='cell' id='b'></div></div></div>", 10, true, NULL },
        { "<div class='table'><span>A</span> <span>B</span></div>", 20, false, "A B" },
        { "<div class='table'><div class='cell' id='a'></div><i style='display:none'></i> <div class='cell' id='b'></div></div>", 10, true, NULL },
        { "<span class='outer'>Before<span class='row'><span class='cell'>Inside</span></span>After</span>", 20, false, "Inside" },
    };
    const char *css = "body{margin:0;font:16px/20px sans-serif}#host{width:200px}"
        ".table{display:table;width:200px;border-spacing:0}.row{display:table-row}.group{display:table-row-group}"
        ".cell{display:table-cell;width:20px;height:10px;padding:0}.block{display:block;width:20px;height:10px}"
        ".column{display:table-column}.columns{display:table-column-group}.outer{display:inline}";
    for (int document = 0; document < 2; document++)
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            char html[1400];
            snprintf(html, sizeof(html), "<!doctype html><html><head></head><body><div id='host'>%s</div></body></html>", cases[i].html);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode = document != 0;
            tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_css_selector_node_set nodes = tbox_css_selector_select(tbox_html_document_root(ctx->document), cases[i].text == NULL ? "#a" : "#host", cases[i].text == NULL ? 2 : 5);
            TBOX_TEST_REQUIRE(nodes.count == 1);
            const tbox_html_node *original = nodes.items[0], *parent = original->parent, *next = original->next_sibling;
            for (int frame = 0; frame < 2; frame++) {
                tbox_display_list list;
                tbox_context_run_frame(ctx, 400, 250, &list);
                const tbox_layout_box *host = tbox_test_table_fixup_find(ctx->root, "host");
                TBOX_TEST_REQUIRE(host != NULL);
                TBOX_TEST_ASSERT_MSG(fabs(host->content_box.height - cases[i].height) < 1e-6, cases[i].html);
                TBOX_TEST_ASSERT(original->parent == parent && original->next_sibling == next);
                if (cases[i].text != NULL) TBOX_TEST_ASSERT_MSG(tbox_test_table_fixup_text(host, cases[i].text), cases[i].html);
                else {
                    const tbox_layout_box *a = tbox_test_table_fixup_find(host, "a"), *b = tbox_test_table_fixup_find(host, "b");
                    TBOX_TEST_REQUIRE(a != NULL && b != NULL);
                    TBOX_TEST_ASSERT(a->node == original);
                    if (cases[i].horizontal) TBOX_TEST_ASSERT(a->border_box.y == b->border_box.y && b->border_box.x > a->border_box.x);
                    else TBOX_TEST_ASSERT(a->border_box.x == b->border_box.x && b->border_box.y == a->border_box.y + 10);
                    TBOX_TEST_ASSERT(tbox_test_table_fixup_find(host, "hidden") == NULL);
                }
            }
            tbox_css_selector_node_set_destroy(&nodes);
            tbox_context_close(ctx);
        }
    {
        const char *html = "<div id='host'><div class='cell'><button id='button'>Go</button></div>"
            "<div class='cell'><input id='input' value='Text'></div></div>"
            "<div class='table'><div class='column'><button id='hidden'>Hidden</button></div>"
            "<div class='row'><div class='cell'></div></div></div>";
        char styled[1024];
        snprintf(styled, sizeof(styled), "%s button,input{width:40px;height:20px;padding:0;border:0}#host::before{content:'Before'}", css);
        tbox_context *ctx = tbox_context_open(html, strlen(html), styled, strlen(styled), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        for (int frame = 0; frame < 4; frame++) {
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *button = tbox_test_table_fixup_find(ctx->root, "button");
            const tbox_layout_box *input = tbox_test_table_fixup_find(ctx->root, "input");
            TBOX_TEST_REQUIRE(button != NULL && input != NULL);
            const tbox_layout_box *hit = tbox_context_hit_test(ctx, button->border_box.x + 5, button->border_box.y + 5);
            TBOX_TEST_REQUIRE(hit != NULL);
            TBOX_TEST_ASSERT(hit->node == button->node);
            TBOX_TEST_ASSERT(tbox_test_table_fixup_find(ctx->root, "hidden") == NULL);
            TBOX_TEST_ASSERT(tbox_test_table_fixup_text(ctx->root, "Before"));
            if (frame > 0) TBOX_TEST_ASSERT(tbox_context_focused_node(ctx) == (frame % 2 == 1 ? button->node : input->node));
            TBOX_TEST_ASSERT(tbox_context_dispatch_key(ctx, &(tbox_key_event){TBOX_KEY_TAB, true, false, false}));
        }
        tbox_context_close(ctx);
    }
    {
        const char *html = "<span class='cell' id='root'><button id='button'>Go</button></span>";
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_layout_box *cell = tbox_test_table_fixup_find(ctx->root, "root");
        const tbox_layout_box *button = tbox_test_table_fixup_find(ctx->root, "button");
        TBOX_TEST_REQUIRE(cell != NULL && button != NULL);
        TBOX_TEST_ASSERT(ctx->root->node == NULL && cell->parent != NULL && cell->parent->node == NULL);
        TBOX_TEST_ASSERT(cell->node->parent == tbox_html_document_root(ctx->document));
        TBOX_TEST_ASSERT(tbox_context_dispatch_key(ctx, &(tbox_key_event){TBOX_KEY_TAB, true, false, false}));
        TBOX_TEST_ASSERT(tbox_context_focused_node(ctx) == button->node);
        tbox_context_close(ctx);
    }
    return failures;
}
