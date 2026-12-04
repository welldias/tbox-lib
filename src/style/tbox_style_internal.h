#ifndef TBOX_STYLE_INTERNAL_H
#define TBOX_STYLE_INTERNAL_H

#include <stdbool.h>

#include <tbox/style.h>

typedef struct tbox_rect tbox_rect;

/* What relative length units resolve against: em/ex/ch the element's own
 * font size, rem the root's, viewport units the window (0 = unknown). */
typedef struct tbox_style_units {
    double font_size, root_font_size, viewport_width, viewport_height;
    bool rtl; /* `direction: rtl`: inline-start is the right side */
    /* The query container's content width/height for cq* units; negative
     * without one (they fall back to the small viewport units). */
    double container_inline, container_block;
    /* Effective `zoom`: multiplies absolute units (px, pt, cm...). em and
     * rem come in already zoomed through font_size/root_font_size. */
    double zoom;
    /* The element's writing-mode frame: logical sides map to physical ones
     * through it (tbox_style_logical_side). NONE is horizontal. */
    tbox_style_frame frame;
    /* ex and ch as fractions of font_size (tbox_style.ex_ratio/ch_ratio);
     * 0 falls back to 0.5. */
    double ex_ratio, ch_ratio;
    tbox_style_frame viewport_frame; /* writing mode of the root, for vi/vb */
} tbox_style_units;

/* The physical side (top, right, bottom, left) of logical side `side`
 * given in horizontal left-to-right terms (0 block-start, 1 inline-end,
 * 2 block-end, 3 inline-start), for `units`' direction and frame. */
size_t tbox_style_logical_side(const tbox_style_units *units, size_t side);

/* Calculation value: px + percent, a plain number (`number`), or an
 * angle in degrees (`angle`). Numbers can scale lengths and angles. */
typedef struct tbox_style_calc_value {
    double px, percent;
    bool number;
    /* px bounds of a min()/max()/clamp() over a percentage; such a value
     * can't take part in further arithmetic. */
    unsigned char bounds;
    double lo, hi;
    bool angle; /* px stores degrees instead of a length; number is false */
} tbox_style_calc_value;

/* Typed value/function parsers. False leaves error recovery to the property
 * resolver; these routines do not perform cascade or mutate DOM state. */
bool tbox_style_parse_number(tbox_string_view text, double *out_value);
void tbox_style_table_reindex(tbox_arena *arena, tbox_style_table *table);
bool tbox_style_parse_initial_letter(tbox_string_view value, double *size, int *sink);
bool tbox_style_parse_hanging_punctuation(tbox_string_view value, unsigned *bits);
bool tbox_style_inline_declaration_valid(tbox_string_view property, tbox_string_view value);
void tbox_style_resolve_inline(const tbox_css_computed_style *computed, const tbox_style *parent, tbox_style *style);
bool tbox_style_parse_dimension(tbox_string_view text, const tbox_style_units *units, double em_base, double *out);
bool tbox_style_parse_calc(tbox_string_view text, const tbox_style_units *units, double em_base, double percent_base, double *out_px, double *out_percent);
/* Unitless evaluation for opacity: percentages are numbers with 100% = 1.
 * Requires functional notation and a finite numeric final result. */
bool tbox_style_parse_calc_number(tbox_string_view text, const tbox_style_units *units, double *out);
bool tbox_style_parse_calc_bounded(tbox_string_view text, const tbox_style_units *units, double em_base, double percent_base, tbox_style_calc_value *out);
bool tbox_style_parse_length(tbox_string_view raw, const tbox_style_units *units, tbox_style_length *out);
bool tbox_style_parse_spacing_length(tbox_string_view raw, const tbox_style_units *units, tbox_style_length *out);
bool tbox_style_parse_edge_color(tbox_string_view raw, tbox_css_rgba current_color, tbox_css_rgba *out);
bool tbox_style_parse_object_position_component(tbox_string_view token, const tbox_style_units *units, bool horizontal, tbox_style_length *out);
size_t tbox_style_four_value_index(size_t count, size_t side);
bool tbox_style_parse_radius(tbox_string_view value, const tbox_style_units *units, double *out_px, double *out_percent);
bool tbox_style_parse_shadow(tbox_string_view raw, const tbox_style_units *units, tbox_css_rgba current_color, int max_lengths, double out_lengths[4], tbox_css_rgba *out_color, bool *out_inset);
/* Literal validation shared with cascade and @supports; unrelated properties
 * and values containing var() pass through for later resolution. */
