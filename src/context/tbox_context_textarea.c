#include "tbox_context_internal.h"

bool tbox_context_is_textarea(const tbox_html_node *node) {
    return node != NULL && node->type == TBOX_HTML_NODE_ELEMENT &&
        tbox_string_view_equal_cstr(node->element.tag_name, "textarea");
}

void tbox_context_layout_textareas(tbox_context *ctx, tbox_layout_box *box) {
    for (; box != NULL; box = box->next_sibling) {
        if (tbox_context_is_textarea(box->node) && box->style != NULL) {
            tbox_text_field *field = tbox_context_text_field(ctx, box->node);
            const tbox_style *style = box->style;
            const tbox_style *text_style = style;
            tbox_string_view content = field != NULL ? tbox_string_view_make(field->value, field->length) : tbox_string_view_make(NULL, 0);
            bool placeholder = field != NULL && field->length == 0 && style->placeholder_style != NULL;
            if (placeholder) {
                const tbox_html_attribute *hint = tbox_html_node_get_attribute(box->node, tbox_string_view_make("placeholder", 11));
                content = hint->value;
                text_style = style->placeholder_style;
            }
            const tbox_font_face *face = tbox_layout_style_face(ctx->fonts, text_style);
            if (field != NULL && face != NULL && content.size < SIZE_MAX / sizeof(tbox_layout_text_run) - 1 &&
                content.size < SIZE_MAX / sizeof(tbox_text_line) - 1) {
                size_t maximum = content.size + 1;
                tbox_text_line *lines = tbox_arena_alloc(&ctx->frame_arena, maximum * sizeof(*lines));
                tbox_layout_text_run *runs = tbox_arena_alloc(&ctx->frame_arena, maximum * sizeof(*runs));
                if (lines != NULL && runs != NULL) {
                    double line_height = tbox_context_style_line_height(text_style, face);
                    /* Each paragraph (up to a '\n') is shaped from the start
                     * of the current line. Like a browser's soft wrap, a
                     * line that overflows breaks after its last space (the
                     * spaces hang at the line end and never overflow it);
                     * only a word wider than the line breaks before the
                     * grapheme that overflows. The rest of the paragraph
                     * is shaped again from the break. */
                    size_t count = 0, start = 0;
                    uint8_t inline_base = text_style->direction_rtl ? 1 : 0;
                    for (;;) {
                        size_t end = start;
                        while (end < content.size && content.data[end] != '\n') end++;
                        tbox_text_bidi_paragraph *paragraph = tbox_arena_alloc(&ctx->frame_arena, sizeof(*paragraph));
                        tbox_string_view paragraph_text = tbox_string_view_make(content.data + start, end - start);
                        if (paragraph != NULL && !tbox_context_text_paragraph(&ctx->frame_arena, paragraph_text, text_style, paragraph)) paragraph = NULL;
                        if (paragraph != NULL && text_style->unicode_bidi == TBOX_STYLE_UNICODE_BIDI_PLAINTEXT)
                            inline_base = tbox_bidi_first_strong_level(paragraph->codepoints, paragraph->count, inline_base);
                        size_t line_start = start;
                        size_t space_end = 0; /* past the line's last space run; 0 = none */
                        double space_end_width = 0.0;
                        tbox_text_measurer line;
                        tbox_text_measurer_init(&line, face, text_style->letter_spacing, content.data + line_start, end - line_start);
                        while (line.at < line.length) {
                            size_t before       = line.at;
                            double before_width = line.width;
                            char c              = line.data[before];
                            bool space          = c == ' ' || c == '\t';
                            tbox_text_measurer_step_grapheme(&line);
                            if (space) {
                                space_end       = line.at;
                                space_end_width = line.width;
                            } else if (line.width > box->content_box.width && before > 0) {
                                size_t at   = space_end > 0 ? space_end : before;
                                double used = space_end > 0 ? space_end_width : before_width;
                                lines[count++] = (tbox_text_line){ .start = line_start, .end = line_start + at, .width = used, .paragraph = paragraph, .inline_base = inline_base };
                                line_start += at;
                                space_end = 0;
                                tbox_text_measurer_finish(&line);
                                tbox_text_measurer_init(&line, face, text_style->letter_spacing, content.data + line_start, end - line_start);
                            }
                        }
                        lines[count++] = (tbox_text_line){ .start = line_start, .end = end, .width = line.width, .paragraph = paragraph, .inline_base = inline_base };
                        tbox_text_measurer_finish(&line);
                        if (end >= content.size) break;
                        start = end + 1;
                    }
                    if (placeholder) {
                        /* Painting the hint must not create editable lines or scrolling. */
                        field->lines = tbox_arena_alloc_zero(&ctx->frame_arena, sizeof(*field->lines));
                        field->line_count = field->lines != NULL ? 1 : 0;
                        field->scroll_y = 0.0;
                    } else {
                        field->lines = lines;
                        field->line_count = count;
                    }
                    double max_scroll = placeholder ? 0.0 : count * line_height - box->content_box.height;
                    if (max_scroll < 0) max_scroll = 0;
                    if (field->scroll_y > max_scroll) field->scroll_y = max_scroll;
                    if (!placeholder && field->reveal && ctx->focused_node == box->node) {
                        size_t row = tbox_context_text_row(field, field->cursor, field->caret_trailing);
                        double top = row * line_height;
                        if (top < field->scroll_y) field->scroll_y = top;
                        if (top + line_height > field->scroll_y + box->content_box.height)
                            field->scroll_y = top + line_height - box->content_box.height;
                        if (field->scroll_y > max_scroll) field->scroll_y = max_scroll;
                        field->reveal = false;
                    }
                    size_t run_count = 0;
                    for (size_t i = 0; i < count; i++) {
                        tbox_context_text_map *map = tbox_arena_alloc(&ctx->frame_arena, sizeof(*map));
                        bool mapped = false;
                        if (map != NULL && lines[i].paragraph != NULL) {
                            size_t paragraph_start = (content.data != NULL ? (size_t)(lines[i].paragraph->text.data - content.data) : 0);
                            tbox_layout_box map_box = *box;
                            map_box.style = text_style;
                            mapped = tbox_context_text_map_line(&ctx->frame_arena, lines[i].paragraph, lines[i].start,
                                lines[i].start - paragraph_start, lines[i].end - paragraph_start, lines[i].inline_base, &map_box, face, map);
                            if (mapped) {
                                lines[i].map = map;
                                lines[i].width = map->visual.width;
                            }
                        }
                        if (lines[i].end == lines[i].start) continue;
                        runs[run_count++] = (tbox_layout_text_run){
                            .line_y = box->content_box.y + i * line_height - field->scroll_y, .line_height = line_height,
                            .rect = {mapped ? map->x : box->content_box.x, box->content_box.y + i * line_height - field->scroll_y,
                                     lines[i].width, line_height},
                            .text = tbox_string_view_make(content.data + lines[i].start, lines[i].end - lines[i].start),
                            .font = face, .style = text_style,
                        };
                        if (mapped)
                            tbox_text_bidi_flatten(&ctx->frame_arena, &map->visual, &runs[run_count - 1].glyphs, &runs[run_count - 1].glyph_count);
                        else
                            tbox_font_shape_into(&ctx->frame_arena, face, runs[run_count - 1].text, text_style->letter_spacing,
                                                 &runs[run_count - 1].glyphs, &runs[run_count - 1].glyph_count);
                    }
                    box->text_runs = runs;
                    box->text_run_count = run_count;
                    box->scroll_content_height = placeholder ? 0.0 : count * line_height;
                }
            }
        }
        tbox_context_layout_textareas(ctx, box->first_child);
    }
}

