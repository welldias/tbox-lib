#ifndef TBOX_LAYOUT_INTERNAL_H
#define TBOX_LAYOUT_INTERNAL_H

#include "base/tbox_arena.h"
#include "base/tbox_grapheme.h"
#include "base/tbox_string.h"
#include "base/tbox_vector.h"
#include "font/tbox_font_measure.h"
#include "html_parser/tbox_html_entities.h"
#include "layout/tbox_layout_bidi.h"
#include "layout/tbox_layout_unsupported.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <tbox/image.h>
#include <tbox/layout.h>

void tbox_layout_scroll_extents(tbox_layout_box *box);
bool tbox_layout_scroll_captures(const tbox_layout_box *root, const tbox_layout_box *box);
void tbox_layout_quirks_fill(tbox_layout_box *root, tbox_rect viewport);
void tbox_layout_translate_box(tbox_layout_box *box, double dx, double dy);
void tbox_layout_scroll_content(tbox_layout_box *box, double dx, double dy);

typedef struct tbox_layout_containing_block {
    double x;
    double y;
    double width;
    double height;
    bool height_definite;
} tbox_layout_containing_block;

/* The floats of one block formatting context (tbox_layout_float.c). */
typedef struct tbox_layout_floats tbox_layout_floats;

/* What a box hands down to its descendants besides its content box: the
 * containing blocks of absolute/fixed descendants and the floats of the
 * block formatting context they lay out in (NULL until the root creates
 * one; a box that establishes a new context replaces it). */
/* The words of one text box, collected before its layout (a table cell's
 * intrinsic measurement) and handed to its tbox_layout_build_text_runs so
 * they are not collected and measured again. Only text words: nothing
 * that depends on the width the box gets (inline-blocks, floats, images).
 * `node` NULL means nothing kept. */
typedef struct tbox_layout_premeasured {
    const tbox_html_node *node;
    const tbox_style *style; /* the style they were collected with */
    tbox_vector words;       /* tbox_layout_word, in the caller's scratch */
} tbox_layout_premeasured;

typedef struct tbox_layout_cell_measure {
    const tbox_html_node *node;
    double content_height; /* intrinsic flow height, before CSS cell minimum */
} tbox_layout_cell_measure;

typedef struct tbox_layout_positioned_context {
    tbox_rect nearest_ancestor;
    tbox_rect viewport;
    tbox_layout_floats *floats;
    /* Words already collected for one text box below (NULL for none);
     * only that box uses them, see tbox_layout_premeasured. */
    const tbox_layout_premeasured *premeasured;
    double quirks_height;
    bool quirks_height_definite;
    tbox_layout_cell_measure *cell_measure; /* synchronous result for node only */
} tbox_layout_positioned_context;

tbox_layout_containing_block tbox_layout_quirks_height_basis(const tbox_html_node *node, const tbox_style *style,
    tbox_layout_containing_block container, tbox_layout_positioned_context context);
void tbox_layout_quirks_height_context(const tbox_html_node *node, const tbox_style *style,
    double height, bool definite, tbox_layout_positioned_context *context);
bool tbox_layout_quirks_empty_table(const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles);

double tbox_layout_svg_auto_width(const tbox_html_node *node, const tbox_style *style, double vertical_edges);
double tbox_layout_svg_height(const tbox_html_node *node, const tbox_style *style, tbox_layout_containing_block container, double width, double vertical_edges);

typedef struct tbox_layout_forced_size {
    bool has_width, has_height;
    double width, height;
} tbox_layout_forced_size;

/* One word from the flat, document-order (word, face) sequence a
 * text-bearing box's direct children contribute (see
 * tbox_layout_collect_words) -- `width`/`space_width` are pre-measured
 * (via tbox_font_measure_text, against `face`) so the greedy wrap pass
 * below never re-measures the same word twice. */

#define TBOX_LAYOUT_BIDI_MARKS 6

