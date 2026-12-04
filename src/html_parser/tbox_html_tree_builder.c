#include "tbox_html_tree_builder.h"

#include "base/tbox_string.h"
#include "tbox_html_entities.h"
#include "tbox_html_node.h"

/* HTML5 "in body" insertion-mode list of start tags that implicitly close an
 * open <p> -- includes "li" (opening an <li> also closes an open <p>, on top
 * of separately closing an open <li>, see tbox_html_tree_builder_handle_start_tag). */
static const char *const tbox_html_p_closing_tags[] = {
    "address", "article", "aside", "blockquote", "details", "dialog", "div", "dl", "fieldset", "figcaption", "figure", "footer", "form",
    "h1",      "h2",      "h3",    "h4",         "h5",      "h6",  "header", "hgroup", "hr", "li", "main", "menu",
    "nav",     "ol",      "p",     "pre",        "search", "section", "summary", "table", "ul",
};

void tbox_html_tree_builder_init(tbox_html_tree_builder *builder, const char *input, size_t length, tbox_html_document *document) {
    builder->document = document;
    builder->foster_parenting = false;
    builder->document_mode = false;
    builder->text_decoded = false;
    builder->redirect_to_head = false;
    builder->mode = TBOX_HTML_INITIAL;
    builder->html = builder->head = builder->body = NULL;
    builder->fragment_context = NULL;
    tbox_html_tokenizer_init(&builder->tokenizer, input, length, &document->arena);
    tbox_vector_init(&builder->open_elements, &document->arena, sizeof(tbox_html_node *), 0);
    tbox_vector_init(&builder->active_formatting, &document->arena, sizeof(tbox_html_formatting_entry), 0);
}

void tbox_html_tree_builder_push(tbox_html_tree_builder *builder, tbox_html_node *node) {
    tbox_html_node **slot = tbox_vector_push(&builder->open_elements);
    *slot                 = node;
    tbox_html_tree_builder_formatting_mark(builder, node);
}

tbox_html_node *tbox_html_tree_builder_top(tbox_html_tree_builder *builder) {
    size_t length = tbox_vector_length(&builder->open_elements);
    return *(tbox_html_node **)tbox_vector_at(&builder->open_elements, length - 1);
}

static bool tbox_html_tree_builder_find_matching(tbox_html_tree_builder *builder, tbox_string_view name, size_t *out_index) {
    size_t length = tbox_vector_length(&builder->open_elements);
    for (size_t i = length; i-- > 0;) {
        const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
        if (node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_ascii_ci(node->element.tag_name, name)) {
            *out_index = i;
            return true;
        }
    }
    return false;
}

static bool tbox_html_tree_builder_tag_in(tbox_string_view tag, const char *const *names, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (tbox_string_view_equal_cstr(tag, names[i])) return true;
    return false;
}

/* Close the nearest target only in its own scope. A nested table/list or
 * template must never cause an outer row/item to be popped. */
static void tbox_html_tree_builder_close_scoped(tbox_html_tree_builder *builder,
    const char *const *targets, size_t target_count, const char *const *boundaries, size_t boundary_count) {
    for (size_t i = builder->open_elements.length; i-- > 1;) {
        const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
        tbox_string_view tag = node->element.tag_name;
        if (tbox_html_tree_builder_tag_in(tag, targets, target_count)) {
            if (node == builder->fragment_context) return;
            tbox_html_tree_builder_pop_to(builder, i);
            return;
        }
        if (tbox_html_tree_builder_tag_in(tag, boundaries, boundary_count)) return;
    }
}

