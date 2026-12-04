#include "layout/tbox_layout_internal.h"
#include "render/tbox_render_internal.h"
#include "tbox_context_internal.h"
#include <math.h>

/* `rail` is the track less the thumb's margins: where the thumb travels. */
typedef struct tbox_scrollbar_geometry {
    tbox_rect track, rail, thumb;
    double max_scroll;
} tbox_scrollbar_geometry;

static tbox_scroll_axis *tbox_context_scroll_state(tbox_context *ctx, const tbox_html_node *node, bool horizontal);
static bool tbox_context_scrollbar_geometry(const tbox_layout_box *box, double offset, bool horizontal, tbox_scrollbar_geometry *out);
static tbox_scroll_axis *tbox_context_existing_scroll_state(tbox_context *ctx, const tbox_html_node *node, bool horizontal);
static void tbox_context_paint_scrollbars(tbox_context *ctx, const tbox_layout_box *box, tbox_vector *items);
static const tbox_layout_box *tbox_context_scrollbar_at(const tbox_layout_box *box, double x, double y, bool has_clip, tbox_rect clip);

static tbox_scroll_axis *tbox_context_scroll_state(tbox_context *ctx, const tbox_html_node *node, bool horizontal) {
    for (tbox_scroll_state *state = ctx->scroll_states; state != NULL; state = state->next)
        if (state->node == node)
            return &state->axes[horizontal];
    tbox_scroll_state *state = calloc(1, sizeof(*state));
    if (state == NULL)
        return NULL;
    state->node        = node;
    state->next        = ctx->scroll_states;
    ctx->scroll_states = state;
    return &state->axes[horizontal];
}

static bool tbox_context_scrolls(const tbox_layout_box *box, bool horizontal) {
    if (box->style == NULL)
        return false;
    tbox_style_overflow value = horizontal ? box->style->overflow_x : box->style->overflow_y;
    return value == TBOX_STYLE_OVERFLOW_Y_AUTO || value == TBOX_STYLE_OVERFLOW_Y_SCROLL;
}

static bool tbox_context_scrolls_programmatically(const tbox_layout_box *box, bool horizontal) {
    return tbox_context_scrolls(box, horizontal) || (box->style != NULL && (horizontal ? box->style->overflow_x : box->style->overflow_y) == TBOX_STYLE_OVERFLOW_Y_HIDDEN);
}

static double tbox_context_scroll_min(const tbox_layout_box *box, bool horizontal) {
    return horizontal ? box->scroll_content_left : 0.0;
}

static double tbox_context_scroll_max(const tbox_layout_box *box, bool horizontal) {
    double end = horizontal ? box->scroll_content_left + box->scroll_content_width - box->content_box.width : box->scroll_content_height - box->content_box.height;
    return end > 0.0 ? end : 0.0;
}

static tbox_style_scroll_snap_type tbox_context_snap_type(const tbox_style *style, bool horizontal) {
    return style == NULL ? TBOX_STYLE_SCROLL_SNAP_NONE : horizontal ? style->scroll_snap_type_x : style->scroll_snap_type;
}

#define TBOX_SCROLL_SMOOTH_SECONDS 0.3

/* Eases `state` to `target` from where it is now, which
 * tbox_context_apply_scroll advances frame by frame; at once with the
 * reduced-motion preference. */
static void tbox_context_scroll_glide(tbox_context *ctx, tbox_scroll_axis *state, double target) {
    if (ctx->prefers_reduced_motion) {
        state->animating = false;
        state->y         = target;
        return;
    }
    state->animating  = true;
    state->from_y     = state->y;
    state->target_y   = target;
    state->start_time = ctx->animation_time;
    tbox_context_wake_at(ctx, -INFINITY);
}

/* Scrolls `state` (of a container styled `style`) to `target`: at once,
 * or -- with scroll-behavior: smooth and no reduced-motion preference --
 * gliding there. */
static void tbox_context_scroll_to(tbox_context *ctx, tbox_scroll_axis *state, const tbox_style *style, double target) {
    if (style == NULL || !style->scroll_behavior_smooth) {
        state->animating = false;
        state->y         = target;
        return;
    }
    tbox_context_scroll_glide(ctx, state, target);
}

#define TBOX_SCROLL_SNAP_IDLE_SECONDS 0.15

/* A scroll of a snapping container (`style`) by a user gesture: the snap
 * happens once no gesture moved it for TBOX_SCROLL_SNAP_IDLE_SECONDS
 * (`immediate`: at the next frame). */