bool tbox_style_svg_declaration_valid(tbox_string_view property, tbox_string_view value);
void tbox_style_resolve_svg(const tbox_css_computed_style *computed, const tbox_style *parent, const tbox_style_units *units, tbox_style *style, tbox_arena *arena);
bool tbox_svg_is_element(const tbox_html_node *node);
bool tbox_svg_presentation_property(tbox_string_view property);
tbox_string_view tbox_svg_presentation_value(tbox_arena *arena, tbox_string_view property, tbox_string_view value);
bool tbox_style_paint_declaration_valid(tbox_string_view property, tbox_string_view value);
void tbox_style_resolve_paint(const tbox_css_computed_style *computed, const tbox_style *parent, const tbox_style_units *units, tbox_style *style, tbox_arena *arena);
bool tbox_style_opentype_declaration_valid(tbox_string_view property, tbox_string_view value);
/* Atomic parse: failure leaves style and settings unchanged.
 * font-feature-settings and font-palette go to `settings`. */
bool tbox_style_parse_opentype(const char *property, tbox_string_view value, tbox_style *style, tbox_style_font_settings *settings);
void tbox_style_shaping_options(const tbox_style *style, tbox_font_shaping_options *out);
void tbox_style_resolve_opentype(const tbox_css_computed_style *computed, const tbox_style *parent,
                                 const tbox_css_resolved_declaration *font, tbox_string_view font_variant, tbox_style *style, tbox_arena *arena);

bool tbox_style_is(tbox_string_view value, const char *keyword);
size_t tbox_style_split_top_level(tbox_string_view text, char separator, tbox_string_view *parts, size_t max);
size_t tbox_style_tokens(tbox_string_view text, tbox_string_view *tokens, size_t max);
bool tbox_style_parse_easing(tbox_string_view token, tbox_style_easing *out);
bool tbox_style_function_args(tbox_string_view token, const char *name, tbox_string_view *args);
bool tbox_style_parse_integer(tbox_string_view raw, int *out);
bool tbox_style_parse_angle_literal(tbox_string_view raw, double *out);
bool tbox_style_parse_angle(tbox_string_view raw, const tbox_style_units *units, double *out);
bool tbox_style_parse_url(tbox_string_view token, char *out, size_t capacity);
bool tbox_style_parse_position(const tbox_string_view *tokens, size_t count, const tbox_style_units *units, tbox_style_length out[2]);
void tbox_style_init_gradient(tbox_style_gradient *gradient);
bool tbox_style_parse_gradient(tbox_string_view token, const tbox_style_units *units, tbox_css_rgba current_color, tbox_style_gradient *out);
bool tbox_style_parse_radius_list(const tbox_string_view *tokens, size_t count, const tbox_style_units *units, double px[4], double percent[4]);
bool tbox_style_parse_transform(tbox_string_view raw, const tbox_style_units *units, tbox_style_transform_function out[TBOX_STYLE_MAX_TRANSFORMS]);
bool tbox_style_parse_rotate(tbox_string_view raw, const tbox_style_units *units, double axis[3], double *degrees);
bool tbox_style_parse_scale(tbox_string_view raw, const tbox_style_units *units, bool *has_scale, double out[2]);
bool tbox_style_parse_transform_origin(tbox_string_view raw, const tbox_style_units *units, tbox_style_length out[2]);
void tbox_style_matrix_identity(double m[20]);
bool tbox_style_parse_filter(tbox_string_view raw, const tbox_style_units *units, tbox_css_rgba current_color, tbox_style_filter_list *out_list);
bool tbox_style_filter_matrix_of(const tbox_style_filter_list *list, double out[20]);
void tbox_style_parse_clip_rect(tbox_string_view raw, const tbox_style_units *units, tbox_style_clip_path *out);
bool tbox_style_parse_clip_path(tbox_string_view raw, const tbox_style_units *units, tbox_style_clip_path *out);
/* `border-image` and its longhands into style->border_image and
 * has_border_image (tbox_style_border_image.c); style->color must be
 * resolved already (gradient currentColor). */
