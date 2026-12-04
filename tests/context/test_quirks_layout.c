#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <tbox/tbox.h>

static const tbox_layout_box *tbox_test_quirks_box(const tbox_layout_box *box, const char *tag) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node != NULL && box->node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_cstr(box->node->element.tag_name, tag))
            return box;
        const tbox_layout_box *cell = tbox_test_quirks_box(box->first_child, tag);
        if (cell != NULL)
            return cell;
    }
    return NULL;
}

int tbox_test_quirks_layout_run(tbox_font_face_cache *fonts) {
    int failures                        = 0;
    static const char *const doctypes[] = {
        "<!doctype html>",
        "",
        "<!DOCTYPE HTML PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN' 'http://www.w3.org/TR/html4/loose.dtd'>",
    };
    static const struct {
        const char *content, *css;
        double quirky_width;
        size_t runs;
        bool wraps;
    } image_cells[] = {
        { "<img src='yellow.png'><img src='yellow.png'><img src='yellow.png'>", "", 30, 3, false },
        { "<span><img src='yellow.png'><img src='yellow.png'><img src='yellow.png'></span>", "", 30, 3, false },
        { "<img src='yellow.png'><img src='yellow.png'><img src='yellow.png'>", "img{display:inline-block}", 30, 3, false },
        { "<div><img src='yellow.png'><img src='yellow.png'><img src='yellow.png'></div>", "", 20, 3, true },
        { "<img src='yellow.png'><img src='yellow.png'><img src='yellow.png'>", "td{width:0}", 20, 3, true },
        { "<img src='yellow.png'><img src='yellow.png'><img src='yellow.png'>", "td{width:20px}", 20, 3, true },
        { "<img src='yellow.png'><wbr><img src='yellow.png'><img src='yellow.png'><img src='yellow.png'>", "", 30, 4, true },
        { "<img src='yellow.png'><br><img src='yellow.png'><img src='yellow.png'>", "", 20, 3, true },
        { "<input type='image' src='yellow.png'><input type='image' src='yellow.png'><input type='image' src='yellow.png'>", "input{width:10px;height:10px;padding:0;border:0}", 20, 0, true },
    };
    tbox_image_cache *images = tbox_image_cache_create(TBOX_TEST_ASSETS_DIR);
    TBOX_TEST_REQUIRE(images != NULL);
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(image_cells) / sizeof(image_cells[0]); i++) {
            char html[768], css[384];
            snprintf(html, sizeof(html), "%s<html><head></head><body><table><tr><td>%s</td></tr></table></body></html>", doctypes[mode], image_cells[i].content);
            snprintf(css, sizeof(css), "body{margin:0}table{width:20px;border-spacing:0}td{padding:0}img{width:10px;height:10px}%s", image_cells[i].css);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode = true;
            tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, images, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *cell = tbox_test_quirks_box(ctx->root, "td");
            TBOX_TEST_REQUIRE(cell != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(cell->content_box.width - (mode == 1 ? image_cells[i].quirky_width : 20)) < 1e-6, image_cells[i].css);
            if (image_cells[i].runs == 0) {
                TBOX_TEST_REQUIRE(cell->first_child != NULL && cell->last_child != cell->first_child);
                TBOX_TEST_ASSERT(cell->last_child->margin_box.y > cell->first_child->margin_box.y);
                tbox_context_close(ctx);
                continue;
            }
            const tbox_layout_box *content = i == 3 ? tbox_test_quirks_box(cell->first_child, "div") : cell;
            if (content != NULL && content->text_run_count == 0) content = content->first_child;
            TBOX_TEST_REQUIRE(content != NULL && content->text_run_count == image_cells[i].runs);
            bool wraps = content->text_runs[image_cells[i].runs - 1].line_y > content->text_runs[0].line_y;
            TBOX_TEST_ASSERT_MSG(wraps == (mode == 1 ? image_cells[i].wraps : true), image_cells[i].content);
            if (i == 6 && mode == 1) {
                TBOX_TEST_ASSERT(content->text_runs[1].line_y == content->text_runs[0].line_y);
                TBOX_TEST_ASSERT(content->text_runs[2].line_y == content->text_runs[0].line_y);
            }
            tbox_context_close(ctx);
        }
    tbox_image_cache_destroy(images);
    static const struct {
        const char *attributes, *css;
        double ordinary, quirky;
        tbox_style_white_space space, quirky_space;
    } nowrap_cells[] = {
        { "nowrap", "width:50px", 20, 50, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NOWRAP },
        { "", "width:50px", 20, 20, TBOX_STYLE_WHITE_SPACE_AUTO, TBOX_STYLE_WHITE_SPACE_AUTO },
        { "nowrap", "width:0", 20, 20, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NOWRAP },
        { "nowrap", "width:100%", 20, 20, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NOWRAP },
        { "nowrap", "width:50px;white-space:normal", 20, 50, TBOX_STYLE_WHITE_SPACE_NORMAL, TBOX_STYLE_WHITE_SPACE_NORMAL },
        { "nowrap", "width:50px;min-width:60px", 60, 60, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NOWRAP },
        { "nowrap width='50'", "", 20, 50, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NORMAL },
        { "nowrap width='0'", "", 20, 20, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NOWRAP },
        { "nowrap width='50%'", "", 20, 20, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NOWRAP },
        { "nowrap width='50'", "width:auto", 20, 20, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NORMAL },
        { "nowrap width='50'", "inline-size:auto", 20, 20, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NORMAL },
        { "nowrap width='50'", "width:initial;white-space:initial", 20, 20, TBOX_STYLE_WHITE_SPACE_AUTO, TBOX_STYLE_WHITE_SPACE_AUTO },
        { "nowrap width='50'", "width:inherit;white-space:inherit", 20, 20, TBOX_STYLE_WHITE_SPACE_AUTO, TBOX_STYLE_WHITE_SPACE_AUTO },
        { "nowrap width='50'", "width:auto;text-wrap-mode:wrap", 20, 20, TBOX_STYLE_WHITE_SPACE_NORMAL, TBOX_STYLE_WHITE_SPACE_NORMAL },
        { "nowrap width='50px'", "", 20, 50, TBOX_STYLE_WHITE_SPACE_NOWRAP, TBOX_STYLE_WHITE_SPACE_NORMAL },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(nowrap_cells) / sizeof(nowrap_cells[0]); i++) {
            char html[512], css[384];
            snprintf(html, sizeof(html), "%s<html><head></head><body><table><tr><td %s></td></tr></table></body></html>", doctypes[mode], nowrap_cells[i].attributes);
            snprintf(css, sizeof(css), "body{margin:0}table{width:20px;border-spacing:0}td{padding:0;height:10px;%s}", nowrap_cells[i].css);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode = true;
            tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *cell = tbox_test_quirks_box(ctx->root, "td");
            TBOX_TEST_REQUIRE(cell != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(cell->content_box.width - (mode == 1 ? nowrap_cells[i].quirky : nowrap_cells[i].ordinary)) < 1e-6, nowrap_cells[i].css);
            TBOX_TEST_ASSERT_MSG(cell->style->white_space == (mode == 1 ? nowrap_cells[i].quirky_space : nowrap_cells[i].space), nowrap_cells[i].css);
            tbox_context_close(ctx);
        }
    static const struct {
        const char *attributes, *css;
        tbox_style_length_kind width_kind, height_kind;
        double width, height, used_height;
    } dimensions[] = {
        { "width='50' height='25'", "", TBOX_STYLE_LENGTH_PX, TBOX_STYLE_LENGTH_PX, 50, 25, 25 },
        { "width='50' height='25'", "width:auto;height:auto", TBOX_STYLE_LENGTH_AUTO, TBOX_STYLE_LENGTH_AUTO, 0, 0, 0 },
        { "width='50' height='25'", "inline-size:auto;block-size:auto", TBOX_STYLE_LENGTH_AUTO, TBOX_STYLE_LENGTH_AUTO, 0, 0, 0 },
        { "width='0' height='0'", "", TBOX_STYLE_LENGTH_AUTO, TBOX_STYLE_LENGTH_AUTO, 0, 0, 0 },
        { "width='+50' height='-25'", "", TBOX_STYLE_LENGTH_AUTO, TBOX_STYLE_LENGTH_AUTO, 0, 0, 0 },
        { "width='10.%' height='25.5px'", "", TBOX_STYLE_LENGTH_PERCENT, TBOX_STYLE_LENGTH_PX, 10, 25.5, 25.5 },
        { "width='010.50junk' height='25.5'", "", TBOX_STYLE_LENGTH_PX, TBOX_STYLE_LENGTH_PX, 10.5, 25.5, 25.5 },
        { "width='50' height='25'", "width:initial;height:initial", TBOX_STYLE_LENGTH_AUTO, TBOX_STYLE_LENGTH_AUTO, 0, 0, 0 },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(dimensions) / sizeof(dimensions[0]); i++) {
            char html[512], css[256];
            snprintf(html, sizeof(html), "%s<html><head></head><body><table><tr><td %s></td></tr></table></body></html>", doctypes[mode], dimensions[i].attributes);
            snprintf(css, sizeof(css), "body{margin:0}table{width:20px;border-spacing:0}td{padding:0;%s}", dimensions[i].css);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode = true;
            tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *cell = tbox_test_quirks_box(ctx->root, "td");
            TBOX_TEST_REQUIRE(cell != NULL);
            TBOX_TEST_ASSERT_MSG(cell->style->width.kind == dimensions[i].width_kind && cell->style->height.kind == dimensions[i].height_kind, dimensions[i].attributes);
            if (dimensions[i].width_kind != TBOX_STYLE_LENGTH_AUTO) TBOX_TEST_ASSERT(fabs(cell->style->width.value - dimensions[i].width) < 1e-6);
            if (dimensions[i].height_kind != TBOX_STYLE_LENGTH_AUTO) TBOX_TEST_ASSERT(fabs(cell->style->height.value - dimensions[i].height) < 1e-6);
            TBOX_TEST_ASSERT_MSG(fabs(cell->border_box.height - dimensions[i].used_height) < 1e-6, dimensions[i].attributes);
            tbox_context_close(ctx);
        }
    static const struct {
        const char *content, *css;
        bool collapses;
    } empty_tables[] = {
        { "",                           "",                            true  },
        { "<colgroup></colgroup>",      "",                            true  },
        { "<colgroup><col></colgroup>", "",                            false },
        { "<tbody></tbody>",            "",                            false },
        { "<caption></caption>",        "",                            false },
        { "<caption></caption>",        "caption{display:none}",       true  },
        { "<tbody></tbody>",            "tbody{display:none}",         true  },
        { "",                           "table{display:inline-block}", false },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(empty_tables) / sizeof(empty_tables[0]); i++)
            for (int padded = 0; padded < 2; padded++) {
                char html[512], css[384];
                snprintf(html, sizeof(html), "%s<html><head></head><body><table>%s</table></body></html>", doctypes[mode], empty_tables[i].content);
                snprintf(css, sizeof(css), "body{margin:0}table{width:100px;height:80px;border:5px solid red;padding:%dpx;background:blue}%s", padded ? 10 : 0, empty_tables[i].css);
                tbox_context_options options = tbox_context_options_default();
                options.html_document_mode   = true;
                tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
                TBOX_TEST_REQUIRE(ctx != NULL);
                tbox_display_list list;
                tbox_context_run_frame(ctx, 400, 250, &list);
                const tbox_layout_box *table = tbox_test_quirks_box(ctx->root, "table");
                TBOX_TEST_REQUIRE(table != NULL);
                bool collapse          = mode == 1 && empty_tables[i].collapses;
                double expected_height = collapse ? (padded ? 20 : 0) : 80;
                TBOX_TEST_ASSERT_MSG(fabs(table->border_box.height - expected_height) < 1e-6, css);
                TBOX_TEST_ASSERT(table->table_suppress_border == collapse);
                TBOX_TEST_ASSERT(table->style->height.value == 80);
                TBOX_TEST_ASSERT(fabs(table->padding_box.x - table->border_box.x - (collapse ? 0 : 5)) < 1e-6);
                if (padded) {
                    uint32_t pixels[400 * 250] = { 0 };
                    tbox_raster_display_list(pixels, 400, 250, &list);
                    TBOX_TEST_ASSERT(pixels[0] == (collapse ? 0xff0000ffu : 0xffff0000u));
                }
                tbox_context_close(ctx);
            }
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
    for (int own = 0; own < 2; own++) {
        char html[512], css[384];
        snprintf(html, sizeof(html), "%s<html><head></head><body><article><table><tr><td>A</td></tr></table></article></body></html>", doctypes[mode]);
        snprintf(css, sizeof(css), "body{margin:0;text-decoration:underline}article{text-decoration:overline}%s", own ? "table{text-decoration:line-through}" : "");
        tbox_context_options options = tbox_context_options_default();
        options.html_document_mode = true;
        tbox_context *ctx = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_layout_box *table = tbox_test_quirks_box(ctx->root, "table");
        const tbox_layout_box *cell = tbox_test_quirks_box(ctx->root, "td");
        TBOX_TEST_REQUIRE(table != NULL && cell != NULL);
        unsigned inherited = mode == 1 ? 0u : 5u; /* underline and overline */
        TBOX_TEST_ASSERT(table->style->decoration_propagated.lines == inherited);
        TBOX_TEST_ASSERT(cell->style->decoration_propagated.lines == (inherited | (own ? 2u : 0u)));
        TBOX_TEST_ASSERT(table->style->text_decoration_lines == (own ? 2u : 0u));
        tbox_context_close(ctx);
    }
    static const struct {
        const char *ancestor, *target;
        double ordinary, quirky;
    } percentages[] = {
        { "",                                                          "height:50%",                0,  125 },
        { "article{height:200px}",                                     "height:50%",                0,  100 },
        { "article{height:200px}main{padding:20px;border:10px solid}", "height:50%",                0,  100 },
        { "article{height:200px}main{height:100px}",                   "height:50%",                50, 50  },
        { "article{height:200px}main{height:50%}",                     "height:50%",                50, 50  },
        { "article{height:200px}main{position:relative}",              "height:50%",                0,  100 },
        { "article{height:200px}main{overflow:hidden}",                "height:50%",                0,  100 },
        { "article{height:200px}main{display:inline-block}",           "height:50%",                0,  100 },
        { "article{height:200px}main{display:flex}",                   "height:50%",                0,  0   },
        { "article{height:200px}main{position:absolute}",              "height:50%",                0,  0   },
        { "article{height:200px}main{position:absolute;height:100px}", "height:50%",                50, 50  },
        { "main{min-height:100px}",                                    "height:50%",                0,  125 },
        { "",                                                          "min-height:50%",            0,  0   },
        { "",                                                          "height:50%;max-height:25%", 0,  125 },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(percentages) / sizeof(percentages[0]); i++) {
            char html[512], css[768];
            snprintf(html, sizeof(html), "%s<html><head></head><body><article><main><section></section></main></article></body></html>", doctypes[mode]);
            snprintf(css, sizeof(css), "body{margin:0}section{%s}%s", percentages[i].target, percentages[i].ancestor);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode   = true;
            tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *target = tbox_test_quirks_box(ctx->root, "section");
            TBOX_TEST_REQUIRE(target != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(target->content_box.height - (mode == 1 ? percentages[i].quirky : percentages[i].ordinary)) < 1e-6, css);
            tbox_context_close(ctx);
        }
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++) {
        const char *contents[] = { "<article><main><img></main></article>", "<table><tr><td><section></section></td></tr></table>" };
        for (size_t i = 0; i < 2; i++) {
            char html[512];
            snprintf(html, sizeof(html), "%s<html><head></head><body>%s</body></html>", doctypes[mode], contents[i]);
            const char *css              = "body{margin:0}img,section{display:block;width:20px;height:50%}";
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode   = true;
            tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *target = tbox_test_quirks_box(ctx->root, i == 0 ? "img" : "section");
            TBOX_TEST_REQUIRE(target != NULL);
            double expected = i == 0 ? (mode == 1 ? 125 : 16) : 0;
            TBOX_TEST_ASSERT_MSG(fabs(target->content_box.height - expected) < 1e-6, contents[i]);
            tbox_context_close(ctx);
        }
    }
    {
        const char *html             = "<html><body><article style='height:200px'><img style='width:20px;height:50%'></article></body></html>";
        tbox_context_options options = tbox_context_options_default();
        options.html_document_mode   = true;
        tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), "body{margin:0}", 14, fonts, NULL, &options);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 250, &list);
        const tbox_layout_box *img = tbox_test_quirks_box(ctx->root, "img");
        TBOX_TEST_REQUIRE(img != NULL);
        TBOX_TEST_ASSERT(fabs(img->content_box.height - 100) < 1e-6 && fabs(img->content_box.width - 20) < 1e-6);
        tbox_context_close(ctx);
    }
    static const struct {
        const char *css;
        double ordinary, quirks;
    } cases[] = {
        { "height:50px",                       80,  50 },
        { "height:30px;min-height:80px",       110, 80 },
        { "height:100px;max-height:60px",      90,  60 },
        { "height:50px;box-sizing:border-box", 50,  50 },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            char html[512], css[256];
            snprintf(html, sizeof(html), "%s<html><head></head><body><table><tr><td></td></tr></table></body></html>", doctypes[mode]);
            snprintf(css, sizeof(css), "body{margin:0}table{border-spacing:0}td{width:80px;padding:10px;border:5px solid;%s}", cases[i].css);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode   = true;
            tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *cell = tbox_test_quirks_box(ctx->root, "td");
            TBOX_TEST_REQUIRE(cell != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(cell->border_box.height - (mode == 1 ? cases[i].quirks : cases[i].ordinary)) < 1e-6, cases[i].css);
            TBOX_TEST_ASSERT(fabs(cell->border_box.width - (i == 3 ? 80 : 110)) < 1e-6);
            TBOX_TEST_ASSERT(cell->style->box_sizing == (i == 3 ? TBOX_STYLE_BOX_SIZING_BORDER_BOX : TBOX_STYLE_BOX_SIZING_CONTENT_BOX));
            tbox_context_close(ctx);
        }
    static const struct {
        const char *content;
        double ordinary, quirky;
    } lines[] = {
        { "<span style='display:inline-block;width:20px;height:20px'></span>",            40, 20 },
        { "<span style='font-size:8px;line-height:10px'>X</span>",                        40, 10 },
        { "X",                                                                            40, 40 },
        { "<div><span style='display:inline-block;width:20px;height:20px'></span></div>", 40, 20 },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
            char html[768];
            snprintf(html, sizeof(html), "%s<html><head></head><body><table><tr><td>%s</td></tr></table></body></html>", doctypes[mode], lines[i].content);
            const char *css              = "body{margin:0}table{border-spacing:0}td{padding:0;font:16px/40px sans-serif}";
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode   = true;
            tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *cell = tbox_test_quirks_box(ctx->root, "td");
            TBOX_TEST_REQUIRE(cell != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(cell->border_box.height - (mode == 0 ? lines[i].ordinary : lines[i].quirky)) < 1e-6, lines[i].content);
            tbox_context_close(ctx);
        }
    static const struct {
        const char *css;
        double root_normal, body_normal, root_quirks, body_quirks;
    } fill[] = {
        { "body{margin:0}",                                                                              20, 20, 250, 250 },
        { "html{margin:10px;padding:5px;border:3px solid}body{margin:8px;padding:2px;border:1px solid}", 58, 26, 230, 198 },
        { "body{margin:0;height:30px}",                                                                  30, 30, 250, 30  },
        { "body{margin:0;position:absolute;top:0}",                                                      0,  20, 250, 20  },
        { "body{margin:0;float:left}",                                                                   20, 20, 250, 20  },
        { "body{margin:0;position:relative}",                                                            20, 20, 250, 250 },
    };
    for (size_t mode = 0; mode < sizeof(doctypes) / sizeof(doctypes[0]); mode++)
        for (size_t i = 0; i < sizeof(fill) / sizeof(fill[0]); i++) {
            char html[768], css[768];
            snprintf(html, sizeof(html),
                "%s<html><head></head><body><div style='height:20px'></div>"
                "<i style='position:absolute;bottom:0;width:5px;height:5px'></i></body></html>",
                doctypes[mode]);
            snprintf(css, sizeof(css), "%s", fill[i].css);
            tbox_context_options options = tbox_context_options_default();
            options.html_document_mode   = true;
            tbox_context *ctx            = tbox_context_open_with_options(html, strlen(html), css, strlen(css), fonts, NULL, &options);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 250, &list);
            const tbox_layout_box *root  = tbox_test_quirks_box(ctx->root, "html");
            const tbox_layout_box *body  = tbox_test_quirks_box(ctx->root, "body");
            const tbox_layout_box *child = tbox_test_quirks_box(ctx->root, "i");
            TBOX_TEST_REQUIRE(root != NULL && body != NULL && child != NULL);
            TBOX_TEST_ASSERT_MSG(fabs(root->border_box.height - (mode == 1 ? fill[i].root_quirks : fill[i].root_normal)) < 1e-6, fill[i].css);
            TBOX_TEST_ASSERT_MSG(fabs(body->border_box.height - (mode == 1 ? fill[i].body_quirks : fill[i].body_normal)) < 1e-6, fill[i].css);
            if (i == 5)
                TBOX_TEST_ASSERT(fabs(child->border_box.y - (mode == 1 ? 245 : 15)) < 1e-6);
            tbox_context_close(ctx);
        }
    return failures;
}
