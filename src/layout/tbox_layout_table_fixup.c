#include "tbox_layout_internal.h"
#include "style/tbox_style_internal.h"
#include <stdint.h>
#include <string.h>

typedef struct tbox_table_copy {
    tbox_html_node *node;
    const tbox_html_node *source;
    const tbox_style *style;
} tbox_table_copy;

typedef struct tbox_table_fixup_context {
    tbox_arena *arena;
    const tbox_style_table *source_styles;
    tbox_layout_table_fixup *result;
    tbox_vector entries;
    bool failed;
} tbox_table_fixup_context;

static size_t tbox_table_identity_hash(const tbox_html_node *node) {
    uintptr_t bits = (uintptr_t)node;
    return (size_t)((bits >> 4) ^ (bits >> 17));
}

static const tbox_table_copy *tbox_table_record_find(const tbox_layout_table_fixup *fixup, const tbox_html_node *node) {
    if (node == NULL || fixup->identity_slots == NULL) return NULL;
    for (size_t slot = tbox_table_identity_hash(node) & fixup->identity_mask; fixup->identity_slots[slot] != 0; slot = (slot + 1) & fixup->identity_mask) {
        const tbox_table_copy *entry = tbox_vector_at_const(&fixup->copies, fixup->identity_slots[slot] - 1);
        if (entry->node == node) return entry;
    }
    return NULL;
}

static bool tbox_table_record_add(tbox_table_fixup_context *ctx, tbox_html_node *node, const tbox_html_node *source, const tbox_style *style) {
    tbox_layout_table_fixup *out = ctx->result;
    tbox_table_copy *entry = tbox_vector_push(&out->copies);
    if (entry == NULL) { ctx->failed = true; return false; }
    *entry = (tbox_table_copy){node, source, style};
    size_t capacity = out->identity_slots != NULL ? out->identity_mask + 1 : 0;
    if (out->copies.length > capacity / 2) {
        if (capacity > SIZE_MAX / 2 / sizeof(size_t)) { ctx->failed = true; return false; }
        capacity = capacity > 0 ? capacity * 2 : 16;
        size_t *slots = tbox_arena_alloc_zero(ctx->arena, capacity * sizeof(*slots));
        if (slots == NULL) { ctx->failed = true; return false; }
        out->identity_slots = slots;
        out->identity_mask = capacity - 1;
        for (size_t i = 0; i < out->copies.length; i++) {
            const tbox_table_copy *record = tbox_vector_at_const(&out->copies, i);
            size_t slot = tbox_table_identity_hash(record->node) & out->identity_mask;
            while (slots[slot] != 0) slot = (slot + 1) & out->identity_mask;
            slots[slot] = i + 1;
        }
    } else {
        size_t slot = tbox_table_identity_hash(node) & out->identity_mask;
        while (out->identity_slots[slot] != 0) slot = (slot + 1) & out->identity_mask;
        out->identity_slots[slot] = out->copies.length;
    }
    return true;
}

static bool tbox_table_group(tbox_style_display role) {
    return role == TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP;
}

static bool tbox_table_root_role(tbox_style_display role) {
    return role == TBOX_STYLE_DISPLAY_TABLE || role == TBOX_STYLE_DISPLAY_INLINE_TABLE;
}

static bool tbox_table_proper_child(tbox_style_display role) {
    return role >= TBOX_STYLE_DISPLAY_TABLE_CAPTION && role <= TBOX_STYLE_DISPLAY_TABLE_ROW;
}

static bool tbox_table_whitespace(const tbox_html_node *node) {
    if (node->type != TBOX_HTML_NODE_TEXT) return false;
    for (size_t i = 0; i < node->text.text.size; i++)
        if (!tbox_ascii_is_space(node->text.text.data[i])) return false;
    return true;
}

static bool tbox_table_transparent(const tbox_html_node *node, const tbox_style_table *styles) {
    return node->type != TBOX_HTML_NODE_ELEMENT && node->type != TBOX_HTML_NODE_TEXT ? true :
        node->type == TBOX_HTML_NODE_ELEMENT && tbox_layout_style_or_default(styles, node)->display == TBOX_STYLE_DISPLAY_NONE;
}

static tbox_style_display tbox_table_role_in(const tbox_html_node *node, const tbox_style_table *styles) {
    if (node->type != TBOX_HTML_NODE_ELEMENT) return TBOX_STYLE_DISPLAY_BLOCK;
    const tbox_style *style = tbox_layout_style_or_default(styles, node);
    if (style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED || style->float_side != TBOX_STYLE_FLOAT_NONE)
        return TBOX_STYLE_DISPLAY_INLINE; /* zero-size inline for fixup */
    return tbox_layout_table_role(node, style);
}

