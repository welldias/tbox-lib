#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <tbox/tbox.h>

static const tbox_layout_box *tbox_test_snap_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_html_attribute *attr = box->node != NULL ? tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id")) : NULL;
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id))
            return box;
        const tbox_layout_box *child = tbox_test_snap_find(box->first_child, id);
        if (child != NULL)
            return child;
    }
    return NULL;
}

int tbox_test_scroll_snap_axes_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    {
        const char *tree  = "<body><p id='port'>Text</p></body>";
        const char *css   = "@layer a{#port{overscroll-behavior:contain none;scroll-snap-type:x mandatory;scroll-snap-align:end center}}"
                            "#port{overscroll-behavior:auto;overscroll-behavior-x:revert-layer;scroll-snap-type:both proximity;"
                            "scroll-snap-type:revert-layer;scroll-snap-align:start;scroll-snap-align:revert-layer}";
        tbox_context *ctx = tbox_context_open(tree, strlen(tree), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 500, 200, &list);
        const tbox_layout_box *port = tbox_test_snap_find(ctx->root, "port");
        TBOX_TEST_REQUIRE(port != NULL);
        TBOX_TEST_ASSERT(port->style->overscroll_x == TBOX_STYLE_OVERSCROLL_CONTAIN && port->style->overscroll_y == TBOX_STYLE_OVERSCROLL_AUTO);
        TBOX_TEST_ASSERT(port->style->scroll_snap_type_x == TBOX_STYLE_SCROLL_SNAP_MANDATORY && port->style->scroll_snap_type == TBOX_STYLE_SCROLL_SNAP_NONE);
        TBOX_TEST_ASSERT(port->style->scroll_snap_align == TBOX_STYLE_SCROLL_SNAP_ALIGN_END && port->style->scroll_snap_align_inline == TBOX_STYLE_SCROLL_SNAP_ALIGN_CENTER);
        tbox_context_close(ctx);

        css = "#port{writing-mode:vertical-rl;overscroll-behavior-block:contain;overscroll-behavior-inline:none;scroll-snap-type:block mandatory}";
        ctx = tbox_context_open(tree, strlen(tree), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_context_run_frame(ctx, 500, 200, &list);
        port = tbox_test_snap_find(ctx->root, "port");
        TBOX_TEST_REQUIRE(port != NULL);
        const tbox_style *style = tbox_style_table_find(&ctx->styles, port->node);
        TBOX_TEST_REQUIRE(style != NULL);
        TBOX_TEST_ASSERT(style->overscroll_x == TBOX_STYLE_OVERSCROLL_CONTAIN && style->overscroll_y == TBOX_STYLE_OVERSCROLL_NONE);
        TBOX_TEST_ASSERT(style->scroll_snap_type_x == TBOX_STYLE_SCROLL_SNAP_MANDATORY && style->scroll_snap_type == TBOX_STYLE_SCROLL_SNAP_NONE);
        tbox_context_close(ctx);
    }
    static const struct {
        const char *type, *align, *extra;
        double delta, expected;
    } cases[] = {
        { "x mandatory",      "none start",  "",                                                             160,  200  },
        { "inline mandatory", "none start",  "",                                                             160,  200  },
        { "x proximity",      "none start",  "",                                                             40,   40   },
        { "x mandatory",      "none start",  ".item{scroll-snap-stop:always}",                               260,  100  },
        { "x mandatory",      "none start",  "#port{direction:rtl}",                                         -160, -200 },
        { "both mandatory",   "none start",  ".item{scroll-margin-left:5px}#port{scroll-padding-left:10px}", 160,  185  },
        { "x mandatory",      "none center", "",                                                             160,  200  },
    };
    const char *html = "<body><div id='port'><div id='wide'><i class='item'></i><i class='item'></i>"
                       "<i class='item'></i><i class='item'></i></div></div></body>";
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char css[768];
        snprintf(css, sizeof(css),
            "body{margin:0}#port{width:100px;height:40px;overflow:auto;scroll-snap-type:%s}"
            "#wide{width:400px;height:20px;font-size:0;line-height:0;white-space:nowrap}"
            ".item{display:inline-block;width:100px;height:20px;scroll-snap-align:%s}%s",
            cases[i].type, cases[i].align, cases[i].extra);
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_set_animation_time(ctx, 0);
        tbox_context_run_frame(ctx, 500, 200, &list);
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, cases[i].delta, 0));
        static const double times[] = { 0.01, 0.2, 0.6 };
        for (size_t j = 0; j < sizeof(times) / sizeof(times[0]); j++) {
            tbox_context_set_animation_time(ctx, times[j]);
            tbox_context_run_frame(ctx, 500, 200, &list);
        }
        const tbox_layout_box *wide = tbox_test_snap_find(ctx->root, "wide");
        TBOX_TEST_REQUIRE(wide != NULL);
        double offset = (i == 4 ? -300 : 0) - wide->border_box.x;
        TBOX_TEST_ASSERT_MSG(fabs(offset - cases[i].expected) < 1e-6, cases[i].type);
        TBOX_TEST_ASSERT(!tbox_context_animations_active(ctx));
        tbox_context_close(ctx);
    }
    /* Oversized areas keep interior offsets, while nested points still
     * constrain gaps no wider than the snapport. */
    for (int nested = 0; nested < 2; nested++) {
        html              = "<body><div id='port'><div id='wide'><div id='big'><i id='nested'></i></div><div id='next'></div></div></div></body>";
        const char *css   = "body{margin:0}#port{width:100px;height:40px;overflow:auto;scroll-snap-type:x mandatory}"
                            "#wide{width:500px;height:20px;font-size:0;line-height:0;white-space:nowrap}"
                            "#big{display:inline-block;width:300px;height:20px;scroll-snap-align:none start}"
                            "#next{display:inline-block;width:100px;height:20px;scroll-snap-align:none start}"
                            "i{display:block;margin-left:100px;width:20px;height:20px}";
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        ctx->prefers_reduced_motion = true;
        tbox_context_set_animation_time(ctx, 0);
        tbox_context_run_frame(ctx, 500, 300, &list);
        if (nested) {
            const tbox_layout_box *item = tbox_test_snap_find(ctx->root, "nested");
            TBOX_TEST_REQUIRE(item != NULL);
            tbox_html_node_set_attribute(ctx->document, (tbox_html_node *)item->node, tbox_string_view_from_cstr("style"), tbox_string_view_from_cstr("scroll-snap-align:none start"));
            tbox_context_run_frame(ctx, 500, 300, &list);
        }
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 60, 0));
        tbox_context_set_animation_time(ctx, 0.01);
        tbox_context_run_frame(ctx, 500, 300, &list);
        tbox_context_set_animation_time(ctx, 0.2);
        tbox_context_run_frame(ctx, 500, 300, &list);
        const tbox_layout_box *wide = tbox_test_snap_find(ctx->root, "wide");
        TBOX_TEST_REQUIRE(wide != NULL);
        TBOX_TEST_ASSERT(fabs(wide->border_box.x + (nested ? 100 : 60)) < 1e-6);
        tbox_context_close(ctx);
    }
    /* Candidates must be visible in the other axis, including its offset. */
    for (int down = 0; down < 3; down++) {
        html              = "<body><div id='port'><div id='wide'><i id='a'></i><i id='off'></i><i id='b'></i></div></div></body>";
        const char *css   = "body{margin:0}#port{width:100px;height:40px;overflow:auto;scroll-snap-type:x mandatory}"
                            "#wide{width:500px;height:300px;position:relative}i{position:absolute;width:100px;height:20px;top:0;scroll-snap-align:none start}"
                            "#a{left:0}#off{left:100px;top:200px}#b{left:200px}";
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        ctx->prefers_reduced_motion = true;
        tbox_context_set_animation_time(ctx, 0);
        tbox_context_run_frame(ctx, 500, 300, &list);
        if (down == 2) {
            const tbox_layout_box *off = tbox_test_snap_find(ctx->root, "off");
            TBOX_TEST_REQUIRE(off != NULL);
            tbox_html_node_set_attribute(ctx->document, (tbox_html_node *)off->node, tbox_string_view_from_cstr("style"), tbox_string_view_from_cstr("position:fixed;top:0"));
            tbox_context_run_frame(ctx, 500, 300, &list);
        }
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 80, down == 1 ? 180 : 0));
        tbox_context_set_animation_time(ctx, 0.01);
        tbox_context_run_frame(ctx, 500, 300, &list);
        tbox_context_set_animation_time(ctx, 0.2);
        tbox_context_run_frame(ctx, 500, 300, &list);
        const tbox_layout_box *wide = tbox_test_snap_find(ctx->root, "wide");
        TBOX_TEST_REQUIRE(wide != NULL);
        TBOX_TEST_ASSERT(fabs(wide->border_box.x + (down == 1 ? 100 : 0)) < 1e-6);
        tbox_context_close(ctx);
    }
    /* A snapped element keeps its identity when earlier content grows. */
    {
        html              = "<body><div id='port'><div id='wide'><i id='a'></i><i></i><i id='c'></i><i id='d'></i></div></div></body>";
        const char *css   = "body{margin:0}#port{width:100px;height:40px;overflow:auto;scroll-snap-type:x mandatory}"
                            "#wide{width:500px;height:20px;white-space:nowrap;font-size:0;line-height:0}"
                            "i{display:inline-block;width:100px;height:20px;scroll-snap-align:none start}";
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        ctx->prefers_reduced_motion = true;
        tbox_context_set_animation_time(ctx, 0);
        tbox_context_run_frame(ctx, 500, 300, &list);
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 160, 0));
        tbox_context_set_animation_time(ctx, 0.01);
        tbox_context_run_frame(ctx, 500, 300, &list);
        tbox_context_set_animation_time(ctx, 0.2);
        tbox_context_run_frame(ctx, 500, 300, &list);
        const tbox_layout_box *c = tbox_test_snap_find(ctx->root, "c");
        const tbox_layout_box *a = tbox_test_snap_find(ctx->root, "a");
        TBOX_TEST_REQUIRE(c != NULL && a != NULL);
        TBOX_TEST_ASSERT(fabs(c->border_box.x) < 1e-6);
        tbox_html_node_set_attribute(ctx->document, (tbox_html_node *)a->node, tbox_string_view_from_cstr("style"), tbox_string_view_from_cstr("width:150px"));
        tbox_context_run_frame(ctx, 500, 300, &list);
        c = tbox_test_snap_find(ctx->root, "c");
        TBOX_TEST_REQUIRE(c != NULL);
        TBOX_TEST_ASSERT(fabs(c->border_box.x) < 1e-6);
        const tbox_layout_box *wide = tbox_test_snap_find(ctx->root, "wide");
        TBOX_TEST_REQUIRE(wide != NULL);
        TBOX_TEST_ASSERT(fabs(wide->border_box.x + 250) < 1e-6);
        tbox_html_node_remove((tbox_html_node *)c->node);
        tbox_context_run_frame(ctx, 500, 300, &list);
        const tbox_layout_box *d = tbox_test_snap_find(ctx->root, "d");
        TBOX_TEST_REQUIRE(d != NULL);
        TBOX_TEST_ASSERT(fabs(d->border_box.x) < 1e-6);
        tbox_context_close(ctx);
    }
    for (int contain = 0; contain < 2; contain++) {
        html = "<body><div id='outer'><div style='width:400px'><div id='port'><div id='wide'></div></div></div></div></body>";
        char css[512];
        snprintf(css, sizeof(css),
            "body{margin:0}#outer{width:100px;height:80px;overflow:auto}"
            "#port{width:80px;height:40px;overflow:auto;overscroll-behavior-x:%s}#wide{width:300px;height:20px}",
            contain ? "contain" : "auto");
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 500, 200, &list);
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 1000, 0));
        tbox_context_run_frame(ctx, 500, 200, &list);
        TBOX_TEST_ASSERT(tbox_context_scroll_axes(ctx, 10, 10, 20, 0) == !contain);
        tbox_context_close(ctx);
    }
    return failures;
}
