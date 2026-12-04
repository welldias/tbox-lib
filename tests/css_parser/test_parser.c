#include <tbox/css_parser.h>

#include "css_parser/tbox_css_stylesheet.h"

#include <string.h>

#include "test_support.h"

static bool text_eq(tbox_string_view view, const char *expected) {
    size_t expected_len = strlen(expected);
    return view.size == expected_len && memcmp(view.data, expected, expected_len) == 0;
}

static tbox_css_stylesheet *parse_cstr(const char *css) {
    return tbox_css_parse(css, strlen(css));
}

int tbox_test_css_parser_parser_run(void) {
    int failures = 0;

    /* 1: empty stylesheet. */
    {
        tbox_css_stylesheet *ss = parse_cstr("");
        TBOX_TEST_ASSERT(ss != NULL);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 0);
        tbox_css_stylesheet_destroy(ss);
    }

    /* 2: one ruleset, one selector, one declaration. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p { color: red; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);

        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(r[0].selector_count == 1);
        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selector_count == 1);
        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selectors[0].kind == TBOX_CSS_SIMPLE_SELECTOR_TYPE);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selectors[0].combinator_before == TBOX_CSS_COMBINATOR_NONE);
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "color"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "red"));

        tbox_css_stylesheet_destroy(ss);
    }

    /* 3: trailing ';' before '}' is optional. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p { color: red; margin: 0 }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);

        TBOX_TEST_ASSERT(r[0].declaration_count == 2);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[1].property, "margin"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[1].value, "0"));

        tbox_css_stylesheet_destroy(ss);
    }

    /* 4: multiple selectors in one group. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("h1, h2, .title { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);

        TBOX_TEST_ASSERT(r[0].selector_count == 3);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "h1"));
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[1].simple_selectors[0].name, "h2"));
        TBOX_TEST_ASSERT(r[0].selectors[2].simple_selectors[0].kind == TBOX_CSS_SIMPLE_SELECTOR_CLASS);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[2].simple_selectors[0].name, "title"));

        tbox_css_stylesheet_destroy(ss);
    }

    /* 5: descendant combinator. */
    {
        tbox_css_stylesheet *ss    = parse_cstr("div p { color: green; }");
        const tbox_css_ruleset *r  = tbox_css_stylesheet_rulesets(ss);
        const tbox_css_selector *s = &r[0].selectors[0];

        TBOX_TEST_ASSERT(s->simple_selector_count == 2);
        TBOX_TEST_ASSERT(text_eq(s->simple_selectors[0].name, "div") && s->simple_selectors[0].combinator_before == TBOX_CSS_COMBINATOR_NONE);
        TBOX_TEST_ASSERT(text_eq(s->simple_selectors[1].name, "p") && s->simple_selectors[1].combinator_before == TBOX_CSS_COMBINATOR_DESCENDANT);

        tbox_css_stylesheet_destroy(ss);
    }

    /* 6: child combinator; empty declaration block is legal. */
    {
        tbox_css_stylesheet *ss    = parse_cstr("ul > li { }");
        const tbox_css_ruleset *r  = tbox_css_stylesheet_rulesets(ss);
        const tbox_css_selector *s = &r[0].selectors[0];

        TBOX_TEST_ASSERT(s->simple_selector_count == 2);
        TBOX_TEST_ASSERT(s->simple_selectors[1].combinator_before == TBOX_CSS_COMBINATOR_CHILD);
        TBOX_TEST_ASSERT(r[0].declaration_count == 0);

        tbox_css_stylesheet_destroy(ss);
    }

    /* 7: adjacent-sibling combinator. */
    {
        tbox_css_stylesheet *ss    = parse_cstr("h1 + p { }");
        const tbox_css_ruleset *r  = tbox_css_stylesheet_rulesets(ss);
        const tbox_css_selector *s = &r[0].selectors[0];

        TBOX_TEST_ASSERT(s->simple_selector_count == 2);
        TBOX_TEST_ASSERT(s->simple_selectors[1].combinator_before == TBOX_CSS_COMBINATOR_ADJACENT_SIBLING);

        tbox_css_stylesheet_destroy(ss);
    }

    /* 8: a fused compound has NONE combinators after the first item. */
    {
        tbox_css_stylesheet *ss = parse_cstr("h2~p, h3 ~ p { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1 && r[0].selector_count == 2);
        for (size_t i = 0; i < r[0].selector_count; i++) {
            TBOX_TEST_ASSERT(r[0].selectors[i].simple_selector_count == 2);
            TBOX_TEST_ASSERT(r[0].selectors[i].simple_selectors[1].combinator_before == TBOX_CSS_COMBINATOR_GENERAL_SIBLING);
        }
        tbox_css_stylesheet_destroy(ss);
    }

    /* 9: a fused compound has NONE combinators after the first item. */
    {
        tbox_css_stylesheet *ss    = parse_cstr("div#main.hero:hover { }");
        const tbox_css_ruleset *r  = tbox_css_stylesheet_rulesets(ss);
        const tbox_css_selector *s = &r[0].selectors[0];

        TBOX_TEST_ASSERT(s->simple_selector_count == 4);
        for (size_t i = 1; i < s->simple_selector_count; i++) {
            TBOX_TEST_ASSERT(s->simple_selectors[i].combinator_before == TBOX_CSS_COMBINATOR_NONE);
        }
        TBOX_TEST_ASSERT(s->simple_selectors[0].kind == TBOX_CSS_SIMPLE_SELECTOR_TYPE && text_eq(s->simple_selectors[0].name, "div"));
        TBOX_TEST_ASSERT(s->simple_selectors[1].kind == TBOX_CSS_SIMPLE_SELECTOR_ID && text_eq(s->simple_selectors[1].name, "main"));
        TBOX_TEST_ASSERT(s->simple_selectors[2].kind == TBOX_CSS_SIMPLE_SELECTOR_CLASS && text_eq(s->simple_selectors[2].name, "hero"));
        TBOX_TEST_ASSERT(s->simple_selectors[3].kind == TBOX_CSS_SIMPLE_SELECTOR_PSEUDO && text_eq(s->simple_selectors[3].name, "hover"));

        tbox_css_stylesheet_destroy(ss);
    }

    /* 9: universal selector. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("* { margin: 0; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);

        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selector_count == 1);
        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selectors[0].kind == TBOX_CSS_SIMPLE_SELECTOR_UNIVERSAL);

        tbox_css_stylesheet_destroy(ss);
    }

    /* 10: a compound with no explicit type/universal has no synthetic item. */
    {
        tbox_css_stylesheet *ss    = parse_cstr(".btn:hover { }");
        const tbox_css_ruleset *r  = tbox_css_stylesheet_rulesets(ss);
        const tbox_css_selector *s = &r[0].selectors[0];

        TBOX_TEST_ASSERT(s->simple_selector_count == 2);
        TBOX_TEST_ASSERT(s->simple_selectors[0].kind == TBOX_CSS_SIMPLE_SELECTOR_CLASS && text_eq(s->simple_selectors[0].name, "btn"));
        TBOX_TEST_ASSERT(s->simple_selectors[1].kind == TBOX_CSS_SIMPLE_SELECTOR_PSEUDO && text_eq(s->simple_selectors[1].name, "hover"));

        tbox_css_stylesheet_destroy(ss);
    }

    /* 11: attribute selector, all four operator forms across four rulesets. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("[disabled]{} [type=text]{} [class~=btn]{} [lang|=en]{}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);

        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 4);

        const tbox_css_simple_selector *a = &r[0].selectors[0].simple_selectors[0];
        TBOX_TEST_ASSERT(a->kind == TBOX_CSS_SIMPLE_SELECTOR_ATTRIBUTE && text_eq(a->name, "disabled") && a->attribute_operator == TBOX_CSS_ATTR_EXISTS);

        const tbox_css_simple_selector *b = &r[1].selectors[0].simple_selectors[0];
        TBOX_TEST_ASSERT(text_eq(b->name, "type") && b->attribute_operator == TBOX_CSS_ATTR_EQUALS && text_eq(b->attribute_value, "text"));

        const tbox_css_simple_selector *c = &r[2].selectors[0].simple_selectors[0];
        TBOX_TEST_ASSERT(text_eq(c->name, "class") && c->attribute_operator == TBOX_CSS_ATTR_INCLUDES && text_eq(c->attribute_value, "btn"));

        const tbox_css_simple_selector *d = &r[3].selectors[0].simple_selectors[0];
        TBOX_TEST_ASSERT(text_eq(d->name, "lang") && d->attribute_operator == TBOX_CSS_ATTR_DASHMATCH && text_eq(d->attribute_value, "en"));

        tbox_css_stylesheet_destroy(ss);
    }

    /* 12: attribute-selector value accepts both a bare ident and a quoted
     * string. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("[title=foo]{}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].attribute_value, "foo"));
        tbox_css_stylesheet_destroy(ss);

        tbox_css_stylesheet *ss2   = parse_cstr("[title=\"a b\"]{}");
        const tbox_css_ruleset *r2 = tbox_css_stylesheet_rulesets(ss2);
        TBOX_TEST_ASSERT(text_eq(r2[0].selectors[0].simple_selectors[0].attribute_value, "a b"));
        tbox_css_stylesheet_destroy(ss2);
    }

    /* 13: pseudo-class, single-colon pseudo-element, and a functional
     * pseudo-class. */
    {
        tbox_css_stylesheet *ss   = parse_cstr(":first-child{}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selectors[0].kind == TBOX_CSS_SIMPLE_SELECTOR_PSEUDO);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "first-child"));
        tbox_css_stylesheet_destroy(ss);

        tbox_css_stylesheet *ss2   = parse_cstr("p:before{}");
        const tbox_css_ruleset *r2 = tbox_css_stylesheet_rulesets(ss2);
        TBOX_TEST_ASSERT(r2[0].selectors[0].simple_selector_count == 2);
        TBOX_TEST_ASSERT(text_eq(r2[0].selectors[0].simple_selectors[1].name, "::before")); /* CSS2 form, normalized */
        tbox_css_stylesheet_destroy(ss2);

        tbox_css_stylesheet *ss3   = parse_cstr(":lang(en){}");
        const tbox_css_ruleset *r3 = tbox_css_stylesheet_rulesets(ss3);
        TBOX_TEST_ASSERT(text_eq(r3[0].selectors[0].simple_selectors[0].name, "lang"));
        TBOX_TEST_ASSERT(text_eq(r3[0].selectors[0].simple_selectors[0].pseudo_argument, "en"));
        tbox_css_stylesheet_destroy(ss3);
    }

    /* 14: declaration value preserves internal structure verbatim. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{font: 1em/1.5 \"Segoe UI\", sans-serif;}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "1em/1.5 \"Segoe UI\", sans-serif"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 15: a ';' inside a quoted string does not terminate the value early. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{content: \";\";}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "\";\""));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 16: a url(...) with unescaped '.'/'/' doesn't desync the following
     * declaration. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{background: url(../img/a.png) no-repeat; color: red;}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(r[0].declaration_count == 2);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "url(../img/a.png) no-repeat"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[1].value, "red"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 17: stray/doubled semicolons are tolerated without producing spurious
     * declarations. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{ ; color: red;; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        tbox_css_stylesheet_destroy(ss);
    }

    /* 18: a broken declaration (missing ':') is skipped; the sibling
     * declaration survives. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{ color red; margin: 0; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "margin"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 19: an empty value is not an error -- values aren't validated. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{ color: ; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "color"));
        TBOX_TEST_ASSERT(r[0].declarations[0].value.size == 0);
        tbox_css_stylesheet_destroy(ss);
    }

    /* 20: a malformed selector drops only that ruleset, not the next one. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("1bad { color: red; } p { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 21: :not() accepts a compound argument and keeps the next rule. */
    {
        tbox_css_stylesheet *ss   = parse_cstr(":not(.foo.bar) { color: red; } p { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_REQUIRE(tbox_css_stylesheet_ruleset_count(ss) == 2);
        TBOX_TEST_ASSERT(r[0].selectors[0].simple_selectors[0].argument_selector_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[1].selectors[0].simple_selectors[0].name, "p"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 22: a trailing comma in a selector group drops the whole rule. */
    {
        tbox_css_stylesheet *ss = parse_cstr("p, { color: red; }");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 0);
        tbox_css_stylesheet_destroy(ss);
    }

    /* 23: @media preserves its nested rule and source order. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p{color:red;} @media screen { div{color:blue;} } a{color:green;}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 3);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        TBOX_TEST_ASSERT(text_eq(r[1].selectors[0].simple_selectors[0].name, "div"));
        TBOX_TEST_ASSERT(r[1].media != NULL);
        TBOX_TEST_ASSERT(text_eq(r[2].selectors[0].simple_selectors[0].name, "a"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 24: an at-rule with no block (';'-terminated) is skipped. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("@import url(foo.css); p{color:red;}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 25: @font-face retains descriptors; other at-rules remain skipped. */
    {
        tbox_css_stylesheet *ss = parse_cstr("@charset \"utf-8\"; p{color:red;}");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        tbox_css_stylesheet_destroy(ss);

        tbox_css_stylesheet *ss2 = parse_cstr("@font-face { font-family: X; src: url(x.woff); } p{color:red;}");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss2) == 1);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_font_face_count(ss2) == 1);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_font_faces(ss2)[0].declaration_count == 2);
        tbox_css_stylesheet_destroy(ss2);

        tbox_css_stylesheet *ss3 = parse_cstr("@page { margin: 1in; } p{color:red;}");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss3) == 1);
        tbox_css_stylesheet_destroy(ss3);
    }

    /* 25b: @layer -- order of first mention (statement first), sublayers
     * before their parent's own rules, dotted names, anonymous layers,
     * @media inside a layer; unlayered rules are 0; a malformed prelude
     * is skipped with its block. */
    {
        tbox_css_stylesheet *ss = parse_cstr(
            "@layer base, theme;"
            "@layer theme { a{color:red;} }"
            "@layer base { b{color:red;} @layer reset { i{color:red;} } }"
            "@layer base.reset { u{color:red;} }"
            "@layer { s{color:red;} }"
            "@layer theme { @media screen { q{color:red;} } }"
            "p{color:red;}"
            "@layer 1bad { em{color:red;} }"
            "@layer x, { strong{color:red;} }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 7);
        if (tbox_css_stylesheet_ruleset_count(ss) == 7) {
            unsigned theme = r[0].layer, base = r[1].layer, reset = r[2].layer, anonymous = r[4].layer;
            TBOX_TEST_ASSERT(reset != 0 && reset < base && base < theme && theme < anonymous);
            TBOX_TEST_ASSERT(r[3].layer == reset); /* base.reset is the same layer */
            TBOX_TEST_ASSERT(r[5].layer == theme && r[5].media != NULL);
            TBOX_TEST_ASSERT(r[6].layer == 0 && text_eq(r[6].selectors[0].simple_selectors[0].name, "p"));
        }
        tbox_css_stylesheet_destroy(ss);
    }

    /* 25c: @namespace (default or prefixed) is accepted and skipped; a
     * rule with a namespaced selector (`svg|circle`) is dropped, while the
     * rules around it survive. */
    {
        tbox_css_stylesheet *ss = parse_cstr(
            "@namespace url(http://www.w3.org/1999/xhtml);"
            "@namespace svg url(http://www.w3.org/2000/svg);"
            "p{color:red;} svg|circle{fill:red;} a{color:blue;}");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 2);
        if (tbox_css_stylesheet_ruleset_count(ss) == 2) {
            TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
            TBOX_TEST_ASSERT(text_eq(r[1].selectors[0].simple_selectors[0].name, "a"));
        }
        tbox_css_stylesheet_destroy(ss);
    }

    /* 25d: @starting-style keeps its rules, flagged; inside @layer too. */
    {
        tbox_css_stylesheet *ss = parse_cstr("p{opacity:1;} @starting-style { p{opacity:0;} } @layer x { @starting-style { a{color:red;} } }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 3);
        if (tbox_css_stylesheet_ruleset_count(ss) == 3)
            TBOX_TEST_ASSERT(!r[0].starting_style && r[1].starting_style && r[2].starting_style && r[2].layer != 0);
        tbox_css_stylesheet_destroy(ss);
    }

    /* 26: an unclosed block runs safely to EOF and still yields whatever was
     * captured before EOF. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p { color: red");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "color"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "red"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 27: top-level CDO/CDC are ignored like whitespace. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("<!-- p { color: red; } -->");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 28: a FUNCTION token (e.g. rotate(...)) inside a skipped @keyframes
     * block must count as opening a paren scope the same way LPAREN does --
     * otherwise its matching RPAREN desyncs the skip depth counter and the
     * ruleset following the at-rule is silently lost. Regression test for
     * the bug documented in docs/dev/historico.md ("CSS Parser -- correção do bug
     * de profundidade de parênteses"). */
    {
        tbox_css_stylesheet *ss   = parse_cstr("@keyframes spin { from { transform: rotate(0deg); } } p { color: black; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "color"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "black"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 29: same as 28 but with 'to' instead of 'from' -- the entire
     * @keyframes block (including the nested "to { ... }" block) is opaque
     * to the parser once skip_at_rule/skip_block take over, so "to" must
     * never be misread as a real selector producing a spurious ruleset;
     * exactly one ruleset (the trailing 'p') comes out, same as case 28. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("@keyframes spin { to { transform: rotate(360deg); } } p { color: black; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "color"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "black"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 30: regression check -- an @media block with no function calls inside
     * (the case that already worked before the fix) still parses correctly
     * afterwards. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("@media screen { div { color: red; } } span { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 2);
        TBOX_TEST_ASSERT(r[0].media != NULL);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "div"));
        TBOX_TEST_ASSERT(text_eq(r[1].selectors[0].simple_selectors[0].name, "span"));
        TBOX_TEST_ASSERT(r[1].media == NULL);
        TBOX_TEST_ASSERT(r[1].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[1].declarations[0].property, "color"));
        TBOX_TEST_ASSERT(text_eq(r[1].declarations[0].value, "blue"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 31: regression check -- calc()/var() inside a declaration value at the
     * top level (never handed to skip_block/skip_at_rule/recover_ruleset at
     * all, since depth there was always 0 regardless of the fix) parses
     * unchanged. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("p { width: calc(100% - 10px); color: var(--main-color, blue); }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(r[0].declaration_count == 2);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].property, "width"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "calc(100% - 10px)"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[1].property, "color"));
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[1].value, "var(--main-color, blue)"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 32: a nested function call (a FUNCTION token appearing again inside
     * another FUNCTION's arguments) while skipping must not desync the depth
     * counter either -- two opens (translate(, calc() need to be balanced by
     * two closes (both RPARENs). */
    {
        tbox_css_stylesheet *ss   = parse_cstr("@keyframes spin { from { transform: translate(calc(10px + 5px), 0); } } p { color: black; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].selectors[0].simple_selectors[0].name, "p"));
        TBOX_TEST_ASSERT(r[0].declaration_count == 1);
        TBOX_TEST_ASSERT(text_eq(r[0].declarations[0].value, "black"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 33: a FUNCTION token in an at-rule's *prelude* (before '{'), not just
     * inside its block, exercises tbox_css_token_opens_nested (used by
     * skip_at_rule's prelude scan) rather than tbox_css_token_opens. */
    {
        tbox_css_stylesheet *ss   = parse_cstr("@media (min-width: calc(500px)) { div { color: red; } } span { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 2);
        TBOX_TEST_ASSERT(r[0].media != NULL);
        TBOX_TEST_ASSERT(text_eq(r[1].selectors[0].simple_selectors[0].name, "span"));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 34: destroying NULL is a safe no-op. */
    {
        tbox_css_stylesheet_destroy(NULL);
    }

    /* 35: @supports keeps its rules only when the condition holds --
     * declarations by property (with a few misleading values false),
     * not/and/or, selector(), and unknown functions false. */
    {
        tbox_css_stylesheet *ss = parse_cstr(
            "@supports (display: flex) { a { color: red; } }"
            "@supports (display: grid) { b { color: red; } }"
            "@supports not (display: grid) { i { color: red; } }"
            "@supports (gap: 1px) and (transform: translateX(1px)) { u { color: red; } }"
            "@supports (transform: rotateX(5deg)) or (float: left) { s { color: red; } }"
            "@supports selector(:nth-child(2n)) { p { color: red; @media (min-width: 1px) { q { color: red; } } } }"
            "@supports selector(::-webkit-thing) or font-tech(color-COLRv1) { em { color: red; } }"
            "@supports ((--x: 1) and (color: red)) or (bogus: 1) { h1 { color: red; } }"
            "@supports (color: red) and (gap: 1px) or (x: y) { h2 { color: red; } }"
            "span { color: blue; }");
        const tbox_css_ruleset *r = tbox_css_stylesheet_rulesets(ss);
        const char *expected[] = { "a", "b", "u", "s", "p", "&", "h1", "span" }; /* `b`: grid; `s`: float */
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 8);
        for (size_t i = 0; i < 8 && i < tbox_css_stylesheet_ruleset_count(ss); i++)
            TBOX_TEST_ASSERT(text_eq(r[i].selectors[0].simple_selectors[0].name, expected[i]));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(filter: drop-shadow(1px 1px red))", strlen("(filter: drop-shadow(1px 1px red))"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(filter: blur(2px))", strlen("(filter: blur(2px))"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(zoom: 1.5) and (resize: both)", strlen("(zoom: 1.5) and (resize: both)"))));
        TBOX_TEST_ASSERT(!tbox_css_supports(tbox_string_view_make("(zoom: reset)", strlen("(zoom: reset)"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(mix-blend-mode: multiply) and (mask-image: none)", strlen("(mix-blend-mode: multiply) and (mask-image: none)"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(border-image: none) and (border-image-outset: 0)", strlen("(border-image: none) and (border-image-outset: 0)"))));
        TBOX_TEST_ASSERT(!tbox_css_supports(tbox_string_view_make("(filter: url(#a))", strlen("(filter: url(#a))"))));
        /* 2D transforms are supported, 3D functions (only flattened) not */
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(transform: rotate(5deg) scale(2) skewX(3deg))", strlen("(transform: rotate(5deg) scale(2) skewX(3deg))"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(rotate: 10deg) and (scale: 2) and (transform-origin: top left)", strlen("(rotate: 10deg) and (scale: 2) and (transform-origin: top left)"))));
        TBOX_TEST_ASSERT(!tbox_css_supports(tbox_string_view_make("(transform: rotate3d(1, 0, 0, 5deg))", strlen("(transform: rotate3d(1, 0, 0, 5deg))"))));
        TBOX_TEST_ASSERT(!tbox_css_supports(tbox_string_view_make("(transform: perspective(100px))", strlen("(transform: perspective(100px))"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(shape-outside: circle()) and (clear: both)", strlen("(shape-outside: circle()) and (clear: both)"))));
        TBOX_TEST_ASSERT(tbox_css_supports(tbox_string_view_make("(unicode-bidi: isolate)", strlen("(unicode-bidi: isolate)"))));
        TBOX_TEST_ASSERT(!tbox_css_supports(tbox_string_view_make("display: flex", strlen("display: flex"))));
        tbox_css_stylesheet_destroy(ss);
    }

    /* 36: @keyframes -- from/to/percentages, selector lists expanded and
     * sorted, a bad keyframe dropped alone, reserved names and empty
     * rules dropped, rules inside @media keep their condition. */
    {
        tbox_css_stylesheet *ss = parse_cstr(
            "@keyframes pulse { to { opacity: 0; } 0%, 50% { opacity: 1; color: red; } 120% { opacity: 9; } bogus { x: y } }"
            "@-webkit-keyframes \"quoted\" { from { width: 1px } }"
            "@keyframes none { to { opacity: 0; } }"
            "@keyframes empty { }"
            "@media (min-width: 1px) { @keyframes inner { to { color: blue; } } }"
            "p { animation: pulse 1s; }");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_keyframes_count(ss) == 3);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        const tbox_css_keyframes_rule *k = tbox_css_stylesheet_keyframes(ss);
        if (tbox_css_stylesheet_keyframes_count(ss) == 3) {
            TBOX_TEST_ASSERT(text_eq(k[0].name, "pulse") && k[0].frame_count == 3 && k[0].media == NULL);
            TBOX_TEST_ASSERT(k[0].frame_count == 3 && k[0].frames[0].offset == 0.0 && k[0].frames[1].offset == 0.5 && k[0].frames[2].offset == 1.0);
            TBOX_TEST_ASSERT(k[0].frames[0].declaration_count == 2 && k[0].frames[2].declaration_count == 1);
            TBOX_TEST_ASSERT(text_eq(k[1].name, "quoted") && k[1].frame_count == 1);
            TBOX_TEST_ASSERT(text_eq(k[2].name, "inner") && k[2].media != NULL);
        }
        tbox_css_stylesheet_destroy(ss);
    }

    /* Palette descriptors survive parsing; malformed names do not consume
     * subsequent rules, and conditional rules keep their media condition. */
    {
        tbox_css_stylesheet *ss = parse_cstr(
            "@font-palette-values --demo { font-family: Sans; base-palette: dark; override-colors: 0 red, 1 blue; }"
            "@font-palette-values invalid { base-palette: 2; }"
            "@supports (font-palette: --demo) { @font-palette-values --nested { base-palette: 1; } }"
            "@media (min-width: 1px) { @font-palette-values --media { base-palette: light; } } p { color: red; }");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_font_palette_count(ss) == 3);
        const tbox_css_font_palette_rule *palettes = tbox_css_stylesheet_font_palettes(ss);
        TBOX_TEST_REQUIRE(palettes != NULL);
        TBOX_TEST_ASSERT(text_eq(palettes[0].name, "--demo") && palettes[0].declaration_count == 3);
        TBOX_TEST_ASSERT(text_eq(palettes[0].declarations[2].value, "0 red, 1 blue"));
        TBOX_TEST_ASSERT(text_eq(palettes[1].name, "--nested") && palettes[1].media == NULL);
        TBOX_TEST_ASSERT(text_eq(palettes[2].name, "--media") && palettes[2].media != NULL);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 1);
        tbox_css_stylesheet_destroy(ss);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_font_palette_count(NULL) == 0 && tbox_css_stylesheet_font_palettes(NULL) == NULL);
    }

    /* The pseudo-elements a sheet's selectors name, as the cascade reads
     * them: legacy one-colon forms count, a trailing :hover does not hide
     * one, and @media rules are included. */
    {
        tbox_css_stylesheet *ss = parse_cstr("p:first-letter { color: red; } a::before, b::before { content: 'x'; }"
                                             "@media (min-width: 1px) { li::marker:hover { color: blue; } } div:hover { color: green; }");
        TBOX_TEST_ASSERT(tbox_css_stylesheet_names_pseudo_element(ss, "first-letter") && tbox_css_stylesheet_names_pseudo_element(ss, "before"));
        TBOX_TEST_ASSERT(tbox_css_stylesheet_names_pseudo_element(ss, "marker") && !tbox_css_stylesheet_names_pseudo_element(ss, "after"));
        TBOX_TEST_ASSERT(ss->pseudo_element_count == 3 && !tbox_css_stylesheet_names_pseudo_element(NULL, "before"));
        /* Each name keeps only the rulesets that name it, with their own
         * index: ::before's two selectors are one ruleset, keyed a and b. */
        const tbox_css_pseudo_element_rules *before = tbox_css_stylesheet_pseudo_element_rules(ss, tbox_string_view_make("before", 6));
        const tbox_css_pseudo_element_rules *marker = tbox_css_stylesheet_pseudo_element_rules(ss, tbox_string_view_make("marker", 6));
        TBOX_TEST_REQUIRE(before != NULL && marker != NULL);
        TBOX_TEST_ASSERT(before->ruleset_count == 1 && marker->ruleset_count == 1 && before->rulesets[0] != marker->rulesets[0]);
        TBOX_TEST_ASSERT(tbox_css_rule_index_find(&before->index, TBOX_CSS_SIMPLE_SELECTOR_TYPE, tbox_string_view_make("b", 1)) != NULL);
        TBOX_TEST_ASSERT(tbox_css_rule_index_find(&before->index, TBOX_CSS_SIMPLE_SELECTOR_TYPE, tbox_string_view_make("li", 2)) == NULL && before->index.universal_count == 0);
        tbox_css_stylesheet_destroy(ss);
    }

    /* Page margin boxes, strings and nested rules are discarded as one
     * balanced block; ordinary rules on both sides survive. */
    {
        tbox_css_stylesheet *ss = parse_cstr(
            "p { color: red; } @page :first { margin: 1in;"
            " @top-left { content: \"}\"; color: blue; } @bottom-right { content: counter(page); } }"
            "@media screen { @page named:left { @top-left { content: \"x\"; } } div { width: 40px; } }"
            "span { color: green; }");
        TBOX_TEST_REQUIRE(ss != NULL);
        TBOX_TEST_ASSERT(tbox_css_stylesheet_ruleset_count(ss) == 3);
        const tbox_css_ruleset *rules = tbox_css_stylesheet_rulesets(ss);
        TBOX_TEST_ASSERT(text_eq(rules[0].declarations[0].value, "red"));
        TBOX_TEST_ASSERT(text_eq(rules[1].declarations[0].value, "40px"));
        TBOX_TEST_ASSERT(text_eq(rules[2].declarations[0].value, "green"));
        tbox_css_stylesheet_destroy(ss);
    }

    return failures;
}
