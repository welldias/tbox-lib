#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <math.h>
#include <stdio.h>

static void key(tbox_context *ctx, tbox_key code, bool shift, bool control) {
    tbox_context_dispatch_key(ctx, &(tbox_key_event){ .key = code, .pressed = true, .shift = shift, .control = control });
}

static int mixed(tbox_font_face_cache *fonts, bool textarea) {
    int failures = 0;
    const char *html = textarea ? "<textarea id=f>ab אב cd</textarea>" : "<input id=f value='ab אב cd'>";
    const char *css = "body{margin:0}input,textarea{display:block;width:240px;height:50px;font:20px/24px sans-serif;direction:ltr}"
        "input::selection,textarea::selection{background-color:rgb(17,83,149);color:rgb(231,19,77)}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_html_node *node = tbox_context_query(ctx, "#f", 2);
    TBOX_TEST_REQUIRE(node != NULL && tbox_context_control_focus(ctx, node));
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_text_field *field = tbox_context_text_field(ctx, node);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
    TBOX_TEST_REQUIRE(field != NULL && box != NULL && field->line_count == 1 && field->lines[0].map != NULL);
    const tbox_font_face *face = tbox_layout_style_face(fonts, box->style);
    double prefix = tbox_font_measure_text(face, tbox_string_view_from_cstr("ab "));
    double bet = tbox_font_measure_text(face, tbox_string_view_from_cstr("ב"));
    double left = field->lines[0].map->x + prefix;
    tbox_context_dispatch_click(ctx, left + bet * .2, box->content_box.y + 8);
    TBOX_TEST_ASSERT(field->cursor == 7 && field->caret_trailing);
    tbox_context_dispatch_click(ctx, left + bet * .8, box->content_box.y + 8);
    TBOX_TEST_ASSERT(field->cursor == 5 && !field->caret_trailing);
    /* A logical interval selects b, space and alef; bet stays unselected
     * between its two visual rectangles. */
    field->anchor = 1;
    field->cursor = 5;
    field->caret_trailing = true;
    tbox_context_run_frame(ctx, 400, 300, &list);
    size_t backgrounds = 0, foregrounds = 0, selected_glyphs = 0;
    tbox_rect rectangles[2] = {{0}};
    for (size_t i = 0; i < list.count; i++) {
        const tbox_paint_op *op = &list.items[i];
        if (op->kind == TBOX_PAINT_FILL_RECT && op->color.r == 17 && op->color.g == 83 && op->color.b == 149) {
            if (backgrounds < 2) rectangles[backgrounds] = op->rect;
            backgrounds++;
        }
        if (op->kind == TBOX_PAINT_TEXT_RUN && op->color.r == 231 && op->color.g == 19 && op->color.b == 77) {
            foregrounds++;
            selected_glyphs += op->glyph_count;
            TBOX_TEST_ASSERT(op->has_clip && op->clip_axis == TBOX_PAINT_CLIP_BOTH);
            for (size_t g = 0; g < op->glyph_count; g++)
                TBOX_TEST_ASSERT(op->glyphs[g].cluster == 1 || op->glyphs[g].cluster == 2 || op->glyphs[g].cluster == 3);
        }
    }
    TBOX_TEST_ASSERT(backgrounds == 2 && foregrounds == 2 && selected_glyphs == 3);
    TBOX_TEST_ASSERT(rectangles[0].x + rectangles[0].width < rectangles[1].x);
    TBOX_TEST_ASSERT(fabs(rectangles[1].x - rectangles[0].x - rectangles[0].width - bet) < 1e-6);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_selected_text(ctx), "b א"));
    /* The same logical offset has two physical carets. */
    field->cursor = field->anchor = 3;
    field->caret_trailing = true;
    tbox_context_run_frame(ctx, 400, 300, &list);
    double before = list.items[list.count - 1].rect.x;
    field->caret_trailing = false;
    tbox_context_run_frame(ctx, 400, 300, &list);
    TBOX_TEST_ASSERT(list.items[list.count - 1].rect.x > before + bet);
    TBOX_TEST_ASSERT(tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr("אב")));
    TBOX_TEST_ASSERT(field->lines == NULL && field->line_count == 0);
    key(ctx, TBOX_KEY_HOME, false, false);
    key(ctx, TBOX_KEY_LEFT, true, false);
    TBOX_TEST_ASSERT(field->anchor == 0 && field->cursor == 2);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_selected_text(ctx), "א"));
    key(ctx, TBOX_KEY_LEFT, false, false);
    TBOX_TEST_ASSERT(field->cursor == 2 && field->anchor == 2);
    key(ctx, TBOX_KEY_LEFT, false, false);
    TBOX_TEST_ASSERT(field->cursor == 4);
    key(ctx, TBOX_KEY_RIGHT, false, false);
    TBOX_TEST_ASSERT(field->cursor == 2);
    tbox_context_close(ctx);
    return failures;
}

