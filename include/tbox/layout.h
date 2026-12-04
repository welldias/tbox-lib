#ifndef TBOX_LAYOUT_H
#define TBOX_LAYOUT_H

#include <tbox/font.h>
#include <tbox/html_parser.h>
#include <tbox/image.h>
#include <tbox/string_view.h>
#include <tbox/style.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Not thread-safe: like the rest of tbox, there is no internal locking.
 *
 * Builds a box tree from the DOM + resolved styles and computes each box's
 * geometry (position and size, in px relative to the viewport) per a
 * deliberately simplified CSS2.1 block formatting context with inline text,
 * images, positioned boxes and a table grid,  inline-blocks and NOVO
 * v16 a flex formatting context (see docs/dev/historico.md's v15/v16 sections).
 * CSS Grid Level 1 has a separate formatting context; floats remain unsupported. */

typedef struct tbox_rect {
    double x, y, width, height;
} tbox_rect;

/* One contiguous, same-face, same-line run of text within a text-bearing
 * box -- see docs/dev/historico.md's "Layout Tree" section ("Layout Tree --
 * inline formatting context real") for the full algorithm that produces
 * these (greedy word-wrap, run merging by face, per-line height). */
typedef struct tbox_layout_text_run {
    /* Flow line geometry is independent of baseline/vertical-align offsets.
     * A zero line_height means a synthetic run without a line box. */
    double line_y, line_height;
    tbox_rect rect;             /* this run's absolute position/size, already placed on the right line */
    tbox_string_view text;      /* the longest contiguous sequence of words sharing the same resolved face AND style AND fitting on the same line */
    const tbox_font_face *font; /* tbox_font_face_cache_get(fonts, ..., ...) for the element that originated this run */
    /* the SAME tbox_style that already decided `font` above
     * (font_family/font_weight_bold/font_italic/font_size) for this run --
     * never NULL, a pointer into the tbox_style_table the caller already
     * passed to tbox_layout_build (or tbox_layout_default_style's address,
     * same fallback `font` itself already relies on for a node missing from
     * `styles`). Lets Render Pipeline read run->style->color/background_color/
     * text_decoration per RUN instead of per box (see docs/dev/historico.md's "v13
     * -- Layout Tree" section: `<mark>`/`<del>`/`<ins>`/`<sub>`/`<sup>` all
     * need this, and it also fixes color varying only by box, a pre-existing
     * debt since v2). Also read internally by the Layout Tree itself (see
     * src/layout/tbox_layout_inline.c's tbox_layout_build_line_runs) BEFORE this
     * struct is even filled in, to decide `rect.y`'s extra `vertical_align`
     * offset for `sub`/`sup`. */
    const tbox_style *style;

    /* NOVO (image support): non-NULL for a run built from an <img> word
     * (tbox_layout_push_image_word in src/layout/tbox_layout_image.c) instead of
     * text -- `text`/`font` are then meaningless (empty/whatever the
     * surrounding text context's face happened to be, never read for an
     * image run), and `rect` is the image's own resolved destination
     * rectangle (already scaled from `image`'s intrinsic pixel dimensions
     * if CSS declared a different width/height) rather than sharing the
     * line's full height the way a text run's `rect.height` does. NULL for
     * an ordinary text run. */
    const tbox_image *image;

    /* `text-emphasis-style: "<string>"`: `font` at half the size, for the
     * marks; NULL otherwise (the other marks are drawn as shapes). */
    const tbox_font_face *emphasis_font;
    /* Decoded inline-fragment background/border sources, borrowed from the image cache. */
    const tbox_image *decoration_images[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
    const tbox_image *decoration_border_image;

    /* The shaped glyphs of `text` (docs/08-layout-e-pintura.md, "Texto
     * como glifos posicionados"), x relative to rect.x, in the frame
     * arena. Render copies them into the TEXT_RUN op. NULL/0 for an image
     * run; a text run without glyphs is shaped by Output on the fly. */
    const tbox_glyph *glyphs;
    size_t glyph_count;
} tbox_layout_text_run;

typedef struct tbox_layout_box {
    const tbox_html_node *node; /* NULL for anonymous boxes that wrap loose inline content. */
    const tbox_style *style;

    /* For tables, margin_box includes the caption wrapper; the other
     * boxes describe only the grid, excluding captions. */
    tbox_rect margin_box, border_box, padding_box, content_box;
    /* Optional ink-based text exclusion for a floating ::first-letter.
     * 0 uses the margin box; otherwise the height includes vertical edges
     * and margins, measured from margin_box.y. Float placement still uses
     * the complete margin box. */
    double float_ink_height;
    double scroll_content_height; /* laid-out children extent before viewport clipping */
    double scrollbar_gutter; /* reserved inline-end width, zero without stable gutter */
    /* style->background_image decoded through the image cache, NULL when
     * there is none or it failed to load. */
    const tbox_image *background_image;
    const tbox_image *background_layer_images[3]; /* style->background_layers' images, same convention */
    const tbox_image *mask_layer_images[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
    const tbox_image *reflection_image;
    const tbox_image *mask_image;                 /* style->mask's image, same convention */
    const tbox_image *border_image;               /* style->border_image's url() image, same convention */
    bool table_suppress_border;   /* collapsed tables paint shared edges once */
    bool empty_cell_hidden;       /* `empty-cells: hide` on an empty cell: no background or border */
    struct tbox_table_edge *table_edges;
    size_t table_edge_count;
    /* Multicol fragments are ordinary boxes sharing their source DOM node.
     * Rules belong to the container, in viewport coordinates, in the frame arena. */
    tbox_rect *column_rules;
    size_t column_rule_count;
    int column_count; /* used count, 0 outside multicol */
    double column_width, column_gap;

    /* Text runs, for the Render Pipeline's TEXT_RUN paint ops (see
     * docs/dev/historico.md's "Render Pipeline" section). Populated for text-bearing
     * boxes and replaced images; empty when a box has no visible runs. Multiple
     * runs happen once the text wraps onto more than one line, or once the
     * face changes mid-line (e.g. a <b> inside a <p>) -- see
     * tbox_layout_text_run above. a text-bearing box's
     * inline-blocks (and inline-flex containers) are its child boxes, placed
     * on its lines between its runs. */
    tbox_layout_text_run *text_runs;
    size_t text_run_count;

    /* A transform other than a translation (tbox_style_transform_matrix):
     * the box and its subtree keep their untransformed geometry, and
     * `transform` maps it to the parent's coordinates (Render paints them
     * on a transformed layer, hit testing maps the pointer back). A pure
     * translation just moves the boxes and leaves this false. */
    bool has_transform;
    double transform[6]; /* a b c d e f, as CSS matrix() */

    struct tbox_layout_box *parent, *first_child, *last_child, *next_sibling;
    /* Horizontal scroll range, relative to content_box.x, before scroll.
     * left is <= 0 (negative for RTL overflow); width is the full extent. */
    double scroll_content_left, scroll_content_width;
} tbox_layout_box;

typedef struct tbox_table_edge {
    tbox_rect rect;
    tbox_css_rgba color;
} tbox_table_edge;

/* Builds the layout tree rooted at `root` (either a TBOX_HTML_NODE_DOCUMENT,
 * treated as transparent -- the single box built is for its first ELEMENT
 * child, typically <html> -- or an ELEMENT node passed directly, useful for
 * laying out one fragment in isolation) against `styles` (see
 * tbox_style_table, already resolved by the Style layer) and `fonts` (NOVO
 * v2: a cache of faces keyed by (bold, size_px) -- see <tbox/font.h>'s
 * tbox_font_face_cache -- used to resolve the right face for every
 * text-bearing box's own resolved style->font_weight_bold/font_size, rather
 * than a single face shared by the whole document like in v0/v1; Layout
 * Tree never loads a font itself, only looks one up in this cache) and
 * `images` (same shape, for `<img>` -- see <tbox/image.h>'s
 * tbox_image_cache; NULL is a valid "no images" value, same as a NULL font
 * resolver, so every `<img>` then simply contributes nothing, same as a
 * missing `src`). `viewport_width`/`viewport_height` become the root box's
 * containing block's content width/height, positioned at (0, 0).
 *
 * A node whose resolved style->display == TBOX_STYLE_DISPLAY_NONE produces
 * no box at all: it is absent from the returned tree, contributes nothing
 * to its parent's auto-height sum, and its own descendants are never
 * visited. A node with no entry in `styles` (should not normally happen --
 * the Style layer resolves every ELEMENT node) falls back to v0's default
 * style (TBOX_STYLE_DISPLAY_BLOCK, every length AUTO/0px, as if the element
 * had no declarations at all) rather than crashing.
 *
 * `arena` is supplied by the caller (same pattern as tbox_style_resolve_tree
 * and tbox_render_build_display_list downstream) -- the returned tree has no
 * `_destroy` of its own; its lifetime is the arena's (see "Convenções" in
 * docs/dev/convencoes.md). Returns NULL only if `root` has no ELEMENT
 * to lay out (e.g. an empty document, or a DOCUMENT node with no ELEMENT
 * child). */
/* The face `style` renders with: its font-family, numeric weight (from
 * font_weight_bold when a hand-built style leaves it 0), stretch, italic
 * flag and size. */
const tbox_font_face *tbox_layout_style_face(tbox_font_face_cache *fonts, const tbox_style *style);

tbox_layout_box *tbox_layout_build(tbox_arena *arena, const tbox_html_node *root, const tbox_style_table *styles, tbox_font_face_cache *fonts, tbox_image_cache *images, double viewport_width, double viewport_height);

#ifdef __cplusplus
}
#endif

#endif /* TBOX_LAYOUT_H */
