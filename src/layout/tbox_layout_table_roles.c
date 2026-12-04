#include "tbox_layout_internal.h"

bool tbox_layout_display_inline(tbox_style_display display) {
    return display == TBOX_STYLE_DISPLAY_INLINE || display == TBOX_STYLE_DISPLAY_INLINE_BLOCK ||
        display == TBOX_STYLE_DISPLAY_INLINE_FLEX || display == TBOX_STYLE_DISPLAY_INLINE_GRID || display == TBOX_STYLE_DISPLAY_INLINE_TABLE;
}

bool tbox_layout_static_block(const tbox_style *style) {
    tbox_style_display display = style->display_blockified ? style->display_before_blockification : style->display;
    return display != TBOX_STYLE_DISPLAY_NONE && !tbox_layout_display_inline(display);
}

tbox_style_display tbox_layout_table_role(const tbox_html_node *node, const tbox_style *style) {
    if (style == NULL || node == NULL) return TBOX_STYLE_DISPLAY_BLOCK;
    if (style->display >= TBOX_STYLE_DISPLAY_TABLE && style->display <= TBOX_STYLE_DISPLAY_TABLE_CELL)
        return style->display;
    if (style->display_table_override) return TBOX_STYLE_DISPLAY_BLOCK;
    if (style->display == TBOX_STYLE_DISPLAY_INLINE_BLOCK && tbox_layout_tag(node, "table"))
        return TBOX_STYLE_DISPLAY_INLINE_TABLE;
    if (style->display != TBOX_STYLE_DISPLAY_BLOCK) return TBOX_STYLE_DISPLAY_BLOCK;
    static const struct { const char *tag; tbox_style_display role; } tags[] = {
        { "table", TBOX_STYLE_DISPLAY_TABLE },
        { "caption", TBOX_STYLE_DISPLAY_TABLE_CAPTION },
        { "colgroup", TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP },
        { "col", TBOX_STYLE_DISPLAY_TABLE_COLUMN },
        { "tbody", TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP },
        { "thead", TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP },
        { "tfoot", TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP },
        { "tr", TBOX_STYLE_DISPLAY_TABLE_ROW },
        { "td", TBOX_STYLE_DISPLAY_TABLE_CELL },
        { "th", TBOX_STYLE_DISPLAY_TABLE_CELL },
    };
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++)
        if (tbox_layout_tag(node, tags[i].tag)) return tags[i].role;
    return TBOX_STYLE_DISPLAY_BLOCK;
}

bool tbox_layout_table_cell(const tbox_html_node *node, const tbox_style *style) {
    return tbox_layout_table_role(node, style) == TBOX_STYLE_DISPLAY_TABLE_CELL;
}

bool tbox_layout_table_root(const tbox_html_node *node, const tbox_style *style) {
    tbox_style_display role = tbox_layout_table_role(node, style);
    return role == TBOX_STYLE_DISPLAY_TABLE || role == TBOX_STYLE_DISPLAY_INLINE_TABLE;
}