void tbox_style_resolve_border_image(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style *style, tbox_arena *arena);
/* border-image's initial values (tbox_style_border_image.c). */
extern const tbox_style_border_image tbox_style_border_image_initial;
/* `float`, `clear`, `shape-outside`, `shape-margin` and
 * `shape-image-threshold` (tbox_style_float.c). tbox_style_finish_float
 * runs after the CSS-wide keywords: it drops `float` where it does not
 * apply and blockifies a float's display. */
void tbox_style_resolve_float(const tbox_css_computed_style *computed, const tbox_style *parent_style, const tbox_style_units *units, tbox_style *style, tbox_arena *arena);
void tbox_style_finish_float(tbox_style *style, const tbox_style *parent_style);

/* Motion Path parsers share validation with cascade/@supports. */
bool tbox_style_motion_declaration_valid(tbox_string_view property, tbox_string_view value);
void tbox_style_resolve_motion(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style *style, tbox_arena *arena);
/* Resolves the offset term relative to transform-origin; table storage is
 * in arena, never borrowed from a stylesheet or retained across frames. */
bool tbox_style_motion_matrix(const tbox_style *style, tbox_rect box, tbox_rect reference, const tbox_style_clip_path *outline, tbox_arena *arena, double out[6]);
typedef struct tbox_vector tbox_vector;
bool tbox_style_motion_svg(tbox_string_view data, tbox_vector *points, bool *closed);

/* CSS-wide keywords (`inherit`, `initial`, `unset`), see
 * tbox_style_keywords.c. Resolution runs in two passes: the declarations
 * carrying a keyword are taken out of the cascade result
 * (tbox_style_keywords_strip), the remaining ones resolve normally, and
 * then each keyword copies its property's fields from the parent's or the
 * initial style (tbox_style_keywords_apply). */

/* True when some declaration in `computed` is a CSS-wide keyword. */
bool tbox_style_keywords_present(const tbox_css_computed_style *computed);

/* `computed` without its keyword declarations, except `font-size`, which
 * the em-based properties depend on during the main pass: `initial`
 * becomes `medium`, while `inherit`/`unset` are just dropped (font-size is
 * inherited anyway). The result borrows every string from `computed`;
 * release it with tbox_style_keywords_release, not
 * tbox_css_computed_style_destroy. */
tbox_css_computed_style tbox_style_keywords_strip(const tbox_css_computed_style *computed);
void tbox_style_keywords_release(tbox_css_computed_style *stripped);

/* Copies the fields of every keyword declaration's property into `style`:
 * from `parent` for `inherit` (and `unset` on an inherited property), from
 * `initial` otherwise -- `initial` too when there is no parent. A field is
 * left alone when an ordinary declaration of higher cascade priority also
 * sets it (e.g. `margin: inherit` under a more specific `margin-top`). */
void tbox_style_keywords_apply(tbox_style *style, const tbox_style *parent, const tbox_style *initial, const tbox_css_computed_style *computed, tbox_arena *arena);

/* The out-of-line groups of tbox_style (see tbox_style_masks_of in
 * <tbox/style.h>). INLINE stands for tbox_style itself. */
typedef enum tbox_style_group {
    TBOX_STYLE_GROUP_INLINE,
    TBOX_STYLE_GROUP_MASKS,
    TBOX_STYLE_GROUP_GRID,
    TBOX_STYLE_GROUP_BORDER_IMAGE,
    TBOX_STYLE_GROUP_SVG,
    TBOX_STYLE_GROUP_ANIMATION,
    TBOX_STYLE_GROUP_MARKERS,
    TBOX_STYLE_GROUP_BACKGROUND,
    TBOX_STYLE_GROUP_TRANSFORMS,
    TBOX_STYLE_GROUP_FONT,
    TBOX_STYLE_GROUP_SCROLL,
    TBOX_STYLE_GROUP_GRID_PLACEMENT,
    TBOX_STYLE_GROUP_COUNT,
} tbox_style_group;

