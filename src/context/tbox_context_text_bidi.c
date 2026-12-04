#include "tbox_context_internal.h"
#include <math.h>

static double tbox_context_text_alignment(const tbox_style *style, double available, double width, uint8_t base) {
    tbox_style_text_align align = style->text_align;
    if (style->text_align_logical != 0) {
        bool right = style->text_align_logical == 1 ? base == 1 : base == 0;
        align = right ? TBOX_STYLE_TEXT_ALIGN_RIGHT : TBOX_STYLE_TEXT_ALIGN_LEFT;
    }
    if (align == TBOX_STYLE_TEXT_ALIGN_CENTER) return (available - width) * 0.5;
    if (align == TBOX_STYLE_TEXT_ALIGN_RIGHT) return available - width;
    return 0;
}

bool tbox_context_text_paragraph(tbox_arena *arena, tbox_string_view text, const tbox_style *style, tbox_text_bidi_paragraph *out) {
    bool plaintext = style->unicode_bidi == TBOX_STYLE_UNICODE_BIDI_PLAINTEXT;
    bool override = style->unicode_bidi == TBOX_STYLE_UNICODE_BIDI_BIDI_OVERRIDE || style->unicode_bidi == TBOX_STYLE_UNICODE_BIDI_ISOLATE_OVERRIDE;
    uint8_t base = style->direction_rtl ? 1 : 0;
    if (!tbox_text_bidi_resolve(arena, text, plaintext ? TBOX_BIDI_LEVEL_AUTO : base, override, out)) return false;
    return true;
}

bool tbox_context_text_map_line(tbox_arena *arena, const tbox_text_bidi_paragraph *paragraph, size_t source_start, size_t start, size_t end, uint8_t inline_base, const tbox_layout_box *box, const tbox_font_face *face, tbox_context_text_map *out) {
    *out = (tbox_context_text_map){ .source_start = source_start, .inline_base = inline_base };
    if (!tbox_text_bidi_make_line(arena, paragraph, start, end, face, box->style->letter_spacing, &out->visual)) return false;
    out->x = box->content_box.x + tbox_context_text_alignment(box->style, box->content_box.width, out->visual.width, out->inline_base);
    return true;
}

