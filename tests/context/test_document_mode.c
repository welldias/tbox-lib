#include <string.h>
#include <tbox/tbox.h>

#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"

static const tbox_layout_box *tbox_document_mode_box(const tbox_layout_box *box, const tbox_html_node *node) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node == node) return box;
        const tbox_layout_box *found = tbox_document_mode_box(box->first_child, node);
        if (found != NULL) return found;
    }
    return NULL;
}

int tbox_test_document_mode_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<title>Metadata</title><style>p{color:rgb(12,34,56)}</style>"
        "<p id='one'>First<p id='two'>Second";
    tbox_context_options options = tbox_context_options_default();
    TBOX_TEST_ASSERT(!options.html_document_mode);
    options.html_document_mode = true;
    tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), "", 0, fonts, NULL, &options);
    TBOX_TEST_REQUIRE(ctx != NULL);
    for (size_t frame = 0; frame < 2; frame++) {
        tbox_display_list list;
        tbox_context_run_frame(ctx, 800, 600, &list);
        const tbox_html_node *element = tbox_html_document_root(ctx->document)->first_child;
        TBOX_TEST_REQUIRE(element != NULL && tbox_string_view_equal_cstr(element->element.tag_name, "html"));
        tbox_css_selector_node_set nodes = tbox_css_selector_select(element, "#one,#two", 9);
        TBOX_TEST_REQUIRE(nodes.count == 2);
        const tbox_layout_box *one = tbox_document_mode_box(ctx->root, nodes.items[0]);
        const tbox_layout_box *two = tbox_document_mode_box(ctx->root, nodes.items[1]);
        TBOX_TEST_REQUIRE(one != NULL && two != NULL && one->text_run_count == 1 && two->text_run_count == 1);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(one->text_runs[0].text, "First"));
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(two->text_runs[0].text, "Second"));
        TBOX_TEST_ASSERT(two->border_box.y > one->border_box.y);
        TBOX_TEST_ASSERT(one->style->color.r == 12 && one->style->color.g == 34 && one->style->color.b == 56);
        bool first_painted = false, second_painted = false;
        for (size_t i = 0; i < list.count; i++) {
            if (list.items[i].kind != TBOX_PAINT_TEXT_RUN) continue;
            if (tbox_string_view_equal_cstr(list.items[i].text, "First")) first_painted = true;
            if (tbox_string_view_equal_cstr(list.items[i].text, "Second")) second_painted = true;
            TBOX_TEST_ASSERT(!tbox_string_view_equal_cstr(list.items[i].text, "Metadata"));
        }
        TBOX_TEST_ASSERT(first_painted && second_painted);
        tbox_css_selector_node_set_destroy(&nodes);
    }
    tbox_context_close(ctx);

    /* Scripting-disabled head fallback contributes CSS; body fallback is
     * painted, and inert script data never becomes a visible paragraph. */
    const char *fallback = "<noscript><style>#fallback{color:rgb(21,43,65)}</style></noscript>"
        "<script><!--<script><p id='hidden'>Hidden</p></script>--></script>"
        "<body><noscript><p id='fallback'>Fallback</p></noscript>";
    ctx = tbox_context_open_with_options(fallback, strlen(fallback), "", 0, fonts, NULL, &options);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list fallback_list;
    tbox_context_run_frame(ctx, 800, 600, &fallback_list);
    const tbox_html_node *fallback_node = tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("fallback"));
    const tbox_layout_box *fallback_box = tbox_document_mode_box(ctx->root, fallback_node);
    TBOX_TEST_REQUIRE(fallback_box != NULL && fallback_box->text_run_count == 1);
    TBOX_TEST_ASSERT(fallback_box->style->color.r == 21 && fallback_box->style->color.g == 43 && fallback_box->style->color.b == 65);
    TBOX_TEST_ASSERT(tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("hidden")) == NULL);
    bool fallback_painted = false;
    for (size_t i = 0; i < fallback_list.count; i++) {
        if (fallback_list.items[i].kind == TBOX_PAINT_TEXT_RUN && tbox_string_view_equal_cstr(fallback_list.items[i].text, "Fallback")) fallback_painted = true;
    }
    TBOX_TEST_ASSERT(fallback_painted);
    tbox_context_close(ctx);

    /* The default continues to draw the first fragment root only. */
    const char *fragment = "<p id='one'>First</p><p id='two'>Second</p>";
    ctx = tbox_context_open(fragment, strlen(fragment), "", 0, fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 800, 600, &list);
    const tbox_html_node *first = tbox_html_document_root(ctx->document)->first_child;
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(first->element.tag_name, "p"));
    TBOX_TEST_ASSERT(tbox_document_mode_box(ctx->root, first) != NULL);
    TBOX_TEST_ASSERT(tbox_document_mode_box(ctx->root, first->next_sibling) == NULL);
    tbox_context_close(ctx);
    return failures;
}