static void tbox_context_scroll_moved(tbox_context *ctx, tbox_scroll_axis *state, const tbox_style *style, double origin, bool immediate, bool horizontal) {
    if (tbox_context_snap_type(style, horizontal) == TBOX_STYLE_SCROLL_SNAP_NONE)
        return;
    if (!state->snap_pending)
        state->snap_origin_y = origin;
    state->snap_node = NULL;
    state->snap_initialized = true;
    state->snap_pending = true;
    /* the idle wait starts at the next frame: ctx->animation_time is the
     * last frame's, maybe long ago */
    state->snap_time = immediate ? -INFINITY : NAN;
    tbox_context_wake_at(ctx, -INFINITY);
}

/* Advances a smooth scroll to ctx->animation_time. */
static void tbox_context_scroll_step(tbox_context *ctx, tbox_scroll_axis *state) {
    if (!state->animating)
        return;
    double t = (ctx->animation_time - state->start_time) / TBOX_SCROLL_SMOOTH_SECONDS;
    if (t >= 1.0 || t < 0.0) {
        state->y         = state->target_y;
        state->animating = false;
        return;
    }
    double eased = t < 0.5 ? 4.0 * t * t * t : 1.0 - pow(-2.0 * t + 2.0, 3.0) / 2.0;
    state->y     = state->from_y + (state->target_y - state->from_y) * eased;
    tbox_context_wake_at(ctx, -INFINITY);
}

void tbox_context_apply_scroll(tbox_context *ctx, tbox_layout_box *box) {
    for (; box != NULL; box = box->next_sibling) {
        tbox_scroll_axis *states[2] = {0};
        /* Both offsets are current before snap checks the other axis.
         * Keep descendants unshifted until both axes have been selected. */
        for (int axis = 0; box->node != NULL && axis < 2; axis++) {
            bool horizontal = axis != 0;
            if (!tbox_context_scrolls_programmatically(box, horizontal))
                continue;
            tbox_scroll_axis *state = tbox_context_scroll_state(ctx, box->node, horizontal);
            states[axis] = state;
            if (state != NULL) {
                tbox_context_scroll_step(ctx, state);
                double max_y = tbox_context_scroll_max(box, horizontal);
                double min_y = tbox_context_scroll_min(box, horizontal);
                if (max_y < 0.0)
                    max_y = 0.0;
                if (state->y > max_y)
                    state->y = max_y;
                if (state->y < min_y)
                    state->y = min_y;
            }
        }
        for (int axis = 0; axis < 2; axis++) {
            bool horizontal = axis != 0;
            tbox_scroll_axis *state = states[axis];
            if (state != NULL) {
                double max_y = tbox_context_scroll_max(box, horizontal);
                double min_y = tbox_context_scroll_min(box, horizontal);
                double other_offset = states[1-axis] != NULL ? states[1-axis]->y : 0.0;
                if (state->snap_pending && isnan(state->snap_time))
                    state->snap_time = ctx->animation_time;
                if (tbox_context_snap_type(box->style, horizontal) == TBOX_STYLE_SCROLL_SNAP_NONE) {
                    state->snap_pending = false;
                    state->snap_node = NULL;
                    state->snap_initialized = false;
                } else if (state->snap_pending && !state->animating && ctx->animation_time - state->snap_time >= TBOX_SCROLL_SNAP_IDLE_SECONDS) {
                    state->snap_pending = false;
                    tbox_scroll_snap_target target;
                    if (tbox_context_snap_target(box, state->y, state->snap_origin_y, min_y, max_y, horizontal, other_offset, NULL, &target)) {
                        state->snap_node = target.node;
                        if (fabs(target.position - state->y) > 0.25) {
                            tbox_context_scroll_glide(ctx, state, target.position);
                            tbox_context_scroll_step(ctx, state);
                        }
                    }
                } else if (state->snap_pending) {
                    tbox_context_wake_at(ctx, state->animating ? -INFINITY : state->snap_time + TBOX_SCROLL_SNAP_IDLE_SECONDS);
                } else if (!state->animating && !(ctx->scroll_drag_node == box->node && ctx->scroll_drag_horizontal == horizontal)) {
                    tbox_scroll_snap_target target;
                    const tbox_html_node *previous = state->snap_node;
                    bool initial = !state->snap_initialized;
                    state->snap_initialized = true;
                    state->snap_node = NULL;
                    if (tbox_context_snap_target(box, state->y, state->y, min_y, max_y, horizontal, other_offset, previous, &target)) {
                        state->snap_node = target.node;
                        if (previous == target.node || initial) state->y = target.position;
                        else tbox_context_scroll_to(ctx, state, box->style, target.position);
                    }
                }
            }
        }
        double dx = states[1] != NULL ? -states[1]->y : 0.0;
        double dy = states[0] != NULL ? -states[0]->y : 0.0;
        if (dx != 0.0 || dy != 0.0) tbox_layout_scroll_content(box, dx, dy);
        tbox_context_apply_scroll(ctx, box->first_child);
    }
}

