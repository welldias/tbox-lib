#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const tbox_layout_box *tbox_test_table_rtl_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        const tbox_layout_box *child = tbox_test_table_rtl_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_table_rtl_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<body><table id='table'><colgroup id='columns'><col id='one'><col id='two'></colgroup><col id='three'>"
        "<tr><td id='a' rowspan='2'></td><td id='b' colspan='2'></td></tr><tr><td id='c'></td><td id='d'></td></tr></table></body>";
    static const char *const ids[] = {"columns", "one", "two", "three", "a", "b", "c", "d"};
    for (int collapse = 0; collapse < 2; collapse++)
        for (int fixed = 0; fixed < 2; fixed++) {
            tbox_context *contexts[2];
            for (int rtl = 0; rtl < 2; rtl++) {
                char css[512];
                snprintf(css, sizeof(css), "body{margin:0}table{direction:%s;width:210px;border:4px solid;padding:6px;border-spacing:4px 3px;border-collapse:%s;table-layout:%s}"
                    "#one{width:40px}#two{width:60px}td{padding:2px;height:20px;border:1px solid}", rtl ? "rtl" : "ltr", collapse ? "collapse" : "separate", fixed ? "fixed" : "auto");
                contexts[rtl] = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
                TBOX_TEST_REQUIRE(contexts[rtl] != NULL);
                tbox_display_list list;
                tbox_context_run_frame(contexts[rtl], 400, 250, &list);
            }
            const tbox_layout_box *tables[] = {tbox_test_table_rtl_find(contexts[0]->root, "table"), tbox_test_table_rtl_find(contexts[1]->root, "table")};
            TBOX_TEST_REQUIRE(tables[0] != NULL && tables[1] != NULL);
            TBOX_TEST_ASSERT(fabs(tables[0]->content_box.width - tables[1]->content_box.width) < 1e-6);
            for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
                const tbox_layout_box *a = tbox_test_table_rtl_find(tables[0]->first_child, ids[i]);
                const tbox_layout_box *b = tbox_test_table_rtl_find(tables[1]->first_child, ids[i]);
                TBOX_TEST_REQUIRE(a != NULL && b != NULL);
                TBOX_TEST_ASSERT_MSG(fabs(a->border_box.width - b->border_box.width) < 1e-6 && fabs(a->border_box.height - b->border_box.height) < 1e-6, ids[i]);
                double mirrored = tables[1]->content_box.x + tables[1]->content_box.width - (a->border_box.x - tables[0]->content_box.x) - a->border_box.width;
                TBOX_TEST_ASSERT_MSG(fabs(b->border_box.x - mirrored) < 1e-6, ids[i]);
                TBOX_TEST_ASSERT(fabs(a->border_box.y - b->border_box.y) < 1e-6);
            }
            const tbox_layout_box *a = tbox_test_table_rtl_find(tables[1]->first_child, "a"), *b = tbox_test_table_rtl_find(tables[1]->first_child, "b");
            TBOX_TEST_REQUIRE(a != NULL && b != NULL);
            TBOX_TEST_ASSERT(a->node->next_sibling == b->node && a->node->parent == b->node->parent);
            TBOX_TEST_ASSERT(a->border_box.x > b->border_box.x);
            const tbox_layout_box *hit = tbox_context_hit_test(contexts[1], a->border_box.x + a->border_box.width / 2, a->border_box.y + 5);
            TBOX_TEST_REQUIRE(hit != NULL);
            TBOX_TEST_ASSERT(hit->node == a->node);
            for (int rtl = 0; rtl < 2; rtl++) tbox_context_close(contexts[rtl]);
        }
    for (int rtl = 0; rtl < 2; rtl++) {
        const char *cells = "<body><table id='table'><tr><td></td><td></td></tr></table></body>";
        char css[384];
        snprintf(css, sizeof(css), "body{margin:0}table{direction:%s;width:100px;border-collapse:collapse;border-spacing:0}"
            "td{width:50px;height:20px;padding:0;border-left:4px solid red;border-right:4px solid blue}", rtl ? "rtl" : "ltr");
        tbox_context *ctx = tbox_context_open(cells, strlen(cells), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_layout_box *table = tbox_test_table_rtl_find(ctx->root, "table");
        TBOX_TEST_REQUIRE(table != NULL);
        size_t middle = 0;
        for (size_t i = 0; i < table->table_edge_count; i++) {
            const tbox_table_edge *edge = &table->table_edges[i];
            if (fabs(edge->rect.x + edge->rect.width / 2 - 50) > 1e-6 || edge->rect.width != 4) continue;
            middle++;
            TBOX_TEST_ASSERT(edge->color.r == (rtl ? 255 : 0) && edge->color.b == (rtl ? 0 : 255));
        }
        TBOX_TEST_ASSERT(middle == 1);
        tbox_context_close(ctx);
    }
    return failures;
}
