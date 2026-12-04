#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const tbox_layout_box *tbox_test_table_role_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        const tbox_layout_box *child = tbox_test_table_role_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_table_roles_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *native = "<body><table class='table' id='table'><caption class='caption' id='caption'>Caption</caption>"
        "<colgroup class='columns'><col class='column'></colgroup>"
        "<tfoot class='footer'><tr class='row'><td class='cell' id='footer'>Footer</td><td class='cell'>F</td></tr></tfoot>"
        "<tbody class='body'><tr class='row' id='row'><td class='cell' id='cell'>A</td><td class='cell' id='second'>B</td></tr></tbody>"
        "<thead class='header'><tr class='row'><td class='cell' id='header'>Header</td><td class='cell'>H</td></tr></thead></table><p id='after'>After</p></body>";
    const char *generic = "<body><div class='table' id='table'><div class='caption' id='caption'>Caption</div>"
        "<div class='columns'><div class='column'></div></div>"
        "<div class='footer'><div class='row'><div class='cell' id='footer'>Footer</div><div class='cell'>F</div></div></div>"
        "<div class='body'><div class='row' id='row'><div class='cell' id='cell' colspan='2'>A</div><div class='cell' id='second'>B</div></div></div>"
        "<div class='header'><div class='row'><div class='cell' id='header'>Header</div><div class='cell'>H</div></div></div></div><p id='after'>After</p></body>";
    static const char *const ids[] = { "table", "caption", "row", "cell", "second", "header", "footer", "after" };
    for (int atomic = 0; atomic < 2; atomic++)
        for (int fixed = 0; fixed < 2; fixed++) {
            char css[1024];
            snprintf(css, sizeof(css), "body{margin:0;font:16px/20px sans-serif}p{margin:0}"
                ".table{display:%s;width:200px;box-sizing:border-box;border:2px solid;padding:4px;border-spacing:3px 5px;table-layout:%s}"
                ".caption{display:table-caption;text-align:left}.columns{display:table-column-group}.column{display:table-column;width:60px}"
                ".header{display:table-header-group}.footer{display:table-footer-group}.body{display:table-row-group}"
                ".row{display:table-row}.cell{display:table-cell;padding:2px;border:1px solid;vertical-align:top}",
                atomic ? "inline-table" : "table", fixed ? "fixed" : "auto");
            tbox_context *contexts[] = {
                tbox_context_open(native, strlen(native), css, strlen(css), fonts, NULL),
                tbox_context_open(generic, strlen(generic), css, strlen(css), fonts, NULL)
            };
            TBOX_TEST_REQUIRE(contexts[0] != NULL && contexts[1] != NULL);
            for (size_t c = 0; c < 2; c++) {
                tbox_display_list list;
                tbox_context_run_frame(contexts[c], 400, 250, &list);
            }
            for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
                const tbox_layout_box *a = tbox_test_table_role_find(contexts[0]->root, ids[i]);
                const tbox_layout_box *b = tbox_test_table_role_find(contexts[1]->root, ids[i]);
                TBOX_TEST_REQUIRE(a != NULL && b != NULL);
                TBOX_TEST_ASSERT_MSG(fabs(a->border_box.x - b->border_box.x) < 1e-6 && fabs(a->border_box.y - b->border_box.y) < 1e-6, ids[i]);
                TBOX_TEST_ASSERT_MSG(fabs(a->border_box.width - b->border_box.width) < 1e-6 && fabs(a->border_box.height - b->border_box.height) < 1e-6, ids[i]);
                if (i != 7) TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(b->node->element.tag_name, "div"));
            }
            const tbox_layout_box *cell = tbox_test_table_role_find(contexts[1]->root, "cell");
            const tbox_layout_box *second = tbox_test_table_role_find(contexts[1]->root, "second");
            TBOX_TEST_ASSERT(second->border_box.x > cell->border_box.x);
            TBOX_TEST_ASSERT(cell->node->next_sibling == second->node);
            TBOX_TEST_ASSERT(cell->node->parent->first_child == cell->node);
            for (size_t c = 0; c < 2; c++) tbox_context_close(contexts[c]);
        }
    {
        const char *html = "<p id='target'>Text<span class='table'><span class='row'><span class='cell' id='first'>First</span></span>"
            "<span class='row'><span class='cell' id='last'>Last</span></span></span></p>";
        const char *css = "p{margin:0;font:16px/20px sans-serif}.table{display:inline-table}.row{display:table-row}.cell{display:table-cell}";
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_layout_box *target = tbox_test_table_role_find(ctx->root, "target");
        const tbox_layout_box *first = tbox_test_table_role_find(ctx->root, "first");
        const tbox_layout_box *last = tbox_test_table_role_find(ctx->root, "last");
        TBOX_TEST_REQUIRE(target != NULL && first != NULL && last != NULL && target->text_run_count > 0 && first->text_run_count > 0 && last->text_run_count > 0);
        double baseline = target->text_runs[0].rect.y + tbox_font_face_ascent(target->text_runs[0].font);
        TBOX_TEST_ASSERT(fabs(first->text_runs[0].rect.y + tbox_font_face_ascent(first->text_runs[0].font) - baseline) < 1e-6);
        TBOX_TEST_ASSERT(last->text_runs[0].line_y > first->text_runs[0].line_y);
        tbox_context_close(ctx);
    }
    tbox_image_cache *images = tbox_image_cache_create(TBOX_TEST_ASSETS_DIR);
    TBOX_TEST_REQUIRE(images != NULL);
    static const char *const replaced_displays[] = {"table", "inline-table", "table-cell"};
    for (int input = 0; input < 2; input++)
        for (size_t i = 0; i < sizeof(replaced_displays) / sizeof(replaced_displays[0]); i++) {
            const char *html = input ? "<body><input id='image' type='image' src='yellow.png'></body>" : "<body><img id='image' src='yellow.png'></body>";
            char css[256];
            snprintf(css, sizeof(css), "body{width:200px;margin:0}#image{display:%s;width:40px;height:30px;padding:0;border:0;margin:0 auto}", replaced_displays[i]);
            tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, images);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            size_t painted = 0;
            for (size_t op = 0; op < list.count; op++) {
                if (list.items[op].kind != TBOX_PAINT_IMAGE) continue;
                painted++;
                TBOX_TEST_ASSERT(fabs(list.items[op].rect.width - 40) < 1e-6 && fabs(list.items[op].rect.height - 30) < 1e-6);
                TBOX_TEST_ASSERT_MSG(fabs(list.items[op].rect.x - (i == 0 ? 80 : 0)) < 1e-6, replaced_displays[i]);
            }
            TBOX_TEST_ASSERT(painted == 1);
            if (input) {
                const tbox_layout_box *box = tbox_test_table_role_find(ctx->root, "image");
                TBOX_TEST_REQUIRE(box != NULL);
                const tbox_layout_box *hit = tbox_context_hit_test(ctx, box->border_box.x + 5, box->border_box.y + 5);
                TBOX_TEST_REQUIRE(hit != NULL);
                TBOX_TEST_ASSERT(hit->node == box->node);
            }
            tbox_context_close(ctx);
        }
    tbox_image_cache_destroy(images);
    return failures;
}