/* Insets constrain the border box to the sticky view rectangle, but its
 * position box may not escape the containing block. */
static double tbox_context_sticky_axis(const tbox_layout_box *box, tbox_rect port, bool horizontal) {
    const tbox_style *style = box->style;
    int first = horizontal ? 3 : 0, last = horizontal ? 1 : 2;
    bool has_first = style->offset[first].kind != TBOX_STYLE_LENGTH_AUTO;
    bool has_last  = style->offset[last].kind != TBOX_STYLE_LENGTH_AUTO;
    if (!has_first && !has_last)
        return 0.0;
    const tbox_layout_box *parent = box->parent;
    double port_start = horizontal ? port.x : port.y, port_size = horizontal ? port.width : port.height;
    double start        = horizontal ? box->border_box.x : box->border_box.y;
    double size         = horizontal ? box->border_box.width : box->border_box.height;
    double margin_start = horizontal ? box->margin_box.x : box->margin_box.y;
    double margin_size  = horizontal ? box->margin_box.width : box->margin_box.height;
    double parent_start = horizontal ? parent->content_box.x : parent->content_box.y;
    double parent_size  = horizontal ? parent->content_box.width : parent->content_box.height;
    /* The normal-flow equation may put unused overconstraint space into
     * margin_box. That space is not a declared margin of the position box. */
    double leading  = style->margin[first].kind == TBOX_STYLE_LENGTH_AUTO ? start - margin_start : tbox_style_length_resolve(style->margin[first], parent->content_box.width);
    double trailing = style->margin[last].kind == TBOX_STYLE_LENGTH_AUTO ? margin_start + margin_size - start - size : tbox_style_length_resolve(style->margin[last], parent->content_box.width);
    margin_start    = start - leading;
    margin_size     = leading + size + trailing;
    double low      = port_start + (has_first ? tbox_style_length_resolve(style->offset[first], port_size) : 0.0);
    double high     = port_start + port_size - (has_last ? tbox_style_length_resolve(style->offset[last], port_size) : 0.0);
    bool reverse    = horizontal && parent->style != NULL && parent->style->direction_rtl;
    if (high - low < size) {
        if (reverse)
            low = high - size;
        else
            high = low + size;
    }
    double delta = 0.0;
    if (has_first && start < low)
        delta = low - start;
    if (has_last && start + size + delta > high)
        delta = high - start - size;
    if (delta > 0.0) {
        double room = parent_start + parent_size - margin_start - margin_size;
        if (delta > room)
            delta = room > 0.0 ? room : 0.0;
    } else if (delta < 0.0) {
        double room = margin_start - parent_start;
        if (-delta > room)
            delta = room > 0.0 ? -room : 0.0;
    }
    return delta;
}

static void tbox_context_stick(tbox_layout_box *box, tbox_rect scrollport) {
    for (; box != NULL; box = box->next_sibling) {
        const tbox_style *style = box->style;
        if (style != NULL && style->position == TBOX_STYLE_POSITION_STICKY && box->parent != NULL) {
            double dx = tbox_context_sticky_axis(box, scrollport, true);
            double dy = tbox_context_sticky_axis(box, scrollport, false);
            if (dx != 0.0 || dy != 0.0)
                tbox_layout_translate_contained(box, dx, dy);
        }
        tbox_rect child_port = scrollport;
        if (tbox_context_scrolls_programmatically(box, true)) {
            child_port.x     = box->padding_box.x;
            child_port.width = box->padding_box.width;
        }
        if (tbox_context_scrolls_programmatically(box, false)) {
            child_port.y      = box->padding_box.y;
            child_port.height = box->padding_box.height;
        }
        tbox_context_stick(box->first_child, child_port);
    }
}

void tbox_context_apply_sticky(tbox_context *ctx, double viewport_width, double viewport_height) {
    tbox_context_stick(ctx->root, (tbox_rect){ 0.0, 0.0, viewport_width, viewport_height });
}