static void tbox_html_tree_builder_close_optional(tbox_html_tree_builder *builder, tbox_string_view tag) {
    static const char *const cells[] = { "td", "th" };
    static const char *const rows[] = { "tr" };
    static const char *const groups[] = { "thead", "tbody", "tfoot" };
    static const char *const cell_scope[] = { "tr", "table", "thead", "tbody", "tfoot", "template" };
    static const char *const row_scope[] = { "table", "thead", "tbody", "tfoot", "template" };
    static const char *const table_scope[] = { "table", "template" };
    static const char *const definitions[] = { "dt", "dd" };
    static const char *const definition_scope[] = { "dl", "table", "template", "select" };
    static const char *const options[] = { "option" };
    static const char *const option_scope[] = { "select", "datalist", "optgroup", "template" };
    static const char *const optgroups[] = { "optgroup" };
    static const char *const select_scope[] = { "select", "datalist", "template" };
    static const char *const annotations[] = { "rt", "rp" };
    static const char *const ruby_scope[] = { "ruby", "template" };
    static const char *const table_headers[] = { "caption", "colgroup" };
    static const char *const header_scope[] = { "table", "td", "th", "template" };

    if (tbox_html_tree_builder_tag_in(tag, cells, 2) || tbox_string_view_equal_cstr(tag, "tr") ||
        tbox_html_tree_builder_tag_in(tag, groups, 3) || tbox_html_tree_builder_tag_in(tag, table_headers, 2))
        tbox_html_tree_builder_close_scoped(builder, table_headers, 2, header_scope, 4);

    if (tbox_html_tree_builder_tag_in(tag, cells, 2))
        tbox_html_tree_builder_close_scoped(builder, cells, 2, cell_scope, 6);
    else if (tbox_string_view_equal_cstr(tag, "tr"))
        tbox_html_tree_builder_close_scoped(builder, rows, 1, row_scope, 5);
    else if (tbox_html_tree_builder_tag_in(tag, groups, 3))
        tbox_html_tree_builder_close_scoped(builder, groups, 3, table_scope, 2);
    else if (tbox_html_tree_builder_tag_in(tag, definitions, 2))
        tbox_html_tree_builder_close_scoped(builder, definitions, 2, definition_scope, 4);
    else if (tbox_string_view_equal_cstr(tag, "option"))
        tbox_html_tree_builder_close_scoped(builder, options, 1, option_scope, 4);
    else if (tbox_string_view_equal_cstr(tag, "optgroup")) {
        tbox_html_tree_builder_close_scoped(builder, options, 1, option_scope, 4);
        tbox_html_tree_builder_close_scoped(builder, optgroups, 1, select_scope, 3);
    } else if (tbox_html_tree_builder_tag_in(tag, annotations, 2))
        tbox_html_tree_builder_close_scoped(builder, annotations, 2, ruby_scope, 2);
}

static void tbox_html_tree_builder_insert_implicit(tbox_html_tree_builder *builder, const char *tag) {
    tbox_html_node *node = tbox_html_element_create(builder->document, tbox_string_view_from_cstr(tag));
    tbox_html_node_append_child(tbox_html_tree_builder_top(builder), node);
    tbox_html_tree_builder_push(builder, node);
}

/* In table context, omitted row groups/rows are real DOM elements. Outside
 * a table, keep fragment roots such as <tr> usable by control templates. */
static void tbox_html_tree_builder_prepare_table(tbox_html_tree_builder *builder, tbox_string_view tag) {
    bool row = tbox_string_view_equal_cstr(tag, "tr");
    bool cell = tbox_string_view_equal_cstr(tag, "td") || tbox_string_view_equal_cstr(tag, "th");
    bool col = tbox_string_view_equal_cstr(tag, "col");
    if (!row && !cell && !col) return;
    const tbox_html_node *current = tbox_html_tree_builder_top(builder);
    if (current->type != TBOX_HTML_NODE_ELEMENT) return;
    tbox_string_view top = current->element.tag_name;
    if (col) {
        if (tbox_string_view_equal_cstr(top, "table"))
            tbox_html_tree_builder_insert_implicit(builder, "colgroup");
        return;
    }
    if (tbox_string_view_equal_cstr(top, "table")) {
        tbox_html_tree_builder_insert_implicit(builder, "tbody");
        top = tbox_html_tree_builder_top(builder)->element.tag_name;
    }
    if (cell && (tbox_string_view_equal_cstr(top, "tbody") || tbox_string_view_equal_cstr(top, "thead") || tbox_string_view_equal_cstr(top, "tfoot")))
        tbox_html_tree_builder_insert_implicit(builder, "tr");
}

