#include <string.h>
#include <tbox/html_parser.h>

#include "base/tbox_string.h"
#include "test_support.h"

static const tbox_html_node *tbox_optional_id(const tbox_html_node *node, const char *id) {
    for (; node != NULL; node = node->next_sibling) {
        const tbox_html_attribute *attr = tbox_html_node_get_attribute(node, tbox_string_view_from_cstr("id"));
        if (attr != NULL && tbox_string_view_equal_cstr(attr->value, id)) return node;
        const tbox_html_node *child = tbox_optional_id(node->first_child, id);
        if (child != NULL) return child;
    }
    return NULL;
}

int tbox_test_html_optional_run(void) {
    int failures = 0;
    static const struct { const char *html; const char *child; const char *parent; } cases[] = {
        { "<table><thead><tr id='row'><th>A<th id='second'>B<tbody><tr><td>C</table>", "second", "row" },
        { "<table id='table'><thead><tr><th>A<tbody id='body'><tr><td>B</table>", "body", "table" },
        { "<table><tbody id='body'><tr><td>A<tr id='row'><td>B</table>", "row", "body" },
        { "<table><tr id='row'><td>A<th id='cell'>B</table>", "cell", "row" },
        { "<table><tr id='outer'><td><table><tr><td>X<tr><td>Y</table><td id='cell'>Z</table>", "cell", "outer" },
        { "<table><tr id='outer'><td><template><tr><td>X<tr><td>Y</template><td id='cell'>Z</table>", "cell", "outer" },
        { "<dl id='list'><dt>Term<dd>Description<dt id='term'>Other<dd>More</dl>", "term", "list" },
        { "<dl id='list'><dd><dl><dt>Nested<dd>Inner</dl><dt id='term'>Outer</dl>", "term", "list" },
        { "<select id='select'><option>A<option id='option'>B</select>", "option", "select" },
        { "<select id='select'><optgroup><option>A<optgroup id='group'><option>B</select>", "group", "select" },
        { "<select><optgroup id='group'><option>A<option id='option'>B</select>", "option", "group" },
        { "<datalist id='list'><option>A<option id='option'>B</datalist>", "option", "list" },
        { "<ruby id='ruby'>Base<rt>A<rp id='fallback'>(</ruby>", "fallback", "ruby" },
        { "<p id='paragraph'><button id='button'><div id='block'>Text</div></button></p>", "block", "button" },
        { "<table id='table'><caption>Title<tr id='row'><td>Cell</table>", "row", "implicit" },
        { "<table><colgroup><col><tr id='row'><td id='cell'>Cell</table>", "cell", "row" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_html_document *doc = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *root = tbox_html_document_root(doc);
        const tbox_html_node *child = tbox_optional_id(root, cases[i].child);
        const tbox_html_node *parent = tbox_optional_id(root, cases[i].parent);
        if (strcmp(cases[i].parent, "implicit") == 0 && child != NULL) {
            parent = child->parent;
            TBOX_TEST_ASSERT(parent != NULL && tbox_string_view_equal_cstr(parent->element.tag_name, "tbody"));
            TBOX_TEST_ASSERT(parent != NULL && parent->parent == tbox_optional_id(root, "table"));
        }
        TBOX_TEST_ASSERT_MSG(child != NULL && parent != NULL && child->parent == parent, cases[i].html);
        tbox_html_document_destroy(doc);
    }
    {
        const char *html = "\xef\xbb\xbf<p title='a\rb\r\nc'>x\ry\r\nz</p>";
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *p = tbox_html_document_root(doc)->first_child;
        TBOX_TEST_REQUIRE(p != NULL && p->type == TBOX_HTML_NODE_ELEMENT && p->first_child != NULL);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(p->first_child->text.text, "x\ny\nz"));
        const tbox_html_attribute *title = tbox_html_node_get_attribute(p, tbox_string_view_from_cstr("title"));
        TBOX_TEST_ASSERT(title != NULL && tbox_string_view_equal_cstr(title->value, "a\nb\nc"));
        tbox_html_document_destroy(doc);
    }
    {
        const char *html = "<textarea>\n&lt;b&gt;<b>&amp;</TEXTAREA><title>A < B &amp; C</title><p>After</p>";
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *area = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *title = area->next_sibling;
        TBOX_TEST_REQUIRE(area->first_child != NULL && title != NULL && title->first_child != NULL);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(area->first_child->text.text, "<b><b>&"));
        TBOX_TEST_ASSERT(area->first_child == area->last_child);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(title->first_child->text.text, "A < B & C"));
        TBOX_TEST_ASSERT(title->next_sibling != NULL && tbox_string_view_equal_cstr(title->next_sibling->element.tag_name, "p"));
        tbox_html_document_destroy(doc);
    }
    return failures;
}
