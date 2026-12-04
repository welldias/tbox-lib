#include "tbox_layout_internal.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

/* All tables share one cell grid and column-sizing algorithm. */
#define TBOX_TABLE_MAX_COLUMNS 1000
typedef struct tbox_table_row {
    const tbox_html_node *node, *group;
    size_t group_id;
    tbox_layout_box *box;
    double height, y, baseline, below_baseline;
} tbox_table_row;

typedef struct tbox_table_cell {
    const tbox_html_node *node;
    tbox_layout_box *box;
    size_t row, column, rows, columns;
    double baseline, intrinsic_height, intrinsic_content_height;
} tbox_table_cell;

typedef struct tbox_table_caption {
    const tbox_html_node *node;
    tbox_layout_box *box;
} tbox_table_caption;

typedef struct tbox_table_column {
    const tbox_html_node *node, *group;
    /* min/max-content (outer, px), a declared px width (`fixed`) or
     * percentage of the table (`percent`, 0..100), and the final width */
    double min_width, max_width, fixed, percent, width, x;
} tbox_table_column;

static bool tbox_layout_table_section(const tbox_html_node *node, const tbox_style_table *styles) {
    tbox_style_display role = tbox_layout_table_role(node, tbox_layout_style_or_default(styles, node));
    return role == TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP;
}

static bool tbox_layout_table_baseline_aligned(const tbox_style *style) {
    return style->vertical_align != TBOX_STYLE_VERTICAL_ALIGN_TOP &&
        style->vertical_align != TBOX_STYLE_VERTICAL_ALIGN_MIDDLE &&
        style->vertical_align != TBOX_STYLE_VERTICAL_ALIGN_BOTTOM;
}

static void tbox_layout_table_find_baseline(const tbox_layout_box *box, double *first_y, double *baseline) {
    for (size_t i = 0; i < box->text_run_count; i++) {
        const tbox_layout_text_run *run = &box->text_runs[i];
        if (run->line_height <= 0.0 || run->line_y >= *first_y || (run->font == NULL && run->image == NULL)) continue;
        *first_y = run->line_y;
        *baseline = run->rect.y + (run->image != NULL ? run->rect.height : tbox_font_face_ascent(run->font));
    }
    for (const tbox_layout_box *child = box->first_child; child != NULL; child = child->next_sibling) {
        if (child->style != NULL && (child->style->position == TBOX_STYLE_POSITION_ABSOLUTE ||
            child->style->position == TBOX_STYLE_POSITION_FIXED || child->style->float_side != TBOX_STYLE_FLOAT_NONE)) continue;
        tbox_layout_table_find_baseline(child, first_y, baseline);
    }
}

/* Search only the table's row/group layer, never nested cell contents. */
bool tbox_layout_table_first_baseline(const tbox_layout_box *box, double *baseline) {
    for (const tbox_layout_box *child = box->first_child; child != NULL; child = child->next_sibling) {
        tbox_style_display role = tbox_layout_table_role(child->node, child->style);
        if (role == TBOX_STYLE_DISPLAY_TABLE_ROW) {
            bool aligned = false;
            double best = child->content_box.y;
            for (const tbox_layout_box *cell = child->first_child; cell != NULL; cell = cell->next_sibling) {
                if (!tbox_layout_table_baseline_aligned(cell->style)) continue;
                double first_y = INFINITY, at = cell->content_box.y;
                for (const tbox_layout_box *content = cell->first_child; content != NULL; content = content->next_sibling) {
                    if (content->style != NULL && (content->style->position == TBOX_STYLE_POSITION_ABSOLUTE ||
                        content->style->position == TBOX_STYLE_POSITION_FIXED || content->style->float_side != TBOX_STYLE_FLOAT_NONE)) continue;
                    double bottom = content->margin_box.y + content->margin_box.height;
                    if (bottom > at) at = bottom;
                }
                tbox_layout_table_find_baseline(cell, &first_y, &at);
                if (at > best) best = at;
                aligned = true;
            }
            if (!aligned)
                for (const tbox_layout_box *cell = child->first_child; cell != NULL; cell = cell->next_sibling) {
                    double bottom = cell->content_box.y + cell->content_box.height;
                    if (bottom > best) best = bottom;
                }
            *baseline = best;
            return true;
        }
        if ((role == TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP || role == TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP) &&
            tbox_layout_table_first_baseline(child, baseline)) return true;
    }
    return false;
}

static size_t tbox_layout_table_span(const tbox_html_node *node, const char *name, bool zero_valid) {
    if (!tbox_layout_tag(node, "td") && !tbox_layout_tag(node, "th") && !tbox_layout_tag(node, "col") && !tbox_layout_tag(node, "colgroup")) return 1;
    const tbox_html_attribute *attribute = tbox_html_node_get_attribute(node, tbox_string_view_from_cstr(name));
    if (attribute == NULL || attribute->value.size == 0) return 1;
    size_t value = 0;
    for (size_t i = 0; i < attribute->value.size; i++) {
        char c = attribute->value.data[i];
        if (c < '0' || c > '9') return 1;
        value = value * 10 + (size_t)(c - '0');
        if (value > TBOX_TABLE_MAX_COLUMNS) return TBOX_TABLE_MAX_COLUMNS;
    }
    return value == 0 && !zero_valid ? 1 : value;
}

