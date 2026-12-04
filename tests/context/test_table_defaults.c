#include <tbox/tbox.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"

static const tbox_layout_box *tbox_test_table_default_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        const tbox_layout_box *child = tbox_test_table_default_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_table_defaults_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<body><table><tr><td id='default'>A<td id='top'>B<td id='rollback'>C"
        "<tbody id='group'><tr><td id='grouped'>D</tbody><tbody><tr id='row'><td id='rowed'>E</tbody></table></body>";
    const char *css = "body{margin:0;font:16px/20px sans-serif}tr{height:60px}td{padding:0}#top{vertical-align:top}"
        "@layer a{#rollback{vertical-align:top}}@layer b{#rollback{vertical-align:revert}}"
        "#group{vertical-align:bottom}#row{vertical-align:top}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 320, 200, &list);
    static const char *const names[] = {"default", "top", "rollback", "grouped", "rowed"};
    static const tbox_style_vertical_align align[] = {TBOX_STYLE_VERTICAL_ALIGN_MIDDLE, TBOX_STYLE_VERTICAL_ALIGN_TOP,
        TBOX_STYLE_VERTICAL_ALIGN_MIDDLE, TBOX_STYLE_VERTICAL_ALIGN_BOTTOM, TBOX_STYLE_VERTICAL_ALIGN_TOP};
    static const double offsets[] = {20, 0, 20, 40, 0};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        const tbox_layout_box *cell = tbox_test_table_default_find(ctx->root, names[i]);
        TBOX_TEST_REQUIRE(cell != NULL && cell->text_run_count == 1);
        TBOX_TEST_ASSERT(cell->style->display == TBOX_STYLE_DISPLAY_TABLE_CELL);
        TBOX_TEST_ASSERT(cell->style->vertical_align == align[i]);
        double expected = offsets[i];
        TBOX_TEST_ASSERT(fabs(cell->text_runs[0].line_y - cell->content_box.y - expected) < 1e-6);
    }
    tbox_context_close(ctx);
    html = "<body><table id='border'><tr><td>A</table><table id='content'><tr><td>B</table>"
        "<table id='reverted'><tr><td>C</table></body>";
    css = "body{margin:0}table{width:100px;border:5px solid;padding:10px;border-spacing:0}td{padding:0}"
        "#content{box-sizing:content-box}@layer a{#reverted{box-sizing:content-box}}"
        "@layer b{#reverted{box-sizing:revert}}";
    ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_context_run_frame(ctx, 320, 200, &list);
    static const char *const sizes[] = {"border", "content", "reverted"};
    static const double widths[] = {100, 130, 100};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        const tbox_layout_box *table = tbox_test_table_default_find(ctx->root, sizes[i]);
        TBOX_TEST_REQUIRE(table != NULL);
        TBOX_TEST_ASSERT(table->style->box_sizing == (i == 1 ? TBOX_STYLE_BOX_SIZING_CONTENT_BOX : TBOX_STYLE_BOX_SIZING_BORDER_BOX));
        TBOX_TEST_ASSERT(fabs(table->border_box.width - widths[i]) < 1e-6);
    }
    tbox_context_close(ctx);
    for (int outer_block = 0; outer_block < 2; outer_block++) {
        html = "<body><table id='table'><tr id='row'><td id='block'>A</td><td id='ordinary'>B</td></tr></table></body>";
        const char *base = "body{margin:0}#block{display:block;width:40px;height:20px}"
            "@layer a{#ordinary{display:block}}@layer b{#ordinary{display:revert}}";
        char custom[384];
        snprintf(custom, sizeof(custom), "%s%s", base, outer_block ? "#table{display:block}" : "");
        ctx = tbox_context_open(html, strlen(html), custom, strlen(custom), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_context_run_frame(ctx, 320, 200, &list);
        const tbox_layout_box *table = tbox_test_table_default_find(ctx->root, "table");
        const tbox_layout_box *block = tbox_test_table_default_find(ctx->root, "block");
        const tbox_layout_box *ordinary = tbox_test_table_default_find(ctx->root, "ordinary");
        TBOX_TEST_REQUIRE(table != NULL && block != NULL && ordinary != NULL);
        TBOX_TEST_ASSERT(table->style->display == (outer_block ? TBOX_STYLE_DISPLAY_BLOCK : TBOX_STYLE_DISPLAY_TABLE));
        TBOX_TEST_ASSERT(block->style->display == TBOX_STYLE_DISPLAY_BLOCK && block->style->display_table_override);
        TBOX_TEST_ASSERT(block->parent != NULL && block->parent->node == NULL && block->parent->style->display == TBOX_STYLE_DISPLAY_TABLE_CELL);
        TBOX_TEST_ASSERT(ordinary->style->display == TBOX_STYLE_DISPLAY_TABLE_CELL);
        if (outer_block) TBOX_TEST_ASSERT(table->first_child != NULL && table->first_child->node == NULL && table->first_child->style->display == TBOX_STYLE_DISPLAY_TABLE);
        tbox_context_close(ctx);
    }
    return failures;
}