static int paragraphs(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<textarea id=f>אב 12 34 56 78</textarea>";
    const char *css = "textarea{width:50px;height:90px;font:20px/24px sans-serif;direction:ltr;unicode-bidi:plaintext;text-align:start}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_html_node *node = tbox_context_query(ctx, "#f", 2);
    TBOX_TEST_REQUIRE(node != NULL && tbox_context_control_focus(ctx, node));
    tbox_text_field *field = tbox_context_text_field(ctx, node);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
    TBOX_TEST_REQUIRE(field != NULL && box != NULL && field->line_count >= 3);
    for (size_t i = 0; i < field->line_count; i++) {
        TBOX_TEST_REQUIRE(field->lines[i].map != NULL);
        TBOX_TEST_ASSERT(field->lines[i].paragraph == field->lines[0].paragraph);
        TBOX_TEST_ASSERT(field->lines[i].map->visual.base == 1);
        TBOX_TEST_ASSERT(fabs(field->lines[i].map->x + field->lines[i].width - box->content_box.x - box->content_box.width) < 1e-6);
    }
    size_t boundary = field->lines[0].end;
    TBOX_TEST_ASSERT(tbox_context_text_row(field, boundary, true) == 0);
    TBOX_TEST_ASSERT(tbox_context_text_row(field, boundary, false) == 1);
    field->cursor = field->anchor = boundary;
    field->caret_trailing = true;
    key(ctx, TBOX_KEY_LEFT, false, false);
    TBOX_TEST_ASSERT(field->cursor == boundary && !field->caret_trailing);
    field->cursor = field->anchor = field->lines[1].start + 1;
    key(ctx, TBOX_KEY_HOME, false, false);
    TBOX_TEST_ASSERT(field->cursor == field->lines[1].start && !field->caret_trailing);
    key(ctx, TBOX_KEY_END, false, false);
    TBOX_TEST_ASSERT(field->cursor == field->lines[1].end && field->caret_trailing);
    key(ctx, TBOX_KEY_END, false, true);
    TBOX_TEST_ASSERT(field->cursor == field->length);
    key(ctx, TBOX_KEY_HOME, false, true);
    TBOX_TEST_ASSERT(field->cursor == 0);
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr("abcdef\nx\nabcdef"));
    tbox_context_run_frame(ctx, 400, 300, &list);
    /* Increase width so each LF paragraph occupies one line. */
    tbox_html_node_set_attribute(ctx->document, node, tbox_string_view_from_cstr("style"), tbox_string_view_from_cstr("width:240px"));
    tbox_context_run_frame(ctx, 400, 300, &list);
    TBOX_TEST_REQUIRE(field->line_count == 3);
    field->cursor = field->anchor = 5;
    field->caret_trailing = true;
    key(ctx, TBOX_KEY_DOWN, false, false);
    TBOX_TEST_ASSERT(field->cursor == 8 && field->has_preferred_x);
    tbox_context_run_frame(ctx, 400, 300, &list);
    key(ctx, TBOX_KEY_DOWN, false, false);
    TBOX_TEST_ASSERT(field->cursor == 14);
    key(ctx, TBOX_KEY_UP, false, false);
    key(ctx, TBOX_KEY_UP, false, false);
    TBOX_TEST_ASSERT(field->cursor == 5);
    tbox_context_close(ctx);
    return failures;
}

