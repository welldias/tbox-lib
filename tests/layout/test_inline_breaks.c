#include "base/tbox_arena.h"
#include "base/tbox_string.h"
#include "test_support.h"
#include <math.h>
#include <string.h>
#include <tbox/layout.h>

int tbox_test_inline_breaks_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct {
        const char *html, *css;
        int kind;
    } cases[] = {
        { "<p>WW <span>ab</span><em>cd</em>ef</p>",                     "p{width:60px}",                                                  0 },
        { "<p><span>ab</span><em>cd</em>ef</p>",                        "p{width:30px}",                                                  1 },
        { "<p>aa<span></span>bb</p>",                                   "p{width:35px}span{display:inline-block;width:30px;height:10px}", 2 },
        { "<p><span></span><span></span></p>",                          "p{width:35px}span{display:inline-block;width:30px;height:10px}", 3 },
        { "<div><i></i><p>abc<span>def</span>ghij</p></div>",           "div,p{width:90px}i{float:left;width:40px;height:40px}",          4 },
        { "<p>abc<wbr>def</p>",                                         "p{width:35px}",                                                  5 },
        { "<p><span>abc<wbr>def</span></p>",                            "p{width:35px}",                                                  5 },
        { "<p><wbr><wbr></p>",                                          "p{width:35px}",                                                  6 },
        { "<div><wbr></div>",                                           "div{width:35px}",                                                6 },
        { "<p>abc<wbr>def</p>",                                         "p{width:35px;white-space:nowrap}",                               7 },
        { "<p>abc<wbr style='display:none'>def</p>",                    "p{width:35px}",                                                  7 },
        { "<p><span style='white-space:nowrap'>abc<wbr>def</span></p>", "p{width:35px}",                                                  7 },
        { "<p>abc<wbr><br>def</p>",                                     "p{width:35px}",                                                  5 },
        { "<p>abc <wbr> def</p>",                                       "p{width:100px}",                                                 8 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_html_document *doc           = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        const tbox_html_node *node        = tbox_html_document_root(doc)->first_child;
        const char *base_css              = "p,div{font-size:16px;line-height:20px;margin:0}span,em{display:inline;font-style:normal}span{color:red}em{color:blue}";
        tbox_css_stylesheet *base         = tbox_css_parse(base_css, strlen(base_css));
        tbox_css_stylesheet *sheet        = tbox_css_parse(cases[i].css, strlen(cases[i].css));
        tbox_css_cascade_source sources[] = {
            { base,  TBOX_CSS_ORIGIN_AUTHOR },
            { sheet, TBOX_CSS_ORIGIN_AUTHOR }
        };
        tbox_arena arena        = tbox_arena_create(0);
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, sources, 2);
        tbox_layout_box *root   = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(root != NULL);
        if (cases[i].kind == 0 || cases[i].kind == 1) {
            TBOX_TEST_REQUIRE(root->text_run_count >= 3);
            double line = cases[i].kind == 0 ? 20 : 0;
            TBOX_TEST_ASSERT(fabs(root->content_box.height - (line + 20)) < 1e-6);
            for (size_t r = 0; r < root->text_run_count; r++) {
                const tbox_layout_text_run *run = &root->text_runs[r];
                bool prefix                     = tbox_string_view_equal_cstr(run->text, "WW");
                TBOX_TEST_ASSERT_MSG(fabs(run->line_y - (prefix ? 0 : line)) < 1e-6, cases[i].html);
            }
        } else if (cases[i].kind == 2) {
            TBOX_TEST_REQUIRE(root->text_run_count == 2 && root->first_child != NULL);
            TBOX_TEST_ASSERT(root->text_runs[0].line_y == 0 && root->text_runs[1].line_y == 40);
            TBOX_TEST_ASSERT(root->first_child->margin_box.y >= 20 && root->first_child->margin_box.y < 40);
            TBOX_TEST_ASSERT(root->content_box.height == 60);
        } else if (cases[i].kind == 3) {
            TBOX_TEST_REQUIRE(root->first_child != NULL && root->last_child != root->first_child);
            TBOX_TEST_ASSERT(fabs(root->last_child->margin_box.y - root->first_child->margin_box.y - 20) < 1e-6);
            TBOX_TEST_ASSERT(root->first_child->margin_box.x == root->last_child->margin_box.x);
            TBOX_TEST_ASSERT(root->content_box.height == 40);
        } else if (cases[i].kind == 4) {
            const tbox_layout_box *p = root->last_child;
            TBOX_TEST_REQUIRE(p != NULL && p->text_run_count >= 3);
            for (size_t r = 0; r < p->text_run_count; r++)
                TBOX_TEST_ASSERT(p->text_runs[r].line_y == 40);
            TBOX_TEST_ASSERT(p->content_box.height == 60);
        } else if (cases[i].kind == 5) {
            TBOX_TEST_REQUIRE(root->text_run_count == 2);
            TBOX_TEST_ASSERT(root->content_box.height == 40 && root->text_runs[0].line_y == 0 && root->text_runs[1].line_y == 20);
            TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(root->text_runs[0].text, "abc") && tbox_string_view_equal_cstr(root->text_runs[1].text, "def"));
        } else if (cases[i].kind == 6) {
            TBOX_TEST_ASSERT(root->content_box.height == 0 && root->text_run_count == 0);
        } else {
            TBOX_TEST_REQUIRE(root->text_run_count == 1);
            TBOX_TEST_ASSERT(root->content_box.height == 20);
            TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(root->text_runs[0].text, cases[i].kind == 8 ? "abc def" : "abcdef"));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_css_stylesheet_destroy(base);
        tbox_html_document_destroy(doc);
    }
    return failures;
}