typedef struct tbox_layout_word {
    tbox_string_view text;
    const unsigned char *grapheme_boundaries; /* text.size + 1; NULL = local UAX #29 */
    const tbox_font_face *face;
    /* the SAME tbox_style that already decided `face` above (and
     * ultimately becomes tbox_layout_text_run.style once this word is
     * merged into a run, see tbox_layout_build_line_runs below) -- populated
     * at the exact same call sites that already populate `face`, no new
     * "which style" decision. Never NULL: every pusher of a
     * tbox_layout_word (tbox_layout_push_words, tbox_layout_push_hard_break)
     * requires a non-NULL style, same as `face` already effectively required
     * a non-NULL cache lookup to have produced a word at all. */
    const tbox_style *style;
    double width;         /* tbox_font_measure_text(face, text), OR (image word) the resolved CSS/attribute content width */
    double space_width;   /* tbox_font_measure_text(face, " ") -- the gap this word's face would render before it */
    bool no_space_before; /* continuation of an overflow-wrap split word */

    /* An <img> word instead of a text word -- see tbox_layout_push_image_word.
     * NULL for every ordinary word (text or hard-break). `face`/`style`
     * above are still populated for an image word (the surrounding text
     * context's own face/style, purely for `space_width` measurement and
     * run-merge-boundary comparisons -- see tbox_layout_build_line_runs),
     * but `image`/`image_height` are what Layout/Render actually use to
     * size and paint it: `image` is the DECODED image (intrinsic pixel
     * dimensions + pixel data, owned by the tbox_image_cache), `width`
     * above and `image_height` are the RESOLVED CSS content box size for
     * this particular <img> (may differ from `image`'s own intrinsic
     * dimensions -- e.g. an explicit `style="width:600px;height:500px"` on
     * a smaller source image -- Output Display scales when painting, see
     * tbox_raster_image). */
    const tbox_image *image;
    double image_height;
    bool inline_html_image; /* native img, for quirks cell min-content only */

    /* true for an entry pushed by tbox_layout_push_hard_break --
     * a forced line break (<br>, or the boundary between two physical
     * lines inside <pre>), not a real word. `text`/`width`/`space_width`
     * are all zeroed for such an entry (see tbox_layout_push_hard_break);
     * `face` is still populated, kept only as a line-height fallback for a
     * blank line between two consecutive hard breaks (see
     * tbox_layout_break_lines). Every function that pushes a REAL word
     * (tbox_layout_push_words, tbox_layout_collect_preformatted_words) sets
     * this explicitly to false -- never left to tbox_vector's zero-init,
     * per docs/dev/historico.md's "v11" section. */
    bool hard_break;

    /* an `inline-block` placed as one unbreakable word. `atomic`
     * is its box, already built at the origin and moved onto its line by
     * tbox_layout_build_line_runs; `width`/`image_height` are its margin
     * box size and `atomic_ascent` its baseline, measured from the margin
     * box top. NULL for every other word. */
    struct tbox_layout_box *atomic;
    bool positioned; /* zero-size anchor; atomic is temporary, never painted */
    double atomic_ascent;
    const tbox_html_node *atomic_node; /* the inline-block element, for a rebuild in place */
    double atomic_containing_width;    /* the width it was built against */
    /* min-content width when it differs from `width` (an
     * inline-block measured for intrinsic sizing); see
     * tbox_layout_measure_words. */
    bool has_min_width;
    double min_width;
    /* The word ended at a soft hyphen (U+00AD) and continues in the next
     * word: when a line breaks right after it, a hyphen is shown. */
    bool soft_hyphen_after;
    /* Glued to the previous word (no_space_before) yet a line may break
     * before it: a piece after a soft hyphen, a hyphen or a slash. Lets
     * min-content split there too. */
    bool break_before;
    bool explicit_break_before; /* a wbr opportunity; no inserted character */
    bool empty_inline; /* no text, but horizontal edges keep a fragment */
    bool empty_inline_zero_height; /* quirks/limited-quirks without inline padding/border */
    /* A float met inside the inline content: its box, already built,
     * placed by tbox_layout_break_lines when the line reaches it. Takes
     * no room on the line (width 0). NULL for every other word. */
    struct tbox_layout_box *floating;
    /* The bidi formatting characters `unicode-bidi` puts around inline
     * elements (docs/09-texto-e-fontes.md, "Texto bidirecional"):
     * bidi_open before this word, outermost first, and bidi_close after
     * it, innermost first. See tbox_layout_mark_bidi. */
    uint32_t bidi_open[TBOX_LAYOUT_BIDI_MARKS];
    uint32_t bidi_close[TBOX_LAYOUT_BIDI_MARKS];
    uint8_t bidi_open_count, bidi_close_count;
    const tbox_style *initial_style; /* enclosing explicit initial-letter element */
    const tbox_html_node *initial_node;
} tbox_layout_word;

