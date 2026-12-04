#ifndef TBOX_STYLE_H
#define TBOX_STYLE_H

#include <stddef.h>

#include <tbox/css_cascade.h>
#include <tbox/html_parser.h>
#include <tbox/font.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque forward declaration: tbox_arena is defined in the internal
 * src/base/tbox_arena.h, not under include/tbox/ -- this header only ever
 * takes a pointer to it (tbox_style_resolve_tree below), never dereferences
 * it, the same way tbox_html_document stays opaque across the public API.
 * The .c file that implements tbox_style_resolve_tree includes the internal
 * header for the full definition. */
typedef struct tbox_arena tbox_arena;

/* Opaque: an element's custom properties (`--name: value`), see
 * tbox_style.custom_properties. */
typedef struct tbox_style_custom_properties tbox_style_custom_properties;
typedef struct tbox_style_counter_styles tbox_style_counter_styles;

/* Not thread-safe: like the rest of tbox, there is no internal locking.
 *
 * Bridges tbox_css_computed_style (plain text: property/value pairs, no
 * unit parsing -- see <tbox/css_cascade.h>) to typed, complete values the
 * Layout Tree can consume directly. Every property in "Scope" below always
 * has a value on the resulting tbox_style, coming from either the cascade
 * (a declaration won for that property), inheritance (inheritable
 * properties copy the parent's resolved value when nothing was declared),
 * or the property's CSS2.1 initial value (non-inheritable properties, or
 * inheritable ones with no parent). */

typedef enum tbox_style_length_kind {
    TBOX_STYLE_LENGTH_AUTO,
    TBOX_STYLE_LENGTH_PX,      /* already absolute: this v0 supports only bare "px" values, no em/rem/pt (see Scope) */
    TBOX_STYLE_LENGTH_PERCENT, /* resolved against the containing block only later, by the Layout Tree */
} tbox_style_length_kind;

typedef struct tbox_style_length {
    tbox_style_length_kind kind;
    double value; /* px or percent, per kind; meaningless (0) when kind == AUTO */
    /* PERCENT only: px added after resolving the percentage -- the length
     * part of a calc() such as `calc(100% - 20px)`. 0 for every plain
     * length; resolve through tbox_style_length_resolve. */
    double px_offset;
    /* PERCENT only: px bounds from min()/max()/clamp() mixing px with a
     * percentage (`clamp(200px, 50%, 600px)`), applied after resolving;
     * bit 0 of `bounds` enables clamp_min, bit 1 clamp_max. */
    unsigned char bounds;
    double clamp_min, clamp_max;
} tbox_style_length;

/* A PX or PERCENT length in px, percentages (plus px_offset, within the
 * min()/max() bounds) taken of `percent_base`; 0 for AUTO. */
static inline double tbox_style_length_resolve(tbox_style_length length, double percent_base) {
    if (length.kind == TBOX_STYLE_LENGTH_PX)
        return length.value;
    if (length.kind != TBOX_STYLE_LENGTH_PERCENT)
        return 0.0;
    double value = percent_base * length.value / 100.0 + length.px_offset;
    if ((length.bounds & 2u) && value > length.clamp_max)
        value = length.clamp_max;
    if ((length.bounds & 1u) && value < length.clamp_min)
        value = length.clamp_min;
    return value;
}

/* Intrinsic size keywords for `width`/`height` (and the logical sizes).
 * The length itself stays AUTO, so code that knows nothing about them
 * treats the box as auto-sized. */
typedef enum tbox_style_size_keyword {
    TBOX_STYLE_SIZE_KEYWORD_NONE, /* initial */
    TBOX_STYLE_SIZE_KEYWORD_MIN_CONTENT,
    TBOX_STYLE_SIZE_KEYWORD_MAX_CONTENT,
    TBOX_STYLE_SIZE_KEYWORD_FIT_CONTENT,
} tbox_style_size_keyword;

typedef enum tbox_style_display {
    TBOX_STYLE_DISPLAY_BLOCK,
    TBOX_STYLE_DISPLAY_INLINE,
    TBOX_STYLE_DISPLAY_NONE,
    TBOX_STYLE_DISPLAY_INLINE_BLOCK, /* an atomic box inside a line */
    TBOX_STYLE_DISPLAY_FLEX,         /* block-level flex container */
    TBOX_STYLE_DISPLAY_INLINE_FLEX,  /* flex container placed like an inline-block */
    TBOX_STYLE_DISPLAY_GRID,
    TBOX_STYLE_DISPLAY_INLINE_GRID,
    TBOX_STYLE_DISPLAY_TABLE,
    TBOX_STYLE_DISPLAY_INLINE_TABLE,
    TBOX_STYLE_DISPLAY_TABLE_CAPTION,
    TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP,
    TBOX_STYLE_DISPLAY_TABLE_COLUMN,
    TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP,
    TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP,
    TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP,
    TBOX_STYLE_DISPLAY_TABLE_ROW,
    TBOX_STYLE_DISPLAY_TABLE_CELL,
} tbox_style_display;

/* flexbox. Every enum's zero value is the CSS initial value. */
/* `unicode-bidi` (CSS Writing Modes 3, 2.2). */
typedef enum tbox_style_unicode_bidi {
    TBOX_STYLE_UNICODE_BIDI_NORMAL,
    TBOX_STYLE_UNICODE_BIDI_EMBED,
    TBOX_STYLE_UNICODE_BIDI_ISOLATE,
    TBOX_STYLE_UNICODE_BIDI_BIDI_OVERRIDE,
    TBOX_STYLE_UNICODE_BIDI_ISOLATE_OVERRIDE,
    TBOX_STYLE_UNICODE_BIDI_PLAINTEXT,
} tbox_style_unicode_bidi;

/* `writing-mode` (CSS Writing Modes 4, 3.1); the legacy `tb`/`tb-rl`
 * values parse as vertical-rl and `lr`/`lr-tb`/`rl`/`rl-tb` as
 * horizontal-tb. */
typedef enum tbox_style_writing_mode {
    TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB,
    TBOX_STYLE_WRITING_MODE_VERTICAL_RL,
    TBOX_STYLE_WRITING_MODE_VERTICAL_LR,
    TBOX_STYLE_WRITING_MODE_SIDEWAYS_RL,
    TBOX_STYLE_WRITING_MODE_SIDEWAYS_LR,
} tbox_style_writing_mode;

/* `text-orientation` (CSS Writing Modes 4, 5.1). */
typedef enum tbox_style_text_orientation {
    TBOX_STYLE_TEXT_ORIENTATION_MIXED,
    TBOX_STYLE_TEXT_ORIENTATION_UPRIGHT,
    TBOX_STYLE_TEXT_ORIENTATION_SIDEWAYS,
} tbox_style_text_orientation;

/* The coordinate frame a vertical writing mode lays boxes out in
 * (docs/08-layout-e-pintura.md, "Escrita vertical"): layout runs as if
 * the text were horizontal and a frame maps those coordinates to the
 * screen. NONE is the screen itself; ROTATE_CW turns them 90 degrees
 * clockwise (vertical-rl, sideways-rl), TRANSPOSE swaps x and y
 * (vertical-lr) and ROTATE_CCW turns them counterclockwise (sideways-lr). */
typedef enum tbox_style_frame {
    TBOX_STYLE_FRAME_NONE,
    TBOX_STYLE_FRAME_ROTATE_CW,
    TBOX_STYLE_FRAME_TRANSPOSE,
    TBOX_STYLE_FRAME_ROTATE_CCW,
} tbox_style_frame;

typedef enum tbox_style_flex_direction {
    TBOX_STYLE_FLEX_DIRECTION_ROW, /* initial */
    TBOX_STYLE_FLEX_DIRECTION_ROW_REVERSE,
    TBOX_STYLE_FLEX_DIRECTION_COLUMN,
    TBOX_STYLE_FLEX_DIRECTION_COLUMN_REVERSE,
} tbox_style_flex_direction;

typedef enum tbox_style_flex_wrap {
    TBOX_STYLE_FLEX_WRAP_NOWRAP, /* initial */
    TBOX_STYLE_FLEX_WRAP_WRAP,
    TBOX_STYLE_FLEX_WRAP_WRAP_REVERSE,
} tbox_style_flex_wrap;

/* `justify-content` and `align-content`. NORMAL is the initial value: it
 * packs at the start for justify-content and stretches the lines for
 * align-content. `left`/`start` map to START, `right`/`end` to END. */
typedef enum tbox_style_flex_justify {
    TBOX_STYLE_FLEX_JUSTIFY_NORMAL, /* initial */
    TBOX_STYLE_FLEX_JUSTIFY_START,
    TBOX_STYLE_FLEX_JUSTIFY_END,
    TBOX_STYLE_FLEX_JUSTIFY_CENTER,
    TBOX_STYLE_FLEX_JUSTIFY_SPACE_BETWEEN,
    TBOX_STYLE_FLEX_JUSTIFY_SPACE_AROUND,
    TBOX_STYLE_FLEX_JUSTIFY_SPACE_EVENLY,
    TBOX_STYLE_FLEX_JUSTIFY_STRETCH,
} tbox_style_flex_justify;

/* `align-items` and `align-self`. NORMAL is the initial value of both:
 * `stretch` for align-items, `auto` (use the container's align-items) for
 * align-self. `start`/`self-start` map to START, `end`/`self-end` to END. */
typedef enum tbox_style_flex_align {
    TBOX_STYLE_FLEX_ALIGN_NORMAL, /* initial */
    TBOX_STYLE_FLEX_ALIGN_STRETCH,
    TBOX_STYLE_FLEX_ALIGN_START,
    TBOX_STYLE_FLEX_ALIGN_END,
    TBOX_STYLE_FLEX_ALIGN_CENTER,
    TBOX_STYLE_FLEX_ALIGN_BASELINE,
} tbox_style_flex_align;

typedef enum tbox_style_overflow_y {
    TBOX_STYLE_OVERFLOW_Y_VISIBLE,
    TBOX_STYLE_OVERFLOW_Y_AUTO,
    TBOX_STYLE_OVERFLOW_Y_HIDDEN,
    TBOX_STYLE_OVERFLOW_Y_SCROLL,
    TBOX_STYLE_OVERFLOW_Y_CLIP,
} tbox_style_overflow_y;

/* The same values, for `overflow-x`. */
typedef tbox_style_overflow_y tbox_style_overflow;

typedef enum tbox_style_box_sizing {
    TBOX_STYLE_BOX_SIZING_CONTENT_BOX,
    TBOX_STYLE_BOX_SIZING_BORDER_BOX,
} tbox_style_box_sizing;

typedef enum tbox_style_background_clip {
    TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX,
    TBOX_STYLE_BACKGROUND_CLIP_PADDING_BOX,
    TBOX_STYLE_BACKGROUND_CLIP_CONTENT_BOX,
} tbox_style_background_clip;

typedef enum tbox_style_line_height_kind {
    TBOX_STYLE_LINE_HEIGHT_NORMAL,
    TBOX_STYLE_LINE_HEIGHT_NUMBER,
    TBOX_STYLE_LINE_HEIGHT_PX,
} tbox_style_line_height_kind;

typedef enum tbox_style_text_overflow {
    TBOX_STYLE_TEXT_OVERFLOW_CLIP,
    TBOX_STYLE_TEXT_OVERFLOW_ELLIPSIS,
} tbox_style_text_overflow;

/* Border and outline styles. `none`/`hidden` and "no border declared" all
 * resolve to NONE. Rounded boxes paint every style but dashed/dotted as
 * one solid ring. */
typedef enum tbox_style_border_style {
    TBOX_STYLE_BORDER_STYLE_NONE, /* initial */
    TBOX_STYLE_BORDER_STYLE_SOLID,
    TBOX_STYLE_BORDER_STYLE_DASHED,
    TBOX_STYLE_BORDER_STYLE_DOTTED,
    TBOX_STYLE_BORDER_STYLE_DOUBLE,
    TBOX_STYLE_BORDER_STYLE_WAVY, /* text-decoration only */
    /* 3D styles: two shades of the color, darker on the top/left sides for
     * inset and groove's outer half, lighter there for outset and ridge's. */
    TBOX_STYLE_BORDER_STYLE_GROOVE,
    TBOX_STYLE_BORDER_STYLE_RIDGE,
    TBOX_STYLE_BORDER_STYLE_INSET,
    TBOX_STYLE_BORDER_STYLE_OUTSET,
} tbox_style_border_style;

/* the visual-offset axis of `position: relative`.
 * `absolute`/`fixed`/`sticky` -- see docs/dev/historico.md's v5 Style section.
 * `STICKY` is treated as an exact synonym of `RELATIVE` everywhere outside
 * the Style layer (Layout Tree, Render Pipeline, Orchestration); here it is
 * just one more enum value the Style layer recognizes. */
typedef enum tbox_style_position {
    TBOX_STYLE_POSITION_STATIC, /* initial */
    TBOX_STYLE_POSITION_RELATIVE,
    TBOX_STYLE_POSITION_ABSOLUTE, /*  */
    TBOX_STYLE_POSITION_FIXED,    /*  */
    TBOX_STYLE_POSITION_STICKY,   /* treated as RELATIVE outside the Style layer, see above */
} tbox_style_position;

/* `text-align`. `start`/`end` map to LEFT/RIGHT (text is always
 * left-to-right). JUSTIFY stretches the gaps between words on every line
 * but the last one of a paragraph and lines ended by a forced break. `LEFT`
 * is the initial value and the enum's first/zero member. */
typedef enum tbox_style_text_align {
    TBOX_STYLE_TEXT_ALIGN_LEFT, /* initial */
    TBOX_STYLE_TEXT_ALIGN_CENTER,
    TBOX_STYLE_TEXT_ALIGN_RIGHT,
    TBOX_STYLE_TEXT_ALIGN_JUSTIFY,
} tbox_style_text_align;

