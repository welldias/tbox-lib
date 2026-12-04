#include "tbox_layout_internal.h"

tbox_layout_box *tbox_layout_build_positioned(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles,
    tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_positioned_context context, tbox_rect static_area, bool rtl) {
    const tbox_style *style = tbox_layout_style_or_default(styles, node);
    tbox_rect basis = style->position == TBOX_STYLE_POSITION_FIXED ? context.viewport : context.nearest_ancestor;
    tbox_layout_containing_block container = {basis.x, basis.y, basis.width, basis.height, true};
    bool static_x = style->offset[3].kind == TBOX_STYLE_LENGTH_AUTO && style->offset[1].kind == TBOX_STYLE_LENGTH_AUTO;
    bool static_y = style->offset[0].kind == TBOX_STYLE_LENGTH_AUTO && style->offset[2].kind == TBOX_STYLE_LENGTH_AUTO;
    tbox_layout_forced_size forced = {0};
    if (static_x && style->width.kind == TBOX_STYLE_LENGTH_AUTO && !tbox_layout_is_replaced_image(node) && !tbox_layout_tag(node, "svg") &&
        !tbox_layout_is_textarea(node) && style->aspect_ratio == 0) {
        double available = rtl ? static_area.x + static_area.width - basis.x : basis.x + basis.width - static_area.x;
        tbox_layout_intrinsic outer = tbox_layout_intrinsic_outer(arena, node, styles, fonts, images);
        /* Intrinsic measurement treats percentages as zero. This box's
         * own exterior can now resolve them against its containing block. */
        for (size_t side = 1; side <= 3; side += 2) {
            double delta = style->padding[side].kind == TBOX_STYLE_LENGTH_PERCENT ? tbox_layout_resolve_edge(style->padding[side], basis.width) : 0;
            if (style->margin[side].kind == TBOX_STYLE_LENGTH_PERCENT) delta += tbox_layout_resolve_edge(style->margin[side], basis.width);
            outer.min += delta;
            outer.max += delta;
        }
        double width = available > outer.max ? outer.max : available < outer.min ? outer.min : available;
        if (style->width_keyword == TBOX_STYLE_SIZE_KEYWORD_MIN_CONTENT) width = outer.min;
        if (style->width_keyword == TBOX_STYLE_SIZE_KEYWORD_MAX_CONTENT) width = outer.max;
        width -= tbox_layout_resolve_edge(style->margin[1], basis.width) + tbox_layout_resolve_edge(style->margin[3], basis.width);
        double edges = tbox_layout_resolve_edge(style->padding[1], basis.width) + tbox_layout_resolve_edge(style->padding[3], basis.width) +
            tbox_style_border_side_width(style, 1) + tbox_style_border_side_width(style, 3);
        width = tbox_layout_constrain_width(style, width - edges, basis.width, edges) + edges;
        forced = (tbox_layout_forced_size){true, false, width > 0 ? width : 0, 0};
    }
    tbox_layout_box *box = tbox_layout_build_element_sized(arena, node, styles, fonts, images, container, static_area.y, context, NULL, 0, forced.has_width ? &forced : NULL);
    double dx = 0, dy = 0;
    if (static_x) dx = static_area.x + (rtl ? static_area.width - box->margin_box.width : 0) - box->margin_box.x;
    if (static_y) dy = static_area.y - box->margin_box.y;
    if (dx != 0 || dy != 0) tbox_layout_translate_contained(box, dx, dy);
    return box;
}

typedef struct tbox_layout_positioned_pass {
    tbox_arena *arena;
    const tbox_style_table *styles;
    tbox_font_face_cache *fonts;
    tbox_image_cache *images;
} tbox_layout_positioned_pass;

static bool tbox_layout_positioned_special(const tbox_style *style) {
    return style != NULL && (style->display == TBOX_STYLE_DISPLAY_GRID || style->display == TBOX_STYLE_DISPLAY_INLINE_GRID ||
        style->display == TBOX_STYLE_DISPLAY_FLEX || style->display == TBOX_STYLE_DISPLAY_INLINE_FLEX);
}

