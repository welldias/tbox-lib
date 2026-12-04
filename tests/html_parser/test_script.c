#include <string.h>
#include <tbox/html_parser.h>

#include "html_parser/tbox_html_tokenizer.h"
#include "base/tbox_string.h"
#include "test_support.h"

static bool tbox_script_text_equal(tbox_string_view value, const char *expected) {
    return tbox_string_view_equal(value, tbox_string_view_from_cstr(expected));
}

static const tbox_html_node *tbox_script_find(const tbox_html_node *node, const char *tag) {
    for (; node != NULL; node = node->next_sibling) {
        if (node->type == TBOX_HTML_NODE_ELEMENT && tbox_script_text_equal(node->element.tag_name, tag)) return node;
        const tbox_html_node *child = tbox_script_find(node->first_child, tag);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_html_script_run(void) {
    int failures = 0;
    static const struct { const char *source, *text; bool closed; } cases[] = {
        { "<script>if (a < b) &amp;</script><p>after", "if (a < b) &amp;", true },
        { "<script><!--<script>one</script>two--></script><p>after", "<!--<script>one</script>two-->", true },
        { "<script><!--<ScRiPt >one</sCrIpT >two</SCRIPT><p>after", "<!--<ScRiPt >one</sCrIpT >two", true },
        { "<script><!--<script/>one</script/>two</script><p>after", "<!--<script/>one</script/>two", true },
        { "<script><!--<script>one--></script><p>after", "<!--<script>one-->", true },
        { "<script><!--<script>one</script>two</script><p>after", "<!--<script>one</script>two", true },
        { "<script><!--<scripty>one</script><p>after", "<!--<scripty>one", true },
        { "<script><!--<script!>one</script><p>after", "<!--<script!>one", true },
        { "<script><!--<script>one</scriptx>two</script>three</script><p>after", "<!--<script>one</scriptx>two</script>three", true },
        { "<script><!----><script>one</script><p>after", "<!----><script>one", true },
        { "<script><!--<<script>one</script>two</script><p>after", "<!--<<script>one</script>two", true },
        { "<script><!--<script><</script>two</script><p>after", "<!--<script><</script>two", true },
        { "<script><!-<script>one</script><p>after", "<!-<script>one", true },
        { "<script><script>one</script><p>after", "<script>one", true },
        { "<script>a</scriptX>b</script><p>after", "a</scriptX>b", true },
        { "<script>a</script x='>'><p>after", "a", true },
        { "<script>a</script / x=\"foo>bar\"><p>after", "a", true },
        { "<script><!--<script>one</script><p>after", "<!--<script>one</script><p>after", false },
        { "<script>abc</script", "abc</script", false },
        { "<script>abc</script ", "abc", false },
        { "<script>abc</script x='>'", "abc", false },
        { "<script><!--", "<!--", false },
        { "<script><!--<script", "<!--<script", false },
        { "<script><!--<script></scr", "<!--<script></scr", false },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_arena arena = tbox_arena_create(0);
        tbox_html_tokenizer tokenizer;
        tbox_html_token token;
        tbox_html_tokenizer_init(&tokenizer, cases[i].source, strlen(cases[i].source), &arena);
        tbox_html_tokenizer_next(&tokenizer, &token);
        TBOX_TEST_REQUIRE(token.type == TBOX_HTML_TOKEN_START_TAG && tbox_script_text_equal(token.text, "script"));
        tbox_html_tokenizer_enter_raw_text(&tokenizer, token.text);
        tbox_html_tokenizer_next(&tokenizer, &token);
        TBOX_TEST_ASSERT(token.type == TBOX_HTML_TOKEN_TEXT && tbox_script_text_equal(token.text, cases[i].text));
        tbox_html_tokenizer_next(&tokenizer, &token);
        if (cases[i].closed) {
            TBOX_TEST_ASSERT(token.type == TBOX_HTML_TOKEN_END_TAG && tbox_string_view_equal_ascii_ci(token.text, tbox_string_view_from_cstr("script")));
            tbox_html_tokenizer_next(&tokenizer, &token);
            TBOX_TEST_ASSERT(token.type == TBOX_HTML_TOKEN_START_TAG && tbox_script_text_equal(token.text, "p"));
        } else TBOX_TEST_ASSERT(token.type == TBOX_HTML_TOKEN_EOF);
        tbox_arena_destroy(&arena);

        for (int mode = 0; mode < 2; mode++) {
            tbox_html_document *doc = mode ? tbox_html_parse_document(cases[i].source, strlen(cases[i].source)) :
                                            tbox_html_parse(cases[i].source, strlen(cases[i].source));
            TBOX_TEST_REQUIRE(doc != NULL);
            const tbox_html_node *root = tbox_html_document_root(doc);
            const tbox_html_node *script = tbox_script_find(root, "script");
            TBOX_TEST_REQUIRE(script != NULL && script->first_child != NULL);
            TBOX_TEST_ASSERT(script->first_child->type == TBOX_HTML_NODE_TEXT);
            TBOX_TEST_ASSERT(tbox_script_text_equal(script->first_child->text.text, cases[i].text));
            TBOX_TEST_ASSERT(script->first_child == script->last_child);
            TBOX_TEST_ASSERT((tbox_script_find(root, "p") != NULL) == cases[i].closed);
            tbox_html_document_destroy(doc);
        }
    }

    /* NUL replacement in data, escaped and double-escaped states. */
    static const char nul_source[] = "<script>a\0<!--b-\0<script>c--\0</script>d</script><p>after";
    tbox_html_document *doc = tbox_html_parse_document(nul_source, sizeof(nul_source) - 1);
    TBOX_TEST_REQUIRE(doc != NULL);
    const tbox_html_node *script = tbox_script_find(tbox_html_document_root(doc), "script");
    TBOX_TEST_REQUIRE(script != NULL && script->first_child != NULL);
    TBOX_TEST_ASSERT(tbox_script_text_equal(script->first_child->text.text,
        "a\xEF\xBF\xBD<!--b-\xEF\xBF\xBD<script>c--\xEF\xBF\xBD</script>d"));
    TBOX_TEST_ASSERT(tbox_script_find(tbox_html_document_root(doc), "p") != NULL);
    tbox_html_document_destroy(doc);
    return failures;
}