/* The resolved bidi levels of one word (tbox_layout_resolve_bidi). */
typedef struct tbox_layout_word_bidi {
    const uint8_t *levels;   /* one per byte of `text`; NULL when every byte has `level` */
    uint8_t level;           /* of the whole word (an image or inline-block: of its U+FFFC) */
    uint8_t gap_level;       /* of the space before it */
    uint8_t paragraph_level;
    uint8_t inline_base; /* plaintext neutral paragraphs inherit alignment */
} tbox_layout_word_bidi;

/* A half-open range [start, end) into a tbox_layout_word array, one greedy
 * line's worth of words, plus that line's own height (max line-height among
 * the faces actually used by words in this range -- see docs/dev/historico.md;
 * degenerates to "the one face's line-height" when every word on the line
 * shares a face, the common v2 case). */

typedef struct tbox_layout_line {
    size_t start, end;
    double height;
    /* the max tbox_font_face_ascent among the faces used by words
     * in [start, end) -- same "max across the line" loop that already
     * computes `height` above (tbox_font_face_line_height), just with
     * tbox_font_face_ascent instead; see tbox_layout_break_lines's three
     * line-closing points. Used by tbox_layout_build_line_runs to align
     * every run's own baseline with this line's dominant one instead of
     * `line_y` (the line's TOP) directly -- see docs/dev/historico.md's "v13 --
     * Layout Tree" section for why this is needed now (the first time this
     * project has more than one font size on the same line). */
    double ascent;
    /* Room left by floats: the line starts `left` px into the text area,
     * has `width` px for its words and sits `y_offset` px below the end of
     * the previous line (moved down past floats it did not fit beside).
     * 0, the whole width and 0 without floats. */
    double left, width, y_offset;
    double hang_left, hang_right; /* advances painted outside the measured line */
} tbox_layout_line;

/* Where tbox_layout_break_lines lays lines out when floats are around:
 * the text area (`x`, `width`) from the first line's top `y`, each line
 * taken as `line_height` tall while it is filled. Floats among the words
 * are placed in `float_x`/`float_width` (their containing block). */
typedef struct tbox_layout_line_space {
    tbox_layout_floats *floats;
    double x, width, y, line_height;
    double float_x, float_width;
    tbox_image_cache *images;
    tbox_arena *arena;
} tbox_layout_line_space;

typedef struct tbox_layout_inline_state {
    bool has_content;    /* a word was pushed since the start or the last hard break */
    bool trailing_space; /* the source text since that word ended in whitespace */
    double space_width; /* first collapsed space keeps its source style */
    bool explicit_break;
} tbox_layout_inline_state;

typedef struct tbox_layout_intrinsic {
    double min, max;
} tbox_layout_intrinsic;

typedef struct tbox_layout_margin_strut {
    double positive, negative;
} tbox_layout_margin_strut;

typedef struct tbox_layout_margin_result {
    tbox_layout_margin_strut before, after;
    bool allow_before, allow_after, through;
    bool clearance, minimum;
} tbox_layout_margin_result;

typedef struct tbox_layout_inline_split {
    tbox_html_node *root;
    tbox_style_table styles;
    tbox_vector nodes; /* private copy/source pairs, frame arena */
} tbox_layout_inline_split;

bool tbox_layout_split_inline_blocks(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_layout_inline_split *out);
bool tbox_layout_has_inline_blocks(const tbox_html_node *node, const tbox_style_table *styles);
void tbox_layout_restore_inline_nodes(tbox_layout_box *box, const tbox_layout_inline_split *split);

typedef struct tbox_layout_table_fixup {
    tbox_html_node *root;
    tbox_style_table styles;
    tbox_vector copies;
    size_t *identity_slots;
    size_t identity_mask;
} tbox_layout_table_fixup;

bool tbox_layout_fixup_tables(tbox_arena *arena, const tbox_html_node *root, const tbox_style_table *styles, tbox_layout_table_fixup *out);
void tbox_layout_restore_table_nodes(tbox_layout_box *box, const tbox_layout_table_fixup *fixup);

tbox_layout_margin_strut tbox_layout_margin_make(double value);
tbox_layout_margin_strut tbox_layout_margin_join(tbox_layout_margin_strut a, tbox_layout_margin_strut b);
double tbox_layout_margin_value(tbox_layout_margin_strut value);

