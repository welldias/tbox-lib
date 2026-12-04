#include <string.h>
#include <tbox/tbox.h>
#include "base/tbox_string.h"
#include "style/tbox_style_internal.h"
#include "test_support.h"

int tbox_test_style_validation_run(void) {
    int failures = 0;
    const char *html = "<p>Text</p>";
    tbox_html_document *doc = tbox_html_parse(html, strlen(html));
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *node = tbox_html_document_root(doc)->first_child;
    static const struct { const char *property, *valid, *invalid; } cases[] = {
        {"display","block","fish"}, {"display","revert-layer","bogus"},
        {"display","table","table fish"}, {"display","inline-table","inline-tables"},
        {"display","table-cell","table-cells"}, {"display","table-row","table-rows"},
        {"display","table-row-group","table-row-group fish"},
        {"display","table-header-group","table-headers"}, {"display","table-footer-group","table-footers"},
        {"display","table-column","table-columns"}, {"display","table-column-group","table-column-groups"},
        {"display","table-caption","table-captions"},
        {"color","red","not-a-color"}, {"color","light-dark(red,blue)","light-dark(red,not-a-color)"},
        {"background-color","currentColor","10px"}, {"caret-color","auto","bogus"},
        {"border-color","red blue","red 10px"}, {"border-top-color","red","red blue"},
        {"width","10vi","unknown(2px)"}, {"width","12px","calc(1px + .5)"},
        {"width","0.0","1e308in"}, {"width","calc(-2px)","-2px"},
        {"height","10px","abs(2deg)"}, {"min-width","auto","-1px"},
        {"max-inline-size","none","auto"}, {"margin","auto 2px","1px 2px 3px 4px 5px"},
        {"padding","2px 3px","auto"}, {"padding-inline","2px","-1px"},
        {"inset-block","auto -2px","1px 2px 3px"},
        {"opacity","calc(.2 + 25%)","calc(1px)"},
        {"font-size","0","-2%"}, {"font-size","calc(-2px)","-2px"},
        {"font-weight","600","1001"}, {"all","initial","red"},
        {"overflow","hidden scroll","hidden auto none"}, {"overflow-x","scroll","hidden scroll"},
        {"scroll-snap-type","inline mandatory","none mandatory"},
        {"scroll-snap-align","none start","start wrong"},
        {"scroll-snap-stop","always","never"}, {"scroll-behavior","smooth","instant"},
        {"overscroll-behavior","contain none","contain auto none"},
        {"overscroll-behavior-x","contain","contain none"},
        {"width","var(--n)","var(n)"}, {"width","var(--n,1px)","var(--n --m)"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_arena arena = tbox_arena_create(0);
        for (size_t invalid = 0; invalid < 2; invalid++) {
            tbox_string_builder condition;
            tbox_string_builder_init(&condition, &arena, 64);
            tbox_string_builder_append_view(&condition, tbox_string_view_from_cstr("("));
            tbox_string_builder_append_view(&condition, tbox_string_view_from_cstr(cases[i].property));
            tbox_string_builder_append_view(&condition, tbox_string_view_from_cstr(":"));
            tbox_string_builder_append_view(&condition, tbox_string_view_from_cstr(invalid ? cases[i].invalid : cases[i].valid));
            tbox_string_builder_append_view(&condition, tbox_string_view_from_cstr(")"));
            TBOX_TEST_ASSERT_MSG(tbox_css_supports(tbox_string_builder_finish(&condition)) == (invalid == 0), cases[i].property);
        }
        /* A syntactically invalid later declaration must leave the prior
         * valid value eligible, rather than defaulting the property. */
        if (!tbox_style_is(tbox_string_view_from_cstr(cases[i].valid), "revert-layer")) {
            tbox_string_builder css;
            tbox_string_builder_init(&css, &arena, 128);
            tbox_string_builder_append_view(&css, tbox_string_view_from_cstr("p{"));
            for (size_t invalid = 0; invalid < 2; invalid++) {
                tbox_string_builder_append_view(&css, tbox_string_view_from_cstr(cases[i].property));
                tbox_string_builder_append_view(&css, tbox_string_view_from_cstr(":"));
                tbox_string_builder_append_view(&css, tbox_string_view_from_cstr(invalid ? cases[i].invalid : cases[i].valid));
                tbox_string_builder_append_view(&css, tbox_string_view_from_cstr(";"));
            }
            tbox_string_builder_append_view(&css, tbox_string_view_from_cstr("}"));
            tbox_string_view text = tbox_string_builder_finish(&css);
            tbox_css_stylesheet *sheet = tbox_css_parse(text.data, text.size);
            tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
            const tbox_css_resolved_declaration *value = tbox_css_computed_style_find(&computed, tbox_string_view_from_cstr(cases[i].property));
            TBOX_TEST_ASSERT_MSG(value != NULL && tbox_string_view_equal_cstr(value->value, cases[i].valid), cases[i].property);
            tbox_css_computed_style_destroy(&computed);
            tbox_css_stylesheet_destroy(sheet);
        }
        tbox_arena_destroy(&arena);
    }
    {
        const char *css = "p{margin:8px;margin-top:var(--missing,bogus);width:12px;width:var(--missing,bogus);color:red;color:var(--missing,bogus)}";
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node), empty = {0};
        tbox_arena arena = tbox_arena_create(0);
        tbox_style parent = tbox_style_resolve(&arena, node, NULL, &empty);
        parent.color = (tbox_css_rgba){0,0,255,255};
        tbox_style style = tbox_style_resolve(&arena, node, &parent, &computed);
        TBOX_TEST_ASSERT(style.margin[0].value == 0 && style.margin[1].value == 8);
        TBOX_TEST_ASSERT(style.width.kind == TBOX_STYLE_LENGTH_AUTO && style.color.b == 255 && style.color.r == 0);
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_from_cstr("(width:var(--undefined))")));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_from_cstr("(--empty:)")) && !tbox_css_supports(tbox_string_view_from_cstr("(width:)")));
        tbox_arena_destroy(&arena);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
    }
    {
        const char *css = "@property --registered {syntax:'<color>';inherits:false;initial-value:green} p{--registered:var(--registered,red);color:var(--registered);--empty:;background-color:var(--empty,blue)}";
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
        tbox_arena arena = tbox_arena_create(0);
        tbox_style style = tbox_style_resolve(&arena, node, NULL, &computed);
        TBOX_TEST_ASSERT(style.color.g == 128 && style.color.r == 0 && style.background_color.a == 0);
        tbox_arena_destroy(&arena);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
    }
    {
        const char *css = "p{--n:20;--a:var(--a,red);--b:var(--a,green);--safe:blue;--unused:var(--safe,var(--unused));--first:var(--second,red);--second:var(--first);width:var(--n)px;padding-left:calc(var(--n) * 1px);color:var(--a,blue);background-color:var(--b);outline-color:var(--unused,red);height:var(--first,17px)}";
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
        tbox_arena arena = tbox_arena_create(0);
        tbox_style style = tbox_style_resolve(&arena, node, NULL, &computed);
        TBOX_TEST_ASSERT(style.width.kind == TBOX_STYLE_LENGTH_AUTO && style.padding[3].value == 20);
        TBOX_TEST_ASSERT(style.color.b == 255 && style.color.r == 0);
        TBOX_TEST_ASSERT(style.background_color.g == 128 && style.background_color.b == 0);
        TBOX_TEST_ASSERT(style.outline_color.r == 255 && style.outline_color.b == 0 && style.height.value == 17);
        tbox_string_view literal;
        TBOX_TEST_ASSERT(tbox_style_vars_value(&arena, NULL, tbox_string_view_from_cstr("var(--missing, ')')"), &computed, NULL, &literal) && tbox_string_view_equal_cstr(literal, "')'"));
        TBOX_TEST_ASSERT(tbox_style_vars_value(&arena, NULL, tbox_string_view_from_cstr("\"var(--n)\""), &computed, NULL, &literal) && tbox_string_view_equal_cstr(literal, "\"var(--n)\""));
        TBOX_TEST_ASSERT(tbox_style_vars_value(&arena, NULL, tbox_string_view_from_cstr("url('var(--n)')"), &computed, NULL, &literal) && tbox_string_view_equal_cstr(literal, "url('var(--n)')"));
        tbox_arena_destroy(&arena);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
    }
    {
        const char *css = "@layer a{p{--tone:blue;--size:20px}} @layer b{p{--tone:var(--missing,revert-layer);--size:var(--missing,revert-layer);color:var(--tone);width:var(--size);margin:8px;margin-top:revert-layer}}";
        tbox_css_stylesheet *sheet = tbox_css_parse(css, strlen(css));
        tbox_css_computed_style computed = tbox_css_cascade_resolve_stylesheet(sheet, node);
        tbox_arena arena = tbox_arena_create(0);
        tbox_style style = tbox_style_resolve(&arena, node, NULL, &computed);
        TBOX_TEST_ASSERT(style.color.b == 255 && style.color.r == 0 && style.width.value == 20);
        TBOX_TEST_ASSERT(style.margin[0].value == 0 && style.margin[1].value == 8);
        tbox_arena_destroy(&arena);
        tbox_css_computed_style_destroy(&computed);
        tbox_css_stylesheet_destroy(sheet);
    }
    tbox_html_document_destroy(doc);
    return failures;
}
