#include "tbox_html_tree_builder.h"

#include "base/tbox_string.h"

bool tbox_html_tree_builder_tag(const tbox_html_node *node, const char *tag) {
    return node != NULL && node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_cstr(node->element.tag_name, tag);
}

bool tbox_html_tree_builder_space(tbox_string_view text) {
    for (size_t i = 0; i < text.size; i++)
        if (!tbox_ascii_is_space(text.data[i])) return false;
    return true;
}

bool tbox_html_tree_builder_in_table(const tbox_html_tree_builder *builder) {
    for (size_t i = builder->open_elements.length; i-- > 1;) {
        const tbox_html_node *node = *(tbox_html_node *const *)tbox_vector_at_const(&builder->open_elements, i);
        if (tbox_html_tree_builder_tag(node, "td") || tbox_html_tree_builder_tag(node, "th") ||
            tbox_html_tree_builder_tag(node, "caption") || tbox_html_tree_builder_tag(node, "template") ||
            tbox_html_tree_builder_tag(node, "svg") || tbox_html_tree_builder_tag(node, "math")) return false;
        if (tbox_html_tree_builder_tag(node, "table")) return true;
        if (node == builder->fragment_context && (tbox_html_tree_builder_tag(node, "tbody") || tbox_html_tree_builder_tag(node, "thead") ||
            tbox_html_tree_builder_tag(node, "tfoot") || tbox_html_tree_builder_tag(node, "tr") || tbox_html_tree_builder_tag(node, "colgroup"))) return true;
    }
    return false;
}

/* WHATWG's appropriate insertion location. The stack and DOM parent links
 * deliberately need not agree: a fostered element stays on the stack. */
void tbox_html_tree_builder_insert(tbox_html_tree_builder *builder, tbox_html_node *node, tbox_html_node *target) {
    tbox_html_node *parent = target != NULL ? target : tbox_html_tree_builder_top(builder);
    tbox_html_node *reference = NULL;
    if (builder->foster_parenting &&
        (tbox_html_tree_builder_tag(parent, "table") || tbox_html_tree_builder_tag(parent, "tbody") ||
         tbox_html_tree_builder_tag(parent, "thead") || tbox_html_tree_builder_tag(parent, "tfoot") ||
         tbox_html_tree_builder_tag(parent, "tr"))) {
        for (size_t i = builder->open_elements.length; i-- > 1;) {
            tbox_html_node *at = *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i);
            if (tbox_html_tree_builder_tag(at, "template")) {
                parent = at; /* the current template-content contract */
                break;
            }
            if (tbox_html_tree_builder_tag(at, "table")) {
                parent = at->parent != NULL ? at->parent : *(tbox_html_node **)tbox_vector_at(&builder->open_elements, i - 1);
                reference = at->parent != NULL ? at : NULL;
                break;
            }
        }
    }
    tbox_html_node *previous = reference != NULL ? reference->prev_sibling : parent->last_child;
    if (node->type == TBOX_HTML_NODE_TEXT && previous != NULL && previous->type == TBOX_HTML_NODE_TEXT) {
        tbox_string_builder text;
        tbox_string_builder_init(&text, &builder->document->arena, previous->text.text.size + node->text.text.size);
        tbox_string_builder_append_view(&text, previous->text.text);
        tbox_string_builder_append_view(&text, node->text.text);
        previous->text.text = tbox_string_builder_finish(&text);
    } else {
        tbox_html_node_insert_before(parent, node, reference);
    }
}
