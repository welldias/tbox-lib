#include "tbox_layout_internal.h"

static bool tbox_layout_quirks_internal_table(const tbox_html_node *node, const tbox_style *style) {
    tbox_style_display role = tbox_layout_table_role(node, style);
    return role >= TBOX_STYLE_DISPLAY_TABLE_CAPTION && role <= TBOX_STYLE_DISPLAY_TABLE_CELL;
}

bool tbox_layout_quirks_empty_table(const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles) {
    if (tbox_html_document_compat_mode(node->owner_document) != TBOX_HTML_QUIRKS || !tbox_layout_tag(node, "table") ||
        (style->display != TBOX_STYLE_DISPLAY_BLOCK && style->display != TBOX_STYLE_DISPLAY_TABLE))
        return false;
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (child->type != TBOX_HTML_NODE_ELEMENT || tbox_layout_style_or_default(styles, child)->display == TBOX_STYLE_DISPLAY_NONE)
            continue;
        tbox_style_display role = tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child));
        if (role == TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP ||
            role == TBOX_STYLE_DISPLAY_TABLE_CAPTION || role == TBOX_STYLE_DISPLAY_TABLE_ROW)
            return false;
        if (role == TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP)
            for (const tbox_html_node *col = child->first_child; col != NULL; col = col->next_sibling)
                if (tbox_layout_table_role(col, tbox_layout_style_or_default(styles, col)) == TBOX_STYLE_DISPLAY_TABLE_COLUMN)
                    return false;
    }
    return true;
}

tbox_layout_containing_block tbox_layout_quirks_height_basis(const tbox_html_node *node, const tbox_style *style, tbox_layout_containing_block container, tbox_layout_positioned_context context) {
    if (tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS && style->writing_mode == TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB && style->height.kind == TBOX_STYLE_LENGTH_PERCENT && !container.height_definite && style->position != TBOX_STYLE_POSITION_ABSOLUTE && style->position != TBOX_STYLE_POSITION_FIXED && !tbox_layout_quirks_internal_table(node, style) && context.quirks_height_definite) {
        container.height          = context.quirks_height;
        container.height_definite = true;
    }
    return container;
}

void tbox_layout_quirks_height_context(const tbox_html_node *node, const tbox_style *style, double height, bool definite, tbox_layout_positioned_context *context) {
    if (tbox_html_document_compat_mode(node->owner_document) != TBOX_HTML_QUIRKS)
        return;
    if (style->display == TBOX_STYLE_DISPLAY_INLINE)
        return; /* not a containing block */
    bool barrier = tbox_layout_quirks_internal_table(node, style) || style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->display == TBOX_STYLE_DISPLAY_FLEX || style->display == TBOX_STYLE_DISPLAY_INLINE_FLEX || style->display == TBOX_STYLE_DISPLAY_GRID || style->display == TBOX_STYLE_DISPLAY_INLINE_GRID;
    if (barrier || style->height.kind != TBOX_STYLE_LENGTH_AUTO) {
        context->quirks_height          = height;
        context->quirks_height_definite = definite;
    }
}

static void tbox_layout_quirks_grow(tbox_layout_box *box, double border_height) {
    double growth = border_height - box->border_box.height;
    if (growth <= 0.0)
        return;
    box->margin_box.height += growth;
    box->border_box.height += growth;
    box->padding_box.height += growth;
    box->content_box.height += growth;
}

/* Horizontal fill quirks change the used size, without making the
 * computed height definite. Run before the positioned finalization. */
void tbox_layout_quirks_fill(tbox_layout_box *root, tbox_rect viewport) {
    if (root == NULL || !tbox_layout_tag(root->node, "html") || root->style == NULL || tbox_html_document_compat_mode(root->node->owner_document) != TBOX_HTML_QUIRKS || root->style->writing_mode != TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB)
        return;
    if (root->style->height.kind == TBOX_STYLE_LENGTH_AUTO) {
        double margins = root->margin_box.height - root->border_box.height;
        tbox_layout_quirks_grow(root, viewport.height - margins);
    }
    for (tbox_layout_box *body = root->first_child; body != NULL; body = body->next_sibling) {
        if (!tbox_layout_tag(body->node, "body"))
            continue;
        const tbox_style *style = body->style;
        if (style == NULL || style->height.kind != TBOX_STYLE_LENGTH_AUTO || style->writing_mode != TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB || style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED || style->float_side != TBOX_STYLE_FLOAT_NONE || style->column_span_all || style->display == TBOX_STYLE_DISPLAY_INLINE || style->display == TBOX_STYLE_DISPLAY_INLINE_BLOCK || style->display == TBOX_STYLE_DISPLAY_INLINE_FLEX || style->display == TBOX_STYLE_DISPLAY_INLINE_GRID)
            return;
        double margins = body->margin_box.height - body->border_box.height;
        tbox_layout_quirks_grow(body, root->content_box.height - margins);
        return;
    }
}
