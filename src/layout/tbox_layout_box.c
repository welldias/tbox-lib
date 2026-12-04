#include "tbox_layout_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static tbox_layout_box *tbox_layout_legend_box(tbox_layout_box *box, const tbox_html_node *legend) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node == legend) return box;
        tbox_layout_box *found = tbox_layout_legend_box(box->first_child, legend);
        if (found != NULL) return found;
    }
    return NULL;
}

/* The first element child of a <fieldset>, when it is a <legend>. */
static const tbox_html_node *tbox_layout_rendered_legend(const tbox_html_node *fieldset) {
    if (!tbox_layout_tag(fieldset, "fieldset")) return NULL;
    const tbox_html_node *first = fieldset->first_child;
    while (first != NULL && first->type != TBOX_HTML_NODE_ELEMENT) first = first->next_sibling;
    return tbox_layout_tag(first, "legend") ? first : NULL;
}

/* Builds and positions the box for one ELEMENT `node` (already known to not
 * be display:none -- the caller checks that before recursing, see
 * tbox_layout_build_children and tbox_layout_build) against `container`
 * (its parent's, or the viewport's, content box -- or, for an
 * `absolute`/`fixed` box, the positioned containing block tbox_layout_build_children
 * already carved out for it) with its margin_box's top edge at `cursor_y`
 * (flow boxes only -- an `absolute`/`fixed` box ignores `cursor_y` entirely
 * and positions itself against `container.x`/`container.y` instead, see
 * below). `positioned_context`  is what this box's OWN descendants,
 * if any, will use to position themselves if they turn out to be
 * `absolute`/`fixed` -- see tbox_layout_positioned_context above. */
tbox_layout_box *tbox_layout_build_element(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const double *row_column_widths, size_t row_column_count) {
    return tbox_layout_build_element_sized(arena, node, styles, fonts, images, container, cursor_y, positioned_context, row_column_widths, row_column_count, NULL);
}

tbox_layout_box *tbox_layout_build_element_sized(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const double *row_column_widths, size_t row_column_count, const tbox_layout_forced_size *forced) {
    return tbox_layout_build_element_margins(arena, node, styles, fonts, images, container, cursor_y, positioned_context, row_column_widths, row_column_count, forced, NULL);
}

