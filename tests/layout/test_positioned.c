#include <tbox/layout.h>

#include <stdio.h>
#include <string.h>
#include <math.h>

#include "base/tbox_arena.h"
#include "base/tbox_string.h"
#include "font/tbox_font_measure.h"
#include "test_support.h"

static const tbox_layout_box *tbox_test_positioned_find(const tbox_layout_box *box, const char *id) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node != NULL) {
            const tbox_html_attribute *attr = tbox_html_node_get_attribute(box->node, tbox_string_view_from_cstr("id"));
            if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return box;
        }
        const tbox_layout_box *child = tbox_test_positioned_find(box->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

static int tbox_test_positioned_final_height(tbox_font_face_cache *fonts) {
    int failures = 0;
    for (int transformed = 0; transformed < 2; transformed++) {
        const char *html = "<div id='host'><p></p><span><i id='box'><b></b><i id='nested'></i></i><i id='percent'></i><i id='fixed'></i></span></div>";
        char css[1024];
        snprintf(css, sizeof(css), "#host{position:relative;width:200px;padding:10px;border:1px solid;%s}p{height:80px}span{display:inline}i{display:block;position:absolute;width:20px;left:0}#box{bottom:5px}b{display:block;height:20px}#nested{height:50%%;bottom:0}#percent{height:50%%;top:25%%;left:30px}#fixed{position:fixed;bottom:0;height:10px}", transformed ? "transform:translate(0)" : "");
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *box = tbox_test_positioned_find(root, "box");
        const tbox_layout_box *nested = tbox_test_positioned_find(root, "nested");
        const tbox_layout_box *percent = tbox_test_positioned_find(root, "percent");
        const tbox_layout_box *fixed = tbox_test_positioned_find(root, "fixed");
        TBOX_TEST_REQUIRE(root != NULL && box != NULL && nested != NULL && percent != NULL && fixed != NULL);
        TBOX_TEST_ASSERT(root->content_box.height == 80);
        TBOX_TEST_ASSERT(box->border_box.y == 76 && box->border_box.height == 20);
        TBOX_TEST_ASSERT(nested->border_box.y == 86 && nested->border_box.height == 10);
        TBOX_TEST_ASSERT(percent->border_box.y == 26 && percent->border_box.height == 50);
        TBOX_TEST_ASSERT(fixed->border_box.y == (transformed ? 91 : 590));
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_positioned_static_block(tbox_font_face_cache *fonts) {
    int failures = 0;
    for (int rtl = 0; rtl < 2; rtl++) {
        const char *html = "<div id='host'><section><p></p><i id='box'></i><p></p></section></div>";
        char css[512];
        snprintf(css, sizeof(css), "#host{position:relative;width:200px;padding:10px;border:1px solid}section{padding:5px;direction:%s}p{height:30px;margin-bottom:10px}#box{position:absolute;width:20px;height:50%%;margin:2px;direction:ltr}", rtl ? "rtl" : "ltr");
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *box = tbox_test_positioned_find(root, "box");
        TBOX_TEST_REQUIRE(root != NULL && box != NULL);
        TBOX_TEST_ASSERT(root->content_box.height == 90);
        TBOX_TEST_ASSERT(box->border_box.x == (rtl ? 184 : 18));
        TBOX_TEST_ASSERT(box->border_box.y == 58);
        TBOX_TEST_ASSERT(box->border_box.height == 55);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_positioned_static_inline(tbox_font_face_cache *fonts) {
    int failures = 0;
    const tbox_font_face *face = tbox_font_face_cache_get(fonts, tbox_string_view_make(NULL, 0), false, false, 16);
    double aa = tbox_font_measure_text(face, tbox_string_view_from_cstr("AA"));
    double space = tbox_font_measure_text(face, tbox_string_view_from_cstr(" "));
    double hebrew = tbox_font_measure_text(face, tbox_string_view_from_cstr("\xd7\x90\xd7\x91"));
    const struct { const char *text, *css; double x, y, height; } cases[] = {
        {"AA<span id='box'></span>BB", "", 11 + aa, 11, 24},
        {"AA <span id='box'></span>BB", "", 11 + aa + space, 11, 24},
        {"AA<span id='box'></span>BB", "#box{display:block}", 11, 35, 24},
        {"AA<span id='box'></span>", "p{text-align:center}", 11 + (200 + aa) / 2, 11, 24},
        {"<span id='box'></span>", "", 11, 11, 0},
        {"AA AA<span id='box'></span> BB", "p{width:50px}", 11 + aa * 2 + space, 11, 48},
        {"\xd7\x90\xd7\x91<span id='box'></span>\xd7\x92\xd7\x93", "p{direction:rtl}", 211 - hebrew - 10, 11, 24},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char html[512], css[512];
        snprintf(html, sizeof(html), "<p>%s</p>", cases[i].text);
        snprintf(css, sizeof(css), "p{position:relative;width:200px;padding:10px;border:1px solid;line-height:24px}#box{display:inline;position:absolute;width:10px;height:10px}%s", cases[i].css);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *box = tbox_test_positioned_find(root, "box");
        TBOX_TEST_REQUIRE(root != NULL && box != NULL);
        TBOX_TEST_ASSERT_MSG(fabs(box->border_box.x - cases[i].x) < 1e-6, cases[i].text);
        TBOX_TEST_ASSERT_MSG(box->border_box.y == cases[i].y, cases[i].text);
        TBOX_TEST_ASSERT_MSG(root->content_box.height == cases[i].height, cases[i].text);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_positioned_relative_direction(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *offset; double ltr, rtl; } cases[] = {
        {"left:10px;right:20px", 10, 80},
        {"left:10px;right:auto", 10, 110},
        {"left:auto;right:20px", -20, 80},
        {"left:10%;right:20%", 20, 60},
    };
    for (int rtl = 0; rtl < 2; rtl++)
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *html = "<div><section></section><p></p></div>";
        char css[512];
        snprintf(css, sizeof(css), "div{width:200px;border:1px solid;direction:%s}section{position:relative;direction:%s;width:100px;height:20px;top:5px;%s}p{height:10px}", rtl ? "rtl" : "ltr", rtl ? "ltr" : "rtl", cases[i].offset);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(root != NULL && root->first_child != NULL && root->last_child != NULL);
        TBOX_TEST_ASSERT(root->first_child->border_box.x - root->content_box.x == (rtl ? cases[i].rtl : cases[i].ltr));
        TBOX_TEST_ASSERT(root->first_child->border_box.y == 6);
        TBOX_TEST_ASSERT(root->last_child->border_box.y == 21);
        TBOX_TEST_ASSERT(root->content_box.height == 30);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_positioned_static_width(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *box; double width, margin; } cases[] = {
        {"", 80, 0}, {"min-width:50%", 100, 0}, {"max-width:25%", 50, 0},
        {"padding:0 10%;border:1px solid;margin:0 5%", 102, 10},
        {"margin-left:-10px", 90, -10},
    };
    for (int rtl = 0; rtl < 2; rtl++)
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *html = "<div id='host'><section><p></p><i id='box'><b></b> <b></b></i></section></div>";
        char css[768];
        snprintf(css, sizeof(css), "#host{position:relative;width:200px;border:1px solid}section{margin-%s:120px;direction:%s}p{height:60px}#box{position:absolute;display:block;height:50%%;%s}b{display:inline-block;width:60px;height:10px}", rtl ? "right" : "left", rtl ? "rtl" : "ltr", cases[i].box);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *box = tbox_test_positioned_find(root, "box");
        TBOX_TEST_REQUIRE(root != NULL && box != NULL);
        TBOX_TEST_ASSERT_MSG(box->border_box.width == cases[i].width, css);
        double margin_right = i == 4 ? 0 : cases[i].margin;
        double x = rtl ? 81 - margin_right - cases[i].width : 121 + cases[i].margin;
        TBOX_TEST_ASSERT_MSG(box->border_box.x == x, css);
        TBOX_TEST_ASSERT(root->content_box.height == 60);
        TBOX_TEST_ASSERT(box->content_box.height == 30);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    const char *html = "<div><p>A<i id='box'><b></b> <b></b></i></p></div>";
    const char *css = "div{position:relative;width:200px;border:1px solid}p{margin-left:120px;line-height:24px}#box{position:absolute;display:inline;height:50%}b{display:inline-block;width:60px;height:10px}";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
    tbox_arena arena = tbox_arena_create(0);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
    tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
    tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
    const tbox_layout_box *box = tbox_test_positioned_find(root, "box");
    TBOX_TEST_REQUIRE(root != NULL && box != NULL);
    const tbox_font_face *face = tbox_font_face_cache_get(fonts, tbox_string_view_make(NULL, 0), false, false, 16);
    double prefix = tbox_font_measure_text(face, tbox_string_view_from_cstr("A"));
    TBOX_TEST_ASSERT(fabs(box->border_box.x - 121 - prefix) < 1e-6);
    TBOX_TEST_ASSERT(fabs(box->border_box.width - 80 + prefix) < 1e-6);
    TBOX_TEST_ASSERT(box->border_box.height == 12);
    tbox_arena_destroy(&arena);
    tbox_css_stylesheet_destroy(sheet);
    tbox_html_document_destroy(doc);
    return failures;
}

int tbox_test_positioned_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *host, *css, *content; double x, y, width, height; } cases[] = {
        {"", "margin:auto", "", 76, 36, 40, 20},
        {"", "margin:0 5px 0 auto", "", 136, 6, 40, 20},
        {"", "margin:0 auto 0 5px", "", 16, 6, 40, 20},
        {"", "width:250px;margin:auto", "", 11, 36, 250, 20},
        {"direction:rtl", "width:250px;margin:auto;direction:ltr", "", -69, 36, 250, 20},
        {"", "height:120px;margin:auto", "", 76, -14, 40, 120},
        {"direction:rtl", "direction:ltr", "", 141, 6, 40, 20},
        {"", "direction:rtl", "", 11, 6, 40, 20},
        {"", "width:auto;max-width:40px;margin:auto", "", 76, 36, 40, 20},
        {"", "top:auto;bottom:10px;height:auto;padding:4px;border:2px solid", "<p style='height:30px'></p><i id='fixed' style='position:fixed;top:2px;left:2px;width:5px;height:5px'></i><i id='absolute' style='position:absolute;top:3px;left:3px;width:5px;height:5px'></i>", 11, 49, 52, 42},
        {"", "position:fixed;margin:auto", "", 375, 285, 40, 20},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char html[1024], css[1024];
        snprintf(html, sizeof(html), "<div id='host'><div id='box'>%s</div></div>", cases[i].content);
        snprintf(css, sizeof(css), "#host{position:relative;width:200px;height:100px;border:1px solid;%s}#box{position:absolute;left:10px;right:20px;top:5px;bottom:15px;width:40px;height:20px;%s}", cases[i].host, cases[i].css);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *root = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        const tbox_layout_box *box = tbox_test_positioned_find(root, "box");
        TBOX_TEST_REQUIRE(box != NULL);
        TBOX_TEST_ASSERT_MSG(box->border_box.x == cases[i].x, css);
        TBOX_TEST_ASSERT_MSG(box->border_box.y == cases[i].y, css);
        TBOX_TEST_ASSERT_MSG(box->border_box.width == cases[i].width, css);
        TBOX_TEST_ASSERT_MSG(box->border_box.height == cases[i].height, css);
        if (i == 9) {
            TBOX_TEST_ASSERT(tbox_test_positioned_find(box, "fixed")->border_box.y == 2);
            TBOX_TEST_ASSERT(tbox_test_positioned_find(box, "absolute")->border_box.y == 54);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    failures += tbox_test_positioned_final_height(fonts);
    failures += tbox_test_positioned_static_block(fonts);
    failures += tbox_test_positioned_static_inline(fonts);
    failures += tbox_test_positioned_relative_direction(fonts);
    failures += tbox_test_positioned_static_width(fonts);
    return failures;
}
