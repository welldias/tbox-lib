#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <string.h>
#include <tbox/tbox.h>

static const tbox_layout_box *tbox_test_sticky_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id))
            return box;
        const tbox_layout_box *child = tbox_test_sticky_find(box->first_child, id);
        if (child != NULL)
            return child;
    }
    return NULL;
}

int tbox_test_sticky_axes_run(tbox_font_face_cache *fonts) {
    int failures     = 0;
    const char *html = "<body><div id='port'><div id='wide'><div id='section'><p id='sticky'>S</p></div></div></div></body>";
    static const struct {
        const char *extra;
        double dx, dy, x, y;
    } cases[] = {
        { "#sticky{left:5px;top:3px}",                                              50,  30, 5,   3   },
        { "#port{direction:rtl}#sticky{right:5px;top:3px}",                         -50, 30, 75,  3   },
        { "#section{width:60px}#sticky{left:5px;top:3px}",                          100, 30, -60, 3   },
        { "#section{width:100px;height:60px;overflow:hidden}#sticky{left:0;top:0}", 50,  30, -50, -30 },
        { "#sticky{left:10px;right:10px;width:120px;top:0}",                        50,  30, 10,  0   },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char css[768];
        snprintf(css, sizeof(css),
            "body{margin:0;font:16px/20px sans-serif}#port{width:100px;height:60px;overflow:auto}"
            "#wide,#section{width:300px;height:180px}#sticky{margin:0;width:20px;height:20px;position:sticky}%s",
            cases[i].extra);
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 250, &list);
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 40, cases[i].dx, cases[i].dy));
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_layout_box *sticky = tbox_test_sticky_find(ctx->root, "sticky");
        TBOX_TEST_REQUIRE(sticky != NULL && sticky->text_run_count == 1);
        TBOX_TEST_ASSERT_MSG(fabs(sticky->border_box.x - cases[i].x) < 1e-6, cases[i].extra);
        TBOX_TEST_ASSERT_MSG(fabs(sticky->border_box.y - cases[i].y) < 1e-6, cases[i].extra);
        TBOX_TEST_ASSERT(fabs(sticky->text_runs[0].line_y - sticky->content_box.y) < 1e-6);
        tbox_context_close(ctx);
    }
    return failures;
}
