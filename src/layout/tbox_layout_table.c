#include "tbox_layout_internal.h"

/* Row construction for callers supplying explicit column widths. Tables
 * themselves always use the shared grid in tbox_layout_table_grid.c. */
double tbox_layout_build_table_row_children(tbox_arena *arena, const tbox_html_node *row_node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double content_y, const double *column_widths, size_t column_count, tbox_layout_box *row_box, tbox_layout_positioned_context positioned_context) {
    double max_height          = 0.0;
    double cursor_x            = content_x;
    size_t column_index        = 0;
    tbox_layout_box *previous  = NULL;

    for (const tbox_html_node *cell = row_node->first_child; cell != NULL; cell = cell->next_sibling) {
        if (cell->type != TBOX_HTML_NODE_ELEMENT || (!tbox_string_view_equal_cstr(cell->element.tag_name, "td") && !tbox_string_view_equal_cstr(cell->element.tag_name, "th"))) {
            continue;
        }
        if (column_index >= column_count) {
            break; /* defensive only -- column_count is already the max across every row, so this row can never exceed it */
        }

        const tbox_style *cell_style = tbox_layout_style_or_default(styles, cell);
        if (cell_style->display == TBOX_STYLE_DISPLAY_NONE) {
            cursor_x += column_widths[column_index];
            column_index++;
            continue;
        }

        tbox_layout_containing_block cell_container = {
            .x               = cursor_x,
            .y               = content_y,
            .width           = column_widths[column_index],
            .height          = 0.0,
            .height_definite = false,
        };

        tbox_layout_box *cell_box = tbox_layout_build_element(arena, cell, styles, fonts, images, cell_container, content_y, positioned_context, NULL, 0);
        cell_box->parent          = row_box;
        if (previous == NULL) {
            row_box->first_child = cell_box;
        } else {
            previous->next_sibling = cell_box;
        }
        row_box->last_child = cell_box;
        previous            = cell_box;

        if (cell_box->margin_box.height > max_height) {
            max_height = cell_box->margin_box.height;
        }

        cursor_x += column_widths[column_index];
        column_index++;
    }
    /* The row's px `height` is its minimum height (CSS 2.1 §17.5.3), as in
     * tbox_layout_build_table_extended. */
    const tbox_style *row_style = tbox_layout_style_or_default(styles, row_node);
    if (row_style->height.kind == TBOX_STYLE_LENGTH_PX && row_style->height.value > max_height)
        max_height = row_style->height.value;

    for (tbox_layout_box *cell_box = row_box->first_child; cell_box != NULL; cell_box = cell_box->next_sibling) {
        double growth = max_height - cell_box->margin_box.height;
        if (growth <= 0.0) continue;
        const tbox_style *style = cell_box->style;
        double align = style->vertical_align == TBOX_STYLE_VERTICAL_ALIGN_BOTTOM ? growth :
            style->vertical_align == TBOX_STYLE_VERTICAL_ALIGN_MIDDLE ? growth / 2.0 : 0.0;
        for (size_t run = 0; run < cell_box->text_run_count; run++) {
            cell_box->text_runs[run].rect.y += align;
            if (cell_box->text_runs[run].line_height > 0) cell_box->text_runs[run].line_y += align;
        }
        for (tbox_layout_box *child = cell_box->first_child; child != NULL; child = child->next_sibling)
            tbox_layout_table_shift_y(child, align);
        cell_box->margin_box.height += growth;
        cell_box->border_box.height += growth;
        cell_box->padding_box.height += growth;
        cell_box->content_box.height += growth;
    }

    return max_height;
}