static int labels_and_masks(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<body><input id=p type=password value='אבa&#x301;'>"
        "<select id=s dir=rtl><option>ab אב cd</option></select></body>";
    const char *css = "input,select{display:block;width:240px;font:20px/24px sans-serif;unicode-bidi:plaintext}select{unicode-bidi:normal}select::picker-icon{width:22px;color:rgb(3,97,151)}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_html_node *password = tbox_context_query(ctx, "#p", 2);
    tbox_html_node *select = tbox_context_query(ctx, "#s", 2);
    tbox_text_field *field = tbox_context_text_field(ctx, password);
    TBOX_TEST_REQUIRE(field != NULL && field->line_count == 1 && field->lines[0].map != NULL);
    const tbox_context_text_map *map = field->lines[0].map;
    TBOX_TEST_ASSERT(map->visual.base == 0 && map->visual.piece_count == 3);
    TBOX_TEST_ASSERT(map->boundary_count == 4 && map->source_offsets[3] == 7);
    TBOX_TEST_ASSERT(!tbox_string_view_equal(map->visual.text, tbox_string_view_make(field->value, field->length)));
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, select);
    TBOX_TEST_REQUIRE(box != NULL && box->text_run_count == 1);
    bool reversed = false;
    const tbox_layout_text_run *run = &box->text_runs[0];
    for (size_t g = 1; g < run->glyph_count; g++)
        if (run->glyphs[g - 1].cluster == 5 && run->glyphs[g].cluster == 3) reversed = true;
    TBOX_TEST_ASSERT(reversed);
    TBOX_TEST_ASSERT(fabs(run->rect.x + run->rect.width - box->content_box.x - box->content_box.width) < 1e-6);
    bool icon_left = false, label_clipped = false;
    for (size_t i = 0; i < list.count; i++) {
        const tbox_paint_op *op = &list.items[i];
        if (op->kind == TBOX_PAINT_FILL_RECT && op->color.r == 3 && op->color.g == 97 && op->color.b == 151 &&
            fabs(op->rect.x - box->content_box.x - 4) < 1e-6) icon_left = true;
        if (op->kind == TBOX_PAINT_TEXT_RUN && op->text.data == run->text.data && op->has_clip &&
            fabs(op->clip.x - box->content_box.x - 30) < 1e-6) label_clipped = true;
    }
    TBOX_TEST_ASSERT(icon_left && label_clipped);
    tbox_context_dispatch_click(ctx, box->content_box.x + 5, box->content_box.y + 5);
    tbox_context_run_frame(ctx, 400, 300, &list);
    TBOX_TEST_ASSERT(ctx->open_select == select);
    reversed = false;
    for (size_t i = 0; i < list.count; i++) {
        const tbox_paint_op *op = &list.items[i];
        if (op->kind != TBOX_PAINT_TEXT_RUN || !tbox_string_view_equal_cstr(op->text, "ab אב cd")) continue;
        for (size_t g = 1; g < op->glyph_count; g++)
            if (op->glyphs[g - 1].cluster == 5 && op->glyphs[g].cluster == 3 && op->rect.y > box->border_box.y + box->border_box.height) reversed = true;
    }
    TBOX_TEST_ASSERT(reversed);
    tbox_context_close(ctx);
    return failures;
}