void tbox_context_reveal_focused(tbox_context *ctx) {
    if (!ctx->focus_scroll_pending)
        return;
    ctx->focus_scroll_pending = false;
    if (ctx->focused_node == NULL)
        return;
    tbox_layout_box *focused = (tbox_layout_box *)tbox_context_find_box(ctx->root, ctx->focused_node);
    if (focused == NULL)
        return;
    for (tbox_layout_box *ancestor = focused->parent; ancestor != NULL; ancestor = ancestor->parent) {
        for (int axis = 0; axis < 2; axis++) {
            bool horizontal = axis != 0;
            if (!tbox_context_scrolls_programmatically(ancestor, horizontal) || ancestor->node == NULL)
                continue;
            double max_scroll = tbox_context_scroll_max(ancestor, horizontal);
            double min_scroll = tbox_context_scroll_min(ancestor, horizontal);
            if (max_scroll <= min_scroll)
                continue;
            tbox_scroll_axis *state = tbox_context_scroll_state(ctx, ancestor->node, horizontal);
            if (state == NULL)
                continue;
            /* scroll-padding shrinks the scrollport, scroll-margin grows the
             * element's box; percentages of scroll-padding are of the port. */
            tbox_rect visible = ancestor->padding_box;
            tbox_rect item    = focused->border_box;
            if (horizontal) {
                visible = (tbox_rect){ visible.y, visible.x, visible.height, visible.width };
                item    = (tbox_rect){ item.y, item.x, item.height, item.width };
            }
            double port = visible.height;
            int first = horizontal ? 3 : 0, last = horizontal ? 1 : 2;
            const tbox_style_length *padding = tbox_style_scroll_spacing_of(ancestor->style)->scroll_padding;
            double view_top                  = visible.y + (padding[first].kind == TBOX_STYLE_LENGTH_AUTO ? 0.0 : tbox_style_length_resolve(padding[first], port));
            double view_bottom               = visible.y + port - (padding[last].kind == TBOX_STYLE_LENGTH_AUTO ? 0.0 : tbox_style_length_resolve(padding[last], port));
            const tbox_style_length *margin  = focused->style != NULL ? tbox_style_scroll_spacing_of(focused->style)->scroll_margin : NULL;
            double item_top                  = item.y - (margin != NULL ? tbox_style_length_resolve(margin[first], port) : 0.0);
            double item_bottom               = item.y + item.height + (margin != NULL ? tbox_style_length_resolve(margin[last], port) : 0.0);
            double delta                     = 0.0;
            if (item_top < view_top && item_bottom > view_bottom) {
                continue; /* taller than the viewport and already spans it */
            } else if (item_top < view_top) {
                delta = item_top - view_top;
            } else if (item_bottom > view_bottom) {
                delta = item_bottom - view_bottom;
            }
            double next = state->y + delta;
            if (next < min_scroll)
                next = min_scroll;
            if (next > max_scroll)
                next = max_scroll;
            if (next != state->y) {
                double before = state->y;
                tbox_context_scroll_to(ctx, state, ancestor->style, next);
                tbox_layout_scroll_content(ancestor, horizontal ? -(state->y - before) : 0.0, horizontal ? 0.0 : -(state->y - before)); /* 0 when smooth: it starts next frame */
            }
        }
    }
}

