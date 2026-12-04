#include "tbox_layout_internal.h"

typedef struct tbox_inline_copy {
    tbox_html_node *copy;
    const tbox_html_node *source;
} tbox_inline_copy;

static bool tbox_inline_in_flow(const tbox_style *style) {
    return style->display != TBOX_STYLE_DISPLAY_NONE && style->position != TBOX_STYLE_POSITION_ABSOLUTE && style->position != TBOX_STYLE_POSITION_FIXED && style->float_side == TBOX_STYLE_FLOAT_NONE;
}

static bool tbox_inline_container(const tbox_html_node *node, const tbox_style *style) {
    return node->type == TBOX_HTML_NODE_ELEMENT && style->display == TBOX_STYLE_DISPLAY_INLINE && tbox_inline_in_flow(style) && tbox_layout_unsupported_message(node) == NULL && !tbox_layout_tag(node, "img") && !tbox_layout_tag(node, "svg") && !tbox_layout_tag(node, "input") && !tbox_layout_is_select(node) && !tbox_layout_is_textarea(node);
}

static bool tbox_inline_block(const tbox_html_node *node, const tbox_style_table *styles) {
    if (node->type != TBOX_HTML_NODE_ELEMENT || tbox_layout_tag(node, "br") || tbox_layout_tag(node, "wbr"))
        return false;
    const tbox_style *style = tbox_layout_style_or_default(styles, node);
    return tbox_inline_in_flow(style) && style->display != TBOX_STYLE_DISPLAY_NONE && !tbox_layout_display_inline(style->display);
}

static bool tbox_inline_has_block(const tbox_html_node *node, const tbox_style_table *styles) {
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (tbox_inline_block(child, styles))
            return true;
        if (tbox_inline_container(child, tbox_layout_style_or_default(styles, child)) && tbox_inline_has_block(child, styles))
            return true;
    }
    return false;
}

static tbox_html_node *tbox_inline_clone(tbox_arena *arena, const tbox_html_node *source, bool empty, tbox_vector *copies, tbox_vector *entries, const tbox_style_table *styles) {
    tbox_html_node *copy = tbox_arena_alloc(arena, sizeof(*copy));
    *copy                = *source;
    copy->parent = copy->prev_sibling = copy->next_sibling = NULL;
    if (empty)
        copy->first_child = copy->last_child = NULL;
    *(tbox_inline_copy *)tbox_vector_push(copies) = (tbox_inline_copy){ copy, source };
    if (copy->type == TBOX_HTML_NODE_ELEMENT)
        *(tbox_style_entry *)tbox_vector_push(entries) = (tbox_style_entry){ copy, tbox_layout_style_or_default(styles, source), false };
    return copy;
}

static void tbox_inline_append(tbox_html_node *parent, tbox_html_node *child) {
    child->parent       = parent;
    child->prev_sibling = parent->last_child;
    child->next_sibling = NULL;
    if (parent->last_child != NULL)
        parent->last_child->next_sibling = child;
    else
        parent->first_child = child;
    parent->last_child = child;
}

/* Append an inline's fragments and intervening blocks to parent. Nested
 * splits are distributed through each inline ancestor without changing DOM. */
static void tbox_inline_expand(tbox_arena *arena, const tbox_html_node *node, tbox_html_node *parent, tbox_vector *copies, tbox_vector *entries, const tbox_style_table *styles) {
    tbox_html_node *fragment = tbox_inline_clone(arena, node, true, copies, entries, styles);
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (tbox_inline_block(child, styles)) {
            if (fragment->first_child != NULL)
                tbox_inline_append(parent, fragment);
            tbox_inline_append(parent, tbox_inline_clone(arena, child, false, copies, entries, styles));
            fragment = tbox_inline_clone(arena, node, true, copies, entries, styles);
        } else if (tbox_inline_container(child, tbox_layout_style_or_default(styles, child)) && tbox_inline_has_block(child, styles)) {
            tbox_html_node parts = { 0 };
            tbox_inline_expand(arena, child, &parts, copies, entries, styles);
            for (tbox_html_node *part = parts.first_child; part != NULL;) {
                tbox_html_node *next = part->next_sibling;
                if (tbox_inline_block(part, &(tbox_style_table){ .items = entries->data, .count = entries->length, .fallback = styles })) {
                    if (fragment->first_child != NULL)
                        tbox_inline_append(parent, fragment);
                    tbox_inline_append(parent, part);
                    fragment = tbox_inline_clone(arena, node, true, copies, entries, styles);
                } else
                    tbox_inline_append(fragment, part);
                part = next;
            }
        } else
            tbox_inline_append(fragment, tbox_inline_clone(arena, child, false, copies, entries, styles));
    }
    if (fragment->first_child != NULL)
        tbox_inline_append(parent, fragment);
}

bool tbox_layout_has_inline_blocks(const tbox_html_node *node, const tbox_style_table *styles) {
    bool mixed = false;
    for (const tbox_html_node *child = node->first_child; child != NULL && !mixed; child = child->next_sibling)
        mixed = tbox_inline_container(child, tbox_layout_style_or_default(styles, child)) && tbox_inline_has_block(child, styles);
    return mixed;
}

bool tbox_layout_split_inline_blocks(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_layout_inline_split *out) {
    if (!tbox_layout_has_inline_blocks(node, styles))
        return false;
    tbox_vector entries;
    tbox_vector_init(&entries, arena, sizeof(tbox_style_entry), 0);
    tbox_vector_init(&out->nodes, arena, sizeof(tbox_inline_copy), 0);
    out->root = tbox_inline_clone(arena, node, true, &out->nodes, &entries, styles);
    out->root->parent = node->parent;
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (tbox_inline_container(child, tbox_layout_style_or_default(styles, child)) && tbox_inline_has_block(child, styles))
            tbox_inline_expand(arena, child, out->root, &out->nodes, &entries, styles);
        else
            tbox_inline_append(out->root, tbox_inline_clone(arena, child, false, &out->nodes, &entries, styles));
    }
    out->styles = (tbox_style_table){ .items = entries.data, .count = entries.length, .fallback = styles };
    return true;
}

static const tbox_html_node *tbox_inline_original(const tbox_layout_inline_split *split, const tbox_html_node *node) {
    for (size_t i = 0; i < split->nodes.length; i++) {
        const tbox_inline_copy *entry = tbox_vector_at_const(&split->nodes, i);
        if (entry->copy == node)
            return entry->source;
    }
    return node;
}

void tbox_layout_restore_inline_nodes(tbox_layout_box *box, const tbox_layout_inline_split *split) {
    for (; box != NULL; box = box->next_sibling) {
        box->node = tbox_inline_original(split, box->node);
        if (box->node != NULL && box->style != NULL && box->style->generated == 3)
            ((tbox_html_node *)box->node)->parent = (tbox_html_node *)tbox_inline_original(split, box->node->parent);
        tbox_layout_restore_inline_nodes(box->first_child, split);
    }
}
