#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <tbox/tbox.h>

static const tbox_layout_box *tbox_test_split_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id))
            return box;
        const tbox_layout_box *found = tbox_test_split_find(box->first_child, id);
        if (found != NULL)
            return found;
    }
    return NULL;
}

static bool tbox_test_split_text(const tbox_layout_box *box, const char *text) {
    for (; box != NULL; box = box->next_sibling) {
        for (size_t i = 0; i < box->text_run_count; i++)
            if (tbox_string_view_equal_cstr(box->text_runs[i].text, text)) return true;
        if (tbox_test_split_text(box->first_child, text)) return true;
    }
    return false;
}

int tbox_test_inline_split_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct {
        const char *html, *extra;
        double height, block_y;
    } cases[] = {
        { "<div id='host'><span>A<i id='block'>B</i>C</span></div>",                              "",                                                                                                                      70, 20 },
        { "<div id='host'><span>A<i id='block'>B</i>C</span></div>",                              "#block{margin:10px 0 15px}",                                                                                            95, 30 },
        { "<div id='host'><span>A<b>X<i id='block'>B</i>Y</b>C</span></div>",                     "",                                                                                                                      70, 20 },
        { "<p id='host'><span>A<i id='block'>B</i>C</span></p>",                                  "",                                                                                                                      70, 20 },
        { "<div id='host'><span><i id='block'>B</i></span></div>",                                "",                                                                                                                      30, 0  },
        { "<div id='host'><span>A<i id='block'>B</i></span></div>",                               "",                                                                                                                      50, 20 },
        { "<div id='host'><span><i id='block'>B</i>C</span></div>",                               "",                                                                                                                      50, 0  },
        { "<div id='host'><span>A<i id='block'>B</i><button id='button'>C</button></span></div>", "button{width:20px;height:20px;padding:0;border:0}",                                                                     70, 20 },
        { "<button id='host'><span>A<i id='block'>B</i>C</span></button>",                        "#host{padding:0;border:0}",                                                                                             70, 20 },
        { "<pre id='host'><span>A<i id='block'>B</i>C</span></pre>",                              "",                                                                                                                      70, 20 },
        { "<div id='host'><span>A<i id='block'>B<em id='badge'></em></i>C</span></div>",          "#host{position:relative;padding:12px;border:2px solid}#badge{position:absolute;left:6px;top:5px;width:5px;height:5px}", 70, 20 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char css[512];
        snprintf(css, sizeof(css),
            "#host{margin:0;width:200px;font:16px/20px sans-serif}"
            "#block{display:block;height:30px;font-style:normal}b{font-weight:normal}%s",
            cases[i].extra);
        tbox_context *ctx = tbox_context_open(cases[i].html, strlen(cases[i].html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_css_selector_node_set nodes = tbox_css_selector_select(tbox_html_document_root(ctx->document), "#block", 6);
        TBOX_TEST_REQUIRE(nodes.count == 1);
        const tbox_html_node *original = nodes.items[0], *parent = original->parent, *next = original->next_sibling;
        for (int frame = 0; frame < 2; frame++) {
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *host = tbox_test_split_find(ctx->root, "host"), *block = tbox_test_split_find(ctx->root, "block");
            TBOX_TEST_REQUIRE(host != NULL && block != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(host->content_box.height - cases[i].height) < 1e-6, cases[i].html);
            TBOX_TEST_ASSERT(fabs(block->border_box.y - host->content_box.y - cases[i].block_y) < 1e-6);
            TBOX_TEST_ASSERT(block->node == original && original->parent == parent && original->next_sibling == next);
            if (i == 10) {
                const tbox_layout_box *badge = tbox_test_split_find(ctx->root, "badge");
                TBOX_TEST_REQUIRE(badge != NULL);
                TBOX_TEST_ASSERT(fabs(badge->border_box.x - host->padding_box.x - 6) < 1e-6);
                TBOX_TEST_ASSERT(fabs(badge->border_box.y - host->padding_box.y - 5) < 1e-6);
            }
            if (i == 7) {
                const tbox_layout_box *button = tbox_test_split_find(ctx->root, "button");
                TBOX_TEST_REQUIRE(button != NULL);
                TBOX_TEST_ASSERT(tbox_context_hit_test(ctx, button->border_box.x + 5, button->border_box.y + 5)->node == button->node);
                if (frame == 0)
                    TBOX_TEST_ASSERT(tbox_context_dispatch_key(ctx, &(tbox_key_event){ TBOX_KEY_TAB, true, false, false }));
                else
                    TBOX_TEST_ASSERT(tbox_context_focused_node(ctx) == button->node);
            }
        }
        tbox_css_selector_node_set_destroy(&nodes);
        tbox_context_close(ctx);
    }
    const char *html = "<ol><li>First</li><li id='host'><span>A<i id='block'>B</i>C</span></li><li>Third</li></ol>";
    const char *css = "ol{margin:0;padding-left:30px}li{font:16px/20px sans-serif}#block{display:block;height:30px}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 250, &list);
    const tbox_layout_box *host = tbox_test_split_find(ctx->root, "host");
    TBOX_TEST_REQUIRE(host != NULL);
    TBOX_TEST_ASSERT(tbox_test_split_text(host->first_child, "2."));
    TBOX_TEST_ASSERT(!tbox_test_split_text(host->first_child, "3."));
    tbox_context_close(ctx);
    return failures;
}