tbox_layout_box *tbox_layout_build_element_margins(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const double *row_column_widths, size_t row_column_count, const tbox_layout_forced_size *forced, tbox_layout_margin_result *out) {
    const tbox_style *style                  = tbox_layout_style_or_default(styles, node);
    bool height_border_box = style->box_sizing == TBOX_STYLE_BOX_SIZING_BORDER_BOX ||
        (tbox_layout_table_cell(node, style) && tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS);
    tbox_layout_margin_result margins = {
        .before = tbox_layout_margin_make(tbox_layout_resolve_edge(style->margin[0], container.width)),
        .after = tbox_layout_margin_make(tbox_layout_resolve_edge(style->margin[2], container.width))
    };
    if (out != NULL) *out = margins;
    if (tbox_layout_frame_change(style)) /* a vertical writing mode starts here */
        return tbox_layout_build_orthogonal(arena, node, styles, fonts, images, container, cursor_y, positioned_context, forced);
    tbox_layout_classification kind          = tbox_layout_classify(node, style, styles, row_column_widths, row_column_count);
    bool is_svg                              = tbox_layout_tag(node, "svg");
    bool is_text_tag                         = kind.text && !is_svg;
    bool is_image_input                      = kind.image;
    bool is_table                            = kind.table;
    bool empty_table_quirk = is_table && tbox_layout_quirks_empty_table(node, style, styles);
    bool is_table_row                        = kind.table_row;
    tbox_layout_table_geometry table_geometry = {0};
    bool is_flex                             = kind.flex;
    tbox_layout_replaced_image image_content = { 0 };
    if (is_image_input)
        image_content = tbox_layout_image_prepare(arena, node, style, fonts, images);

    /* RELATIVE/ABSOLUTE/FIXED/STICKY all count as "positioned" for
     * being a containing block (see tbox_layout_positioned_context), but
     * only ABSOLUTE/FIXED are actually placed by resolving left/right/top/
     * bottom against `container` instead of flowing at `cursor_y` -- RELATIVE
     * and STICKY (== RELATIVE, see docs/dev/historico.md's scope) still flow
     * normally and only shift visually, unchanged since v4. */
    bool is_out_of_flow = (style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED);
    tbox_layout_containing_block height_container = tbox_layout_quirks_height_basis(node, style, container, positioned_context);
    /* Zero-initialized: text_runs/text_run_count/parent/first_child/
     * last_child/next_sibling all start at their empty/NULL default and are
     * only overwritten where this function (or tbox_layout_build_children,
     * for the sibling links) has something to put there. */
    tbox_layout_box *box = (tbox_layout_box *)tbox_arena_alloc_zero(arena, sizeof(tbox_layout_box));
    box->node            = node;
    box->style           = style;
    box->table_suppress_border = empty_table_quirk;

    /* A box that establishes a block formatting context (and the root)
     * gives its descendants a fresh set of floats, which it contains. */
    bool new_bfc = positioned_context.floats == NULL || tbox_layout_establishes_bfc(node, style, styles);
    if (new_bfc)
        positioned_context.floats = tbox_layout_floats_create(arena);

    double margin_top    = tbox_layout_resolve_edge(style->margin[0], container.width);
    double margin_right  = tbox_layout_resolve_edge(style->margin[1], container.width);
    double margin_bottom = tbox_layout_resolve_edge(style->margin[2], container.width);
    double margin_left   = tbox_layout_resolve_edge(style->margin[3], container.width);

    double padding_top    = tbox_layout_resolve_edge(style->padding[0], container.width);
    double padding_right  = tbox_layout_resolve_edge(style->padding[1], container.width);
    double padding_bottom = tbox_layout_resolve_edge(style->padding[2], container.width);
    double padding_left   = tbox_layout_resolve_edge(style->padding[3], container.width);

    /* `border` occupies space exactly like padding does, but only when
     * `border-style: solid` actually applies; a declared border-width/color
     * without `solid` (or with the initial `none`) occupies zero space,
     * same as not declaring `border` at all. */
    double border_top       = empty_table_quirk ? 0.0 : tbox_style_border_side_width(style, 0);
    double border_right     = empty_table_quirk ? 0.0 : tbox_style_border_side_width(style, 1);
    double border_bottom    = empty_table_quirk ? 0.0 : tbox_style_border_side_width(style, 2);
    double border_left      = empty_table_quirk ? 0.0 : tbox_style_border_side_width(style, 3);
    double horizontal_edges = padding_left + padding_right + border_left + border_right;
    double vertical_edges   = padding_top + padding_bottom + border_top + border_bottom;
    tbox_layout_positioned_context children_quirks_context = positioned_context;
    if (tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS) {
        bool definite = style->height.kind == TBOX_STYLE_LENGTH_PX ||
            (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite);
        double height = definite ? tbox_style_length_resolve(style->height, height_container.height) : 0.0;
        if (height_border_box) height = fmax(0.0, height - vertical_edges);
        height = tbox_layout_constrain_height_box(style, height, container.height, container.height_definite, vertical_edges, height_border_box);
        tbox_layout_quirks_height_context(node, style, height, definite, &children_quirks_context);
    }


    /* Width: the same rule for every node, text-tag or not -- see
     * docs/dev/historico.md's clarification that measured text never resizes the
     * box (D4). Border counts against the available width in the AUTO
     * branch exactly like padding does. */
    double content_width;
    switch (style->width.kind) {
    case TBOX_STYLE_LENGTH_PX:
        content_width = style->width.value - (style->box_sizing == TBOX_STYLE_BOX_SIZING_BORDER_BOX ? horizontal_edges : 0.0);
        break;
    case TBOX_STYLE_LENGTH_PERCENT:
        content_width = tbox_style_length_resolve(style->width, container.width) - (style->box_sizing == TBOX_STYLE_BOX_SIZING_BORDER_BOX ? horizontal_edges : 0.0);
        break;
    case TBOX_STYLE_LENGTH_AUTO:
    default:
        content_width = container.width - margin_left - margin_right - horizontal_edges;
        /* An absolute/fixed box with both `left` and `right` stretches
         * between them (CSS2.1 10.3.7), instead of taking the whole width. */
        if (is_out_of_flow && style->offset[1].kind != TBOX_STYLE_LENGTH_AUTO && style->offset[3].kind != TBOX_STYLE_LENGTH_AUTO) {
            content_width -= tbox_layout_resolve_edge(style->offset[1], container.width) + tbox_layout_resolve_edge(style->offset[3], container.width);
        } else if (is_out_of_flow && !is_image_input && !tbox_layout_is_textarea(node) && style->width_keyword == TBOX_STYLE_SIZE_KEYWORD_NONE) {
            /* Otherwise it is shrink-to-fit (CSS2.1 10.3.7): its content's
             * max-content width, at most what is left of the containing
             * block beside its `left` (or `right`), at least min-content. */
            double offset = style->offset[3].kind != TBOX_STYLE_LENGTH_AUTO ? tbox_layout_resolve_edge(style->offset[3], container.width) :
                            style->offset[1].kind != TBOX_STYLE_LENGTH_AUTO ? tbox_layout_resolve_edge(style->offset[1], container.width) : 0.0;
            tbox_layout_intrinsic outer = tbox_layout_intrinsic_outer(arena, node, styles, fonts, images);
            double outside              = margin_left + margin_right + horizontal_edges;
            double available            = content_width - offset;
            double minimum = outer.min - outside, maximum = outer.max - outside;
            content_width = available > maximum ? maximum : available < minimum ? minimum : available;
        }
        /* The rendered legend is block-level but shrink-to-fit (HTML's
         * rendering rules), so it never shares a line with the content. */
        if (!is_out_of_flow && style->width_keyword == TBOX_STYLE_SIZE_KEYWORD_NONE && node->parent != NULL &&
            tbox_layout_rendered_legend(node->parent) == node) {
            tbox_layout_intrinsic outer = tbox_layout_intrinsic_outer(arena, node, styles, fonts, images);
            double outside              = margin_left + margin_right + horizontal_edges;
            double minimum = outer.min - outside, maximum = outer.max - outside;
            content_width = content_width > maximum ? maximum : content_width < minimum ? minimum : content_width;
        }
        if (is_svg)
            content_width = tbox_layout_svg_auto_width(node, style, vertical_edges);
        if (is_image_input)
            content_width = tbox_layout_image_auto_width(&image_content, style, height_container, vertical_edges);
        if (tbox_layout_is_textarea(node))
            content_width = tbox_layout_textarea_auto_width(node, style, fonts, content_width);
        /* min-/max-/fit-content: the intrinsic widths instead of filling
         * the containing block (fit-content: the available width, kept
         * between the two). */
        if (style->width_keyword != TBOX_STYLE_SIZE_KEYWORD_NONE && !is_image_input && !tbox_layout_is_textarea(node) && !is_table_row) {
            tbox_layout_intrinsic outer = tbox_layout_intrinsic_outer(arena, node, styles, fonts, images);
            double outside              = margin_left + margin_right + horizontal_edges;
            double minimum = outer.min - outside, maximum = outer.max - outside;
            if (style->width_keyword == TBOX_STYLE_SIZE_KEYWORD_MIN_CONTENT)
                content_width = minimum;
            else if (style->width_keyword == TBOX_STYLE_SIZE_KEYWORD_MAX_CONTENT)
                content_width = maximum;
            else
                content_width = content_width > maximum ? maximum : content_width < minimum ? minimum : content_width;
        }
        break;
    }
    if (row_column_widths != NULL && row_column_count == 0 && tbox_layout_table_cell(node, style))
        content_width = container.width - margin_left - margin_right - padding_left - padding_right - border_left - border_right;
    if (content_width < 0.0)
        content_width = 0.0;
    /* Grid cells take their final width from the column algorithm, where
     * min-width is included as a column constraint. Clamping a cell alone
     * would leave gaps or overlap its neighbors. */
    if (!is_table_row && !tbox_layout_table_cell(node, style))
        content_width = tbox_layout_constrain_width(style, content_width, container.width, horizontal_edges);
    if (forced != NULL && forced->has_width)
        content_width = forced->width > horizontal_edges ? forced->width - horizontal_edges : 0.0;

    /* aspect-ratio (width / height, of box-sizing's box): an auto height
     * follows the width; an auto width follows a definite height. Content
     * taller than the ratio still grows the box unless it clips (CSS's
     * automatic minimum size). */
    bool ratio_height           = false;
    double ratio_content_height = 0.0;
    if (style->aspect_ratio > 0.0 && !is_image_input && !is_table && !is_table_row && !(forced != NULL && forced->has_height)) {
        bool border_box     = style->box_sizing == TBOX_STYLE_BOX_SIZING_BORDER_BOX;
        bool height_defined = style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite);
        if (!height_defined) {
            double outer         = (border_box ? content_width + horizontal_edges : content_width) / style->aspect_ratio;
            ratio_content_height = border_box ? outer - vertical_edges : outer;
            if (ratio_content_height < 0.0)
                ratio_content_height = 0.0;
            ratio_content_height = tbox_layout_constrain_height_box(style, ratio_content_height, container.height, container.height_definite, vertical_edges, height_border_box);
            ratio_height         = true;
        } else if (style->width.kind == TBOX_STYLE_LENGTH_AUTO && !(forced != NULL && forced->has_width) && !tbox_layout_table_cell(node, style)) {
            double outer  = tbox_style_length_resolve(style->height, height_container.height) * style->aspect_ratio;
            content_width = border_box ? outer - horizontal_edges : outer;
            if (content_width < 0.0)
                content_width = 0.0;
            content_width = tbox_layout_constrain_width(style, content_width, container.width, horizontal_edges);
        }
    }
    /* A stable scrollbar consumes a strip inside the existing padding box. */
    if (style->scrollbar_gutter_stable && style->scrollbar_width != TBOX_STYLE_SCROLLBAR_WIDTH_NONE &&
        style->overflow_y != TBOX_STYLE_OVERFLOW_Y_VISIBLE && style->overflow_y != TBOX_STYLE_OVERFLOW_Y_CLIP) {
        double gutter = tbox_style_scrollbar_size(style, content_width);
        if (gutter > content_width) gutter = content_width;
        content_width -= gutter;
        padding_right += gutter;
        box->scrollbar_gutter = gutter;
    }
    bool ratio_grows = ratio_height && (style->overflow_y == TBOX_STYLE_OVERFLOW_Y_VISIBLE || style->overflow_y == TBOX_STYLE_OVERFLOW_Y_CLIP);

    bool height_auto = style->height.kind == TBOX_STYLE_LENGTH_AUTO ||
        (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && !height_container.height_definite);
    bool normal_block = !new_bfc && !is_image_input && !is_svg && !is_table && !is_table_row &&
        !tbox_layout_table_cell(node, style) && !tbox_layout_is_multicol(style) &&
        style->display == TBOX_STYLE_DISPLAY_BLOCK &&
        !tbox_layout_tag(node, "fieldset") && !tbox_layout_tag(node, "legend");
    margins.allow_before = normal_block && border_top == 0 && padding_top == 0;
    margins.allow_after = normal_block && border_bottom == 0 && padding_bottom == 0 && height_auto && !ratio_height && !(forced != NULL && forced->has_height);
    double minimum_height = tbox_layout_constrain_height_box(style, 0, container.height, container.height_definite, vertical_edges, height_border_box);
    margins.minimum = minimum_height > 0;
    margins.through = margins.allow_before && normal_block && border_bottom == 0 && padding_bottom == 0 &&
        minimum_height == 0 && (height_auto || (style->height.kind == TBOX_STYLE_LENGTH_PX && style->height.value == 0)) &&
        !ratio_height && !(forced != NULL && forced->has_height);

    double content_x;
    double content_y;
    double relative_x = 0;
    const tbox_style *flow_parent = node->parent != NULL && node->parent->type == TBOX_HTML_NODE_ELEMENT ?
        tbox_layout_style_or_default(styles, node->parent) : NULL;

    if (is_out_of_flow) {
        /* absolute/fixed geometry -- resolve the MARGIN BOX
         * position against `container` (already the right positioned
         * containing block by construction, see tbox_layout_build_children)
         * instead of flowing at cursor_y. See docs/dev/historico.md "Layout Tree
         * -- geometria de absolute/fixed" and tbox_layout_resolve_absolute_edge
         * above for the full rationale. */

        /* Horizontal: never circular -- content_width above is already
         * resolved against container.width regardless of position, so
         * margin_box.width is known outright before positioning. */
        double border_box_width = content_width + horizontal_edges;
        double border_box_x = tbox_layout_absolute_axis(style, true, tbox_layout_containing_direction(node, style, styles), container.x, container.width, border_box_width, &margin_left, &margin_right);
        content_x               = border_box_x + border_left + padding_left;

        /* Provisional vertical origin for laying out content. The axis
         * equation is reapplied with the final border height below. */
        bool top_auto           = style->offset[0].kind == TBOX_STYLE_LENGTH_AUTO;
        bool bottom_auto        = style->offset[2].kind == TBOX_STYLE_LENGTH_AUTO;
        bool height_known_early = !is_text_tag && (style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite));

        double margin_box_y;
        if (!top_auto || bottom_auto || height_known_early) {
            double margin_box_height = 0.0; /* only read by tbox_layout_resolve_absolute_edge's opposite-side branch, taken below */
            if (top_auto && !bottom_auto && height_known_early) {
                double early_content_height = (style->height.kind == TBOX_STYLE_LENGTH_PX) ? style->height.value : tbox_style_length_resolve(style->height, height_container.height);
                if (height_border_box)
                    early_content_height = early_content_height > vertical_edges ? early_content_height - vertical_edges : 0.0;
                early_content_height           = tbox_layout_constrain_height_box(style, early_content_height, container.height, container.height_definite, vertical_edges, height_border_box);
                double early_border_box_height = early_content_height + vertical_edges;
                margin_box_height              = early_border_box_height + margin_top + margin_bottom;
            }
            margin_box_y = tbox_layout_resolve_absolute_edge(style->offset[0], style->offset[2], container.y, container.height, margin_box_height);
        } else {
            margin_box_y = container.y; /* provisional until content height is known */
        }

        double border_box_y = margin_box_y + margin_top;
        content_y           = border_box_y + border_top + padding_top;
    } else {
        bool item = flow_parent != NULL && (flow_parent->display == TBOX_STYLE_DISPLAY_FLEX || flow_parent->display == TBOX_STYLE_DISPLAY_INLINE_FLEX ||
            flow_parent->display == TBOX_STYLE_DISPLAY_GRID || flow_parent->display == TBOX_STYLE_DISPLAY_INLINE_GRID);
        bool block = style->display == TBOX_STYLE_DISPLAY_BLOCK || style->display == TBOX_STYLE_DISPLAY_FLEX || style->display == TBOX_STYLE_DISPLAY_GRID || style->display == TBOX_STYLE_DISPLAY_TABLE;
        if (block && !item && !is_table && !is_table_row && !tbox_layout_table_cell(node, style) && style->float_side == TBOX_STYLE_FLOAT_NONE) {
            tbox_layout_block_margins(style, flow_parent != NULL && flow_parent->direction_rtl, container.width,
                content_width + padding_left + padding_right + border_left + border_right, &margin_left, &margin_right);
        }
        content_x = container.x + margin_left + padding_left + border_left;
        content_y = cursor_y + margin_top + padding_top + border_top;
    }

    /* `position: relative` -- a pure visual-coordinate shift, no
     * new containing-block concept (confirmed in docs/dev/historico.md). Applied
     * to content_x/content_y BEFORE anything below derives from them --
     * children_container (so the whole subtree shifts automatically) and
     * content_box/padding_box/border_box/margin_box (all built from
     * content_x/content_y further down). Deliberately NOT applied to
     * cursor_y/margin_box.height as seen by the sibling loop in
     * tbox_layout_build_children: those are computed independently of
     * content_x/content_y (cursor_y is the function's own parameter, and
     * margin_box.height only ever depends on content_height/padding/
     * border/margin, never x/y), so a `position: relative` box never
     * disturbs the normal flow of any other element, exactly as CSS
     * specifies. `position: sticky` takes this exact same branch --
     * docs/dev/historico.md documents `sticky` as an exact synonym of `relative`
     * (no scrollport anywhere in the project for a "stuck" threshold to ever
     * cross), so it must resolve to IDENTICAL geometry given the same
     * offsets, not just similar. */
    /* sticky boxes are placed by Context once scroll offsets are known
     * (tbox_context_apply_sticky), not shifted here. */
    if (style->position == TBOX_STYLE_POSITION_RELATIVE) {
        double dx = tbox_layout_resolve_offset(style->offset[3], style->offset[1], container.width, true);
        bool rtl = node->parent != NULL && node->parent->type == TBOX_HTML_NODE_ELEMENT &&
            tbox_layout_style_or_default(styles, node->parent)->direction_rtl;
        if (rtl && style->offset[3].kind != TBOX_STYLE_LENGTH_AUTO && style->offset[1].kind != TBOX_STYLE_LENGTH_AUTO)
            dx = -tbox_layout_resolve_offset(style->offset[1], style->offset[3], container.width, true);
        double dy = tbox_layout_resolve_offset(style->offset[0], style->offset[2], container.height, container.height_definite);
        content_x += dx;
        relative_x = dx;
        content_y += dy;
    }

    /* Same stretch vertically (CSS2.1 10.6.4): auto height with both `top`
     * and `bottom` fills the containing block between them. */
    bool stretch_height     = is_out_of_flow && style->height.kind == TBOX_STYLE_LENGTH_AUTO && style->offset[0].kind != TBOX_STYLE_LENGTH_AUTO && style->offset[2].kind != TBOX_STYLE_LENGTH_AUTO && container.height_definite;
    double stretched_height = container.height - margin_top - margin_bottom - vertical_edges - tbox_layout_resolve_edge(style->offset[0], container.height) - tbox_layout_resolve_edge(style->offset[2], container.height);
    if (stretched_height < 0.0)
        stretched_height = 0.0;
    double content_height;
    if (is_svg) {
        content_height = tbox_layout_svg_height(node, style, container, content_width, vertical_edges);
        if (forced != NULL && forced->has_height)
            content_height = forced->height > vertical_edges ? forced->height - vertical_edges : 0;
    } else if (is_image_input) {
        content_height = tbox_layout_image_height(&image_content, style, height_container, content_width, vertical_edges);
    } else if (is_flex || kind.grid) {
        bool height_definite = false;
        if (forced != NULL && forced->has_height) {
            content_height  = forced->height > vertical_edges ? forced->height - vertical_edges : 0.0;
            height_definite = true;
        } else if (style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite)) {
            content_height = style->height.kind == TBOX_STYLE_LENGTH_PX ? style->height.value : tbox_style_length_resolve(style->height, height_container.height);
            if (height_border_box)
                content_height = content_height > vertical_edges ? content_height - vertical_edges : 0.0;
            height_definite = true;
        } else if (stretch_height) {
            content_height  = stretched_height;
            height_definite = true;
        } else if (ratio_height) {
            content_height  = ratio_content_height;
            height_definite = true;
        } else {
            content_height = 0.0;
        }
        /* A definite max-height caps a column container's main size. */
        if (height_definite)
            content_height = tbox_layout_constrain_height_box(style, content_height, container.height, container.height_definite, vertical_edges, height_border_box);
        tbox_layout_positioned_context context_for_children = children_quirks_context;
        if (style->position != TBOX_STYLE_POSITION_STATIC || tbox_style_has_transform(style)) {
            context_for_children.nearest_ancestor = (tbox_rect){ content_x - padding_left, content_y - padding_top, content_width + padding_left + padding_right, content_height + padding_top + padding_bottom };
            if (tbox_style_has_transform(style))
                context_for_children.viewport = context_for_children.nearest_ancestor;
        }
        double min_height = tbox_layout_constrain_height_box(style, 0.0, container.height, container.height_definite, vertical_edges, height_border_box);
        double max_height = tbox_layout_constrain_height_box(style, TBOX_LAYOUT_FLEX_INFINITE, container.height, container.height_definite, vertical_edges, height_border_box);
        double extent     = (kind.grid ? tbox_layout_build_grid : tbox_layout_build_flex)(arena, node, style, styles, fonts, images, content_x, content_y, content_width, content_height, height_definite, min_height, max_height, box, context_for_children);
        if (positioned_context.cell_measure != NULL && positioned_context.cell_measure->node == node)
            positioned_context.cell_measure->content_height = extent;
        if (!height_definite)
            content_height = extent;
    } else if (is_text_tag) {
        /* Text-tag leaf: no child boxes even though the DOM node may have
         * element descendants (e.g. <b> inside a <p>) -- those only
         * contribute words to this box's own text_runs (, real
         * inline formatting context -- see tbox_layout_build_text_runs),
         * never a box of their own. Height is the sum of the wrapped
         * lines' heights (zero when content fully collapses) -- see
         * tbox_layout_build_text_runs's doc comment. */
        tbox_layout_positioned_context context_for_children = children_quirks_context;
        if (style->position != TBOX_STYLE_POSITION_STATIC || tbox_style_has_transform(style)) { /* height unknown yet, same simplification as blocks */
            context_for_children.nearest_ancestor = (tbox_rect){ content_x - padding_left, content_y - padding_top, content_width + padding_left + padding_right, padding_top + padding_bottom };
            if (tbox_style_has_transform(style))
                context_for_children.viewport = context_for_children.nearest_ancestor;
        }
        /* Gauge children are fallback text in the DOM, not visible control content. */
        const tbox_html_node *text_children = (tbox_layout_tag(node, "progress") || tbox_layout_tag(node, "meter")) ? NULL : node->first_child;
        content_height = tbox_layout_tag(node, "ruby") ?
            tbox_layout_build_ruby_runs(arena, node, styles, fonts, content_x, content_y, box) :
            tbox_layout_build_text_runs(arena, node, text_children, NULL, style, styles, fonts, images, content_x, content_y, content_width, box, &context_for_children, node, style);
        if (new_bfc && tbox_layout_floats_bottom(positioned_context.floats) > content_y + content_height)
            content_height = tbox_layout_floats_bottom(positioned_context.floats) - content_y; /* contains its floats */
        if (positioned_context.cell_measure != NULL && positioned_context.cell_measure->node == node)
            positioned_context.cell_measure->content_height = content_height;
        if (tbox_layout_tag(node, "summary") && node->parent != NULL &&
            tbox_layout_tag(node->parent, "details")) {
            bool first_summary = true;
            for (const tbox_html_node *sibling = node->parent->first_child; sibling != node; sibling = sibling->next_sibling)
                if (tbox_layout_tag(sibling, "summary")) first_summary = false;
            const tbox_font_face *face = first_summary ? tbox_layout_style_face(fonts, style) : NULL;
            if (face != NULL) {
                bool open = tbox_html_node_get_attribute(node->parent, tbox_string_view_make("open", 4)) != NULL;
                const char *marker = open ? (tbox_font_face_has_glyph(face, 0x25BE) ? "\xE2\x96\xBE" : "v") :
                    (tbox_font_face_has_glyph(face, 0x25B8) ? "\xE2\x96\xB8" : ">");
                size_t count = box->text_run_count;
                tbox_layout_text_run *runs = tbox_arena_alloc(arena, (count + 1) * sizeof(*runs));
                if (runs != NULL) {
                    runs[0] = (tbox_layout_text_run){
                        .rect = {content_x - 16.0, content_y, 14.0, tbox_font_face_line_height(face)},
                        .text = tbox_string_view_from_cstr(marker), .font = face, .style = style,
                    };
                    tbox_font_shape_into(arena, face, runs[0].text, style->letter_spacing, &runs[0].glyphs, &runs[0].glyph_count);
                    if (count > 0) memcpy(runs + 1, box->text_runs, count * sizeof(*runs));
                    box->text_runs = runs;
                    box->text_run_count = count + 1;
                }
            }
        }
        if (tbox_layout_is_textarea(node)) {
            content_height = tbox_layout_textarea_height(node, style, fonts, container, vertical_edges, content_height);
        } else if (style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite)) {
            content_height = style->height.kind == TBOX_STYLE_LENGTH_PX ? style->height.value : tbox_style_length_resolve(style->height, height_container.height);
            if (height_border_box)
                content_height = content_height > vertical_edges ? content_height - vertical_edges : 0.0;
        } else if (ratio_height && (!ratio_grows || content_height < ratio_content_height)) {
            content_height = ratio_content_height;
        }
    } else if (is_table) {
        double minimum_width = tbox_layout_constrain_width(style, 0.0, container.width, horizontal_edges);
        double minimum_height = 0.0;
        if (style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite)) {
            minimum_height = tbox_style_length_resolve(style->height, height_container.height);
            if (height_border_box) minimum_height = fmax(0.0, minimum_height - vertical_edges);
        }
        minimum_height = tbox_layout_constrain_height_box(style, minimum_height, container.height, container.height_definite, vertical_edges, height_border_box);
        if (stretch_height) minimum_height = stretched_height;
        if (forced != NULL && forced->has_height) minimum_height = fmax(0.0, forced->height - vertical_edges);
        if (empty_table_quirk) minimum_height = 0.0;
        table_geometry = (tbox_layout_table_geometry){
            .minimum_width = minimum_width, .minimum_height = minimum_height,
            .edges = {padding_top + border_top, padding_right + border_right,
                padding_bottom + border_bottom, padding_left + border_left},
        };
        content_height = tbox_layout_build_table_extended(arena, node, styles, fonts, images,
            content_x, content_y, &content_width, &table_geometry, box, positioned_context);
        content_y += table_geometry.caption_before;
    } else if (is_table_row) {
        /* NOVO (table support): same posture as the <table> branch above --
         * content always dictates a row's height. */
        content_height = tbox_layout_build_table_row_children(arena, node, styles, fonts, images, content_x, content_y, row_column_widths, row_column_count, box, positioned_context);
    } else {
        /* Container node: recurse into ELEMENT children first (their
         * containing block is this node's own content box), then decide
         * this node's own height. PX is definite outright; PERCENT is
         * definite only when the containing block's own height is (CSS2.1
         * 10.5 -- percentage height against an auto-height container
         * computes to auto, the common v0 case); anything else (AUTO, or
         * that PERCENT fallback) is shrink-to-fit: the sum of every child's
         * margin_box.height, which requires children to be laid out first. */
        bool height_definite = false;
        if (forced != NULL && forced->has_height) {
            content_height  = forced->height > vertical_edges ? forced->height - vertical_edges : 0.0;
            height_definite = true;
        } else
            switch (style->height.kind) {
            case TBOX_STYLE_LENGTH_PX:
                content_height = style->height.value;
                if (height_border_box)
                    content_height = content_height > vertical_edges ? content_height - vertical_edges : 0.0;
                height_definite = true;
                break;
            case TBOX_STYLE_LENGTH_PERCENT:
                if (height_container.height_definite) {
                    content_height = tbox_style_length_resolve(style->height, height_container.height);
                    if (height_border_box)
                        content_height = content_height > vertical_edges ? content_height - vertical_edges : 0.0;
                    height_definite = true;
                } else {
                    content_height = 0.0; /* placeholder; replaced by the children sum below */
                }
                break;
            case TBOX_STYLE_LENGTH_AUTO:
            default:
                content_height = 0.0; /* placeholder; replaced by the children sum below */
                if (stretch_height) {
                    content_height  = stretched_height;
                    height_definite = true;
                }
                break;
            }
        if (ratio_height && !height_definite) {
            content_height  = ratio_content_height;
            height_definite = true;
        }

        /* Descendants initially see the current padding box. A top-down
         * pass before painting replaces vertical dependencies with the
         * final height, after normal flow has determined it. */
        tbox_layout_positioned_context context_for_children = children_quirks_context;
        /* A transform makes the box the containing block of its fixed
         * descendants too, as in CSS. */
        if (style->position != TBOX_STYLE_POSITION_STATIC || tbox_style_has_transform(style)) {
            tbox_rect padding_box_now = {
                .x      = content_x - padding_left,
                .y      = content_y - padding_top,
                .width  = content_width + padding_left + padding_right,
                .height = content_height + padding_top + padding_bottom,
            };
            context_for_children.nearest_ancestor = padding_box_now;
            if (tbox_style_has_transform(style))
                context_for_children.viewport = padding_box_now;
        }

        tbox_layout_containing_block children_container = {
            .x               = content_x,
            .y               = content_y,
            .width           = content_width,
            .height          = content_height,
            .height_definite = height_definite,
        };
        if (tbox_layout_is_multicol(style) && height_definite) {
            content_height = tbox_layout_constrain_height_box(style, content_height, container.height, container.height_definite, vertical_edges, height_border_box);
            children_container.height = content_height;
        }
        double children_total_height = tbox_layout_is_multicol(style) ?
            tbox_layout_build_multicol(arena, node, style, styles, fonts, images, children_container, box, context_for_children) :
            tbox_layout_build_children(arena, node, styles, fonts, images, children_container, content_y, box, context_for_children, style, &margins);
        if (new_bfc && tbox_layout_floats_bottom(positioned_context.floats) > content_y + children_total_height)
            children_total_height = tbox_layout_floats_bottom(positioned_context.floats) - content_y; /* contains its floats */
        if (positioned_context.cell_measure != NULL && positioned_context.cell_measure->node == node)
            positioned_context.cell_measure->content_height = children_total_height;
        box->scroll_content_height   = children_total_height;
        /* A list item whose content starts with a block (<li><p>..</p>):
         * no anonymous box took the marker, so it hangs beside that block's
         * top, in the item's own runs. */
        const tbox_layout_box *first_in_flow = box->first_child;
        while (first_in_flow != NULL && first_in_flow->style != NULL &&
               (first_in_flow->style->position == TBOX_STYLE_POSITION_ABSOLUTE || first_in_flow->style->position == TBOX_STYLE_POSITION_FIXED ||
                tbox_layout_is_float(first_in_flow->node, first_in_flow->style)))
            first_in_flow = first_in_flow->next_sibling;
        if (first_in_flow != NULL && first_in_flow->node != NULL && box->text_run_count == 0) {
            tbox_vector marker_runs;
            tbox_vector_init(&marker_runs, arena, sizeof(tbox_layout_text_run), 0);
            tbox_layout_append_outside_marker(arena, node, style, fonts, images, content_x, first_in_flow->content_box.y, NULL, &marker_runs);
            if (marker_runs.length > 0) {
                box->text_runs      = (tbox_layout_text_run *)marker_runs.data;
                box->text_run_count = marker_runs.length;
            }
        }
        if (!height_definite || (ratio_grows && children_total_height > content_height)) {
            content_height = children_total_height;
        }
    }

    /* `container-type: size`: size containment, an auto height ignores
     * the content (the box is as tall as min-height and padding make it). */
    if (style->container_type == TBOX_CSS_CONTAINER_SIZE && !is_table && !is_table_row && !ratio_height && !(forced != NULL && forced->has_height) &&
        !(style->height.kind == TBOX_STYLE_LENGTH_PX || (style->height.kind == TBOX_STYLE_LENGTH_PERCENT && height_container.height_definite)))
        content_height = 0.0;
    if (stretch_height && !is_table)
        content_height = stretched_height; /* text boxes too, not only blocks */
    if (!is_table) content_height = tbox_layout_constrain_height_box(style, content_height, container.height, container.height_definite, vertical_edges, height_border_box);
    if (forced != NULL && forced->has_height && !is_table)
        content_height = forced->height > vertical_edges ? forced->height - vertical_edges : 0.0;

    if (is_out_of_flow) {
        double wrapper_height = content_height + vertical_edges + table_geometry.caption_before + table_geometry.caption_after;
        double border_y = tbox_layout_absolute_axis(style, false, false, container.y, container.height, wrapper_height, &margin_top, &margin_bottom);
        double target_y = border_y + border_top + padding_top + table_geometry.caption_before;
        double dy = target_y - content_y;
        if (dy != 0) tbox_layout_translate_contained(box, 0, dy);
        content_y = target_y;
    }
    if (is_table) {
        double border_width = content_width + padding_left + padding_right + border_left + border_right;
        double target_x;
        if (is_out_of_flow) {
            target_x = tbox_layout_absolute_axis(style, true, tbox_layout_containing_direction(node, style, styles), container.x, container.width,
                border_width, &margin_left, &margin_right) + border_left + padding_left;
        } else {
            tbox_layout_block_margins(style, flow_parent != NULL && flow_parent->direction_rtl, container.width, border_width, &margin_left, &margin_right);
            target_x = container.x + margin_left + border_left + padding_left + relative_x;
        }
        double dx = target_x - content_x;
        if (dx != 0) tbox_layout_translate_contained(box, dx, 0);
        content_x = target_x;
    }

    box->content_box.x      = content_x;
    box->content_box.y      = content_y;
    box->content_box.width  = content_width;
    box->content_box.height = content_height;

    /* padding_box is content_box grown back out by padding (note:
     * content_x/content_y already include the left/top border -- see above --
     * so subtracting only padding_left/padding_top here correctly lands on
     * the padding_box edge, between border and padding).
     * border_box is padding_box grown back out by each side's own border
     * width (0.0 when there's no effective border, preserving the v0-v3
     * identity border_box == padding_box exactly). */
    box->padding_box.x      = content_x - padding_left;
    box->padding_box.y      = content_y - padding_top;
    box->padding_box.width  = content_width + padding_left + padding_right;
    box->padding_box.height = content_height + padding_top + padding_bottom;

    box->border_box.x      = box->padding_box.x - border_left;
    box->border_box.y      = box->padding_box.y - border_top;
    box->border_box.width  = box->padding_box.width + border_left + border_right;
    box->border_box.height = box->padding_box.height + border_top + border_bottom;

    /* margin_box is border_box grown back out by margin -- its x/y land back
     * on (container.x, cursor_y) exactly for a flow box, per the geometry
     * above -- or, , on (margin_box_x, margin_box_y) as resolved by
     * tbox_layout_resolve_absolute_edge for an absolute/fixed box, by the
     * same border_box.x = margin_box.x + margin_left relation used
     * everywhere else in this file. */
    box->margin_box.x      = box->border_box.x - margin_left;
    box->margin_box.y      = box->border_box.y - margin_top - table_geometry.caption_before;
    box->margin_box.width  = box->border_box.width + margin_left + margin_right;
    box->margin_box.height = box->border_box.height + margin_top + margin_bottom + table_geometry.caption_before + table_geometry.caption_after;

    if (is_image_input)
        tbox_layout_image_append_run(arena, &image_content, style, box);

    tbox_layout_build_checkbox_checkmark(arena, node, style, fonts, box);

    const tbox_html_node *rendered_legend = tbox_layout_rendered_legend(node);
    if (rendered_legend != NULL) {
        tbox_layout_box *legend = tbox_layout_legend_box(box->first_child, rendered_legend);
        if (legend != NULL) {
            /* The rendered legend (HTML's rendering rules): its margin box
             * starts at the fieldset's top, the top border runs through
             * its middle, and the content follows it after padding-top.
             * It was laid out in the flow below the border and padding,
             * so every child moves up by the border, the legend further up
             * to the top; the box loses the border's height. */
            double top    = box->border_box.y;
            double height = legend->margin_box.height;
            for (tbox_layout_box *child = box->first_child; child != NULL; child = child->next_sibling)
                tbox_layout_translate(child, 0.0, -border_top);
            /* (the legend may sit inside an anonymous line box) */
            tbox_layout_translate(legend, 0.0, top - legend->margin_box.y);
            double band = height > border_top ? (height - border_top) / 2.0 : 0.0;
            box->border_box.y += band;
            box->border_box.height -= band + border_top;
            box->padding_box.y += band;
            box->padding_box.height -= band + border_top;
            box->content_box.y -= border_top;
            box->margin_box.height -= border_top;
        }
    }

    margins.through = margins.through && content_height == 0 && box->text_run_count == 0 &&
        table_geometry.caption_before == 0 && table_geometry.caption_after == 0;
    if (out != NULL) *out = margins;
    return box;
}