static int plaintext_alignment(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<body><textarea id=f>\nabc\n\nאב\n123\n</textarea>"
        "<pre id=p>\nabc\n\nאב\n123\n</pre><p id=e>אב</p><p id=j>אב</p></body>";
    const char *css = "textarea,pre,p{width:240px;font:20px/24px sans-serif;direction:rtl;unicode-bidi:plaintext;text-align:start}"
        "textarea{height:160px}#e{text-align:end}#j{text-align:justify}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 500, 600, &list);
    tbox_html_node *node = tbox_context_query(ctx, "#f", 2);
    tbox_text_field *field = tbox_context_text_field(ctx, node);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
    /* HTML strips the first LF in textarea/pre. Add it through the API. */
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr("\nabc\n\nאב\n123\n"));
    tbox_context_run_frame(ctx, 500, 600, &list);
    box = tbox_context_find_box(ctx->root, node);
    TBOX_TEST_REQUIRE(field != NULL && box != NULL && field->line_count == 6);
    static const uint8_t directions[] = {1, 0, 0, 1, 1, 1};
    for (size_t i = 0; i < 6; i++) {
        const tbox_context_text_map *map = field->lines[i].map;
        TBOX_TEST_REQUIRE(map != NULL);
        TBOX_TEST_ASSERT(map->inline_base == directions[i]);
        double expected = box->content_box.x + (directions[i] ? box->content_box.width - map->visual.width : 0);
        TBOX_TEST_ASSERT(fabs(map->x - expected) < 1e-6);
    }
    TBOX_TEST_ASSERT(field->lines[4].map->visual.base == 0);
    TBOX_TEST_ASSERT(field->lines[5].map->visual.base == 0);
    /* Mutation invalidates the frame cache; the fallback must recover
     * the earlier RTL paragraph for a neutral line too. */
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr("אב\n123\n"));
    box = tbox_context_find_box(ctx->root, node);
    const tbox_font_face *face = tbox_layout_style_face(fonts, box->style);
    tbox_arena arena = tbox_arena_create(0);
    tbox_context_text_map temporary;
    TBOX_TEST_ASSERT(tbox_context_text_map_make(&arena, field, box, face, 9, 9, &temporary));
    TBOX_TEST_ASSERT(temporary.inline_base == 1 && temporary.visual.base == 0);
    tbox_arena_destroy(&arena);
    const tbox_layout_box *pre = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#p", 2));
    TBOX_TEST_REQUIRE(pre != NULL && pre->text_run_count >= 3);
    for (size_t i = 0; i < pre->text_run_count; i++) {
        const tbox_layout_text_run *run = &pre->text_runs[i];
        if (tbox_string_view_equal_cstr(run->text, "abc"))
            TBOX_TEST_ASSERT(fabs(run->rect.x - pre->content_box.x) < 1e-6);
        if (tbox_string_view_equal_cstr(run->text, "123"))
            TBOX_TEST_ASSERT(fabs(run->rect.x + run->rect.width - pre->content_box.x - pre->content_box.width) < 1e-6);
    }
    const tbox_layout_box *end = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#e", 2));
    const tbox_layout_box *justify = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#j", 2));
    TBOX_TEST_REQUIRE(end != NULL && end->text_run_count == 1 && justify != NULL && justify->text_run_count == 1);
    TBOX_TEST_ASSERT(fabs(end->text_runs[0].rect.x - end->content_box.x) < 1e-6);
    TBOX_TEST_ASSERT(fabs(justify->text_runs[0].rect.x + justify->text_runs[0].rect.width - justify->content_box.x - justify->content_box.width) < 1e-6);
    tbox_context_close(ctx);
    return failures;
}