/* The enum keeps the first decoration line for existing callers. CSS can
 * also combine lines via text_decoration_lines. `blink` is unsupported. */
typedef enum tbox_style_text_decoration {
    TBOX_STYLE_TEXT_DECORATION_NONE, /* initial */
    TBOX_STYLE_TEXT_DECORATION_UNDERLINE,
    TBOX_STYLE_TEXT_DECORATION_LINE_THROUGH,
    TBOX_STYLE_TEXT_DECORATION_OVERLINE,
} tbox_style_text_decoration;

typedef enum tbox_style_object_fit {
    TBOX_STYLE_OBJECT_FIT_FILL,
    TBOX_STYLE_OBJECT_FIT_CONTAIN,
    TBOX_STYLE_OBJECT_FIT_COVER,
    TBOX_STYLE_OBJECT_FIT_NONE,
    TBOX_STYLE_OBJECT_FIT_SCALE_DOWN,
} tbox_style_object_fit;

/* Baseline/sub/super/text-top/text-bottom/<length> apply to inline text;
 * top/middle/bottom position content in table cells. */
typedef enum tbox_style_vertical_align {
    TBOX_STYLE_VERTICAL_ALIGN_BASELINE, /* initial */
    TBOX_STYLE_VERTICAL_ALIGN_SUB,
    TBOX_STYLE_VERTICAL_ALIGN_SUPER,
    TBOX_STYLE_VERTICAL_ALIGN_TOP,
    TBOX_STYLE_VERTICAL_ALIGN_MIDDLE,
    TBOX_STYLE_VERTICAL_ALIGN_BOTTOM,
    TBOX_STYLE_VERTICAL_ALIGN_TEXT_TOP,    /* top edge on the block's font ascent */
    TBOX_STYLE_VERTICAL_ALIGN_TEXT_BOTTOM, /* bottom edge on the block's font descent */
    TBOX_STYLE_VERTICAL_ALIGN_LENGTH,      /* raised by vertical_align_length */
} tbox_style_vertical_align;

/* `list-style-type` for an <li> inside <ul>/<ol>. AUTO (the zero value,
 * never produced by CSS) keeps the tag default -- disc for <ul>, decimal
 * for <ol> -- for callers resolving without the user-agent stylesheet. */
typedef enum tbox_style_list_style_type {
    TBOX_STYLE_LIST_STYLE_AUTO,
    TBOX_STYLE_LIST_STYLE_DISC, /* initial */
    TBOX_STYLE_LIST_STYLE_CIRCLE,
    TBOX_STYLE_LIST_STYLE_SQUARE,
    TBOX_STYLE_LIST_STYLE_DECIMAL,
    TBOX_STYLE_LIST_STYLE_DECIMAL_LEADING_ZERO,
    TBOX_STYLE_LIST_STYLE_LOWER_ALPHA,
    TBOX_STYLE_LIST_STYLE_UPPER_ALPHA,
    TBOX_STYLE_LIST_STYLE_LOWER_ROMAN,
    TBOX_STYLE_LIST_STYLE_UPPER_ROMAN,
    TBOX_STYLE_LIST_STYLE_LOWER_GREEK,
    TBOX_STYLE_LIST_STYLE_DISCLOSURE_OPEN,
    TBOX_STYLE_LIST_STYLE_DISCLOSURE_CLOSED,
    TBOX_STYLE_LIST_STYLE_NONE,
    TBOX_STYLE_LIST_STYLE_CUSTOM,
} tbox_style_list_style_type;

/* `white-space`. AUTO (the zero value, never produced by CSS) acts as
 * NORMAL except on a <pre> element, which keeps its verbatim behavior for
 * callers resolving without the user-agent stylesheet (that sheet sets
 * `pre { white-space: pre }` explicitly). */
typedef enum tbox_style_white_space {
    TBOX_STYLE_WHITE_SPACE_AUTO,
    TBOX_STYLE_WHITE_SPACE_NORMAL,
    TBOX_STYLE_WHITE_SPACE_NOWRAP,
    TBOX_STYLE_WHITE_SPACE_PRE,      /* spaces and newlines kept, no wrapping */
    TBOX_STYLE_WHITE_SPACE_PRE_WRAP, /* spaces and newlines kept, wraps */
    TBOX_STYLE_WHITE_SPACE_PRE_LINE, /* spaces collapse, newlines kept, wraps */
    TBOX_STYLE_WHITE_SPACE_BREAK_SPACES, /* as pre-wrap, but preserved spaces take room and may wrap */
} tbox_style_white_space;

typedef enum tbox_style_text_transform {
    TBOX_STYLE_TEXT_TRANSFORM_NONE, /* initial */
    TBOX_STYLE_TEXT_TRANSFORM_UPPERCASE,
    TBOX_STYLE_TEXT_TRANSFORM_LOWERCASE,
    TBOX_STYLE_TEXT_TRANSFORM_CAPITALIZE,
} tbox_style_text_transform;

/* `text-align-last`: AUTO follows text-align, except that a justified
 * paragraph's last line aligns left. */
typedef enum tbox_style_text_align_last {
    TBOX_STYLE_TEXT_ALIGN_LAST_AUTO, /* initial */
    TBOX_STYLE_TEXT_ALIGN_LAST_LEFT,
    TBOX_STYLE_TEXT_ALIGN_LAST_CENTER,
    TBOX_STYLE_TEXT_ALIGN_LAST_RIGHT,
    TBOX_STYLE_TEXT_ALIGN_LAST_JUSTIFY,
    TBOX_STYLE_TEXT_ALIGN_LAST_START,
    TBOX_STYLE_TEXT_ALIGN_LAST_END,
} tbox_style_text_align_last;

typedef enum tbox_style_user_select {
    TBOX_STYLE_USER_SELECT_AUTO, /* initial */
    TBOX_STYLE_USER_SELECT_NONE,
    TBOX_STYLE_USER_SELECT_TEXT,
    TBOX_STYLE_USER_SELECT_ALL,
} tbox_style_user_select;

/* `cursor` keywords; url() cursors are not supported. Whether a shape is
 * shown depends on the output backend. */
typedef enum tbox_style_cursor {
    TBOX_STYLE_CURSOR_AUTO, /* initial */
    TBOX_STYLE_CURSOR_DEFAULT,
    TBOX_STYLE_CURSOR_POINTER,
    TBOX_STYLE_CURSOR_TEXT,
    TBOX_STYLE_CURSOR_MOVE,
    TBOX_STYLE_CURSOR_WAIT,
    TBOX_STYLE_CURSOR_HELP,
    TBOX_STYLE_CURSOR_CROSSHAIR,
    TBOX_STYLE_CURSOR_NOT_ALLOWED,
    TBOX_STYLE_CURSOR_GRAB,
    TBOX_STYLE_CURSOR_GRABBING,
    TBOX_STYLE_CURSOR_COL_RESIZE,
    TBOX_STYLE_CURSOR_ROW_RESIZE,
    TBOX_STYLE_CURSOR_EW_RESIZE,
    TBOX_STYLE_CURSOR_NS_RESIZE,
    TBOX_STYLE_CURSOR_NWSE_RESIZE, /* nwse-resize, nw-resize, se-resize */
    TBOX_STYLE_CURSOR_NESW_RESIZE, /* nesw-resize, ne-resize, sw-resize */
    TBOX_STYLE_CURSOR_PROGRESS,
    TBOX_STYLE_CURSOR_COPY,
    TBOX_STYLE_CURSOR_ZOOM_IN,
    TBOX_STYLE_CURSOR_ZOOM_OUT,
    TBOX_STYLE_CURSOR_NONE,
} tbox_style_cursor;

typedef enum tbox_style_background_size_kind {
    TBOX_STYLE_BACKGROUND_SIZE_EXPLICIT, /* initial: background_size, AUTO meaning intrinsic */
    TBOX_STYLE_BACKGROUND_SIZE_COVER,
    TBOX_STYLE_BACKGROUND_SIZE_CONTAIN,
} tbox_style_background_size_kind;

typedef enum tbox_style_gradient_kind {
    TBOX_STYLE_GRADIENT_NONE, /* initial */
    TBOX_STYLE_GRADIENT_LINEAR,
    TBOX_STYLE_GRADIENT_RADIAL,
    TBOX_STYLE_GRADIENT_CONIC,
} tbox_style_gradient_kind;

#define TBOX_STYLE_MAX_GRADIENT_STOPS 8

/* One color stop. `position` is a PERCENT or PX length along the gradient
 * line (radius for radial gradients), or AUTO for a stop declared without
 * one, spaced evenly between its neighbors when painted. For CONIC,
 * explicit positions are PERCENT fractions of a full turn. */
typedef struct tbox_style_gradient_stop {
    tbox_css_rgba color;
    tbox_style_length position;
} tbox_style_gradient_stop;

/* How far a radial gradient's ending shape reaches. */
typedef enum tbox_style_gradient_extent {
    TBOX_STYLE_GRADIENT_FARTHEST_CORNER, /* initial */
    TBOX_STYLE_GRADIENT_FARTHEST_SIDE,
    TBOX_STYLE_GRADIENT_CLOSEST_CORNER,
    TBOX_STYLE_GRADIENT_CLOSEST_SIDE,
} tbox_style_gradient_extent;

/* A `linear-gradient()`/`radial-gradient()` background image (and their
 * `repeating-` forms). A linear gradient runs along `angle` degrees (0 =
 * toward the top, 90 = toward the right, CSS's convention) or, when
 * `corner` is nonzero, toward that corner (x: -1 left, 1 right; y: -1 top,
 * 1 bottom), whose angle depends on the box's proportions. A radial one is
 * centered at `center` (as background-position) and reaches `extent`, as
 * an ellipse unless `circle`. Explicit `radius` overrides the extent;
 * AUTO uses the extent, ellipse percentages resolve against each axis.
 * CONIC turns clockwise from the top by `angle` degrees around `center`. */
typedef struct tbox_style_gradient {
    tbox_style_gradient_kind kind;
    bool repeating;
    double angle;
    int corner[2];
    bool circle;
    tbox_style_gradient_extent extent;
    tbox_style_length center[2];
    tbox_style_gradient_stop stops[TBOX_STYLE_MAX_GRADIENT_STOPS];
    size_t stop_count;
    tbox_style_length radius[2]; /* explicit rx/ry; AUTO selects extent */
} tbox_style_gradient;

/* Painting stages; omitted paint-order stages follow the default order. */
typedef enum tbox_style_paint_layer {
    TBOX_STYLE_PAINT_FILL,
    TBOX_STYLE_PAINT_STROKE,
    TBOX_STYLE_PAINT_MARKERS
} tbox_style_paint_layer;

/* Properties `transition` and `animation` can interpolate. Each is one
 * value of up to TBOX_STYLE_ANIM_VALUE_SIZE doubles
 * (tbox_style_animatable_read/_write); shorthands
 * such as `border-color` or `padding` stand for several of them. */
typedef enum tbox_style_animatable {
    TBOX_STYLE_ANIM_COLOR,
    TBOX_STYLE_ANIM_BACKGROUND_COLOR,
    TBOX_STYLE_ANIM_OPACITY,
    TBOX_STYLE_ANIM_BORDER_TOP_COLOR, /* right, bottom, left follow */
    TBOX_STYLE_ANIM_BORDER_RIGHT_COLOR,
    TBOX_STYLE_ANIM_BORDER_BOTTOM_COLOR,
    TBOX_STYLE_ANIM_BORDER_LEFT_COLOR,
    TBOX_STYLE_ANIM_OUTLINE_COLOR,
    TBOX_STYLE_ANIM_TEXT_DECORATION_COLOR,
    TBOX_STYLE_ANIM_ACCENT_COLOR,
    TBOX_STYLE_ANIM_CARET_COLOR,
    TBOX_STYLE_ANIM_TRANSLATE_X,
    TBOX_STYLE_ANIM_TRANSLATE_Y,
    TBOX_STYLE_ANIM_WIDTH,
    TBOX_STYLE_ANIM_HEIGHT,
    TBOX_STYLE_ANIM_PADDING_TOP, /* right, bottom, left follow */
    TBOX_STYLE_ANIM_PADDING_RIGHT,
    TBOX_STYLE_ANIM_PADDING_BOTTOM,
    TBOX_STYLE_ANIM_PADDING_LEFT,
    TBOX_STYLE_ANIM_MARGIN_TOP,
    TBOX_STYLE_ANIM_MARGIN_RIGHT,
    TBOX_STYLE_ANIM_MARGIN_BOTTOM,
    TBOX_STYLE_ANIM_MARGIN_LEFT,
    TBOX_STYLE_ANIM_TOP, /* right, bottom, left follow */
    TBOX_STYLE_ANIM_RIGHT,
    TBOX_STYLE_ANIM_BOTTOM,
    TBOX_STYLE_ANIM_LEFT,
    TBOX_STYLE_ANIM_BORDER_TOP_WIDTH,
    TBOX_STYLE_ANIM_BORDER_RIGHT_WIDTH,
    TBOX_STYLE_ANIM_BORDER_BOTTOM_WIDTH,
    TBOX_STYLE_ANIM_BORDER_LEFT_WIDTH,
    TBOX_STYLE_ANIM_BORDER_TOP_LEFT_RADIUS, /* clockwise */
    TBOX_STYLE_ANIM_BORDER_TOP_RIGHT_RADIUS,
    TBOX_STYLE_ANIM_BORDER_BOTTOM_RIGHT_RADIUS,
    TBOX_STYLE_ANIM_BORDER_BOTTOM_LEFT_RADIUS,
    TBOX_STYLE_ANIM_OUTLINE_WIDTH,
    TBOX_STYLE_ANIM_OUTLINE_OFFSET,
    TBOX_STYLE_ANIM_LETTER_SPACING,
    TBOX_STYLE_ANIM_WORD_SPACING,
    TBOX_STYLE_ANIM_ROTATE,             /* the `rotate` property: axis x, y, z, angle */
    TBOX_STYLE_ANIM_SCALE,              /* the `scale` property: x, y */
    TBOX_STYLE_ANIM_TRANSFORM_ORIGIN_X,
    TBOX_STYLE_ANIM_TRANSFORM_ORIGIN_Y,
    TBOX_STYLE_ANIM_OFFSET_DISTANCE,
    TBOX_STYLE_ANIM_OFFSET_ROTATE,
    TBOX_STYLE_ANIM_OFFSET_ANCHOR_X,
    TBOX_STYLE_ANIM_OFFSET_ANCHOR_Y,
    TBOX_STYLE_ANIM_OFFSET_POSITION_X,
    TBOX_STYLE_ANIM_OFFSET_POSITION_Y,
    TBOX_STYLE_ANIM_TRANSFORM_0,        /* one per `transform` function slot, see tbox_style_transform_function */
    TBOX_STYLE_ANIM_TRANSFORM_LAST = TBOX_STYLE_ANIM_TRANSFORM_0 + 7,
    TBOX_STYLE_ANIM_COLUMN_COUNT,
    TBOX_STYLE_ANIM_COLUMN_WIDTH,
    TBOX_STYLE_ANIM_COLUMN_GAP,
    TBOX_STYLE_ANIM_COLUMN_RULE_WIDTH,
    TBOX_STYLE_ANIM_COLUMN_RULE_COLOR,
    TBOX_STYLE_ANIM_TEXT_STROKE_WIDTH,
    TBOX_STYLE_ANIM_TEXT_STROKE_COLOR,
    TBOX_STYLE_ANIM_COUNT
} tbox_style_animatable;

