#include "tbox_layout_internal.h"
#include "tbox_layout_select.h"
#include <math.h>

tbox_rect tbox_layout_select_text_rect(const tbox_layout_box *box) {
    tbox_rect rect = box->content_box;
    const tbox_style_part_style *icon = tbox_style_part_find(box->style, TBOX_STYLE_PART_PICKER_ICON);
    double width = 10;
    if (icon != NULL && icon->width.kind != TBOX_STYLE_LENGTH_AUTO) {
        double resolved = tbox_style_length_resolve(icon->width, rect.width);
        if (isfinite(resolved) && resolved >= 0) width = resolved;
    }
    double reserve = width + 8;
    if (reserve > rect.width) reserve = rect.width;
    if (box->style != NULL && box->style->direction_rtl) rect.x += reserve;
    rect.width -= reserve;
    return rect;
}

bool tbox_layout_is_select(const tbox_html_node *node) {
    return tbox_layout_tag(node, "select");
}