static bool tbox_layout_positioned_vertical(const tbox_style *style) {
    return style->offset[2].kind != TBOX_STYLE_LENGTH_AUTO || style->offset[0].kind == TBOX_STYLE_LENGTH_PERCENT ||
        style->height.kind == TBOX_STYLE_LENGTH_PERCENT || style->min_height.kind == TBOX_STYLE_LENGTH_PERCENT ||
        style->max_height.kind == TBOX_STYLE_LENGTH_PERCENT;
}

static void tbox_layout_positioned_walk(const tbox_layout_positioned_pass *pass, tbox_layout_box *box,
    tbox_layout_positioned_context context, bool nearest_supported, bool viewport_supported, bool translated) {
    const tbox_style *style = box->style;
    if (style != NULL && box->node != NULL)
        tbox_layout_quirks_height_context(box->node, style, box->content_box.height,
            style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && context.quirks_height_definite), &context);
    /* Frame-relative coordinates are finalized by the writing-mode path. */
    if ((style == NULL && box->has_transform) || (style != NULL && style->layout_frame != TBOX_STYLE_FRAME_NONE)) return;
    bool special = tbox_layout_positioned_special(style);
    translated |= tbox_layout_table_root(box->node, box->style);
    if (style != NULL && (style->position != TBOX_STYLE_POSITION_STATIC || tbox_style_has_transform(style))) {
        context.nearest_ancestor = box->padding_box;
        nearest_supported = !special;
        if (tbox_style_has_transform(style)) {
            context.viewport = box->padding_box;
            viewport_supported = !special;
        }
    }
    tbox_layout_box *previous = NULL;
    for (tbox_layout_box *child = box->first_child; child != NULL;) {
        tbox_layout_box *next = child->next_sibling;
        const tbox_style *child_style = child->style;
        bool fixed = child_style != NULL && child_style->position == TBOX_STYLE_POSITION_FIXED;
        bool absolute = child_style != NULL && child_style->position == TBOX_STYLE_POSITION_ABSOLUTE;
        if (!special && child->node != NULL && (absolute || fixed) &&
            (fixed ? viewport_supported : nearest_supported) && (translated || tbox_layout_positioned_vertical(child_style))) {
            const tbox_style *static_parent = child->node->parent != NULL && child->node->parent->type == TBOX_HTML_NODE_ELEMENT ?
                tbox_layout_style_or_default(pass->styles, child->node->parent) : box->style;
            bool rtl = static_parent != NULL && static_parent->direction_rtl;
            tbox_layout_box *replacement = tbox_layout_build_positioned(pass->arena, child->node, pass->styles, pass->fonts, pass->images,
                context, child->margin_box, rtl);
            replacement->parent = box;
            replacement->next_sibling = next;
            if (previous == NULL) box->first_child = replacement;
            else previous->next_sibling = replacement;
            if (box->last_child == child) box->last_child = replacement;
            child = replacement;
        }
        tbox_layout_positioned_walk(pass, child, context, nearest_supported, viewport_supported, translated);
        previous = child;
        child = next;
    }
}

void tbox_layout_finalize_positioned(tbox_arena *arena, tbox_layout_box *box, const tbox_style_table *styles,
    tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_rect viewport) {
    if (box == NULL) return;
    tbox_layout_positioned_pass pass = {arena, styles, fonts, images};
    tbox_layout_positioned_context context = {.nearest_ancestor = viewport, .viewport = viewport, .quirks_height = viewport.height,
        .quirks_height_definite = box->node != NULL && tbox_html_document_compat_mode(box->node->owner_document) == TBOX_HTML_QUIRKS};
    tbox_layout_positioned_walk(&pass, box, context, true, true, false);
}