/* The group's values in `style`: its own, or the initial ones while its
 * pointer is NULL. Never NULL. */
const void *tbox_style_group_get(const tbox_style *style, tbox_style_group group);

/* A private copy of the group, made in `arena` from its current values and
 * stored in `style`, for the caller to change: groups are shared between
 * styles (inheritance, copies), so they are never written in place. NULL
 * when out of memory (the style keeps its old group). */
void *tbox_style_group_edit(tbox_style *style, tbox_style_group group, tbox_arena *arena);

/* `size` bytes of `current` copied into `arena` (NULL when out of memory
 * or without an arena): a fresh out-of-line group to fill and then point
 * the style at, starting from the current or initial values. */
void *tbox_style_group_copy(tbox_arena *arena, const void *current, size_t size);

/* Sets `size` bytes at `offset` of the group to `value`, through a copy
 * (tbox_style_group_edit) only when they differ: an element that keeps
 * its inherited values keeps pointing at its parent's group. */
void tbox_style_group_set(tbox_style *style, tbox_style_group group, tbox_arena *arena, size_t offset, const void *value, size_t size);

/* CSS custom properties (tbox_style_vars.c). */
typedef struct tbox_arena tbox_arena;

/* True when `computed` declares a custom property or uses var(). */
bool tbox_style_vars_present(const tbox_css_computed_style *computed);

/* True when some declaration of `computed` is an @property registration:
 * only then does var() substitution depend on the element's units (font
 * size, zoom) through tbox_style_registered_value. */
bool tbox_style_vars_registered_present(const tbox_css_computed_style *computed);

/* `computed` with every var() replaced -- by this element's own `--x`
 * declarations, then `inherited` -- and the custom declarations removed; a
 * declaration whose var() can't be resolved (no value, no fallback, or a
 * cycle) becomes `unset`. Everything lives in `arena`. `*out_own` receives
 * the element's custom-property set for its children (its own
 * declarations chained to `inherited`) when `keep_own`, else `inherited`. */
tbox_css_computed_style tbox_style_vars_substitute(const tbox_css_computed_style *computed, const tbox_style_units *units, const tbox_style_custom_properties *inherited, tbox_arena *arena, const tbox_style_custom_properties **out_own, bool keep_own);
bool tbox_style_vars_value(tbox_arena *arena, const tbox_style_units *units, tbox_string_view value,
    const tbox_css_computed_style *computed, const tbox_style_custom_properties *inherited, tbox_string_view *out);
bool tbox_style_rollbacks_present(const tbox_css_computed_style *computed,
    const tbox_style_custom_properties *inherited, tbox_arena *arena);

typedef void (*tbox_style_rollback_resolver)(tbox_style *out, const tbox_css_computed_style *computed, const void *userdata);
void tbox_style_rollbacks_apply(tbox_style *style, const tbox_style *parent,
    const tbox_css_computed_style *computed, tbox_arena *arena,
    tbox_style_rollback_resolver resolve, const void *userdata, double width, double height, bool quirks_table_color);

/* The value of custom property `name` in `set` (own or inherited), for
 * container style() queries; false when undefined. */
bool tbox_style_custom_property_get(const tbox_style_custom_properties *set, tbox_string_view name, tbox_string_view *out);

/* True when some declaration in `computed` uses light-dark(). */
bool tbox_style_light_dark_present(const tbox_css_computed_style *computed);

/* `computed` with every light-dark(<light>, <dark>) replaced by one of its
 * arguments (`dark` picks the second); a malformed one makes its
 * declaration `unset`. Everything lives in `arena`. */
tbox_css_computed_style tbox_style_light_dark_substitute(const tbox_css_computed_style *computed, bool dark, tbox_arena *arena);

typedef struct tbox_string_builder tbox_string_builder;

