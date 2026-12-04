#include "tbox_context_internal.h"

static void tbox_context_bind_text_value(tbox_context *ctx, tbox_text_field *field);

static void tbox_context_bind_text_value(tbox_context *ctx, tbox_text_field *field) {
    if (tbox_context_is_textarea(field->node)) {
        tbox_html_node *node = (tbox_html_node *)field->node;
        if (node->first_child == NULL || node->first_child->type != TBOX_HTML_NODE_TEXT ||
            node->first_child != node->last_child)
            tbox_html_node_set_text_content(ctx->document, node, tbox_string_view_make("", 0));
        node->first_child->text.text = tbox_string_view_make(field->value, field->length);
        return;
    }
    /* Keep the DOM view tied to the field's owned buffer. In particular,
     * bind the initial HTML value before a cursor-only key event arrives. */
    tbox_html_attribute *attribute = (tbox_html_attribute *)tbox_html_node_get_attribute(
        field->node, tbox_string_view_make("value", 5));
    if (attribute == NULL) {
        tbox_html_node_set_attribute(ctx->document, (tbox_html_node *)field->node,
                                     tbox_string_view_make("value", 5),
                                     tbox_string_view_make(field->value, field->length));
        attribute = (tbox_html_attribute *)tbox_html_node_get_attribute(field->node, tbox_string_view_make("value", 5));
    }
    if (attribute != NULL) attribute->value = tbox_string_view_make(field->value, field->length);
}

tbox_text_field *tbox_context_text_field(tbox_context *ctx, const tbox_html_node *node) {
    for (tbox_text_field *field = ctx->text_fields; field != NULL; field = field->next) {
        if (field->node == node) {
            const tbox_html_attribute *attribute = tbox_context_is_textarea(node) ? NULL :
                tbox_html_node_get_attribute(node, tbox_string_view_make("value", 5));
            bool external_text = tbox_context_is_textarea(node) &&
                (node->first_child == NULL || node->first_child->type != TBOX_HTML_NODE_TEXT ||
                 node->first_child->text.text.data != field->value);
            if ((attribute != NULL && attribute->value.data != field->value) || external_text) {
                tbox_string_view source = external_text ? tbox_html_node_text_content(&ctx->frame_arena, node) : attribute->value;
                if (source.size == SIZE_MAX) return NULL;
                char *copy = realloc(field->value, source.size + 1);
                if (copy == NULL) return NULL;
                field->value = copy;
                field->capacity = source.size + 1;
                if (source.size > 0) {
                    memcpy(field->value, source.data, source.size);
                }
                field->length = field->cursor = field->anchor = source.size;
                field->caret_trailing = true;
                field->has_preferred_x = false;
                field->lines = NULL;
                field->line_count = 0;
                field->scroll_x = field->scroll_y = 0.0;
                field->value[field->length] = '\0';
                tbox_context_bind_text_value(ctx, field);
            }
            return field;
        }
    }
    const tbox_html_attribute *initial = tbox_context_is_textarea(node) ? NULL :
        tbox_html_node_get_attribute(node, tbox_string_view_make("value", 5));
    tbox_string_view initial_text = tbox_context_is_textarea(node) ?
        tbox_html_node_text_content(&ctx->frame_arena, node) :
        (initial != NULL ? initial->value : tbox_string_view_make(NULL, 0));
    size_t length = initial_text.size;
    if (length == SIZE_MAX) return NULL;
    tbox_text_field *field = calloc(1, sizeof(*field));
    if (field == NULL) return NULL;
    field->value = malloc(length + 1);
    if (field->value == NULL) {
        free(field);
        return NULL;
    }
    if (length > 0) memcpy(field->value, initial_text.data, length);
    field->value[length] = '\0';
    field->node = node;
    field->length = field->cursor = field->anchor = length;
    field->caret_trailing = true;
    field->capacity = length + 1;
    field->reveal = true;
    field->next = ctx->text_fields;
    ctx->text_fields = field;
    tbox_context_bind_text_value(ctx, field);
    return field;
}

void tbox_context_sync_text_value(tbox_context *ctx, tbox_text_field *field) {
    field->lines = NULL;
    field->line_count = 0;
    field->has_preferred_x = false;
    /* The field owns its reusable buffer. The DOM view points at it so
     * layout and application code see the live value without an arena
     * allocation for every keystroke. */
    tbox_context_bind_text_value(ctx, field);
    tbox_context_emit_input(ctx, field->node, tbox_string_view_make(field->value, field->length));
}

size_t tbox_context_cursor_at_x(const tbox_text_field *field, const tbox_layout_box *box,
                                       const tbox_font_face *face, double x) {
    return tbox_context_cursor_at_point_affinity(field, box, face, x, box->content_box.y, NULL);
}

size_t tbox_context_cursor_at_point(const tbox_text_field *field, const tbox_layout_box *box,
                                           const tbox_font_face *face, double x, double y) {
    return tbox_context_cursor_at_point_affinity(field, box, face, x, y, NULL);
}

