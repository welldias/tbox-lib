#ifndef TBOX_RENDER_INTERNAL_H
#define TBOX_RENDER_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>

#include <tbox/layout.h>
#include <tbox/render.h>

/* One box in paint order, with the overflow clip its ancestors put on it. */
typedef struct tbox_render_painted_box {
    const tbox_layout_box *box;
    bool has_clip;
    tbox_rect clip;
} tbox_render_painted_box;

/* Private clip rectangles use a negative extent for an open axis.
 * Public paint ops instead use clip_axis and nonnegative extents. */
tbox_rect tbox_render_overflow_clip(const tbox_layout_box *box);
tbox_rect tbox_render_clip_intersection(tbox_rect a, tbox_rect b);
bool tbox_render_clip_contains(tbox_rect clip, double x, double y);
void tbox_render_finalize_clip(tbox_paint_op *op);

/* Every box of `root`'s tree in the order tbox_render_build_display_list
 * paints them -- stacking contexts and z-index included -- so hit testing
 * can pick the topmost box the same way painting stacks them. A malloc'd
 * array of `*out_count` entries the caller frees; NULL for an empty tree
 * (or on allocation failure, with `*out_count` 0). */
tbox_render_painted_box *tbox_render_paint_order(const tbox_layout_box *root, size_t *out_count);

/* Same frame-arena geometry for content and separately appended scrollbars. */
const tbox_paint_polygon *tbox_render_resolve_polygon(const tbox_layout_box *box, tbox_arena *arena);

#endif /* TBOX_RENDER_INTERNAL_H */
