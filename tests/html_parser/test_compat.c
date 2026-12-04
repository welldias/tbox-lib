#include <string.h>
#include <tbox/html_parser.h>

#include "base/tbox_string.h"
#include "html_parser/tbox_html_tokenizer.h"
#include "test_support.h"

static const tbox_html_node *tbox_compat_find(const tbox_html_node *node, const char *tag) {
    for (; node != NULL; node = node->next_sibling) {
        if (node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_cstr(node->element.tag_name, tag)) return node;
        const tbox_html_node *child = tbox_compat_find(node->first_child, tag);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_html_compat_run(void) {
    int failures = 0;
    static const struct { const char *html; tbox_html_compat_mode mode; } cases[] = {
        { "<!doctype html>", TBOX_HTML_NO_QUIRKS },
        { " \n<!--before--><!DOCTYPE HTML>", TBOX_HTML_NO_QUIRKS },
        { "<!doctypehtml>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html SYSTEM 'about:legacy-compat'>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html SYSTEM 'anything'>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD HTML 4.01//EN' 'strict.dtd'>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD XHTML 1.0 Strict//EN' 'strict.dtd'>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD XHTML 1.0 Transitional//EN' 'loose.dtd'>", TBOX_HTML_LIMITED_QUIRKS },
        { "<!doctype html PUBLIC '-//w3c//dtd xhtml 1.0 frameset//en'>", TBOX_HTML_LIMITED_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN' 'loose.dtd'>", TBOX_HTML_LIMITED_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD HTML 4.01 Frameset//EN' 'frameset.dtd'>", TBOX_HTML_LIMITED_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN'>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN' ''>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC '-//IETF//DTD HTML 2.0//EN'>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC '-//Microsoft//DTD Internet Explorer 3.0 Tables//EN'>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC 'hTmL'>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC 'HTML extra'>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html SYSTEM 'HTTP://WWW.IBM.COM/data/dtd/v11/ibmxhtml1-transitional.dtd'>", TBOX_HTML_QUIRKS },
        { "<!doctype HTML PUBLIC\"\"''>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html SYSTEM '' junk>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html SYSTEM '' junk", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html PUBLIC '' junk>", TBOX_HTML_QUIRKS },
        { "<!doctype html SYSTEM ''", TBOX_HTML_QUIRKS },
        { "<!doctype html SYSTEM 'unfinished>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC 'unfinished>", TBOX_HTML_QUIRKS },
        { "<!doctype html PUBLIC missing-quotes>", TBOX_HTML_QUIRKS },
        { "<!doctype html unexpected>", TBOX_HTML_QUIRKS },
        { "<!doctype>", TBOX_HTML_QUIRKS },
        { "<!doctype html", TBOX_HTML_QUIRKS },
        { "<!doctype svg>", TBOX_HTML_QUIRKS },
        { "", TBOX_HTML_QUIRKS },
        { "<!--only-comment-->", TBOX_HTML_QUIRKS },
        { "<html><!doctype html>", TBOX_HTML_QUIRKS },
        { "</div><!doctype html>", TBOX_HTML_QUIRKS },
        { "<!doctype html><!doctype invalid>", TBOX_HTML_NO_QUIRKS },
        { "<!doctype html PUBLIC '-//W3C//DTD XHTML 1.0 Transitional//EN'><!doctype html>", TBOX_HTML_LIMITED_QUIRKS },
    };
    TBOX_TEST_ASSERT(tbox_html_document_compat_mode(NULL) == TBOX_HTML_NO_QUIRKS);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_html_document *doc = tbox_html_parse_document(cases[i].html, strlen(cases[i].html));
        TBOX_TEST_REQUIRE(doc != NULL);
        TBOX_TEST_ASSERT_MSG(tbox_html_document_compat_mode(doc) == cases[i].mode, cases[i].html);
        tbox_html_node *context = tbox_html_element_create(doc, tbox_string_view_from_cstr("div"));
        const char *markup = "<p>before<table><tr><td>cell</table>after";
        tbox_html_document *fragment = tbox_html_parse_fragment(markup, strlen(markup), context);
        TBOX_TEST_REQUIRE(fragment != NULL);
        /* Mode and strings are independent of the original context owner. */
        tbox_html_document_destroy(doc);
        TBOX_TEST_ASSERT(tbox_html_document_compat_mode(fragment) == cases[i].mode);
        const tbox_html_node *table = tbox_compat_find(tbox_html_document_root(fragment), "table");
        TBOX_TEST_REQUIRE(table != NULL && table->parent != NULL);
        TBOX_TEST_ASSERT((table->parent->type == TBOX_HTML_NODE_ELEMENT &&
            tbox_string_view_equal_cstr(table->parent->element.tag_name, "p")) == (cases[i].mode == TBOX_HTML_QUIRKS));
        tbox_html_document_destroy(fragment);

        doc = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        TBOX_TEST_REQUIRE(doc != NULL);
        TBOX_TEST_ASSERT(tbox_html_document_compat_mode(doc) == TBOX_HTML_NO_QUIRKS);
        tbox_html_document_destroy(doc);
    }
    for (int mode = 0; mode < 2; mode++) {
        const char *markup = mode ? "<!doctype html><p>A<table><tr><td>B</table>C" : "<p>A<table><tr><td>B</table>C";
        tbox_html_document *doc = tbox_html_parse_document(markup, strlen(markup));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *table = tbox_compat_find(tbox_html_document_root(doc), "table");
        TBOX_TEST_REQUIRE(table != NULL && table->parent != NULL);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(table->parent->element.tag_name, mode ? "body" : "p"));
        /* Inserting a DOCTYPE later cannot change the chosen mode. */
        tbox_html_node *doctype = tbox_html_node_create(doc, TBOX_HTML_NODE_DOCTYPE);
        tbox_html_node_append_child((tbox_html_node *)tbox_html_document_root(doc), doctype);
        TBOX_TEST_ASSERT(tbox_html_document_compat_mode(doc) == (mode ? TBOX_HTML_NO_QUIRKS : TBOX_HTML_QUIRKS));
        tbox_html_document_destroy(doc);
    }
    /* Identifiers have quotes but no entity expansion, and empty values
     * differ from missing identifiers. NUL replacement belongs to tokens. */
    static const char source[] = "<!DOCTYPE html PUBLIC 'A&amp;\0B' ''><p>next";
    tbox_arena arena = tbox_arena_create(0);
    tbox_html_tokenizer tokenizer;
    tbox_html_token token;
    tbox_html_tokenizer_init(&tokenizer, source, sizeof(source) - 1, &arena);
    tbox_html_tokenizer_next(&tokenizer, &token);
    TBOX_TEST_ASSERT(token.type == TBOX_HTML_TOKEN_DOCTYPE && !token.force_quirks);
    TBOX_TEST_ASSERT(token.public_identifier_present && token.system_identifier_present);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(token.public_identifier, "A&amp;\xEF\xBF\xBD" "B"));
    TBOX_TEST_ASSERT(token.system_identifier.size == 0);
    tbox_html_tokenizer_next(&tokenizer, &token);
    TBOX_TEST_ASSERT(token.type == TBOX_HTML_TOKEN_START_TAG && !token.public_identifier_present && !token.system_identifier_present);
    tbox_arena_destroy(&arena);
    return failures;
}