bool tbox_context_text_map_make(tbox_arena *arena, const tbox_text_field *field, const tbox_layout_box *box, const tbox_font_face *face, size_t start, size_t end, tbox_context_text_map *out) {
    *out = (tbox_context_text_map){0};
    if (box->style == NULL || start > end || end > field->length) return false;
    bool textarea = tbox_context_is_textarea(field->node);
    const tbox_style *style = box->style;
    size_t paragraph_start = start, paragraph_end = end;
    if (textarea) {
        while (paragraph_start > 0 && field->value[paragraph_start - 1] != '\n') paragraph_start--;
        while (paragraph_end < field->length && field->value[paragraph_end] != '\n') paragraph_end++;
    }
    tbox_string_view text = tbox_string_view_make(field->value + paragraph_start, paragraph_end - paragraph_start);
    size_t display_start = start - paragraph_start, display_end = end - paragraph_start;
    out->source_start = start;
    if (!textarea && tbox_layout_is_password_input(field->node)) {
        size_t graphemes = tbox_grapheme_count(field->value, field->length);
        if (graphemes >= SIZE_MAX / sizeof(size_t) - 1) return false;
        size_t *source = tbox_arena_alloc(arena, (graphemes + 1) * sizeof(*source));
        size_t *display = tbox_arena_alloc(arena, (graphemes + 1) * sizeof(*display));
        if (source == NULL || display == NULL) return false;
        tbox_string_view glyph = tbox_layout_password_glyph(face);
        source[0] = display[0] = 0;
        size_t index = 0;
        for (size_t at = 0; at < field->length;) {
            at = tbox_grapheme_next(field->value, field->length, at);
            index++;
            source[index] = at;
            display[index] = index * glyph.size;
        }
        text = tbox_layout_password_mask(arena, face, tbox_string_view_make(field->value, field->length));
        if (text.size != display[graphemes]) return false;
        out->source_offsets = source;
        out->display_offsets = display;
        out->boundary_count = graphemes + 1;
        display_start = 0;
        display_end = text.size;
    }
    tbox_text_bidi_paragraph paragraph;
    if (!tbox_context_text_paragraph(arena, text, style, &paragraph)) return false;
    if (!tbox_text_bidi_make_line(arena, &paragraph, display_start, display_end, face, style->letter_spacing, &out->visual)) return false;
    out->inline_base = style->direction_rtl ? 1 : 0;
    if (style->unicode_bidi == TBOX_STYLE_UNICODE_BIDI_PLAINTEXT) {
        out->inline_base = tbox_bidi_first_strong_level(paragraph.codepoints, paragraph.count, out->inline_base);
        /* Without current-frame lines, recover the preceding strong
         * paragraph for neutral/empty plaintext alignment. */
        if (textarea && tbox_bidi_first_strong_level(paragraph.codepoints, paragraph.count, 2) == 2) {
            size_t before = paragraph_start;
            while (before > 0) {
                size_t finish = before - 1, begin = finish;
                while (begin > 0 && field->value[begin - 1] != '\n') begin--;
                tbox_text_bidi_paragraph previous;
                if (!tbox_context_text_paragraph(arena, tbox_string_view_make(field->value + begin, finish - begin), style, &previous)) break;
                uint8_t strong = tbox_bidi_first_strong_level(previous.codepoints, previous.count, 2);
                if (strong < 2) { out->inline_base = strong; break; }
                before = begin;
            }
        }
    }
    double available = box->content_box.width;
    tbox_rect control;
    if (!textarea && tbox_context_input_control_rect(box, &control)) available -= control.width;
    out->x = box->content_box.x + tbox_context_text_alignment(style, available, out->visual.width, out->inline_base);
    bool current_runs = !textarea && box->text_run_count == 1 && box->text_runs[0].text.size == out->visual.text.size &&
        (out->visual.text.size == 0 || memcmp(box->text_runs[0].text.data, out->visual.text.data, out->visual.text.size) == 0);
    bool aligned_overflow = out->visual.width > available &&
        tbox_context_text_alignment(style, available, out->visual.width, out->inline_base) != 0;
    if (current_runs && !aligned_overflow && field->length > 0 && (style->text_align_logical == 0 || out->inline_base == (style->direction_rtl ? 1 : 0))) {
        out->x = box->text_runs[0].rect.x;
        for (size_t i = 1; i < box->text_run_count; i++)
            if (box->text_runs[i].rect.x < out->x) out->x = box->text_runs[i].rect.x;
    }
    return true;
}

void tbox_context_layout_text_inputs(tbox_context *ctx, tbox_layout_box *box) {
    for (; box != NULL; box = box->next_sibling) {
        if (tbox_context_is_text_input(box->node) && box->style != NULL && box->style->writing_mode == TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB) {
            tbox_text_field *field = tbox_context_text_field(ctx, box->node);
            const tbox_font_face *face = tbox_layout_style_face(ctx->fonts, box->style);
            tbox_context_text_map *map = tbox_arena_alloc(&ctx->frame_arena, sizeof(*map));
            tbox_text_line *line = tbox_arena_alloc(&ctx->frame_arena, sizeof(*line));
            if (field != NULL && face != NULL && map != NULL && line != NULL && tbox_context_text_map_make(&ctx->frame_arena, field, box, face, 0, field->length, map)) {
                *line = (tbox_text_line){ .start = 0, .end = field->length, .width = map->visual.width, .map = map };
                field->lines = line;
                field->line_count = 1;
                if (field->length > 0) {
                    tbox_layout_text_run *run = tbox_arena_alloc_zero(&ctx->frame_arena, sizeof(*run));
                    char *text = tbox_arena_alloc(&ctx->frame_arena, map->visual.text.size);
                    if (run != NULL && text != NULL) {
                        if (box->text_run_count > 0) *run = box->text_runs[0];
                        memcpy(text, map->visual.text.data, map->visual.text.size);
                        run->rect = box->text_run_count > 0 ? box->text_runs[0].rect : box->content_box;
                        run->rect.x = map->x;
                        run->rect.width = map->visual.width;
                        run->font = face;
                        run->style = box->style;
                        run->text = tbox_string_view_make(text, map->visual.text.size);
                        if (tbox_text_bidi_flatten(&ctx->frame_arena, &map->visual, &run->glyphs, &run->glyph_count)) {
                            box->text_runs = run;
                            box->text_run_count = 1;
                        }
                    }
                }
            }
        }
        tbox_context_layout_text_inputs(ctx, box->first_child);
    }
}