/* Doubles per animatable value (tbox_style_animatable_read/_write). */
#define TBOX_STYLE_ANIM_VALUE_SIZE 8

/* `transform` functions. Each CSS function is stored as its primitive
 * (CSS Transforms 2 §16): translateX/Y become TRANSLATE, scaleX/Y SCALE,
 * skewX/Y SKEW, rotateZ ROTATE, and every 3D function MATRIX -- the 2D
 * affine part of its 4x4 matrix (tbox has no 3D: an orthographic
 * flattening). Unused slots are NONE. */
#define TBOX_STYLE_MAX_TRANSFORMS 8

typedef enum tbox_style_transform_kind {
    TBOX_STYLE_TRANSFORM_NONE,
    TBOX_STYLE_TRANSFORM_TRANSLATE, /* v: x %, x px, y %, y px (% of the border box) */
    TBOX_STYLE_TRANSFORM_ROTATE,    /* v[0]: degrees, clockwise */
    TBOX_STYLE_TRANSFORM_SCALE,     /* v[0], v[1]: x, y factors */
    TBOX_STYLE_TRANSFORM_SKEW,      /* v[0], v[1]: x, y degrees */
    TBOX_STYLE_TRANSFORM_MATRIX,    /* v: a b c d e f, as CSS matrix() */
} tbox_style_transform_kind;

typedef struct tbox_style_transform_function {
    tbox_style_transform_kind kind;
    double v[6];
} tbox_style_transform_function;

/* A timing function: cubic-bezier (the keywords are presets of it) or
 * steps(). */
typedef struct tbox_style_easing {
    bool steps;
    double x1, y1, x2, y2;       /* cubic-bezier control points */
    unsigned step_count;         /* steps(n, ...), n >= 1 */
    unsigned char step_position; /* 0 jump-end, 1 jump-start, 2 jump-none, 3 jump-both */
} tbox_style_easing;

#define TBOX_STYLE_MAX_TRANSITIONS 8

/* One `transition` entry: the properties it covers (bit n is
 * tbox_style_animatable n) and its timing. */
typedef struct tbox_style_transition {
    unsigned long long properties;
    double duration, delay; /* seconds; duration 0 means no transition */
    tbox_style_easing easing;
} tbox_style_transition;

typedef enum tbox_style_scroll_snap_type {
    TBOX_STYLE_SCROLL_SNAP_NONE,      /* initial; also the x/inline-only forms */
    TBOX_STYLE_SCROLL_SNAP_PROXIMITY, /* y/block/both, proximity (the default strictness) */
    TBOX_STYLE_SCROLL_SNAP_MANDATORY,
} tbox_style_scroll_snap_type;

typedef enum tbox_style_scroll_snap_align {
    TBOX_STYLE_SCROLL_SNAP_ALIGN_NONE,
    TBOX_STYLE_SCROLL_SNAP_ALIGN_START,
    TBOX_STYLE_SCROLL_SNAP_ALIGN_CENTER,
    TBOX_STYLE_SCROLL_SNAP_ALIGN_END,
} tbox_style_scroll_snap_align;

/* `resize`: the axes the user may resize by dragging the corner handle.
 * `block` and `inline` map to vertical and horizontal (horizontal writing
 * mode only). */
typedef enum tbox_style_resize {
    TBOX_STYLE_RESIZE_NONE, /* initial */
    TBOX_STYLE_RESIZE_BOTH,
    TBOX_STYLE_RESIZE_HORIZONTAL,
    TBOX_STYLE_RESIZE_VERTICAL,
} tbox_style_resize;

typedef enum tbox_style_emphasis_mark {
    TBOX_STYLE_EMPHASIS_NONE, /* initial */
    TBOX_STYLE_EMPHASIS_DOT,
    TBOX_STYLE_EMPHASIS_CIRCLE,
    TBOX_STYLE_EMPHASIS_DOUBLE_CIRCLE,
    TBOX_STYLE_EMPHASIS_TRIANGLE,
    TBOX_STYLE_EMPHASIS_SESAME,
    TBOX_STYLE_EMPHASIS_STRING, /* text_emphasis_string */
} tbox_style_emphasis_mark;

#define TBOX_STYLE_MAX_ANIMATIONS 4

typedef enum tbox_style_animation_direction {
    TBOX_STYLE_ANIMATION_NORMAL,
    TBOX_STYLE_ANIMATION_REVERSE,
    TBOX_STYLE_ANIMATION_ALTERNATE,
    TBOX_STYLE_ANIMATION_ALTERNATE_REVERSE,
} tbox_style_animation_direction;

/* One `animation` entry; `name` "" is `none`. The Orchestration layer
 * runs it against the matching @keyframes rule. */
typedef struct tbox_style_animation {
    char name[64];
    double duration, delay; /* seconds */
    tbox_style_easing easing;
    double iterations; /* INFINITY for `infinite` */
    tbox_style_animation_direction direction;
    bool fill_forwards, fill_backwards;
    bool paused;
} tbox_style_animation;

#define TBOX_STYLE_MAX_SHADOWS 4

/* One `box-shadow`/`text-shadow` entry; color alpha 0 paints nothing. */
typedef struct tbox_style_shadow {
    double offset_x, offset_y, blur, spread;
    tbox_css_rgba color;
    bool inset; /* box-shadow only */
} tbox_style_shadow;

/* `filter`/`backdrop-filter` as the ordered list of what they do:
 * consecutive color functions folded into one 4x5 matrix (same layout as
 * tbox_style.filter_matrix), blur() and drop-shadow(). */
typedef enum tbox_style_filter_kind {
    TBOX_STYLE_FILTER_MATRIX,
    TBOX_STYLE_FILTER_BLUR,        /* radius: the Gaussian's standard deviation, px */
    TBOX_STYLE_FILTER_DROP_SHADOW, /* shadow (offset, blur, color) */
} tbox_style_filter_kind;

typedef struct tbox_style_filter_op {
    tbox_style_filter_kind kind;
    double matrix[20];
    double radius;
    tbox_style_shadow shadow;
} tbox_style_filter_op;

#define TBOX_STYLE_MAX_FILTERS 6

typedef struct tbox_style_filter_list {
    tbox_style_filter_op ops[TBOX_STYLE_MAX_FILTERS];
    size_t count;
    bool spreads; /* some blur() or drop-shadow(): needs a compositing layer (filter) */
} tbox_style_filter_list;

typedef enum tbox_style_background_origin {
    TBOX_STYLE_BACKGROUND_ORIGIN_PADDING_BOX, /* initial */
    TBOX_STYLE_BACKGROUND_ORIGIN_BORDER_BOX,
    TBOX_STYLE_BACKGROUND_ORIGIN_CONTENT_BOX,
} tbox_style_background_origin;

typedef enum tbox_style_scrollbar_width {
    TBOX_STYLE_SCROLLBAR_WIDTH_AUTO, /* initial */
    TBOX_STYLE_SCROLLBAR_WIDTH_THIN,
    TBOX_STYLE_SCROLLBAR_WIDTH_NONE, /* still scrolls, no bar painted */
} tbox_style_scrollbar_width;

/* `overscroll-behavior` on the vertical axis (the only scrolling axis):
 * whether a wheel scroll that hits this box's limit chains to an ancestor. */
typedef enum tbox_style_font_variant_position {
    TBOX_STYLE_FONT_VARIANT_POSITION_NORMAL, /* initial */
    TBOX_STYLE_FONT_VARIANT_POSITION_SUB,
    TBOX_STYLE_FONT_VARIANT_POSITION_SUPER,
} tbox_style_font_variant_position;

typedef enum tbox_style_overscroll {
    TBOX_STYLE_OVERSCROLL_AUTO, /* initial: chain to the ancestor */
    TBOX_STYLE_OVERSCROLL_CONTAIN,
    TBOX_STYLE_OVERSCROLL_NONE, /* same as contain: there is no bounce effect */
} tbox_style_overscroll;

typedef enum tbox_style_clip_path_kind {
    TBOX_STYLE_CLIP_PATH_NONE, /* initial */
    TBOX_STYLE_CLIP_PATH_INSET,
    TBOX_STYLE_CLIP_PATH_CIRCLE,
    TBOX_STYLE_CLIP_PATH_ELLIPSE,
    TBOX_STYLE_CLIP_PATH_POLYGON,
} tbox_style_clip_path_kind;

#define TBOX_STYLE_MAX_POLYGON_POINTS 32

/* `clip-path` basic shapes over the border box: inset(<1-4 lengths>
 * [round <radius>]), circle([<r>] [at <position>]), ellipse([<rx> <ry>]
 * [at <position>]), xywh(x y width height [round <radius>]), and
 * rect(top right bottom left [round <radius>]) converted to inset().
 * polygon([nonzero | evenodd,] x y, ...) has up to 32 vertices.
 * A radius left AUTO is `closest-side`. */
typedef struct tbox_style_clip_path {
    tbox_style_clip_path_kind kind;
    tbox_style_length inset[4];      /* top right bottom left */
    double round_h[4], round_v[4];   /* inset() corner radii, px */
    tbox_style_length radius[2];     /* circle: [0]; ellipse: rx, ry */
    tbox_style_length center[2];     /* initial 50% 50% */
    double round_h_percent[4], round_v_percent[4]; /* radii, % of reference box */
    tbox_style_length points[TBOX_STYLE_MAX_POLYGON_POINTS][2]; /* polygon x/y */
    size_t point_count;
    bool evenodd; /* polygon fill rule; false = nonzero */
} tbox_style_clip_path;

/* `float` (CSS 2.1 section 9.5), with the logical inline-start/-end
 * already mapped through the containing block's `direction`. */
typedef enum tbox_style_float {
    TBOX_STYLE_FLOAT_NONE, /* initial */
    TBOX_STYLE_FLOAT_LEFT,
    TBOX_STYLE_FLOAT_RIGHT,
} tbox_style_float;

/* `clear`, logical values mapped like `float`. */
typedef enum tbox_style_clear {
    TBOX_STYLE_CLEAR_NONE, /* initial */
    TBOX_STYLE_CLEAR_LEFT,
    TBOX_STYLE_CLEAR_RIGHT,
    TBOX_STYLE_CLEAR_BOTH,
} tbox_style_clear;

/* The reference box of `shape-outside`. */
typedef enum tbox_style_shape_box {
    TBOX_STYLE_SHAPE_BOX_MARGIN, /* initial */
    TBOX_STYLE_SHAPE_BOX_BORDER,
    TBOX_STYLE_SHAPE_BOX_PADDING,
    TBOX_STYLE_SHAPE_BOX_CONTENT,
} tbox_style_shape_box;

typedef enum tbox_style_shape_outside_kind {
    TBOX_STYLE_SHAPE_OUTSIDE_NONE,  /* initial: the float's margin box */
    TBOX_STYLE_SHAPE_OUTSIDE_BOX,   /* a <shape-box> alone (its rounded corners) */
    TBOX_STYLE_SHAPE_OUTSIDE_SHAPE, /* a basic shape in `box` */
    TBOX_STYLE_SHAPE_OUTSIDE_IMAGE, /* url(): the alpha of `image` over the content box */
} tbox_style_shape_outside_kind;

/* `shape-outside` (CSS Shapes 1): the area inline content wraps around a
 * float. `shape` reuses clip-path's basic shapes (its kind is never NONE
 * for SHAPE). */
typedef struct tbox_style_shape_outside {
    tbox_style_shape_outside_kind kind;
    tbox_style_shape_box box;
    tbox_style_clip_path shape;
    char image[256];
} tbox_style_shape_outside;
/* Motion Path 1. Path data is copied, like image URLs and polygon vertices;
 * oversized/invalid declarations are ignored atomically. */
#define TBOX_STYLE_MAX_OFFSET_PATH_DATA 4096