static int clipped_selection(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<body><input id=r dir=rtl value='אבגדהוזחטיכלמנסעפצקרשת'>"
        "<input id=l value=office></body>";
    const char *css = "input{display:block;width:65px;font:20px/24px sans-serif}"
        "input::selection{background-color:rgb(17,83,149);color:rgb(231,19,77)}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_html_node *rtl = tbox_context_query(ctx, "#r", 2);
    TBOX_TEST_REQUIRE(tbox_context_control_focus(ctx, rtl));
    key(ctx, TBOX_KEY_END, false, false);
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_text_field *field = tbox_context_text_field(ctx, rtl);
    TBOX_TEST_REQUIRE(field != NULL);
    TBOX_TEST_ASSERT(field->scroll_x < 0);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, rtl);
    double x = list.items[list.count - 1].rect.x;
    TBOX_TEST_ASSERT(x >= box->content_box.x && x < box->content_box.x + box->content_box.width);
    tbox_context_dispatch_click(ctx, x + .1, box->content_box.y + 8);
    TBOX_TEST_ASSERT(field->cursor == field->length);
    key(ctx, TBOX_KEY_HOME, false, false);
    tbox_context_run_frame(ctx, 400, 300, &list);
    TBOX_TEST_ASSERT(field->scroll_x >= 0);
    tbox_html_node *latin = tbox_context_query(ctx, "#l", 2);
    TBOX_TEST_REQUIRE(tbox_context_control_focus(ctx, latin));
    field = tbox_context_text_field(ctx, latin);
    field->anchor = 2;
    field->cursor = 3;
    tbox_context_run_frame(ctx, 400, 300, &list);
    size_t backgrounds = 0, glyphs = 0;
    for (size_t i = 0; i < list.count; i++) {
        const tbox_paint_op *op = &list.items[i];
        if (op->kind == TBOX_PAINT_FILL_RECT && op->color.r == 17 && op->color.g == 83) backgrounds++;
        if (op->kind == TBOX_PAINT_TEXT_RUN && op->color.r == 231 && op->color.g == 19) {
            glyphs += op->glyph_count;
            TBOX_TEST_ASSERT(op->glyph_count == 1 && op->has_clip && op->clip.width < op->rect.width);
        }
    }
    TBOX_TEST_ASSERT(backgrounds == 1 && glyphs == 1);
    tbox_context_close(ctx);
    return failures;
}

static int last_alignment(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const char *const values[] = {"start", "end", "left", "right", "center", "auto"};
    for (size_t direction = 0; direction < 2; direction++) {
        for (size_t plaintext = 0; plaintext < 2; plaintext++) {
            for (size_t v = 0; v < sizeof(values) / sizeof(values[0]); v++) {
                const char *html = "<div id=parent><p id=f>אב<br>abc</p></div>";
                char css[320];
                snprintf(css, sizeof(css), "#parent{text-align-last:%s}p{width:240px;font:20px/24px sans-serif;text-align:center;direction:%s;unicode-bidi:%s}",
                    values[v], direction ? "rtl" : "ltr", plaintext ? "plaintext" : "normal");
                tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
                TBOX_TEST_REQUIRE(ctx != NULL);
                tbox_display_list list;
                tbox_context_run_frame(ctx, 500, 300, &list);
                tbox_html_node *node = tbox_context_query(ctx, "#f", 2);
                const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
                TBOX_TEST_REQUIRE(box != NULL && box->text_run_count == 2);
                if (v < 2) TBOX_TEST_ASSERT(box->style->text_align_last == (v == 0 ? TBOX_STYLE_TEXT_ALIGN_LAST_START : TBOX_STYLE_TEXT_ALIGN_LAST_END));
                for (size_t r = 0; r < 2; r++) {
                    const tbox_layout_text_run *run = &box->text_runs[r];
                    bool rtl = plaintext ? r == 0 : direction != 0;
                    bool right = v == 0 ? rtl : v == 1 ? !rtl : v == 3;
                    double expected = box->content_box.x + (right ? box->content_box.width - run->rect.width : 0);
                    if (v >= 4) expected = box->content_box.x + (box->content_box.width - run->rect.width) / 2;
                    TBOX_TEST_ASSERT_MSG(fabs(run->rect.x - expected) < 1e-6, css);
                }
                tbox_context_close(ctx);
            }
        }
    }
    return failures;
}

int tbox_test_context_text_bidi_run(tbox_font_face_cache *fonts) {
    return mixed(fonts, false) + mixed(fonts, true) + paragraphs(fonts) + labels_and_masks(fonts) + plaintext_alignment(fonts) + clipped_selection(fonts) + last_alignment(fonts);
}