static bool tbox_html_tree_builder_table_token(tbox_html_tree_builder *builder, const tbox_html_token *token, tbox_string_view tag) {
    if (!tbox_html_tree_builder_in_table(builder)) return true;
    bool cell = tbox_string_view_equal_cstr(tag, "td") || tbox_string_view_equal_cstr(tag, "th");
    bool row = tbox_string_view_equal_cstr(tag, "tr");
    bool col = tbox_string_view_equal_cstr(tag, "col");
    static const char *const structural[] = { "caption", "colgroup", "tbody", "thead", "tfoot", "table" };
    if (cell || row || col || tbox_html_tree_builder_tag_in(tag, structural, 6)) {
        for (size_t i = builder->open_elements.length; i-- > 1;) {
            const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
            bool stop = tbox_html_tree_builder_tag(node, "table") ||
                (cell && tbox_html_tree_builder_tag(node, "tr")) ||
                ((cell || row) && (tbox_html_tree_builder_tag(node, "tbody") || tbox_html_tree_builder_tag(node, "thead") || tbox_html_tree_builder_tag(node, "tfoot"))) ||
                (col && tbox_html_tree_builder_tag(node, "colgroup"));
            if (stop) {
                if (node == builder->fragment_context && tbox_string_view_equal_cstr(tag, "table")) return false;
                tbox_html_tree_builder_pop_to(builder, tbox_string_view_equal_cstr(tag, "table") ? i : i + 1);
                break;
            }
        }
        return true;
    }
    static const char *const accepted[] = { "style", "script", "template", "form" };
    if (tbox_html_tree_builder_tag_in(tag, accepted, 4)) return true;
    if (tbox_string_view_equal_cstr(tag, "input")) {
        for (size_t i = 0; i < token->attribute_count; i++)
            if (tbox_string_view_equal_ascii_ci(token->attributes[i].name, tbox_string_view_from_cstr("type")) &&
                tbox_string_view_equal_ascii_ci(tbox_html_decode_attribute_entities(&builder->document->arena, token->attributes[i].value), tbox_string_view_from_cstr("hidden"))) return true;
    }
    builder->foster_parenting = true;
    return true;
}

/* An open <li> that a new <li> implicitly closes: the nearest one, but
 * only within its own list -- the search stops at a list or another
 * scope boundary (HTML5 "list item scope"), so a nested list's first <li>
 * doesn't close the outer item. */
static bool tbox_html_tree_builder_find_open_li(tbox_html_tree_builder *builder, size_t *out_index) {
    static const char *const boundaries[] = { "ul", "ol", "menu", "table", "td", "th", "caption", "button", "template" };
    size_t length = tbox_vector_length(&builder->open_elements);
    for (size_t i = length; i-- > 0;) {
        const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
        if (node->type != TBOX_HTML_NODE_ELEMENT)
            continue;
        if (tbox_string_view_equal_cstr(node->element.tag_name, "li")) {
            *out_index = i;
            return true;
        }
        for (size_t b = 0; b < sizeof(boundaries) / sizeof(boundaries[0]); b++)
            if (tbox_string_view_equal_cstr(node->element.tag_name, boundaries[b]))
                return false;
    }
    return false;
}

static tbox_string_view tbox_html_tree_builder_copy(tbox_html_document *document, tbox_string_view view) {
    tbox_string_builder builder;
    tbox_string_builder_init(&builder, &document->arena, view.size);
    tbox_string_builder_append_view(&builder, view);
    return tbox_string_builder_finish(&builder);
}

static tbox_string_view tbox_html_tree_builder_copy_decoded(tbox_html_document *document, tbox_string_view view) {
    return tbox_html_decode_entities(&document->arena, view);
}

static bool tbox_html_tree_builder_is_raw_text_parent(const tbox_html_node *top) {
    return top->type == TBOX_HTML_NODE_ELEMENT &&
           (tbox_string_view_equal_cstr(top->element.tag_name, "script") || tbox_string_view_equal_cstr(top->element.tag_name, "style") ||
            tbox_string_view_equal_cstr(top->element.tag_name, "iframe"));
}

static void tbox_html_tree_builder_handle_leaf(tbox_html_tree_builder *builder, tbox_html_node_type type, tbox_string_view content, tbox_html_node *top,
                                                tbox_string_view (*copy_fn)(tbox_html_document *, tbox_string_view)) {
    tbox_html_node *node = tbox_html_node_create(builder->document, type);
    node->text.text      = copy_fn(builder->document, content);
    if (type == TBOX_HTML_NODE_TEXT) {
        if (tbox_html_tree_builder_tag(top, "colgroup") && !tbox_html_tree_builder_space(node->text.text)) {
            tbox_html_tree_builder_pop_to(builder, builder->open_elements.length - 1);
            top = tbox_html_tree_builder_top(builder);
        }
        builder->foster_parenting = tbox_html_tree_builder_in_table(builder) && !tbox_html_tree_builder_space(node->text.text);
        if (tbox_html_tree_builder_html_context(builder) && !tbox_html_tree_builder_is_raw_text_parent(top) &&
            !tbox_html_tree_builder_tag(top, "textarea") && !tbox_html_tree_builder_tag(top, "title") &&
            (!tbox_html_tree_builder_in_table(builder) || builder->foster_parenting)) {
            tbox_html_tree_builder_reconstruct(builder);
            top = tbox_html_tree_builder_top(builder);
        }
    }
    tbox_html_tree_builder_insert(builder, node, top);
}

