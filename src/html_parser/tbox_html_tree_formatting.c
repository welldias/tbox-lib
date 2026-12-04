#include "tbox_html_tree_builder.h"

#include "base/tbox_string.h"

static bool tbox_html_formatting_tag(tbox_string_view tag) {
    static const char *const names[] = { "a", "b", "code", "em", "i", "s", "small", "strong", "u" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (tbox_string_view_equal_cstr(tag, names[i])) return true;
    return false;
}

/* HTML's special category is a parsing boundary, including historical
 * names; listing a boundary does not add element behavior or UA styles. */
static bool tbox_html_formatting_special(const tbox_html_node *node) {
    static const char *const names[] = {
        "address", "applet", "area", "article", "aside", "base", "basefont", "bgsound", "blockquote", "body", "br", "button",
        "caption", "center", "col", "colgroup", "dd", "details", "dir", "div", "dl", "dt", "embed", "fieldset", "figcaption",
        "figure", "footer", "form", "frame", "frameset", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header", "hgroup",
        "hr", "html", "iframe", "img", "input", "keygen", "li", "link", "listing", "main", "marquee", "menu", "meta", "nav",
        "noembed", "noframes", "noscript", "object", "ol", "p", "param", "plaintext", "pre", "script", "search", "section",
        "select", "source", "style", "summary", "table", "tbody", "td", "template", "textarea", "tfoot", "th", "thead",
        "title", "tr", "track", "ul", "wbr", "xmp",
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (tbox_html_tree_builder_tag(node, names[i])) return true;
    return false;
}

bool tbox_html_tree_builder_html_context(const tbox_html_tree_builder *builder) {
    for (size_t i = builder->open_elements.length; i-- > 1;) {
        const tbox_html_node *node = *(tbox_html_node *const *)tbox_vector_at_const(&builder->open_elements, i);
        if (tbox_html_tree_builder_tag(node, "foreignobject")) return true;
        if (tbox_html_tree_builder_tag(node, "svg") || tbox_html_tree_builder_tag(node, "math")) return false;
    }
    return true;
}

static size_t tbox_html_formatting_stack_index(const tbox_html_tree_builder *builder, const tbox_html_node *node) {
    for (size_t i = builder->open_elements.length; i-- > 1;)
        if (*(tbox_html_node *const *)tbox_vector_at_const(&builder->open_elements, i) == node) return i;
    return SIZE_MAX;
}

static size_t tbox_html_formatting_index(const tbox_html_tree_builder *builder, const tbox_html_node *node) {
    for (size_t i = builder->active_formatting.length; i-- > 0;) {
        const tbox_html_formatting_entry *entry = tbox_vector_at_const(&builder->active_formatting, i);
        if (entry->node == node) return i;
    }
    return SIZE_MAX;
}

static size_t tbox_html_formatting_subject(const tbox_html_tree_builder *builder, tbox_string_view tag) {
    for (size_t i = builder->active_formatting.length; i-- > 0;) {
        const tbox_html_formatting_entry *entry = tbox_vector_at_const(&builder->active_formatting, i);
        if (entry->node == NULL) break;
        if (tbox_string_view_equal(entry->node->element.tag_name, tag)) return i;
    }
    return SIZE_MAX;
}

static void tbox_html_formatting_erase(tbox_html_tree_builder *builder, size_t index) {
    tbox_html_formatting_entry *items = builder->active_formatting.data;
    for (size_t i = index + 1; i < builder->active_formatting.length; i++) items[i - 1] = items[i];
    builder->active_formatting.length--;
}

static void tbox_html_formatting_stack_erase(tbox_html_tree_builder *builder, size_t index) {
    tbox_html_node **items = builder->open_elements.data;
    for (size_t i = index + 1; i < builder->open_elements.length; i++) items[i - 1] = items[i];
    builder->open_elements.length--;
}

static bool tbox_html_formatting_boundary(const tbox_html_node *node) {
    return tbox_html_tree_builder_tag(node, "td") || tbox_html_tree_builder_tag(node, "th") ||
        tbox_html_tree_builder_tag(node, "caption") || tbox_html_tree_builder_tag(node, "template") ||
        tbox_html_tree_builder_tag(node, "object") || tbox_html_tree_builder_tag(node, "applet") ||
        tbox_html_tree_builder_tag(node, "marquee");
}

void tbox_html_tree_builder_formatting_mark(tbox_html_tree_builder *builder, tbox_html_node *node) {
    if (tbox_html_formatting_boundary(node) && tbox_html_tree_builder_html_context(builder))
        *(tbox_html_formatting_entry *)tbox_vector_push(&builder->active_formatting) = (tbox_html_formatting_entry){ NULL, node };
}

void tbox_html_tree_builder_formatting_clear(tbox_html_tree_builder *builder, const tbox_html_node *owner) {
    for (size_t j = builder->active_formatting.length; j-- > 0;) {
        const tbox_html_formatting_entry *entry = tbox_vector_at_const(&builder->active_formatting, j);
        if (entry->node == NULL && entry->marker_owner == owner) {
            builder->active_formatting.length = j;
            return;
        }
    }
}

void tbox_html_tree_builder_pop_to(tbox_html_tree_builder *builder, size_t length) {
    for (size_t i = builder->open_elements.length; i-- > length;) {
        const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
        /* Object/applet/marquee markers survive unrelated stack pops and
         * are cleared only by their explicit end-tag rule. */
        if (tbox_html_tree_builder_tag(node, "td") || tbox_html_tree_builder_tag(node, "th") ||
            tbox_html_tree_builder_tag(node, "caption") || tbox_html_tree_builder_tag(node, "template"))
            tbox_html_tree_builder_formatting_clear(builder, node);
    }
    builder->open_elements.length = length;
}

void tbox_html_tree_builder_reconstruct(tbox_html_tree_builder *builder) {
    size_t begin = builder->active_formatting.length;
    while (begin > 0) {
        const tbox_html_formatting_entry *entry = tbox_vector_at_const(&builder->active_formatting, begin - 1);
        if (entry->node == NULL || tbox_html_formatting_stack_index(builder, entry->node) != SIZE_MAX) break;
        begin--;
    }
    for (size_t i = begin; i < builder->active_formatting.length; i++) {
        tbox_html_formatting_entry *entry = tbox_vector_at(&builder->active_formatting, i);
        tbox_html_node *clone = tbox_html_node_clone(builder->document, entry->node, false);
        tbox_html_tree_builder_insert(builder, clone, NULL);
        tbox_html_tree_builder_push(builder, clone);
        entry->node = clone;
    }
}

static bool tbox_html_formatting_equivalent(const tbox_html_node *a, const tbox_html_node *b) {
    if (!tbox_string_view_equal(a->element.tag_name, b->element.tag_name) || a->element.attribute_count != b->element.attribute_count) return false;
    for (size_t i = 0; i < a->element.attribute_count; i++) {
        const tbox_html_attribute *attribute = &a->element.attributes[i];
        const tbox_html_attribute *other = tbox_html_node_get_attribute(b, attribute->name);
        if (other == NULL || !tbox_string_view_equal(attribute->value, other->value)) return false;
    }
    return true;
}

void tbox_html_tree_builder_formatting_add(tbox_html_tree_builder *builder, tbox_html_node *node) {
    if (!tbox_html_formatting_tag(node->element.tag_name) || !tbox_html_tree_builder_html_context(builder)) return;
    size_t matches = 0, earliest = SIZE_MAX;
    for (size_t i = builder->active_formatting.length; i-- > 0;) {
        const tbox_html_formatting_entry *entry = tbox_vector_at_const(&builder->active_formatting, i);
        if (entry->node == NULL) break;
        if (tbox_html_formatting_equivalent(entry->node, node)) {
            matches++;
            earliest = i;
        }
    }
    if (matches >= 3) tbox_html_formatting_erase(builder, earliest);
    *(tbox_html_formatting_entry *)tbox_vector_push(&builder->active_formatting) = (tbox_html_formatting_entry){ node, NULL };
}

static bool tbox_html_formatting_in_scope(const tbox_html_tree_builder *builder, const tbox_html_node *wanted) {
    static const char *const boundaries[] = { "applet", "caption", "html", "table", "td", "th", "marquee", "object", "select", "template" };
    for (size_t i = builder->open_elements.length; i-- > 1;) {
        const tbox_html_node *node = *(tbox_html_node *const *)tbox_vector_at_const(&builder->open_elements, i);
        if (node == wanted) return true;
        for (size_t j = 0; j < sizeof(boundaries) / sizeof(boundaries[0]); j++)
            if (tbox_html_tree_builder_tag(node, boundaries[j])) return false;
    }
    return false;
}

/* The adoption agency algorithm for the supported HTML formatting tags.
 * Eight outer iterations and the three-node inner retention rule come
 * from the standard, rather than arbitrary depth limits. No scripts or
 * sanitizer hooks run during parsing, so token attributes remain stable. */
bool tbox_html_tree_builder_adopt(tbox_html_tree_builder *builder, tbox_string_view subject) {
    if (!tbox_html_formatting_tag(subject) || !tbox_html_tree_builder_html_context(builder)) return false;
    const tbox_html_node *current = tbox_html_tree_builder_top(builder);
    if (tbox_string_view_equal(current->element.tag_name, subject) && tbox_html_formatting_index(builder, current) == SIZE_MAX) {
        tbox_html_tree_builder_pop_to(builder, builder->open_elements.length - 1);
        return true;
    }
    for (size_t outer = 0; outer < 8; outer++) {
        size_t active_index = tbox_html_formatting_subject(builder, subject);
        if (active_index == SIZE_MAX) {
            /* "Any other end tag": stop at the first special boundary. */
            for (size_t i = builder->open_elements.length; i-- > 1;) {
                const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
                if (node == builder->fragment_context) break;
                if (tbox_string_view_equal(node->element.tag_name, subject)) {
                    tbox_html_tree_builder_pop_to(builder, i);
                    break;
                }
                if (tbox_html_formatting_special(node)) break;
            }
            return true;
        }
        const tbox_html_node *format = ((tbox_html_formatting_entry *)tbox_vector_at(&builder->active_formatting, active_index))->node;
        size_t stack_index = tbox_html_formatting_stack_index(builder, format);
        if (stack_index == SIZE_MAX) {
            tbox_html_formatting_erase(builder, active_index);
            return true;
        }
        if (!tbox_html_formatting_in_scope(builder, format)) return true;
        size_t block_index = stack_index + 1;
        while (block_index < builder->open_elements.length &&
            !tbox_html_formatting_special(*(tbox_html_node **)tbox_vector_at(&builder->open_elements, block_index))) block_index++;
        if (block_index == builder->open_elements.length) {
            tbox_html_tree_builder_pop_to(builder, stack_index);
            tbox_html_formatting_erase(builder, active_index);
            return true;
        }
        tbox_html_node *block = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, block_index);
        tbox_html_node *ancestor = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, stack_index - 1);
        tbox_html_node *last = block;
        size_t bookmark = active_index, cursor = block_index, inner = 0;
        bool moved = false;
        for (;;) {
            const tbox_html_node *node = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, --cursor);
            if (node == format) break;
            inner++;
            size_t index = tbox_html_formatting_index(builder, node);
            if (inner > 3 && index != SIZE_MAX) {
                tbox_html_formatting_erase(builder, index);
                if (index < bookmark) bookmark--;
                index = SIZE_MAX;
            }
            if (index == SIZE_MAX) {
                tbox_html_formatting_stack_erase(builder, cursor);
                continue;
            }
            tbox_html_node *clone = tbox_html_node_clone(builder->document, node, false);
            ((tbox_html_formatting_entry *)tbox_vector_at(&builder->active_formatting, index))->node = clone;
            *(tbox_html_node **)tbox_vector_at(&builder->open_elements, cursor) = clone;
            if (!moved) {
                bookmark = index + 1;
                moved = true;
            }
            tbox_html_node_append_child(clone, last);
            last = clone;
        }
        tbox_html_tree_builder_insert(builder, last, ancestor);
        tbox_html_node *replacement = tbox_html_node_clone(builder->document, format, false);
        while (block->first_child != NULL) tbox_html_node_append_child(replacement, block->first_child);
        tbox_html_node_append_child(block, replacement);

        active_index = tbox_html_formatting_index(builder, format);
        tbox_html_formatting_erase(builder, active_index);
        if (active_index < bookmark) bookmark--;
        tbox_vector_push(&builder->active_formatting);
        tbox_html_formatting_entry *entries = builder->active_formatting.data;
        for (size_t i = builder->active_formatting.length - 1; i > bookmark; i--) entries[i] = entries[i - 1];
        entries[bookmark] = (tbox_html_formatting_entry){ replacement, NULL };

        tbox_html_formatting_stack_erase(builder, tbox_html_formatting_stack_index(builder, format));
        block_index = tbox_html_formatting_stack_index(builder, block);
        tbox_vector_push(&builder->open_elements);
        tbox_html_node **stack = builder->open_elements.data;
        for (size_t i = builder->open_elements.length - 1; i > block_index + 1; i--) stack[i] = stack[i - 1];
        stack[block_index + 1] = replacement;
    }
    return true;
}

