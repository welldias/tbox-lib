#include <tbox/layout.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "base/tbox_arena.h"
#include "base/tbox_string.h"
#include "test_support.h"

static const tbox_layout_box *tbox_test_table_flow_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        const tbox_layout_box *child = tbox_test_table_flow_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_table_flow_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *css; double x, width; } cases[] = {
        {"width:100px;margin:0 auto", 100, 100},
        {"width:100px;margin-left:auto;margin-right:20px", 180, 100},
        {"width:auto;margin:0 auto", 100, 100},
        {"width:60%;margin:0 auto", 60, 180},
        {"width:100px;margin:0 auto;position:relative;left:5px", 105, 100},
        {"position:absolute;width:100px;right:20px;top:0", 180, 100},
        {"width:auto;min-width:160px;margin:0 auto", 70, 160},
        {"width:auto;min-width:60%;margin:0 auto", 60, 180},
        {"width:auto;min-width:160px;max-width:120px;margin:0 auto", 70, 160},
        {"width:auto;max-width:80px;margin:0 auto", 110, 80},
    };
    for (int collapse = 0; collapse < 2; collapse++)
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *html = "<div><table id='table'><caption id='caption'>cap</caption><tr><td id='cell'>A<td>B</table></div>";
        char css[768];
        snprintf(css, sizeof(css), "div{position:relative;width:300px;border:1px solid;line-height:20px}table{border-spacing:0;border-collapse:%s;%s}td{padding:0;height:20px;width:40px}td+td{width:60px}caption{height:20px}", collapse ? "collapse" : "separate", cases[i].css);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *table = tbox_test_table_flow_find(root, "table");
        const tbox_layout_box *cell = tbox_test_table_flow_find(root, "cell");
        const tbox_layout_box *caption = tbox_test_table_flow_find(root, "caption");
        TBOX_TEST_REQUIRE(root != NULL && table != NULL && cell != NULL && caption != NULL);
        TBOX_TEST_ASSERT_MSG(fabs(table->border_box.x - root->content_box.x - cases[i].x) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(table->border_box.width == cases[i].width, css);
        TBOX_TEST_ASSERT(cell->border_box.x == table->content_box.x);
        TBOX_TEST_ASSERT(caption->border_box.x == table->content_box.x);
        TBOX_TEST_ASSERT(root->content_box.height == (i == 5 ? 0 : 40));
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    for (int positioned = 0; positioned < 2; positioned++) {
        const char *html = "<div><table id='table'><tr><td>A<i id='absolute'></i><i id='bottom'></i><i id='fixed'></i></td></tr></table></div>";
        char css[768];
        snprintf(css, sizeof(css), "div{position:relative;width:300px;border:1px solid}table{width:100px;margin:0 auto;border-spacing:0;%s}td{padding:0;height:40px}i{position:absolute;left:3px;top:4px;width:5px;height:5px}#bottom{left:10px;top:auto;bottom:2px;height:25%%}#fixed{position:fixed;top:auto;bottom:0}", positioned ? "position:relative" : "");
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *absolute = tbox_test_table_flow_find(root, "absolute");
        const tbox_layout_box *bottom = tbox_test_table_flow_find(root, "bottom");
        const tbox_layout_box *fixed = tbox_test_table_flow_find(root, "fixed");
        TBOX_TEST_REQUIRE(root != NULL && absolute != NULL && bottom != NULL && fixed != NULL);
        TBOX_TEST_ASSERT(absolute->border_box.x == (positioned ? 104 : 4));
        TBOX_TEST_ASSERT(absolute->border_box.y == 5);
        TBOX_TEST_ASSERT(bottom->border_box.x == (positioned ? 111 : 11));
        TBOX_TEST_ASSERT(bottom->border_box.y == 29 && bottom->border_box.height == 10);
        TBOX_TEST_ASSERT(fixed->border_box.x == 3 && fixed->border_box.y == 595);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    /* Font size, padding and empty cells share the row's first baseline. */
    for (int span = 0; span < 2; span++) {
        char html[512];
        snprintf(html, sizeof(html), "<div><table><tr id='row'><td id='small'><i>Huge</i>A</td>"
            "<td id='big' rowspan='%d'><p id='text'>B</p></td><td id='empty'></td></tr>%s</table></div>",
            span ? 2 : 1, span ? "<tr id='last'><td>C</td><td>D</td></tr>" : "");
        const char *css = "table{width:300px;border-spacing:0}td{padding:0;vertical-align:baseline;font:16px/20px sans-serif}"
            "#small{padding-top:15px;padding-bottom:7px;position:relative}#big{font-size:32px;line-height:40px;padding-bottom:3px}"
            "#empty{height:60px}p{margin:0}i{position:absolute;top:-100px;left:0;font-size:80px;line-height:80px}";
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *small = tbox_test_table_flow_find(root, "small");
        const tbox_layout_box *big = tbox_test_table_flow_find(root, "big");
        const tbox_layout_box *empty = tbox_test_table_flow_find(root, "empty");
        const tbox_layout_box *text = tbox_test_table_flow_find(root, "text");
        const tbox_layout_box *row = tbox_test_table_flow_find(root, "row");
        TBOX_TEST_REQUIRE(small != NULL && big != NULL && empty != NULL && text != NULL && row != NULL);
        TBOX_TEST_REQUIRE(small->text_run_count != 0 && text->text_run_count != 0);
        const tbox_layout_text_run *a = &small->text_runs[0], *b = &text->text_runs[0];
        double baseline_a = a->rect.y + tbox_font_face_ascent(a->font);
        double baseline_b = b->rect.y + tbox_font_face_ascent(b->font);
        TBOX_TEST_ASSERT(fabs(baseline_a-baseline_b) < 1e-6);
        double above_a = 15 + tbox_font_face_ascent(a->font) + (20-tbox_font_face_line_height(a->font))/2;
        double above_b = tbox_font_face_ascent(b->font) + (40-tbox_font_face_line_height(b->font))/2;
        TBOX_TEST_ASSERT(fabs(baseline_a-row->border_box.y-fmax(above_a, above_b)) < 1e-6);
        TBOX_TEST_ASSERT(row->border_box.height >= 60); /* the empty cell's minimum still applies */
        TBOX_TEST_ASSERT(a->line_y + a->line_height + 7 <= small->border_box.y + small->border_box.height + 1e-6);
        TBOX_TEST_ASSERT(b->line_y + b->line_height + 3 <= big->border_box.y + big->border_box.height + 1e-6);
        TBOX_TEST_ASSERT(fabs(a->line_y-row->border_box.y) > 1); /* line geometry follows the shift */
        if (span) {
            const tbox_layout_box *last = tbox_test_table_flow_find(root, "last");
            TBOX_TEST_REQUIRE(last != NULL);
            TBOX_TEST_ASSERT(fabs(big->border_box.y + big->border_box.height - last->border_box.y - last->border_box.height) < 1e-6);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    /* All captions and visual header/footer order preserve source links. */
    for (int hidden = 0; hidden < 3; hidden++) {
        const char *html = "<div><table id='table'><caption id='c1'></caption>"
            "<tfoot id='fgroup'><tr id='f'><td rowspan='0'><b></b></td></tr></tfoot>"
            "<tbody><tr id='b'><td><b></b></td></tr></tbody>"
            "<thead id='hgroup'><tr id='h'><td><b></b></td></tr></thead>"
            "<caption id='c2'></caption><caption id='c3'></caption>"
            "<thead><tr id='h2'><td><b></b></td></tr></thead>"
            "<tfoot><tr id='f2'><td><b></b></td></tr></tfoot><caption id='c4'></caption>"
            "</table><b id='after'></b></div>";
        char css[512];
        snprintf(css, sizeof(css), "table{width:120px;border-spacing:0}td{padding:0}"
            "b{display:block;width:20px;height:20px}caption{height:10px}"
            "#c2{height:12px;caption-side:bottom}#c3{height:14px}#c4{height:16px;caption-side:bottom}%s",
            hidden == 1 ? "#hgroup{display:none}" : hidden == 2 ? "#fgroup{display:none}" : "");
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *source_first = node->first_child->first_child;
        const tbox_html_node *source_next = source_first->next_sibling;
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        static const char *const orders[][6] = {{"h","b","h2","f2","f",NULL}, {"h2","b","f2","f",NULL}, {"h","b","h2","f2",NULL}};
        double y = 24;
        for (size_t r = 0; orders[hidden][r] != NULL; r++) {
            const tbox_layout_box *row = tbox_test_table_flow_find(root, orders[hidden][r]);
            TBOX_TEST_REQUIRE(row != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(row->border_box.y-y) < 1e-6, orders[hidden][r]);
            TBOX_TEST_ASSERT(fabs(row->border_box.height-20) < 1e-6);
            y += 20;
        }
        const char *ids[] = {"c1", "c2", "c3", "c4", "after"};
        double positions[] = {0, y, 10, y+12, y+28};
        for (size_t c = 0; c < 5; c++) {
            const tbox_layout_box *box = tbox_test_table_flow_find(root, ids[c]);
            TBOX_TEST_REQUIRE(box != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(box->border_box.y-positions[c]) < 1e-6, ids[c]);
        }
        TBOX_TEST_ASSERT(node->first_child->first_child == source_first && source_first->next_sibling == source_next);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    /* Captions occupy the wrapper, while paint and positioned descendants
     * use the grid's own border/padding boxes. */
    for (int bottom = 0; bottom < 2; bottom++)
    for (int absolute = 0; absolute < 2; absolute++)
    for (int wide_caption = 0; wide_caption < 2; wide_caption++) {
        const char *html = "<div><table id='table'><caption id='cap'><b id='capink'></b></caption>"
            "<tr><td><b></b><i id='badge'></i></td></tr></table><b id='after'></b></div>";
        char css[768];
        snprintf(css, sizeof(css), "div{position:relative;width:300px;height:300px}"
            "table{position:%s;bottom:%s;width:100px;height:80px;border:2px solid;padding:4px;"
            "margin:10px 0 12px;border-spacing:0;caption-side:%s}"
            "caption{height:20px}td{padding:0}b{display:block;width:20px;height:10px}"
            "#capink{width:%dpx}#badge{position:absolute;left:0;bottom:0;width:4px;height:4px}",
            absolute ? "absolute" : "relative", absolute ? "20px" : "auto", bottom ? "bottom" : "top", wide_caption ? 150 : 20);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *table = tbox_test_table_flow_find(root, "table");
        const tbox_layout_box *cap = tbox_test_table_flow_find(root, "cap");
        const tbox_layout_box *badge = tbox_test_table_flow_find(root, "badge");
        const tbox_layout_box *after = tbox_test_table_flow_find(root, "after");
        TBOX_TEST_REQUIRE(table != NULL && cap != NULL && badge != NULL && after != NULL);
        double wrapper_top = absolute ? 156 : 10;
        TBOX_TEST_ASSERT_MSG(fabs(table->margin_box.y - (wrapper_top-10)) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(table->margin_box.height - 134) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(table->border_box.height - 92) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(table->border_box.y - wrapper_top - (bottom ? 0 : 20)) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(cap->border_box.y - wrapper_top - (bottom ? 92 : 0)) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(cap->border_box.width - (wide_caption ? 150 : 112)) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(table->border_box.width - cap->border_box.width) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(cap->border_box.x - table->border_box.x) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(badge->border_box.y - table->padding_box.y - table->padding_box.height + 4) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(after->border_box.y - (absolute ? 0 : 134)) < 1e-6, css);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    /* A table's declared height grows the rows before cell alignment. */
    static const struct { const char *css; double content, border; } heights[] = {
        {"height:100px", 100, 100},
        {"height:50%", 100, 100},
        {"height:10px", 40, 40},
        {"max-height:10px", 40, 40},
        {"min-height:100px", 100, 100},
        {"height:100px;padding:10px;border:5px solid", 100, 130},
        {"height:100px;padding:10px;border:5px solid;box-sizing:border-box", 70, 100},
    };
    for (int span = 0; span < 2; span++)
    for (size_t i = 0; i < sizeof(heights) / sizeof(heights[0]); i++) {
        char html[384], css[512];
        snprintf(html, sizeof(html), "<div><table id='table'><tr id='r1'><td id='cell' rowspan='%d'><b id='child'></b></td><td><b></b></td></tr><tr id='r2'><td><b></b></td></tr></table></div>", span ? 2 : 1);
        snprintf(css, sizeof(css), "div{height:200px;width:300px}table{width:100px;border-spacing:0;%s}td{padding:0;vertical-align:middle}b{display:block;height:20px}", heights[i].css);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *table = tbox_test_table_flow_find(root, "table");
        const tbox_layout_box *r1 = tbox_test_table_flow_find(root, "r1");
        const tbox_layout_box *r2 = tbox_test_table_flow_find(root, "r2");
        const tbox_layout_box *cell = tbox_test_table_flow_find(root, "cell");
        const tbox_layout_box *child = tbox_test_table_flow_find(root, "child");
        TBOX_TEST_REQUIRE(table != NULL && r1 != NULL && r2 != NULL && cell != NULL && child != NULL);
        double cell_height = heights[i].content / (span ? 1 : 2);
        TBOX_TEST_ASSERT_MSG(fabs(table->content_box.height - heights[i].content) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(table->border_box.height - heights[i].border) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(r1->border_box.height - heights[i].content/2) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(r2->border_box.y - r1->border_box.y - r1->border_box.height) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(cell->border_box.height - cell_height) < 1e-6, css);
        TBOX_TEST_ASSERT_MSG(fabs(child->border_box.y - cell->content_box.y - (cell_height-20)/2) < 1e-6, css);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    /* Direct rows created through DOM APIs use the same sizing as tbody. */
    for (int direct = 0; direct < 2; direct++) {
        static const struct { const char *css; double width; } sizes[] = {
            {"", 100},
            {"min-width:160px", 160},
            {"min-width:60%", 180},
            {"min-width:160px;padding:10px;border:5px solid", 190},
            {"min-width:160px;padding:10px;border:5px solid;box-sizing:border-box", 160},
        };
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
            const char *html = "<div><table id='table'><tr><td><b></b></td></tr></table></div>";
            char css[512];
            snprintf(css, sizeof(css), "div{width:300px}table{width:auto;border-spacing:0;margin:0 auto;%s}td{padding:0}b{display:block;width:100px;height:20px}", sizes[i].css);
            tbox_html_document *doc = tbox_html_parse(html, strlen(html));
            tbox_html_node *node = tbox_html_document_root(doc)->first_child;
            if (direct) {
                tbox_html_node *table = node->first_child;
                tbox_html_node *group = table->first_child;
                tbox_html_node_append_child(table, group->first_child);
                tbox_html_node_remove(group);
            }
            tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
            tbox_arena arena = tbox_arena_create(0);
            tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
            tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
            tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
            const tbox_layout_box *table = tbox_test_table_flow_find(root, "table");
            TBOX_TEST_REQUIRE(table != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(table->border_box.width - sizes[i].width) < 1e-6, css);
            TBOX_TEST_ASSERT_MSG(fabs(table->border_box.x - (300-sizes[i].width)/2) < 1e-6, css);
            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    }
    return failures;
}