static bool tbox_html_tree_builder_is_p_closing_tag(tbox_string_view tag_name) {
    for (size_t i = 0; i < sizeof(tbox_html_p_closing_tags) / sizeof(tbox_html_p_closing_tags[0]); i++) {
        if (tbox_string_view_equal_cstr(tag_name, tbox_html_p_closing_tags[i])) {
            return true;
        }
    }
    return false;
}

void tbox_html_tree_builder_start(tbox_html_tree_builder *builder, const tbox_html_token *token) {
    tbox_html_document *document = builder->document;

    tbox_string_view tag_name = tbox_string_copy_lower_ascii(&document->arena, token->text);
    if (tbox_html_tree_builder_top(builder) == builder->fragment_context &&
        tbox_string_view_equal(tag_name, builder->fragment_context->element.tag_name)) {
        static const char *const outer_table[] = { "table", "tbody", "thead", "tfoot", "tr" };
        if (tbox_html_tree_builder_tag_in(tag_name, outer_table, sizeof(outer_table) / sizeof(outer_table[0]))) return;
    }
    if (tbox_html_tree_builder_tag(builder->fragment_context, "select") &&
        (tbox_string_view_equal_cstr(tag_name, "select") || tbox_string_view_equal_cstr(tag_name, "input"))) return;

    if (tbox_html_tree_builder_tag(tbox_html_tree_builder_top(builder), "colgroup") &&
        !tbox_string_view_equal_cstr(tag_name, "col") && !tbox_string_view_equal_cstr(tag_name, "template"))
        tbox_html_tree_builder_pop_to(builder, builder->open_elements.length - 1);

    if (!tbox_html_tree_builder_table_token(builder, token, tag_name)) return;

    if (tbox_html_tree_builder_is_p_closing_tag(tag_name) &&
        !(document->compat_mode == TBOX_HTML_QUIRKS && tbox_string_view_equal_cstr(tag_name, "table"))) {
        static const char *const paragraphs[] = { "p" };
        static const char *const scope[] = { "html", "table", "td", "th", "caption", "button", "template", "object" };
        tbox_html_tree_builder_close_scoped(builder, paragraphs, 1, scope, 8);
    }

    tbox_html_tree_builder_close_optional(builder, tag_name);
    tbox_html_tree_builder_prepare_table(builder, tag_name);

    size_t li_index;
    if (tbox_string_view_equal_cstr(tag_name, "li") && tbox_html_tree_builder_find_open_li(builder, &li_index)) {
        tbox_html_tree_builder_pop_to(builder, li_index);
    }
    if (tbox_string_view_equal_cstr(tag_name, "button")) {
        static const char *const buttons[] = { "button" };
        static const char *const scope[] = { "html", "table", "td", "th", "caption", "object", "select", "template" };
        tbox_html_tree_builder_close_scoped(builder, buttons, 1, scope, sizeof(scope) / sizeof(scope[0]));
    }

    tbox_html_tree_builder_formatting_start(builder, tag_name);

    tbox_html_node *top = tbox_html_tree_builder_top(builder);

    tbox_html_node *node = tbox_html_node_create(document, TBOX_HTML_NODE_ELEMENT);

    node->element.tag_name = tag_name;

    bool is_void               = tbox_html_is_void_element(tag_name);
    bool foreign = tbox_string_view_equal_cstr(tag_name, "svg") || tbox_string_view_equal_cstr(tag_name, "math") || !tbox_html_tree_builder_html_context(builder);
    node->element.self_closing = is_void || (token->self_closing && ((!builder->document_mode && builder->fragment_context == NULL) || foreign));

    tbox_vector attributes;
    tbox_vector_init(&attributes, &document->arena, sizeof(tbox_html_attribute), token->attribute_count);

    for (size_t i = 0; i < token->attribute_count; i++) {
        const tbox_html_token_attribute *source = &token->attributes[i];
        tbox_string_view name                   = tbox_string_copy_lower_ascii(&document->arena, source->name);

        bool duplicate = false;
        for (size_t j = 0; j < tbox_vector_length(&attributes); j++) {
            const tbox_html_attribute *existing = tbox_vector_at(&attributes, j);
            if (tbox_string_view_equal(existing->name, name)) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            continue;
        }

        tbox_html_attribute *attribute = tbox_vector_push(&attributes);
        attribute->name                = name;
        attribute->value               = tbox_html_decode_attribute_entities(&document->arena, source->value);
    }

    node->element.attributes      = attributes.data;
    node->element.attribute_count = attributes.length;

    tbox_html_tree_builder_insert(builder, node, top);

    if (!node->element.self_closing) {
        tbox_html_tree_builder_push(builder, node);
        tbox_html_tree_builder_formatting_add(builder, node);
    }

    if (!node->element.self_closing && (tbox_string_view_equal_cstr(tag_name, "script") || tbox_string_view_equal_cstr(tag_name, "style") ||
        tbox_string_view_equal_cstr(tag_name, "textarea") || tbox_string_view_equal_cstr(tag_name, "title") ||
        tbox_string_view_equal_cstr(tag_name, "iframe"))) {
        tbox_html_tokenizer_enter_raw_text(&builder->tokenizer, tag_name);
    }
}

