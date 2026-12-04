#include "context/tbox_context_internal.h"
#include "test_support.h"
#include <stdio.h>

static void key(tbox_context *ctx, tbox_key code, bool shift) {
    tbox_context_dispatch_key(ctx, &(tbox_key_event){ .key = code, .pressed = true, .shift = shift });
}

static int editing(tbox_font_face_cache *fonts, const char *element, const char *cluster) {
    int failures = 0;
    char html[256], value[256];
    snprintf(html, sizeof(html), "<body>%s</body>", element);
    snprintf(value, sizeof(value), "A%sB", cluster);
    tbox_context *ctx = tbox_context_open(html, strlen(html), "", 0, fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_html_node *node = tbox_context_query(ctx, "#f", 2);
    TBOX_TEST_REQUIRE(node != NULL && tbox_context_control_focus(ctx, node));
    TBOX_TEST_REQUIRE(tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr(value)));
    tbox_text_field *field = tbox_context_text_field(ctx, node);
    TBOX_TEST_REQUIRE(field != NULL);
    size_t end = 1 + strlen(cluster);
    key(ctx, TBOX_KEY_LEFT, false);
    TBOX_TEST_ASSERT(field->cursor == end);
    key(ctx, TBOX_KEY_LEFT, false);
    TBOX_TEST_ASSERT(field->cursor == 1);
    key(ctx, TBOX_KEY_RIGHT, true);
    TBOX_TEST_ASSERT(field->anchor == 1 && field->cursor == end);
    if (!tbox_layout_is_password_input(node))
        TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_selected_text(ctx), cluster));
    key(ctx, TBOX_KEY_BACKSPACE, false);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_control_value(ctx, node), "AB"));
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr(value));
    key(ctx, TBOX_KEY_HOME, false);
    key(ctx, TBOX_KEY_RIGHT, false);
    key(ctx, TBOX_KEY_DELETE, false);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_control_value(ctx, node), "AB"));
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr(value));
    key(ctx, TBOX_KEY_LEFT, false);
    key(ctx, TBOX_KEY_BACKSPACE, false);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_control_value(ctx, node), "AB"));
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr(value));
    tbox_context_run_frame(ctx, 400, 300, &list);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
    TBOX_TEST_REQUIRE(box != NULL && box->style != NULL);
    const tbox_font_face *face = tbox_layout_style_face(fonts, box->style);
    TBOX_TEST_REQUIRE(face != NULL);
    /* Every pixel of the visual value hits a complete grapheme. */
    for (double x = box->content_box.x; x < box->content_box.x + box->content_box.width; x += 0.5) {
        size_t at = tbox_context_is_textarea(node) ?
            tbox_context_cursor_at_point(field, box, face, x, box->content_box.y + 1) :
            tbox_context_cursor_at_x(field, box, face, x);
        TBOX_TEST_ASSERT(at == 0 || at == 1 || at == end || at == end + 1);
    }
    if (tbox_layout_is_password_input(node)) {
        TBOX_TEST_REQUIRE(box->text_run_count == 1);
        TBOX_TEST_ASSERT(tbox_string_view_codepoint_count(box->text_runs[0].text) == 3);
        tbox_text_measurer mask;
        tbox_text_measurer_init_masked(&mask, face, 0, value, strlen(value), '*');
        TBOX_TEST_ASSERT(tbox_text_measurer_step_grapheme(&mask) == 1);
        TBOX_TEST_ASSERT(tbox_text_measurer_step_grapheme(&mask) == end);
        TBOX_TEST_ASSERT(tbox_text_measurer_step_grapheme(&mask) == end + 1);
        TBOX_TEST_ASSERT(mask.width == tbox_font_measure_text(face, tbox_string_view_make("***", 3)));
        tbox_text_measurer_finish(&mask);
    }
    /* Inserting before a combining mark moves past the newly joined cluster. */
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr("\xcc\x81" "B"));
    key(ctx, TBOX_KEY_HOME, false);
    TBOX_TEST_ASSERT(tbox_context_dispatch_text(ctx, tbox_string_view_make("a", 1)));
    TBOX_TEST_ASSERT(field->cursor == 3 && field->anchor == 3);
    key(ctx, TBOX_KEY_BACKSPACE, false);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(tbox_context_control_value(ctx, node), "B"));
    /* Deleting a separator joins two regional indicators into a flag. */
    tbox_context_control_set_value(ctx, node, tbox_string_view_from_cstr("\xf0\x9f\x87\xa7" "x" "\xf0\x9f\x87\xb7"));
    key(ctx, TBOX_KEY_HOME, false);
    key(ctx, TBOX_KEY_RIGHT, false);
    key(ctx, TBOX_KEY_RIGHT, false);
    key(ctx, TBOX_KEY_BACKSPACE, false);
    TBOX_TEST_ASSERT(field->length == 8 && field->cursor == 8 && field->anchor == 8);
    key(ctx, TBOX_KEY_LEFT, false);
    TBOX_TEST_ASSERT(field->cursor == 0);
    tbox_context_close(ctx);
    return failures;
}