void tbox_html_tree_builder_formatting_start(tbox_html_tree_builder *builder, tbox_string_view tag) {
    if (!tbox_html_tree_builder_html_context(builder)) return;
    if (tbox_string_view_equal_cstr(tag, "a")) {
        size_t index = tbox_html_formatting_subject(builder, tag);
        if (index != SIZE_MAX) {
            const tbox_html_node *old = ((tbox_html_formatting_entry *)tbox_vector_at(&builder->active_formatting, index))->node;
            tbox_html_tree_builder_adopt(builder, tag);
            index = tbox_html_formatting_index(builder, old);
            if (index != SIZE_MAX) tbox_html_formatting_erase(builder, index);
            index = tbox_html_formatting_stack_index(builder, old);
            if (index != SIZE_MAX) tbox_html_formatting_stack_erase(builder, index);
        }
    }
    static const char *const reconstruct[] = { "button", "object", "embed", "img", "input", "br", "wbr", "select", "svg", "math", "option", "optgroup" };
    bool needed = true;
    for (size_t i = 0; i < sizeof(reconstruct) / sizeof(reconstruct[0]); i++)
        if (tbox_string_view_equal_cstr(tag, reconstruct[i])) {
            tbox_html_tree_builder_reconstruct(builder);
            return;
        }
    /* Ordinary (inline or custom) elements reconstruct; special block
     * starts such as <p>/<div>/<table> do not. */
    tbox_html_node candidate = { .type = TBOX_HTML_NODE_ELEMENT, .element.tag_name = tag };
    if (tbox_html_formatting_special(&candidate) || tbox_string_view_equal_cstr(tag, "dialog")) needed = false;
    if (needed) tbox_html_tree_builder_reconstruct(builder);
}