size_t tbox_context_text_highlights(tbox_arena *arena, const tbox_context_text_map *map, const tbox_glyph *glyphs, size_t glyph_count, size_t source_start, size_t source_end, double shift_x, double y, double height, tbox_rect clip, tbox_context_text_highlight **out) {
    *out = NULL;
    size_t start = tbox_context_text_map_display(map, source_start), end = tbox_context_text_map_display(map, source_end);
    if (start >= end || map->visual.text.size >= SIZE_MAX / sizeof(size_t) - 1) return 0;
    size_t count = tbox_text_bidi_selection(&map->visual, start, end, NULL, 0);
    if (count == 0 || count > SIZE_MAX / sizeof(tbox_context_text_highlight) || glyph_count > SIZE_MAX / sizeof(tbox_glyph)) return 0;
    tbox_text_interval *intervals = tbox_arena_alloc(arena, count * sizeof(*intervals));
    tbox_context_text_highlight *highlights = tbox_arena_alloc_zero(arena, count * sizeof(*highlights));
    size_t *ids = tbox_arena_alloc(arena, (map->visual.text.size + 1) * sizeof(*ids));
    size_t *ends = tbox_arena_alloc_zero(arena, (map->visual.text.size + 1) * sizeof(*ends));
    size_t *written = tbox_arena_alloc_zero(arena, count * sizeof(*written));
    if (intervals == NULL || highlights == NULL || ids == NULL || ends == NULL || written == NULL) return 0;
    tbox_text_bidi_selection(&map->visual, start, end, intervals, count);
    for (size_t b = 0; b <= map->visual.text.size; b++) ids[b] = SIZE_MAX;
    for (size_t i = 0; i < count; i++)
        highlights[i].rect = tbox_context_rect_intersection((tbox_rect){ map->x + shift_x + intervals[i].left, y, intervals[i].right - intervals[i].left, height }, clip);
    /* Label source bytes by selected visual interval. A glyph cluster can
     * span several graphemes (ffi); a mark can start inside a grapheme. */
    size_t interval = 0;
    for (size_t p = 0; p < map->visual.piece_count; p++) {
        const tbox_text_bidi_piece *piece = &map->visual.pieces[p];
        if (piece->end <= start || piece->start >= end || piece->right <= piece->left) continue;
        while (interval + 1 < count && intervals[interval].right < piece->left + 1e-7) interval++;
        for (size_t b = piece->start; b < piece->end; b++) ids[b] = interval;
    }
    for (size_t g = 0; g < glyph_count; g++) if (glyphs[g].cluster < map->visual.text.size) ends[glyphs[g].cluster] = 1;
    size_t next = map->visual.text.size;
    for (size_t b = map->visual.text.size; b > 0;) {
        b--;
        bool boundary = ends[b] != 0;
        ends[b] = next;
        if (boundary) next = b;
    }
    for (size_t g = 0; g < glyph_count; g++) {
        size_t cluster = glyphs[g].cluster;
        if (cluster >= map->visual.text.size) continue;
        size_t a = cluster > start ? cluster : start;
        size_t b = ends[cluster] < end ? ends[cluster] : end;
        if (a < b && ids[a] < count) highlights[ids[a]].glyph_count++;
    }
    tbox_glyph *selected = glyph_count > 0 ? tbox_arena_alloc(arena, glyph_count * sizeof(*selected)) : NULL;
    if (glyph_count > 0 && selected == NULL) return 0;
    size_t offset = 0;
    for (size_t i = 0; i < count; i++) {
        highlights[i].glyphs = highlights[i].glyph_count > 0 ? selected + offset : NULL;
        written[i] = offset;
        offset += highlights[i].glyph_count;
    }
    for (size_t g = 0; g < glyph_count; g++) {
        size_t cluster = glyphs[g].cluster;
        if (cluster >= map->visual.text.size) continue;
        size_t a = cluster > start ? cluster : start;
        size_t b = ends[cluster] < end ? ends[cluster] : end;
        if (a < b && ids[a] < count) selected[written[ids[a]]++] = glyphs[g];
    }
    *out = highlights;
    return count;
}

void tbox_context_text_background(tbox_vector *items, const tbox_context_text_highlight *highlights, size_t count, const tbox_style_part_style *selection, tbox_rect clip) {
    for (size_t i = 0; i < count; i++) {
        if (highlights[i].rect.width <= 0 || highlights[i].rect.height <= 0) continue;
        tbox_context_push_fill(items, highlights[i].rect, selection->background_declared ? selection->background_color : (tbox_css_rgba){ 130, 175, 235, 255 }, true, clip);
    }
}