static int wrapping(tbox_font_face_cache *fonts, const char *cluster, const char *rule) {
    int failures = 0;
    char html[512], css[256];
    snprintf(html, sizeof(html), "<body><p id='p'>%s%s%s</p><textarea id='f'></textarea></body>", cluster, cluster, cluster);
    snprintf(css, sizeof(css), "p{width:1px;font-size:16px;line-height:20px;%s}textarea{width:1px;height:200px;padding:0}", rule);
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    const tbox_html_node *node = tbox_context_query(ctx, "#p", 2);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, node);
    TBOX_TEST_REQUIRE(box != NULL);
    TBOX_TEST_ASSERT_MSG(box->content_box.height == 60, cluster);
    TBOX_TEST_ASSERT_MSG(box->text_run_count == 3, cluster);
    for (size_t r = 0; r < box->text_run_count; r++)
        TBOX_TEST_ASSERT_MSG(tbox_string_view_equal_cstr(box->text_runs[r].text, cluster), rule);
    tbox_html_node *field_node = tbox_context_query(ctx, "#f", 2);
    snprintf(html, sizeof(html), "%s%s%s", cluster, cluster, cluster);
    tbox_context_control_set_value(ctx, field_node, tbox_string_view_from_cstr(html));
    tbox_context_run_frame(ctx, 400, 300, &list);
    tbox_text_field *field = tbox_context_text_field(ctx, field_node);
    TBOX_TEST_REQUIRE(field != NULL);
    TBOX_TEST_ASSERT_MSG(field->line_count == 3, cluster);
    for (size_t i = 0; i < field->line_count; i++) {
        TBOX_TEST_ASSERT(field->lines[i].end - field->lines[i].start == strlen(cluster));
        TBOX_TEST_ASSERT(tbox_grapheme_is_boundary(field->value, field->length, field->lines[i].start));
        TBOX_TEST_ASSERT(tbox_grapheme_is_boundary(field->value, field->length, field->lines[i].end));
    }
    tbox_context_close(ctx);
    return failures;
}

static int ellipsis(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const char *const variants[] = {
        "<body><p id='p'>a\xcc\x81\xcc\xa7" "a\xcc\x81\xcc\xa7" "a\xcc\x81\xcc\xa7" "a\xcc\x81\xcc\xa7" "a\xcc\x81\xcc\xa7</p></body>",
        "<body><p id='p'>a<i>\xcc\x81\xcc\xa7</i>a<i>\xcc\x81\xcc\xa7</i>a<i>\xcc\x81\xcc\xa7</i>a<i>\xcc\x81\xcc\xa7</i>a<i>\xcc\x81\xcc\xa7</i></p></body>"
    };
    for (size_t variant = 0; variant < sizeof(variants) / sizeof(variants[0]); variant++) {
      const char *html = variants[variant];
      for (int width = 10; width < 100; width += 3) {
        char css[256];
        snprintf(css, sizeof(css), "p{font-size:24px;width:%dpx;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}i{font-style:normal;color:red}", width);
        tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
        TBOX_TEST_REQUIRE(ctx != NULL);
        tbox_display_list list;
        tbox_context_run_frame(ctx, 400, 300, &list);
        const tbox_layout_box *box = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#p", 2));
        TBOX_TEST_REQUIRE(box != NULL);
        size_t kept = 0;
        for (size_t r = 0; r < box->text_run_count; r++) {
            tbox_string_view text = box->text_runs[r].text;
            if (text.size > 0 && !tbox_string_view_equal_cstr(text, "\xe2\x80\xa6") && !tbox_string_view_equal_cstr(text, "...")) kept += text.size;
        }
        TBOX_TEST_ASSERT_MSG(kept % 5 == 0, html);
        tbox_context_close(ctx);
      }
    }
    return failures;
}

