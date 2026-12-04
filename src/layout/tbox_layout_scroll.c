#include "style/tbox_style_internal.h"
#include "tbox_layout_internal.h"

bool tbox_layout_scroll_captures(const tbox_layout_box *root, const tbox_layout_box *box) {
    if (box->style == NULL || (box->style->position != TBOX_STYLE_POSITION_ABSOLUTE && box->style->position != TBOX_STYLE_POSITION_FIXED))
        return true;
    bool fixed = box->style->position == TBOX_STYLE_POSITION_FIXED;
    for (const tbox_layout_box *ancestor = box->parent; ancestor != NULL; ancestor = ancestor->parent) {
        if (ancestor->style != NULL && (tbox_style_has_transform(ancestor->style) || (!fixed && ancestor->style->position != TBOX_STYLE_POSITION_STATIC)))
            return true;
        if (ancestor == root)
            break;
    }
    return false;
}

static void tbox_layout_scroll_descendants(tbox_layout_box *root, tbox_layout_box *box, double dx, double dy) {
    for (; box != NULL; box = box->next_sibling) {
        if (!tbox_layout_scroll_captures(root, box))
            continue;
        tbox_layout_translate_box(box, dx, dy);
        tbox_layout_scroll_descendants(root, box->first_child, dx, dy);
    }
}

void tbox_layout_scroll_content(tbox_layout_box *box, double dx, double dy) {
    for (size_t i = 0; i < box->text_run_count; i++) {
        box->text_runs[i].rect.x += dx;
        box->text_runs[i].rect.y += dy;
        if (box->text_runs[i].line_height > 0.0)
            box->text_runs[i].line_y += dy;
    }
    tbox_layout_scroll_descendants(box, box->first_child, dx, dy);
}

/* Extents belong to the unscrolled frame. Nested clipped content does not
 * enlarge its ancestor's scroll area. This measures layout geometry; ink
 * overflow and rotated/projected transform bounds are separate work. */
void tbox_layout_scroll_extents(tbox_layout_box *box) {
    for (; box != NULL; box = box->next_sibling) {
        tbox_layout_scroll_extents(box->first_child);
        double left  = box->content_box.x;
        double right = left + box->content_box.width;
        for (size_t i = 0; i < box->text_run_count; i++) {
            tbox_rect rect = box->text_runs[i].rect;
            if (rect.x < left)
                left = rect.x;
            if (rect.x + rect.width > right)
                right = rect.x + rect.width;
        }
        for (const tbox_layout_box *child = box->first_child; child != NULL; child = child->next_sibling) {
            if (!tbox_layout_scroll_captures(box, child))
                continue;
            tbox_rect rect = child->border_box;
            if (rect.x < left)
                left = rect.x;
            if (rect.x + rect.width > right)
                right = rect.x + rect.width;
            if (child->style == NULL || child->style->overflow_x == TBOX_STYLE_OVERFLOW_Y_VISIBLE) {
                double start = child->content_box.x + child->scroll_content_left;
                double end   = start + child->scroll_content_width;
                if (start < left)
                    left = start;
                if (end > right)
                    right = end;
            }
        }
        /* Content before the scroll origin is unreachable in LTR, and
         * after it in RTL (CSSOM View's leftward/rightward overflow). */
        if (box->style != NULL && box->style->direction_rtl)
            right = box->content_box.x + box->content_box.width;
        else
            left = box->content_box.x;
        box->scroll_content_left  = left - box->content_box.x;
        box->scroll_content_width = right - left;
    }
}