void tbox_context_text_foreground(tbox_vector *items, const tbox_paint_op *op, const tbox_context_text_highlight *highlights, size_t count, const tbox_style_part_style *selection) {
    if (!selection->color_declared) return;
    for (size_t i = 0; i < count; i++) {
        if (highlights[i].glyph_count == 0 || highlights[i].rect.width <= 0 || highlights[i].rect.height <= 0) continue;
        tbox_paint_op *copy = tbox_vector_push(items);
        *copy = *op;
        copy->color = selection->color;
        copy->glyphs = highlights[i].glyphs;
        copy->glyph_count = highlights[i].glyph_count;
        copy->clip = op->has_clip ? tbox_context_rect_intersection(op->clip, highlights[i].rect) : highlights[i].rect;
        copy->has_clip = true;
        copy->clip_axis = TBOX_PAINT_CLIP_BOTH;
    }
}

static size_t tbox_context_text_map_index(const size_t *offsets, size_t count, size_t at) {
    size_t low = 0, high = count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (offsets[mid] < at) low = mid + 1;
        else high = mid;
    }
    return low < count ? low : count - 1;
}

size_t tbox_context_text_map_display(const tbox_context_text_map *map, size_t source) {
    if (map->boundary_count > 0)
        return map->display_offsets[tbox_context_text_map_index(map->source_offsets, map->boundary_count, source)];
    if (source <= map->source_start) return 0;
    source -= map->source_start;
    return source < map->visual.text.size ? source : map->visual.text.size;
}

size_t tbox_context_text_map_source(const tbox_context_text_map *map, size_t display) {
    if (map->boundary_count > 0)
        return map->source_offsets[tbox_context_text_map_index(map->display_offsets, map->boundary_count, display)];
    return map->source_start + display;
}

double tbox_context_text_map_caret(const tbox_context_text_map *map, size_t offset, bool trailing) {
    return map->x + tbox_text_bidi_caret(&map->visual, tbox_context_text_map_display(map, offset), trailing);
}

size_t tbox_context_text_map_hit(const tbox_context_text_map *map, double x, bool *trailing) {
    return tbox_context_text_map_source(map, tbox_text_bidi_hit(&map->visual, x - map->x, trailing));
}

size_t tbox_context_text_row(const tbox_text_field *field, size_t offset, bool trailing) {
    size_t row = 0;
    for (size_t i = 0; i < field->line_count; i++) {
        if (offset < field->lines[i].start || offset > field->lines[i].end) continue;
        row = i;
        if (trailing && offset == field->lines[i].end) break;
    }
    return row;
}

size_t tbox_context_cursor_at_point_affinity(const tbox_text_field *field, const tbox_layout_box *box, const tbox_font_face *face, double x, double y, bool *trailing) {
    bool textarea = tbox_context_is_textarea(field->node);
    size_t start = 0, end = field->length, row = 0;
    if (textarea && field->line_count > 0) {
        double height = tbox_context_style_line_height(box->style, face);
        double relative_y = y - box->content_box.y + field->scroll_y;
        row = height > 0 && relative_y > 0 ? (size_t)(relative_y / height) : 0;
        if (row >= field->line_count) row = field->line_count - 1;
        start = field->lines[row].start;
        end = field->lines[row].end;
    }
    const tbox_context_text_map *map = field->line_count > 0 ? field->lines[row].map : NULL;
    tbox_arena arena = tbox_arena_create(0);
    tbox_context_text_map fallback;
    size_t cursor = field->cursor;
    if (map == NULL && tbox_context_text_map_make(&arena, field, box, face, start, end, &fallback)) map = &fallback;
    if (map != NULL) cursor = tbox_context_text_map_hit(map, x + (textarea ? 0 : field->scroll_x), trailing);
    tbox_arena_destroy(&arena);
    return cursor;
}