typedef struct tbox_layout_classification {
    bool text, image, table, table_row, flex, grid;
} tbox_layout_classification;

typedef struct tbox_layout_replaced_image {
    const tbox_image *image;
    tbox_string_view fallback_text;
    const tbox_font_face *fallback_face;
} tbox_layout_replaced_image;

tbox_layout_replaced_image tbox_layout_image_prepare(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_image_cache *images);
tbox_string_view tbox_layout_image_url(tbox_arena *arena, const tbox_html_node *node);
double tbox_layout_ruby_intrinsic_width(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts);
double tbox_layout_build_ruby_runs(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, double x, double y, tbox_layout_box *box);
double tbox_layout_image_auto_width(const tbox_layout_replaced_image *content, const tbox_style *style, tbox_layout_containing_block container, double vertical_edges);
double tbox_layout_image_height(const tbox_layout_replaced_image *content, const tbox_style *style, tbox_layout_containing_block container, double content_width, double vertical_edges);
void tbox_layout_image_append_run(tbox_arena *arena, const tbox_layout_replaced_image *content, const tbox_style *style, tbox_layout_box *box);

double tbox_layout_textarea_auto_width(const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, double fallback_width);
double tbox_layout_textarea_height(const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_layout_containing_block container, double vertical_edges, double text_height);

tbox_layout_classification tbox_layout_classify(const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles, const double *row_column_widths, size_t row_column_count);

#define TBOX_LAYOUT_FLEX_INFINITE 1e300

extern const tbox_style tbox_layout_default_style;

double tbox_layout_inline_edge(const tbox_layout_word *word, bool left, bool element_end, double width);
/* Element ends and fragment edges ignore floating words. */
bool tbox_layout_inline_first(const tbox_layout_word *words, size_t index);
bool tbox_layout_inline_last(const tbox_layout_word *words, size_t count, size_t index);
void tbox_layout_inline_edges(const tbox_layout_word *words, size_t count, size_t index, size_t start, size_t end, double width, double edges[2]);
void tbox_layout_break_lines(const tbox_layout_word *words, size_t word_count, double available_width, double first_line_indent, bool no_wrap, bool indent_each_line, const tbox_style *block_style, const tbox_font_face *block_face, bool include_strut, const tbox_layout_line_space *space, tbox_vector *lines);

/* Floats (tbox_layout_float.c). */
tbox_layout_floats *tbox_layout_floats_create(tbox_arena *arena);
bool tbox_layout_floats_empty(const tbox_layout_floats *floats);
double tbox_layout_floats_clear_y(const tbox_layout_floats *floats, tbox_style_clear clear);
double tbox_layout_floats_bottom(const tbox_layout_floats *floats);
void tbox_layout_floats_band(const tbox_layout_floats *floats, double y0, double y1, double x0, double x1, bool shapes, double *out_left, double *out_right);
double tbox_layout_floats_next_y(const tbox_layout_floats *floats, double y0, double y1, double x0, double x1, bool shapes);
void tbox_layout_floats_position(const tbox_layout_floats *floats, const tbox_style *style, double width, double height, double cb_x, double cb_width, double y_min, double *out_x, double *out_y);
void tbox_layout_floats_add(tbox_layout_floats *floats, const struct tbox_layout_box *box, tbox_image_cache *images, double cb_width, tbox_arena *arena);
void tbox_layout_floats_place(tbox_layout_floats *floats, struct tbox_layout_box *box, double cb_x, double cb_width, double y_min, tbox_image_cache *images, tbox_arena *arena);
struct tbox_layout_box *tbox_layout_build_float_box(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double y, tbox_layout_positioned_context context);
bool tbox_layout_is_float(const tbox_html_node *node, const tbox_style *style);
bool tbox_layout_establishes_bfc(const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles);
tbox_layout_box *tbox_layout_build_anonymous_box(tbox_arena *arena, const tbox_html_node *run_start, const tbox_html_node *run_end, const tbox_style *container_style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double cursor_y, double available_width, const tbox_layout_positioned_context *context, const tbox_html_node *marker_node);
/* `<input type=checkbox>`, checked or not. */
bool tbox_layout_is_checkbox(const tbox_html_node *node);
/* `<input type=color>`. */
bool tbox_layout_is_color_input(const tbox_html_node *node);
void tbox_layout_build_checkbox_checkmark(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_layout_box *box);
double tbox_layout_build_children(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block children_container, double start_y, tbox_layout_box *parent_box, tbox_layout_positioned_context positioned_context, const tbox_style *container_style, tbox_layout_margin_result *margins);
tbox_layout_box *tbox_layout_build_element(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const double *row_column_widths, size_t row_column_count);
tbox_layout_box *tbox_layout_build_element_sized(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const double *row_column_widths, size_t row_column_count, const tbox_layout_forced_size *forced);
tbox_layout_box *tbox_layout_build_element_margins(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const double *row_column_widths, size_t row_column_count, const tbox_layout_forced_size *forced, tbox_layout_margin_result *out);
bool tbox_layout_is_multicol(const tbox_style *style);
double tbox_layout_build_multicol(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, tbox_layout_box *box, tbox_layout_positioned_context context);
double tbox_layout_build_flex(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double content_y, double content_width, double content_height, bool height_definite, double min_height, double max_height, tbox_layout_box *box, tbox_layout_positioned_context context);
double tbox_layout_build_grid(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double content_y, double content_width, double content_height, bool height_definite, double min_height, double max_height, tbox_layout_box *box, tbox_layout_positioned_context context);
/* The runs of one line, appended to `runs`; their glyphs and texts are kept
 * in `arena`, the work in between (shaping, each run's glyphs while it
 * grows) goes in `scratch`. */