static double tbox_layout_table_css_width(const tbox_style *style, double base) {
    double width = 0.0;
    if (style->width.kind == TBOX_STYLE_LENGTH_PX) width = style->width.value;
    if (style->width.kind == TBOX_STYLE_LENGTH_PERCENT) {
        width = tbox_style_length_resolve(style->width, base);
    }
    width = tbox_layout_constrain_width(style, width, base, 0.0);
    return width > 0.0 ? width : 0.0;
}

static void tbox_layout_table_append(tbox_layout_box *parent, tbox_layout_box *child) {
    child->parent = parent;
    if (parent->last_child != NULL) parent->last_child->next_sibling = child;
    else parent->first_child = child;
    parent->last_child = child;
}

static tbox_layout_box *tbox_layout_table_box(tbox_arena *arena, const tbox_html_node *node,
                                               const tbox_style_table *styles, tbox_rect rect) {
    tbox_layout_box *box = tbox_arena_alloc_zero(arena, sizeof(*box));
    box->node = node;
    box->style = tbox_layout_style_or_default(styles, node);
    box->margin_box = box->border_box = box->padding_box = box->content_box = rect;
    return box;
}

void tbox_layout_table_shift_y(tbox_layout_box *box, double amount) {
    tbox_layout_translate(box, 0.0, amount);
}

/* Collapsed borders: the widest `side` (0 top, 1 right, 2 bottom, 3 left)
 * among the boxes meeting at an edge wins; later calls win ties. */
static void tbox_layout_table_choose_border(const tbox_style *style, size_t side, double *width, tbox_css_rgba *color) {
    double side_width = tbox_style_border_side_width(style, side);
    if (style != NULL && side_width >= *width && side_width > 0.0) {
        *width = side_width;
        *color = tbox_style_border_side_color(style, side);
    }
}

/* The grid (rows, cells, columns) and the collapsed edges being found live
 * in `scratch`; boxes and the edges the table keeps go in `arena`. */