/* Scope checks for structural end tags prevent an orphan </body>, </td>
 * or </tr> from closing an ancestor across a nested table or template. */
static bool tbox_html_tree_builder_end_in_scope(tbox_html_tree_builder *builder, tbox_string_view subject) {
    bool cell = tbox_string_view_equal_cstr(subject, "td") || tbox_string_view_equal_cstr(subject, "th");
    bool table = tbox_string_view_equal_cstr(subject, "table");
    bool document = tbox_string_view_equal_cstr(subject, "body") || tbox_string_view_equal_cstr(subject, "html");
    static const char *const structural[] = { "tr", "tbody", "thead", "tfoot", "caption", "colgroup", "p", "head", "object", "applet", "marquee" };
    if (!cell && !table && !document && !tbox_html_tree_builder_tag_in(subject, structural, sizeof(structural) / sizeof(structural[0]))) return true;
    for (size_t i = builder->open_elements.length; i-- > 1;) {
        const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
        if ((document && tbox_html_tree_builder_tag(node, "body")) ||
            (tbox_string_view_equal_cstr(subject, "html") && tbox_html_tree_builder_tag(node, "html")) ||
            (!document && tbox_string_view_equal(node->element.tag_name, subject))) return true;
        bool ordinary_scope = tbox_string_view_equal_cstr(subject, "p") || tbox_string_view_equal_cstr(subject, "object") ||
            tbox_string_view_equal_cstr(subject, "applet") || tbox_string_view_equal_cstr(subject, "marquee");
        if (tbox_html_tree_builder_tag(node, "template") || tbox_html_tree_builder_tag(node, "html") ||
            (!table && tbox_html_tree_builder_tag(node, "table")) ||
            (cell && tbox_html_tree_builder_tag(node, "tr")) ||
            (ordinary_scope && (tbox_html_tree_builder_tag(node, "caption") || tbox_html_tree_builder_tag(node, "td") ||
                tbox_html_tree_builder_tag(node, "th") || tbox_html_tree_builder_tag(node, "object") ||
                tbox_html_tree_builder_tag(node, "select") ||
                (tbox_string_view_equal_cstr(subject, "p") && tbox_html_tree_builder_tag(node, "button")))) ||
            (document && (tbox_html_tree_builder_tag(node, "td") || tbox_html_tree_builder_tag(node, "th") ||
                          tbox_html_tree_builder_tag(node, "select") || tbox_html_tree_builder_tag(node, "object")))) return false;
    }
    return false;
}