double tbox_layout_build_line_runs(tbox_arena *arena, tbox_arena *scratch, const tbox_layout_word *words, const tbox_layout_word_bidi *bidi, const tbox_layout_line *line, double line_y, double content_x, double available_width, size_t word_count, const tbox_font_face *block_face, double justify_gap, tbox_vector *runs, tbox_vector *maps);
/* Bidi (src/layout/tbox_layout_bidi.c, docs/09-texto-e-fontes.md "Texto
 * bidirecional"). mark_bidi wraps the words pushed since `first` (one
 * inline element's) in its `unicode-bidi` formatting characters. */
void tbox_layout_mark_bidi(tbox_vector *words, size_t first, const tbox_style *style);
/* One tbox_layout_word_bidi per word, or NULL when the whole text is
 * left-to-right at level 0 (no bidi work at all). */
tbox_layout_word_bidi *tbox_layout_resolve_bidi(tbox_arena *arena, const tbox_layout_word *words, size_t count, const tbox_style *container);
bool tbox_layout_line_is_bidi(const tbox_layout_word *words, const tbox_layout_word_bidi *bidi, const tbox_layout_line *line);
double tbox_layout_build_bidi_line_runs(tbox_arena *arena, const tbox_layout_word *words, const tbox_layout_word_bidi *bidi, const tbox_layout_line *line, double line_y, double content_x, double available_width, size_t word_count, const tbox_font_face *block_face, double justify_gap, tbox_vector *runs);
void tbox_layout_push_run(tbox_arena *arena, tbox_vector *runs, const tbox_layout_line *line, double line_y, double content_x, const tbox_font_face *block_face, double start_x, double end_x, const tbox_font_face *face, const tbox_style *style, const tbox_image *image, double image_height, tbox_string_view text, const tbox_vector *glyphs);
double tbox_layout_append_glyphs(tbox_arena *arena, tbox_vector *glyphs, const tbox_font_face *face, tbox_string_view text, double letter_spacing, tbox_font_direction direction, double x, size_t cluster_base);
double tbox_layout_atomic_top(const tbox_style *style, const tbox_font_face *face, double ascent, double height, const tbox_layout_line *line, double line_y, const tbox_font_face *block_face);
typedef struct tbox_layout_table_geometry {
    double minimum_width, minimum_height;
    double edges[4]; /* top, right, bottom, left: padding plus border */
    double caption_before, caption_after; /* output: wrapper space outside the grid */
} tbox_layout_table_geometry;
double tbox_layout_build_table_extended(tbox_arena *arena, const tbox_html_node *table, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double x, double y, double *table_width, tbox_layout_table_geometry *geometry, tbox_layout_box *table_box, tbox_layout_positioned_context positioned_context);
double tbox_layout_build_table_row_children(tbox_arena *arena, const tbox_html_node *row_node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double content_y, const double *column_widths, size_t column_count, tbox_layout_box *row_box, tbox_layout_positioned_context positioned_context);
/* Block size of the scratch arena tbox_layout_build_text_runs and the
 * intrinsic sizes open for one box's words, lines and runs; a cell of a
 * table needs a few KB. */
