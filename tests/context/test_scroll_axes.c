#include <tbox/tbox.h>

#include <math.h>
#include <string.h>

#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"

static const tbox_layout_box *tbox_test_scroll_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id))
            return box;
        const tbox_layout_box *child = tbox_test_scroll_find(box->first_child, id);
        if (child != NULL)
            return child;
    }
    return NULL;
}

int tbox_test_scroll_axes_run(tbox_font_face_cache *fonts) {
    int failures      = 0;
    const char *html  = "<body><div id='port'><div id='wide'>Text</div><i id='fixed'></i>"
                        "<i id='external'></i></div></body>";
    const char *css   = "body{margin:0;font:16px/20px sans-serif}#port{width:100px;height:60px;overflow:auto;"
                        "scrollbar-width:auto;scrollbar-color:#123456 #abcdef}#wide{width:300px;height:180px;background:red}"
                        "i{width:5px;height:5px;left:50px;top:10px}#fixed{position:fixed}#external{position:absolute}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 250, &list);
    const tbox_layout_box *port = tbox_test_scroll_find(ctx->root, "port");
    TBOX_TEST_REQUIRE(port != NULL);
    TBOX_TEST_ASSERT(fabs(port->scroll_content_width - 300) < 1e-6);
    TBOX_TEST_ASSERT(!tbox_context_scroll_axes(NULL, 0, 0, 1, 1));
    TBOX_TEST_ASSERT(!tbox_context_scroll_axes(ctx, 10, 10, NAN, 1));
    TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 50, 30));
    tbox_context_run_frame(ctx, 400, 250, &list);
    const tbox_layout_box *wide     = tbox_test_scroll_find(ctx->root, "wide");
    const tbox_layout_box *fixed    = tbox_test_scroll_find(ctx->root, "fixed");
    const tbox_layout_box *external = tbox_test_scroll_find(ctx->root, "external");
    TBOX_TEST_REQUIRE(wide != NULL && fixed != NULL && external != NULL);
    TBOX_TEST_ASSERT(fabs(wide->border_box.x + 50) < 1e-6 && fabs(wide->border_box.y + 30) < 1e-6);
    TBOX_TEST_ASSERT(fabs(fixed->border_box.x - 50) < 1e-6 && fabs(fixed->border_box.y - 10) < 1e-6);
    TBOX_TEST_ASSERT(fabs(external->border_box.x - 50) < 1e-6 && fabs(external->border_box.y - 10) < 1e-6);
    TBOX_TEST_ASSERT(tbox_context_hit_test(ctx, 110, 30)->node != wide->node);
    /* Horizontal thumb and vertical thumb both paint; rails avoid the corner. */
    uint32_t pixels[400 * 250] = { 0 };
    tbox_raster_display_list(pixels, 400, 250, &list);
    TBOX_TEST_ASSERT(pixels[55 * 400 + 25] == 0xff123456u);
    TBOX_TEST_ASSERT(pixels[55 * 400 + 85] == 0xffabcdefu);
    TBOX_TEST_ASSERT(pixels[20 * 400 + 95] == 0xff123456u);
    TBOX_TEST_ASSERT(tbox_context_scrollbar_press(ctx, 25, 55));
    TBOX_TEST_ASSERT(tbox_context_scrollbar_drag(ctx, 500, 55));
    tbox_context_scrollbar_release(ctx);
    tbox_context_run_frame(ctx, 400, 250, &list);
    wide = tbox_test_scroll_find(ctx->root, "wide");
    TBOX_TEST_ASSERT(fabs(wide->border_box.x + 200) < 1e-6);
    TBOX_TEST_ASSERT(!tbox_context_scroll_axes(ctx, 10, 10, 100, 0));
    TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, -1000, -1000));
    tbox_context_run_frame(ctx, 400, 250, &list);
    TBOX_TEST_ASSERT(tbox_context_scrollbar_press(ctx, 85, 55)); /* page click */
    tbox_context_scrollbar_release(ctx);
    tbox_context_run_frame(ctx, 400, 250, &list);
    wide = tbox_test_scroll_find(ctx->root, "wide");
    TBOX_TEST_ASSERT(fabs(wide->border_box.x + 100) < 1e-6);
    tbox_context_close(ctx);

    /* Part minima and pointer states belong to each physical axis. */
    const char *parts_html = "<body><div id='port'><div id='wide'></div></div></body>";
    const char *parts_css = "body{margin:0}#port{width:200px;height:120px;overflow:auto;scrollbar-width:auto}"
        "#wide{width:1000px;height:600px}"
        "#port::-tbox-scrollbar-thumb{margin:0;border:0;min-width:40%;min-height:35px;background:#123456}"
        "#port::-tbox-scrollbar-thumb:hover{background:#abcdef}"
        "#port::-tbox-scrollbar-thumb:active{background:#fedcba}";
    ctx = tbox_context_open(parts_html, strlen(parts_html), parts_css, strlen(parts_css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    for (int hovered_axis = -1; hovered_axis < 2; hovered_axis++) {
        if (hovered_axis >= 0)
            TBOX_TEST_ASSERT(tbox_context_update_hover(ctx, true, hovered_axis ? 30 : 195, hovered_axis ? 115 : 15));
        tbox_context_run_frame(ctx, 400, 250, &list);
        unsigned normal_count = 0, hover_count = 0;
        for (size_t i = 0; i < list.count; i++) {
            const tbox_paint_op *op = &list.items[i];
            if (op->kind != TBOX_PAINT_FILL_RECT || op->color.a != 255) continue;
            bool normal = op->color.r == 0x12 && op->color.g == 0x34 && op->color.b == 0x56;
            bool hover = op->color.r == 0xab && op->color.g == 0xcd && op->color.b == 0xef;
            if (!normal && !hover) continue;
            bool horizontal = op->rect.width > op->rect.height;
            TBOX_TEST_ASSERT(fabs(horizontal ? op->rect.width - 76 : op->rect.height - 35) < 1e-6);
            TBOX_TEST_ASSERT(hover == (hovered_axis >= 0 && horizontal == (hovered_axis != 0)));
            normal_count += normal;
            hover_count += hover;
        }
        TBOX_TEST_ASSERT(normal_count == (hovered_axis < 0 ? 2u : 1u));
        TBOX_TEST_ASSERT(hover_count == (hovered_axis < 0 ? 0u : 1u));
    }
    TBOX_TEST_ASSERT(tbox_context_scrollbar_press(ctx, 30, 115));
    tbox_context_run_frame(ctx, 400, 250, &list);
    unsigned active_count = 0;
    for (size_t i = 0; i < list.count; i++) {
        const tbox_paint_op *op = &list.items[i];
        if (op->kind == TBOX_PAINT_FILL_RECT && op->color.r == 0xfe && op->color.g == 0xdc) {
            active_count++;
            TBOX_TEST_ASSERT(op->rect.width > op->rect.height);
        }
    }
    TBOX_TEST_ASSERT(active_count == 1);
    tbox_context_scrollbar_release(ctx);
    TBOX_TEST_ASSERT(tbox_context_update_hover(ctx, false, 0, 0));
    tbox_context_close(ctx);

    /* RTL starts at its right edge; moving left uses a negative offset. */
    css = "body{margin:0}#port{direction:rtl;width:100px;height:60px;overflow:auto}#wide{width:300px;height:20px}";
    ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_context_run_frame(ctx, 400, 250, &list);
    port = tbox_test_scroll_find(ctx->root, "port");
    wide = tbox_test_scroll_find(ctx->root, "wide");
    TBOX_TEST_REQUIRE(port != NULL && wide != NULL);
    TBOX_TEST_ASSERT(fabs(port->scroll_content_left + 200) < 1e-6);
    TBOX_TEST_ASSERT(fabs(wide->border_box.x + 200) < 1e-6);
    TBOX_TEST_ASSERT(!tbox_context_scroll_axes(ctx, 10, 10, 10, 0));
    TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, -200, 0));
    tbox_context_run_frame(ctx, 400, 250, &list);
    wide = tbox_test_scroll_find(ctx->root, "wide");
    TBOX_TEST_ASSERT(fabs(wide->border_box.x) < 1e-6);
    tbox_context_close(ctx);

    /* A text-bearing scroll container moves its own runs, too. */
    html = "<body><p id='port'>A very long unwrapped line of text for scrolling.</p></body>";
    css  = "body{margin:0;font:16px/20px sans-serif}#port{margin:0;width:100px;height:40px;overflow:auto;white-space:nowrap}";
    ctx  = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_context_run_frame(ctx, 400, 250, &list);
    port = tbox_test_scroll_find(ctx->root, "port");
    TBOX_TEST_REQUIRE(port != NULL && port->text_run_count != 0);
    double old_x = port->text_runs[0].rect.x;
    TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 30, 0));
    tbox_context_run_frame(ctx, 400, 250, &list);
    port = tbox_test_scroll_find(ctx->root, "port");
    TBOX_TEST_ASSERT(fabs(port->text_runs[0].rect.x - old_x + 30) < 1e-6);
    tbox_context_close(ctx);

    /* Focus reveal uses horizontal scroll-padding and scroll-margin. */
    html = "<body><div id='port'><div id='wide'><button id='button'>B</button></div></div></body>";
    css  = "body{margin:0}#port{width:100px;height:60px;overflow:auto;scroll-padding-right:5px}"
           "#wide{width:300px;height:20px}button{margin-left:250px;scroll-margin-right:5px;width:20px;height:20px;padding:0;border:0}";
    ctx  = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_context_run_frame(ctx, 400, 250, &list);
    TBOX_TEST_ASSERT(tbox_context_dispatch_key(ctx, &(tbox_key_event){ TBOX_KEY_TAB, true, false, false }));
    tbox_context_run_frame(ctx, 400, 250, &list);
    const tbox_layout_box *button = tbox_test_scroll_find(ctx->root, "button");
    TBOX_TEST_REQUIRE(button != NULL);
    TBOX_TEST_ASSERT(fabs(button->border_box.x - 70) < 1e-6);
    tbox_context_close(ctx);
    css = "body{margin:0}#port{width:100px;height:60px;overflow:hidden;scroll-padding-right:5px}"
          "#wide{width:300px;height:20px}button{margin-left:250px;scroll-margin-right:5px;width:20px;height:20px;padding:0;border:0}";
    ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_context_run_frame(ctx, 400, 250, &list);
    TBOX_TEST_ASSERT(!tbox_context_scroll_axes(ctx, 10, 10, 100, 0));
    TBOX_TEST_ASSERT(tbox_context_dispatch_key(ctx, &(tbox_key_event){ TBOX_KEY_TAB, true, false, false }));
    tbox_context_run_frame(ctx, 400, 250, &list);
    button = tbox_test_scroll_find(ctx->root, "button");
    TBOX_TEST_REQUIRE(button != NULL);
    TBOX_TEST_ASSERT(fabs(button->border_box.x - 70) < 1e-6);
    tbox_context_close(ctx);

    for (int always = 0; always < 2; always++) {
        html = "<body><div id='port'><div></div></div></body>";
        css  = always ? "body{margin:0}#port{width:100px;height:60px;overflow:scroll;scrollbar-width:auto}" : "body{margin:0}#port{width:100px;height:60px;overflow:auto;scrollbar-width:auto}";
        ctx  = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_context_run_frame(ctx, 400, 250, &list);
        TBOX_TEST_ASSERT(tbox_context_scrollbar_press(ctx, 25, 55) == (always != 0));
        if (always) {
            TBOX_TEST_ASSERT(tbox_context_scrollbar_drag(ctx, 500, 55));
            tbox_context_scrollbar_release(ctx);
            tbox_context_run_frame(ctx, 400, 250, &list);
            TBOX_TEST_REQUIRE(ctx->scroll_states != NULL);
            TBOX_TEST_ASSERT(ctx->scroll_states->axes[1].y == 0);
        }
        TBOX_TEST_ASSERT(!tbox_context_scroll_axes(ctx, 10, 10, 100, 100));
        tbox_context_close(ctx);
    }
    return failures;
}
