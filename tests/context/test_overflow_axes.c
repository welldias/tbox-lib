#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <tbox/tbox.h>

static const tbox_layout_box *tbox_test_overflow_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id))
            return box;
        const tbox_layout_box *found = tbox_test_overflow_find(box->first_child, id);
        if (found != NULL)
            return found;
    }
    return NULL;
}

int tbox_test_overflow_axes_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct {
        const char *value;
        tbox_style_overflow x, y;
        bool right, below;
    } cases[] = {
        { "clip visible",                                TBOX_STYLE_OVERFLOW_Y_CLIP,    TBOX_STYLE_OVERFLOW_Y_VISIBLE, false, true  },
        { "visible clip",                                TBOX_STYLE_OVERFLOW_Y_VISIBLE, TBOX_STYLE_OVERFLOW_Y_CLIP,    true,  false },
        { "clip",                                        TBOX_STYLE_OVERFLOW_Y_CLIP,    TBOX_STYLE_OVERFLOW_Y_CLIP,    false, false },
        { "clip auto",                                   TBOX_STYLE_OVERFLOW_Y_HIDDEN,  TBOX_STYLE_OVERFLOW_Y_AUTO,    false, false },
        { "scroll visible",                              TBOX_STYLE_OVERFLOW_Y_SCROLL,  TBOX_STYLE_OVERFLOW_Y_AUTO,    false, false },
        { "clip auto;overflow-y:initial",                TBOX_STYLE_OVERFLOW_Y_CLIP,    TBOX_STYLE_OVERFLOW_Y_VISIBLE, false, true  },
        { "clip auto;overflow-y:var(--missing,initial)", TBOX_STYLE_OVERFLOW_Y_CLIP,    TBOX_STYLE_OVERFLOW_Y_VISIBLE, false, true  },
        { "auto;overflow-x:initial",                     TBOX_STYLE_OVERFLOW_Y_AUTO,    TBOX_STYLE_OVERFLOW_Y_AUTO,    false, false },
    };
    const char *html = "<body><div id='port'><div id='child'></div></div></body>";
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char css[512];
        snprintf(css, sizeof(css),
            "body{margin:0}#port{width:50px;height:20px;overflow:%s;scrollbar-width:none}"
            "#child{width:100px;height:60px;background:red}",
            cases[i].value);
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 200, 100, &list);
        const tbox_layout_box *port = tbox_test_overflow_find(ctx->root, "port"), *child = tbox_test_overflow_find(ctx->root, "child");
        TBOX_TEST_REQUIRE(port != NULL && child != NULL);
        TBOX_TEST_ASSERT(port->style->overflow_x == cases[i].x && port->style->overflow_y == cases[i].y);
        uint32_t pixels[200 * 100];
        for (size_t j = 0; j < 200 * 100; j++)
            pixels[j] = 0xffffffffu;
        tbox_raster_display_list(pixels, 200, 100, &list);
        TBOX_TEST_ASSERT(pixels[10 * 200 + 10] == 0xffff0000u);
        TBOX_TEST_ASSERT((pixels[10 * 200 + 70] == 0xffff0000u) == cases[i].right);
        TBOX_TEST_ASSERT((pixels[40 * 200 + 10] == 0xffff0000u) == cases[i].below);
        const tbox_layout_box *right = tbox_context_hit_test(ctx, 70, 10), *below = tbox_context_hit_test(ctx, 10, 40);
        TBOX_TEST_ASSERT((right != NULL && right->node == child->node) == cases[i].right);
        TBOX_TEST_ASSERT((below != NULL && below->node == child->node) == cases[i].below);
        if (i < 3)
            TBOX_TEST_ASSERT(!tbox_context_scroll_axes(ctx, 10, 10, 10, 10));
        tbox_context_close(ctx);
    }
    /* Clip does not contain floats; flow-root can establish that context. */
    static const char *const contexts[] = { "overflow:clip", "overflow:hidden", "overflow:clip;display:flow-root" };
    for (size_t i = 0; i < sizeof(contexts) / sizeof(contexts[0]); i++) {
        char css[256];
        snprintf(css, sizeof(css), "body{margin:0}#port{width:100px;%s}#child{float:left;width:20px;height:30px}", contexts[i]);
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 200, 100, &list);
        const tbox_layout_box *port = tbox_test_overflow_find(ctx->root, "port");
        TBOX_TEST_REQUIRE(port != NULL);
        TBOX_TEST_ASSERT(fabs(port->content_box.height - (i == 0 ? 0 : 30)) < 1e-6);
        tbox_context_close(ctx);
    }
    html              = "<body><div id='port'><div style='width:300px'><button id='child'>B</button></div></div></body>";
    const char *css   = "body{margin:0}#port{width:100px;height:60px;overflow:clip}button{margin-left:250px;width:20px;height:20px;padding:0;border:0}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 100, &list);
    TBOX_TEST_ASSERT(tbox_context_dispatch_key(ctx, &(tbox_key_event){ TBOX_KEY_TAB, true, false, false }));
    tbox_context_run_frame(ctx, 400, 100, &list);
    const tbox_layout_box *child = tbox_test_overflow_find(ctx->root, "child");
    TBOX_TEST_REQUIRE(child != NULL);
    TBOX_TEST_ASSERT(fabs(child->border_box.x - 250) < 1e-6);
    tbox_context_close(ctx);
    return failures;
}