#define TBOX_LAYOUT_SCRATCH_BLOCK ((size_t)(8 * 1024))
double tbox_layout_build_text_runs(tbox_arena *arena, const tbox_html_node *node, const tbox_html_node *first_sibling, const tbox_html_node *end_exclusive, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double content_y, double available_width, tbox_layout_box *box, const tbox_layout_positioned_context *context, const tbox_html_node *marker_node, const tbox_style *marker_style);
void tbox_layout_collect_preformatted_words(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_vector *words);
void tbox_layout_collect_words(tbox_arena *arena, const tbox_html_node *first_sibling, const tbox_html_node *end_exclusive, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double containing_width, tbox_vector *words);
void tbox_layout_collect_words_in(tbox_arena *arena, const tbox_html_node *first_sibling, const tbox_html_node *end_exclusive, const tbox_style *style, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double containing_width, bool inside_inline, bool measure_only, tbox_layout_inline_state *state, tbox_vector *words, const tbox_layout_positioned_context *inherited);
double tbox_layout_constrain_height(const tbox_style *style, double height, double base, bool base_definite, double edges);
double tbox_layout_constrain_height_box(const tbox_style *style, double height, double base, bool base_definite, double edges, bool border_box);
double tbox_layout_constrain_width(const tbox_style *style, double width, double base, double edges);
void tbox_layout_ellipsize_line(tbox_arena *arena, tbox_vector *runs, const tbox_vector *maps, size_t first, double content_x, double available_width, const tbox_style *style, const tbox_font_face *face, const tbox_layout_line *line, double line_y, bool force);
bool tbox_layout_has_escaping_positioned(const tbox_html_node *node, const tbox_style_table *styles, bool contained);
const tbox_html_node *tbox_layout_inline_run_end(const tbox_html_node *run_start, const tbox_style_table *styles);
bool tbox_layout_input_is_text_tag(const tbox_html_node *node);
void tbox_layout_input_push_value_word(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_vector *words);
tbox_layout_intrinsic tbox_layout_grid_intrinsic(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images);
tbox_layout_intrinsic tbox_layout_intrinsic_content(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images);
/* tbox_layout_intrinsic_content that, for a text box, also keeps the words
 * it measured in `kept` (its `words` initialized by the caller) when they
 * can stand for the box's layout. */
tbox_layout_intrinsic tbox_layout_intrinsic_content_keep(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_premeasured *kept);
tbox_layout_intrinsic tbox_layout_intrinsic_outer(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images);
bool tbox_layout_is_hidden_input(const tbox_html_node *node);
bool tbox_layout_is_replaced_image(const tbox_html_node *node);
bool tbox_layout_is_inline_run_trigger(tbox_arena *arena, const tbox_html_node *child, const tbox_style_table *styles);
bool tbox_layout_is_select(const tbox_html_node *node);
bool tbox_layout_is_text_tag(const tbox_html_node *node);
bool tbox_layout_is_text_box(const tbox_html_node *node, const tbox_style *style);
bool tbox_layout_is_inline_box(const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles);
bool tbox_layout_is_textarea(const tbox_html_node *node);
tbox_layout_intrinsic tbox_layout_measure_words(tbox_vector *words, bool no_wrap);
void tbox_layout_prepare_graphemes(tbox_vector *words);
size_t tbox_layout_word_next_grapheme(const tbox_layout_word *word, size_t at);
tbox_layout_word *tbox_layout_new_word(tbox_vector *words);
void tbox_layout_push_atomic_word(tbox_arena *arena, const tbox_html_node *node, const tbox_style *node_style, const tbox_font_face *context_face, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double containing_width, bool measure_only, tbox_vector *words, const tbox_layout_positioned_context *inherited);
void tbox_layout_push_hard_break(tbox_vector *words, const tbox_font_face *face, const tbox_style *style);
void tbox_layout_push_image_word(tbox_arena *arena, const tbox_html_node *img_node, const tbox_style *img_style, const tbox_font_face *context_face, tbox_image_cache *images, double containing_width, tbox_vector *words);
void tbox_layout_append_outside_marker(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_image_cache *images, double content_x, double line_y, const tbox_layout_line *first_line, tbox_vector *runs);
void tbox_layout_push_list_marker(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_vector *words);
void tbox_layout_push_text_words(tbox_arena *arena, tbox_vector *words, tbox_string_view raw, const tbox_font_face *face, const tbox_style *style);
void tbox_layout_push_words(tbox_vector *words, tbox_string_view collapsed, const tbox_font_face *face, const tbox_style *style);
double tbox_layout_resolve_absolute_edge(tbox_style_length primary, tbox_style_length opposite, double container_origin, double container_size, double margin_box_size);
double tbox_layout_resolve_edge(tbox_style_length length, double percent_base);
double tbox_layout_resolve_offset(tbox_style_length primary, tbox_style_length opposite, double percent_base, bool percent_base_definite);
void tbox_layout_split_overlong_words(tbox_vector *words, double available_width, double first_indent);
void tbox_layout_prepare_initial(tbox_arena *arena, const tbox_html_node *node, const tbox_style *style, tbox_font_face_cache *fonts, double width, tbox_vector *words);
double tbox_layout_hang_first(const tbox_layout_word *word);
double tbox_layout_hang_end(const tbox_layout_word *word, bool last, bool overflow);
double tbox_layout_style_line_height(const tbox_style *style, const tbox_font_face *face);
const tbox_style *tbox_layout_style_or_default(const tbox_style_table *styles, const tbox_html_node *node);
tbox_style_display tbox_layout_table_role(const tbox_html_node *node, const tbox_style *style);
bool tbox_layout_display_inline(tbox_style_display display);
bool tbox_layout_static_block(const tbox_style *style);
bool tbox_layout_table_cell(const tbox_html_node *node, const tbox_style *style);
bool tbox_layout_table_root(const tbox_html_node *node, const tbox_style *style);
bool tbox_layout_table_first_baseline(const tbox_layout_box *box, double *baseline);
void tbox_layout_table_shift_y(tbox_layout_box *box, double amount);
/* Whether `node` is an element named `name` (a literal, whose strlen the
 * compiler folds): inline, since layout asks it for every box, often
 * through a list of names. */
