#include <string.h>
#include <tbox/html_parser.h>

#include "base/tbox_string.h"
#include "test_support.h"

static void tbox_recovery_tree(tbox_string_builder *out, const tbox_html_node *node) {
    for (; node != NULL; node = node->next_sibling) {
        if (node->type == TBOX_HTML_NODE_ELEMENT) {
            tbox_string_builder_append_byte(out, '<');
            tbox_string_builder_append_view(out, node->element.tag_name);
            tbox_string_builder_append_byte(out, '>');
            tbox_recovery_tree(out, node->first_child);
            tbox_string_builder_append_view(out, tbox_string_view_from_cstr("</"));
            tbox_string_builder_append_view(out, node->element.tag_name);
            tbox_string_builder_append_byte(out, '>');
        } else if (node->type == TBOX_HTML_NODE_TEXT) {
            tbox_string_builder_append_byte(out, '"');
            tbox_string_builder_append_view(out, node->text.text);
            tbox_string_builder_append_byte(out, '"');
        }
    }
}

static bool tbox_recovery_links(const tbox_html_node *parent, const tbox_html_document *document, size_t *budget) {
    const tbox_html_node *previous = NULL;
    for (const tbox_html_node *child = parent->first_child; child != NULL; child = child->next_sibling) {
        if (*budget == 0 || child->parent != parent || child->prev_sibling != previous || child->owner_document != document) return false;
        (*budget)--;
        if (!tbox_recovery_links(child, document, budget)) return false;
        previous = child;
    }
    return parent->last_child == previous;
}