static int cross_styles(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const struct { const char *markup, *text; } cases[] = {
        { "<span>e</span><i>\xcc\x81X</i>", "e\xcc\x81X" },
        { "<span>a</span><i>\xcc\x81</i><em>\xcc\xa7X</em>", "a\xcc\x81\xcc\xa7X" },
        { "<span>\xf0\x9f\x87\xa7</span><i>\xf0\x9f\x87\xb7\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7</i>", "\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7" },
        { "<span>\xf0\x9f\x91\xa8\xe2\x80\x8d</span><i>\xf0\x9f\x91\xa9\xe2\x80\x8d</i><em>\xf0\x9f\x91\xa7X</em>", "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7X" },
        { "<span>\xe1\x84\x80</span><i>\xe1\x85\xa1\xe1\x86\xa8X</i>", "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8X" },
        { "<span>\xe0\xa4\x95\xe0\xa5\x8d</span><i>\xe0\xa4\xb7X</i>", "\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7X" },
        { "<span>e</span><input style='position:absolute'><i>\xcc\x81X</i>", "e\xcc\x81X" },
        { "<span>e</span><b></b><i>\xcc\x81X</i>", "e\xcc\x81X" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        for (int mode = 0; mode < 2; mode++) {
            char html[512], css[512];
            snprintf(html, sizeof(html), "<body><p id='p'>%s</p></body>", cases[i].markup);
            snprintf(css, sizeof(css), "p{width:1px;font:16px Arial;line-height:20px;margin:0;%s}i,em{font-style:normal}span{color:red}i{color:blue}b{padding-left:1px}", mode == 0 ? "word-break:break-all" : "overflow-wrap:anywhere");
            tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
            TBOX_TEST_REQUIRE(ctx != NULL);
            tbox_display_list list;
            tbox_context_run_frame(ctx, 400, 300, &list);
            const tbox_layout_box *box = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#p", 2));
            TBOX_TEST_REQUIRE(box != NULL);
            size_t length = strlen(cases[i].text), at = 0, cluster = 0;
            size_t end = tbox_grapheme_next(cases[i].text, length, 0);
            TBOX_TEST_ASSERT_MSG(box->content_box.height == 20 * (double)tbox_grapheme_count(cases[i].text, length), cases[i].markup);
            for (size_t r = 0; r < box->text_run_count; r++) {
                const tbox_layout_text_run *run = &box->text_runs[r];
                if (run->text.size == 0) continue;
                TBOX_TEST_ASSERT_MSG(run->line_y == box->content_box.y + 20 * (double)cluster, cases[i].markup);
                TBOX_TEST_REQUIRE(at + run->text.size <= length);
                TBOX_TEST_ASSERT(memcmp(cases[i].text + at, run->text.data, run->text.size) == 0);
                at += run->text.size;
                TBOX_TEST_ASSERT_MSG(at <= end, cases[i].markup);
                if (at == end) {
                    cluster++;
                    end = tbox_grapheme_next(cases[i].text, length, at);
                }
            }
            TBOX_TEST_ASSERT(at == length);
            tbox_context_close(ctx);
        }
    }
    /* The initial pseudo element also consumes the cross-style grapheme. */
    const char *html = "<body><p id='p'><span>e</span><i>\xcc\x81X</i></p></body>";
    const char *css = "p::first-letter{font-size:40px;color:red}i{font-style:normal}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_display_list list;
    tbox_context_run_frame(ctx, 400, 300, &list);
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#p", 2));
    TBOX_TEST_REQUIRE(box != NULL && box->first_child != NULL && box->first_child->text_run_count == 1);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(box->first_child->text_runs[0].text, "e\xcc\x81"));
    TBOX_TEST_REQUIRE(box->text_run_count == 1);
    TBOX_TEST_ASSERT(tbox_string_view_equal_cstr(box->text_runs[0].text, "X"));
    tbox_context_close(ctx);
    /* A flag spanning styles contributes both halves to min-content. */
    html = "<body><p id='p'><span>\xf0\x9f\x87\xa7</span><i>\xf0\x9f\x87\xb7\xf0\x9f\x87\xa7</i></p></body>";
    css = "p{width:min-content;font-size:16px;line-height:20px;word-break:break-all}span{color:red}i{font-style:normal}";
    ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    tbox_context_run_frame(ctx, 400, 300, &list);
    box = tbox_context_find_box(ctx->root, tbox_context_query(ctx, "#p", 2));
    TBOX_TEST_REQUIRE(box != NULL && box->text_run_count >= 3);
    TBOX_TEST_ASSERT(box->content_box.height == 40);
    TBOX_TEST_ASSERT(box->content_box.width == box->text_runs[0].rect.width + box->text_runs[1].rect.width);
    tbox_context_close(ctx);
    return failures;
}

int tbox_test_context_graphemes_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    static const char *const clusters[] = {
        "e\xcc\x81", "a\xcc\x81\xcc\xa7", "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8",
        "\xf0\x9f\x91\x8d\xf0\x9f\x8f\xbd", "\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7",
        "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7",
        "1\xef\xb8\x8f\xe2\x83\xa3", "\xe0\xa4\x95\xe0\xa5\x8d\xe0\xa4\xb7"
    };
    static const char *const elements[] = { "<input id='f'>", "<input id='f' type='password'>", "<textarea id='f'></textarea>" };
    for (size_t i = 0; i < sizeof(clusters) / sizeof(clusters[0]); i++) {
        for (size_t e = 0; e < sizeof(elements) / sizeof(elements[0]); e++) failures += editing(fonts, elements[e], clusters[i]);
        failures += wrapping(fonts, clusters[i], "word-break:break-all");
        failures += wrapping(fonts, clusters[i], "overflow-wrap:anywhere");
    }
    failures += ellipsis(fonts);
    failures += cross_styles(fonts);
    return failures;
}
