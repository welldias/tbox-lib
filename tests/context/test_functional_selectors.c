#include <string.h>
#include <tbox/tbox.h>

#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"

static const tbox_layout_box *tbox_functional_box(const tbox_layout_box *box, const tbox_html_node *node) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node == node) return box;
        const tbox_layout_box *found = tbox_functional_box(box->first_child, node);
        if (found != NULL) return found;
    }
    return NULL;
}

int tbox_test_functional_selectors_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    /* Identical row attributes allow style sharing; the :has guard must
     * distinguish their children, even when its previous result was false. */
    const char *html = "<div><section class='row'><p class='hot'>One</p></section>"
        "<section class='row'><p id='child'>Two</p></section></div>";
    const char *sheets[] = {
        ".row{color:rgb(1,2,3)} .row:is(:has(> .hot), .unused){color:rgb(21,43,65)}",
        ".row{color:rgb(1,2,3); &:is(:has(> .hot), .unused){color:rgb(21,43,65)}}",
        ".row:has(> .hot) { & { color:rgb(21,43,65); } } .row {color:rgb(1,2,3)}",
        ".row:has(> .hot) { @scope (&) {color:rgb(21,43,65);} } :where(.row) {color:rgb(1,2,3)}",
        ".row { @scope (&:has(> .hot)) {color:rgb(21,43,65);} } :where(.row) {color:rgb(1,2,3)}",
        "@layer base{.row{color:rgb(21,43,65)}} @layer theme{.row{color:rgb(1,2,3)} .row:has(> .hot){color:revert-layer}}",
    };
    for (size_t scenario = 0; scenario < sizeof(sheets) / sizeof(sheets[0]); scenario++) {
    const char *css = sheets[scenario];
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_html_node *first = tbox_context_query(ctx, ".row", 4);
    tbox_html_node *second = first != NULL ? first->next_sibling : NULL;
    tbox_html_node *child = tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("child"));
    TBOX_TEST_REQUIRE(first != NULL && second != NULL && child != NULL);
    for (size_t frame = 0; frame < 2; frame++) {
        tbox_display_list list;
        tbox_context_run_frame(ctx, 800, 600, &list);
        const tbox_layout_box *a = tbox_functional_box(ctx->root, first);
        const tbox_layout_box *b = tbox_functional_box(ctx->root, second);
        TBOX_TEST_REQUIRE(a != NULL && b != NULL);
        TBOX_TEST_ASSERT(a->style->color.r == 21 && a->style->color.g == 43 && a->style->color.b == 65);
        TBOX_TEST_ASSERT(b->style->color.r == (frame == 0 ? 1 : 21));
        TBOX_TEST_ASSERT(b->style->color.g == (frame == 0 ? 2 : 43));
        if (frame == 0) tbox_html_node_set_attribute(ctx->document, child,
            tbox_string_view_from_cstr("class"), tbox_string_view_from_cstr("hot"));
    }
    tbox_context_close(ctx);
    }
    return failures;
}