static bool tbox_context_scrollbar_geometry(const tbox_layout_box *box, double offset, bool horizontal, tbox_scrollbar_geometry *out) {
    if (box == NULL || box->style == NULL || !tbox_context_scrolls(box, horizontal) || box->style->visibility_hidden || box->node == NULL || box->padding_box.width <= 0.0 || box->padding_box.height <= 0.0 || (horizontal ? box->content_box.width : box->content_box.height) <= 0.0)
        return false;
    double minimum_offset = tbox_context_scroll_min(box, horizontal);
    double max_scroll     = tbox_context_scroll_max(box, horizontal) - minimum_offset;
    offset -= minimum_offset;
    tbox_style_overflow overflow = horizontal ? box->style->overflow_x : box->style->overflow_y;
    if (max_scroll <= 0.0 && overflow != TBOX_STYLE_OVERFLOW_Y_SCROLL)
        return false;
    if (max_scroll < 0.0)
        max_scroll = 0.0;
    /* The width is ::-tbox-scrollbar-track's or scrollbar-width's; none
     * keeps scrolling but paints and hit-tests no bar (see
     * tbox_context_scrollbar_visible), measured here as the default. */
    tbox_rect port = box->padding_box;
    if (horizontal)
        port = (tbox_rect){ port.y, port.x, port.height, port.width };
    double bar = tbox_style_scrollbar_size(box->style, box->padding_box.width);
    if (bar <= 0.0)
        bar = 10.0;
    double width    = port.width < bar ? port.width : bar;
    tbox_rect track = { port.x + port.width - width, port.y, width, port.height };
    if (tbox_context_scrolls(box, !horizontal) && ((horizontal ? box->style->overflow_y : box->style->overflow_x) == TBOX_STYLE_OVERFLOW_Y_SCROLL || tbox_context_scroll_max(box, !horizontal) > tbox_context_scroll_min(box, !horizontal)))
        track.height -= width;
    if (track.height <= 0.0)
        return false;
    /* A `resize` handle in the same corner takes the track's bottom. */
    tbox_rect handle;
    bool resizable = tbox_context_resizer_rect(box, &handle);
    if (horizontal && resizable)
        handle = (tbox_rect){ handle.y, handle.x, handle.height, handle.width };
    if (resizable && handle.x + handle.width > track.x && handle.y < track.y + track.height) {
        track.height = handle.y - track.y;
        if (track.height <= 0.0)
            return false;
    }
    /* ::-tbox-scrollbar-thumb: `margin` insets it in the track (a % of the
     * track's width), min-width/min-height set its shortest length. */
    const tbox_style_part_style *thumb = tbox_context_part(box->style, TBOX_STYLE_PART_SCROLLBAR_THUMB);
    double margins[4];
    for (size_t i = 0; i < 4; i++) {
        margins[i] = tbox_style_length_resolve(thumb->margin[horizontal ? (size_t[]){ 3, 2, 1, 0 }[i] : i], track.width);
        if (!(margins[i] > 0.0))
            margins[i] = 0.0;
    }
    tbox_rect rail = { track.x + margins[3], track.y + margins[0], track.width - margins[1] - margins[3], track.height - margins[0] - margins[2] };
    if (rail.width < 0.0)
        rail.width = 0.0;
    if (rail.height < 0.0)
        rail.height = 0.0;
    double thumb_height = rail.height > 0.0 ? rail.height * rail.height / (rail.height + max_scroll) : 0.0;
    double minimum      = tbox_context_part_size(horizontal ? thumb->min_width : thumb->min_height, rail.height, 18.0);
    if (thumb_height < minimum)
        thumb_height = minimum;
    if (thumb_height > rail.height)
        thumb_height = rail.height;
    double clamped = offset < 0.0 ? 0.0 : (offset > max_scroll ? max_scroll : offset);
    double travel  = rail.height - thumb_height;
    *out           = (tbox_scrollbar_geometry){
        .track      = track,
        .rail       = rail,
        .thumb      = { rail.x, rail.y + (max_scroll > 0.0 ? travel * clamped / max_scroll : 0.0), rail.width, thumb_height },
        .max_scroll = max_scroll,
    };
    if (horizontal) {
        tbox_rect *rects[] = { &out->track, &out->rail, &out->thumb };
        for (size_t i = 0; i < 3; i++) {
            tbox_rect r = *rects[i];
            *rects[i]   = (tbox_rect){ r.y, r.x, r.height, r.width };
        }
    }
    return true;
}

static bool tbox_context_scrollbar_visible(const tbox_layout_box *box) {
    return box->style != NULL && box->style->scrollbar_width != TBOX_STYLE_SCROLLBAR_WIDTH_NONE;
}

static tbox_rect tbox_context_scrollport(const tbox_layout_box *box) {
    return tbox_render_overflow_clip(box);
}

static tbox_scroll_axis *tbox_context_existing_scroll_state(tbox_context *ctx, const tbox_html_node *node, bool horizontal) {
    for (tbox_scroll_state *state = ctx->scroll_states; state != NULL; state = state->next)
        if (state->node == node)
            return &state->axes[horizontal];
    return NULL;
}

double tbox_context_scroll_offset(tbox_context *ctx, const tbox_html_node *node) {
    const tbox_scroll_axis *state = node != NULL ? tbox_context_existing_scroll_state(ctx, node, false) : NULL;
    return state != NULL ? state->y : 0.0;
}

void tbox_context_scroll_set_offset(tbox_context *ctx, const tbox_html_node *node, double y) {
    tbox_scroll_axis *state = node != NULL ? tbox_context_scroll_state(ctx, node, false) : NULL;
    if (state == NULL)
        return;
    state->y         = y > 0.0 ? y : 0.0;
    state->animating = false;
    tbox_context_wake_at(ctx, -INFINITY);
}

/* The track and thumb are the ::-tbox-scrollbar-track/-thumb parts; the
 * thumb's :active variant while it is dragged, :hover while the pointer is
 * on it. Undeclared colors fall back to scrollbar-color, then the built-in
 * grays. */