tbox_html_node *tbox_html_tree_builder_run(tbox_html_tree_builder *builder) {
    tbox_html_document *document  = builder->document;
    tbox_html_node *document_node = tbox_html_node_create(document, TBOX_HTML_NODE_DOCUMENT);

    document->root = document_node;

    tbox_html_tree_builder_push(builder, document_node);
    if (builder->fragment_context != NULL) {
        tbox_html_node *context = builder->fragment_context;
        tbox_html_node_append_child(document_node, context);
        tbox_html_tree_builder_push(builder, context);
        if (tbox_html_tree_builder_is_raw_text_parent(context) || tbox_html_tree_builder_tag(context, "textarea") || tbox_html_tree_builder_tag(context, "title"))
            tbox_html_tokenizer_enter_raw_text(&builder->tokenizer, context->element.tag_name);
    }

    tbox_html_token token;
    while (tbox_html_tokenizer_next(&builder->tokenizer, &token)) {
        builder->foster_parenting = false;
        builder->text_decoded = false;
        if (builder->document_mode && !tbox_html_tree_builder_document_token(builder, &token)) continue;
        if (token.type == TBOX_HTML_TOKEN_EOF) break;
        tbox_html_node *top = tbox_html_tree_builder_top(builder);

        switch (token.type) {
        case TBOX_HTML_TOKEN_DOCTYPE:
            if (builder->fragment_context != NULL) break;
            tbox_html_tree_builder_handle_leaf(builder, TBOX_HTML_NODE_DOCTYPE, token.text, top, tbox_html_tree_builder_copy);
            break;
        case TBOX_HTML_TOKEN_COMMENT:
            tbox_html_tree_builder_handle_leaf(builder, TBOX_HTML_NODE_COMMENT, token.text, top, tbox_html_tree_builder_copy);
            break;
        case TBOX_HTML_TOKEN_TEXT:
            /* A newline right after <pre>, <listing> or <textarea> is
             * dropped, so the content can start on the next source line. */
            if (top != builder->fragment_context && top->type == TBOX_HTML_NODE_ELEMENT && top->first_child == NULL &&
                (tbox_string_view_equal_cstr(top->element.tag_name, "pre") || tbox_string_view_equal_cstr(top->element.tag_name, "listing") || tbox_string_view_equal_cstr(top->element.tag_name, "textarea"))) {
                size_t skip = 0;
                if (token.text.size >= 1 && token.text.data[0] == '\n')
                    skip = 1;
                else if (token.text.size >= 2 && token.text.data[0] == '\r' && token.text.data[1] == '\n')
                    skip = 2;
                token.text = tbox_string_view_make(token.text.data + skip, token.text.size - skip);
            }
            if (token.text.size > 0) {
                bool raw_text = tbox_html_tree_builder_is_raw_text_parent(top);
                tbox_html_tree_builder_handle_leaf(builder, TBOX_HTML_NODE_TEXT, token.text, top,
                                                    raw_text || builder->text_decoded ? tbox_html_tree_builder_copy : tbox_html_tree_builder_copy_decoded);
            }
            break;
        case TBOX_HTML_TOKEN_START_TAG:
            tbox_html_tree_builder_start(builder, &token);
            break;
        case TBOX_HTML_TOKEN_END_TAG: {
            builder->foster_parenting = tbox_html_tree_builder_in_table(builder);
            tbox_string_view subject = tbox_string_copy_lower_ascii(&builder->document->arena, token.text);
            if (tbox_string_view_equal_cstr(subject, "br") && tbox_html_tree_builder_html_context(builder)) {
                tbox_html_token start = { .type = TBOX_HTML_TOKEN_START_TAG, .text = subject };
                tbox_html_tree_builder_start(builder, &start);
                break;
            }
            if (builder->fragment_context != NULL && tbox_string_view_equal(subject, builder->fragment_context->element.tag_name) &&
                builder->open_elements.length == 2) break;
            if (!tbox_html_tree_builder_end_in_scope(builder, subject)) break;
            if (tbox_html_tree_builder_adopt(builder, subject)) break;
            size_t match_index;
            if (tbox_html_tree_builder_find_matching(builder, token.text, &match_index)) {
                if (builder->fragment_context != NULL && match_index == 1) break;
                const tbox_html_node *matched = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, match_index);
                if (tbox_html_tree_builder_tag(matched, "object") || tbox_html_tree_builder_tag(matched, "applet") || tbox_html_tree_builder_tag(matched, "marquee"))
                    tbox_html_tree_builder_formatting_clear(builder, matched);
                tbox_html_tree_builder_pop_to(builder, match_index);
            }
            break;
        }
        case TBOX_HTML_TOKEN_EOF:
            break;
        }
    }

    if (builder->fragment_context != NULL) {
        tbox_html_node *context = builder->fragment_context;
        while (context->first_child != NULL) {
            tbox_html_node *child = context->first_child;
            tbox_html_node *previous = context->prev_sibling;
            if (child->type == TBOX_HTML_NODE_TEXT && previous != NULL && previous->type == TBOX_HTML_NODE_TEXT) {
                tbox_string_builder text;
                tbox_string_builder_init(&text, &document->arena, previous->text.text.size + child->text.text.size);
                tbox_string_builder_append_view(&text, previous->text.text);
                tbox_string_builder_append_view(&text, child->text.text);
                previous->text.text = tbox_string_builder_finish(&text);
                tbox_html_node_remove(child);
            } else tbox_html_node_insert_before(document_node, child, context);
        }
        tbox_html_node_remove(context);
    }
    return document_node;
}
