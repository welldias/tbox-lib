#include <math.h>
#include <string.h>
#include "base/tbox_string.h"
#include "style/tbox_style_internal.h"
#include "css_parser/tbox_css_stylesheet.h"
#include <tbox/css_selector.h>
#include "test_support.h"

int tbox_test_style_math_types_run(void) {
    int failures = 0;
    tbox_style_units units = {.font_size = 16, .root_font_size = 16, .viewport_width = 800, .viewport_height = 600,
        .container_inline = -1, .container_block = -1, .zoom = 1};
    static const struct { const char *value; double expected; } angles[] = {
        {"abs(-.25turn)",90}, {"abs(-0deg)",0}, {"hypot(3deg,4deg)",5},
        {"hypot(.125turn,60deg)",75}, {"hypot(-3deg,4deg,12deg)",13},
        {"round(98deg,10deg)",100}, {"round(down,98deg,10deg)",90},
        {"round(up,-98deg,10deg)",-90}, {"round(to-zero,-98deg,10deg)",-90},
        {"round(-95deg,10deg)",-90}, {"mod(-100deg,1turn)",260},
        {"rem(-100deg,1turn)",-100}, {"mod(.5turn,60deg)",0},
        {"min(abs(-.25turn),hypot(30deg,40deg))",50},
        {"atan2(abs(-3deg),4deg)",36.86989764584402},
    };
    for (size_t i = 0; i < sizeof(angles) / sizeof(angles[0]); i++) {
        double value;
        TBOX_TEST_ASSERT_MSG(tbox_style_parse_angle(tbox_string_view_from_cstr(angles[i].value), &units, &value) &&
            fabs(value - angles[i].expected) < 1e-9, angles[i].value);
    }
    static const struct { const char *value; double expected; } numbers[] = {
        {"sign(-90deg)",-1}, {"sign(0turn)",0}, {"sign(abs(-.5turn))",1},
        {"cos(hypot(54deg,72deg))",0}, {"sin(abs(-.25turn))",1},
        {"sin(mod(-90deg,360deg))",-1},
    };
    for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++) {
        double value;
        TBOX_TEST_ASSERT_MSG(tbox_style_parse_calc_number(tbox_string_view_from_cstr(numbers[i].value), &units, &value) &&
            fabs(value - numbers[i].expected) < 1e-9, numbers[i].value);
    }
    static const char *const invalid[] = {
        "hypot(3deg,4px)", "hypot(3deg,4)", "round(1turn,1px)",
        "mod(10deg,2)", "rem(1deg,2%)", "pow(2deg,2)", "sqrt(4deg)",
        "round(90deg)", "round(90deg,0deg)", "mod(1turn,0turn)", "abs(1e999deg)"
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        double angle, number;
        TBOX_TEST_ASSERT_MSG(!tbox_style_parse_angle(tbox_string_view_from_cstr(invalid[i]), &units, &angle) &&
            !tbox_style_parse_calc_number(tbox_string_view_from_cstr(invalid[i]), &units, &number), invalid[i]);
    }
    static const char *const viewport_units[] = {"vi", "vb", "svi", "svb", "lvi", "lvb", "dvi", "dvb"};
    tbox_arena arena = tbox_arena_create(0);
    for (size_t frame = 0; frame < 4; frame++) {
        units.frame = (tbox_style_frame)((frame + 1) % 4);
        units.viewport_frame = (tbox_style_frame)frame;
        for (size_t i = 0; i < sizeof(viewport_units) / sizeof(viewport_units[0]); i++) {
            tbox_string_builder text;
            tbox_string_builder_init(&text, &arena, 16);
            tbox_string_builder_append_view(&text, tbox_string_view_from_cstr("10"));
            tbox_string_builder_append_view(&text, tbox_string_view_from_cstr(viewport_units[i]));
            tbox_string_view value = tbox_string_builder_finish(&text), registered;
            double length;
            bool horizontal_axis = (i % 2 == 0) == (frame == 0);
            TBOX_TEST_ASSERT(tbox_style_parse_dimension(value, &units, 16, &length));
            TBOX_TEST_ASSERT(length == (horizontal_axis ? 80 : 60));
            TBOX_TEST_ASSERT(!tbox_style_registered_value(&arena, tbox_string_view_from_cstr("<length>"), value, NULL, &registered));
        }
    }
    double overflow;
    TBOX_TEST_ASSERT(!tbox_style_parse_dimension(tbox_string_view_from_cstr("1e308in"), &units, 16, &overflow));
    units.viewport_width = units.viewport_height = 0;
    TBOX_TEST_ASSERT(!tbox_style_parse_dimension(tbox_string_view_from_cstr("10vi"), &units, 16, &overflow));
    const char *html = "<html><div id='x'>Child</div></html>";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    TBOX_TEST_REQUIRE(doc != NULL);
    tbox_css_selector_query *query = tbox_css_selector_compile("#x", 2, NULL);
    const tbox_html_node *node = tbox_css_selector_query_first(query, tbox_html_document_root(doc));
    tbox_css_selector_query_destroy(query);
    TBOX_TEST_REQUIRE(node != NULL);
    static const char *const sheets[] = {
        "html{writing-mode:vertical-rl} div{font:2vi sans-serif;writing-mode:horizontal-tb;width:10vi;height:10vb}",
        "html{writing-mode:horizontal-tb} div{font:2vi sans-serif;writing-mode:vertical-rl;width:10vi;height:10vb}"
    };
    for (size_t i = 0; i < 2; i++) {
        tbox_css_stylesheet *sheet = tbox_css_parse(sheets[i], strlen(sheets[i]));
        tbox_css_cascade_source source = {sheet,TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table table = tbox_style_resolve_tree_in_viewport(&arena, tbox_html_document_root(doc), &source, 1, 800, 600);
        const tbox_style *style = tbox_style_table_find(&table, node);
        TBOX_TEST_REQUIRE(style != NULL);
        TBOX_TEST_ASSERT(style->width.value == (i == 0 ? 60 : 80));
        TBOX_TEST_ASSERT(style->height.value == (i == 0 ? 80 : 60));
        TBOX_TEST_ASSERT(style->font_size == (i == 0 ? 12 : 16));
        tbox_css_stylesheet_destroy(sheet);
    }
    tbox_html_document_destroy(doc);
    tbox_arena_destroy(&arena);
    return failures;
}