typedef enum tbox_style_offset_path_kind {
    TBOX_STYLE_OFFSET_PATH_NONE,
    TBOX_STYLE_OFFSET_PATH_SVG,
    TBOX_STYLE_OFFSET_PATH_SHAPE,
    TBOX_STYLE_OFFSET_PATH_RAY,
    TBOX_STYLE_OFFSET_PATH_BOX,
} tbox_style_offset_path_kind;

typedef enum tbox_style_coord_box {
    TBOX_STYLE_COORD_BORDER_BOX,
    TBOX_STYLE_COORD_PADDING_BOX,
    TBOX_STYLE_COORD_CONTENT_BOX,
    TBOX_STYLE_COORD_MARGIN_BOX,
} tbox_style_coord_box;

typedef struct tbox_style_offset_path {
    tbox_style_offset_path_kind kind;
    tbox_style_coord_box coord_box;
    bool has_position;
    union {
        char data[TBOX_STYLE_MAX_OFFSET_PATH_DATA];
        tbox_style_clip_path shape;
        struct {
            double angle;
            unsigned char size; /* closest-side/corner, farthest-side/corner, sides */
            bool contain;
            tbox_style_length position[2];
        } ray;
    } value;
} tbox_style_offset_path;

typedef struct tbox_style_offset_position {
    /* 0 = <position>, 1 = auto, 2 = normal (offset-position only). */
    unsigned char mode;
    tbox_style_length position[2];
} tbox_style_offset_position;

typedef struct tbox_style_offset_rotate {
    bool auto_rotate;
    double angle; /* reverse is auto + 180deg */
} tbox_style_offset_rotate;

typedef enum tbox_style_background_repeat {
    TBOX_STYLE_BACKGROUND_REPEAT_NO_REPEAT,
    TBOX_STYLE_BACKGROUND_REPEAT_REPEAT,
    TBOX_STYLE_BACKGROUND_REPEAT_SPACE,
    TBOX_STYLE_BACKGROUND_REPEAT_ROUND,
} tbox_style_background_repeat;

/* One background image layer beyond the first (see
 * tbox_style.background_layers). */
/* Compositing and Blending 1's blend modes (`background-blend-mode`). */
typedef enum tbox_style_blend_mode {
    TBOX_STYLE_BLEND_NORMAL, /* initial */
    TBOX_STYLE_BLEND_MULTIPLY,
    TBOX_STYLE_BLEND_SCREEN,
    TBOX_STYLE_BLEND_OVERLAY,
    TBOX_STYLE_BLEND_DARKEN,
    TBOX_STYLE_BLEND_LIGHTEN,
    TBOX_STYLE_BLEND_COLOR_DODGE,
    TBOX_STYLE_BLEND_COLOR_BURN,
    TBOX_STYLE_BLEND_HARD_LIGHT,
    TBOX_STYLE_BLEND_SOFT_LIGHT,
    TBOX_STYLE_BLEND_DIFFERENCE,
    TBOX_STYLE_BLEND_EXCLUSION,
    TBOX_STYLE_BLEND_HUE,
    TBOX_STYLE_BLEND_SATURATION,
    TBOX_STYLE_BLEND_COLOR,
    TBOX_STYLE_BLEND_LUMINOSITY,
} tbox_style_blend_mode;

typedef struct tbox_style_background_layer {
    char image[256];
    tbox_style_gradient gradient;
    tbox_style_background_size_kind size_kind;
    tbox_style_length size[2];
    tbox_style_length position[2];
    bool repeat_x, repeat_y;
    tbox_style_background_repeat repeat_mode_x, repeat_mode_y;
    bool attachment_fixed;
    tbox_style_blend_mode blend_mode;
} tbox_style_background_layer;

#define TBOX_STYLE_MAX_BACKGROUND_LAYERS 4

/* Mask layers are listed front to back, like background images. */
typedef enum tbox_style_mask_composite {
    TBOX_STYLE_MASK_ADD,
    TBOX_STYLE_MASK_SUBTRACT,
    TBOX_STYLE_MASK_INTERSECT,
    TBOX_STYLE_MASK_EXCLUDE,
} tbox_style_mask_composite;

typedef struct tbox_style_mask_layer {
    tbox_style_background_layer source;
    tbox_style_background_origin origin;
    tbox_style_background_clip clip;
    tbox_style_mask_composite composite;
    bool luminance;
    bool no_clip;
} tbox_style_mask_layer;

/* The second and later comma-separated background layers, out of line
 * (see tbox_style.background_layers). */
typedef struct tbox_style_background_layers {
    tbox_style_background_layer layers[TBOX_STYLE_MAX_BACKGROUND_LAYERS - 1];
} tbox_style_background_layers;