static inline bool tbox_layout_tag(const tbox_html_node *node, const char *name) {
    size_t size = strlen(name);
    return node != NULL && node->type == TBOX_HTML_NODE_ELEMENT && node->element.tag_name.size == size && memcmp(node->element.tag_name.data, name, size) == 0;
}
unsigned tbox_layout_textarea_size(const tbox_html_node *node, const char *name, unsigned fallback);
tbox_string_view tbox_layout_expand_tabs(tbox_arena *arena, tbox_string_view text, const tbox_style *style, const tbox_font_face *face);
tbox_string_view tbox_layout_transform_text(tbox_arena *arena, tbox_string_view text, tbox_style_text_transform transform);
void tbox_layout_translate(tbox_layout_box *box, double dx, double dy);
void tbox_layout_translate_contained(tbox_layout_box *box, double dx, double dy);
double tbox_layout_absolute_axis(const tbox_style *style, bool horizontal, bool rtl, double origin, double size, double border_size, double *margin_start, double *margin_end);
bool tbox_layout_containing_direction(const tbox_html_node *node, const tbox_style *style, const tbox_style_table *styles);
void tbox_layout_block_margins(const tbox_style *style, bool rtl, double available, double border_width, double *left, double *right);
void tbox_layout_finalize_positioned(tbox_arena *arena, tbox_layout_box *box, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_rect viewport);
tbox_layout_box *tbox_layout_build_positioned(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_positioned_context context, tbox_rect static_area, bool rtl);
/* Vertical writing modes (tbox_layout_writing.c). */
bool tbox_layout_frame_change(const tbox_style *style);
/* `physical` (in screen terms) turned into `frame`'s coordinates. */
void tbox_layout_frame_remap(tbox_arena *arena, tbox_style *out, const tbox_style *physical, tbox_style_frame frame);
tbox_layout_box *tbox_layout_build_orthogonal(tbox_arena *arena, const tbox_html_node *node, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, tbox_layout_containing_block container, double cursor_y, tbox_layout_positioned_context positioned_context, const tbox_layout_forced_size *forced);
bool tbox_layout_frame_transform(const tbox_style *style, tbox_rect border_box, const double offset[6], double out[6]);
tbox_rect tbox_layout_frame_upright(const tbox_style *style, tbox_rect border_box, tbox_rect rect);
bool tbox_layout_white_space_nowrap(const tbox_style *style);

#endif /* TBOX_LAYOUT_INTERNAL_H */