static bool tbox_table_misparented(tbox_style_display role, tbox_style_display parent) {
    if (role == TBOX_STYLE_DISPLAY_TABLE_CELL) return parent != TBOX_STYLE_DISPLAY_TABLE_ROW;
    if (role == TBOX_STYLE_DISPLAY_TABLE_ROW) return !tbox_table_root_role(parent) && !tbox_table_group(parent);
    if (role == TBOX_STYLE_DISPLAY_TABLE_COLUMN) return !tbox_table_root_role(parent) && parent != TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP;
    return tbox_table_proper_child(role) && !tbox_table_root_role(parent);
}

static bool tbox_table_needs_fixup(const tbox_html_node *node, const tbox_style_table *styles, tbox_style_display parent) {
    if (node->type != TBOX_HTML_NODE_DOCUMENT && tbox_table_transparent(node, styles)) return false;
    tbox_style_display role = tbox_layout_table_role(node, tbox_layout_style_or_default(styles, node));
    if (tbox_table_misparented(tbox_table_role_in(node, styles), parent)) return true;
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (tbox_table_transparent(child, styles)) continue;
        tbox_style_display child_role = tbox_table_role_in(child, styles);
        bool blank = tbox_table_whitespace(child);
        if (role == TBOX_STYLE_DISPLAY_TABLE_COLUMN ||
            (role == TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP && child_role != TBOX_STYLE_DISPLAY_TABLE_COLUMN) ||
            (!blank && ((tbox_table_root_role(role) && !tbox_table_proper_child(child_role)) ||
                (tbox_table_group(role) && child_role != TBOX_STYLE_DISPLAY_TABLE_ROW) ||
                (role == TBOX_STYLE_DISPLAY_TABLE_ROW && child_role != TBOX_STYLE_DISPLAY_TABLE_CELL)))) return true;
        if (tbox_table_needs_fixup(child, styles, role)) return true;
    }
    return false;
}

static void tbox_table_append(tbox_html_node *parent, tbox_html_node *child) {
    child->parent = parent;
    child->prev_sibling = parent->last_child;
    child->next_sibling = NULL;
    if (parent->last_child != NULL) parent->last_child->next_sibling = child;
    else parent->first_child = child;
    parent->last_child = child;
}

static tbox_html_node *tbox_table_copy_node(tbox_table_fixup_context *ctx, const tbox_html_node *source) {
    tbox_html_node *copy = tbox_arena_alloc(ctx->arena, sizeof(*copy));
    if (copy == NULL) { ctx->failed = true; return NULL; }
    *copy = *source;
    copy->parent = copy->prev_sibling = copy->next_sibling = copy->first_child = copy->last_child = NULL;
    const tbox_style *style = tbox_layout_style_or_default(ctx->source_styles, source);
    if (!tbox_table_record_add(ctx, copy, source, style)) return NULL;
    if (copy->type == TBOX_HTML_NODE_ELEMENT) {
        tbox_style_entry *entry = tbox_vector_push(&ctx->entries);
        if (entry == NULL) { ctx->failed = true; return NULL; }
        *entry = (tbox_style_entry){copy, style, false};
    }
    for (const tbox_html_node *child = source->first_child; child != NULL; child = child->next_sibling) {
        tbox_html_node *own = tbox_table_copy_node(ctx, child);
        if (own == NULL) return NULL;
        tbox_table_append(copy, own);
    }
    return copy;
}

static const tbox_style *tbox_table_copy_style(const tbox_table_fixup_context *ctx, const tbox_html_node *node) {
    const tbox_table_copy *entry = tbox_table_record_find(ctx->result, node);
    return entry != NULL ? entry->style : &tbox_layout_default_style;
}

static tbox_style_display tbox_table_copy_role(const tbox_table_fixup_context *ctx, const tbox_html_node *node) {
    if (node->type != TBOX_HTML_NODE_ELEMENT) return TBOX_STYLE_DISPLAY_BLOCK;
    const tbox_style *style = tbox_table_copy_style(ctx, node);
    if (style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED || style->float_side != TBOX_STYLE_FLOAT_NONE)
        return TBOX_STYLE_DISPLAY_INLINE;
    return tbox_layout_table_role(node, style);
}

