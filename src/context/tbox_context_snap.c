#include "layout/tbox_layout_internal.h"
#include "tbox_context_internal.h"
#include <stdlib.h>

typedef struct tbox_snap_candidate {
    double position, first, last;
    const tbox_html_node *node;
    bool stop;
} tbox_snap_candidate;

typedef struct tbox_snap_search {
    tbox_vector candidates;
    double first, last, size, other_first, other_last, other_size;
    double minimum, maximum;
    bool horizontal, inline_axis, reverse;
    const tbox_layout_box *container;
} tbox_snap_search;

static double tbox_snap_clamp(double value, double first, double last) {
    return fmax(first, fmin(last, value));
}

static void tbox_snap_collect(const tbox_layout_box *box, tbox_snap_search *search) {
    for (; box != NULL; box = box->next_sibling) {
        if (!tbox_layout_scroll_captures(search->container, box))
            continue;
        const tbox_style *style = box->style;
        if (style == NULL) {
            tbox_snap_collect(box->first_child, search);
            continue;
        }
        tbox_style_scroll_snap_align align = search->inline_axis ? style->scroll_snap_align_inline : style->scroll_snap_align;
        const tbox_style_length *margin    = tbox_style_scroll_spacing_of(style)->scroll_margin;
        int first = search->horizontal ? 3 : 0, last = search->horizontal ? 1 : 2;
        int other_first = search->horizontal ? 0 : 3, other_last = search->horizontal ? 2 : 1;
        double start       = search->horizontal ? box->border_box.x : box->border_box.y;
        double size        = search->horizontal ? box->border_box.width : box->border_box.height;
        double other_start = search->horizontal ? box->border_box.y : box->border_box.x;
        double other_size  = search->horizontal ? box->border_box.height : box->border_box.width;
        double a           = start - tbox_style_length_resolve(margin[first], search->size);
        double b           = start + size + tbox_style_length_resolve(margin[last], search->size);
        double other_a     = other_start - tbox_style_length_resolve(margin[other_first], search->other_size);
        double other_b     = other_start + other_size + tbox_style_length_resolve(margin[other_last], search->other_size);
        if (align != TBOX_STYLE_SCROLL_SNAP_ALIGN_NONE && other_b > search->other_first && other_a < search->other_last) {
            bool reverse = search->reverse;
            if (b - a > search->last - search->first) {
                bool vertical    = style->writing_mode != TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB;
                bool inline_axis = search->horizontal != vertical;
                reverse          = inline_axis ? style->direction_rtl : search->horizontal && (style->writing_mode == TBOX_STYLE_WRITING_MODE_VERTICAL_RL || style->writing_mode == TBOX_STYLE_WRITING_MODE_SIDEWAYS_RL);
            }
            if (reverse && align == TBOX_STYLE_SCROLL_SNAP_ALIGN_START)
                align = TBOX_STYLE_SCROLL_SNAP_ALIGN_END;
            else if (reverse && align == TBOX_STYLE_SCROLL_SNAP_ALIGN_END)
                align = TBOX_STYLE_SCROLL_SNAP_ALIGN_START;
            double position                = align == TBOX_STYLE_SCROLL_SNAP_ALIGN_START ? a - search->first : align == TBOX_STYLE_SCROLL_SNAP_ALIGN_END ? b - search->last : (a + b - search->first - search->last) / 2.0;
            tbox_snap_candidate *candidate = tbox_vector_push(&search->candidates);
            if (candidate != NULL)
                *candidate = (tbox_snap_candidate){
                    .position = tbox_snap_clamp(position, search->minimum, search->maximum),
                    .first    = fmax(a - search->first, search->minimum),
                    .last     = fmin(b - search->last, search->maximum),
                    .node     = box->node,
                    .stop     = style->scroll_snap_stop_always,
                };
        }
        tbox_style_overflow overflow = search->horizontal ? style->overflow_x : style->overflow_y;
        if (overflow == TBOX_STYLE_OVERFLOW_Y_VISIBLE || overflow == TBOX_STYLE_OVERFLOW_Y_CLIP)
            tbox_snap_collect(box->first_child, search);
    }
}

static int tbox_snap_compare(const void *a, const void *b) {
    double x = ((const tbox_snap_candidate *)a)->position;
    double y = ((const tbox_snap_candidate *)b)->position;
    return (x > y) - (x < y);
}