static double tbox_layout_build_table_in(tbox_arena *arena, tbox_arena *scratch, const tbox_html_node *table,
    const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images,
    double x, double y, double *table_width, tbox_layout_table_geometry *geometry, tbox_layout_box *table_box,
    tbox_layout_positioned_context positioned_context) {
    const tbox_style *table_style = table_box->style;
    bool rtl = table_style->direction_rtl;
    double minimum_width = geometry->minimum_width, minimum_height = geometry->minimum_height;
    double edges_x = geometry->edges[1] + geometry->edges[3];
    double edges_y = geometry->edges[0] + geometry->edges[2];
    bool collapse = table_style->border_collapse;
    double sx = collapse ? 0.0 : table_style->border_spacing_x;
    double sy = collapse ? 0.0 : table_style->border_spacing_y;
    tbox_vector rows, cells, collapsed, captions;
    tbox_vector_init(&rows, scratch, sizeof(tbox_table_row), 0);
    tbox_vector_init(&cells, scratch, sizeof(tbox_table_cell), 0);
    tbox_vector_init(&collapsed, scratch, sizeof(const tbox_html_node *), 0);
    tbox_vector_init(&captions, scratch, sizeof(tbox_table_caption), 0);
    tbox_table_column *columns = tbox_arena_alloc_zero(scratch,
        sizeof(*columns) * TBOX_TABLE_MAX_COLUMNS);
    if (columns == NULL) return 0.0;
    size_t declared = 0, group_id = 0;
    const tbox_html_node *header = NULL, *footer = NULL;
    for (const tbox_html_node *child = table->first_child; child != NULL; child = child->next_sibling) {
        if (tbox_layout_style_or_default(styles, child)->display == TBOX_STYLE_DISPLAY_NONE) continue;
        if (header == NULL && (tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child)) == TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP)) header = child;
        if (footer == NULL && (tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child)) == TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP)) footer = child;
    }
    for (int pass = 0; pass < 3; pass++)
    for (const tbox_html_node *child = table->first_child; child != NULL; child = child->next_sibling) {
        if (child->type != TBOX_HTML_NODE_ELEMENT) continue;
        if (tbox_layout_style_or_default(styles, child)->display == TBOX_STYLE_DISPLAY_NONE) continue;
        int section_order = child == header ? 0 : child == footer ? 2 : 1;
        if (section_order != pass) continue;
        if ((tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child)) == TBOX_STYLE_DISPLAY_TABLE_CAPTION)) {
            *(tbox_table_caption *)tbox_vector_push(&captions) = (tbox_table_caption){.node = child};
        } else if ((tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child)) == TBOX_STYLE_DISPLAY_TABLE_COLUMN) && declared < TBOX_TABLE_MAX_COLUMNS) {
            size_t span = tbox_layout_table_span(child, "span", false);
            for (size_t i = 0; i < span && declared < TBOX_TABLE_MAX_COLUMNS; i++)
                columns[declared++] = (tbox_table_column){.node = child};
        } else if ((tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child)) == TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP)) {
            size_t before = declared;
            for (const tbox_html_node *col = child->first_child; col != NULL; col = col->next_sibling) {
                if (!(tbox_layout_table_role(col, tbox_layout_style_or_default(styles, col)) == TBOX_STYLE_DISPLAY_TABLE_COLUMN) ||
                    tbox_layout_style_or_default(styles, col)->display == TBOX_STYLE_DISPLAY_NONE) continue;
                size_t span = tbox_layout_table_span(col, "span", false);
                for (size_t i = 0; i < span && declared < TBOX_TABLE_MAX_COLUMNS; i++)
                    columns[declared++] = (tbox_table_column){.node = col, .group = child};
            }
            if (declared == before) {
                size_t span = tbox_layout_table_span(child, "span", false);
                for (size_t i = 0; i < span && declared < TBOX_TABLE_MAX_COLUMNS; i++)
                    columns[declared++] = (tbox_table_column){.group = child};
            }
        } else if ((tbox_layout_table_role(child, tbox_layout_style_or_default(styles, child)) == TBOX_STYLE_DISPLAY_TABLE_ROW)) {
            /* visibility: collapse removes the row from the grid; its
             * cells still size the columns. */
            if (!tbox_layout_style_or_default(styles, child)->visibility_collapse)
                *(tbox_table_row *)tbox_vector_push(&rows) =
                    (tbox_table_row){.node = child, .group_id = group_id};
            else
                *(const tbox_html_node **)tbox_vector_push(&collapsed) = child;
        } else if (tbox_layout_table_section(child, styles)) {
            group_id++;
            for (const tbox_html_node *row = child->first_child; row != NULL; row = row->next_sibling) {
                if (!(tbox_layout_table_role(row, tbox_layout_style_or_default(styles, row)) == TBOX_STYLE_DISPLAY_TABLE_ROW) ||
                    tbox_layout_style_or_default(styles, row)->display == TBOX_STYLE_DISPLAY_NONE) continue;
                if (!tbox_layout_style_or_default(styles, row)->visibility_collapse)
                    *(tbox_table_row *)tbox_vector_push(&rows) =
                        (tbox_table_row){.node = row, .group = child, .group_id = group_id};
                else
                    *(const tbox_html_node **)tbox_vector_push(&collapsed) = row;
            }
            group_id++;
        }
    }
    size_t occupied_until[TBOX_TABLE_MAX_COLUMNS] = {0};
    size_t column_count = declared;
    size_t previous_group = SIZE_MAX;
    for (size_t r = 0; r < rows.length; r++) {
        const tbox_table_row *row = tbox_vector_at(&rows, r);
        if (row->group_id != previous_group) {
            memset(occupied_until, 0, sizeof(occupied_until));
            previous_group = row->group_id;
        }
        size_t group_end = r + 1;
        while (group_end < rows.length &&
            ((tbox_table_row *)tbox_vector_at(&rows, group_end))->group_id == row->group_id) group_end++;
        size_t cursor = 0;
        for (const tbox_html_node *cell = row->node->first_child; cell != NULL; cell = cell->next_sibling) {
            if (!tbox_layout_table_cell(cell, tbox_layout_style_or_default(styles, cell)) ||
                tbox_layout_style_or_default(styles, cell)->display == TBOX_STYLE_DISPLAY_NONE) continue;
            size_t span = tbox_layout_table_span(cell, "colspan", false);
            while (cursor < TBOX_TABLE_MAX_COLUMNS) {
                if (cursor + span > TBOX_TABLE_MAX_COLUMNS) span = TBOX_TABLE_MAX_COLUMNS - cursor;
                bool free = span > 0;
                for (size_t i = 0; i < span; i++)
                    if (occupied_until[cursor + i] > r) { free = false; break; }
                if (free) break;
                cursor++;
            }
            if (cursor >= TBOX_TABLE_MAX_COLUMNS || span == 0) break;
            size_t rowspan = tbox_layout_table_span(cell, "rowspan", true);
            if (rowspan == 0 || rowspan > group_end - r) rowspan = group_end - r;
            for (size_t i = 0; i < span; i++) occupied_until[cursor + i] = r + rowspan;
            *(tbox_table_cell *)tbox_vector_push(&cells) =
                (tbox_table_cell){.node = cell, .row = r, .column = cursor,
                                  .rows = rowspan, .columns = span};
            if (cursor + span > column_count) column_count = cursor + span;
            cursor += span;
        }
    }
    /* Column widths, after CSS 2.1's automatic table layout as browsers do
     * it: every column has a min- and max-content width from its cells,
     * and maybe a declared px width or a percentage of the table. */
    for (size_t c = 0; c < column_count; c++) {
        tbox_table_column *col = &columns[c];
        const tbox_style *declared_style[2] = { col->group != NULL ? tbox_layout_style_or_default(styles, col->group) : NULL,
                                                col->node != NULL ? tbox_layout_style_or_default(styles, col->node) : NULL };
        for (size_t d = 0; d < 2; d++) {
            const tbox_style *style = declared_style[d];
            if (style == NULL)
                continue;
            double width = tbox_layout_table_css_width(style, *table_width); /* min/max-width applied */
            if (style->width.kind == TBOX_STYLE_LENGTH_PERCENT && style->width.value > 0.0)
                col->percent = style->width.value;
            else if (width > 0.0)
                col->fixed = col->min_width = col->max_width = width;
        }
    }
    /* table-layout: fixed sizes columns from the <col>s and the first row's
     * declared widths alone, never from content; the rest of the width is
     * shared by the columns left without one. */
    bool fixed = table_style->table_layout_fixed && table_style->width.kind != TBOX_STYLE_LENGTH_AUTO;
    /* The cells that size the columns: the grid's, plus those of collapsed
     * rows, placed left to right (row SIZE_MAX). */
    tbox_vector measured;
    tbox_vector_init(&measured, scratch, sizeof(tbox_table_cell), cells.length);
    for (size_t i = 0; i < cells.length; i++)
        *(tbox_table_cell *)tbox_vector_push(&measured) = *(const tbox_table_cell *)tbox_vector_at(&cells, i);
    for (size_t r = 0; r < collapsed.length; r++) {
        size_t cursor = 0;
        for (const tbox_html_node *cell = (*(const tbox_html_node **)tbox_vector_at(&collapsed, r))->first_child; cell != NULL; cell = cell->next_sibling) {
            if (!tbox_layout_table_cell(cell, tbox_layout_style_or_default(styles, cell)) || tbox_layout_style_or_default(styles, cell)->display == TBOX_STYLE_DISPLAY_NONE) continue;
            size_t span = tbox_layout_table_span(cell, "colspan", false);
            if (cursor + span > column_count) break;
            *(tbox_table_cell *)tbox_vector_push(&measured) = (tbox_table_cell){.node = cell, .row = SIZE_MAX, .column = cursor, .rows = 1, .columns = span};
            cursor += span;
        }
    }
    /* The words each grid cell's measurement collects, kept in `scratch`
     * for its layout below (measured[i] is cells[i] for i < cells.length). */
    tbox_layout_premeasured *premeasured = cells.length > 0 ? tbox_arena_alloc_zero(scratch, cells.length * sizeof(*premeasured)) : NULL;
    /* Single-column cells first, so a spanning cell only adds what its
     * columns lack. */
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < measured.length; i++) {
            const tbox_table_cell *cell = tbox_vector_at(&measured, i);
            if ((cell->columns == 1) != (pass == 0))
                continue;
            const tbox_style *style = tbox_layout_style_or_default(styles, cell->node);
            if (fixed && (cell->row != 0 || style->width.kind == TBOX_STYLE_LENGTH_AUTO)) continue;
            double edges = tbox_layout_resolve_edge(style->padding[1], *table_width) +
                tbox_layout_resolve_edge(style->padding[3], *table_width) +
                tbox_style_border_side_width(style, 1) + tbox_style_border_side_width(style, 3);
            tbox_layout_intrinsic content = { 0.0, 0.0 };
            tbox_layout_premeasured *kept = premeasured != NULL && i < cells.length ? &premeasured[i] : NULL;
            if (kept != NULL)
                tbox_vector_init(&kept->words, scratch, sizeof(tbox_layout_word), 0);
            if (!fixed)
                content = tbox_layout_intrinsic_content_keep(arena, cell->node, styles, fonts, images, kept);
            double minimum = content.min + edges, maximum = content.max + edges;
            double css_width = style->width.kind == TBOX_STYLE_LENGTH_PERCENT ? 0.0 : tbox_layout_table_css_width(style, *table_width);
            double css_outer = css_width > 0.0 ? css_width + (style->box_sizing == TBOX_STYLE_BOX_SIZING_BORDER_BOX ? 0.0 : edges) : 0.0;
            double css_min = style->min_width.kind == TBOX_STYLE_LENGTH_PX ? style->min_width.value +
                (style->box_sizing == TBOX_STYLE_BOX_SIZING_BORDER_BOX ? 0.0 : edges) : 0.0;
            if (css_min > minimum) minimum = css_min;
            bool nowrap_minimum = (tbox_layout_tag(cell->node, "td") || tbox_layout_tag(cell->node, "th")) && style->width.kind == TBOX_STYLE_LENGTH_PX && style->width.value > 0.0 &&
                tbox_html_document_compat_mode(cell->node->owner_document) == TBOX_HTML_QUIRKS &&
                tbox_html_node_get_attribute(cell->node, tbox_string_view_from_cstr("nowrap")) != NULL;
            if ((fixed || nowrap_minimum) && css_outer > minimum) minimum = css_outer;
            if (style->width.kind == TBOX_STYLE_LENGTH_PX) {
                maximum = css_outer > minimum ? css_outer : minimum;
                if (cell->columns == 1 && css_outer > columns[cell->column].fixed)
                    columns[cell->column].fixed = css_outer;
            } else if (style->width.kind == TBOX_STYLE_LENGTH_PERCENT && cell->columns == 1 &&
                       style->width.value > columns[cell->column].percent) {
                columns[cell->column].percent = style->width.value;
            }
            if (maximum < minimum) maximum = minimum;
            double current_min = sx * (cell->columns - 1), current_max = current_min;
            for (size_t c = cell->column; c < cell->column + cell->columns; c++) {
                current_min += columns[c].min_width;
                current_max += columns[c].max_width;
            }
            for (size_t c = cell->column; c < cell->column + cell->columns; c++) {
                if (minimum > current_min) columns[c].min_width += (minimum - current_min) / cell->columns;
                if (maximum > current_max) columns[c].max_width += (maximum - current_max) / cell->columns;
            }
        }
    }
    double minimum_total = sx * (column_count + 1), maximum_total = minimum_total, percent_total = 0.0;
    for (size_t c = 0; c < column_count; c++) {
        tbox_table_column *col = &columns[c];
        if (fixed && col->fixed > col->min_width) col->min_width = col->fixed;
        if (col->max_width < col->min_width) col->max_width = col->min_width;
        if (col->fixed > 0.0) col->max_width = col->fixed > col->min_width ? col->fixed : col->min_width;
        minimum_total += col->min_width;
        maximum_total += col->max_width;
        percent_total += col->percent;
    }
    if (percent_total > 100.0) percent_total = 100.0;
    if (table_style->width.kind == TBOX_STYLE_LENGTH_AUTO) {
        /* An auto-width table is shrink-to-fit: as wide as its columns'
         * max-content (grown so the percentages can hold), at most the
         * available width. */
        double wanted = maximum_total;
        if (percent_total > 0.0) {
            double other = 0.0;
            for (size_t c = 0; c < column_count; c++) {
                if (columns[c].percent > 0.0) {
                    double need = columns[c].max_width * 100.0 / columns[c].percent + sx * (column_count + 1);
                    if (need > wanted) wanted = need;
                } else {
                    other += columns[c].max_width;
                }
            }
            if (percent_total < 100.0 && other > 0.0 && other * 100.0 / (100.0 - percent_total) + sx * (column_count + 1) > wanted)
                wanted = other * 100.0 / (100.0 - percent_total) + sx * (column_count + 1);
        }
        if (wanted < *table_width) *table_width = wanted;
    }
    for (size_t i = 0; i < captions.length; i++) {
        const tbox_table_caption *caption = tbox_vector_at(&captions, i);
        tbox_layout_intrinsic intrinsic = tbox_layout_intrinsic_outer(arena, caption->node, styles, fonts, images);
        double caption_minimum = intrinsic.min - edges_x;
        if (caption_minimum > minimum_width) minimum_width = caption_minimum;
    }
    if (minimum_width > *table_width) *table_width = minimum_width;
    if (minimum_total > *table_width) *table_width = minimum_total;
    double grid_width = *table_width - sx * (column_count + 1);
    double extra = *table_width - minimum_total;
    for (size_t c = 0; c < column_count; c++) columns[c].width = columns[c].min_width;
    /* The room beyond the minimums goes first to the percentage columns,
     * then to the fixed ones, then to the auto ones up to max-content,
     * and what is left over to the auto columns in proportion to it. */
    for (int stage = 0; stage < 3 && extra > 0.0; stage++) {
        double want = 0.0;
        for (size_t c = 0; c < column_count; c++) {
            tbox_table_column *col = &columns[c];
            double target = stage == 0 ? (col->percent > 0.0 ? grid_width * col->percent / 100.0 : 0.0) :
                            stage == 1 ? (col->percent <= 0.0 && col->fixed > 0.0 ? col->fixed : 0.0) :
                                         (col->percent <= 0.0 && col->fixed <= 0.0 ? col->max_width : 0.0);
            if (target > col->width) want += target - col->width;
        }
        if (want <= 0.0) continue;
        double share = extra < want ? extra / want : 1.0;
        for (size_t c = 0; c < column_count; c++) {
            tbox_table_column *col = &columns[c];
            double target = stage == 0 ? (col->percent > 0.0 ? grid_width * col->percent / 100.0 : 0.0) :
                            stage == 1 ? (col->percent <= 0.0 && col->fixed > 0.0 ? col->fixed : 0.0) :
                                         (col->percent <= 0.0 && col->fixed <= 0.0 ? col->max_width : 0.0);
            if (target > col->width) col->width += (target - col->width) * share;
        }
        extra -= want * share;
    }
    if (extra > 1e-9 && column_count > 0) {
        /* Left over: auto columns by their max-content, else any column
         * without a percentage, else all of them. */
        for (int pool = 0; pool < 3 && extra > 1e-9; pool++) {
            double weight = 0.0;
            size_t members = 0;
            for (size_t c = 0; c < column_count; c++) {
                bool member = pool == 0 ? columns[c].percent <= 0.0 && columns[c].fixed <= 0.0 :
                              pool == 1 ? columns[c].percent <= 0.0 : true;
                if (member) { weight += columns[c].max_width; members++; }
            }
            if (members == 0) continue;
            for (size_t c = 0; c < column_count; c++) {
                bool member = pool == 0 ? columns[c].percent <= 0.0 && columns[c].fixed <= 0.0 :
                              pool == 1 ? columns[c].percent <= 0.0 : true;
                if (member) columns[c].width += weight > 0.0 ? extra * columns[c].max_width / weight : extra / members;
            }
            extra = 0.0;
        }
    }
    double column_x = rtl ? x + *table_width - sx : x + sx;
    for (size_t c = 0; c < column_count; c++) {
        if (rtl) column_x -= columns[c].width;
        columns[c].x = column_x;
        column_x += rtl ? -sx : columns[c].width + sx;
    }
    for (size_t i = 0; i < captions.length; i++) {
        tbox_table_caption *caption = tbox_vector_at(&captions, i);
        const tbox_style *style = tbox_layout_style_or_default(styles, caption->node);
        bool top = style->caption_side == TBOX_STYLE_CAPTION_TOP;
        double offset = top ? geometry->caption_before : geometry->caption_after;
        tbox_layout_containing_block container = {
            .x = x - geometry->edges[3], .y = y - geometry->edges[0] + offset,
            .width = *table_width + edges_x, .height = 0.0, .height_definite = false};
        caption->box = tbox_layout_build_element(arena, caption->node, styles, fonts, images,
            container, container.y, positioned_context, NULL, 0);
        if (top) geometry->caption_before += caption->box->margin_box.height;
        else geometry->caption_after += caption->box->margin_box.height;
    }
    for (size_t i = 0; i < cells.length; i++) {
        tbox_table_cell *cell = tbox_vector_at(&cells, i);
        double width = sx * (cell->columns - 1);
        for (size_t c = cell->column; c < cell->column + cell->columns; c++) width += columns[c].width;
        tbox_layout_containing_block container = {
            .x = columns[cell->column + (rtl ? cell->columns - 1 : 0)].x, .y = 0.0, .width = width,
            .height = 0.0, .height_definite = false};
        /* The non-null marker asks build_element to fit the cell into the grid
         * even when CSS width supplied its earlier column constraint. */
        tbox_layout_positioned_context cell_context = positioned_context;
        cell_context.premeasured                    = premeasured != NULL && premeasured[i].node != NULL ? &premeasured[i] : NULL;
        tbox_layout_cell_measure measure = {.node = cell->node};
        cell_context.cell_measure = &measure;
        cell->box = tbox_layout_build_element(arena, cell->node, styles, fonts, images,
            container, 0.0, cell_context, &width, 0);
        cell->intrinsic_content_height = measure.content_height;
        cell->intrinsic_height = measure.content_height + cell->box->border_box.height - cell->box->content_box.height;
        if (cell->rows == 1) {
            tbox_table_row *row = tbox_vector_at(&rows, cell->row);
            if (cell->box->margin_box.height > row->height) row->height = cell->box->margin_box.height;
            if (cell->intrinsic_height > row->height) row->height = cell->intrinsic_height;
        }
        if (collapse) cell->box->table_suppress_border = true;
        /* empty-cells: hide (separated borders only): a cell with no
         * content paints neither background nor border. */
        if (!collapse && cell->box->style->empty_cells_hide) {
            bool empty = true;
            for (const tbox_html_node *child = cell->node->first_child; child != NULL && empty; child = child->next_sibling) {
                if (child->type == TBOX_HTML_NODE_ELEMENT) empty = false;
                else if (child->type == TBOX_HTML_NODE_TEXT)
                    for (size_t k = 0; k < child->text.text.size && empty; k++) {
                        char ch = child->text.text.data[k];
                        if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r' && ch != '\f') empty = false;
                    }
            }
            cell->box->empty_cell_hidden = empty;
        }
    }
    for (size_t i = 0; i < cells.length; i++) {
        tbox_table_cell *cell = tbox_vector_at(&cells, i);
        if (!tbox_layout_table_baseline_aligned(cell->box->style)) continue;
        double first_y = INFINITY;
        double baseline = cell->box->content_box.y + cell->intrinsic_content_height;
        tbox_layout_table_find_baseline(cell->box, &first_y, &baseline);
        cell->baseline = baseline - cell->box->border_box.y;
        tbox_table_row *row = tbox_vector_at(&rows, cell->row);
        if (cell->baseline > row->baseline) row->baseline = cell->baseline;
        double below = cell->intrinsic_height - cell->baseline;
        if (cell->rows == 1 && below > row->below_baseline) row->below_baseline = below;
    }
    /* A row's px `height` is its minimum height (CSS 2.1 §17.5.3), also
     * for a row without cells. */
    for (size_t r = 0; r < rows.length; r++) {
        tbox_table_row *row         = tbox_vector_at(&rows, r);
        const tbox_style *row_style = tbox_layout_style_or_default(styles, row->node);
        if (row_style->height.kind == TBOX_STYLE_LENGTH_PX && row_style->height.value > row->height)
            row->height = row_style->height.value;
        if (row->baseline + row->below_baseline > row->height)
            row->height = row->baseline + row->below_baseline;
    }
    for (size_t i = 0; i < cells.length; i++) {
        tbox_table_cell *cell = tbox_vector_at(&cells, i);
        if (cell->rows == 1) continue;
        double available = sy * (cell->rows - 1);
        for (size_t r = cell->row; r < cell->row + cell->rows; r++)
            available += ((tbox_table_row *)tbox_vector_at(&rows, r))->height;
        const tbox_table_row *first = tbox_vector_at(&rows, cell->row);
        double required = cell->intrinsic_height;
        if (tbox_layout_table_baseline_aligned(cell->box->style)) required += first->baseline - cell->baseline;
        if (cell->box->margin_box.height > required) required = cell->box->margin_box.height;
        if (required > available) {
            double increment = (required - available) / cell->rows;
            for (size_t r = cell->row; r < cell->row + cell->rows; r++)
                ((tbox_table_row *)tbox_vector_at(&rows, r))->height += increment;
        }
    }
    double rows_height = 0.0;
    for (size_t r = 0; r < rows.length; r++)
        rows_height += ((tbox_table_row *)tbox_vector_at(&rows, r))->height;
    double spacing_height = sy * (rows.length + 1);
    double excess = minimum_height - rows_height - spacing_height;
    if (excess > 0.0 && rows.length > 0) {
        for (size_t r = 0; r < rows.length; r++) {
            tbox_table_row *row = tbox_vector_at(&rows, r);
            row->height += excess * (rows_height > 0.0 ? row->height / rows_height : 1.0 / rows.length);
        }
    }
    double grid_top = y + geometry->caption_before;
    double cursor_y = grid_top + sy;
    for (size_t r = 0; r < rows.length; r++) {
        tbox_table_row *row = tbox_vector_at(&rows, r);
        row->y = cursor_y;
        row->box = tbox_layout_table_box(arena, row->node, styles,
            (tbox_rect){x + sx, cursor_y, *table_width - 2.0 * sx, row->height});
        if (collapse) row->box->table_suppress_border = true;
        cursor_y += row->height + sy;
    }
    double grid_height = rows.length > 0 ? cursor_y - grid_top : minimum_height;
    for (size_t i = 0; i < cells.length; i++) {
        tbox_table_cell *cell = tbox_vector_at(&cells, i);
        tbox_table_row *row = tbox_vector_at(&rows, cell->row);
        double target = sy * (cell->rows - 1);
        for (size_t r = cell->row; r < cell->row + cell->rows; r++)
            target += ((tbox_table_row *)tbox_vector_at(&rows, r))->height;
        double growth = target - cell->box->margin_box.height;
        if (growth < 0.0) growth = 0.0;
        tbox_layout_table_shift_y(cell->box, row->y);
        const tbox_style *style = cell->box->style;
        double align = style->vertical_align == TBOX_STYLE_VERTICAL_ALIGN_BOTTOM ? growth :
            style->vertical_align == TBOX_STYLE_VERTICAL_ALIGN_MIDDLE ? growth / 2.0 :
            tbox_layout_table_baseline_aligned(style) ? row->baseline - cell->baseline : 0.0;
        for (size_t run = 0; run < cell->box->text_run_count; run++) {
            cell->box->text_runs[run].rect.y += align;
            if (cell->box->text_runs[run].line_height > 0) cell->box->text_runs[run].line_y += align;
        }
        for (tbox_layout_box *child = cell->box->first_child; child != NULL; child = child->next_sibling)
            tbox_layout_table_shift_y(child, align);
        cell->box->margin_box.height += growth;
        cell->box->border_box.height += growth;
        cell->box->padding_box.height += growth;
        cell->box->content_box.height += growth;
        tbox_layout_table_append(row->box, cell->box);
    }
    /* Column backgrounds are laid out before rows so ordinary paint order
     * puts them beneath row and cell backgrounds. */
    for (size_t c = 0; c < column_count;) {
        const tbox_html_node *group = columns[c].group;
        size_t end = c + 1;
        while (group != NULL && end < column_count && columns[end].group == group) end++;
        tbox_layout_box *parent = table_box;
        if (group != NULL) {
            size_t left = rtl ? end - 1 : c, right = rtl ? c : end - 1;
            double width = columns[right].x + columns[right].width - columns[left].x;
            tbox_layout_box *group_box = tbox_layout_table_box(arena, group, styles,
                (tbox_rect){columns[left].x, grid_top, width, grid_height});
            group_box->table_suppress_border = true;
            tbox_layout_table_append(table_box, group_box);
            parent = group_box;
        }
        for (size_t index = c; index < end; index++) {
            if (columns[index].node == NULL) continue;
            tbox_layout_box *col_box = tbox_layout_table_box(arena, columns[index].node, styles,
                (tbox_rect){columns[index].x, grid_top, columns[index].width, grid_height});
            col_box->table_suppress_border = true;
            tbox_layout_table_append(parent, col_box);
        }
        c = end;
    }
    for (size_t i = 0; i < captions.length; i++) {
        const tbox_table_caption *caption = tbox_vector_at(&captions, i);
        if (caption->box->style->caption_side == TBOX_STYLE_CAPTION_TOP)
            tbox_layout_table_append(table_box, caption->box);
    }
    tbox_layout_box *group_box = NULL;
    const tbox_html_node *last_group = NULL;
    for (size_t r = 0; r < rows.length; r++) {
        tbox_table_row *row = tbox_vector_at(&rows, r);
        if (row->group != last_group) {
            group_box = NULL;
            last_group = row->group;
        }
        if (row->group != NULL && group_box == NULL) {
            group_box = tbox_layout_table_box(arena, row->group, styles,
                (tbox_rect){x + sx, row->y, *table_width - 2.0 * sx, 0.0});
            if (collapse) group_box->table_suppress_border = true;
            tbox_layout_table_append(table_box, group_box);
        }
        tbox_layout_table_append(group_box != NULL ? group_box : table_box, row->box);
        if (group_box != NULL) group_box->margin_box.height = group_box->border_box.height =
            group_box->padding_box.height = group_box->content_box.height =
            row->y + row->height - group_box->content_box.y;
    }
    for (size_t i = 0; i < captions.length; i++) {
        const tbox_table_caption *caption = tbox_vector_at(&captions, i);
        if (caption->box->style->caption_side != TBOX_STYLE_CAPTION_BOTTOM) continue;
        tbox_layout_table_shift_y(caption->box, geometry->caption_before + grid_height + edges_y);
        tbox_layout_table_append(table_box, caption->box);
    }
    if (collapse && rows.length > 0 && column_count > 0 &&
        rows.length <= SIZE_MAX / (column_count * sizeof(tbox_table_cell *))) {
        tbox_table_cell **grid = tbox_arena_alloc_zero(scratch,
            sizeof(*grid) * rows.length * column_count);
        if (grid != NULL) {
            for (size_t i = 0; i < cells.length; i++) {
                tbox_table_cell *cell = tbox_vector_at(&cells, i);
                for (size_t r = cell->row; r < cell->row + cell->rows; r++)
                    for (size_t c = cell->column; c < cell->column + cell->columns; c++)
                        grid[r * column_count + c] = cell;
            }
            tbox_vector edges;
            tbox_vector_init(&edges, scratch, sizeof(tbox_table_edge), 0);
            for (size_t r = 0; r < rows.length; r++) {
                const tbox_table_row *row = tbox_vector_at(&rows, r);
                for (size_t c = 0; c <= column_count; c++) {
                    const tbox_table_cell *before = c > 0 ? grid[r * column_count + c - 1] : NULL;
                    const tbox_table_cell *after = c < column_count ? grid[r * column_count + c] : NULL;
                    const tbox_table_cell *left = rtl ? after : before, *right = rtl ? before : after;
                    if (left != NULL && left == right) continue;
                    double width = 0.0;
                    tbox_css_rgba color = {0, 0, 0, 255};
                    if (c == 0 || c == column_count) {
                        size_t side = rtl ? (c == 0 ? 1 : 3) : (c == 0 ? 3 : 1);
                        tbox_layout_table_choose_border(table_style, side, &width, &color);
                        if (row->group != NULL)
                            tbox_layout_table_choose_border(tbox_layout_style_or_default(styles, row->group),
                                side, &width, &color);
                        tbox_layout_table_choose_border(row->box->style, side, &width, &color);
                    }
                    if (!rtl && right != NULL) tbox_layout_table_choose_border(right->box->style, 3, &width, &color);
                    if (left != NULL) tbox_layout_table_choose_border(left->box->style, 1, &width, &color);
                    if (rtl && right != NULL) tbox_layout_table_choose_border(right->box->style, 3, &width, &color);
                    if (width <= 0.0) continue;
                    double boundary = c == column_count ?
                        columns[c - 1].x + (rtl ? 0.0 : columns[c - 1].width) : columns[c].x + (rtl ? columns[c].width : 0.0);
                    *(tbox_table_edge *)tbox_vector_push(&edges) = (tbox_table_edge){
                        .rect = {boundary - width / 2.0, row->y, width, row->height}, .color = color};
                }
            }
            for (size_t r = 0; r <= rows.length; r++) {
                for (size_t c = 0; c < column_count; c++) {
                    const tbox_table_cell *above = r > 0 ? grid[(r - 1) * column_count + c] : NULL;
                    const tbox_table_cell *below = r < rows.length ? grid[r * column_count + c] : NULL;
                    if (above != NULL && above == below) continue;
                    double width = 0.0;
                    tbox_css_rgba color = {0, 0, 0, 255};
                    if (r == 0 || r == rows.length)
                        tbox_layout_table_choose_border(table_style, r == 0 ? 0 : 2, &width, &color);
                    if (r > 0) {
                        const tbox_table_row *row = tbox_vector_at(&rows, r - 1);
                        tbox_layout_table_choose_border(row->box->style, 2, &width, &color);
                        if (r == rows.length || row->group !=
                            ((tbox_table_row *)tbox_vector_at(&rows, r))->group)
                            if (row->group != NULL)
                                tbox_layout_table_choose_border(tbox_layout_style_or_default(styles, row->group),
                                    2, &width, &color);
                    }
                    if (r < rows.length) {
                        const tbox_table_row *row = tbox_vector_at(&rows, r);
                        tbox_layout_table_choose_border(row->box->style, 0, &width, &color);
                        if (r == 0 || row->group !=
                            ((tbox_table_row *)tbox_vector_at(&rows, r - 1))->group)
                            if (row->group != NULL)
                                tbox_layout_table_choose_border(tbox_layout_style_or_default(styles, row->group),
                                    0, &width, &color);
                    }
                    if (above != NULL) tbox_layout_table_choose_border(above->box->style, 2, &width, &color);
                    if (below != NULL) tbox_layout_table_choose_border(below->box->style, 0, &width, &color);
                    if (width <= 0.0) continue;
                    double boundary = r == rows.length ?
                        ((tbox_table_row *)tbox_vector_at(&rows, r - 1))->y +
                        ((tbox_table_row *)tbox_vector_at(&rows, r - 1))->height :
                        ((tbox_table_row *)tbox_vector_at(&rows, r))->y;
                    *(tbox_table_edge *)tbox_vector_push(&edges) = (tbox_table_edge){
                        .rect = {columns[c].x, boundary - width / 2.0, columns[c].width, width},
                        .color = color};
                }
            }
            table_box->table_suppress_border = true;
            /* Kept at their exact count: the vector doubled in `scratch`. */
            tbox_table_edge *kept = edges.length > 0 ? tbox_arena_alloc(arena, edges.length * sizeof(*kept)) : NULL;
            if (kept != NULL) memcpy(kept, edges.data, edges.length * sizeof(*kept));
            table_box->table_edges = kept;
            table_box->table_edge_count = kept != NULL ? edges.length : 0;
        }
    }
    return grid_height;
}

double tbox_layout_build_table_extended(tbox_arena *arena, const tbox_html_node *table,
    const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images,
    double x, double y, double *table_width, tbox_layout_table_geometry *geometry, tbox_layout_box *table_box,
    tbox_layout_positioned_context positioned_context) {
    /* One per table, freed on return: a table in a cell opens its own. */
    tbox_arena scratch = tbox_arena_create(0);
    double height = tbox_layout_build_table_in(arena, &scratch, table, styles, fonts, images, x, y,
        table_width, geometry, table_box, positioned_context);
    tbox_arena_destroy(&scratch);
    return height;
}