static void tbox_context_paint_scrollbars(tbox_context *ctx, const tbox_layout_box *box, tbox_vector *items) {
    for (; box != NULL; box = box->next_sibling) {
        for (int axis = 0; axis < 2; axis++) {
            bool horizontal = axis != 0;
            tbox_scrollbar_geometry geometry;
            const tbox_scroll_axis *state = box->node != NULL ? tbox_context_existing_scroll_state(ctx, box->node, horizontal) : NULL;
            if (tbox_context_scrollbar_visible(box) && tbox_context_scrollbar_geometry(box, state != NULL ? state->y : 0.0, horizontal, &geometry)) {
                /* Scrollbars are appended after content: wrap them in the same
                 * ancestor polygon intersections instead of escaping the clip. */
                size_t polygon_count = 0;
                for (const tbox_layout_box *ancestor = box; ancestor != NULL; ancestor = ancestor->parent) {
                    if (ancestor->style == NULL || tbox_style_clip_path_of(ancestor->style)->kind != TBOX_STYLE_CLIP_PATH_POLYGON)
                        continue;
                    tbox_paint_op *op = tbox_vector_push(items);
                    *op               = (tbox_paint_op){
                                      .kind                = TBOX_PAINT_LAYER_BEGIN,
                                      .color               = { 0, 0, 0, 255 },
                                      .polygon_clip        = tbox_render_resolve_polygon(ancestor, &ctx->frame_arena),
                                      .polygon_clip_origin = { ancestor->border_box.x, ancestor->border_box.y },
                    };
                    polygon_count++;
                }
                /* scrollbar-color, alpha 0 being the default colors (a
                 * transparent track by default). */
                tbox_css_rgba track_color  = box->style->scrollbar_track_color.a != 0 ? box->style->scrollbar_track_color : (tbox_css_rgba){ 0, 0, 0, 0 };
                tbox_css_rgba thumb_color  = box->style->scrollbar_thumb_color.a != 0 ? box->style->scrollbar_thumb_color : (tbox_css_rgba){ 100, 110, 122, 255 };
                tbox_style_part thumb_part = ctx->scroll_drag_node == box->node && ctx->scroll_drag_horizontal == horizontal ? TBOX_STYLE_PART_SCROLLBAR_THUMB_ACTIVE : ctx->scroll_thumb_hover == box->node && ctx->scroll_thumb_hover_horizontal == horizontal ? TBOX_STYLE_PART_SCROLLBAR_THUMB_HOVER : TBOX_STYLE_PART_SCROLLBAR_THUMB;
                tbox_rect clip             = geometry.track;
                for (const tbox_layout_box *ancestor = box->parent; ancestor != NULL; ancestor = ancestor->parent)
                    if (ancestor->style != NULL && (ancestor->style->overflow_y != TBOX_STYLE_OVERFLOW_Y_VISIBLE || ancestor->style->overflow_x != TBOX_STYLE_OVERFLOW_Y_VISIBLE))
                        clip = tbox_context_rect_intersection(clip, tbox_context_scrollport(ancestor));
                tbox_context_paint_part(items, geometry.track, tbox_context_part(box->style, TBOX_STYLE_PART_SCROLLBAR_TRACK), track_color, true, clip);
                tbox_context_paint_part(items, geometry.thumb, tbox_context_part(box->style, thumb_part), thumb_color, true, clip);
                for (size_t i = 0; i < polygon_count; i++) {
                    tbox_paint_op *op = tbox_vector_push(items);
                    *op               = (tbox_paint_op){ .kind = TBOX_PAINT_LAYER_END };
                }
            }
        }
        tbox_context_paint_scrollbars(ctx, box->first_child, items);
    }
}

void tbox_context_paint_scroll_overlay(tbox_context *ctx, tbox_vector *items) {
    tbox_context_paint_scrollbars(ctx, ctx->root, items);
    tbox_context_paint_resizers(ctx, ctx->root, items);
}

const tbox_html_node *tbox_context_scrollbar_thumb_at(tbox_context *ctx, double x, double y, bool *horizontal) {
    const tbox_layout_box *box = ctx->root != NULL ? tbox_context_scrollbar_at(ctx->root, x, y, false, (tbox_rect){ 0 }) : NULL;
    if (box == NULL)
        return NULL;
    for (int axis = 0; axis < 2; axis++) {
        const tbox_scroll_axis *state = tbox_context_existing_scroll_state(ctx, box->node, axis != 0);
        tbox_scrollbar_geometry geometry;
        if (tbox_context_scrollbar_geometry(box, state != NULL ? state->y : 0.0, axis != 0, &geometry) && tbox_context_point_in_rect(geometry.thumb, x, y)) {
            if (horizontal != NULL) *horizontal = axis != 0;
            return box->node;
        }
    }
    return NULL;
}