static tbox_html_node *tbox_table_anonymous(tbox_table_fixup_context *ctx, tbox_html_node *parent, tbox_style_display role) {
    tbox_html_node *node = tbox_arena_alloc_zero(ctx->arena, sizeof(*node));
    tbox_style *style = tbox_arena_alloc(ctx->arena, sizeof(*style));
    if (node == NULL || style == NULL) { ctx->failed = true; return NULL; }
    node->type = TBOX_HTML_NODE_ELEMENT;
    node->owner_document = parent->owner_document;
    node->element.tag_name = tbox_string_view_from_cstr("tbox-anonymous-table");
    tbox_css_computed_style none = {0};
    *style = tbox_style_resolve(ctx->arena, node, tbox_table_copy_style(ctx, parent), &none);
    style->display = role;
    if (!tbox_table_record_add(ctx, node, NULL, style)) return NULL;
    tbox_style_entry *entry = tbox_vector_push(&ctx->entries);
    if (entry == NULL) { ctx->failed = true; return NULL; }
    *entry = (tbox_style_entry){node, style, false};
    return node;
}

static bool tbox_table_descendant_role(tbox_style_display role, tbox_style_display parent) {
    if (tbox_table_root_role(parent)) return tbox_table_proper_child(role) || role == TBOX_STYLE_DISPLAY_TABLE_CELL;
    if (tbox_table_group(parent)) return role == TBOX_STYLE_DISPLAY_TABLE_ROW || role == TBOX_STYLE_DISPLAY_TABLE_CELL;
    if (parent == TBOX_STYLE_DISPLAY_TABLE_ROW) return role == TBOX_STYLE_DISPLAY_TABLE_CELL;
    return tbox_table_proper_child(role) || role == TBOX_STYLE_DISPLAY_TABLE_CELL;
}

static bool tbox_table_remove_whitespace(const tbox_table_fixup_context *ctx, const tbox_html_node *node, tbox_style_display parent) {
    if (!tbox_table_whitespace(node)) return false;
    const tbox_html_node *before = node->prev_sibling, *after = node->next_sibling;
    while (before != NULL && (tbox_table_whitespace(before) || (before->type != TBOX_HTML_NODE_ELEMENT && before->type != TBOX_HTML_NODE_TEXT) ||
        (before->type == TBOX_HTML_NODE_ELEMENT && tbox_table_copy_style(ctx, before)->display == TBOX_STYLE_DISPLAY_NONE))) before = before->prev_sibling;
    while (after != NULL && (tbox_table_whitespace(after) || (after->type != TBOX_HTML_NODE_ELEMENT && after->type != TBOX_HTML_NODE_TEXT) ||
        (after->type == TBOX_HTML_NODE_ELEMENT && tbox_table_copy_style(ctx, after)->display == TBOX_STYLE_DISPLAY_NONE))) after = after->next_sibling;
    bool tabular = tbox_table_root_role(parent) || tbox_table_group(parent) || parent == TBOX_STYLE_DISPLAY_TABLE_ROW;
    if (!tabular && (before == NULL || after == NULL)) return false;
    return (before == NULL || tbox_table_descendant_role(tbox_table_copy_role(ctx, before), parent)) &&
        (after == NULL || tbox_table_descendant_role(tbox_table_copy_role(ctx, after), parent));
}

static void tbox_table_remove_irrelevant(tbox_table_fixup_context *ctx, tbox_html_node *parent, tbox_style_display role) {
    tbox_html_node *child = parent->first_child;
    /* Evaluate whitespace against the original list before unlinking. */
    tbox_vector kept;
    tbox_vector_init(&kept, ctx->arena, sizeof(tbox_html_node *), 0);
    for (; child != NULL; child = child->next_sibling) {
        tbox_style_display child_role = tbox_table_copy_role(ctx, child);
        bool remove = role == TBOX_STYLE_DISPLAY_TABLE_COLUMN ||
            (role == TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP && child_role != TBOX_STYLE_DISPLAY_TABLE_COLUMN) ||
            tbox_table_remove_whitespace(ctx, child, role);
        if (!remove) {
            tbox_html_node **slot = tbox_vector_push(&kept);
            if (slot == NULL) { ctx->failed = true; return; }
            *slot = child;
        }
    }
    parent->first_child = parent->last_child = NULL;
    for (size_t i = 0; i < kept.length; i++) tbox_table_append(parent, *(tbox_html_node **)tbox_vector_at(&kept, i));
}

