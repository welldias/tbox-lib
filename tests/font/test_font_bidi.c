#include "font/tbox_font_bidi.h"
#include "font/tbox_font_face_internal.h"
#include "base/tbox_grapheme.h"
#include "base/tbox_string.h"
#include "test_support.h"
#include <math.h>

int tbox_test_font_bidi_run(const tbox_font_face *face) {
    int failures = 0;
    static const struct {
        const char *text;
        uint8_t base;
        bool override;
        size_t count, starts[8];
    } cases[] = {
        { "abc", 0, false, 3, { 0, 1, 2 } },
        { "abc", 1, false, 3, { 0, 1, 2 } },
        { "abc", 1, true, 3, { 2, 1, 0 } },
        { "\xd7\x90\xd7\x91", 0, false, 2, { 2, 0 } },
        { "\xd7\x90\xd7\x91", 1, false, 2, { 2, 0 } },
        { "ab \xd7\x90\xd7\x91 cd", 0, false, 8, { 0, 1, 2, 5, 3, 7, 8, 9 } },
        { "e\xcc\x81x", 0, false, 2, { 0, 3 } },
        { "office", 0, false, 6, { 0, 1, 2, 3, 4, 5 } },
        { "\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7x", 0, false, 2, { 0, 8 } },
        { "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9x", 0, false, 2, { 0, 11 } },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        tbox_arena arena = tbox_arena_create(0);
        tbox_text_bidi_paragraph paragraph;
        tbox_text_bidi_line line;
        tbox_string_view text = tbox_string_view_from_cstr(cases[i].text);
        TBOX_TEST_REQUIRE(tbox_text_bidi_resolve(&arena, text, cases[i].base, cases[i].override, &paragraph));
        TBOX_TEST_REQUIRE(tbox_text_bidi_make_line(&arena, &paragraph, 0, text.size, face, 0, &line));
        TBOX_TEST_ASSERT_MSG(line.piece_count == cases[i].count, cases[i].text);
        for (size_t p = 0; p < line.piece_count && p < cases[i].count; p++) {
            const tbox_text_bidi_piece *piece = &line.pieces[p];
            TBOX_TEST_ASSERT_MSG(piece->start == cases[i].starts[p], cases[i].text);
            TBOX_TEST_ASSERT(tbox_grapheme_is_boundary(text.data, text.size, piece->start));
            TBOX_TEST_ASSERT(tbox_grapheme_is_boundary(text.data, text.size, piece->end));
            if (piece->right > piece->left + 1e-6) {
                for (int edge = 0; edge < 2; edge++) {
                    bool trailing;
                    double x = piece->left + (piece->right - piece->left) * (edge == 0 ? 0.2 : 0.8);
                    size_t offset = tbox_text_bidi_hit(&line, x, &trailing);
                    TBOX_TEST_ASSERT(offset == piece->start || offset == piece->end);
                    TBOX_TEST_ASSERT(fabs(tbox_text_bidi_caret(&line, offset, trailing) - (edge == 0 ? piece->left : piece->right)) < 1e-6);
                }
            }
        }
        const tbox_glyph *glyphs;
        size_t glyph_count;
        TBOX_TEST_ASSERT(tbox_text_bidi_flatten(&arena, &line, &glyphs, &glyph_count));
        for (size_t g = 0; g < glyph_count; g++) TBOX_TEST_ASSERT(glyphs[g].cluster < text.size);
        if (i == 5) {
            tbox_text_interval intervals[8];
            TBOX_TEST_ASSERT(tbox_text_bidi_selection(&line, 1, 5, NULL, 0) == 2);
            TBOX_TEST_ASSERT(tbox_text_bidi_selection(&line, 1, 5, intervals, 8) == 2);
            TBOX_TEST_ASSERT(intervals[0].left == line.pieces[1].left && intervals[0].right == line.pieces[2].right);
            TBOX_TEST_ASSERT(intervals[1].left == line.pieces[4].left && intervals[1].right == line.pieces[4].right);
            double before = tbox_text_bidi_caret(&line, 3, true);
            double after = tbox_text_bidi_caret(&line, 3, false);
            TBOX_TEST_ASSERT(fabs(before - after) > 1);
        }
        if (i == 4) {
            bool trailing = false;
            size_t offset = 4;
            TBOX_TEST_ASSERT(tbox_text_bidi_caret(&line, offset, trailing) == 0);
            offset = tbox_text_bidi_move(&line, offset, trailing, true, &trailing);
            TBOX_TEST_ASSERT(offset == 2);
            offset = tbox_text_bidi_move(&line, offset, trailing, true, &trailing);
            TBOX_TEST_ASSERT(offset == 0 && fabs(tbox_text_bidi_caret(&line, offset, trailing) - line.width) < 1e-6);
            offset = tbox_text_bidi_move(&line, offset, trailing, false, &trailing);
            TBOX_TEST_ASSERT(offset == 2);
            offset = tbox_text_bidi_move(&line, offset, trailing, false, &trailing);
            TBOX_TEST_ASSERT(offset == 4);
        }
        tbox_arena_destroy(&arena);
    }
    tbox_arena arena = tbox_arena_create(0);
    tbox_text_bidi_paragraph paragraph;
    tbox_text_bidi_line line;
    /* The digits inherit Arabic context from before their soft line. */
    TBOX_TEST_ASSERT(tbox_text_bidi_resolve(&arena, tbox_string_view_from_cstr("\xd8\xa7 12"), 0, false, &paragraph));
    TBOX_TEST_ASSERT(tbox_text_bidi_make_line(&arena, &paragraph, 3, 5, face, 0, &line));
    TBOX_TEST_ASSERT(line.run_count == 1 && line.runs[0].level == 2 && line.text.size == 2);
    TBOX_TEST_ASSERT(!tbox_text_bidi_make_line(&arena, &paragraph, 1, 5, face, 0, &line));
    TBOX_TEST_ASSERT(tbox_text_bidi_resolve(&arena, tbox_string_view_make("(", 1), 1, false, &paragraph));
    TBOX_TEST_ASSERT(tbox_text_bidi_make_line(&arena, &paragraph, 0, 1, face, 1.25, &line));
    TBOX_TEST_ASSERT(line.run_count == 1 && line.runs[0].glyph_count == 1 && line.runs[0].glyphs[0].id == FT_Get_Char_Index(face->ft_face, ')'));
    tbox_text_measurer measured;
    tbox_text_measurer_init_direction(&measured, face, 1.25, "(", 1, TBOX_FONT_DIRECTION_RTL);
    TBOX_TEST_ASSERT(tbox_text_measurer_total(&measured) == line.width);
    tbox_text_measurer_finish(&measured);
    TBOX_TEST_ASSERT(tbox_text_bidi_resolve(&arena, tbox_string_view_make(NULL, 0), 1, true, &paragraph));
    TBOX_TEST_ASSERT(tbox_text_bidi_make_line(&arena, &paragraph, 0, 0, face, 0, &line));
    TBOX_TEST_ASSERT(line.width == 0 && line.run_count == 0 && tbox_text_bidi_hit(&line, 10, NULL) == 0);
    tbox_arena_destroy(&arena);
    return failures;
}