static const tbox_layout_box *tbox_context_scrollbar_at(const tbox_layout_box *box, double x, double y, bool has_clip, tbox_rect clip) {
    const tbox_layout_box *last = NULL;
    for (; box != NULL; box = box->next_sibling) {
        if ((has_clip && !tbox_render_clip_contains(clip, x, y)) || !tbox_context_in_polygon_clips(box, x, y))
            continue;
        tbox_scrollbar_geometry geometry;
        if ((box->style == NULL || !box->style->pointer_events_none) && tbox_context_scrollbar_visible(box)) {
            for (int axis = 0; axis < 2; axis++)
                if (tbox_context_scrollbar_geometry(box, 0.0, axis != 0, &geometry) && tbox_context_point_in_rect(geometry.track, x, y))
                    last = box;
        }
        bool child_has_clip  = has_clip;
        tbox_rect child_clip = clip;
        if (box->style != NULL && (box->style->overflow_y != TBOX_STYLE_OVERFLOW_Y_VISIBLE || box->style->overflow_x != TBOX_STYLE_OVERFLOW_Y_VISIBLE)) {
            tbox_rect scrollport = tbox_context_scrollport(box);
            child_clip           = has_clip ? tbox_context_rect_intersection(clip, scrollport) : scrollport;
            child_has_clip       = true;
        }
        const tbox_layout_box *child = tbox_context_scrollbar_at(box->first_child, x, y, child_has_clip, child_clip);
        if (child != NULL)
            last = child;
    }
    return last;
}

static bool tbox_context_scroll_axis_by(tbox_context *ctx, double x, double y, double delta_y, bool horizontal) {
    if (ctx == NULL || ctx->root == NULL || delta_y == 0.0)
        return false;
    if (!horizontal && tbox_context_file_popup_scroll(ctx, x, y, delta_y))
        return true;
    if (!horizontal && tbox_context_select_popup_scroll(ctx, x, y, delta_y))
        return true;
    const tbox_layout_box *box = tbox_context_hit_test(ctx, x, y);
    for (; box != NULL; box = box->parent) {
        if (!horizontal && tbox_context_is_textarea(box->node)) {
            tbox_text_field *field = tbox_context_text_field(ctx, box->node);
            if (field == NULL)
                return false;
            double max_y = box->scroll_content_height - box->content_box.height;
            if (max_y < 0.0)
                max_y = 0.0;
            double next = field->scroll_y + delta_y;
            if (next < 0.0)
                next = 0.0;
            if (next > max_y)
                next = max_y;
            if (next != field->scroll_y) {
                field->scroll_y = next;
                field->reveal   = false;
                return true;
            }
            /* At its limit: overscroll-behavior decides whether to chain. */
            if (box->style != NULL && box->style->overscroll_y != TBOX_STYLE_OVERSCROLL_AUTO)
                return false;
        }
        if (!tbox_context_scrolls(box, horizontal) || box->node == NULL)
            continue;
        double max_y = tbox_context_scroll_max(box, horizontal);
        double min_y = tbox_context_scroll_min(box, horizontal);
        if (max_y <= min_y) {
            if ((horizontal ? box->style->overscroll_x : box->style->overscroll_y) != TBOX_STYLE_OVERSCROLL_AUTO)
                return false;
            continue;
        }
        tbox_scroll_axis *state = tbox_context_scroll_state(ctx, box->node, horizontal);
        if (state == NULL)
            return false;
        double next = state->y + delta_y;
        if (next < min_y)
            next = min_y;
        if (next > max_y)
            next = max_y;
        if (next == state->y) {
            if ((horizontal ? box->style->overscroll_x : box->style->overscroll_y) != TBOX_STYLE_OVERSCROLL_AUTO)
                return false;
            continue;
        }
        double before    = state->y;
        state->y         = next; /* the wheel is direct manipulation: never smoothed */
        state->animating = false;
        tbox_context_scroll_moved(ctx, state, box->style, before, false, horizontal);
        return true;
    }
    return false;
}

bool tbox_context_scroll_axes(tbox_context *ctx, double x, double y, double delta_x, double delta_y) {
    if (ctx == NULL || !isfinite(delta_x) || !isfinite(delta_y))
        return false;
    bool moved_x = tbox_context_scroll_axis_by(ctx, x, y, delta_x, true);
    bool moved_y = tbox_context_scroll_axis_by(ctx, x, y, delta_y, false);
    return moved_x || moved_y;
}

bool tbox_context_scroll(tbox_context *ctx, double x, double y, double delta_y) {
    return tbox_context_scroll_axes(ctx, x, y, 0.0, delta_y);
}