/* `mask` and its longhands, out of line (see tbox_style.masks). */
typedef struct tbox_style_masks {
    size_t count; /* layers in use, front to back */
    tbox_style_mask_layer layers[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
} tbox_style_masks;

typedef enum tbox_style_reflect_direction {
    TBOX_STYLE_REFLECT_NONE,
    TBOX_STYLE_REFLECT_ABOVE,
    TBOX_STYLE_REFLECT_BELOW,
    TBOX_STYLE_REFLECT_LEFT,
    TBOX_STYLE_REFLECT_RIGHT,
} tbox_style_reflect_direction;

typedef struct tbox_style_reflection {
    tbox_style_reflect_direction direction;
    char image[256];
    tbox_style_length offset;
    tbox_style_gradient gradient;
} tbox_style_reflection;

/* One `border-image-slice`/`-width`/`-outset` side. NUMBER: image pixels
 * (slice) or a multiple of the side's border-width (width, outset);
 * LENGTH: `length`, a percentage of the image (slice) or of the border
 * image area (width); AUTO: the sliced image's own size (width only). */
typedef enum tbox_style_border_image_kind {
    TBOX_STYLE_BORDER_IMAGE_NUMBER,
    TBOX_STYLE_BORDER_IMAGE_LENGTH,
    TBOX_STYLE_BORDER_IMAGE_AUTO,
} tbox_style_border_image_kind;

typedef struct tbox_style_border_image_value {
    tbox_style_border_image_kind kind;
    double number;
    tbox_style_length length;
} tbox_style_border_image_value;

typedef enum tbox_style_border_image_repeat {
    TBOX_STYLE_BORDER_IMAGE_STRETCH, /* initial */
    TBOX_STYLE_BORDER_IMAGE_REPEAT,
    TBOX_STYLE_BORDER_IMAGE_ROUND,
    TBOX_STYLE_BORDER_IMAGE_SPACE,
} tbox_style_border_image_repeat;

/* `border-image` (Backgrounds 3 section 6): the source (a url() image or a
 * gradient, sized as the border image area) is cut into nine slices
 * drawn into the border and, with `fill`, the middle. Sides are top,
 * right, bottom, left; repeat[0] is horizontal (top/bottom edges),
 * repeat[1] vertical. */
typedef struct tbox_style_border_image {
    char image[256];
    tbox_style_gradient gradient;
    tbox_style_border_image_value slice[4];  /* initial 100% */
    bool fill;
    tbox_style_border_image_value width[4];  /* initial 1 (the border width) */
    tbox_style_border_image_value outset[4]; /* initial 0 */
    tbox_style_border_image_repeat repeat[2];
} tbox_style_border_image;

/* Internal parts of form controls, styled from the document through
 * pseudo-elements named after the CSS Form Control Styling draft
 * (`input[type=range]::slider-thumb`, `select:focus::picker-icon`). The
 * comment on each value lists the elements that have it. */
typedef enum tbox_style_part {
    TBOX_STYLE_PART_SLIDER_TRACK,         /* ::slider-track: range, progress, meter */
    TBOX_STYLE_PART_SLIDER_FILL,          /* ::slider-fill: range, progress, meter */
    TBOX_STYLE_PART_SLIDER_THUMB,         /* ::slider-thumb: range */
    TBOX_STYLE_PART_PICKER_ICON,          /* ::picker-icon: select */
    TBOX_STYLE_PART_PICKER,               /* ::picker(select): select's open list box */
    TBOX_STYLE_PART_CHECKMARK,            /* ::checkmark: checkbox, radio */
    TBOX_STYLE_PART_FILE_SELECTOR_BUTTON, /* ::file-selector-button: file */
    TBOX_STYLE_PART_CLEAR_ICON,           /* ::clear-icon: search */
    TBOX_STYLE_PART_STEP_CONTROL,         /* ::step-control: number */
    TBOX_STYLE_PART_STEP_UP,              /* ::step-up: number */
    TBOX_STYLE_PART_STEP_DOWN,            /* ::step-down: number */
    TBOX_STYLE_PART_COLOR_SWATCH,         /* ::color-swatch: color */
    TBOX_STYLE_PART_SELECTION,            /* ::selection: text inputs, textarea */
    /* The scrollbars of an `overflow: auto/scroll` box (no standard
     * names exist, hence the -tbox- prefix). The thumb is resolved three
     * times: plain, with :hover (pointer on it) and with :active (dragged,
     * hover included). */
    TBOX_STYLE_PART_SCROLLBAR_TRACK,        /* ::-tbox-scrollbar-track */
    TBOX_STYLE_PART_SCROLLBAR_THUMB,        /* ::-tbox-scrollbar-thumb */
    TBOX_STYLE_PART_SCROLLBAR_THUMB_HOVER,  /* ::-tbox-scrollbar-thumb:hover */
    TBOX_STYLE_PART_SCROLLBAR_THUMB_ACTIVE, /* ::-tbox-scrollbar-thumb:active */
    /* The `resize` handle in the end-bottom corner of a box the user may
     * resize: width/height size it, color draws its grip lines,
     * background/border/radius box it. */
    TBOX_STYLE_PART_RESIZER,                /* ::-tbox-resizer */
    TBOX_STYLE_PART_COUNT,
} tbox_style_part;

/* The properties a control part honors, resolved like a child element of
 * the control (so `color` inherits from it). Like ::marker, only these
 * fields are kept, not a whole tbox_style. */
typedef struct tbox_style_part_style {
    tbox_style_length width, height; /* AUTO: the control's built-in size */
    tbox_css_rgba color;
    tbox_css_rgba background_color;
    double border_widths[4];         /* top right bottom left, px; 0 where border-style is none */
    tbox_css_rgba border_colors[4];
    double border_radii[4];          /* top-left top-right bottom-right bottom-left, px */
    double border_radii_percent[4];  /* added to border_radii, % of the part's shorter side */
    tbox_style_length margin[4];     /* top right bottom left; the scrollbar thumb's inset in its track */
    tbox_style_length min_height;    /* the scrollbar thumb's shortest length; AUTO: built-in */
    /* Whether a stylesheet (UA included) declared `color` /
     * `background-color` for the part: undeclared ones fall back to the
     * control's built-in color (accent-color for fills and marks), even
     * when inherited `color` has a value. */
    bool color_declared;
    bool background_declared;
    tbox_style_length min_width;     /* horizontal scrollbar thumb's shortest length; AUTO: built-in */
} tbox_style_part_style;

typedef enum tbox_style_caption_side {
    TBOX_STYLE_CAPTION_TOP,
    TBOX_STYLE_CAPTION_BOTTOM,
} tbox_style_caption_side;

/* Grid declarations own their text, including after standalone resolution.
 * Empty track/area lists mean none; empty auto-track lists mean auto.
 * Overlong declarations are ignored rather than truncated. */
#define TBOX_STYLE_GRID_TEXT_SIZE 1024

typedef struct tbox_style_grid_units {
    double font_size, root_font_size, viewport_width, viewport_height;
} tbox_style_grid_units;

/* The grid track lists and areas as declared text (parsed again by the
 * layout, which knows the container), out of line (see
 * tbox_style.grid_templates). "" is none/auto. */
typedef struct tbox_style_grid_templates {
    char grid_template_columns[TBOX_STYLE_GRID_TEXT_SIZE];
    char grid_template_rows[TBOX_STYLE_GRID_TEXT_SIZE];
    char grid_template_areas[TBOX_STYLE_GRID_TEXT_SIZE];
    char grid_auto_columns[256], grid_auto_rows[256];
    /* The units each of them was declared in: template columns/rows,
     * auto columns/rows. */
    tbox_style_grid_units grid_units[4];
} tbox_style_grid_templates;

#define TBOX_STYLE_GRID_NAME_SIZE 64

typedef struct tbox_style_grid_line {
    int number; /* 0 = auto; signed line number or positive span count */
    bool span;
    char name[TBOX_STYLE_GRID_NAME_SIZE];
} tbox_style_grid_line;
typedef enum tbox_style_column_fill {
    TBOX_STYLE_COLUMN_FILL_BALANCE,
    TBOX_STYLE_COLUMN_FILL_AUTO,
    TBOX_STYLE_COLUMN_FILL_BALANCE_ALL,
} tbox_style_column_fill;

typedef enum tbox_style_column_break {
    TBOX_STYLE_COLUMN_BREAK_AUTO,
    TBOX_STYLE_COLUMN_BREAK_AVOID,
    TBOX_STYLE_COLUMN_BREAK_COLUMN,
} tbox_style_column_break;

enum {
    TBOX_STYLE_HANG_FIRST = 1u,
    TBOX_STYLE_HANG_LAST = 2u,
    TBOX_STYLE_HANG_FORCE_END = 4u,
    TBOX_STYLE_HANG_ALLOW_END = 8u
};

/* Basic SVG paint. Length percentages resolve against the SVG viewport's
 * normalized diagonal. NULL svg_paint uses tbox_style_svg_paint_of defaults. */
#define TBOX_STYLE_MAX_SVG_DASHES 32
typedef enum tbox_style_svg_color_kind {
    TBOX_STYLE_SVG_COLOR, TBOX_STYLE_SVG_NONE, TBOX_STYLE_SVG_CURRENT_COLOR
} tbox_style_svg_color_kind;
typedef struct tbox_style_svg_color {
    tbox_css_rgba color;
    tbox_style_svg_color_kind kind;
} tbox_style_svg_color;
typedef struct tbox_style_svg_paint {
    tbox_style_svg_color fill, stroke;
    tbox_style_length width, dashoffset;
    tbox_style_length dashes[TBOX_STYLE_MAX_SVG_DASHES];
    size_t dash_count;
    double fill_opacity, stroke_opacity, miterlimit;
    unsigned linecap, linejoin; /* butt/round/square; miter/round/bevel */
    bool evenodd;
} tbox_style_svg_paint;
struct tbox_svg_node;

/* `scroll-margin` (on the revealed element) and `scroll-padding` (on the
 * scroll container) of a style, kept out of line
 * (tbox_style_scroll_spacing_of): top right bottom left, not inheritable,
 * initial 0px; used when focus scrolls an element into view.
 * scroll-padding AUTO counts as 0. */
typedef struct tbox_style_scroll_spacing {
    tbox_style_length scroll_margin[4], scroll_padding[4];
} tbox_style_scroll_spacing;

/* What a list item's `::marker` changes in its marker: color, font, and a
 * `content` string replacing the marker text. */
typedef struct tbox_style_marker_overrides {
    tbox_css_rgba color;
    double font_size;
    int font_weight;
    bool italic;
    char font_family[TBOX_FONT_FAMILY_CAPACITY];
    bool has_content;
    char content[32];
} tbox_style_marker_overrides;

/* A grid item's `grid-row-*`/`grid-column-*` lines, kept out of line
 * (tbox_style_grid_placement_of); not inheritable, initial auto. */
typedef struct tbox_style_grid_placement {
    tbox_style_grid_line grid_row_start, grid_row_end;
    tbox_style_grid_line grid_column_start, grid_column_end;
} tbox_style_grid_placement;

/* The rarely set OpenType settings of a style, kept out of line
 * (tbox_style_font_settings_of); inheritable. */
typedef struct tbox_style_font_settings {
    tbox_font_feature_settings font_feature_settings;
    char font_palette[64]; /* empty = normal; retained, no color glyph raster */
} tbox_style_font_settings;

/* `transform` and the motion-path positions of a style, kept out of line
 * (tbox_style_transforms_of); not inheritable. */
typedef struct tbox_style_transforms {
    /* `transform`: up to TBOX_STYLE_MAX_TRANSFORMS functions, in order;
     * all NONE is `none`. */
    tbox_style_transform_function functions[TBOX_STYLE_MAX_TRANSFORMS];
    tbox_style_offset_position offset_position, offset_anchor; /* initial normal, auto */
} tbox_style_transforms;

/* The image of a style's first background layer, kept out of line
 * (tbox_style_background_source_of); not inheritable. */
typedef struct tbox_style_background_source {
    /* `background-image: url(...)`, resolved by the image cache like an
     * <img> src; "" is none. A gradient, when present, is painted
     * instead. */
    char image[256];
    tbox_style_gradient gradient;
} tbox_style_background_source;

/* The list and marker images of a style, kept out of line
 * (tbox_style_markers_of): inheritable, "" is none. */
typedef struct tbox_style_markers {
    char list_style_image[256];  /* `list-style-image: url()` */
    char list_style_custom[256]; /* custom list-style-type: name, quoted string or symbols() */
    char marker_urls[3][256];    /* SVG marker-start/mid/end; no drawing effect */
} tbox_style_markers;

/* The `transition` and `animation` lists of a style, kept out of line
 * (tbox_style_animation_lists_of). Not inheritable. */
typedef struct tbox_style_animation_lists {
    /* `transition` (shorthand and longhands), in declaration order; when
     * several entries name a property the last one wins (see
     * tbox_style_transition_find). */
    tbox_style_transition transitions[TBOX_STYLE_MAX_TRANSITIONS];
    size_t transition_count;
    /* `animation` (shorthand and longhands), paired by index like the
     * transition lists. */
    tbox_style_animation animations[TBOX_STYLE_MAX_ANIMATIONS];
    size_t animation_count;
} tbox_style_animation_lists;

typedef struct tbox_style {
    const tbox_style_svg_paint *svg_paint; /* shared immutable, frame arena */
    const struct tbox_svg_node *svg; /* internal prepared inline SVG scene */
    /* Initial value in v0 is TBOX_STYLE_DISPLAY_BLOCK, NOT CSS2.1's
     * spec-correct `inline` -- a deliberate v0 simplification, since there
     * is no user-agent stylesheet yet to make e.g. <span> default to
     * inline while <div> defaults to block; every element defaults to
     * block until `display` is taught to read a per-tag table. See
     * docs/dev/historico.md's Style section. */
    tbox_style_display display;
    /* 0 for a real element; 1 for a ::before box, 2 for ::after -- its
     * style table entry's node is a synthetic element (tag "::before" /
     * "::after", one TEXT child with the generated text) that only
     * tbox_layout_build links into the tree, while it lays out.
     * 3 is a ::first-letter box made only by Layout (never a table entry). */
    unsigned char generated;
    tbox_style_overflow_y overflow_y;             /* initial: visible; auto scrolls, auto/hidden clip */
    tbox_style_overflow overflow_x;               /* initial: visible; auto/hidden clip horizontally, auto scrolls */
    tbox_style_box_sizing box_sizing;             /* initial: content-box */
    bool visibility_hidden;                       /* inheritable; hidden keeps layout */
    bool visibility_collapse;                     /* `collapse`: table rows/columns take no room; elsewhere as hidden */
    tbox_style_text_overflow text_overflow;       /* clip or ellipsis; not inheritable */
    char text_overflow_string[16];                /* `text-overflow: "<string>"` (as ELLIPSIS with this mark); "" is the ellipsis */
    bool display_list_item;                       /* `display: list-item`: a block with a list marker */
    tbox_style_white_space white_space;           /* inheritable; initial AUTO; also set by white-space-collapse/text-wrap(-mode) */
    bool text_wrap_balance;                       /* inheritable; `text-wrap: balance` evens out line lengths */
    bool overflow_wrap_break_word;                /* inheritable; normal by default */
    bool overflow_wrap_anywhere;                  /* inheritable; emergency breaks count for min-content */
    bool word_break_all;                          /* inheritable; `word-break: break-all` */
    bool word_break_keep_all;                     /* inheritable; `keep-all`: no breaks inside CJK runs either */
    bool line_break_anywhere;                     /* inheritable; `line-break: anywhere`, breaks like break-all */
    bool hyphens_none;                            /* inheritable; `hyphens: none` ignores soft hyphens (manual/auto use them) */
    char hyphenate_character[16];                 /* inheritable; shown at a hyphenation break; "" is auto ("-") */
    double tab_size;                              /* inheritable; a number of spaces, or px when tab_size_length; initial 8 */
    bool tab_size_length;
    bool list_style_inside;                       /* inheritable; `list-style-position: inside` */
    const tbox_style_markers *markers;            /* inheritable; out of line; tbox_style_markers_of */
    /* `::marker` overrides, out of line (only through
     * tbox_style_resolve_tree, which resolves the pseudo-element of list
     * items); NULL when the item has none. */
    const tbox_style_marker_overrides *marker;
    /* Form-control parts, only through tbox_style_resolve_tree and only
     * for the elements that have each part; NULL otherwise. */
    const tbox_style_part_style *parts[TBOX_STYLE_PART_COUNT];
    /* ::placeholder text style, borrowed from the frame arena; NULL when
     * the control has no nonempty placeholder. Does not size the control. */
    const struct tbox_style *placeholder_style;
    tbox_style_user_select user_select;           /* not inheritable (CSS computes from the parent for auto) */
    tbox_style_cursor cursor;                     /* inheritable */
    double aspect_ratio;                          /* width / height; 0 is `auto` */
    int line_clamp;                               /* `line-clamp`/`-webkit-line-clamp`: max lines, 0 is none */
    tbox_style_text_transform text_transform;     /* inheritable; initial NONE */
    tbox_style_list_style_type list_style_type;   /* inheritable */
    const tbox_style_counter_styles *counter_styles; /* frame arena; shared registry */
    bool pointer_events_none;                     /* inheritable; auto by default */
    tbox_style_length width, height;              /* also inline-size/block-size in horizontal LTR; initial: AUTO */
    tbox_style_size_keyword width_keyword;        /* min-/max-/fit-content; `width` is then AUTO */
    tbox_style_size_keyword height_keyword;       /* same; heights are content-sized anyway, so these act as auto */
    tbox_style_length min_width, max_width;       /* also min/max-inline-size; AUTO means no constraint */
    tbox_style_length min_height, max_height;     /* also min/max-block-size; AUTO means no constraint */
    tbox_style_length margin[4];                  /* top right bottom left; initial: 0px each */
    tbox_style_length padding[4];                 /* top right bottom left; initial: 0px each */
    const tbox_style_scroll_spacing *scroll_spacing; /* out of line; tbox_style_scroll_spacing_of */
    tbox_style_length text_indent;                /* inheritable; first line, px or %; initial 0px */
    bool text_indent_hanging;                     /* inheritable; every line but the first is indented */
    bool text_indent_each_line;                   /* inheritable; also lines after a forced break */
    double word_spacing;                          /* inheritable; px; initial 0 */
    double letter_spacing;                        /* inheritable; px; initial 0 */
    double initial_letter_size;                  /* non-inherited; 0 is normal, otherwise >= 1 lines */
    int initial_letter_sink;                     /* baseline on this line (>= 1) */
    unsigned hanging_punctuation;                /* inherited; TBOX_STYLE_HANG_* bits */
    const struct tbox_style *first_letter;        /* ::first-letter style, owned by the style table arena */
    tbox_style_line_height_kind line_height_kind; /* inheritable */
    double line_height_value;                     /* multiplier or absolute px */
    tbox_css_rgba color;                          /* inheritable; initial (no parent): opaque black */
    tbox_css_rgba background_color;               /* not inheritable; initial: transparent, i.e. {0, 0, 0, 0} */
    tbox_style_background_clip background_clip;    /* initial: border-box */
    /* The first layer's `background-image`, out of line;
     * tbox_style_background_source_of. */
    const tbox_style_background_source *background_source;
    tbox_style_background_size_kind background_size_kind;
    tbox_style_length background_size[2];          /* width, height; AUTO keeps the intrinsic size/ratio */
    tbox_style_length background_position[2];      /* percent of the free space or px from the left/top; initial 0% 0% */
    bool background_repeat_x, background_repeat_y; /* compatibility flags: mode != NO_REPEAT */
    tbox_style_background_repeat background_repeat_mode_x, background_repeat_mode_y;
    bool background_attachment_fixed;
    tbox_style_background_origin background_origin; /* the area background-position/size refer to */
    /* `background-blend-mode` of the first layer (the others' are in
     * background_layers); not inheritable. */
    tbox_style_blend_mode background_blend_mode;
    /* Comma-separated layers: the fields above are the first (topmost)
     * one, layers[i] of tbox_style_background_layers_of the (i + 2)-th
     * (out of line, NULL for a single layer); background_layer_count
     * counts them all (0 or 1 for a single layer). */
    const tbox_style_background_layers *background_layers;
    size_t background_layer_count;
    /* always absolute px, never a tbox_style_length -- unlike
     * width/height (PERCENT deferred to the Layout Tree, whose containing
     * block doesn't exist yet at Style-resolve time), font-size in em/%
     * resolves against the parent's already-resolved font_size right here,
     * since tbox_style_resolve_tree's top-down walk guarantees that value
     * is available (same ordering that already supports `color`
     * inheritance). Initial value (no parent): 16px, the same default
     * already used by Fonte/Texto since v0. */
    double font_size;
    /* The root element's font size, which `rem` is relative to: the
     * parent's value, or this element's own font_size with no parent. */
    double root_font_size;
    /* Only the bold/not-bold axis: bold/600-900 versus normal/100-500.
     * Inheritable like `color`; initial value (no parent): false. */
    bool font_weight_bold;
    /* The numeric weight, 1..1000 (normal 400, bold 700); font_weight_bold
     * is font_weight >= 600. bolder/lighter follow CSS's relative table. */
    int font_weight;
    /* `font-stretch` as a percentage (normal 100, condensed 75, ...). */
    double font_stretch;
    /* `font-variant: small-caps` (and `font-variant-caps`): lowercase
     * letters render as smaller capitals. Inheritable. */
    bool font_small_caps;
    /* `font-variant-position`, inheritable. Without OpenType features it
     * is synthesized: where it changes, font-size shrinks like `smaller`;
     * text with vertical-align: baseline is moved as by sub/super. */
    tbox_style_font_variant_position font_variant_position;
    /* `font-synthesis` (inheritable): true turns off one of the two
     * syntheses tbox does (small-caps, sub/super). Weight and style are
     * never synthesized. */
    bool font_synthesis_no_small_caps, font_synthesis_no_position;
    /* `font-kerning`: auto/normal apply the font's kerning pairs (the
     * initial value auto does), none disables them. Inheritable. */
    bool font_kerning_none;
    /* Inherited OpenType selection, independent of the shaping backend;
     * font-feature-settings and font-palette are out of line
     * (tbox_style_font_settings_of). */
    const tbox_style_font_settings *font_settings;
    uint32_t font_variant_ligatures;
    uint32_t font_variant_numeric;
    uint32_t font_variant_east_asian;
    bool font_variant_alternates;
    uint32_t font_language_override;
    /* `font-size-adjust` (inheritable): the wanted x-height as a fraction
     * of font-size; 0 is `none`. Layout scales the face's size so its
     * x-height matches; `em` keeps using font_size. */
    double font_size_adjust;
    /* `border` shorthand (width + style + color, order-free, each
     * optional -- only `solid` is ever painted). Not inheritable, same
     * treatment as `width`/`background-color`: always cascade-or-initial,
     * never looks at the parent. See docs/dev/historico.md's v4 Style section. */
    double border_width;                  /* px; initial 0.0; thin/medium/thick = 1/3/5px */
    tbox_style_border_style border_style; /* initial NONE */
    tbox_css_rgba border_color;           /* initial: current text color */
    /* Per-side borders (top, right, bottom, left), always filled by
     * tbox_style_resolve. When the four sides agree, border_per_side is
     * false and the uniform fields above carry the same values; otherwise
     * it is true and the uniform fields hold the top side. A hand-built
     * style may set only the uniform fields and leave border_per_side
     * false. Read borders through tbox_style_border_side_width/_color. */
    double border_widths[4];
    tbox_style_border_style border_styles[4];
    tbox_css_rgba border_colors[4];
    bool border_per_side;
    double outline_width;                  /* px; initial 3 (medium); style NONE means no paint */
    tbox_style_border_style outline_style; /* none or solid */
    tbox_css_rgba outline_color;           /* initial: current text color */
    double outline_offset;                 /* px; may be negative; initial 0 */
    /* `position: relative` + offsets. Not inheritable. */
    tbox_style_position position; /* initial STATIC */
    tbox_style_length offset[4];  /* top right bottom left; initial: AUTO, same type as margin/padding */
    /* `z-index` on positioned boxes: painted in increasing order among
     * the positioned descendants of the nearest stacking parent. */
    int z_index;
    bool z_index_auto; /* initial true */
    /* The `translate` property, percentages of the border box. With
     * `rotate`, `scale` and `transform` it makes the element's transform
     * (tbox_style_transform_matrix), applied in that order. */
    tbox_style_length translate_x, translate_y;
    /* `rotate`: `rotate_angle` degrees around the axis (x, y, z); a zero
     * axis means z. 0 degrees is `none`. */
    double rotate_axis[3], rotate_angle;
    /* `scale`: has_scale false is `none` (1 1). */
    bool has_scale;
    double scale[2];
    const tbox_style_offset_path *offset_path; /* out of line; tbox_style_offset_path_of */
    tbox_style_length offset_distance;
    tbox_style_offset_rotate offset_rotate;
    /* `transform`, `offset-position` and `offset-anchor`, out of line;
     * tbox_style_transforms_of. */
    const tbox_style_transforms *transforms;
    /* `transform-origin` x and y, from the border box's top-left;
     * initial 50% 50% (the z value is ignored). */
    tbox_style_length transform_origin[2];
    /* `text-align`. Inheritable, same mechanism as `color`/
     * `font_weight_bold` above (herda do pai já resolvido se não
     * declarado/reconhecido; `LEFT` -- o valor inicial -- sem pai). */
    tbox_style_text_align text_align;
    /* text_align came from `start` (1) or `end` (2), the initial value
     * being `start`; 0 for a physical value. Inherited with it, so a
     * descendant with another direction resolves it again. */
    unsigned char text_align_logical;
    /* `direction: rtl` (inheritable; initial ltr). Flips the inline-start/
     * -end mapping of logical properties, `text-align: start/end` and the
     * main axis of `flex-direction: row`, and is the base direction of a
     * block's bidi paragraphs (docs/09-texto-e-fontes.md, "Texto
     * bidirecional"). */
    bool direction_rtl;
    /* `writing-mode` and `text-orientation` (inheritable; initial
     * horizontal-tb and mixed) and `text-combine-upright: all` (not
     * inherited): see docs/08-layout-e-pintura.md, "Escrita vertical".
     * Logical properties already map to physical sides through them. */
    tbox_style_writing_mode writing_mode;
    tbox_style_text_orientation text_orientation;
    bool text_combine_upright;
    /* Not CSS: the frame Layout remapped this style into (its physical
     * sides and sizes turned into the frame's), NONE for every style the
     * Style layer resolves. See tbox_style_frame. */
    tbox_style_frame layout_frame;
    /* `unicode-bidi` (not inherited; initial normal). The HTML `dir`
     * attribute, <bdi> and <bdo> give a user-agent value below any CSS. */
    tbox_style_unicode_bidi unicode_bidi;
    tbox_style_text_align_last text_align_last; /* inheritable */
    bool text_justify_none; /* inheritable; `text-justify: none` leaves justified lines at the start */
    /* `font-family`. Fixed buffer, NOT a tbox_string_view -- every
     * field of tbox_style is copied by value, pointing at no external memory;
     * a view would dangle for the synthetic `style=""` stylesheet (v9),
     * created and destroyed entirely inside tbox_css_cascade_resolve (see
     * docs/dev/historico.md's v12 Style section). Inheritable, same mechanism as
     * `color` above. `""` = no override anywhere in the inheritance chain --
     * the initial value. */
    char font_family[TBOX_FONT_FAMILY_CAPACITY];
    /* The x-height and the advance of "0" of that family's face, as
     * fractions of the font size: what `ex` and `ch` resolve against.
     * Measured through tbox_style_font_metrics where the family changes,
     * inherited otherwise; 0 = unmeasured (CSS's 0.5em fallback). */
    double ex_ratio, ch_ratio;
    /* font_size derives from a keyword (the initial medium, small, ...,
     * and em/% of such a size): it follows the generic monospace family's
     * smaller medium (13px). False after a px/rem/calc() font-size. */
    bool font_size_keyword;
    /* `font-style: italic`. Inheritable, same mechanism as
     * `font_weight_bold` above; initial value (no parent): false. */
    bool font_italic;
    /* `text-decoration`. NOT inheritable (same posture as
     * `background_color`); initial value NONE. */
    tbox_style_text_decoration text_decoration;
    unsigned int text_decoration_lines; /* bit 0 underline, bit 1 line-through, bit 2 overline */
    tbox_style_border_style text_decoration_style; /* solid, dashed, dotted or double */
    tbox_css_rgba text_decoration_color; /* initial: current text color */
    double text_decoration_thickness;    /* px; initial: 1 */
    /* The ancestors' decorations this box's text also carries (CSS Text
     * Decoration 3: a decoration is drawn across the inline content of
     * every descendant, except atomic inlines, floats and out-of-flow
     * boxes). Lines of all of them; style/color/thickness of the nearest
     * decorating ancestor. Set by tbox_style_propagate_decoration. */
    struct {
        unsigned int lines;
        tbox_style_border_style style;
        tbox_css_rgba color;
        double thickness;
    } decoration_propagated;
    /* Inheritable. AUTO keeps the default underline position; PX is the
     * distance from the baseline to the underline's top edge. */
    tbox_style_length text_underline_offset;
    bool text_underline_position_under; /* inherited; auto is false */
    /* `text-emphasis` (style, color, position), all inheritable: a mark
     * over (or under) every character except spaces and punctuation.
     * text_emphasis_color alpha 0 means currentColor (the initial value). */
    tbox_style_emphasis_mark text_emphasis_mark;
    bool text_emphasis_open; /* `open` shapes: outlines instead of filled */
    char text_emphasis_string[16];
    tbox_css_rgba text_emphasis_color;
    bool text_emphasis_under;

    /* Inherited HTML text painting; currentColor is distinct from transparent. */
    double text_stroke_width;
    tbox_css_rgba text_stroke_color;
    bool text_stroke_current_color;
    tbox_style_paint_layer paint_order[3];
    /* SVG-only: mask-type is non-inherited, false is luminance. No
     * drawing effect. */
    bool mask_type_alpha;
    /* `vertical-align`. NOT inheritable; initial value BASELINE. */
    tbox_style_vertical_align vertical_align;
    /* Only meaningful for VERTICAL_ALIGN_LENGTH: PX, or PERCENT of the
     * element's own line-height, resolved by the Layout Tree. Positive
     * values raise the text. */
    tbox_style_length vertical_align_length;
    tbox_style_caption_side caption_side;
    bool border_collapse;
    double border_spacing_x, border_spacing_y;
    bool empty_cells_hide;   /* inheritable; `empty-cells: hide` skips empty cells' background and borders */
    bool table_layout_fixed; /* `table-layout: fixed`: columns sized from the first row only */
    /* Circular corner radii in px. The scalar retains the old uniform value
     * for callers that build styles directly; shorthand and longhand CSS
     * resolve into border_radius_corners in clockwise order. Elliptical
     * radii remain unsupported. */
    double border_radius;
    double border_radius_corners[4]; /* top-left, top-right, bottom-right, bottom-left */
    /* Corners declared as a percentage (0 otherwise), resolved by Render
     * against the smaller side of the border box -- a circular stand-in for
     * CSS's elliptical percentage radii, exact for squares (50% = circle). */
    double border_radius_percent[4];
    /* The vertical radii of elliptical corners (`10px / 20px`), same
     * corner order and px/percent split; equal to the horizontal ones for
     * circular corners. Percentages are of the border box height. */
    double border_radius_vertical[4];
    double border_radius_vertical_percent[4];
    /* NOVO (visual fidelity): `box-shadow: <offset-x> <offset-y>
     * [<blur-radius>] <color>` -- ONE shadow only (no comma-separated list,
     * no `inset`, no spread-radius -- see tbox_style_resolve_box_shadow).
     * NOT inheritable. box_shadow_color.a == 0 means "no shadow", same
     * "alpha 0 means absent" convention background_color already has --
     * that's also the initial value, so an undeclared box-shadow paints
     * nothing. */
    double box_shadow_offset_x, box_shadow_offset_y, box_shadow_blur; /* px; initial 0.0 */
    double box_shadow_spread;                                         /* px, may be negative; initial 0.0 */
    tbox_css_rgba box_shadow_color;                                   /* initial transparent */
    bool box_shadow_inset;
    /* Every comma-separated shadow, first one painted on top; the single
     * box_shadow_* fields above mirror box_shadows[0]. A hand-built style
     * with box_shadow_count 0 still paints those single fields. */
    tbox_style_shadow box_shadows[TBOX_STYLE_MAX_SHADOWS];
    size_t box_shadow_count;
    /* `text-shadow`: one shadow, `<x> <y> [<blur>] [<color>]`. Inheritable;
     * text_shadow_color.a == 0 means none (the initial value). */
    double text_shadow_offset_x, text_shadow_offset_y, text_shadow_blur; /* px */
    tbox_css_rgba text_shadow_color;
    tbox_style_shadow text_shadows[TBOX_STYLE_MAX_SHADOWS]; /* same convention as box_shadows */
    size_t text_shadow_count;
    /* `opacity`, 0..1 (numbers or percentages, clamped). NOT inheritable;
     * below 1, Render paints the element and its subtree on a compositing
     * layer faded as a whole (tbox_style_needs_layer). Initial
     * 1.0 -- a hand-built, zero-initialized tbox_style must set it, or the
     * element paints nothing. */
    double opacity;
    bool isolation_isolate; /* `isolation: isolate`: a stacking context; not inheritable */
    const tbox_style_animation_lists *animation_lists; /* out of line; tbox_style_animation_lists_of */
    /* `filter`, in order (url() ignored). Without blur()/drop-shadow() the
     * color functions also come folded into one 4x5 color matrix over 0..1
     * RGBA (rows R G B A, columns r g b a + offset) that Render applies op
     * by op: has_filter. With them (filters.spreads) has_filter is false
     * and the whole list runs on a compositing layer. */
    bool has_filter;
    double filter_matrix[20];
    const tbox_style_filter_list *filters; /* out of line; tbox_style_filters_of */
    /* `backdrop-filter`: the same list, applied by the Output to what is
     * already painted behind the element's border box (drop-shadow() and
     * url() ignored). Not inheritable. */
    bool has_backdrop_filter;
    const tbox_style_filter_list *backdrop_filters; /* out of line; tbox_style_backdrop_filters_of */
    /* `mix-blend-mode`: how the element's layer composites onto what is
     * under it; not inheritable. */
    tbox_style_blend_mode mix_blend_mode;
    /* `mask-*`: has_mask when some layer has an image or gradient;
     * mask_luminance is the first layer's mode. The layers themselves are
     * out of line, NULL when no mask property is declared; read them with
     * tbox_style_masks_of. */
    bool has_mask;
    bool mask_luminance;
    const tbox_style_masks *masks;
    const tbox_style_reflection *box_reflect; /* out of line; tbox_style_box_reflect_of */
    bool box_decoration_clone; /* initial slice; not inherited */
    /* `border-image` and its longhands; has_border_image when the source
     * is not `none`. It replaces the border-style painting (the widths
     * still come from border-width/-style). Not inheritable. */
    bool has_border_image;
    const tbox_style_border_image *border_image; /* out of line; tbox_style_border_image_of */
    const tbox_style_clip_path *clip_path; /* out of line; tbox_style_clip_path_of */
    /* `float`/`clear` (none when absolutely positioned or a flex item;
     * a float's display is blockified), `shape-outside`, `shape-margin`
     * and `shape-image-threshold` (0..1). Not inheritable. */
    tbox_style_float float_side;
    tbox_style_clear clear;
    const tbox_style_shape_outside *shape_outside; /* out of line; tbox_style_shape_outside_of */
    tbox_style_length shape_margin;
    double shape_image_threshold;
    bool display_flow_root; /* `display: flow-root`: a block that is a BFC root */
    /* Replaced images: fit and position pixels inside their CSS content box.
     * Positions are percentages of the free space, or px offsets from the
     * left/top edge. Initial position is 50% 50%. */
    tbox_style_object_fit object_fit;
    tbox_style_length object_position[2]; /* horizontal, vertical */
    bool image_rendering_pixelated; /* inheritable; pixelated/crisp-edges use nearest-neighbor enlargement */
    /* Form control colors, both inheritable. Alpha 0 means `auto` (the
     * initial value), which paints with the element's own `color` --
     * same "alpha 0 means absent" convention as box_shadow_color. */
    tbox_css_rgba accent_color; /* checked checkbox mark and radio dot */
    tbox_css_rgba caret_color;  /* text insertion caret */
    /* `scrollbar-color: <thumb> <track>`, inheritable; alpha 0 is auto. */
    tbox_css_rgba scrollbar_thumb_color, scrollbar_track_color;
    /* `color-scheme` (inheritable): true when the used scheme is dark --
     * the list has `dark` but not `light` (the environment prefers light).
     * Only chooses light-dark() arguments; UA colors don't change. */
    bool color_scheme_dark;
    /* Custom properties in scope (own and inherited), which var() in any
     * declaration resolves against. Allocated in the arena given to
     * tbox_style_resolve_tree(_in_viewport), so valid as long as the style
     * table; tbox_style_resolve alone has no arena and passes the parent's
     * on (its own `--x` declarations still apply to itself). NULL: none. */
    const tbox_style_custom_properties *custom_properties;
    /* Container queries: `container-type` and `container-name` (the
     * space-separated names, truncated to fit; empty for none), neither
     * inheritable. `container-type: size`/`inline-size` also applies size
     * containment on that axis (Layout ignores the content's size there). */
    tbox_css_container_type container_type;
    char container_name[64];
    /* The query containers in scope for this element's descendants and
     * pseudo-elements, nearest first: this element's own entry when it is
     * a container, else its parent's chain. Set by tbox_style_resolve_tree
     * (in its arena); NULL otherwise. cq* units resolve against it. */
    const tbox_css_query_container *query_container;
    tbox_style_scrollbar_width scrollbar_width; /* not inheritable */
    bool scrollbar_gutter_stable; /* reserve the vertical scrollbar's inline-end space */
    tbox_style_overscroll overscroll_y; /* not inheritable */
    bool scroll_behavior_smooth; /* `scroll-behavior: smooth`; not inheritable */
    /* Physical vertical snapping; none of these fields are inheritable. */
    tbox_style_scroll_snap_type scroll_snap_type;
    /* On a snap target: its block-axis alignment, and `always`. */
    tbox_style_scroll_snap_align scroll_snap_align;
    bool scroll_snap_stop_always;
    /* `resize` (not inheritable). Takes effect on boxes whose overflow is
     * not visible and on <textarea>; see tbox_style_resize_allowed. */
    tbox_style_resize resize;
    /* `zoom`, stored as the effective factor: the product of the element's
     * own zoom and every ancestor's. Already folded into every absolute
     * length of this style (font sizes included, so em follows); layout
     * also scales intrinsic image sizes by it. 0 in a hand-built style
     * means 1 (read it through tbox_style_zoom). */
    double zoom;
    /* flexbox, none inheritable. Container properties: */
    tbox_style_flex_direction flex_direction;
    tbox_style_flex_wrap flex_wrap;
    tbox_style_flex_justify justify_content, align_content;
    tbox_style_flex_align align_items;
    int column_count; /* 0 = auto; not inherited */
    tbox_style_length column_width; /* AUTO or positive PX; not inherited */
    tbox_style_column_fill column_fill;
    bool column_span_all;
    double column_rule_width;
    tbox_style_border_style column_rule_style;
    tbox_css_rgba column_rule_color;
    tbox_style_column_break break_before, break_after, break_inside;
    tbox_style_length row_gap, column_gap; /* normal = 0 in flex, 1em in multicol */
    /* Item properties. flex_basis AUTO means `auto` (and `content`). A
     * hand-built, zero-initialized style has flex-shrink 0, not CSS's 1. */
    tbox_style_flex_align align_self;
    double flex_grow, flex_shrink; /* initial 0 and 1 */
    tbox_style_length flex_basis;
    int order;
    const tbox_style_grid_templates *grid_templates; /* out of line; tbox_style_grid_templates_of */
    bool grid_auto_flow_column, grid_auto_flow_dense;
    const tbox_style_grid_placement *grid_placement; /* out of line; tbox_style_grid_placement_of */
    tbox_style_flex_align justify_items, justify_self;
    /* Grows by supported property; see "Scope" below for what v0 covers. */
    /* Root axes for logical viewport units, independent of this element. */
    tbox_style_writing_mode root_writing_mode;
    tbox_style_overscroll overscroll_x;
    tbox_style_scroll_snap_type scroll_snap_type_x;
    tbox_style_scroll_snap_align scroll_snap_align_inline;
    /* Explicit display or computed transformation suppresses the legacy
     * native table-tag fallback when display is not a table role. */
    bool display_table_override;
    bool display_blockified;
    tbox_style_display display_before_blockification;
} tbox_style;

/* Out-of-line parts of tbox_style. Rare, large property groups live in
 * the arena the style was resolved in, behind a const pointer that is
 * NULL while none of the group's properties is declared. Read them
 * through these accessors, which give the group's initial values for
 * NULL (so a style built by hand from zeroed memory reads as initial).
 * Never write through them: the Style layer copies a group before
 * changing it, so styles may share one. */
const tbox_style_masks *tbox_style_masks_of(const tbox_style *style);
const tbox_style_grid_templates *tbox_style_grid_templates_of(const tbox_style *style);
const tbox_style_background_layers *tbox_style_background_layers_of(const tbox_style *style);
const tbox_style_clip_path *tbox_style_clip_path_of(const tbox_style *style);
const tbox_style_border_image *tbox_style_border_image_of(const tbox_style *style);
const tbox_style_reflection *tbox_style_box_reflect_of(const tbox_style *style);
const tbox_style_filter_list *tbox_style_filters_of(const tbox_style *style);
const tbox_style_filter_list *tbox_style_backdrop_filters_of(const tbox_style *style);
const tbox_style_shape_outside *tbox_style_shape_outside_of(const tbox_style *style);
const tbox_style_offset_path *tbox_style_offset_path_of(const tbox_style *style);
const tbox_style_animation_lists *tbox_style_animation_lists_of(const tbox_style *style);
const tbox_style_markers *tbox_style_markers_of(const tbox_style *style);
const tbox_style_background_source *tbox_style_background_source_of(const tbox_style *style);
const tbox_style_transforms *tbox_style_transforms_of(const tbox_style *style);
const tbox_style_font_settings *tbox_style_font_settings_of(const tbox_style *style);
const tbox_style_scroll_spacing *tbox_style_scroll_spacing_of(const tbox_style *style);
const tbox_style_grid_placement *tbox_style_grid_placement_of(const tbox_style *style);

/* Resolves `node`'s own tbox_style from `computed` (its already-cascaded
 * text declarations -- see tbox_css_cascade_resolve_stylesheet). Per-node,
 * same granularity as tbox_css_cascade_resolve: it does not walk `node`'s
 * children (see tbox_style_resolve_tree for that). `parent_style` is
 * `node`'s parent's already-resolved style, or NULL for the root (or any
 * node whose parent has no style, e.g. a node not reached by
 * tbox_style_resolve_tree's own walk) -- only used for inheritable
 * properties (currently just `color`); NULL falls back to that property's
 * own initial value instead of inheriting.
 *
 * Scope (v0): `display` (`block`/`inline`/`none`,  `inline-block`, case-insensitive
 * keywords), `width`, `height` (`auto`, a bare number followed by `px`, or
 * a bare number followed by `%` -- no `em`/`rem`, those are out of scope
 * until the font/text layer exists; an unparsable value falls back to the
 * initial value, same as if the property were undeclared), `min-width` and
 * `max-width` (nonnegative px/em/%; `max-width: none` removes the limit), `margin`,
 * `padding` (CSS2.1 1/2/3/4-value shorthand and per-side longhands),
 * `min-height` and `max-height` (nonnegative px/em/%, with percentage heights
 * requiring a definite containing-block height), `color`,
 * `background-color`, `background: <color>`
 * (any syntax tbox_css_color_parse accepts, plus currentColor), `font-size` (a bare
 * number followed by `px` -- absolute --, `em` -- `parent_style->font_size
 * * number` --, or `%` -- `parent_style->font_size * number / 100`;
 * xx-small through xx-large use a fixed pixel scale, and smaller/larger
 * divide/multiply the parent size by 1.2; absent/unparsable values inherit
 * the parent's size, or use 16px with no parent), `font-weight` (`bold` selects bold;
 * `normal` and `100` through `500` select regular; `600` through `900` select
 * bold; absent inherits), `border`
 * (width/style/color shorthand, order-free, each optional;
 * see tbox_style_border_style and docs/dev/historico.md's v4 Style section for the
 * exact per-token classification; uniform `border-width`/`border-style`/
 * `border-color` longhands, now with 1-4 values, are supported with normal
 * cascade precedence, as are the per-side `border-top`/`-right`/`-bottom`/
 * `-left` shorthands and their `-width`/`-style`/`-color` longhands; styles
 * `solid`, `dashed`, `dotted`, `double`, `none`, `hidden`, with the 3D
 * styles painted solid), `position`
 * (`static`/`relative`; `absolute`/`fixed`/`sticky`, all
 * case-insensitive; any other value falls back to the initial value
 * `STATIC`, same posture as `display` since v0), `top`, `right`, `bottom`,
 * `left` (same length parser as `width`/`margin` -- `auto`, px, or
 * `%` -- only meaningful when `position` is non-`static`, but always
 * resolved regardless of `position`), `text-align` (`left`/
 * `center`/`right`/`justify`/`start`/`end`, case-insensitive; any other
 * value falls back to the same "not recognized =
 * inherits" treatment `font-weight` already gets, or the initial value
 * `LEFT` with no parent), `font-family` (only the FIRST name of a
 * comma-separated list is used -- a full list is never kept for fallback --
 * a name in quotes (`"Courier New"`) is recognized with the quotes stripped;
 * inheritable, same mechanism as `color`, falling back to `""` -- no
 * override -- with no parent), `font-style` (`italic`, `oblique`, or `normal`;
 * absent inherits; `oblique` uses the italic face), same inheritance mechanism
 * as `font-weight`, or falls back to `false` with no parent), `text-decoration`
 * (`underline`/`line-through`/`overline`, case-insensitive; any other
 * value/absent falls back to the initial value `NONE`; NOT inheritable --
 * always cascade-or-initial, same posture as `background-color`),
 * `text-decoration-color` (a solid color) and `text-decoration-thickness`
 * (nonnegative px/em), `white-space` (`normal`, `nowrap`, `pre`,
 * `pre-wrap`, `pre-line`; inheritable -- the text box's own value decides
 * whether its lines wrap, each text node's value how its spaces and
 * newlines are kept),
 * `overflow-wrap` (`normal`/`break-word`/`anywhere`, inheritable), `pointer-events`
 * (`auto`/`none`, inheritable, applies to pointer hit testing),
 * `word-spacing` (normal or px/em, inheritable), `text-indent` (px/em/%,
 * inheritable), `outline` (uniform width/solid/color) and its width/style/
 * color longhands, `outline-offset` (signed px/em), `currentColor` for
 * background, border, and outline colors, and `thin`/`medium`/`thick` border widths,
 * `overflow-y` (`visible`, `auto`, or `hidden`; auto clips and scrolls,
 * hidden only clips),
 * `vertical-align` (`sub`/`super` for inline text and `top`/`middle`/
 * `bottom` for table cells; NOT inheritable), `caption-side` (`top`/`bottom`),
 * `border-collapse` (`separate`/`collapse`), and nonnegative one/two-value
 * `border-spacing` in px/em (all three table properties inherit),
 * `inset` (1-4 values onto top/right/bottom/left) and the logical
 * `margin-`/`padding-`/`inset-` `block`/`inline` shorthands and
 * `-start`/`-end` longhands (left-to-right: block = top/bottom, inline =
 * left/right; normal cascade precedence against the physical properties),
 * `font-weight: bolder|lighter` (bold/regular), `overflow: clip` (as
 * `hidden`) and `scroll` (as `auto`), `border-style: hidden` (as `none`),
 * the `text-decoration` shorthand with line/color/thickness plus the
 * `text-decoration-line` longhand, `text-underline-offset` (px/em/%,
 * inheritable), `text-underline-position: auto|under` (inheritable),
 * `border-block`/`border-inline` axis shorthands, `vertical-align: text-top|text-bottom|<length>|<percent>`,
 * inheritable `accent-color`/`caret-color`, `list-style-type` and the
 * `list-style` shorthand's type keyword (`disc`, `circle`, `square`,
 * `decimal`, `lower-alpha`/`-latin`, `upper-alpha`/`-latin`, `lower-roman`,
 * `upper-roman`, `none`; inheritable), `text-transform` (`uppercase`,
 * `lowercase`, `capitalize`, `none`; inheritable), one `text-shadow`
 * (inheritable), an optional `box-shadow` spread radius (a shadow color
 * defaults to currentColor), `word-break: break-all` (inheritable), and
 * `opacity` (0..1 or a percentage, clamped; not inheritable), and
 * flexbox: `display: flex|inline-flex`, `flex-direction`, `flex-wrap`,
 * `flex-flow`, `justify-content`, `align-items`, `align-self`,
 * `align-content`, `gap`/`row-gap`/`column-gap`, `flex-grow`,
 * `flex-shrink`, `flex-basis`, the `flex` shorthand and `order`.
 * Added since: every length accepts rem/ex/ch/pt/pc/in/cm/mm/Q, viewport
 * units (with a viewport, see tbox_style_resolve_in_viewport) and calc();
 * the CSS-wide keywords inherit/initial/unset on every property;
 * `overflow-x` and two-value `overflow`; `white-space: break-spaces`;
 * `tab-size`; `word-break: keep-all`; `list-style-position`; `user-select`;
 * `cursor`; `aspect-ratio`; `line-clamp`/`-webkit-line-clamp`;
 * `background-image` (url() and gradients) with `background-size`/
 * `-position`/`-repeat` and the full `background` shorthand; elliptical
 * `border-radius`; multiple and inset `box-shadow`, multiple `text-shadow`;
 * `z-index`; numeric `font-weight`, `font-stretch`, `font-variant:
 * small-caps`; `text-align-last`; `empty-cells`; `table-layout`;
 * `visibility: collapse`; `transform` (2D, 3D flattened), `translate`,
 * `rotate`, `scale` and `transform-origin`.
 * Then (v19): CSS Color 4/5 colors, min()/max()/clamp(), intrinsic size
 * keywords, `place-*`, 3D border styles, `scrollbar-color`/`-width`,
 * `background-origin` and background layers, `text-wrap`/
 * `text-wrap-mode`/`white-space-collapse`, `text-overflow` strings,
 * `display: flow-root | list-item`, `text-indent` keywords, `clip-path`
 * basic shapes, `filter` color functions, custom properties and var(),
 * `list-style-image`, `::marker`, real `position: sticky`,
 * `font-kerning` and `hyphens`.
 * Then `float`, `clear` and `shape-outside`.
 * Out of scope: real 3D transforms. */
tbox_style tbox_style_resolve(tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed);

/* The text-decoration lines `style` declares itself (bit 0 underline, bit
 * 1 line-through, bit 2 overline). */
unsigned int tbox_style_decoration_lines(const tbox_style *style);

/* Fills style->decoration_propagated from `parent` (its propagated lines
 * plus its own), or clears it when `parent` is NULL or `style` is an
 * atomic inline, a float or out of flow. Done by every resolve call;
 * Layout uses it for the anonymous boxes it creates. */
void tbox_style_propagate_decoration(tbox_style *style, const tbox_style *parent);

/* tbox_style_resolve with a viewport size for the vw/vh/vmin/vmax units.
 * tbox_style_resolve passes 0x0, which makes those units invalid (the
 * declaration falls back as if unparsable). */
tbox_style tbox_style_resolve_in_viewport(tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height);

/* The painted border width of `side` (0 top, 1 right, 2 bottom, 3 left):
 * its width unless that side's style is NONE, 0 otherwise -- the space the
 * Layout Tree reserves and the strip Render paints. */
double tbox_style_border_side_width(const tbox_style *style, size_t side);

/* The border style of `side`, same side numbering. */
tbox_style_border_style tbox_style_border_side_style(const tbox_style *style, size_t side);

/* The border color of `side`, same side numbering. */
tbox_css_rgba tbox_style_border_side_color(const tbox_style *style, size_t side);

/* Animatable properties (tbox_style_animate.c), used by the Orchestration
 * layer to run `transition` and `animation`. */

/* The properties a `transition-property` name stands for, as a bit mask
 * over tbox_style_animatable (`all` sets every bit); 0 when tbox can't
 * interpolate it. */
unsigned long long tbox_style_animatable_mask(tbox_string_view name);

/* `property`'s value in `style` as TBOX_STYLE_ANIM_VALUE_SIZE doubles
 * (unused ones 0): colors premultiplied (r·a, g·a, b·a, a), lengths
 * (value, px_offset, kind), numbers (value), radii (horizontal, vertical,
 * horizontal %, vertical %), `rotate` (axis x, y, z, degrees), `scale`
 * (x, y), a `transform` slot (kind, then the function's six `v`). */
void tbox_style_animatable_read(const tbox_style *style, tbox_style_animatable property, double out[TBOX_STYLE_ANIM_VALUE_SIZE]);
/* Sets `property` in `style` from tbox_style_animatable_read's layout. A
 * property kept out of line (a `transform` slot, offset-position/anchor)
 * is written to a copy of its group made in `arena`: the group the style
 * pointed at may be shared, and stays unchanged. */
void tbox_style_animatable_write(tbox_style *style, tbox_style_animatable property, const double value[TBOX_STYLE_ANIM_VALUE_SIZE], tbox_arena *arena);

/* False when the two values can't be blended (a length switching between
 * px, % and auto; `auto` accent/caret colors; `rotate` around different
 * axes; two different `transform` functions in one slot): the change
 * happens at once. */
bool tbox_style_animatable_interpolable(tbox_style_animatable property, const double from[TBOX_STYLE_ANIM_VALUE_SIZE], const double to[TBOX_STYLE_ANIM_VALUE_SIZE]);

/* `from` + (`to` - `from`) · `t`, componentwise; an empty `transform`
 * slot blends as the other side's identity function. */
void tbox_style_animatable_mix(tbox_style_animatable property, const double from[TBOX_STYLE_ANIM_VALUE_SIZE], const double to[TBOX_STYLE_ANIM_VALUE_SIZE], double t, double out[TBOX_STYLE_ANIM_VALUE_SIZE]);

/* The eased progress for a linear `progress` in [0, 1]. */
double tbox_style_easing_apply(const tbox_style_easing *easing, double progress);

/* Parses an <easing-function> (keywords, cubic-bezier(), steps()); false,
 * leaving `out` alone, when `text` isn't one. */
bool tbox_style_parse_easing_function(tbox_string_view text, tbox_style_easing *out);

/* The `ease` preset, the initial timing function. */
tbox_style_easing tbox_style_easing_default(void);

/* True when `style` has a transform (`transform`, `translate`, `rotate`
 * or `scale` other than none, or an offset-path): a stacking context and the containing
 * block of its absolute and fixed descendants, as in CSS. */
bool tbox_style_has_transform(const tbox_style *style);

/* The element's transform for its border box at (x, y), width x height,
 * as the 2D affine
 * matrix (a b c d e f) of CSS matrix(): x' = a·x + c·y + e,
 * y' = b·x + d·y + f, in the same coordinates as the box. Composed as CSS
 * Transforms 2 §8: transform-origin, translate, rotate, scale, offset,
 * transform, minus the origin. `offset` is the resolved Motion Path term
 * relative to transform-origin (Layout resolves its containing block and
 * samples the path); NULL means identity. False (and identity) when there
 * is none. */
bool tbox_style_transform_matrix(const tbox_style *style, double x, double y, double width, double height, const double offset[6], double out[6]);

/* Whether Render paints the element on its own compositing layer:
 * opacity < 1, a filter with blur()/drop-shadow(), mix-blend-mode, a
 * mask, reflection, polygon clip-path or `isolation: isolate`. See docs/08-layout-e-pintura.md. */
bool tbox_style_needs_layer(const tbox_style *style);

/* How far (px, each side) the layer's effects can reach past what it
 * contains: blur and drop shadows. 0 when nothing spreads. */
double tbox_style_filter_extent(const tbox_style_filter_list *filters);

/* The transition entry that applies to `property` (the last that names
 * it), NULL when none does or its duration is 0. */
const tbox_style_transition *tbox_style_transition_find(const tbox_style *style, tbox_style_animatable property);

const tbox_style_svg_paint *tbox_style_svg_paint_of(const tbox_style *style);

/* `style` may be shared: block-level elements alike (same tag,
 * attributes, parent and cascade result) point at one tbox_style, and a
 * table never writes through it. Changing an entry's style goes through
 * tbox_style_table_mutable, which first gives the entry a copy of its
 * own. Inline-level elements always own theirs: Layout and Render tell
 * inline elements apart by their style's address. */
typedef struct tbox_style_entry {
    const tbox_html_node *node;
    const tbox_style *style;
    /* Private: `style` is this entry's alone, writable in place. false
     * (a table filled by hand) only costs a copy on the first write. */
    bool owned_;
} tbox_style_entry;

typedef struct tbox_style_table {
    tbox_style_entry *items;
    size_t count;
    /* Searched by tbox_style_table_find when `items` has no entry for a
     * node: Layout overlays a vertical subtree's remapped styles on the
     * resolved table this way. NULL for a table from the Style layer. */
    const struct tbox_style_table *fallback;
    /* Private: node -> entry hash built by the tbox_style_resolve_tree*
     * functions, in the table's arena. NULL (a table filled by hand)
     * makes tbox_style_table_find scan `items`. */
    const struct tbox_style_table_index *index_;
} tbox_style_table;

/* `arena` is supplied by the caller (same pattern as tbox_layout_build and
 * tbox_render_build_display_list downstream) -- tbox_style_table has no
 * `_destroy` of its own; its lifetime is the arena's (see "Convenções" in
 * docs/dev/convencoes.md). Walks `root`'s tree top-down (a parent is
 * always resolved before its children, since inheritance depends on it),
 * running tbox_css_cascade_resolve(sources, source_count, node) followed by
 * tbox_style_resolve on every TBOX_HTML_NODE_ELEMENT node (TEXT/COMMENT/
 * DOCTYPE/DOCUMENT nodes have no style of their own and are skipped, though
 * still walked through so their ELEMENT descendants are reached). Each
 * intermediate tbox_css_computed_style is destroyed as soon as
 * tbox_style_resolve has consumed it -- its lifetime is not the table's.
 *
 * takes a `tbox_css_cascade_source` array instead of a single
 * `tbox_css_stylesheet*` (mirrors tbox_css_cascade_resolve's own signature)
 * so a user-agent stylesheet can be layered under the author one -- see
 * docs/dev/historico.md's Style section. A single-source, AUTHOR-origin caller
 * passes `source_count == 1`. */
tbox_style_table tbox_style_resolve_tree(tbox_arena *arena, const tbox_html_node *root, const tbox_css_cascade_source *sources, size_t source_count);

/* tbox_style_resolve_tree with a viewport size, see
 * tbox_style_resolve_in_viewport. */
tbox_style_table tbox_style_resolve_tree_in_viewport(tbox_arena *arena, const tbox_html_node *root, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height);
/* The laid-out content box of a query container (an element with
 * `container-type` size or inline-size), fed back from a first layout
 * pass so `@container` rules and cq* units can be decided. */
typedef struct tbox_style_container_size {
    const tbox_html_node *node;
    double width, height;
} tbox_style_container_size;

/* Font metrics for `ex` and `ch`: `measure` fills the x-height and the
 * advance of "0" of the face `font_family` selects (regular, upright), as
 * fractions of the font size, or returns false to keep CSS's 0.5em
 * fallback. Only called during the resolve call it is passed to; neither
 * the struct nor `userdata` is kept. */
typedef struct tbox_style_font_metrics {
    bool (*measure)(void *userdata, const char *font_family, double *out_ex, double *out_ch);
    void *userdata;
} tbox_style_font_metrics;

/* With `reduced_motion` for `@media (prefers-reduced-motion)`, and the
 * query containers' sizes (`container_sizes`, NULL/0 when there is no
 * layout yet: every container is then unmeasured, its size queries are
 * false and cq* units fall back to the small viewport ones). `font_metrics`
 * (NULL = none) measures `ex`/`ch` for each element whose font-family
 * differs from its parent's. */
tbox_style_table tbox_style_resolve_tree_in_viewport_with_preferences(tbox_arena *arena, const tbox_html_node *root, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height, bool reduced_motion, const tbox_style_container_size *container_sizes, size_t container_size_count, const tbox_style_font_metrics *font_metrics);

/* True when some entry of `table` is a size query container
 * (`container-type` size or inline-size) -- when a frame needs the
 * second, container-aware style pass. */
bool tbox_style_table_has_size_containers(const tbox_style_table *table);

/* Linear scan for `node`'s entry, same pattern as tbox_css_computed_style_find
 * and tbox_css_selector_match -- acceptable for UI-sized trees (tens to a
 * few thousand nodes); if O(n) per lookup ever becomes a measured
 * bottleneck, revisit alongside the dirty-tracking debt (only the
 * implementation would gain an auxiliary index, not this signature).
 * `table->fallback` is searched next. Returns NULL if table == NULL,
 * node == NULL, or no entry has that node. */
const tbox_style *tbox_style_table_find(const tbox_style_table *table, const tbox_html_node *node);

/* Entry `index`'s style, writable without touching any other entry: a
 * shared style is first copied into `arena` (which must outlive the
 * table's use, normally the table's own). Further calls return the same
 * copy. NULL when the copy can't be allocated or `index` is out of range. */
tbox_style *tbox_style_table_mutable(tbox_style_table *table, size_t index, tbox_arena *arena);

/* `style`'s resolved control `part`, or NULL when its element has no such
 * part or the style didn't come from tbox_style_resolve_tree. */
const tbox_style_part_style *tbox_style_part_find(const tbox_style *style, tbox_style_part part);

/* The layout frame of `mode` (tbox_style_frame). */
tbox_style_frame tbox_style_writing_mode_frame(tbox_style_writing_mode mode);

/* The physical side (0 top, 1 right, 2 bottom, 3 left) that side `side`
 * of `frame`'s coordinates lands on. */
size_t tbox_style_frame_side(tbox_style_frame frame, size_t side);

/* `style`'s effective zoom factor (1 when unset). */
double tbox_style_zoom(const tbox_style *style);

/* The axes `style`'s `resize` lets the user drag on its element: none
 * unless overflow clips (not visible) or the element is a <textarea>. */
tbox_style_resize tbox_style_resize_allowed(const tbox_style *style, bool textarea);

/* Width of `style`'s vertical scrollbar in px: ::-tbox-scrollbar-track's
 * `width` (a % of `base`), else 10, or 6 for `scrollbar-width: thin`; 0 for
 * `scrollbar-width: none`. The one source for painting, hit tests and the
 * `scrollbar-gutter: stable` strip. */
double tbox_style_scrollbar_size(const tbox_style *style, double base);

#ifdef __cplusplus
}
#endif

#endif /* TBOX_STYLE_H */