/* Group one sibling run without traversing a growing vector of nodes. */
static void tbox_table_wrap_children(tbox_table_fixup_context *ctx, tbox_html_node *parent, tbox_style_display role, int stage) {
    tbox_html_node *child = parent->first_child, *wrapper = NULL;
    parent->first_child = parent->last_child = NULL;
    while (child != NULL && !ctx->failed) {
        tbox_html_node *next = child->next_sibling;
        tbox_style_display at = tbox_table_copy_role(ctx, child), wanted = TBOX_STYLE_DISPLAY_BLOCK;
        bool transparent = child->type != TBOX_HTML_NODE_ELEMENT && child->type != TBOX_HTML_NODE_TEXT ? true :
            child->type == TBOX_HTML_NODE_ELEMENT && tbox_table_copy_style(ctx, child)->display == TBOX_STYLE_DISPLAY_NONE;
        if (stage == 0) {
            if (tbox_table_root_role(role) && !tbox_table_proper_child(at)) wanted = TBOX_STYLE_DISPLAY_TABLE_ROW;
            else if (tbox_table_group(role) && at != TBOX_STYLE_DISPLAY_TABLE_ROW) wanted = TBOX_STYLE_DISPLAY_TABLE_ROW;
            else if (role == TBOX_STYLE_DISPLAY_TABLE_ROW && at != TBOX_STYLE_DISPLAY_TABLE_CELL) wanted = TBOX_STYLE_DISPLAY_TABLE_CELL;
        } else if (stage == 1) {
            if (at == TBOX_STYLE_DISPLAY_TABLE_CELL && role != TBOX_STYLE_DISPLAY_TABLE_ROW) wanted = TBOX_STYLE_DISPLAY_TABLE_ROW;
        } else if (tbox_table_proper_child(at) && tbox_table_misparented(at, role)) {
            wanted = tbox_table_copy_style(ctx, parent)->display == TBOX_STYLE_DISPLAY_INLINE ? TBOX_STYLE_DISPLAY_INLINE_TABLE : TBOX_STYLE_DISPLAY_TABLE;
        }
        if (transparent) {
            tbox_table_append(wrapper != NULL ? wrapper : parent, child);
        } else if (wanted != TBOX_STYLE_DISPLAY_BLOCK) {
            if (wrapper == NULL || tbox_table_copy_style(ctx, wrapper)->display != wanted) {
                wrapper = tbox_table_anonymous(ctx, parent, wanted);
                if (wrapper == NULL) return;
                tbox_table_append(parent, wrapper);
            }
            tbox_table_append(wrapper, child);
        } else {
            wrapper = NULL;
            tbox_table_append(parent, child);
        }
        child = next;
    }
}

static void tbox_table_normalize(tbox_table_fixup_context *ctx, tbox_html_node *node) {
    tbox_style_display role = tbox_layout_table_role(node, tbox_table_copy_style(ctx, node));
    tbox_table_remove_irrelevant(ctx, node, role);
    for (int stage = 0; stage < 3 && !ctx->failed; stage++) tbox_table_wrap_children(ctx, node, role, stage);
    for (tbox_html_node *child = node->first_child; child != NULL && !ctx->failed; child = child->next_sibling)
        tbox_table_normalize(ctx, child);
}

bool tbox_layout_fixup_tables(tbox_arena *arena, const tbox_html_node *root, const tbox_style_table *styles, tbox_layout_table_fixup *out) {
    if (root == NULL || !tbox_table_needs_fixup(root, styles, TBOX_STYLE_DISPLAY_BLOCK)) return false;
    *out = (tbox_layout_table_fixup){0};
    tbox_vector_init(&out->copies, arena, sizeof(tbox_table_copy), 0);
    tbox_table_fixup_context ctx = {.arena = arena, .source_styles = styles, .result = out};
    tbox_vector_init(&ctx.entries, arena, sizeof(tbox_style_entry), 0);
    tbox_html_node *copy = tbox_table_copy_node(&ctx, root);
    if (copy == NULL) return false;
    /* A private document-like container lets an isolated row/cell acquire
     * its missing parents without replacing the source root. */
    tbox_html_node holder = {.type = TBOX_HTML_NODE_DOCUMENT, .owner_document = root->owner_document};
    tbox_table_append(&holder, copy);
    tbox_table_normalize(&ctx, &holder);
    if (ctx.failed) return false;
    out->root = holder.first_child;
    if (out->root != NULL) out->root->parent = root->parent;
    out->styles = (tbox_style_table){.items = ctx.entries.data, .count = ctx.entries.length, .fallback = styles};
    tbox_style_table_reindex(arena, &out->styles);
    return true;
}

static const tbox_html_node *tbox_table_source(const tbox_layout_table_fixup *fixup, const tbox_html_node *node) {
    const tbox_table_copy *entry = tbox_table_record_find(fixup, node);
    return entry != NULL ? entry->source : node;
}

void tbox_layout_restore_table_nodes(tbox_layout_box *box, const tbox_layout_table_fixup *fixup) {
    for (; box != NULL; box = box->next_sibling) {
        box->node = tbox_table_source(fixup, box->node);
        tbox_layout_restore_table_nodes(box->first_child, fixup);
    }
}