bool tbox_context_scrollbar_press(tbox_context *ctx, double x, double y) {
    if (ctx == NULL)
        return false;
    if (tbox_context_file_popup_contains(ctx, x, y) || tbox_context_date_popup_contains(ctx, x, y) || tbox_context_color_popup_contains(ctx, x, y) || tbox_context_select_popup_contains(ctx, x, y))
        return false;
    ctx->scroll_drag_node        = NULL;
    ctx->scroll_pointer_consumed = false;
    if (tbox_context_resize_press(ctx, x, y)) {
        ctx->scroll_pointer_consumed = true;
        return true;
    }
    const tbox_layout_box *box = tbox_context_scrollbar_at(ctx->root, x, y, false, (tbox_rect){ 0 });
    if (box == NULL)
        return false;
    ctx->scroll_pointer_consumed = true;
    tbox_scrollbar_geometry geometry;
    bool horizontal = false;
    if (!tbox_context_scrollbar_geometry(box, 0.0, false, &geometry) || !tbox_context_point_in_rect(geometry.track, x, y))
        horizontal = true;
    ctx->scroll_drag_horizontal = horizontal;
    tbox_scroll_axis *state     = tbox_context_scroll_state(ctx, box->node, horizontal);
    if (state == NULL)
        return true;
    if (!tbox_context_scrollbar_geometry(box, state->y, horizontal, &geometry))
        return true;
    if (tbox_context_point_in_rect(geometry.thumb, x, y)) {
        ctx->scroll_drag_node   = box->node;
        ctx->scroll_drag_grab_y = horizontal ? x - geometry.thumb.x : y - geometry.thumb.y;
        state->snap_pending     = false;
        state->snap_node        = NULL;
        state->snap_initialized = true;
        state->snap_origin_y    = state->y;
    } else {
        /* A page per track click, from where a running smooth scroll is
         * heading, so quick clicks add up. */
        double page    = horizontal ? box->content_box.width : box->content_box.height;
        double from    = state->animating ? state->target_y : state->y;
        double target  = from + (horizontal ? (x < geometry.thumb.x ? -page : page) : (y < geometry.thumb.y ? -page : page));
        double minimum = tbox_context_scroll_min(box, horizontal);
        if (target < minimum)
            target = minimum;
        if (target > minimum + geometry.max_scroll)
            target = minimum + geometry.max_scroll;
        tbox_context_scroll_to(ctx, state, box->style, target);
        tbox_context_scroll_moved(ctx, state, box->style, from, true, horizontal);
    }
    return true;
}

bool tbox_context_scrollbar_drag(tbox_context *ctx, double x, double y) {
    if (ctx == NULL || !ctx->scroll_pointer_consumed)
        return false;
    if (ctx->resize_drag_node != NULL)
        return tbox_context_resize_drag(ctx, x, y);
    if (ctx->scroll_drag_node == NULL)
        return true;
    const tbox_layout_box *box = tbox_context_find_box(ctx->root, ctx->scroll_drag_node);
    tbox_scroll_axis *state    = tbox_context_existing_scroll_state(ctx, ctx->scroll_drag_node, ctx->scroll_drag_horizontal);
    tbox_scrollbar_geometry geometry;
    if (box == NULL || state == NULL || !tbox_context_scrollbar_geometry(box, state->y, ctx->scroll_drag_horizontal, &geometry)) {
        ctx->scroll_drag_node = NULL;
        return true;
    }
    bool horizontal = ctx->scroll_drag_horizontal;
    double travel   = horizontal ? geometry.rail.width - geometry.thumb.width : geometry.rail.height - geometry.thumb.height;
    if (travel > 0.0) {
        double thumb_y = (horizontal ? x - geometry.rail.x : y - geometry.rail.y) - ctx->scroll_drag_grab_y;
        if (thumb_y < 0.0)
            thumb_y = 0.0;
        if (thumb_y > travel)
            thumb_y = travel;
        state->y         = tbox_context_scroll_min(box, horizontal) + thumb_y / travel * geometry.max_scroll;
        state->animating = false; /* snaps once released (tbox_context_scrollbar_release) */
    }
    return true;
}

void tbox_context_scrollbar_release(tbox_context *ctx) {
    if (ctx != NULL) {
        if (ctx->scroll_drag_node != NULL) {
            const tbox_layout_box *box = tbox_context_find_box(ctx->root, ctx->scroll_drag_node);
            tbox_scroll_axis *state    = tbox_context_existing_scroll_state(ctx, ctx->scroll_drag_node, ctx->scroll_drag_horizontal);
            if (box != NULL && state != NULL) {
                tbox_context_scroll_moved(ctx, state, box->style, state->snap_origin_y, true, ctx->scroll_drag_horizontal);
            }
        }
        ctx->scroll_drag_node        = NULL;
        ctx->resize_drag_node        = NULL;
        ctx->scroll_pointer_consumed = false;
    }
}
