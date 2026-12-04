#include <string.h>
#include <tbox/tbox.h>

#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"

int tbox_test_cascade_layers_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *application, *document; unsigned red, blue; bool conditional; } cases[] = {
        { "@layer base,theme;", "@layer theme{p{color:rgb(21,43,65)}} @layer base{p{color:rgb(65,43,21)}}", 21, 65, false },
        { "@layer base,theme; @layer theme{p{color:rgb(21,43,65)!important}}", "@layer base{p{color:rgb(65,43,21)!important}}", 65, 21, false },
        { "@layer base,theme; @layer theme{.widget{&{color:rgb(21,43,65)}}}", "@layer base{#x{color:rgb(65,43,21)}}", 21, 65, false },
        { "@media(min-width:600px){@layer a;}", "@layer b,a; @layer a{p{color:rgb(21,43,65)}} @layer b{p{color:rgb(65,43,21)}}", 21, 65, true },
        { "@container(min-width:999999px){@media(min-width:600px){@layer a;}}", "@layer b,a; @layer a{p{color:rgb(21,43,65)}} @layer b{p{color:rgb(65,43,21)}}", 21, 65, true },
        { "@media(min-width:600px){@layer a;}", "@layer b,a; @layer a{p{color:rgb(21,43,65)!important}} @layer b{p{color:rgb(65,43,21)!important}}", 65, 21, true },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder html;
        tbox_string_builder_init(&html, &arena, 256);
        tbox_string_builder_append_view(&html, tbox_string_view_from_cstr("<html><head><style>"));
        tbox_string_builder_append_view(&html, tbox_string_view_from_cstr(cases[i].document));
        tbox_string_builder_append_view(&html, tbox_string_view_from_cstr("</style></head><body><p id='x' class='widget'>Text</p></body></html>"));
        tbox_string_view source = tbox_string_builder_finish(&html);
        tbox_context *ctx = tbox_context_open(source.data, source.size, cases[i].application, strlen(cases[i].application), fonts, NULL);
        tbox_arena_destroy(&arena);
        TBOX_TEST_REQUIRE(ctx != NULL);
        const tbox_html_node *node = tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("x"));
        TBOX_TEST_REQUIRE(node != NULL);
        for (size_t frame = 0; frame < 3; frame++) {
            tbox_display_list list;
            tbox_context_run_frame(ctx, frame == 1 ? 800 : 400, 600, &list);
            const tbox_style *style = tbox_style_table_find(&ctx->styles, node);
            TBOX_TEST_REQUIRE(style != NULL);
            bool reverse = cases[i].conditional && frame == 1;
            TBOX_TEST_ASSERT(style->color.r == (reverse ? cases[i].blue : cases[i].red) && style->color.g == 43 &&
                style->color.b == (reverse ? cases[i].red : cases[i].blue));
        }
        tbox_context_close(ctx);
    }
    {
        const char *html = "<article id='a' class='card all'><h2 id='h'>Heading</h2><p>Text</p></article><section id='s' class='card'>Other</section>";
        const char *css = ".card{background:white;padding:12px;margin:8px} @layer base{article{border:3px solid green;color:green;font-size:18px}} @layer theme{article{color:red;border-color:red;font-size:12px} .all{all:revert-layer}}";
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        for (size_t frame = 0; frame < 2; frame++) {
            tbox_display_list list;
            tbox_context_run_frame(ctx, 800, 600, &list);
            const tbox_style *a = tbox_style_table_find(&ctx->styles, tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("a")));
            const tbox_style *h = tbox_style_table_find(&ctx->styles, tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("h")));
            const tbox_style *s = tbox_style_table_find(&ctx->styles, tbox_context_get_element_by_id(ctx, tbox_string_view_from_cstr("s")));
            TBOX_TEST_REQUIRE(a != NULL && h != NULL && s != NULL);
            TBOX_TEST_ASSERT(a->display == TBOX_STYLE_DISPLAY_BLOCK && h->display == TBOX_STYLE_DISPLAY_BLOCK);
            TBOX_TEST_ASSERT(a->border_width == 3 && a->border_color.g == 128 && a->font_size == 18);
            TBOX_TEST_ASSERT(a->background_color.r == 255 && a->background_color.a == 255 && a->padding[0].value == 12);
            TBOX_TEST_ASSERT(s->background_color.r == 255 && s->background_color.a == 255);
        }
        tbox_context_close(ctx);
    }
    return failures;
}
