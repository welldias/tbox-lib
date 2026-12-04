#ifndef TBOX_FONT_BIDI_H
#define TBOX_FONT_BIDI_H

#include "tbox_font_measure.h"
#include "base/tbox_bidi.h"

/* Private, caller-arena text maps. Offsets are bytes of the original
 * logical UTF-8; the text and face are borrowed. */
typedef struct tbox_text_bidi_paragraph {
    tbox_string_view text;
    const uint32_t *codepoints;
    const size_t *offsets;
    const uint8_t *levels;
    size_t count;
    uint8_t base;
} tbox_text_bidi_paragraph;

typedef struct tbox_text_bidi_run {
    size_t start, end;
    double x, width;
    uint8_t level;
    const tbox_glyph *glyphs;
    size_t glyph_count;
} tbox_text_bidi_run;

typedef struct tbox_text_bidi_piece {
    size_t start, end;
    double left, right;
    bool rtl, start_boundary, end_boundary;
} tbox_text_bidi_piece;

typedef struct tbox_text_bidi_line {
    tbox_string_view text;
    const tbox_text_bidi_run *runs; /* visual order, glyphs relative to run.x */
    size_t run_count;
    const tbox_text_bidi_piece *pieces; /* visual grapheme fragments */
    size_t piece_count;
    double width;
    uint8_t base;
} tbox_text_bidi_line;

typedef struct tbox_text_interval { double left, right; } tbox_text_interval;

bool tbox_text_bidi_resolve(tbox_arena *arena, tbox_string_view text, uint8_t base, bool override, tbox_text_bidi_paragraph *out);
bool tbox_text_bidi_make_line(tbox_arena *arena, const tbox_text_bidi_paragraph *paragraph, size_t start, size_t end, const tbox_font_face *face, double letter_spacing, tbox_text_bidi_line *out);
double tbox_text_bidi_caret(const tbox_text_bidi_line *line, size_t offset, bool trailing);
size_t tbox_text_bidi_hit(const tbox_text_bidi_line *line, double x, bool *trailing);
size_t tbox_text_bidi_move(const tbox_text_bidi_line *line, size_t offset, bool trailing, bool right, bool *out_trailing);
size_t tbox_text_bidi_selection(const tbox_text_bidi_line *line, size_t start, size_t end, tbox_text_interval *out, size_t capacity);
bool tbox_text_bidi_flatten(tbox_arena *arena, const tbox_text_bidi_line *line, const tbox_glyph **glyphs, size_t *count);

#endif
