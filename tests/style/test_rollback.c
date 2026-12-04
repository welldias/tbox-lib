#include <string.h>
#include <tbox/tbox.h>
#include "base/tbox_string.h"
#include "test_support.h"

int tbox_test_style_rollback_run(void) {
    int failures = 0;
    const char *html = "<p>Text</p>";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    static const struct { const char *css; double margins[4], size, width; } cases[] = {
        { "@layer a{p{margin:4px}} @layer b{p{margin:8px;margin-top:revert-layer}}", {4,8,8,8},16,0 },
        { "@layer a{p{margin:4px}} p{margin:8px;margin-top:revert-layer}", {4,8,8,8},16,0 },
        { "@layer a{p{margin:4px}} p{margin:8px;margin:revert-layer}", {4,4,4,4},16,0 },
        { "@layer a{p{margin-top:4px;margin-right:5px;margin-bottom:6px;margin-left:7px}} p{margin:8px;margin:revert-layer}", {4,5,6,7},16,0 },
        { "@layer a{p{margin:4px}} @layer b{p{margin:revert-layer}} p{margin:revert-layer}", {4,4,4,4},16,0 },
        { "@layer a{p{margin:2em}} p{font-size:24px;margin:8px;margin-top:revert-layer}", {48,8,8,8},24,0 },
        { "@layer a{p{font:24px sans-serif}} p{font:12px sans-serif;font-size:revert-layer;width:2em}", {0,0,0,0},24,48 },
        { "@layer a{p{font-size:24px;margin:4px;width:2em}} @layer b{p{font-size:12px;margin:8px;width:90px;all:revert-layer}}", {4,4,4,4},24,48 },
        { "@layer a{p{margin:4px}} p{--x:revert-layer;margin:8px;margin-top:var(--missing,revert-layer)}", {4,8,8,8},16,0 },
        { "@layer a{p{margin:4px}} p{margin:8px;margin-top:var(--missing,revert-layer);margin-left:9px!important}", {4,8,8,9},16,0 },
        { "@layer a{p{margin:4px}} p{margin:8px;all:revert-layer;margin-left:9px}", {4,4,4,9},16,0 },
        { "@layer a{p{margin:4px}} @layer b{p{margin:revert-layer!important}} @layer c{p{margin:8px!important}}", {4,4,4,4},16,0 },
        { "@layer a{p{margin:1px 2px 3px 4px}} p{direction:rtl;margin:8px;margin-inline-start:revert-layer}", {8,2,8,8},16,0 },
        { "@layer a{p{margin:1px 2px 3px 4px}} p{writing-mode:vertical-rl;direction:rtl;margin:8px;margin-inline-start:revert-layer}", {8,8,3,8},16,0 },
        { "@layer a{p{margin:1px 2px 3px 4px}} p{writing-mode:vertical-rl;margin:8px;margin-block-start:revert-layer}", {8,2,8,8},16,0 },
        { "@layer a{p{width:40px}} p{writing-mode:vertical-rl;width:90px;block-size:revert-layer}", {0,0,0,0},16,40 },
        { "@layer a{p{inline-size:40px}} p{width:90px;width:revert-layer}", {0,0,0,0},16,40 },
        { "p{margin:4px;all:bogus}", {4,4,4,4},16,0 },
        { "p{margin:4px;all:var(--missing,bogus)}", {0,0,0,0},16,0 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_css_stylesheet *sheet = tbox_css_parse(cases[i].css, strlen(cases[i].css));
        TBOX_TEST_REQUIRE(sheet != NULL);
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
        tbox_arena arena = tbox_arena_create(0);
        tbox_style style = tbox_style_resolve(&arena, node, NULL, &computed);
        for (size_t side = 0; side < 4; side++)
            TBOX_TEST_ASSERT_MSG(style.margin[side].value == cases[i].margins[side], cases[i].css);
        TBOX_TEST_ASSERT_MSG(style.font_size == cases[i].size, cases[i].css);
        if (cases[i].width != 0) TBOX_TEST_ASSERT_MSG(style.width.kind == TBOX_STYLE_LENGTH_PX && style.width.value == cases[i].width, cases[i].css);
        tbox_arena_destroy(&arena);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
    }
    {
        const char *css = "@layer a{p{border:4px solid currentColor;mask-type:luminance}} p{color:blue;border:8px solid red;border-top-color:revert-layer;mask-type:alpha;mask-type:revert-layer}";
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
        tbox_arena arena = tbox_arena_create(0);
        tbox_style style = tbox_style_resolve(&arena, node, NULL, &computed);
        TBOX_TEST_ASSERT(style.border_colors[0].b == 255 && style.border_colors[0].r == 0);
        TBOX_TEST_ASSERT(style.border_colors[1].r == 255 && style.border_colors[1].b == 0);
        TBOX_TEST_ASSERT(style.border_widths[0] == 8 && style.border_per_side);
        tbox_arena_destroy(&arena);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
    }
    {
        const char *css = "div{--tone:red;--Mixed:blue} p{--tone:revert;color:var(--tone);--Mixed:initial} span{color:var(--Mixed,green);background-color:var(--mixed,white)}";
        const char *tree = "<div><p><span>Child</span></p></div>";
        tbox_html_document *nested = tbox_html_parse(tree, strlen(tree));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        TBOX_TEST_REQUIRE(nested != NULL && sheet != NULL);
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet,TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table table = tbox_style_resolve_tree(&arena, tbox_html_document_root(nested), &source, 1);
        const tbox_html_node *p = tbox_html_document_root(nested)->first_child->first_child;
        const tbox_style *ps = tbox_style_table_find(&table, p), *ss = tbox_style_table_find(&table, p->first_child);
        TBOX_TEST_REQUIRE(ps != NULL && ss != NULL);
        TBOX_TEST_ASSERT(ps->color.r == 255 && ps->color.g == 0);
        TBOX_TEST_ASSERT(ss->color.r == 0 && ss->color.g == 128 && ss->color.b == 0);
        TBOX_TEST_ASSERT(ss->background_color.r == 255 && ss->background_color.g == 255);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(nested);
    }
    {
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder css;
        tbox_string_builder_init(&css, &arena, 1024);
        tbox_string_builder_append_view(&css, tbox_string_view_from_cstr("p{"));
        for (size_t i = 0; i < 70; i++) {
            char name[32];
            int size = snprintf(name, sizeof(name), "-unknown-%zu:initial;", i);
            tbox_string_builder_append_view(&css, tbox_string_view_make(name, (size_t)size));
        }
        tbox_string_builder_append_view(&css, tbox_string_view_from_cstr("padding:inherit}"));
        tbox_string_view text = tbox_string_builder_finish(&css);
        tbox_css_stylesheet *sheet = tbox_css_parse(text.data, text.size);
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
        tbox_css_computed_style empty = {0};
        tbox_style parent = tbox_style_resolve(&arena, node, NULL, &empty);
        for (size_t i = 0; i < 4; i++) parent.padding[i] = (tbox_style_length){.kind = TBOX_STYLE_LENGTH_PX, .value = 7};
        tbox_style child = tbox_style_resolve(&arena, node, &parent, &computed);
        TBOX_TEST_ASSERT(child.padding[0].value == 7 && child.padding[3].value == 7);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
        tbox_arena_destroy(&arena);
    }
    tbox_html_document_destroy(doc);
    return failures;
}