/* Shared counter representations for list markers and generated content. */
bool tbox_style_parse_content_string(tbox_string_view *text, tbox_string_builder *builder);
void tbox_style_counter_builtin(tbox_string_builder *builder, long value, tbox_string_view style);
bool tbox_style_counter_type_valid(tbox_string_view raw);
tbox_style_counter_styles *tbox_style_counter_styles_create(tbox_arena *arena, const tbox_css_cascade_source *sources, size_t count, double width, double height, bool reduced_motion);
tbox_string_view tbox_style_counter_format(tbox_arena *arena, const tbox_style_counter_styles *styles, tbox_string_view name, long value, bool marker);

/* Generated content -- ::before/::after, counters, quotes
 * (tbox_style_generated.c). One state per tbox_style_resolve_tree walk,
 * fed in document order. */
typedef struct tbox_style_generated tbox_style_generated;

/* NULL (nothing to do) when no rule in `sources` targets ::before or
 * ::after; else a state in `arena`. */
tbox_style_generated *tbox_style_generated_create(tbox_arena *arena, const tbox_css_cascade_source *sources, size_t source_count, const tbox_style_counter_styles *counter_styles);

/* Whether a rule ends in ::before (`which` 0) or ::after (1). */
bool tbox_style_generated_wants(const tbox_style_generated *generated, int which);

/* Whether `element` can have ::before/::after boxes (not a replaced or
 * void element, nor a form control drawn by tbox). */
bool tbox_style_generated_allowed(const tbox_html_node *element);

/* Applies counter-reset, counter-increment and counter-set (in that order)
 * declared in `computed`; counters a reset creates are scoped to the
 * children of `scope_parent` from here on. */
void tbox_style_generated_counters(tbox_style_generated *generated, const tbox_html_node *scope_parent, const tbox_css_computed_style *computed);

/* `quotes` declared in `computed` becomes the current list; the previous
 * one is returned for tbox_style_generated_restore_quotes. */
const void *tbox_style_generated_quotes(tbox_style_generated *generated, const tbox_css_computed_style *computed);
void tbox_style_generated_restore_quotes(tbox_style_generated *generated, const void *previous);

/* The text of `content` in `computed` (strings, attr(), counter(),
 * counters(), quotes). False when it generates no box (none, normal,
 * missing, or nothing usable such as a lone url()). */
bool tbox_style_generated_content(tbox_style_generated *generated, const tbox_html_node *element, const tbox_css_computed_style *computed, tbox_string_view *out);

/* A detached synthetic element `::before`/`::after` (`which` 0/1) whose
 * parent pointer is `element`, with one TEXT child holding `text` (none
 * when empty). tbox_layout_build links it in while it lays out. */
tbox_html_node *tbox_style_generated_node(tbox_style_generated *generated, const tbox_html_node *element, int which, tbox_string_view text);

/* Leaving `element`: drops the counters its children created. */
void tbox_style_generated_leave(tbox_style_generated *generated, const tbox_html_node *element);

/* Resolves the control parts `node` has (::slider-thumb, ::selection...)
 * against its own already-resolved `style` and stores them, allocated in
 * `arena`, in style->parts. See tbox_style_part. */
/* Whether `node` styled `style` has any part tbox_style_resolve_parts
 * resolves (it changes nothing otherwise). */
bool tbox_style_has_parts(const tbox_html_node *node, const tbox_style *style);
void tbox_style_resolve_parts(const tbox_html_node *node, tbox_style *style, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height, bool reduced_motion, tbox_arena *arena);

bool tbox_style_composition_declaration_valid(tbox_string_view name, tbox_string_view value);

/* Whether `property` is one the *_declaration_valid functions above check
 * (any -webkit- name included); every other property passes all of them,
 * so the cascade skips them. tests/style/test_style.c keeps the two in
 * step. */
bool tbox_style_declaration_checked(tbox_string_view property);
bool tbox_style_declaration_valid(tbox_string_view property, tbox_string_view value);
bool tbox_style_values_declaration_valid(tbox_string_view property, tbox_string_view value);
bool tbox_style_parse_display(tbox_string_view value, tbox_style_display *out);
bool tbox_style_parse_font_size(tbox_string_view value, double parent_size, const tbox_style_units *units, double *out);

/* The `index`th name of the table tbox_style_declaration_checked searches,
 * NULL past the last one (for that test). */
const char *tbox_style_checked_property(size_t index);

#endif /* TBOX_STYLE_INTERNAL_H */