int tbox_test_html_recovery_run(void) {
    int failures = 0;
    static const struct { const char *html; const char *tree; } cases[] = {
        { "<div>before<table>A<tr><td>B</td></tr>C</table>after</div>",
          "<div>\"beforeAC\"<table><tbody><tr><td>\"B\"</td></tr></tbody></table>\"after\"</div>" },
        { "<div><table><div>X<span>Y</span></div><tr><td>Z</td></tr></table></div>",
          "<div><div>\"X\"<span>\"Y\"</span></div><table><tbody><tr><td>\"Z\"</td></tr></tbody></table></div>" },
        { "<table>A<td>B</td>C</table>", "\"AC\"<table><tbody><tr><td>\"B\"</td></tr></tbody></table>" },
        { "<table> \n<tr><td>X</td></tr> \t</table>", "<table>\" \n\"<tbody><tr><td>\"X\"</td></tr>\" \t\"</tbody></table>" },
        { "<table>&#32;<tr><td>X</td></tr>&#65;</table>", "\"A\"<table>\" \"<tbody><tr><td>\"X\"</td></tr></tbody></table>" },
        { "<table><template><p>kept</p></template><tr><td>cell</table>",
          "<table><template><p>\"kept\"</p></template><tbody><tr><td>\"cell\"</td></tr></tbody></table>" },
        { "<table><tr><td><table>X<tr><td>Y</table></table>",
          "<table><tbody><tr><td>\"X\"<table><tbody><tr><td>\"Y\"</td></tr></tbody></table></td></tr></tbody></table>" },
        { "<table><style>x>y{}</style><script>x < y</script><tr><td>Z</table>",
          "<table><style>\"x>y{}\"</style><script>\"x < y\"</script><tbody><tr><td>\"Z\"</td></tr></tbody></table>" },
        { "<table><input type='hidd&#101;n'><input><tr><td>X</table>",
          "<input></input><table><input></input><tbody><tr><td>\"X\"</td></tr></tbody></table>" },
        { "<table><div>before<tr><td>inside</table>",
          "<div>\"before\"</div><table><tbody><tr><td>\"inside\"</td></tr></tbody></table>" },
        { "<table><colgroup>X<tr><td>Y</table>",
          "\"X\"<table><colgroup></colgroup><tbody><tr><td>\"Y\"</td></tr></tbody></table>" },
        { "<p><b>1<i>2</b>3</i>4</p>", "<p><b>\"1\"<i>\"2\"</i></b><i>\"3\"</i>\"4\"</p>" },
        { "<b>1<p>2</b>3</p>", "<b>\"1\"</b><p><b>\"2\"</b>\"3\"</p>" },
        { "<a>1<div>2<div>3</a>4</div>5</div>",
          "<a>\"1\"</a><div><a>\"2\"</a><div><a>\"3\"</a>\"4\"</div>\"5\"</div>" },
        { "<p>1<s>2<b>3</p>4</s>5</b>", "<p>\"1\"<s>\"2\"<b>\"3\"</b></s></p><s><b>\"4\"</b></s><b>\"5\"</b>" },
        { "<table><b>1<tr><td>2</td></tr>3</table>",
          "<b>\"1\"</b><b>\"3\"</b><table><tbody><tr><td>\"2\"</td></tr></tbody></table>" },
        { "<p><b><b><b><b><p>x", "<p><b><b><b><b></b></b></b></b></p><p><b><b><b>\"x\"</b></b></b></p>" },
        { "<table><tr><td><b>one<td>two</table>three",
          "<table><tbody><tr><td><b>\"one\"</b></td><td>\"two\"</td></tr></tbody></table>\"three\"" },
        { "<template><b>one</template>two", "<template><b>\"one\"</b></template>\"two\"" },
        { "<object><b>one</object>two", "<object><b>\"one\"</b></object>\"two\"" },
        { "<a>one<a>two</a>three", "<a>\"one\"</a><a>\"two\"</a>\"three\"" },
        { "<p><b>bold</p><div><span>continued</span></div>", "<p><b>\"bold\"</b></p><div><b><span>\"continued\"</span></b></div>" },
        { "<p><b>bold</p><textarea>literal</textarea>continued", "<p><b>\"bold\"</b></p><textarea>\"literal\"</textarea><b>\"continued\"</b>" },
        { "<div><p><strong>one</p>\n<p>two</strong>normal</p></div>",
          "<div><p><strong>\"one\"</strong></p><strong>\"\n\"</strong><p><strong>\"two\"</strong>\"normal\"</p></div>" },
        { "<table></body></caption></col></colgroup></html></tbody></td></tfoot></th></thead></tr><td>",
          "<table><tbody><tr><td></td></tr></tbody></table>" },
        { "<table><td></body></caption></col></colgroup></html>foo", "<table><tbody><tr><td>\"foo\"</td></tr></tbody></table>" },
        { "<button>one<button>two", "<button>\"one\"</button><button>\"two\"</button>" },
        { "<p>before<dialog>inside<p>after", "<p>\"before\"</p><dialog>\"inside\"<p>\"after\"</p></dialog>" },
        { "<p>before<summary>inside<p>after", "<p>\"before\"</p><summary>\"inside\"<p>\"after\"</p></summary>" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_html_document *doc = tbox_html_parse(cases[i].html, strlen(cases[i].html));
        TBOX_TEST_REQUIRE(doc != NULL);
        size_t budget = 512;
        TBOX_TEST_REQUIRE(tbox_recovery_links(tbox_html_document_root(doc), doc, &budget));
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder tree;
        tbox_string_builder_init(&tree, &arena, 256);
        tbox_recovery_tree(&tree, tbox_html_document_root(doc)->first_child);
        tbox_string_view result = tbox_string_builder_finish(&tree);
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(result, cases[i].tree), cases[i].html);
        tbox_arena_destroy(&arena);
        tbox_html_document_destroy(doc);
    }
    {
        const char *html = "<p><b id='copy' title='A&amp;B'>X</p>Y";
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        TBOX_TEST_REQUIRE(doc != NULL);
        tbox_html_node *paragraph = tbox_html_document_root(doc)->first_child;
        tbox_html_node *original = paragraph->first_child;
        tbox_html_node *clone = paragraph->next_sibling;
        TBOX_TEST_REQUIRE(original != NULL && clone != NULL && original != clone);
        const tbox_html_attribute *title = tbox_html_node_get_attribute(clone, tbox_string_view_from_cstr("title"));
        TBOX_TEST_REQUIRE(title != NULL);
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(title->value, "A&B"));
        TBOX_TEST_ASSERT(original->element.attributes != clone->element.attributes);
        tbox_html_node_set_attribute(doc, original, tbox_string_view_from_cstr("title"), tbox_string_view_from_cstr("changed"));
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(title->value, "A&B"));
        tbox_html_document_destroy(doc);
    }
    {
        const char *html = "<p><b x='1' y='2'><b y='2' x='1'><b x='1' y='2'><b y='2' x='1'><p>X";
        tbox_html_document *doc = tbox_html_parse(html, strlen(html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *node = tbox_html_document_root(doc)->first_child->next_sibling;
        TBOX_TEST_REQUIRE(node != NULL);
        size_t count = 0;
        for (node = node->first_child; node != NULL && node->type == TBOX_HTML_NODE_ELEMENT; node = node->first_child) count++;
        TBOX_TEST_ASSERT(count == 3); /* attribute order does not bypass Noah's Ark */
        tbox_html_document_destroy(doc);
    }
    static const struct { const char *html; const char *tree; } documents[] = {
        { "", "<html><head></head><body></body></html>" },
        { "<title>Title &amp; &amp;lt;</title><p>one</p><p>two", "<html><head><title>\"Title & &lt;\"</title></head><body><p>\"one\"</p><p>\"two\"</p></body></html>" },
        { "  &#32;word&amp;lt;", "<html><head></head><body>\"word&lt;\"</body></html>" },
        { "<html><head><meta charset='utf-8'><title>Title</title><body><p>Body</p>", "<html><head><meta></meta><title>\"Title\"</title></head><body><p>\"Body\"</p></body></html>" },
        { "<html><head> &#32; text", "<html><head>\"   \"</head><body>\"text\"</body></html>" },
        { "<head></head> <meta name='x'><style>p{color:red}</style><body><p>X</p>", "<html><head><meta></meta><style>\"p{color:red}\"</style></head>\" \"<body><p>\"X\"</p></body></html>" },
        { "<body><p>one</p></body><p>two</p></html><div>three</div>", "<html><head></head><body><p>\"one\"</p><p>\"two\"</p><div>\"three\"</div></body></html>" },
        { "<body><p>one</body>two</html>three", "<html><head></head><body><p>\"onetwothree\"</p></body></html>" },
        { "<div/>tail", "<html><head></head><body><div>\"tail\"</div></body></html>" },
        { "<script/>const s='&amp;';</script><p>X</p>", "<html><head><script>\"const s='&amp;';\"</script></head><body><p>\"X\"</p></body></html>" },
        { "<svg/>after", "<html><head></head><body><svg></svg>\"after\"</body></html>" },
        { "<head><script>unfinished", "<html><head><script>\"unfinished\"</script></head><body></body></html>" },
        { "<head></head><script>unfinished", "<html><head><script>\"unfinished\"</script></head><body></body></html>" },
        { "</div>", "<html><head></head><body></body></html>" },
        { "<html><head></head></html><p>X", "<html><head></head><body><p>\"X\"</p></body></html>" },
        { "<head><template></head><p>X</template>", "<html><head><template><p>\"X\"</p></template></head><body></body></html>" },
        { "<head><noscript><meta name=x><link href=x><style>p{color:red}</style></noscript></head><p>X", "<html><head><noscript><meta></meta><link></link><style>\"p{color:red}\"</style></noscript></head><body><p>\"X\"</p></body></html>" },
        { "<noscript> &#32;X&amp;lt;<p>Y", "<html><head><noscript>\"  \"</noscript></head><body>\"X&lt;\"<p>\"Y\"</p></body></html>" },
        { "<noscript><head><noscript><meta></head></body></div></noscript><title>T</title><p>X", "<html><head><noscript><meta></meta></noscript><title>\"T\"</title></head><body><p>\"X\"</p></body></html>" },
        { "<noscript><p>X</noscript><p>Y", "<html><head><noscript></noscript></head><body><p>\"X\"</p><p>\"Y\"</p></body></html>" },
        { "<noscript></br>X", "<html><head><noscript></noscript></head><body><br></br>\"X\"</body></html>" },
        { "<noscript><style>a<noscript>&amp;</noscript>b</style></noscript><p>X", "<html><head><noscript><style>\"a<noscript>&amp;</noscript>b\"</style></noscript></head><body><p>\"X\"</p></body></html>" },
        { "<noscript><title>T</title><p>X", "<html><head><noscript></noscript><title>\"T\"</title></head><body><p>\"X\"</p></body></html>" },
        { "<noscript><script>raw &amp;</script><p>X", "<html><head><noscript></noscript><script>\"raw &amp;\"</script></head><body><p>\"X\"</p></body></html>" },
        { "<noscript><base href=x><p>X", "<html><head><noscript></noscript><base></base></head><body><p>\"X\"</p></body></html>" },
        { "<noscript><meta>", "<html><head><noscript><meta></meta></noscript></head><body></body></html>" },
        { "<noscript><style>unfinished", "<html><head><noscript><style>\"unfinished\"</style></noscript></head><body></body></html>" },
        { "<body><noscript><p>Fallback</p></noscript><p>X", "<html><head></head><body><noscript><p>\"Fallback\"</p></noscript><p>\"X\"</p></body></html>" },
    };
    for (size_t i = 0; i < sizeof(documents) / sizeof(documents[0]); i++) {
        tbox_html_document *doc = tbox_html_parse_document(documents[i].html, strlen(documents[i].html));
        TBOX_TEST_REQUIRE(doc != NULL);
        size_t budget = 512;
        TBOX_TEST_REQUIRE(tbox_recovery_links(tbox_html_document_root(doc), doc, &budget));
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder tree;
        tbox_string_builder_init(&tree, &arena, 256);
        tbox_recovery_tree(&tree, tbox_html_document_root(doc)->first_child);
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(tbox_string_builder_finish(&tree), documents[i].tree), documents[i].html);
        tbox_arena_destroy(&arena);
        tbox_html_document_destroy(doc);
    }
    {
        const char *html = "<!doctype html><!--before--><p>X</p></body><!--after-body--></html><!--after-html &amp;-->";
        tbox_html_document *doc = tbox_html_parse_document(html, strlen(html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *root = tbox_html_document_root(doc);
        const tbox_html_node *doctype = root->first_child;
        const tbox_html_node *before = doctype->next_sibling;
        const tbox_html_node *element = before->next_sibling;
        TBOX_TEST_REQUIRE(doctype->type == TBOX_HTML_NODE_DOCTYPE && before != NULL && element != NULL);
        TBOX_TEST_ASSERT(before->type == TBOX_HTML_NODE_COMMENT && tbox_string_view_equal_cstr(before->text.text, "before"));
        TBOX_TEST_ASSERT(element->last_child->type == TBOX_HTML_NODE_COMMENT && tbox_string_view_equal_cstr(element->last_child->text.text, "after-body"));
        TBOX_TEST_ASSERT(root->last_child->type == TBOX_HTML_NODE_COMMENT && tbox_string_view_equal_cstr(root->last_child->text.text, "after-html &amp;"));
        tbox_html_document_destroy(doc);
    }
    {
        const char *html = "<html id='first'><html id='second' lang='en'><body class='first'><body class='second' title='A&amp;B'>";
        tbox_html_document *doc = tbox_html_parse_document(html, strlen(html));
        TBOX_TEST_REQUIRE(doc != NULL);
        const tbox_html_node *element = tbox_html_document_root(doc)->first_child;
        const tbox_html_node *body = element->last_child;
        const tbox_html_attribute *id = tbox_html_node_get_attribute(element, tbox_string_view_from_cstr("id"));
        const tbox_html_attribute *lang = tbox_html_node_get_attribute(element, tbox_string_view_from_cstr("lang"));
        const tbox_html_attribute *class = tbox_html_node_get_attribute(body, tbox_string_view_from_cstr("class"));
        const tbox_html_attribute *title = tbox_html_node_get_attribute(body, tbox_string_view_from_cstr("title"));
        TBOX_TEST_ASSERT(id != NULL && tbox_string_view_equal_cstr(id->value, "first"));
        TBOX_TEST_ASSERT(lang != NULL && tbox_string_view_equal_cstr(lang->value, "en"));
        TBOX_TEST_ASSERT(class != NULL && tbox_string_view_equal_cstr(class->value, "first"));
        TBOX_TEST_ASSERT(title != NULL && tbox_string_view_equal_cstr(title->value, "A&B"));
        tbox_html_document_destroy(doc);
    }
    static const struct { const char *context; const char *html; const char *tree; } fragments[] = {
        { "table", "<tr><td>X", "<tbody><tr><td>\"X\"</td></tr></tbody>" },
        { "table", "<td>A<td>B", "<tbody><tr><td>\"A\"</td><td>\"B\"</td></tr></tbody>" },
        { "tbody", "<tr><td>X", "<tr><td>\"X\"</td></tr>" },
        { "tr", "<td>A<td>B", "<td>\"A\"</td><td>\"B\"</td>" },
        { "table", "A<tr><td>B</td></tr>C", "\"AC\"<tbody><tr><td>\"B\"</td></tr></tbody>" },
        { "textarea", "\n<b>&amp;", "\"\n<b>&\"" },
        { "style", "a < b &amp;", "\"a < b &amp;\"" },
        { "body", "<div/>X", "<div>\"X\"</div>" },
        { "select", "<option>A<option>B", "<option>\"A\"</option><option>\"B\"</option>" },
        { "select", "<input><option>A</select><option>B", "<option>\"A\"</option><option>\"B\"</option>" },
        { "div", "<p>A</p><p>B", "<p>\"A\"</p><p>\"B\"</p>" },
        { "b", "<span>X</b>Y", "<span>\"XY\"</span>" },
        { "tr", "<tr><td>X", "<td>\"X\"</td>" },
        { "tbody", "<tbody><tr><td>X", "<tr><td>\"X\"</td></tr>" },
        { "div", "<!doctype html>text", "\"text\"" },
    };
    TBOX_TEST_ASSERT(tbox_html_parse_fragment("", 0, NULL) == NULL);
    for (size_t i = 0; i < sizeof(fragments) / sizeof(fragments[0]); i++) {
        tbox_html_document *source = tbox_html_parse("", 0);
        TBOX_TEST_REQUIRE(source != NULL);
        tbox_html_node *context = tbox_html_element_create(source, tbox_string_view_from_cstr(fragments[i].context));
        tbox_html_node_append_child(context, tbox_html_text_create(source, tbox_string_view_from_cstr("original")));
        uint64_t revision = tbox_html_document_revision(source);
        tbox_html_document *doc = tbox_html_parse_fragment(fragments[i].html, strlen(fragments[i].html), context);
        TBOX_TEST_ASSERT(tbox_html_document_revision(source) == revision);
        TBOX_TEST_ASSERT(context->first_child == context->last_child && tbox_string_view_equal_cstr(context->first_child->text.text, "original"));
        TBOX_TEST_ASSERT(tbox_html_parse_fragment("", 0, tbox_html_document_root(source)) == NULL);
        tbox_html_document_destroy(source); /* no borrowed context strings */
        TBOX_TEST_REQUIRE(doc != NULL);
        size_t budget = 512;
        TBOX_TEST_REQUIRE(tbox_recovery_links(tbox_html_document_root(doc), doc, &budget));
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder tree;
        tbox_string_builder_init(&tree, &arena, 256);
        tbox_recovery_tree(&tree, tbox_html_document_root(doc)->first_child);
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(tbox_string_builder_finish(&tree), fragments[i].tree), fragments[i].context);
        tbox_arena_destroy(&arena);
        tbox_html_document_destroy(doc);
    }
    /* Exercise interactions between adoption, table scopes and document
     * states with deterministic malformed input. Validate topology and
     * ownership even when a particular recovery has several valid-looking
     * renderings; cycles or stale sibling pointers must never survive. */
    static const char *const tokens[] = {
        "x", " ", "&amp;", "<b>", "</b>", "<i>", "</i>", "<a>", "</a>", "<p>", "</p>", "<div>", "</div>",
        "<table>", "</table>", "<tbody>", "</tbody>", "<tr>", "</tr>", "<td>", "</td>", "<caption>", "</caption>",
        "<template>", "</template>", "<button>", "</button>", "<object>", "</object>", "<head>", "</head>",
        "<body>", "</body>", "<html>", "</html>", "<noscript>", "</noscript>", "<style>", "</style>", "<textarea>", "</textarea>", "<select>", "</select>",
    };
    uint32_t random = UINT32_C(0x418FA736);
    for (size_t sample = 0; sample < 256; sample++) {
        tbox_arena arena = tbox_arena_create(0);
        tbox_string_builder input;
        tbox_string_builder_init(&input, &arena, 512);
        for (size_t i = 0; i < 64; i++) {
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            tbox_string_builder_append_view(&input, tbox_string_view_from_cstr(tokens[(random >> 12) % (sizeof(tokens) / sizeof(tokens[0]))]));
        }
        tbox_string_view html = tbox_string_builder_finish(&input);
        for (size_t mode = 0; mode < 2; mode++) {
            tbox_html_document *doc = mode == 0 ? tbox_html_parse(html.data, html.size) : tbox_html_parse_document(html.data, html.size);
            TBOX_TEST_REQUIRE(doc != NULL);
            size_t budget = 8192;
            TBOX_TEST_REQUIRE(tbox_recovery_links(tbox_html_document_root(doc), doc, &budget));
            tbox_html_document_destroy(doc);
        }
        tbox_arena_destroy(&arena);
    }
    return failures;
}
