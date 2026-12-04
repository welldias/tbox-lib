#include <tbox/layout.h>

#include <string.h>
#include <math.h>
#include <stdio.h>

#include "base/tbox_arena.h"
#include "font/tbox_font_measure.h"
#include "test_support.h"

static int tbox_test_flow_atomic_spacing(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const char *const separators[] = {"", " ", " \n\t ", " <em></em> ", " <em style='display:none'>x</em> "};
    static const char *const widths[] = {"200px", "100px", "max-content"};
    for (size_t w = 0; w < sizeof(widths) / sizeof(widths[0]); w++)
    for (size_t i = 0; i < sizeof(separators) / sizeof(separators[0]); i++) {
        char html[256];
        snprintf(html, sizeof(html), "<p><span></span>%s<span></span></p>", separators[i]);
        char css[256];
        snprintf(css, sizeof(css), "p{width:%s;word-spacing:3px;letter-spacing:2px}span{display:inline-block;width:50px;height:20px;letter-spacing:0;word-spacing:0}em{display:inline}", widths[w]);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(box != NULL && box->first_child != NULL && box->last_child != box->first_child);
        const tbox_font_face *face = tbox_font_face_cache_get(fonts, tbox_string_view_make(NULL, 0), false, false, 16);
        double expected = i == 0 ? 0 : tbox_font_measure_text_spaced(face, tbox_string_view_make(" ", 1), 2) + 3;
        double gap = box->last_child->margin_box.x - box->first_child->margin_box.x - box->first_child->margin_box.width;
        if (w == 1 && i > 0) {
            TBOX_TEST_ASSERT(box->last_child->margin_box.y > box->first_child->margin_box.y);
            TBOX_TEST_ASSERT(box->last_child->margin_box.x == box->content_box.x);
        } else TBOX_TEST_ASSERT(fabs(gap - expected) < 1e-6);
        if (w == 2) TBOX_TEST_ASSERT(fabs(box->content_box.width - 100 - expected) < 1e-6);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_flow_margin_pairs(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { int bottom, top, gap; } cases[] = {
        {10, 20, 20}, {-10, -20, -20}, {-20, -10, -20}, {-10, -10, -10},
        {10, -20, -10}, {-20, 10, -10}, {0, -10, -10}, {-10, 0, -10}, {0, 0, 0}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *html = "<div><p>A</p><span> </span><p>B</p></div>";
        char css[256];
        snprintf(css, sizeof(css), "p{height:40px}p:first-child{margin-bottom:%dpx;position:relative;top:5px}p:last-child{margin-top:%dpx}span{display:inline}", cases[i].bottom, cases[i].top);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(box != NULL && box->first_child != NULL && box->last_child != NULL);
        double static_bottom = box->first_child->border_box.y - 5 + box->first_child->border_box.height;
        TBOX_TEST_ASSERT(box->last_child->border_box.y - static_bottom == cases[i].gap);
        TBOX_TEST_ASSERT(box->content_box.height == 80 + cases[i].gap);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_flow_margin_sets(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *html, *css; double height, first_y, last_y; } cases[] = {
        {"<div><section><p></p></section><p></p></div>",
         "div{border:1px solid}section{margin:10px 0 15px}section p{height:10px;margin:20px 0 30px}div>p{height:10px;margin-top:25px}", 70, 21, 61},
        {"<div><p></p><section><p></p></section></div>",
         "div{border:1px solid}div>p{height:10px;margin-bottom:15px}section{margin-top:20px}section p{height:10px;margin-top:-10px}", 30, 1, 21},
        {"<div><p></p><section></section><p></p></div>",
         "div{border:1px solid}p{height:10px}p:first-child{margin-bottom:20px}section{margin:30px 0 -10px}p:last-child{margin-top:25px}", 40, 1, 31},
        {"<div><p></p><section><section></section></section><p></p></div>",
         "div{border:1px solid}p{height:10px}p:first-child{margin-bottom:20px}section{margin:30px 0 -10px}p:last-child{margin-top:25px}", 40, 1, 31},
        {"<div><section><p></p></section><p></p></div>",
         "div{border:1px solid}section{display:flow-root;margin-top:10px}section p{height:10px;margin:20px 0 30px}div>p{height:10px;margin-top:25px}", 105, 11, 96},
        {"<div><section><p></p></section><p></p></div>",
         "div{border:1px solid}section{border-top:1px solid;margin-top:10px}section p{height:10px;margin:20px 0 30px}div>p{height:10px;margin-top:25px}", 81, 11, 72},
        {"<div><section><p></p></section><p></p></div>",
         "div{border:1px solid}section{height:10px}section p{height:10px;margin-bottom:30px}div>p{height:10px;margin-top:5px}", 25, 1, 16},
        {"<div><section></section><p></p></div>",
         "div{border:1px solid}section{margin:-10px 0 -20px}p{height:40px;margin-top:-15px}", 20, -9, -19},
        {"<div><section><p></p></section><p></p></div>",
         "div{border:1px solid}section{min-height:5px}section p{margin:20px 0 30px}div>p{height:10px}", 45, 31, 36},
        {"<div><section></section><p>abcdefgh ijklmnop</p></div>",
         "div{border:1px solid;width:200px;line-height:20px}section{float:left;width:150px;height:30px}p{clear:both}", 50, 1, 31},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_html_document *doc = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        tbox_css_stylesheet *sheet = tbox_css_parse(cases[i].css, strlen(cases[i].css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(box != NULL && box->first_child != NULL && box->last_child != NULL);
        TBOX_TEST_ASSERT_MSG(box->content_box.height == cases[i].height, cases[i].css);
        TBOX_TEST_ASSERT_MSG(box->first_child->border_box.y == cases[i].first_y, cases[i].css);
        TBOX_TEST_ASSERT_MSG(box->last_child->border_box.y == cases[i].last_y, cases[i].css);
        if (i == 0) TBOX_TEST_ASSERT(box->first_child->first_child->border_box.y == box->first_child->border_box.y);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    const char *html = "<div><p></p><section><p></p><i></i></section></div>";
    const char *css = "div{position:relative;border:1px solid}div>p{height:10px;margin-bottom:15px}section{margin-top:20px}section p{height:10px;margin-top:40px}i{position:absolute;top:0;left:0;width:5px;height:5px}";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
    tbox_arena arena = tbox_arena_create(0);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
    tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
    tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
    TBOX_TEST_REQUIRE(box != NULL && box->last_child != NULL && box->last_child->last_child != NULL);
    TBOX_TEST_ASSERT(box->last_child->border_box.y == 51);
    TBOX_TEST_ASSERT(box->last_child->last_child->border_box.y == 1);
    tbox_arena_destroy(&arena);
    tbox_css_stylesheet_destroy(sheet);
    tbox_html_document_destroy(doc);
    return failures;
}

static int tbox_test_flow_auto_margins(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *css; double ltr, rtl; } cases[] = {
        {"width:50px;margin:0 auto", 75, 75},
        {"width:50px;margin-left:10px;margin-right:auto", 10, 10},
        {"width:50px;margin-left:auto;margin-right:10px", 140, 140},
        {"width:50px", 0, 150},
        {"width:250px;margin:0 auto", 0, -50},
        {"max-width:50px;margin:0 auto", 75, 75},
        {"min-width:250px;margin:0 auto", 0, -50},
    };
    for (int rtl = 0; rtl < 2; rtl++)
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *html = "<div><section></section></div>";
        char css[512];
        snprintf(css, sizeof(css), "div{width:200px;border:1px solid;direction:%s}section{height:10px;%s}", rtl ? "rtl" : "ltr", cases[i].css);
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(box != NULL && box->first_child != NULL);
        TBOX_TEST_ASSERT_MSG(box->first_child->border_box.x - box->content_box.x == (rtl ? cases[i].rtl : cases[i].ltr), css);
        TBOX_TEST_ASSERT(box->content_box.height == 10);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

static int tbox_test_flow_line_metrics(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *html, *css; double height; } cases[] = {
        {"<p><span></span></p>", "span{display:inline-block;width:10px;height:12px}", 24},
        {"<p><span></span><br><span></span></p>", "span{display:inline-block;width:10px;height:12px}", 48},
        {"<p><span>x</span></p>", "p{line-height:40px}span{font-size:10px;line-height:10px}", 40},
        {"<p><span>x</span></p>", "span{vertical-align:6px}", 30},
        {"<p><span>x</span></p>", "span{vertical-align:-6px}", 30},
        {"<p><span>x</span></p>", "p{line-height:0}", 0},
        {"<p><span><br></span></p>", "span{font-size:10px;line-height:10px}", 24},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char css[512];
        snprintf(css, sizeof(css), "p{line-height:24px}span{display:inline}%s", cases[i].css);
        tbox_html_document *doc = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(box != NULL);
        TBOX_TEST_ASSERT_MSG(box->content_box.height == cases[i].height, css);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    return failures;
}

int tbox_test_flow_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *html; const char *css; double height; } cases[] = {
        {"<p></p>", "p{line-height:24px}", 0},
        {"<p> \n <span> \t </span> </p>", "p{line-height:24px}", 0},
        {"<p><span style='display:none'>hidden</span></p>", "p{line-height:24px}", 0},
        {"<p><br></p>", "p{line-height:24px}", 24},
        {"<p><br><br></p>", "p{line-height:24px}", 48},
        {"<p><br style='display:none'></p>", "p{line-height:24px}", 0},
        {"<p><br style='position:absolute'></p>", "p{line-height:24px}", 0},
        {"<p> </p>", "p{line-height:24px;white-space:pre-wrap}", 24},
        {"<p><span> </span></p>", "p{line-height:24px}span{display:inline;white-space:pre}", 24},
        {"<pre></pre>", "pre{line-height:24px}", 0},
        {"<pre> </pre>", "pre{line-height:24px}", 24},
        {"<p><span style='position:absolute'>x</span></p>", "p{line-height:24px}", 0},
        {"<p><span></span><i style='position:absolute'>x</i></p>", "p{line-height:24px}span{float:left;width:10px;height:10px}", 10},
        {"<input>", "input{line-height:24px}", 24},
        {"<select></select>", "select{line-height:24px}", 24},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_html_document *doc = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        tbox_css_stylesheet *sheet = tbox_css_parse(cases[i].css, strlen(cases[i].css));
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
        tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(box != NULL);
        TBOX_TEST_ASSERT_MSG(box->content_box.height == cases[i].height, cases[i].html);
        if (strstr(cases[i].html, "position:absolute") != NULL) TBOX_TEST_ASSERT(box->first_child != NULL);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    /* Collapsed anonymous content does not consume the pending margin. */
    const char *html = "<div><p>A</p><span> \n </span><p>B</p></div>";
    const char *css = "p{height:10px;margin:20px 0 30px}div{display:block}span{display:inline}";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
    tbox_arena arena = tbox_arena_create(0);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
    tbox_style_table styles = tbox_style_resolve_tree(&arena, node, &source, 1);
    tbox_layout_box *box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
    TBOX_TEST_REQUIRE(box != NULL && box->first_child != NULL && box->last_child != NULL);
    double bottom = box->first_child->border_box.y + box->first_child->border_box.height;
    TBOX_TEST_ASSERT(box->last_child->border_box.y - bottom == 30);
    tbox_arena_destroy(&arena);
    tbox_css_stylesheet_destroy(sheet);
    tbox_html_document_destroy(doc);
    html = "<div><div style='height:10px'></div><br><div style='height:10px'></div></div>";
    css = "div{display:block;line-height:24px}";
    doc = tbox_html_parse(html, strlen(html));
    sheet = tbox_css_parse(css, strlen(css));
    arena = tbox_arena_create(0);
    node = tbox_html_document_root(doc)->first_child;
    source.stylesheet = sheet;
    styles = tbox_style_resolve_tree(&arena, node, &source, 1);
    box = tbox_layout_build(&arena, node, &styles, fonts, NULL, 800, 600);
    TBOX_TEST_REQUIRE(box != NULL);
    TBOX_TEST_ASSERT(box->content_box.height == 44);
    tbox_arena_destroy(&arena);
    tbox_css_stylesheet_destroy(sheet);
    tbox_html_document_destroy(doc);
    failures += tbox_test_flow_atomic_spacing(fonts);
    failures += tbox_test_flow_margin_pairs(fonts);
    failures += tbox_test_flow_margin_sets(fonts);
    failures += tbox_test_flow_auto_margins(fonts);
    failures += tbox_test_flow_line_metrics(fonts);
    return failures;
}