bool tbox_context_snap_target(const tbox_layout_box *container, double y, double origin, double minimum, double maximum, bool horizontal, double other_offset, const tbox_html_node *preferred, tbox_scroll_snap_target *out) {
    const tbox_style *style          = container->style;
    tbox_snap_search search          = { .minimum = minimum, .maximum = maximum, .horizontal = horizontal };
    search.container                 = container;
    bool vertical                    = style->writing_mode != TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB;
    search.inline_axis               = horizontal != vertical;
    search.reverse                   = search.inline_axis ? style->direction_rtl : horizontal && (style->writing_mode == TBOX_STYLE_WRITING_MODE_VERTICAL_RL || style->writing_mode == TBOX_STYLE_WRITING_MODE_SIDEWAYS_RL);
    search.size                      = horizontal ? container->padding_box.width : container->padding_box.height;
    search.other_size                = horizontal ? container->padding_box.height : container->padding_box.width;
    double start                     = horizontal ? container->padding_box.x : container->padding_box.y;
    double other_start               = (horizontal ? container->padding_box.y : container->padding_box.x) + other_offset;
    const tbox_style_length *padding = tbox_style_scroll_spacing_of(style)->scroll_padding;
    int first = horizontal ? 3 : 0, last = horizontal ? 1 : 2;
    int other_first = horizontal ? 0 : 3, other_last = horizontal ? 2 : 1;
    search.first       = start + tbox_style_length_resolve(padding[first], search.size);
    search.last        = start + search.size - tbox_style_length_resolve(padding[last], search.size);
    search.other_first = other_start + tbox_style_length_resolve(padding[other_first], search.other_size);
    search.other_last  = other_start + search.other_size - tbox_style_length_resolve(padding[other_last], search.other_size);
    tbox_arena scratch = tbox_arena_create(0);
    tbox_vector_init(&search.candidates, &scratch, sizeof(tbox_snap_candidate), 0);
    tbox_snap_collect(container->first_child, &search);
    size_t count                    = search.candidates.length;
    tbox_snap_candidate *candidates = search.candidates.data;
    if (count > 1)
        qsort(candidates, count, sizeof(*candidates), tbox_snap_compare);
    bool found = false, found_preferred = false, found_stop = false;
    double best = 0, stop = 0;
    const tbox_html_node *best_node = NULL, *stop_node = NULL;
    for (size_t i = 0; i < count; i++) {
        const tbox_snap_candidate *candidate = &candidates[i];
        double position                      = candidate->position;
        /* Oversized areas admit any covered position in gaps between
         * ordinary snap points wider than the snapport. */
        if (candidate->last > candidate->first) {
            for (size_t gap = 0; gap <= count; gap++) {
                double left  = gap == 0 ? -INFINITY : candidates[gap - 1].position;
                double right = gap == count ? INFINITY : candidates[gap].position;
                double a = fmax(candidate->first, left), b = fmin(candidate->last, right);
                if (right - left <= search.last - search.first || b < a)
                    continue;
                double covered = tbox_snap_clamp(y, a, b);
                if (fabs(covered - y) < fabs(position - y))
                    position = covered;
            }
        }
        bool is_preferred = preferred != NULL && candidate->node == preferred;
        if ((!found_preferred || is_preferred) && (!found || (is_preferred && !found_preferred) || fabs(position - y) < fabs(best - y))) {
            found           = true;
            best            = position;
            best_node       = candidate->node;
            found_preferred = is_preferred;
        }
        bool between = y > origin ? candidate->position > origin + 0.5 && candidate->position < y - 0.5 : candidate->position < origin - 0.5 && candidate->position > y + 0.5;
        if (preferred == NULL && candidate->stop && between && (!found_stop || fabs(candidate->position - origin) < fabs(stop - origin))) {
            found_stop = true;
            stop       = candidate->position;
            stop_node  = candidate->node;
        }
    }
    tbox_style_scroll_snap_type type = horizontal ? style->scroll_snap_type_x : style->scroll_snap_type;
    if (found_stop) {
        best      = stop;
        best_node = stop_node;
    } else if (!found || (!found_preferred && type == TBOX_STYLE_SCROLL_SNAP_PROXIMITY && fabs(best - y) > search.size / 3.0))
        found = false;
    if (found)
        *out = (tbox_scroll_snap_target){ best, best_node };
    tbox_arena_destroy(&scratch);
    return found;
}