bool tbox_context_text_horizontal(tbox_text_field *field, const tbox_layout_box *box, const tbox_font_face *face, bool right, bool shift) {
    bool textarea = tbox_context_is_textarea(field->node);
    size_t row = textarea ? tbox_context_text_row(field, field->cursor, field->caret_trailing) : 0;
    size_t start = textarea && field->line_count > 0 ? field->lines[row].start : 0;
    size_t end = textarea && field->line_count > 0 ? field->lines[row].end : field->length;
    if (textarea && field->line_count == 0) {
        start = end = field->cursor;
        while (start > 0 && field->value[start - 1] != '\n') start--;
        while (end < field->length && field->value[end] != '\n') end++;
    }
    if (start > field->length) start = field->length;
    if (end > field->length) end = field->length;
    tbox_arena arena = tbox_arena_create(0);
    const tbox_context_text_map *map = field->line_count > 0 ? field->lines[row].map : NULL;
    tbox_context_text_map fallback;
    if (map == NULL && tbox_context_text_map_make(&arena, field, box, face, start, end, &fallback)) map = &fallback;
    bool built = map != NULL;
    if (built) {
        field->has_preferred_x = false;
        size_t cursor = tbox_context_text_map_display(map, field->cursor);
        bool affinity = field->caret_trailing;
        if (!shift && field->anchor != field->cursor) {
            size_t a = field->anchor < field->cursor ? field->anchor : field->cursor;
            size_t b = field->anchor > field->cursor ? field->anchor : field->cursor;
            bool multiple_lines = field->line_count > 0 ? tbox_context_text_row(field, a, false) != tbox_context_text_row(field, b, true) : a < start || b > end;
            if (textarea && multiple_lines) {
                bool forward = right != (map->inline_base == 1);
                field->cursor = forward ? b : a;
                field->caret_trailing = forward;
                tbox_arena_destroy(&arena);
                return true;
            }
            tbox_text_interval *intervals = tbox_arena_alloc(&arena, map->visual.piece_count * sizeof(*intervals));
            size_t count = intervals != NULL ? tbox_text_bidi_selection(&map->visual, tbox_context_text_map_display(map, a), tbox_context_text_map_display(map, b), intervals, map->visual.piece_count) : 0;
            if (count > 0) cursor = tbox_text_bidi_hit(&map->visual, right ? intervals[count - 1].right + 1e-6 : intervals[0].left - 1e-6, &affinity);
        } else {
            size_t moved = tbox_text_bidi_move(&map->visual, cursor, affinity, right, &affinity);
            if (moved == cursor && affinity == field->caret_trailing && textarea) {
                bool forward = right != (map->inline_base == 1);
                if (field->line_count == 0 && ((forward && end < field->length) || (!forward && start > 0))) {
                    field->cursor = forward ? end + 1 : start - 1;
                    field->caret_trailing = !forward;
                    tbox_arena_destroy(&arena);
                    return true;
                }
                if ((forward && row + 1 < field->line_count) || (!forward && row > 0)) {
                    row = forward ? row + 1 : row - 1;
                    size_t at = forward ? field->lines[row].start : field->lines[row].end;
                    field->cursor = at < field->length ? at : field->length;
                    field->caret_trailing = !forward;
                    tbox_arena_destroy(&arena);
                    return true;
                }
            }
            cursor = moved;
        }
        field->cursor = tbox_context_text_map_source(map, cursor);
        field->caret_trailing = affinity;
    }
    tbox_arena_destroy(&arena);
    return built;
}

bool tbox_context_text_vertical(tbox_text_field *field, const tbox_layout_box *box, const tbox_font_face *face, bool down) {
    if (field->line_count == 0) return false;
    size_t row = tbox_context_text_row(field, field->cursor, field->caret_trailing);
    if ((down && row + 1 >= field->line_count) || (!down && row == 0)) return false;
    tbox_arena arena = tbox_arena_create(0);
    tbox_context_text_map current_fallback, target_fallback;
    const tbox_context_text_map *current = field->lines[row].map;
    if (current == NULL && tbox_context_text_map_make(&arena, field, box, face, field->lines[row].start, field->lines[row].end, &current_fallback)) current = &current_fallback;
    if (current != NULL && !field->has_preferred_x) {
        field->preferred_x = tbox_context_text_map_caret(current, field->cursor, field->caret_trailing);
        field->has_preferred_x = true;
    }
    row = down ? row + 1 : row - 1;
    const tbox_context_text_map *target = field->lines[row].map;
    if (target == NULL && tbox_context_text_map_make(&arena, field, box, face, field->lines[row].start, field->lines[row].end, &target_fallback)) target = &target_fallback;
    bool built = current != NULL && target != NULL;
    if (built) field->cursor = tbox_context_text_map_hit(target, field->preferred_x, &field->caret_trailing);
    tbox_arena_destroy(&arena);
    return built;
}