bool tbox_context_drag_select(tbox_context *ctx, double x) {
    if (ctx == NULL || !tbox_context_is_text_control(ctx->focused_node) ||
        !tbox_context_node_attached(ctx, ctx->focused_node) ||
        !tbox_context_focusable(ctx, ctx->focused_node)) return false;
    tbox_text_field *field = tbox_context_text_field(ctx, ctx->focused_node);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, ctx->focused_node);
    if (field == NULL || box == NULL || box->style == NULL) return false;
    const tbox_style *style = box->style;
    const tbox_font_face *face = tbox_layout_style_face(ctx->fonts, style);
    if (face == NULL) return false;
    bool trailing;
    size_t cursor = tbox_context_cursor_at_point_affinity(field, box, face, x, box->content_box.y, &trailing);
    if (cursor == field->cursor && trailing == field->caret_trailing) return false;
    field->cursor = cursor;
    field->caret_trailing = trailing;
    field->has_preferred_x = false;
    return true;
}

bool tbox_context_drag_select_at(tbox_context *ctx, double x, double y) {
    if (ctx == NULL || !tbox_context_is_text_control(ctx->focused_node) ||
        !tbox_context_node_attached(ctx, ctx->focused_node) ||
        !tbox_context_focusable(ctx, ctx->focused_node)) return false;
    if (!tbox_context_is_textarea(ctx->focused_node)) return tbox_context_drag_select(ctx, x);
    tbox_text_field *field = tbox_context_text_field(ctx, ctx->focused_node);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, ctx->focused_node);
    if (field == NULL || box == NULL || box->style == NULL) return false;
    const tbox_font_face *face = tbox_layout_style_face(ctx->fonts, box->style);
    if (face == NULL) return false;
    bool trailing;
    size_t cursor = tbox_context_cursor_at_point_affinity(field, box, face, x, y, &trailing);
    if (cursor == field->cursor && trailing == field->caret_trailing) return false;
    field->cursor = cursor;
    field->caret_trailing = trailing;
    field->has_preferred_x = false;
    field->reveal = true;
    return true;
}

tbox_string_view tbox_context_selected_text(tbox_context *ctx) {
    if (ctx == NULL || !tbox_context_is_text_control(ctx->focused_node) ||
        tbox_layout_is_password_input(ctx->focused_node) ||
        !tbox_context_node_attached(ctx, ctx->focused_node) ||
        !tbox_context_focusable(ctx, ctx->focused_node))
        return tbox_string_view_make(NULL, 0);
    tbox_text_field *field = tbox_context_text_field(ctx, ctx->focused_node);
    if (field == NULL || field->anchor == field->cursor)
        return tbox_string_view_make(NULL, 0);
    size_t start = field->anchor < field->cursor ? field->anchor : field->cursor;
    size_t end = field->anchor > field->cursor ? field->anchor : field->cursor;
    return tbox_string_view_make(field->value + start, end - start);
}

bool tbox_context_dispatch_text(tbox_context *ctx, tbox_string_view text) {
    if (ctx == NULL || !tbox_context_is_text_control(ctx->focused_node) ||
        !tbox_context_node_attached(ctx, ctx->focused_node) ||
        !tbox_context_focusable(ctx, ctx->focused_node) ||
        text.data == NULL || text.size == 0 || !tbox_string_view_valid_utf8(text)) return false;
    for (size_t i = 0; i < text.size;) {
        size_t next = tbox_utf8_next(text.data, text.size, i);
        if (((unsigned char)text.data[i] < 0x20 &&
            !(tbox_context_is_textarea(ctx->focused_node) &&
              (text.data[i] == '\n' || text.data[i] == '\t'))) ||
            (unsigned char)text.data[i] == 0x7f ||
            (next == i + 2 && (unsigned char)text.data[i] == 0xc2 &&
             (unsigned char)text.data[i + 1] >= 0x80 &&
             (unsigned char)text.data[i + 1] <= 0x9f)) return false;
        i = next;
    }
    tbox_text_field *field = tbox_context_text_field(ctx, ctx->focused_node);
    if (field == NULL) return false;
    size_t start = field->anchor < field->cursor ? field->anchor : field->cursor;
    size_t end = field->anchor > field->cursor ? field->anchor : field->cursor;
    size_t remaining = field->length - (end - start);
    if (text.size > SIZE_MAX - remaining - 1) return false;
    size_t needed = remaining + text.size + 1;
    if (tbox_context_is_number_input(ctx->focused_node)) {
        char *proposal = malloc(needed);
        if (proposal == NULL) return false;
        memcpy(proposal, field->value, start);
        memcpy(proposal + start, text.data, text.size);
        memcpy(proposal + start + text.size, field->value + end, field->length - end);
        bool accepted = tbox_context_number_syntax(
            tbox_string_view_make(proposal, needed - 1), false);
        free(proposal);
        if (!accepted) return false;
    }
    if (needed > field->capacity) {
        size_t capacity = field->capacity;
        while (capacity < needed) {
            if (capacity > SIZE_MAX / 2) { capacity = needed; break; }
            capacity *= 2;
        }
        char *value = realloc(field->value, capacity);
        if (value == NULL) return false;
        field->value = value;
        field->capacity = capacity;
    }
    memmove(field->value + start + text.size,
            field->value + end, field->length - end + 1);
    memcpy(field->value + start, text.data, text.size);
    field->length = remaining + text.size;
    field->cursor = field->anchor = tbox_grapheme_ceil(field->value, field->length, start + text.size);
    field->caret_trailing = true;
    field->reveal = true;
    tbox_context_sync_text_value(ctx, field);
    return true;
}

