#include "tbox_layout_internal.h"
#include <string.h>
#include "style/tbox_style_internal.h"

const tbox_style tbox_layout_default_style = {
    .display = TBOX_STYLE_DISPLAY_BLOCK,
    .width   = { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 },
    .height  = { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 },
    .margin  = {
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
    },
    .padding = {
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 },
    },
    .color            = { 0, 0, 0, 255 },
    .background_color = { 0, 0, 0, 0 },
    .font_size         = 16.0,
    .font_weight_bold  = false,
    .opacity           = 1.0,
};

bool tbox_layout_white_space_nowrap(const tbox_style *style) {
    return style->white_space == TBOX_STYLE_WHITE_SPACE_NOWRAP || style->white_space == TBOX_STYLE_WHITE_SPACE_PRE;
}

const tbox_style *tbox_layout_style_or_default(const tbox_style_table *styles, const tbox_html_node *node) {
    const tbox_style *style = tbox_style_table_find(styles, node);
    return style != NULL ? style : &tbox_layout_default_style;
}

void tbox_layout_translate_box(tbox_layout_box *box, double dx, double dy) {
    if (box->has_transform) { /* the matrix moves with the box */
        double *m = box->transform;
        m[4] += dx - m[0] * dx - m[2] * dy;
        m[5] += dy - m[1] * dx - m[3] * dy;
    }
    tbox_rect *rects[4] = {&box->margin_box, &box->border_box, &box->padding_box, &box->content_box};
    for (size_t i = 0; i < 4; i++) {
        rects[i]->x += dx;
        rects[i]->y += dy;
    }
    for (size_t i = 0; i < box->text_run_count; i++) {
        box->text_runs[i].rect.x += dx;
        box->text_runs[i].rect.y += dy;
        if (box->text_runs[i].line_height > 0.0) box->text_runs[i].line_y += dy;
    }
    for (size_t i = 0; i < box->table_edge_count; i++) {
        box->table_edges[i].rect.x += dx;
        box->table_edges[i].rect.y += dy;
    }
    for (size_t i = 0; i < box->column_rule_count; i++) {
        box->column_rules[i].x += dx;
        box->column_rules[i].y += dy;
    }
}

static void tbox_layout_translate_in(tbox_layout_box *box, double dx, double dy, bool skip_fixed, bool root) {
    if (skip_fixed && !root && box->style != NULL && box->style->position == TBOX_STYLE_POSITION_FIXED)
        return;
    if (box->style != NULL && tbox_style_has_transform(box->style)) skip_fixed = false;
    tbox_layout_translate_box(box, dx, dy);
    for (tbox_layout_box *child = box->first_child; child != NULL; child = child->next_sibling)
        tbox_layout_translate_in(child, dx, dy, skip_fixed, false);
}

void tbox_layout_translate(tbox_layout_box *box, double dx, double dy) {
    tbox_layout_translate_in(box, dx, dy, false, true);
}

void tbox_layout_translate_contained(tbox_layout_box *box, double dx, double dy) {
    tbox_layout_translate_in(box, dx, dy, true, true);
}

const tbox_font_face *tbox_layout_style_face(tbox_font_face_cache *fonts, const tbox_style *style) {
    tbox_font_shaping_options options;
    tbox_style_shaping_options(style, &options);
    int weight                 = style->font_weight > 0 ? style->font_weight : style->font_weight_bold ? 700 : 400;
    tbox_string_view family    = tbox_string_view_from_cstr(style->font_family);
    const tbox_font_face *face = tbox_font_face_cache_get_shaped(fonts, family, weight, style->font_stretch, style->font_italic, style->font_size, !style->font_kerning_none, &options);
    /* font-size-adjust: rescale so the x-height is adjust * font-size. */
    if (face != NULL && style->font_size_adjust > 0.0 && style->font_size > 0.0) {
        double x_height = tbox_font_face_x_height(face);
        if (x_height > 0.0) {
            double size = style->font_size * style->font_size_adjust * style->font_size / x_height;
            if (size > 0.0 && size != style->font_size)
                face = tbox_font_face_cache_get_shaped(fonts, family, weight, style->font_stretch, style->font_italic, size, !style->font_kerning_none, &options);
        }
    }
    return face;
}