/* Textarea runs borrow slices of the field buffer. Find their logical row
 * without a scan of every line for each paint operation. */
static size_t tbox_context_textarea_run_row(const tbox_text_field *field, tbox_string_view text) {
    uintptr_t address = (uintptr_t)text.data, base = (uintptr_t)field->value;
    if (address < base || address - base > field->length) return SIZE_MAX;
    size_t offset = address - base;
    size_t low = 0, high = field->line_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (field->lines[mid].start < offset) low = mid + 1;
        else high = mid;
    }
    if (low == field->line_count || field->lines[low].start != offset ||
        field->lines[low].end - offset != text.size) return SIZE_MAX;
    return low;
}

void tbox_context_paint_textarea_caret(tbox_context *ctx, tbox_display_list *out_list) {
    if (!tbox_context_is_textarea(ctx->focused_node)) return;
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, ctx->focused_node);
    tbox_text_field *field = box != NULL ? tbox_context_text_field(ctx, box->node) : NULL;
    if (field == NULL || field->line_count == 0 || box->style == NULL || box->style->visibility_hidden) return;
    const tbox_style *style = box->style;
    const tbox_font_face *face = tbox_layout_style_face(ctx->fonts, style);
    if (face == NULL) return;
    double line_height = tbox_context_style_line_height(style, face);
    tbox_rect clip = box->content_box, ancestor;
    if (tbox_context_ancestor_clip(box, &ancestor)) clip = tbox_context_rect_intersection(clip, ancestor);
    const tbox_style_part_style *selection = tbox_context_part(style, TBOX_STYLE_PART_SELECTION);
    size_t start = field->anchor < field->cursor ? field->anchor : field->cursor;
    size_t end = field->anchor > field->cursor ? field->anchor : field->cursor;
    typedef struct tbox_textarea_highlight {
        tbox_context_text_highlight *items;
        size_t count;
        bool background;
    } tbox_textarea_highlight;
    tbox_textarea_highlight *rows = tbox_arena_alloc_zero(&ctx->frame_arena, field->line_count * sizeof(*rows));
    if (rows == NULL) return;
    if (field->length > 0 && start < end) {
        for (size_t r = 0; r < box->text_run_count; r++) {
            const tbox_layout_text_run *run = &box->text_runs[r];
            size_t row = tbox_context_textarea_run_row(field, run->text);
            if (row == SIZE_MAX || field->lines[row].map == NULL) continue;
            rows[row].count = tbox_context_text_highlights(&ctx->frame_arena, field->lines[row].map, run->glyphs, run->glyph_count,
                start, end, 0, run->rect.y, line_height, clip, &rows[row].items);
        }
    }
    tbox_vector items;
    tbox_vector_init(&items, &ctx->frame_arena, sizeof(tbox_paint_op), out_list->count + 1);
    for (size_t i = 0; i < out_list->count; i++) {
        tbox_paint_op op = out_list->items[i];
        size_t row = op.kind == TBOX_PAINT_TEXT_RUN && field->length > 0 ? tbox_context_textarea_run_row(field, op.text) : SIZE_MAX;
        if (row != SIZE_MAX && !rows[row].background) {
            tbox_context_text_background(&items, rows[row].items, rows[row].count, selection, clip);
            rows[row].background = true;
        }
        *(tbox_paint_op *)tbox_vector_push(&items) = op;
        if (row != SIZE_MAX) tbox_context_text_foreground(&items, &op, rows[row].items, rows[row].count, selection);
    }
    size_t row = tbox_context_text_row(field, field->cursor, field->caret_trailing);
    const tbox_context_text_map *map = field->lines[row].map;
    tbox_context_text_map fallback;
    if (map == NULL && tbox_context_text_map_make(&ctx->frame_arena, field, box, face, field->lines[row].start, field->lines[row].end, &fallback)) map = &fallback;
    if (map != NULL) {
        double x = tbox_context_text_map_caret(map, field->cursor, field->caret_trailing);
        double right = box->content_box.x + box->content_box.width - 1;
        if (x > right) x = right;
        tbox_context_push_fill(&items, (tbox_rect){x, box->content_box.y + row * line_height - field->scroll_y, 1, line_height},
            style->caret_color.a != 0 ? style->caret_color : style->color, true, clip);
    }
    out_list->items = items.data;
    out_list->count = items.length;
}