void tbox_context_paint_text_input_caret(tbox_context *ctx, tbox_display_list *out_list) {
    if (!tbox_context_is_text_input(ctx->focused_node)) return;
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, ctx->focused_node);
    tbox_text_field *field = box != NULL ? tbox_context_text_field(ctx, box->node) : NULL;
    if (field == NULL || box->style == NULL || box->style->visibility_hidden || box->content_box.width <= 0) return;
    const tbox_style *style = box->style;
    const tbox_font_face *face = tbox_layout_style_face(ctx->fonts, style);
    if (face == NULL) return;
    const tbox_context_text_map *map = field->line_count > 0 ? field->lines[0].map : NULL;
    tbox_context_text_map fallback;
    if (map == NULL) {
        if (!tbox_context_text_map_make(&ctx->frame_arena, field, box, face, 0, field->length, &fallback)) return;
        map = &fallback;
    }
    tbox_rect clip = box->content_box, control, ancestor;
    if (tbox_context_input_control_rect(box, &control)) clip.width -= control.width;
    double available = clip.width;
    if (available <= 0) return;
    if (tbox_context_ancestor_clip(box, &ancestor)) clip = tbox_context_rect_intersection(clip, ancestor);
    double visible = available > 1 ? available - 1 : 0;
    double origin = map->x - box->content_box.x;
    double cursor = tbox_context_text_map_caret(map, field->cursor, field->caret_trailing) - box->content_box.x;
    if (cursor < field->scroll_x) field->scroll_x = cursor;
    if (cursor > field->scroll_x + visible) field->scroll_x = cursor - visible;
    double minimum = origin < 0 ? origin : 0;
    double maximum = origin + map->visual.width - visible;
    if (maximum < 0) maximum = 0;
    if (field->scroll_x < minimum) field->scroll_x = minimum;
    if (field->scroll_x > maximum) field->scroll_x = maximum;
    if (origin >= 0 && origin + map->visual.width <= visible) field->scroll_x = 0;
    double x = box->content_box.x + cursor - field->scroll_x;
    double caret_width = available < 1 ? available : 1;
    if (x > box->content_box.x + available - caret_width) x = box->content_box.x + available - caret_width;
    double height = tbox_context_style_line_height(style, face);
    if (height > box->content_box.height) height = box->content_box.height;
    const tbox_style_part_style *selection = tbox_context_part(style, TBOX_STYLE_PART_SELECTION);
    size_t start = field->anchor < field->cursor ? field->anchor : field->cursor;
    size_t end = field->anchor > field->cursor ? field->anchor : field->cursor;
    tbox_context_text_highlight *highlights = NULL;
    size_t highlight_count = 0;
    if (start < end && box->text_run_count == 1)
        highlight_count = tbox_context_text_highlights(&ctx->frame_arena, map, box->text_runs[0].glyphs, box->text_runs[0].glyph_count,
            start, end, -field->scroll_x, box->content_box.y, height, clip, &highlights);
    tbox_vector items;
    tbox_vector_init(&items, &ctx->frame_arena, sizeof(tbox_paint_op), out_list->count + 1);
    bool background = false;
    for (size_t i = 0; i < out_list->count; i++) {
        tbox_paint_op op = out_list->items[i];
        bool own_text = op.kind == TBOX_PAINT_TEXT_RUN && box->text_run_count == 1 &&
            op.text.data == box->text_runs[0].text.data && op.text.size == box->text_runs[0].text.size;
        if (own_text) {
            op.rect.x -= field->scroll_x;
            op.clip = op.has_clip ? tbox_context_rect_intersection(op.clip, clip) : clip;
            op.has_clip = true;
            op.clip_axis = TBOX_PAINT_CLIP_BOTH;
            if (!background) {
                tbox_context_text_background(&items, highlights, highlight_count, selection, clip);
                background = true;
            }
        }
        *(tbox_paint_op *)tbox_vector_push(&items) = op;
        if (own_text) tbox_context_text_foreground(&items, &op, highlights, highlight_count, selection);
    }
    tbox_context_push_fill(&items, (tbox_rect){x, box->content_box.y, caret_width, height},
        style->caret_color.a != 0 ? style->caret_color : style->color, true, clip);
    out_list->items = items.data;
    out_list->count = items.length;
}
