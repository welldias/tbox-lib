#include "css_cascade/tbox_css_cascade_internal.h"
#include "svg/tbox_svg_internal.h"
#include <tbox/style.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/tbox_arena.h"
#include "base/tbox_string.h"
#include "base/tbox_vector.h"
#include "style/tbox_style_internal.h"
#include "style/tbox_style_grid.h"

static void tbox_style_resolve_keywords(tbox_style *style, tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height, const tbox_style_font_metrics *metrics, const tbox_style *declared_initial, const tbox_css_rgba *quirks_color);
static void tbox_style_resolve_declared(tbox_style *style, tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height, const tbox_style_font_metrics *metrics, const tbox_css_rgba *quirks_color);

/* Used when a caller has no node context (the `font` shorthand's size
 * detection): 16px em/rem, no viewport, so vw/vh/vmin/vmax fail. */
static const tbox_style_units tbox_style_syntax_units = { 16.0, 16.0, 800.0, 600.0, false, -1.0, -1.0, 1.0, TBOX_STYLE_FRAME_NONE, 0.0, 0.0, TBOX_STYLE_FRAME_NONE };

static bool tbox_style_parse_border_width(tbox_string_view raw, const tbox_style_units *units, double *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("thin"))) {
        *out = 1.0 * units->zoom;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("medium"))) {
        *out = 3.0 * units->zoom;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("thick"))) {
        *out = 5.0 * units->zoom;
        return true;
    }
    tbox_style_length length;
    if (tbox_style_parse_spacing_length(value, units, &length) && length.kind == TBOX_STYLE_LENGTH_PX && length.value >= 0.0) {
        *out = length.value;
        return true;
    }
    return false;
}

/* The `font` shorthand, split into the longhand values it sets: `[style]
 * [variant] [weight] [stretch] size[/line-height] family`. Omitted parts
 * reset to `normal`, as for any shorthand; of the variants only
 * `small-caps` is recognized. System font keywords (`caption`,
 * `menu`, ...) are not supported and make the whole value invalid. */
typedef struct tbox_style_font_shorthand {
    const tbox_css_resolved_declaration *decl; /* NULL when absent or invalid */
    tbox_string_view style, variant, weight, stretch, size, line_height, family;
} tbox_style_font_shorthand;

static tbox_style_font_shorthand tbox_style_parse_font_shorthand(const tbox_css_computed_style *computed) {
    static const char *const stretches[] = {
        "ultra-condensed",
        "extra-condensed",
        "condensed",
        "semi-condensed",
        "semi-expanded",
        "expanded",
        "extra-expanded",
        "ultra-expanded",
    };
    tbox_style_font_shorthand font            = { 0 };
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("font"));
    if (decl == NULL)
        return font;
    font.style = font.variant = font.weight = font.stretch = font.line_height = tbox_string_view_from_cstr("normal");

    tbox_string_view text = tbox_string_view_trim_ascii_space(decl->value);
    size_t i              = 0;
    while (i < text.size) {
        size_t start = i;
        while (i < text.size && !tbox_ascii_is_space(text.data[i]) && text.data[i] != '/')
            i++;
        tbox_string_view token = tbox_string_view_make(text.data + start, i - start);
        if (token.size == 0)
            return font; /* a stray '/' before the size */

        double size;
        if (tbox_style_parse_font_size(token, 16.0, &tbox_style_syntax_units, &size)) {
            font.size = token;
            while (i < text.size && tbox_ascii_is_space(text.data[i]))
                i++;
            if (i < text.size && text.data[i] == '/') {
                i++;
                while (i < text.size && tbox_ascii_is_space(text.data[i]))
                    i++;
                size_t lh_start = i;
                while (i < text.size && !tbox_ascii_is_space(text.data[i]))
                    i++;
                font.line_height = tbox_string_view_make(text.data + lh_start, i - lh_start);
                if (font.line_height.size == 0)
                    return font;
            }
            font.family = tbox_string_view_trim_ascii_space(tbox_string_view_make(text.data + i, text.size - i));
            if (font.family.size > 0)
                font.decl = decl;
            return font;
        }

        bool numeric_weight = token.size == 3 && token.data[1] == '0' && token.data[2] == '0' && token.data[0] >= '1' && token.data[0] <= '9';
        if (tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("italic")) || tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("oblique"))) {
            font.style = token;
        } else if (numeric_weight || tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("bold")) || tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("bolder")) || tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("lighter"))) {
            font.weight = token;
        } else if (!tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("normal"))) {
            bool known = false;
            for (size_t k = 0; k < sizeof(stretches) / sizeof(stretches[0]); k++)
                if (tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr(stretches[k])))
                    known = true;
            if (known)
                font.stretch = token;
            else if (tbox_string_view_equal_ascii_ci(token, tbox_string_view_from_cstr("small-caps")))
                font.variant = token;
            else
                return font;
        }
        while (i < text.size && tbox_ascii_is_space(text.data[i]))
            i++;
    }
    return font; /* no size: invalid */
}

/* The value that decides font longhand `property`: the `font` shorthand's
 * part when the shorthand wins the cascade over the longhand (or the
 * longhand is absent), otherwise the longhand's own value. NULL when
 * neither is declared. */
static const tbox_string_view *tbox_style_font_value(const tbox_css_computed_style *computed, const tbox_style_font_shorthand *font, const char *property, tbox_string_view *storage) {
    const tbox_css_resolved_declaration *longhand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(property));
    if (font->decl != NULL && (longhand == NULL || tbox_css_cascade_priority_compare(font->decl, longhand) > 0)) {
        *storage = strcmp(property, "font-style") == 0 ? font->style : strcmp(property, "font-weight") == 0 ? font->weight : strcmp(property, "font-size") == 0 ? font->size : strcmp(property, "line-height") == 0 ? font->line_height : strcmp(property, "font-stretch") == 0 ? font->stretch : strcmp(property, "font-variant") == 0 ? font->variant : font->family;
        return storage;
    }
    if (longhand == NULL)
        return NULL;
    *storage = longhand->value;
    return storage;
}

/* How a font-size value relates to the keyword scale: 1 an absolute
 * keyword (medium, small...), 2 relative to the parent (em, %, larger,
 * smaller), 0 anything else (px and other absolute lengths, rem, calc()). */
static int tbox_style_font_size_kind(tbox_string_view raw) {
    static const char *const keywords[] = { "xx-small", "x-small", "small", "medium", "large", "x-large", "xx-large" };
    tbox_string_view text = tbox_string_view_trim_ascii_space(raw);
    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++)
        if (tbox_string_view_equal_ascii_ci(text, tbox_string_view_from_cstr(keywords[i])))
            return 1;
    if (tbox_string_view_equal_ascii_ci(text, tbox_string_view_from_cstr("larger")) || tbox_string_view_equal_ascii_ci(text, tbox_string_view_from_cstr("smaller")))
        return 2;
    if (text.size > 0 && text.data[text.size - 1] == '%')
        return 2;
    if (text.size > 3 && tbox_string_view_equal_ascii_ci(tbox_string_view_make(text.data + text.size - 3, 3), tbox_string_view_from_cstr("rem")))
        return 0;
    if (text.size > 2 && tbox_string_view_equal_ascii_ci(tbox_string_view_make(text.data + text.size - 2, 2), tbox_string_view_from_cstr("em")))
        return 2;
    return 0;
}

static double tbox_style_resolve_font_size(const tbox_string_view *value, double parent_font_size, const tbox_style_units *units) {
    double size;
    return value != NULL && tbox_style_parse_font_size(*value, parent_font_size, units, &size) ? size : parent_font_size;
}

/* Resolves lengths against the parent's font size and named absolute sizes
 * against the fixed 16px medium scale. Relative keywords use a 1.2 ratio. */
bool tbox_style_parse_font_size(tbox_string_view raw, double parent_font_size, const tbox_style_units *units, double *out) {
    tbox_string_view text = tbox_string_view_trim_ascii_space(raw);
    if (text.size == 0) {
        return false;
    }
    double zero;
    if (tbox_style_parse_number(text, &zero) && zero == 0.0) { *out = zero; return true; }

    static const struct {
        const char *name;
        double pixels;
    } absolute_sizes[] = {
        { "xx-small", 9.0  },
        { "x-small",  10.0 },
        { "small",    13.0 },
        { "medium",   16.0 },
        { "large",    18.0 },
        { "x-large",  24.0 },
        { "xx-large", 32.0 },
    };
    for (size_t i = 0; i < sizeof(absolute_sizes) / sizeof(absolute_sizes[0]); i++) {
        if (tbox_string_view_equal_ascii_ci(text, tbox_string_view_from_cstr(absolute_sizes[i].name))) {
            *out = absolute_sizes[i].pixels * units->zoom;
            return true;
        }
    }
    if (tbox_string_view_equal_ascii_ci(text, tbox_string_view_from_cstr("smaller"))) {
        *out = parent_font_size / 1.2;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(text, tbox_string_view_from_cstr("larger"))) {
        *out = parent_font_size * 1.2;
        return true;
    }

    if (text.data[text.size - 1] == '%') {
        double value;
        if (!tbox_style_parse_number(tbox_string_view_make(text.data, text.size - 1), &value)) {
            return false;
        }
        double pixels = parent_font_size * value / 100.0;
        if (value < 0.0 || !isfinite(pixels)) return false;
        *out = pixels;
        return true;
    }

    /* em and percentages (also inside calc()) are relative to the parent's
     * size; rem to the root's; other units are absolute or viewport-based. */
    double percent;
    if (tbox_style_parse_calc(text, units, parent_font_size, parent_font_size, out, &percent)) {
        if (*out < 0.0) *out = 0.0;
        return true;
    }
    return tbox_style_parse_dimension(text, units, parent_font_size, out) && *out >= 0.0;
}

bool tbox_style_parse_display(tbox_string_view raw, tbox_style_display *out) {
    /* `-webkit-box` only appears with -webkit-line-clamp in practice; it
     * lays out as a block here. */
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("block")) || tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("-webkit-box")) || tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("flow-root")) || tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("list-item")) || tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("block flow-root"))) {
        *out = TBOX_STYLE_DISPLAY_BLOCK;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("inline"))) {
        *out = TBOX_STYLE_DISPLAY_INLINE;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("none"))) {
        *out = TBOX_STYLE_DISPLAY_NONE;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("inline-block"))) {
        *out = TBOX_STYLE_DISPLAY_INLINE_BLOCK;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("flex"))) {
        *out = TBOX_STYLE_DISPLAY_FLEX;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("inline-flex"))) {
        *out = TBOX_STYLE_DISPLAY_INLINE_FLEX;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("grid"))) {
        *out = TBOX_STYLE_DISPLAY_GRID;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("inline-grid"))) {
        *out = TBOX_STYLE_DISPLAY_INLINE_GRID;
        return true;
    }
    static const struct { const char *name; tbox_style_display value; } table_roles[] = {
        { "table", TBOX_STYLE_DISPLAY_TABLE },
        { "inline-table", TBOX_STYLE_DISPLAY_INLINE_TABLE },
        { "table-caption", TBOX_STYLE_DISPLAY_TABLE_CAPTION },
        { "table-column-group", TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP },
        { "table-column", TBOX_STYLE_DISPLAY_TABLE_COLUMN },
        { "table-row-group", TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP },
        { "table-header-group", TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP },
        { "table-footer-group", TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP },
        { "table-row", TBOX_STYLE_DISPLAY_TABLE_ROW },
        { "table-cell", TBOX_STYLE_DISPLAY_TABLE_CELL },
    };
    for (size_t i = 0; i < sizeof(table_roles) / sizeof(table_roles[0]); i++)
        if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr(table_roles[i].name))) {
            *out = table_roles[i].value;
            return true;
        }
    return false;
}

/* parses `text-align` keywords (`left`, `center`, `right`,
 * `justify`, `start`, `end`), case-insensitive -- same pattern as
 * tbox_style_parse_display above. Returns false for any other value, so the
 * caller falls back to inheritance/the initial value the same way an
 * unrecognized `font-weight` already does. */
static bool tbox_style_parse_text_align(tbox_string_view raw, tbox_style_text_align *out) {
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("left"))) {
        *out = TBOX_STYLE_TEXT_ALIGN_LEFT;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("center"))) {
        *out = TBOX_STYLE_TEXT_ALIGN_CENTER;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("right")) || tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("end"))) {
        *out = TBOX_STYLE_TEXT_ALIGN_RIGHT;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("start"))) {
        *out = TBOX_STYLE_TEXT_ALIGN_LEFT;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(raw, tbox_string_view_from_cstr("justify"))) {
        *out = TBOX_STYLE_TEXT_ALIGN_JUSTIFY;
        return true;
    }
    return false;
}

/* Text decoration is not inherited. */
static bool tbox_style_parse_decoration_line(tbox_string_view raw, tbox_style_text_decoration *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("none"))) {
        *out = TBOX_STYLE_TEXT_DECORATION_NONE;
    } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("underline"))) {
        *out = TBOX_STYLE_TEXT_DECORATION_UNDERLINE;
    } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("line-through"))) {
        *out = TBOX_STYLE_TEXT_DECORATION_LINE_THROUGH;
    } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("overline"))) {
        *out = TBOX_STYLE_TEXT_DECORATION_OVERLINE;
    } else {
        return false;
    }
    return true;
}

static unsigned int tbox_style_decoration_bit(tbox_style_text_decoration line) {
    return line == TBOX_STYLE_TEXT_DECORATION_UNDERLINE ? 1u : line == TBOX_STYLE_TEXT_DECORATION_LINE_THROUGH ? 2u : line == TBOX_STYLE_TEXT_DECORATION_OVERLINE ? 4u : 0u;
}

static bool tbox_style_parse_decoration_lines(tbox_string_view text, unsigned int *out) {
    unsigned int lines = 0;
    bool found         = false;
    size_t i           = 0;
    while (i < text.size) {
        while (i < text.size && tbox_ascii_is_space(text.data[i]))
            i++;
        if (i == text.size)
            break;
        size_t start = i;
        while (i < text.size && !tbox_ascii_is_space(text.data[i]))
            i++;
        tbox_style_text_decoration line;
        if (!tbox_style_parse_decoration_line(tbox_string_view_make(text.data + start, i - start), &line))
            return false;
        if ((line == TBOX_STYLE_TEXT_DECORATION_NONE && found) || (found && lines == 0u))
            return false;
        lines |= tbox_style_decoration_bit(line);
        found = true;
    }
    if (!found)
        return false;
    *out = lines;
    return true;
}

static bool tbox_style_parse_decoration_style(tbox_string_view value, tbox_style_border_style *out) {
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("solid")))
        *out = TBOX_STYLE_BORDER_STYLE_SOLID;
    else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("dashed")))
        *out = TBOX_STYLE_BORDER_STYLE_DASHED;
    else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("dotted")))
        *out = TBOX_STYLE_BORDER_STYLE_DOTTED;
    else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("double")))
        *out = TBOX_STYLE_BORDER_STYLE_DOUBLE;
    else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("wavy")))
        *out = TBOX_STYLE_BORDER_STYLE_WAVY;
    else
        return false;
    return true;
}

/* `auto` and `from-font` both use the 1px default thickness. */
static bool tbox_style_parse_decoration_thickness(tbox_string_view raw, const tbox_style_units *units, double *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("auto")) || tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("from-font"))) {
        *out = 1.0;
        return true;
    }
    tbox_style_length length;
    if (!tbox_style_parse_spacing_length(value, units, &length) || length.kind != TBOX_STYLE_LENGTH_PX || length.value < 0.0)
        return false;
    *out = length.value;
    return true;
}

/* The `text-decoration` shorthand: line keywords, a thickness, a color and
 * a stroke style, in any order, each optional. Parts left out reset to
 * their initial values, as with any shorthand. Unsupported styles such as
 * `wavy` paint solid, and unrecognized tokens are ignored -- same posture as
 * tbox_style_resolve_border. */
static void tbox_style_resolve_text_decoration(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_css_rgba current_color, tbox_style_text_decoration *out_line, unsigned int *out_lines, tbox_style_border_style *out_style, tbox_css_rgba *out_color, double *out_thickness) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-decoration"));
    if (decl == NULL)
        return;

    tbox_string_view text = tbox_string_view_trim_ascii_space(decl->value);
    bool have_line        = false;
    size_t i              = 0;
    while (i < text.size) {
        while (i < text.size && tbox_ascii_is_space(text.data[i]))
            i++;
        if (i >= text.size)
            break;
        size_t start = i;
        int depth    = 0;
        while (i < text.size && (depth > 0 || !tbox_ascii_is_space(text.data[i]))) {
            if (text.data[i] == '(')
                depth++;
            else if (text.data[i] == ')' && depth > 0)
                depth--;
            i++;
        }
        tbox_string_view token = tbox_string_view_make(text.data + start, i - start);

        tbox_style_text_decoration line;
        double thickness;
        tbox_css_rgba color;
        if (tbox_style_parse_decoration_line(token, &line)) {
            if (!have_line)
                *out_line = line;
            *out_lines |= tbox_style_decoration_bit(line);
            have_line = true;
        } else if (tbox_style_parse_decoration_style(token, out_style)) {
            /* style kept */
        } else if (tbox_style_parse_decoration_thickness(token, units, &thickness)) {
            *out_thickness = thickness;
        } else if (tbox_style_parse_edge_color(token, current_color, &color)) {
            *out_color = color;
        }
    }
}

/* Resolves supported inline and table-cell vertical alignment keywords, plus
 * a px/em/% length (percentages stay PERCENT for the Layout Tree, which
 * knows the used line-height). */
static tbox_style_vertical_align tbox_style_resolve_vertical_align(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style_length *out_length) {
    *out_length                               = (tbox_style_length){ TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 };
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("vertical-align"));
    if (decl != NULL) {
        tbox_style_length length;
        tbox_string_view value = tbox_string_view_trim_ascii_space(decl->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("sub"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_SUB;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("super"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_SUPER;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("top"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_TOP;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("middle"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_MIDDLE;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("bottom"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_BOTTOM;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("text-top"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_TEXT_TOP;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("text-bottom"))) {
            return TBOX_STYLE_VERTICAL_ALIGN_TEXT_BOTTOM;
        } else if (tbox_style_parse_spacing_length(value, units, &length) && length.kind != TBOX_STYLE_LENGTH_AUTO) {
            *out_length = length;
            return TBOX_STYLE_VERTICAL_ALIGN_LENGTH;
        }
    }
    return TBOX_STYLE_VERTICAL_ALIGN_BASELINE;
}

/* parses `font-family` per docs/dev/historico.md's v12 Style section --
 * only the FIRST name of a comma-separated list is ever used (the rest,
 * meant for fallback, is discarded -- decision confirmed with the
 * maintainer, see docs/dev/historico.md's v12 "Escopo"). If the (trimmed) value
 * starts with `"` or `'`, the first name is the text between that quote and
 * its matching close (an unterminated quote fails the whole parse, since a
 * comma inside a quoted name must never be treated as the list separator);
 * otherwise, the first name is the text before the first top-level `,` (or
 * the whole value, if there is none). The extracted name is trimmed again
 * (its edges can carry stray whitespace, e.g. the leading space in the
 * second name of "Verdana, Arial") and, if still non-empty, copied into
 * `out`, truncated to `out_capacity - 1` bytes and always NUL-terminated --
 * same truncate-don't-reject posture as
 * tbox_font_source_fontconfig_family_cstr (src/font/tbox_font_source_fontconfig.c).
 * Returns false (leaving `out` untouched) when `raw` is empty/all
 * whitespace, an opening quote has no matching close, or the extracted name
 * is empty after trimming. */
static bool tbox_style_parse_font_family(tbox_string_view raw, char *out, size_t out_capacity) {
    /* The whole list, each name trimmed and unquoted, joined by ","
     * ("Noto Sans,serif"); the font cache tries them in order. A quoted
     * name keeps its commas out of the split. */
    tbox_string_view text = tbox_string_view_trim_ascii_space(raw);
    size_t used           = 0;
    while (text.size > 0) {
        tbox_string_view name;
        size_t next;
        if (text.data[0] == '"' || text.data[0] == '\'') {
            size_t close = 1;
            while (close < text.size && text.data[close] != text.data[0])
                close++;
            if (close == text.size)
                return false;
            name = tbox_string_view_make(text.data + 1, close - 1);
            next = close + 1;
            while (next < text.size && text.data[next] != ',')
                next++;
        } else {
            next = 0;
            while (next < text.size && text.data[next] != ',')
                next++;
            name = tbox_string_view_trim_ascii_space(tbox_string_view_make(text.data, next));
        }
        if (name.size == 0)
            return false;
        size_t need = name.size + (used > 0);
        if (used + need >= out_capacity) {
            if (used == 0) {
                tbox_utf8_copy_truncated(out, out_capacity, name);
                return true;
            }
            break; /* keep the names that fit */
        }
        if (used > 0)
            out[used++] = ',';
        memcpy(out + used, name.data, name.size);
        used += name.size;
        text = next < text.size ? tbox_string_view_trim_ascii_space(tbox_string_view_make(text.data + next + 1, text.size - next - 1)) : tbox_string_view_make(text.data + text.size, 0);
    }
    if (used == 0)
        return false;
    out[used] = '\0';
    return true;
}

/* Splits `text` on runs of ASCII whitespace into at most 4 tokens (the max
 * a margin/padding shorthand ever takes). Returns false -- meaning the
 * whole shorthand is invalid -- if there are no tokens at all, or more than
 * 4 (an out-of-grammar 5th value), so the caller can fall back to the
 * initial value for every side rather than guess. */
static bool tbox_style_split_box_shorthand(tbox_string_view text, tbox_string_view tokens[4], size_t *out_count) {
    size_t count = 0;
    size_t i     = 0;
    while (i < text.size) {
        while (i < text.size && tbox_ascii_is_space(text.data[i])) {
            i++;
        }
        if (i >= text.size) {
            break;
        }
        size_t start    = i;
        int paren_depth = 0; /* rgba(1, 2, 3) stays one token */
        while (i < text.size && (paren_depth > 0 || !tbox_ascii_is_space(text.data[i]))) {
            if (text.data[i] == '(')
                paren_depth++;
            else if (text.data[i] == ')' && paren_depth > 0)
                paren_depth--;
            i++;
        }
        if (count >= 4) {
            return false;
        }
        tokens[count++] = tbox_string_view_make(text.data + start, i - start);
    }
    if (count == 0) {
        return false;
    }
    *out_count = count;
    return true;
}

static bool tbox_style_parse_object_position(tbox_string_view raw, const tbox_style_units *units, tbox_style_length out[2]) {
    tbox_string_view tokens[4];
    size_t count;
    return tbox_style_split_box_shorthand(raw, tokens, &count) && tbox_style_parse_position(tokens, count, units, out);
}

/* Expands the standard CSS2.1 margin/padding shorthand (1/2/3/4-value
 * syntax) into `out[4]` (top, right, bottom, left). On any parse failure --
 * no declaration for `property`, an out-of-grammar token count, or any
 * single token failing to parse as a <length> -- leaves `out` untouched, so
 * the caller can pre-fill it with the initial value (0px on every side)
 * before calling this. */
static bool tbox_style_resolve_box_shorthand(const tbox_css_computed_style *computed, const char *property, const tbox_style_units *units, bool allow_auto, tbox_style_length out[4]) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(property));
    if (decl == NULL) {
        return false;
    }

    tbox_string_view tokens[4];
    size_t count;
    if (!tbox_style_split_box_shorthand(decl->value, tokens, &count)) {
        return false;
    }

    tbox_style_length parsed[4];
    for (size_t i = 0; i < count; i++) {
        if (!tbox_style_parse_spacing_length(tokens[i], units, &parsed[i]) || (!allow_auto && (parsed[i].kind == TBOX_STYLE_LENGTH_AUTO || parsed[i].value < 0.0))) {
            return false;
        }
    }

    switch (count) {
    case 1:
        out[0] = out[1] = out[2] = out[3] = parsed[0];
        break;
    case 2:
        out[0] = out[2] = parsed[0]; /* top, bottom */
        out[1] = out[3] = parsed[1]; /* left, right */
        break;
    case 3:
        out[0] = parsed[0];          /* top */
        out[1] = out[3] = parsed[1]; /* left, right */
        out[2]          = parsed[2]; /* bottom */
        break;
    default:                /* 4 */
        out[0] = parsed[0]; /* top */
        out[1] = parsed[1]; /* right */
        out[2] = parsed[2]; /* bottom */
        out[3] = parsed[3]; /* left */
        break;
    }
    return true;
}

static bool tbox_style_parse_edge_length(tbox_string_view raw, const tbox_style_units *units, bool allow_auto, tbox_style_length *out) {
    return tbox_style_parse_spacing_length(tbox_string_view_trim_ascii_space(raw), units, out) && (allow_auto || (out->kind != TBOX_STYLE_LENGTH_AUTO && out->value >= 0.0));
}

/* A side takes `parsed` only when `decl` beats the declaration that set it
 * so far, so physical, shorthand and logical properties follow ordinary
 * cascade precedence among themselves. */
static void tbox_style_offer_edge(const tbox_css_resolved_declaration *decl, tbox_style_length parsed, int side, const tbox_css_resolved_declaration *winners[4], tbox_style_length out[4]) {
    if (winners[side] != NULL && tbox_css_cascade_priority_compare(decl, winners[side]) <= 0)
        return;
    winners[side] = decl;
    out[side]     = parsed;
}

/* Resolves `property` (margin, padding or inset), its physical longhands and
 * the logical `-block`/`-inline` forms. In horizontal writing
 * block-start/end map to top/bottom and inline-start/end to left/right --
 * right/left with `direction: rtl` (units->rtl); vertical writing modes
 * turn them through units->frame (tbox_style_logical_side). */
static void tbox_style_resolve_box_edges(const tbox_css_computed_style *computed, const char *property, const char *const longhands[4], const tbox_style_units *units, bool allow_auto, tbox_style_length out[4]) {
    const tbox_css_resolved_declaration *winners[4] = { NULL, NULL, NULL, NULL };
    if (tbox_style_resolve_box_shorthand(computed, property, units, allow_auto, out)) {
        const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(property));
        for (int i = 0; i < 4; i++)
            winners[i] = shorthand;
    }
    for (int i = 0; i < 4; i++) {
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(longhands[i]));
        tbox_style_length parsed;
        if (decl != NULL && tbox_style_parse_edge_length(decl->value, units, allow_auto, &parsed))
            tbox_style_offer_edge(decl, parsed, i, winners, out);
    }

    /* Axis shorthands take one or two values: start, then end. */
    static const struct {
        const char *suffix;
        int start, end;
    } axes[] = {
        { "-block",  0, 2 },
        { "-inline", 3, 1 },
    };
    for (size_t a = 0; a < sizeof(axes) / sizeof(axes[0]); a++) {
        char name[32];
        snprintf(name, sizeof(name), "%s%s", property, axes[a].suffix);
        int axis_start = (int)tbox_style_logical_side(units, (size_t)axes[a].start), axis_end = (int)tbox_style_logical_side(units, (size_t)axes[a].end);
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
        tbox_string_view tokens[4];
        size_t count;
        if (decl == NULL || !tbox_style_split_box_shorthand(decl->value, tokens, &count) || count > 2)
            continue;
        tbox_style_length start, end;
        if (!tbox_style_parse_edge_length(tokens[0], units, allow_auto, &start))
            continue;
        if (count == 1)
            end = start;
        else if (!tbox_style_parse_edge_length(tokens[1], units, allow_auto, &end))
            continue;
        tbox_style_offer_edge(decl, start, axis_start, winners, out);
        tbox_style_offer_edge(decl, end, axis_end, winners, out);
    }

    static const struct {
        const char *suffix;
        int side;
    } logical[] = {
        { "-block-start",  0 },
        { "-block-end",    2 },
        { "-inline-start", 3 },
        { "-inline-end",   1 },
    };
    for (size_t l = 0; l < sizeof(logical) / sizeof(logical[0]); l++) {
        char name[32];
        snprintf(name, sizeof(name), "%s%s", property, logical[l].suffix);
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
        tbox_style_length parsed;
        int side = (int)tbox_style_logical_side(units, (size_t)logical[l].side);
        if (decl != NULL && tbox_style_parse_edge_length(decl->value, units, allow_auto, &parsed))
            tbox_style_offer_edge(decl, parsed, side, winners, out);
    }
}

/* A border/outline style keyword. `hidden` is only valid for borders
 * (`allow_hidden`). */
static bool tbox_style_parse_border_style(tbox_string_view raw, bool allow_hidden, tbox_style_border_style *out) {
    static const struct {
        const char *name;
        tbox_style_border_style value;
    } styles[] = {
        { "none",   TBOX_STYLE_BORDER_STYLE_NONE   },
        { "solid",  TBOX_STYLE_BORDER_STYLE_SOLID  },
        { "dashed", TBOX_STYLE_BORDER_STYLE_DASHED },
        { "dotted", TBOX_STYLE_BORDER_STYLE_DOTTED },
        { "double", TBOX_STYLE_BORDER_STYLE_DOUBLE },
        { "groove", TBOX_STYLE_BORDER_STYLE_GROOVE },
        { "ridge",  TBOX_STYLE_BORDER_STYLE_RIDGE  },
        { "inset",  TBOX_STYLE_BORDER_STYLE_INSET  },
        { "outset", TBOX_STYLE_BORDER_STYLE_OUTSET },
    };
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    if (allow_hidden && tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("hidden"))) {
        *out = TBOX_STYLE_BORDER_STYLE_NONE;
        return true;
    }
    for (size_t i = 0; i < sizeof(styles) / sizeof(styles[0]); i++) {
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr(styles[i].name))) {
            *out = styles[i].value;
            return true;
        }
    }
    return false;
}

/* Parses uniform `border` and `outline` shorthands. Tokens are classified as
 * a nonnegative px/em/keyword width, a style keyword (see
 * tbox_style_parse_border_style; `hidden` only when `allow_hidden`, i.e.
 * for `border` but not `outline`), or color (including
 * currentColor). A token matching none of the three
 * is silently ignored -- it never invalidates the other tokens, nor the
 * declaration as a whole (same robustness posture as the rest of Style/CSS
 * Parser). `out_width`/`out_style`/`out_color` are only written when their
 * respective token classifies successfully; on entry they already hold the
 * caller's initial values. Returns whether a declaration was found
 * at all (false when absent, callers just keep the pre-filled initial
 * values). */
static bool tbox_style_resolve_border(const tbox_css_computed_style *computed, const char *property, bool allow_hidden, const tbox_style_units *units, tbox_css_rgba current_color, double *out_width, tbox_style_border_style *out_style, tbox_css_rgba *out_color) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(property));
    if (decl == NULL) {
        return false;
    }

    tbox_string_view text = tbox_string_view_trim_ascii_space(decl->value);
    size_t i              = 0;
    while (i < text.size) {
        while (i < text.size && tbox_ascii_is_space(text.data[i])) {
            i++;
        }
        if (i >= text.size) {
            break;
        }
        size_t start = i;
        int depth    = 0; /* rgb(0 0 0) stays one token */
        while (i < text.size && (depth > 0 || !tbox_ascii_is_space(text.data[i]))) {
            if (text.data[i] == '(')
                depth++;
            else if (text.data[i] == ')' && depth > 0)
                depth--;
            i++;
        }
        tbox_string_view token = tbox_string_view_make(text.data + start, i - start);

        double width;
        tbox_css_rgba color;
        if (tbox_style_parse_border_width(token, units, &width)) {
            *out_width = width;
        } else if (tbox_style_parse_border_style(token, allow_hidden, out_style)) {
            /* style kept */
        } else if (tbox_style_parse_edge_color(token, current_color, &color)) {
            *out_color = color;
        }
        /* else: unrecognized token, ignored -- keep scanning. */
    }

    return true;
}

static bool tbox_style_border_longhand_wins(const tbox_css_resolved_declaration *longhand, const tbox_css_resolved_declaration *shorthand) {
    return longhand != NULL && (shorthand == NULL || tbox_css_cascade_priority_compare(longhand, shorthand) > 0);
}

static bool tbox_style_rgba_equal(tbox_css_rgba a, tbox_css_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/* True, recording `candidate` as the new winner, when it beats `*winner`
 * (or nothing has won yet) -- ordinary cascade precedence between a
 * shorthand and its longhands. */
static bool tbox_style_claim(const tbox_css_resolved_declaration *candidate, const tbox_css_resolved_declaration **winner) {
    if (candidate == NULL)
        return false;
    if (*winner != NULL && tbox_css_cascade_priority_compare(candidate, *winner) <= 0)
        return false;
    *winner = candidate;
    return true;
}

static void tbox_style_resolve_border_sides(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_css_rgba current_color, double widths[4], tbox_style_border_style styles[4], tbox_css_rgba colors[4]) {
    static const char *const sides[4]                    = { "top", "right", "bottom", "left" };
    const tbox_css_resolved_declaration *width_winner[4] = { NULL, NULL, NULL, NULL };
    const tbox_css_resolved_declaration *style_winner[4] = { NULL, NULL, NULL, NULL };
    const tbox_css_resolved_declaration *color_winner[4] = { NULL, NULL, NULL, NULL };
    for (size_t i = 0; i < 4; i++) {
        widths[i] = 0.0;
        styles[i] = TBOX_STYLE_BORDER_STYLE_NONE;
        colors[i] = current_color;
    }

    /* Shorthands: `border` for every side, `border-<side>` for one. Parts
     * a shorthand leaves out take their initial values. */
    for (size_t s = 0; s < 5; s++) {
        char name[32];
        snprintf(name, sizeof(name), s == 0 ? "border" : "border-%s", s == 0 ? "" : sides[s - 1]);
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
        if (decl == NULL)
            continue;
        double width                         = 0.0;
        tbox_style_border_style border_style = TBOX_STYLE_BORDER_STYLE_NONE;
        tbox_css_rgba color                  = current_color;
        tbox_style_resolve_border(computed, name, true, units, current_color, &width, &border_style, &color);
        for (size_t i = (s == 0 ? 0 : s - 1); i < (s == 0 ? 4 : s); i++) {
            if (tbox_style_claim(decl, &width_winner[i]))
                widths[i] = width;
            if (tbox_style_claim(decl, &style_winner[i]))
                styles[i] = border_style;
            if (tbox_style_claim(decl, &color_winner[i]))
                colors[i] = color;
        }
    }

    /* `border-width/-style/-color`: 1-4 values, all valid or ignored. */
    static const char *const parts[3] = { "width", "style", "color" };
    for (size_t part = 0; part < 3; part++) {
        char name[32];
        snprintf(name, sizeof(name), "border-%s", parts[part]);
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
        tbox_string_view tokens[4];
        size_t count;
        if (decl == NULL || !tbox_style_split_box_shorthand(decl->value, tokens, &count))
            continue;
        double parsed_widths[4];
        tbox_style_border_style parsed_styles[4];
        tbox_css_rgba parsed_colors[4];
        bool valid = true;
        for (size_t t = 0; t < count && valid; t++) {
            valid = part == 0 ? tbox_style_parse_border_width(tokens[t], units, &parsed_widths[t]) : part == 1 ? tbox_style_parse_border_style(tokens[t], true, &parsed_styles[t]) : tbox_style_parse_edge_color(tokens[t], current_color, &parsed_colors[t]);
        }
        if (!valid)
            continue;
        for (size_t i = 0; i < 4; i++) {
            size_t t = tbox_style_four_value_index(count, i);
            if (part == 0 && tbox_style_claim(decl, &width_winner[i]))
                widths[i] = parsed_widths[t];
            if (part == 1 && tbox_style_claim(decl, &style_winner[i]))
                styles[i] = parsed_styles[t];
            if (part == 2 && tbox_style_claim(decl, &color_winner[i]))
                colors[i] = parsed_colors[t];
        }
    }

    /* `border-<side>-width/-style/-color`. */
    for (size_t i = 0; i < 4; i++) {
        for (size_t part = 0; part < 3; part++) {
            char name[40];
            snprintf(name, sizeof(name), "border-%s-%s", sides[i], parts[part]);
            const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
            if (decl == NULL)
                continue;
            double width;
            tbox_style_border_style border_style;
            tbox_css_rgba color;
            if (part == 0 && tbox_style_parse_border_width(decl->value, units, &width) && tbox_style_claim(decl, &width_winner[i]))
                widths[i] = width;
            if (part == 1 && tbox_style_parse_border_style(decl->value, true, &border_style) && tbox_style_claim(decl, &style_winner[i]))
                styles[i] = border_style;
            if (part == 2 && tbox_style_parse_edge_color(decl->value, current_color, &color) && tbox_style_claim(decl, &color_winner[i]))
                colors[i] = color;
        }
    }

    /* Logical axis shorthands affect both sides of their axis. */
    static const struct {
        const char *name;
        size_t first, second;
    } axes[] = {
        { "border-block",  0, 2 },
        { "border-inline", 1, 3 },
    };
    for (size_t axis = 0; axis < 2; axis++) {
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(axes[axis].name));
        if (decl == NULL)
            continue;
        double width                         = 0.0;
        tbox_style_border_style border_style = TBOX_STYLE_BORDER_STYLE_NONE;
        tbox_css_rgba color                  = current_color;
        tbox_style_resolve_border(computed, axes[axis].name, true, units, current_color, &width, &border_style, &color);
        const size_t targets[] = { axes[axis].first, axes[axis].second };
        for (size_t t = 0; t < 2; t++) {
            size_t i = targets[t];
            if (tbox_style_claim(decl, &width_winner[i]))
                widths[i] = width;
            if (tbox_style_claim(decl, &style_winner[i]))
                styles[i] = border_style;
            if (tbox_style_claim(decl, &color_winner[i]))
                colors[i] = color;
        }
    }

    /* `border-block/-inline-width/-style/-color`: one value for both sides
     * of the axis, or two (start, end); all valid or ignored. */
    for (size_t axis = 0; axis < 2; axis++) {
        for (size_t part = 0; part < 3; part++) {
            char name[40];
            snprintf(name, sizeof(name), "%s-%s", axes[axis].name, parts[part]);
            const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
            tbox_string_view tokens[4];
            size_t count;
            if (decl == NULL || !tbox_style_split_box_shorthand(decl->value, tokens, &count) || count > 2)
                continue;
            double parsed_widths[2];
            tbox_style_border_style parsed_styles[2];
            tbox_css_rgba parsed_colors[2];
            bool valid = true;
            for (size_t t = 0; t < count && valid; t++)
                valid = part == 0 ? tbox_style_parse_border_width(tokens[t], units, &parsed_widths[t]) : part == 1 ? tbox_style_parse_border_style(tokens[t], true, &parsed_styles[t]) : tbox_style_parse_edge_color(tokens[t], current_color, &parsed_colors[t]);
            if (!valid)
                continue;
            /* block: top, bottom; inline: left (start), right (end). */
            const size_t targets[2] = { tbox_style_logical_side(units, axis == 0 ? 0 : 3), tbox_style_logical_side(units, axis == 0 ? 2 : 1) };
            for (size_t t = 0; t < 2; t++) {
                size_t i = targets[t], from = count == 2 ? t : 0;
                if (part == 0 && tbox_style_claim(decl, &width_winner[i]))
                    widths[i] = parsed_widths[from];
                if (part == 1 && tbox_style_claim(decl, &style_winner[i]))
                    styles[i] = parsed_styles[from];
                if (part == 2 && tbox_style_claim(decl, &color_winner[i]))
                    colors[i] = parsed_colors[from];
            }
        }
    }

    /* Logical sides map to physical sides in the engine's left-to-right
     * writing mode. Their shorthands reset omitted components, just like
     * border-top/right/bottom/left, and compete by normal cascade priority. */
    static const struct {
        const char *name;
        size_t side;
    } logical[] = {
        { "block-start",  0 },
        { "inline-end",   1 },
        { "block-end",    2 },
        { "inline-start", 3 },
    };
    for (size_t l = 0; l < 4; l++) {
        size_t i = tbox_style_logical_side(units, logical[l].side);
        char name[48];
        snprintf(name, sizeof(name), "border-%s", logical[l].name);
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
        if (decl != NULL) {
            double width                         = 0.0;
            tbox_style_border_style border_style = TBOX_STYLE_BORDER_STYLE_NONE;
            tbox_css_rgba color                  = current_color;
            tbox_style_resolve_border(computed, name, true, units, current_color, &width, &border_style, &color);
            if (tbox_style_claim(decl, &width_winner[i]))
                widths[i] = width;
            if (tbox_style_claim(decl, &style_winner[i]))
                styles[i] = border_style;
            if (tbox_style_claim(decl, &color_winner[i]))
                colors[i] = color;
        }
        for (size_t part = 0; part < 3; part++) {
            snprintf(name, sizeof(name), "border-%s-%s", logical[l].name, parts[part]);
            decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
            if (decl == NULL)
                continue;
            double width;
            tbox_style_border_style border_style;
            tbox_css_rgba color;
            if (part == 0 && tbox_style_parse_border_width(decl->value, units, &width) && tbox_style_claim(decl, &width_winner[i]))
                widths[i] = width;
            if (part == 1 && tbox_style_parse_border_style(decl->value, true, &border_style) && tbox_style_claim(decl, &style_winner[i]))
                styles[i] = border_style;
            if (part == 2 && tbox_style_parse_edge_color(decl->value, current_color, &color) && tbox_style_claim(decl, &color_winner[i]))
                colors[i] = color;
        }
    }
}

/* CSS clockwise shorthand expansion, `horizontal / vertical` for
 * elliptical corners; individual corners obey the same cascade precedence
 * as the existing border longhands and take one (circular) or two
 * (horizontal vertical) radii. */
static void tbox_style_resolve_border_radius(const tbox_css_computed_style *computed, const tbox_style_units *units, double out[4], double out_percent[4], double out_vertical[4], double out_vertical_percent[4]) {
    for (size_t i = 0; i < 4; i++)
        out[i] = out_percent[i] = out_vertical[i] = out_vertical_percent[i] = 0.0;
    const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("border-radius"));
    bool shorthand_valid                           = false;
    if (shorthand != NULL) {
        tbox_string_view tokens[9];
        size_t count = tbox_style_tokens(shorthand->value, tokens, 9);
        size_t slash = count;
        for (size_t i = 0; i < count; i++)
            if (tokens[i].size == 1 && tokens[i].data[0] == '/')
                slash = i;
        double h[4], hp[4], v[4], vp[4];
        if (count > 0 && tbox_style_parse_radius_list(tokens, slash, units, h, hp)) {
            if (slash == count) {
                memcpy(v, h, sizeof(h));
                memcpy(vp, hp, sizeof(hp));
                shorthand_valid = true;
            } else {
                shorthand_valid = tbox_style_parse_radius_list(tokens + slash + 1, count - slash - 1, units, v, vp);
            }
        }
        if (shorthand_valid) {
            memcpy(out, h, sizeof(h));
            memcpy(out_percent, hp, sizeof(hp));
            memcpy(out_vertical, v, sizeof(v));
            memcpy(out_vertical_percent, vp, sizeof(vp));
        }
    }

    static const char *const names[4][2] = {
        { "border-top-left-radius",     "border-start-start-radius" },
        { "border-top-right-radius",    "border-start-end-radius"   },
        { "border-bottom-right-radius", "border-end-end-radius"     },
        { "border-bottom-left-radius",  "border-end-start-radius"   },
    };
    /* The logical corner on each physical corner: start-start sits
     * between block-start and inline-start, wherever direction and
     * writing-mode put them. */
    static const size_t corner_sides[4][2] = { { 0, 3 }, { 0, 1 }, { 2, 1 }, { 2, 3 } };
    size_t logical_at[4] = { 0, 1, 2, 3 };
    for (size_t l = 0; l < 4; l++) {
        size_t a = tbox_style_logical_side(units, corner_sides[l][0]), b = tbox_style_logical_side(units, corner_sides[l][1]);
        for (size_t c = 0; c < 4; c++)
            if ((corner_sides[c][0] == a && corner_sides[c][1] == b) || (corner_sides[c][0] == b && corner_sides[c][1] == a))
                logical_at[c] = l;
    }
    for (size_t i = 0; i < 4; i++) {
        const tbox_css_resolved_declaration *longhand = NULL;
        tbox_style_claim(tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(names[i][0])), &longhand);
        tbox_style_claim(tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(names[logical_at[i]][1])), &longhand);
        if (tbox_style_border_longhand_wins(longhand, shorthand_valid ? shorthand : NULL)) {
            tbox_string_view tokens[3];
            size_t count = tbox_style_tokens(longhand->value, tokens, 3);
            double radius, percent, vertical, vertical_percent;
            if ((count == 1 || count == 2) && tbox_style_parse_radius(tokens[0], units, &radius, &percent) && tbox_style_parse_radius(tokens[count - 1], units, &vertical, &vertical_percent)) {
                out[i]                  = radius;
                out_percent[i]          = percent;
                out_vertical[i]         = vertical;
                out_vertical_percent[i] = vertical_percent;
            }
        }
    }
}

/* NOVO (visual fidelity): `box-shadow: <offset-x> <offset-y> [<blur-radius>]
 * <color>` -- a whitespace-tokenizing loop shaped after
 * tbox_style_resolve_border above, with ONE addition that function doesn't
 * need: a token may itself contain internal whitespace when inside
 * parentheses (e.g. the color `rgba(0, 0, 0, 0.5)`, commonly authored with
 * a space after each comma) -- the scanner tracks paren depth and only
 * treats whitespace as a token boundary at depth 0, so that whole color
 * function call is captured as ONE token rather than shredded into
 * "rgba(0,", "0,", "0,", "0.5)". The first two "px" tokens found become
 * offset-x/offset-y (in order); a third "px" token (if any) becomes
 * blur-radius; the first token that parses as a color (tbox_css_color_parse
 * -- named/hex/rgb()/rgba()/hsl()/hsla(), all already supported) becomes
 * the shadow color. A comma at paren depth 0 (separating multiple shadows,
 * out of scope -- only ONE shadow is supported; a comma INSIDE a color
 * function's own argument list doesn't count) makes the whole declaration
 * ignored, same "recognized syntax only" posture as every other property
 * here. Writes nothing and returns false unless a color AND both offsets
 * were found -- an incomplete/unrecognized declaration is not a shadow at
 * all, same as `border` needing at least a recognized token to do
 * anything. */

static bool tbox_style_parse_list_style_type(tbox_string_view raw, tbox_style_list_style_type *out) {
    static const struct {
        const char *name;
        tbox_style_list_style_type value;
    } types[] = {
        { "disc",                 TBOX_STYLE_LIST_STYLE_DISC                 },
        { "circle",               TBOX_STYLE_LIST_STYLE_CIRCLE               },
        { "square",               TBOX_STYLE_LIST_STYLE_SQUARE               },
        { "decimal",              TBOX_STYLE_LIST_STYLE_DECIMAL              },
        { "decimal-leading-zero", TBOX_STYLE_LIST_STYLE_DECIMAL_LEADING_ZERO },
        { "lower-alpha",          TBOX_STYLE_LIST_STYLE_LOWER_ALPHA          },
        { "lower-latin",          TBOX_STYLE_LIST_STYLE_LOWER_ALPHA          },
        { "upper-alpha",          TBOX_STYLE_LIST_STYLE_UPPER_ALPHA          },
        { "upper-latin",          TBOX_STYLE_LIST_STYLE_UPPER_ALPHA          },
        { "lower-roman",          TBOX_STYLE_LIST_STYLE_LOWER_ROMAN          },
        { "upper-roman",          TBOX_STYLE_LIST_STYLE_UPPER_ROMAN          },
        { "lower-greek",          TBOX_STYLE_LIST_STYLE_LOWER_GREEK          },
        { "disclosure-open",      TBOX_STYLE_LIST_STYLE_DISCLOSURE_OPEN      },
        { "disclosure-closed",    TBOX_STYLE_LIST_STYLE_DISCLOSURE_CLOSED    },
        { "none",                 TBOX_STYLE_LIST_STYLE_NONE                 },
    };
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr(types[i].name))) {
            *out = types[i].value;
            return true;
        }
    }
    return false;
}

/* `list-style-type` plus the `list-style` shorthand, of which only the type
 * keyword is supported (position and image tokens are ignored). A shorthand
 * without a type resets it to `disc`, as any shorthand resets its omitted
 * longhands. Inheritable. */
static tbox_style_list_style_type tbox_style_resolve_list_style_type(const tbox_css_computed_style *computed, tbox_style_list_style_type inherited) {
    tbox_style_list_style_type result              = inherited;
    const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style"));
    if (shorthand != NULL) {
        result = TBOX_STYLE_LIST_STYLE_DISC;
        tbox_string_view tokens[4];
        size_t count;
        if (tbox_style_split_box_shorthand(shorthand->value, tokens, &count))
            for (size_t i = 0; i < count; i++)
                tbox_style_parse_list_style_type(tokens[i], &result);
    }
    const tbox_css_resolved_declaration *longhand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style-type"));
    tbox_style_list_style_type parsed;
    if (tbox_style_border_longhand_wins(longhand, shorthand) && tbox_style_parse_list_style_type(longhand->value, &parsed))
        result = parsed;
    return result;
}

/* ---- flexbox ---- */

typedef struct tbox_style_keyword {
    const char *name;
    int value;
} tbox_style_keyword;

static bool tbox_style_lookup(tbox_string_view raw, const tbox_style_keyword *table, size_t count, int *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    for (size_t i = 0; i < count; i++) {
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr(table[i].name))) {
            *out = table[i].value;
            return true;
        }
    }
    return false;
}

static const tbox_style_keyword tbox_style_flex_directions[] = {
    { "row",            TBOX_STYLE_FLEX_DIRECTION_ROW            },
    { "row-reverse",    TBOX_STYLE_FLEX_DIRECTION_ROW_REVERSE    },
    { "column",         TBOX_STYLE_FLEX_DIRECTION_COLUMN         },
    { "column-reverse", TBOX_STYLE_FLEX_DIRECTION_COLUMN_REVERSE },
};
static const tbox_style_keyword tbox_style_flex_wraps[] = {
    { "nowrap",       TBOX_STYLE_FLEX_WRAP_NOWRAP       },
    { "wrap",         TBOX_STYLE_FLEX_WRAP_WRAP         },
    { "wrap-reverse", TBOX_STYLE_FLEX_WRAP_WRAP_REVERSE },
};
/* justify-content: `stretch` behaves as `flex-start` there. */
static const tbox_style_keyword tbox_style_flex_justifies[] = {
    { "normal",        TBOX_STYLE_FLEX_JUSTIFY_NORMAL        },
    { "flex-start",    TBOX_STYLE_FLEX_JUSTIFY_START         },
    { "start",         TBOX_STYLE_FLEX_JUSTIFY_START         },
    { "left",          TBOX_STYLE_FLEX_JUSTIFY_START         },
    { "stretch",       TBOX_STYLE_FLEX_JUSTIFY_STRETCH       },
    { "flex-end",      TBOX_STYLE_FLEX_JUSTIFY_END           },
    { "end",           TBOX_STYLE_FLEX_JUSTIFY_END           },
    { "right",         TBOX_STYLE_FLEX_JUSTIFY_END           },
    { "center",        TBOX_STYLE_FLEX_JUSTIFY_CENTER        },
    { "space-between", TBOX_STYLE_FLEX_JUSTIFY_SPACE_BETWEEN },
    { "space-around",  TBOX_STYLE_FLEX_JUSTIFY_SPACE_AROUND  },
    { "space-evenly",  TBOX_STYLE_FLEX_JUSTIFY_SPACE_EVENLY  },
};
static const tbox_style_keyword tbox_style_flex_align_contents[] = {
    { "normal",        TBOX_STYLE_FLEX_JUSTIFY_NORMAL        },
    { "stretch",       TBOX_STYLE_FLEX_JUSTIFY_STRETCH       },
    { "flex-start",    TBOX_STYLE_FLEX_JUSTIFY_START         },
    { "start",         TBOX_STYLE_FLEX_JUSTIFY_START         },
    { "flex-end",      TBOX_STYLE_FLEX_JUSTIFY_END           },
    { "end",           TBOX_STYLE_FLEX_JUSTIFY_END           },
    { "center",        TBOX_STYLE_FLEX_JUSTIFY_CENTER        },
    { "space-between", TBOX_STYLE_FLEX_JUSTIFY_SPACE_BETWEEN },
    { "space-around",  TBOX_STYLE_FLEX_JUSTIFY_SPACE_AROUND  },
    { "space-evenly",  TBOX_STYLE_FLEX_JUSTIFY_SPACE_EVENLY  },
};
/* align-items/align-self; `auto` (align-self only) is NORMAL. `last
 * baseline` aligns first baselines, the only kind supported. */
static const tbox_style_keyword tbox_style_flex_aligns[] = {
    { "normal",         TBOX_STYLE_FLEX_ALIGN_NORMAL   },
    { "auto",           TBOX_STYLE_FLEX_ALIGN_NORMAL   },
    { "stretch",        TBOX_STYLE_FLEX_ALIGN_STRETCH  },
    { "flex-start",     TBOX_STYLE_FLEX_ALIGN_START    },
    { "start",          TBOX_STYLE_FLEX_ALIGN_START    },
    { "self-start",     TBOX_STYLE_FLEX_ALIGN_START    },
    { "flex-end",       TBOX_STYLE_FLEX_ALIGN_END      },
    { "end",            TBOX_STYLE_FLEX_ALIGN_END      },
    { "self-end",       TBOX_STYLE_FLEX_ALIGN_END      },
    { "center",         TBOX_STYLE_FLEX_ALIGN_CENTER   },
    { "baseline",       TBOX_STYLE_FLEX_ALIGN_BASELINE },
    { "first baseline", TBOX_STYLE_FLEX_ALIGN_BASELINE },
    { "last baseline",  TBOX_STYLE_FLEX_ALIGN_BASELINE },
};
#define TBOX_STYLE_COUNT(table) (sizeof(table) / sizeof((table)[0]))

/* A keyword property: the declared value when it's in `table`, else
 * `initial` (these properties are not inherited). */
static int tbox_style_resolve_keyword(const tbox_css_computed_style *computed, const char *property, const tbox_style_keyword *table, size_t count, int initial) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(property));
    int value                                 = initial;
    if (decl != NULL)
        tbox_style_lookup(decl->value, table, count, &value);
    return value;
}

/* A nonnegative number (flex-grow/flex-shrink). */
static bool tbox_style_parse_flex_factor(tbox_string_view raw, double *out) {
    double value;
    if (!tbox_style_parse_number(tbox_string_view_trim_ascii_space(raw), &value) || value < 0.0)
        return false;
    *out = value;
    return true;
}

/* A gap: `normal` (AUTO, i.e. 0) or a nonnegative px/em/percentage. */
static bool tbox_style_parse_gap(tbox_string_view raw, const tbox_style_units *units, tbox_style_length *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("normal"))) {
        *out = (tbox_style_length){ TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
        return true;
    }
    return tbox_style_parse_spacing_length(value, units, out) && out->kind != TBOX_STYLE_LENGTH_AUTO && out->value >= 0.0;
}

/* flex-basis: `auto`/`content` (AUTO) or a nonnegative length/percentage. */
static bool tbox_style_parse_flex_basis(tbox_string_view raw, const tbox_style_units *units, tbox_style_length *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("content"))) {
        *out = (tbox_style_length){ TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
        return true;
    }
    return tbox_style_parse_spacing_length(value, units, out) && out->value >= 0.0;
}

/* The `flex` shorthand: `none` (0 0 auto), `auto` (1 1 auto), `initial`
 * (0 1 auto), or up to two numbers (grow, then shrink) and a basis in any
 * order; with a number but no basis the basis is 0%, and an omitted shrink
 * is 1. */
static bool tbox_style_parse_flex(tbox_string_view raw, const tbox_style_units *units, double *grow, double *shrink, tbox_style_length *basis) {
    tbox_string_view value             = tbox_string_view_trim_ascii_space(raw);
    const tbox_style_length auto_basis = { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("none"))) {
        *grow = 0.0, *shrink = 0.0, *basis = auto_basis;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("auto"))) {
        *grow = 1.0, *shrink = 1.0, *basis = auto_basis;
        return true;
    }
    if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("initial"))) {
        *grow = 0.0, *shrink = 1.0, *basis = auto_basis;
        return true;
    }
    tbox_string_view tokens[4];
    size_t count;
    if (!tbox_style_split_box_shorthand(value, tokens, &count) || count > 3)
        return false;
    /* [<grow> <shrink>?] || <basis>: the two factors must be adjacent. */
    double factors[2];
    size_t factor_count = 0;
    bool has_basis = false, previous_was_factor = false;
    tbox_style_length parsed_basis = { TBOX_STYLE_LENGTH_PERCENT, 0.0, 0.0, 0, 0.0, 0.0 };
    for (size_t i = 0; i < count; i++) {
        double factor;
        bool can_take_factor = factor_count == 0 || (factor_count == 1 && previous_was_factor);
        if (can_take_factor && tbox_style_parse_flex_factor(tokens[i], &factor)) {
            factors[factor_count++] = factor;
            previous_was_factor     = true;
        } else if (!has_basis && tbox_style_parse_flex_basis(tokens[i], units, &parsed_basis)) {
            has_basis           = true;
            previous_was_factor = false;
        } else {
            return false;
        }
    }
    *grow   = factor_count > 0 ? factors[0] : 1.0;
    *shrink = factor_count > 1 ? factors[1] : 1.0;
    *basis  = parsed_basis;
    return true;
}

/* Multi-column sizing and decoration. Invalid shorthands claim no fields. */
static bool tbox_style_parse_column_count(tbox_string_view raw, int *out) {
    if (tbox_style_is(raw, "auto")) {
        *out = 0;
        return true;
    }
    return tbox_style_parse_integer(raw, out) && *out > 0;
}

static bool tbox_style_parse_column_width(tbox_string_view raw, const tbox_style_units *units, tbox_style_length *out) {
    return tbox_style_parse_spacing_length(raw, units, out) &&
        (out->kind == TBOX_STYLE_LENGTH_AUTO || (out->kind == TBOX_STYLE_LENGTH_PX && out->value > 0.0));
}

static void tbox_style_resolve_columns(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style *style) {
    style->column_width = (tbox_style_length){ .kind = TBOX_STYLE_LENGTH_AUTO };
    const tbox_css_resolved_declaration *columns = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("columns"));
    if (columns != NULL) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(columns->value, tokens, 3);
        int number = 0;
        tbox_style_length width = { .kind = TBOX_STYLE_LENGTH_AUTO };
        bool have_count = false, have_width = false, valid = count > 0 && count <= 2;
        for (size_t i = 0; i < count && valid; i++) {
            if (tbox_style_is(tokens[i], "auto"))
                continue;
            int n;
            tbox_style_length w;
            if (!have_count && tbox_style_parse_column_count(tokens[i], &n))
                number = n, have_count = true;
            else if (!have_width && tbox_style_parse_column_width(tokens[i], units, &w))
                width = w, have_width = true;
            else
                valid = false;
        }
        if (valid)
            style->column_count = number, style->column_width = width;
        else
            columns = NULL;
    }
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-count"));
    int number;
    if (tbox_style_border_longhand_wins(decl, columns) && tbox_style_parse_column_count(decl->value, &number))
        style->column_count = number;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-width"));
    tbox_style_length width;
    if (tbox_style_border_longhand_wins(decl, columns) && tbox_style_parse_column_width(decl->value, units, &width))
        style->column_width = width;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-fill"));
    if (decl != NULL) {
        if (tbox_style_is(decl->value, "auto")) style->column_fill = TBOX_STYLE_COLUMN_FILL_AUTO;
        else if (tbox_style_is(decl->value, "balance-all")) style->column_fill = TBOX_STYLE_COLUMN_FILL_BALANCE_ALL;
    }
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-span"));
    style->column_span_all = decl != NULL && tbox_style_is(decl->value, "all");

    style->column_rule_width = 3.0;
    style->column_rule_color = style->color;
    const tbox_css_resolved_declaration *rule = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-rule"));
    if (rule != NULL) {
        tbox_string_view tokens[4];
        size_t count = tbox_style_tokens(rule->value, tokens, 4);
        bool have_width = false, have_style = false, have_color = false, valid = count > 0 && count <= 3;
        double w = 3.0;
        tbox_style_border_style st = TBOX_STYLE_BORDER_STYLE_NONE;
        tbox_css_rgba color = style->color;
        for (size_t i = 0; i < count && valid; i++) {
            if (!have_width && tbox_style_parse_border_width(tokens[i], units, &w)) have_width = true;
            else if (!have_style && tbox_style_parse_border_style(tokens[i], true, &st)) have_style = true;
            else if (!have_color && tbox_style_parse_edge_color(tokens[i], style->color, &color)) have_color = true;
            else valid = false;
        }
        if (valid) {
            style->column_rule_width = w;
            style->column_rule_style = st;
            style->column_rule_color = color;
        } else rule = NULL;
    }
    double w;
    tbox_style_border_style st;
    tbox_css_rgba color;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-rule-width"));
    if (tbox_style_border_longhand_wins(decl, rule) && tbox_style_parse_border_width(decl->value, units, &w)) style->column_rule_width = w;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-rule-style"));
    if (tbox_style_border_longhand_wins(decl, rule) && tbox_style_parse_border_style(decl->value, true, &st)) style->column_rule_style = st;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-rule-color"));
    if (tbox_style_border_longhand_wins(decl, rule) && tbox_style_parse_edge_color(decl->value, style->color, &color)) style->column_rule_color = color;

    static const char *const breaks[] = { "break-before", "break-after", "break-inside" };
    tbox_style_column_break *out[] = { &style->break_before, &style->break_after, &style->break_inside };
    for (size_t i = 0; i < 3; i++) {
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(breaks[i]));
        if (decl == NULL) continue;
        if (tbox_style_is(decl->value, "avoid") || tbox_style_is(decl->value, "avoid-column")) *out[i] = TBOX_STYLE_COLUMN_BREAK_AVOID;
        else if (i != 2 && tbox_style_is(decl->value, "column")) *out[i] = TBOX_STYLE_COLUMN_BREAK_COLUMN;
    }
}

static void tbox_style_resolve_flex(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style *style) {
    const tbox_css_resolved_declaration *flow = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex-flow"));
    style->flex_direction                     = TBOX_STYLE_FLEX_DIRECTION_ROW;
    style->flex_wrap                          = TBOX_STYLE_FLEX_WRAP_NOWRAP;
    if (flow != NULL) {
        tbox_string_view tokens[4];
        size_t count;
        if (tbox_style_split_box_shorthand(flow->value, tokens, &count) && count <= 2) {
            for (size_t i = 0; i < count; i++) {
                int value;
                if (tbox_style_lookup(tokens[i], tbox_style_flex_directions, TBOX_STYLE_COUNT(tbox_style_flex_directions), &value))
                    style->flex_direction = (tbox_style_flex_direction)value;
                else if (tbox_style_lookup(tokens[i], tbox_style_flex_wraps, TBOX_STYLE_COUNT(tbox_style_flex_wraps), &value))
                    style->flex_wrap = (tbox_style_flex_wrap)value;
            }
        }
    }
    const tbox_css_resolved_declaration *direction = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex-direction"));
    int value;
    if (tbox_style_border_longhand_wins(direction, flow) && tbox_style_lookup(direction->value, tbox_style_flex_directions, TBOX_STYLE_COUNT(tbox_style_flex_directions), &value))
        style->flex_direction = (tbox_style_flex_direction)value;
    const tbox_css_resolved_declaration *wrap = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex-wrap"));
    if (tbox_style_border_longhand_wins(wrap, flow) && tbox_style_lookup(wrap->value, tbox_style_flex_wraps, TBOX_STYLE_COUNT(tbox_style_flex_wraps), &value))
        style->flex_wrap = (tbox_style_flex_wrap)value;

    style->justify_content = (tbox_style_flex_justify)tbox_style_resolve_keyword(computed, "justify-content", tbox_style_flex_justifies, TBOX_STYLE_COUNT(tbox_style_flex_justifies), TBOX_STYLE_FLEX_JUSTIFY_NORMAL);
    style->align_content   = (tbox_style_flex_justify)tbox_style_resolve_keyword(computed, "align-content", tbox_style_flex_align_contents, TBOX_STYLE_COUNT(tbox_style_flex_align_contents), TBOX_STYLE_FLEX_JUSTIFY_NORMAL);
    style->align_items     = (tbox_style_flex_align)tbox_style_resolve_keyword(computed, "align-items", tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), TBOX_STYLE_FLEX_ALIGN_NORMAL);
    style->justify_items  = (tbox_style_flex_align)tbox_style_resolve_keyword(computed, "justify-items", tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), TBOX_STYLE_FLEX_ALIGN_NORMAL);
    style->justify_self   = (tbox_style_flex_align)tbox_style_resolve_keyword(computed, "justify-self", tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), TBOX_STYLE_FLEX_ALIGN_NORMAL);
    style->align_self      = (tbox_style_flex_align)tbox_style_resolve_keyword(computed, "align-self", tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), TBOX_STYLE_FLEX_ALIGN_NORMAL);

    /* place-content: align-content [justify-content]. place-items and
     * place-self resolve both axes; only the align- axis affects flex.
     * A longhand of higher priority still wins. */
    const tbox_css_resolved_declaration *place = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("place-content"));
    if (place != NULL) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(place->value, tokens, 3);
        int align, justify;
        if ((count == 1 || count == 2) && tbox_style_lookup(tokens[0], tbox_style_flex_align_contents, TBOX_STYLE_COUNT(tbox_style_flex_align_contents), &align) && tbox_style_lookup(tokens[count - 1], tbox_style_flex_justifies, TBOX_STYLE_COUNT(tbox_style_flex_justifies), &justify)) {
            const tbox_css_resolved_declaration *ac = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("align-content"));
            const tbox_css_resolved_declaration *jc = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("justify-content"));
            if (!tbox_style_border_longhand_wins(ac, place))
                style->align_content = (tbox_style_flex_justify)align;
            if (!tbox_style_border_longhand_wins(jc, place))
                style->justify_content = (tbox_style_flex_justify)justify;
        }
    }
    static const char *const places[2][2] = {
        { "place-items", "align-items" },
        { "place-self",  "align-self"  }
    };
    for (int i = 0; i < 2; i++) {
        place = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(places[i][0]));
        tbox_string_view tokens[3];
        size_t count;
        int align, justify;
        if (place != NULL && (count = tbox_style_tokens(place->value, tokens, 3)) >= 1 && count <= 2 && tbox_style_lookup(tokens[0], tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), &align) && tbox_style_lookup(tokens[count - 1], tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), &justify) && !tbox_style_border_longhand_wins(tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(places[i][1])), place)) {
            if (i == 0)
                style->align_items = (tbox_style_flex_align)align;
            else
                style->align_self = (tbox_style_flex_align)align;
        }
    }

    static const char *const justify_places[2][2] = {
        { "place-items", "justify-items" }, { "place-self", "justify-self" }
    };
    for (int i = 0; i < 2; i++) {
        place = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(justify_places[i][0]));
        tbox_string_view tokens[3];
        size_t count;
        int align, justify;
        if (place != NULL && (count = tbox_style_tokens(place->value, tokens, 3)) >= 1 && count <= 2 &&
            tbox_style_lookup(tokens[0], tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), &align) &&
            tbox_style_lookup(tokens[count - 1], tbox_style_flex_aligns, TBOX_STYLE_COUNT(tbox_style_flex_aligns), &justify) &&
            !tbox_style_border_longhand_wins(tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(justify_places[i][1])), place)) {
            if (i == 0) style->justify_items = (tbox_style_flex_align)justify;
            else style->justify_self = (tbox_style_flex_align)justify;
        }
    }

    /* gap: one value for both axes, or row then column. */
    style->row_gap = style->column_gap       = (tbox_style_length){ TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    const tbox_css_resolved_declaration *gap = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("gap"));
    if (gap != NULL) {
        tbox_string_view tokens[4];
        size_t count;
        tbox_style_length row, column;
        if (tbox_style_split_box_shorthand(gap->value, tokens, &count) && count <= 2 && tbox_style_parse_gap(tokens[0], units, &row) && tbox_style_parse_gap(tokens[count - 1], units, &column)) {
            style->row_gap    = row;
            style->column_gap = column;
        }
    }
    const tbox_css_resolved_declaration *row_gap = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("row-gap"));
    tbox_style_length parsed_gap;
    if (tbox_style_border_longhand_wins(row_gap, gap) && tbox_style_parse_gap(row_gap->value, units, &parsed_gap))
        style->row_gap = parsed_gap;
    const tbox_css_resolved_declaration *column_gap = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("column-gap"));
    if (tbox_style_border_longhand_wins(column_gap, gap) && tbox_style_parse_gap(column_gap->value, units, &parsed_gap))
        style->column_gap = parsed_gap;

    style->flex_grow                          = 0.0;
    style->flex_shrink                        = 1.0;
    style->flex_basis                         = (tbox_style_length){ TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    const tbox_css_resolved_declaration *flex = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex"));
    if (flex != NULL && !tbox_style_parse_flex(flex->value, units, &style->flex_grow, &style->flex_shrink, &style->flex_basis))
        flex = NULL; /* invalid: the longhands decide alone */
    const tbox_css_resolved_declaration *grow = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex-grow"));
    double factor;
    if (tbox_style_border_longhand_wins(grow, flex) && tbox_style_parse_flex_factor(grow->value, &factor))
        style->flex_grow = factor;
    const tbox_css_resolved_declaration *shrink = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex-shrink"));
    if (tbox_style_border_longhand_wins(shrink, flex) && tbox_style_parse_flex_factor(shrink->value, &factor))
        style->flex_shrink = factor;
    const tbox_css_resolved_declaration *basis = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("flex-basis"));
    tbox_style_length parsed_basis;
    if (tbox_style_border_longhand_wins(basis, flex) && tbox_style_parse_flex_basis(basis->value, units, &parsed_basis))
        style->flex_basis = parsed_basis;

    style->order                               = 0;
    const tbox_css_resolved_declaration *order = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("order"));
    double parsed_order;
    if (order != NULL && tbox_style_parse_number(tbox_string_view_trim_ascii_space(order->value), &parsed_order) && parsed_order == (double)(int)parsed_order)
        style->order = (int)parsed_order;
}

/* `accent-color`/`caret-color`: inheritable, `auto` stored as alpha 0 (see
 * tbox_style.accent_color). An unparsable value keeps the inherited one. */
static tbox_css_rgba tbox_style_resolve_control_color(const tbox_css_computed_style *computed, const char *property, tbox_css_rgba inherited, tbox_css_rgba current_color) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(property));
    if (decl == NULL)
        return inherited;
    if (tbox_string_view_equal_ascii_ci(tbox_string_view_trim_ascii_space(decl->value), tbox_string_view_from_cstr("auto")))
        return (tbox_css_rgba){ 0, 0, 0, 0 };
    tbox_css_rgba parsed;
    return tbox_style_parse_edge_color(decl->value, current_color, &parsed) ? parsed : inherited;
}

/* `position` recognizes `static`/`relative`, case-insensitive.
 * `absolute`/`fixed`/`sticky` added, same case-insensitive
 * treatment -- see docs/dev/historico.md's v5 Style section (`sticky` is just
 * another enum value here; it is only treated as a synonym of `relative`
 * outside the Style layer). Any other value (absent, unparsable, or an
 * out-of-scope keyword) falls back to the initial value STATIC, same
 * posture as `display` since v0. */
static tbox_style_position tbox_style_resolve_position(const tbox_css_computed_style *computed) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("position"));
    if (decl != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(decl->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("relative"))) {
            return TBOX_STYLE_POSITION_RELATIVE;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("absolute"))) {
            return TBOX_STYLE_POSITION_ABSOLUTE;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("fixed"))) {
            return TBOX_STYLE_POSITION_FIXED;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("sticky"))) {
            return TBOX_STYLE_POSITION_STICKY;
        }
    }
    return TBOX_STYLE_POSITION_STATIC;
}

/* In horizontal LTR mode, logical sizes share the physical dimension's
 * cascade. Parse only the winning declaration. */
static tbox_style_length tbox_style_resolve_logical_size(const tbox_css_computed_style *computed, const char *physical, const char *logical, const tbox_style_units *units, bool limit, tbox_style_size_keyword *out_keyword) {
    tbox_style_length result                    = { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    const tbox_css_resolved_declaration *winner = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(physical));
    const tbox_css_resolved_declaration *alias  = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(logical));
    if (alias != NULL && (winner == NULL || tbox_css_cascade_priority_compare(alias, winner) > 0))
        winner = alias;
    if (out_keyword != NULL)
        *out_keyword = TBOX_STYLE_SIZE_KEYWORD_NONE;
    if (winner != NULL && out_keyword != NULL) {
        static const tbox_style_keyword keywords[] = {
            { "min-content",         TBOX_STYLE_SIZE_KEYWORD_MIN_CONTENT },
            { "max-content",         TBOX_STYLE_SIZE_KEYWORD_MAX_CONTENT },
            { "fit-content",         TBOX_STYLE_SIZE_KEYWORD_FIT_CONTENT },
            { "-webkit-fit-content", TBOX_STYLE_SIZE_KEYWORD_FIT_CONTENT },
            { "-moz-fit-content",    TBOX_STYLE_SIZE_KEYWORD_FIT_CONTENT },
        };
        int keyword;
        if (tbox_style_lookup(winner->value, keywords, sizeof(keywords) / sizeof(keywords[0]), &keyword)) {
            *out_keyword = (tbox_style_size_keyword)keyword;
            return result;
        }
    }
    if (winner != NULL) {
        tbox_style_length parsed;
        if (tbox_style_parse_spacing_length(winner->value, units, &parsed) && (!limit || (parsed.kind != TBOX_STYLE_LENGTH_AUTO && parsed.value >= 0.0)))
            result = parsed;
    }
    return result;
}

/* `<img width="100" height="100">`: real HTML lets these bare numeric
 * attributes (no unit, unlike CSS) set the SAME properties as `width`/
 * `height` in CSS, but as a low-priority "presentational hint" -- any CSS
 * declaration (author OR the UA stylesheet) still wins outright, which is
 * exactly what calling this ONLY when the CSS dimension resolver
 * already came back AUTO (no cascade declaration won) already guarantees,
 * with zero cascade/specificity machinery of its own. Applies to `<img>` and
 * `<input type="image">`, and is
 * deliberately narrow: the first place Style reads a plain HTML attribute
 * for anything beyond `style`/`class`/`id` (see tbox_style_resolve's own
 * `(void)node` comment below, still true for every OTHER property). Returns
 * AUTO (a no-op override) unless `node` is an image element with a
 * `name`-named attribute (e.g. `name == "width"`) whose value parses as a
 * bare number via tbox_style_parse_number (e.g. "100" -- not "100px", real
 * HTML doesn't allow a unit here). */
static bool tbox_style_html_image_node(const tbox_html_node *node) {
    if (node == NULL || node->type != TBOX_HTML_NODE_ELEMENT) return false;
    bool is_img                     = tbox_string_view_equal_ascii_ci(node->element.tag_name, tbox_string_view_from_cstr("img"));
    const tbox_html_attribute *type = tbox_html_node_get_attribute(node, tbox_string_view_from_cstr("type"));
    bool is_image_input             = tbox_string_view_equal_ascii_ci(node->element.tag_name, tbox_string_view_from_cstr("input")) && type != NULL && tbox_string_view_equal_ascii_ci(type->value, tbox_string_view_from_cstr("image"));
    return is_img || is_image_input;
}

static tbox_style_length tbox_style_resolve_img_dimension_attribute(const tbox_html_node *node, const char *name) {
    tbox_style_length result = { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    if (!tbox_style_html_image_node(node)) return result;

    const tbox_html_attribute *attr = tbox_html_node_get_attribute(node, tbox_string_view_from_cstr(name));
    if (attr == NULL) {
        return result;
    }

    double value;
    if (tbox_style_parse_number(tbox_string_view_trim_ascii_space(attr->value), &value)) {
        result.kind  = TBOX_STYLE_LENGTH_PX;
        result.value = value;
    }
    return result;
}

/* HTML nonzero dimensions on native cells. The numeric prefix is
 * decimal, may have a fraction, and is a percentage only when followed
 * immediately by '%'. Trailing legacy units/junk do not change its kind. */
static tbox_style_length tbox_style_cell_dimension_attribute(const tbox_html_node *node, const char *name) {
    tbox_style_length result = { .kind = TBOX_STYLE_LENGTH_AUTO };
    if (node == NULL || node->type != TBOX_HTML_NODE_ELEMENT ||
        (!tbox_style_is(node->element.tag_name, "td") && !tbox_style_is(node->element.tag_name, "th"))) return result;
    const tbox_html_attribute *attr = tbox_html_node_get_attribute(node, tbox_string_view_from_cstr(name));
    if (attr == NULL) return result;
    tbox_string_view raw = tbox_string_view_trim_ascii_space(attr->value);
    size_t end = 0;
    while (end < raw.size && raw.data[end] >= '0' && raw.data[end] <= '9') end++;
    if (end == 0) return result;
    size_t number_end = end;
    if (end < raw.size && raw.data[end] == '.') {
        end++;
        size_t fraction = end;
        while (end < raw.size && raw.data[end] >= '0' && raw.data[end] <= '9') end++;
        if (end > fraction) number_end = end;
    }
    double value;
    if (!tbox_style_parse_number(tbox_string_view_make(raw.data, number_end), &value) || value <= 0.0) return result;
    result.kind = end < raw.size && raw.data[end] == '%' ? TBOX_STYLE_LENGTH_PERCENT : TBOX_STYLE_LENGTH_PX;
    result.value = value;
    return result;
}

static bool tbox_style_transition_time(tbox_string_view token, double *seconds) {
    token = tbox_string_view_trim_ascii_space(token);
    double scale;
    if (token.size > 2 && tbox_style_is(tbox_string_view_make(token.data + token.size - 2, 2), "ms"))
        scale = 0.001, token.size -= 2;
    else if (token.size > 1 && tbox_style_is(tbox_string_view_make(token.data + token.size - 1, 1), "s"))
        scale = 1.0, token.size--;
    else
        return false;
    double value;
    if (!tbox_style_parse_number(token, &value))
        return false;
    *seconds = value * scale;
    return true;
}

#define TBOX_STYLE_ANIM_ALL (~0ull >> (64 - TBOX_STYLE_ANIM_COUNT))

bool tbox_style_parse_easing_function(tbox_string_view text, tbox_style_easing *out) {
    return out != NULL && tbox_style_parse_easing(text, out);
}

/* `transition`: the shorthand's comma-separated entries
 * (`<property> <duration> <easing> <delay>`, any order, the first time is
 * the duration), then the longhands, each a comma list paired by index
 * with transition-property and repeated when shorter (CSS Transitions 1
 * §2). An entry naming only properties tbox can't interpolate is kept
 * with an empty mask, so the lists stay aligned. */
static void tbox_style_resolve_transition(const tbox_css_computed_style *computed, tbox_style_animation_lists *out) {
    out->transition_count                   = 0;
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transition"));
    tbox_style_transition entries[TBOX_STYLE_MAX_TRANSITIONS];
    size_t count = 0;
    if (decl != NULL) {
        tbox_string_view parts[TBOX_STYLE_MAX_TRANSITIONS];
        size_t part_count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_TRANSITIONS);
        for (size_t i = 0; i < part_count; i++) {
            tbox_string_view tokens[8];
            size_t n                    = tbox_style_tokens(parts[i], tokens, 8);
            tbox_style_transition entry = { TBOX_STYLE_ANIM_ALL, 0.0, 0.0, tbox_style_easing_default() };
            bool named = false, valid = n > 0;
            unsigned times = 0;
            for (size_t t = 0; t < n && valid; t++) {
                double seconds;
                if (tbox_style_transition_time(tokens[t], &seconds)) {
                    if (times++ == 0)
                        entry.duration = seconds;
                    else
                        entry.delay = seconds;
                } else if (tbox_style_parse_easing(tokens[t], &entry.easing)) {
                } else if (!named) {
                    named            = true;
                    entry.properties = tbox_style_is(tokens[t], "none") ? 0 : tbox_style_animatable_mask(tokens[t]);
                } else
                    valid = false;
            }
            if (!valid || times > 2)
                continue;
            if (entry.duration < 0.0)
                entry.duration = 0.0;
            entries[count++] = entry;
        }
    }
    const tbox_css_resolved_declaration *property = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transition-property"));
    const tbox_css_resolved_declaration *duration = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transition-duration"));
    const tbox_css_resolved_declaration *delay    = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transition-delay"));
    const tbox_css_resolved_declaration *timing   = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transition-timing-function"));
    if (!tbox_style_border_longhand_wins(property, decl))
        property = NULL;
    if (!tbox_style_border_longhand_wins(duration, decl))
        duration = NULL;
    if (!tbox_style_border_longhand_wins(delay, decl))
        delay = NULL;
    if (!tbox_style_border_longhand_wins(timing, decl))
        timing = NULL;
    if (property != NULL) {
        tbox_string_view names[TBOX_STYLE_MAX_TRANSITIONS];
        size_t name_count = tbox_style_split_top_level(property->value, ',', names, TBOX_STYLE_MAX_TRANSITIONS);
        tbox_style_transition rebuilt[TBOX_STYLE_MAX_TRANSITIONS];
        for (size_t i = 0; i < name_count; i++) {
            tbox_style_transition base = { 0, 0.0, 0.0, tbox_style_easing_default() };
            if (count > 0)
                base = entries[i % count];
            tbox_string_view name = tbox_string_view_trim_ascii_space(names[i]);
            base.properties       = tbox_style_is(name, "none") ? 0 : tbox_style_animatable_mask(name);
            rebuilt[i]            = base;
        }
        // Copies only the name_count entries written above.
        // cppcheck-suppress uninitvar
        memcpy(entries, rebuilt, sizeof(rebuilt[0]) * name_count);
        count = name_count;
    } else if (count == 0 && (duration != NULL || delay != NULL || timing != NULL)) {
        entries[0] = (tbox_style_transition){ TBOX_STYLE_ANIM_ALL, 0.0, 0.0, tbox_style_easing_default() }; /* initial: all */
        count      = 1;
    }
    const tbox_css_resolved_declaration *lists[3] = { duration, delay, timing };
    for (int l = 0; l < 3; l++) {
        if (lists[l] == NULL)
            continue;
        tbox_string_view values[TBOX_STYLE_MAX_TRANSITIONS];
        size_t value_count = tbox_style_split_top_level(lists[l]->value, ',', values, TBOX_STYLE_MAX_TRANSITIONS);
        if (value_count == 0)
            continue;
        for (size_t i = 0; i < count; i++) {
            tbox_string_view value = values[i % value_count];
            double seconds;
            if (l == 0 && tbox_style_transition_time(value, &seconds))
                entries[i].duration = seconds > 0.0 ? seconds : 0.0;
            else if (l == 1 && tbox_style_transition_time(value, &seconds))
                entries[i].delay = seconds;
            else if (l == 2)
                tbox_style_parse_easing(value, &entries[i].easing);
        }
    }
    memcpy(out->transitions, entries, sizeof(entries[0]) * count);
    out->transition_count = count;
}

static tbox_style_animation tbox_style_animation_default(void) {
    tbox_style_animation animation;
    memset(&animation, 0, sizeof(animation));
    animation.easing     = tbox_style_easing_default();
    animation.iterations = 1.0;
    return animation;
}

static void tbox_style_animation_set_name(tbox_style_animation *animation, tbox_string_view name) {
    name = tbox_string_view_trim_ascii_space(name);
    if (name.size >= 2 && (name.data[0] == '"' || name.data[0] == '\'') && name.data[name.size - 1] == name.data[0])
        name = tbox_string_view_make(name.data + 1, name.size - 2);
    else if (tbox_style_is(name, "none"))
        name.size = 0;
    tbox_utf8_copy_truncated(animation->name, sizeof(animation->name), name);
}

static bool tbox_style_animation_iterations(tbox_string_view token, double *out) {
    token = tbox_string_view_trim_ascii_space(token);
    if (tbox_style_is(token, "infinite")) {
        *out = INFINITY;
        return true;
    }
    double value;
    if (!tbox_style_parse_number(token, &value) || value < 0.0)
        return false;
    *out = value;
    return true;
}

static bool tbox_style_animation_direction_of(tbox_string_view token, tbox_style_animation_direction *out) {
    token = tbox_string_view_trim_ascii_space(token);
    if (tbox_style_is(token, "normal"))
        *out = TBOX_STYLE_ANIMATION_NORMAL;
    else if (tbox_style_is(token, "reverse"))
        *out = TBOX_STYLE_ANIMATION_REVERSE;
    else if (tbox_style_is(token, "alternate"))
        *out = TBOX_STYLE_ANIMATION_ALTERNATE;
    else if (tbox_style_is(token, "alternate-reverse"))
        *out = TBOX_STYLE_ANIMATION_ALTERNATE_REVERSE;
    else
        return false;
    return true;
}

static bool tbox_style_animation_fill(tbox_string_view token, tbox_style_animation *animation) {
    token = tbox_string_view_trim_ascii_space(token);
    if (tbox_style_is(token, "forwards"))
        animation->fill_forwards = true, animation->fill_backwards = false;
    else if (tbox_style_is(token, "backwards"))
        animation->fill_forwards = false, animation->fill_backwards = true;
    else if (tbox_style_is(token, "both"))
        animation->fill_forwards = animation->fill_backwards = true;
    else if (tbox_style_is(token, "none"))
        animation->fill_forwards = animation->fill_backwards = false;
    else
        return false;
    return true;
}

/* `animation`: comma-separated `<time> <easing> <time> <count> <direction>
 * <fill> <play-state> <name>` entries (any order, the first time is the
 * duration, keywords before the name), then the longhands, paired by
 * index with animation-name and repeated when shorter. */
static void tbox_style_resolve_animation(const tbox_css_computed_style *computed, tbox_style_animation_lists *out) {
    out->animation_count                    = 0;
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("animation"));
    tbox_style_animation entries[TBOX_STYLE_MAX_ANIMATIONS];
    size_t count = 0;
    if (decl != NULL) {
        tbox_string_view parts[TBOX_STYLE_MAX_ANIMATIONS];
        size_t part_count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_ANIMATIONS);
        for (size_t i = 0; i < part_count; i++) {
            tbox_string_view tokens[10];
            size_t n                   = tbox_style_tokens(parts[i], tokens, 10);
            tbox_style_animation entry = tbox_style_animation_default();
            bool valid = n > 0, named = false, counted = false, directed = false, filled = false, stated = false;
            unsigned times = 0;
            for (size_t t = 0; t < n && valid; t++) {
                double seconds;
                if (tbox_style_transition_time(tokens[t], &seconds)) {
                    if (times++ == 0)
                        entry.duration = seconds;
                    else
                        entry.delay = seconds;
                } else if (tbox_style_parse_easing(tokens[t], &entry.easing)) {
                } else if (!counted && tbox_style_animation_iterations(tokens[t], &entry.iterations)) {
                    counted = true;
                } else if (!directed && tbox_style_animation_direction_of(tokens[t], &entry.direction)) {
                    directed = true;
                } else if (!filled && !tbox_style_is(tokens[t], "none") && tbox_style_animation_fill(tokens[t], &entry)) {
                    filled = true;
                } else if (!stated && (tbox_style_is(tokens[t], "running") || tbox_style_is(tokens[t], "paused"))) {
                    stated = true, entry.paused = tbox_style_is(tokens[t], "paused");
                } else if (!named) {
                    named = true;
                    tbox_style_animation_set_name(&entry, tokens[t]);
                } else
                    valid = false;
            }
            if (!valid || times > 2)
                continue;
            if (entry.duration < 0.0)
                entry.duration = 0.0;
            entries[count++] = entry;
        }
    }
    static const char *const longhands[7] = { "animation-name", "animation-duration", "animation-delay", "animation-timing-function", "animation-iteration-count", "animation-direction", "animation-fill-mode" };
    const tbox_css_resolved_declaration *lists[8];
    for (int l = 0; l < 7; l++)
        lists[l] = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(longhands[l]));
    lists[7] = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("animation-play-state"));
    for (int l = 0; l < 8; l++)
        if (!tbox_style_border_longhand_wins(lists[l], decl))
            lists[l] = NULL;
    if (lists[0] != NULL) {
        tbox_string_view names[TBOX_STYLE_MAX_ANIMATIONS];
        size_t name_count = tbox_style_split_top_level(lists[0]->value, ',', names, TBOX_STYLE_MAX_ANIMATIONS);
        tbox_style_animation rebuilt[TBOX_STYLE_MAX_ANIMATIONS];
        for (size_t i = 0; i < name_count; i++) {
            rebuilt[i] = count > 0 ? entries[i % count] : tbox_style_animation_default();
            tbox_style_animation_set_name(&rebuilt[i], names[i]);
        }
        // Copies only the name_count entries written above.
        // cppcheck-suppress uninitvar
        memcpy(entries, rebuilt, sizeof(rebuilt[0]) * name_count);
        count = name_count;
    }
    for (int l = 1; l < 8 && count > 0; l++) {
        if (lists[l] == NULL)
            continue;
        tbox_string_view values[TBOX_STYLE_MAX_ANIMATIONS];
        size_t value_count = tbox_style_split_top_level(lists[l]->value, ',', values, TBOX_STYLE_MAX_ANIMATIONS);
        if (value_count == 0)
            continue;
        for (size_t i = 0; i < count; i++) {
            tbox_string_view value = tbox_string_view_trim_ascii_space(values[i % value_count]);
            double seconds;
            tbox_style_animation *entry = &entries[i];
            if (l == 1 && tbox_style_transition_time(value, &seconds))
                entry->duration = seconds > 0.0 ? seconds : 0.0;
            else if (l == 2 && tbox_style_transition_time(value, &seconds))
                entry->delay = seconds;
            else if (l == 3)
                tbox_style_parse_easing(value, &entry->easing);
            else if (l == 4)
                tbox_style_animation_iterations(value, &entry->iterations);
            else if (l == 5)
                tbox_style_animation_direction_of(value, &entry->direction);
            else if (l == 6)
                tbox_style_animation_fill(value, entry);
            else if (l == 7 && (tbox_style_is(value, "running") || tbox_style_is(value, "paused")))
                entry->paused = tbox_style_is(value, "paused");
        }
    }
    size_t kept = 0;
    for (size_t i = 0; i < count; i++)
        if (entries[i].name[0] != '\0')
            out->animations[kept++] = entries[i];
    out->animation_count = kept;
}

/* text-emphasis-style: none | [filled | open] || <shape> | <string>; a
 * lone filled/open means a dot. */
static bool tbox_style_parse_emphasis_style(tbox_string_view raw, tbox_style *style) {
    raw = tbox_string_view_trim_ascii_space(raw);
    if (tbox_style_is(raw, "none")) {
        style->text_emphasis_mark = TBOX_STYLE_EMPHASIS_NONE;
        return true;
    }
    if (raw.size >= 2 && (raw.data[0] == '"' || raw.data[0] == '\'') && raw.data[raw.size - 1] == raw.data[0]) {
        size_t length             = tbox_utf8_copy_truncated(style->text_emphasis_string, sizeof(style->text_emphasis_string), tbox_string_view_make(raw.data + 1, raw.size - 2));
        style->text_emphasis_mark = length > 0 ? TBOX_STYLE_EMPHASIS_STRING : TBOX_STYLE_EMPHASIS_NONE;
        style->text_emphasis_open = false;
        return true;
    }
    static const struct {
        const char *name;
        tbox_style_emphasis_mark mark;
    } shapes[] = {
        { "dot",           TBOX_STYLE_EMPHASIS_DOT           },
        { "circle",        TBOX_STYLE_EMPHASIS_CIRCLE        },
        { "double-circle", TBOX_STYLE_EMPHASIS_DOUBLE_CIRCLE },
        { "triangle",      TBOX_STYLE_EMPHASIS_TRIANGLE      },
        { "sesame",        TBOX_STYLE_EMPHASIS_SESAME        },
    };
    tbox_string_view tokens[3];
    size_t n = tbox_style_tokens(raw, tokens, 3);
    if (n == 0 || n > 2)
        return false;
    int fill                      = -1;
    tbox_style_emphasis_mark mark = TBOX_STYLE_EMPHASIS_NONE;
    for (size_t t = 0; t < n; t++) {
        bool matched = false;
        if (fill < 0 && (tbox_style_is(tokens[t], "filled") || tbox_style_is(tokens[t], "open"))) {
            fill    = tbox_style_is(tokens[t], "open") ? 1 : 0;
            matched = true;
        }
        for (size_t k = 0; !matched && mark == TBOX_STYLE_EMPHASIS_NONE && k < sizeof(shapes) / sizeof(shapes[0]); k++)
            if (tbox_style_is(tokens[t], shapes[k].name))
                mark = shapes[k].mark, matched = true;
        if (!matched)
            return false;
    }
    style->text_emphasis_mark = mark != TBOX_STYLE_EMPHASIS_NONE ? mark : TBOX_STYLE_EMPHASIS_DOT;
    style->text_emphasis_open = fill == 1;
    return true;
}

/* text-emphasis (style + color, either order), its longhands and
 * text-emphasis-position; all inherited. */
static void tbox_style_resolve_text_emphasis(const tbox_css_computed_style *computed, const tbox_style *parent_style, tbox_style *style) {
    if (parent_style != NULL) {
        style->text_emphasis_mark  = parent_style->text_emphasis_mark;
        style->text_emphasis_open  = parent_style->text_emphasis_open;
        style->text_emphasis_color = parent_style->text_emphasis_color;
        style->text_emphasis_under = parent_style->text_emphasis_under;
        memcpy(style->text_emphasis_string, parent_style->text_emphasis_string, sizeof(style->text_emphasis_string));
    } else {
        style->text_emphasis_mark      = TBOX_STYLE_EMPHASIS_NONE;
        style->text_emphasis_open      = false;
        style->text_emphasis_color     = (tbox_css_rgba){ 0, 0, 0, 0 };
        style->text_emphasis_under     = false;
        style->text_emphasis_string[0] = '\0';
    }
    const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-emphasis"));
    if (shorthand != NULL) {
        tbox_string_view tokens[3];
        size_t n                   = tbox_style_tokens(shorthand->value, tokens, 3);
        tbox_style parsed          = *style;
        parsed.text_emphasis_mark  = TBOX_STYLE_EMPHASIS_NONE;
        parsed.text_emphasis_color = (tbox_css_rgba){ 0, 0, 0, 0 };
        bool valid                 = n > 0;
        /* the color is whichever token parses as one; the rest is the style */
        size_t style_start = 0, style_count = n;
        tbox_css_rgba color;
        if (n > 1 && tbox_style_parse_edge_color(tokens[n - 1], style->color, &color))
            parsed.text_emphasis_color = color, style_count = n - 1;
        else if (n > 1 && tbox_style_parse_edge_color(tokens[0], style->color, &color))
            parsed.text_emphasis_color = color, style_start = 1, style_count = n - 1;
        else if (n == 1 && tbox_style_parse_edge_color(tokens[0], style->color, &color) && !tbox_style_is(tokens[0], "none"))
            parsed.text_emphasis_color = color, style_count = 0;
        if (valid && style_count > 0) {
            tbox_string_view text = tbox_string_view_make(tokens[style_start].data, (size_t)(tokens[style_start + style_count - 1].data + tokens[style_start + style_count - 1].size - tokens[style_start].data));
            valid                 = tbox_style_parse_emphasis_style(text, &parsed);
        }
        if (valid) {
            style->text_emphasis_mark  = parsed.text_emphasis_mark;
            style->text_emphasis_open  = parsed.text_emphasis_open;
            style->text_emphasis_color = parsed.text_emphasis_color;
            memcpy(style->text_emphasis_string, parsed.text_emphasis_string, sizeof(style->text_emphasis_string));
        }
    }
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-emphasis-style"));
    if (tbox_style_border_longhand_wins(decl, shorthand)) {
        tbox_style parsed = *style;
        if (tbox_style_parse_emphasis_style(decl->value, &parsed)) {
            style->text_emphasis_mark = parsed.text_emphasis_mark;
            style->text_emphasis_open = parsed.text_emphasis_open;
            memcpy(style->text_emphasis_string, parsed.text_emphasis_string, sizeof(style->text_emphasis_string));
        }
    }
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-emphasis-color"));
    tbox_css_rgba color;
    if (tbox_style_border_longhand_wins(decl, shorthand) && tbox_style_parse_edge_color(decl->value, style->color, &color))
        style->text_emphasis_color = tbox_style_is(decl->value, "currentcolor") ? (tbox_css_rgba){ 0, 0, 0, 0 } : color;
    /* over | under, with an optional (ignored) right | left */
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-emphasis-position"));
    if (decl != NULL) {
        tbox_string_view tokens[3];
        size_t n = tbox_style_tokens(decl->value, tokens, 3);
        for (size_t t = 0; t < n && n <= 2; t++) {
            if (tbox_style_is(tokens[t], "over"))
                style->text_emphasis_under = false;
            else if (tbox_style_is(tokens[t], "under"))
                style->text_emphasis_under = true;
        }
    }
}

/* ---- background ---- */

static bool tbox_style_parse_background_size(const tbox_string_view *tokens, size_t count, const tbox_style_units *units, tbox_style_background_size_kind *kind, tbox_style_length size[2]) {
    if (count == 1 && tbox_style_is(tokens[0], "cover")) {
        *kind = TBOX_STYLE_BACKGROUND_SIZE_COVER;
        return true;
    }
    if (count == 1 && tbox_style_is(tokens[0], "contain")) {
        *kind = TBOX_STYLE_BACKGROUND_SIZE_CONTAIN;
        return true;
    }
    if (count < 1 || count > 2)
        return false;
    tbox_style_length parsed[2] = {
        { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 },
        { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 }
    };
    for (size_t i = 0; i < count; i++)
        if (!tbox_style_parse_spacing_length(tokens[i], units, &parsed[i]) || parsed[i].value < 0.0)
            return false;
    *kind   = TBOX_STYLE_BACKGROUND_SIZE_EXPLICIT;
    size[0] = parsed[0];
    size[1] = parsed[1];
    return true;
}

/* One or two repeat keywords, including the spacing and resizing modes. */
static bool tbox_style_parse_background_repeat(const tbox_string_view *tokens, size_t count, bool *x, bool *y, tbox_style_background_repeat *mode_x, tbox_style_background_repeat *mode_y) {
    if (count == 1 && tbox_style_is(tokens[0], "repeat-x")) {
        *x = true, *y = false;
        *mode_x = TBOX_STYLE_BACKGROUND_REPEAT_REPEAT;
        *mode_y = TBOX_STYLE_BACKGROUND_REPEAT_NO_REPEAT;
        return true;
    }
    if (count == 1 && tbox_style_is(tokens[0], "repeat-y")) {
        *x = false, *y = true;
        *mode_x = TBOX_STYLE_BACKGROUND_REPEAT_NO_REPEAT;
        *mode_y = TBOX_STYLE_BACKGROUND_REPEAT_REPEAT;
        return true;
    }
    if (count < 1 || count > 2)
        return false;
    tbox_style_background_repeat values[2];
    for (size_t i = 0; i < count; i++) {
        if (tbox_style_is(tokens[i], "repeat"))
            values[i] = TBOX_STYLE_BACKGROUND_REPEAT_REPEAT;
        else if (tbox_style_is(tokens[i], "space"))
            values[i] = TBOX_STYLE_BACKGROUND_REPEAT_SPACE;
        else if (tbox_style_is(tokens[i], "round"))
            values[i] = TBOX_STYLE_BACKGROUND_REPEAT_ROUND;
        else if (tbox_style_is(tokens[i], "no-repeat"))
            values[i] = TBOX_STYLE_BACKGROUND_REPEAT_NO_REPEAT;
        else
            return false;
    }
    *mode_x = values[0];
    *mode_y = values[count - 1];
    *x      = *mode_x != TBOX_STYLE_BACKGROUND_REPEAT_NO_REPEAT;
    *y      = *mode_y != TBOX_STYLE_BACKGROUND_REPEAT_NO_REPEAT;
    return true;
}

static bool tbox_style_is_position_token(tbox_string_view token, const tbox_style_units *units) {
    tbox_style_length length;
    return tbox_style_is(token, "left") || tbox_style_is(token, "right") || tbox_style_is(token, "top") || tbox_style_is(token, "bottom") || tbox_style_is(token, "center") || (tbox_style_parse_spacing_length(token, units, &length) && length.kind != TBOX_STYLE_LENGTH_AUTO);
}

static bool tbox_style_is_repeat_token(tbox_string_view token) {
    return tbox_style_is(token, "repeat") || tbox_style_is(token, "no-repeat") || tbox_style_is(token, "repeat-x") || tbox_style_is(token, "repeat-y") || tbox_style_is(token, "space") || tbox_style_is(token, "round");
}

/* An image layer value: none, url() or a gradient. */
static bool tbox_style_parse_background_image(tbox_string_view token, const tbox_style_units *units, tbox_css_rgba current_color, char image[256], tbox_style_gradient *gradient) {
    if (tbox_style_is(token, "none")) {
        image[0]       = '\0';
        gradient->kind = TBOX_STYLE_GRADIENT_NONE;
        return true;
    }
    char url[256];
    if (tbox_style_parse_url(token, url, sizeof(url))) {
        memcpy(image, url, sizeof(url));
        gradient->kind = TBOX_STYLE_GRADIENT_NONE;
        return true;
    }
    tbox_style_gradient parsed;
    if (tbox_style_parse_gradient(token, units, current_color, &parsed)) {
        image[0]  = '\0';
        *gradient = parsed;
        return true;
    }
    return false;
}

/* Everything the `background` shorthand and its longhands set, resolved
 * with ordinary cascade precedence between them. Each comma-separated
 * layer keeps its own image, size, position and repeat (the color only in
 * the last one, where CSS allows it); longhand lists repeat to cover the
 * image layers. */
/* Initial values, as constants: the out-of-line groups' "nothing
 * declared" value (tbox_style_group_get) comes from them too. The gradient
 * part matches tbox_style_init_gradient. */
#define TBOX_STYLE_LAYER_INITIAL(size_kind_value)                                                                                      \
    {                                                                                                                                  \
        .gradient = { .angle = 180.0, .center = { { TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 }, { TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 } } }, \
        .size_kind = (size_kind_value), .size = { { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 }, { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 } }, \
        .position = { { TBOX_STYLE_LENGTH_PERCENT, 0.0, 0.0, 0, 0.0, 0.0 }, { TBOX_STYLE_LENGTH_PERCENT, 0.0, 0.0, 0, 0.0, 0.0 } },  \
        .repeat_x = true, .repeat_y = true, .repeat_mode_x = TBOX_STYLE_BACKGROUND_REPEAT_REPEAT,                                     \
        .repeat_mode_y = TBOX_STYLE_BACKGROUND_REPEAT_REPEAT,                                                                         \
    }
#define TBOX_STYLE_MASK_LAYER_INITIAL                                                                                                    \
    { .source = TBOX_STYLE_LAYER_INITIAL(TBOX_STYLE_BACKGROUND_SIZE_EXPLICIT), .origin = TBOX_STYLE_BACKGROUND_ORIGIN_BORDER_BOX, \
      .clip = TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX }

static const tbox_style_background_layer tbox_style_layer_initial = TBOX_STYLE_LAYER_INITIAL(0);
static const tbox_style_mask_layer tbox_style_mask_layer_initial = TBOX_STYLE_MASK_LAYER_INITIAL;
static const tbox_style_masks tbox_style_masks_initial = {
    .count  = 1,
    .layers = { TBOX_STYLE_MASK_LAYER_INITIAL, TBOX_STYLE_MASK_LAYER_INITIAL, TBOX_STYLE_MASK_LAYER_INITIAL, TBOX_STYLE_MASK_LAYER_INITIAL },
};

static const tbox_style_clip_path tbox_style_clip_path_initial = {
    .center = { { TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 }, { TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 } },
};
static const tbox_style_shape_outside tbox_style_shape_outside_initial = { 0 };
static const tbox_style_background_layers tbox_style_background_layers_initial = { 0 };
static const tbox_style_offset_path tbox_style_offset_path_initial = { 0 };
static const tbox_style_filter_list tbox_style_filters_initial = { 0 };
static const tbox_style_grid_templates tbox_style_grid_templates_initial = { 0 };
static const tbox_style_reflection tbox_style_box_reflect_initial = { 0 };

const tbox_style_masks *tbox_style_masks_of(const tbox_style *style) {
    return style->masks != NULL ? style->masks : &tbox_style_masks_initial;
}

const tbox_style_background_layers *tbox_style_background_layers_of(const tbox_style *style) {
    return style->background_layers != NULL ? style->background_layers : &tbox_style_background_layers_initial;
}

const tbox_style_clip_path *tbox_style_clip_path_of(const tbox_style *style) {
    return style->clip_path != NULL ? style->clip_path : &tbox_style_clip_path_initial;
}

const tbox_style_grid_templates *tbox_style_grid_templates_of(const tbox_style *style) {
    return style->grid_templates != NULL ? style->grid_templates : &tbox_style_grid_templates_initial;
}

const tbox_style_border_image *tbox_style_border_image_of(const tbox_style *style) {
    return style->border_image != NULL ? style->border_image : &tbox_style_border_image_initial;
}

const tbox_style_reflection *tbox_style_box_reflect_of(const tbox_style *style) {
    return style->box_reflect != NULL ? style->box_reflect : &tbox_style_box_reflect_initial;
}

const tbox_style_filter_list *tbox_style_filters_of(const tbox_style *style) {
    return style->filters != NULL ? style->filters : &tbox_style_filters_initial;
}

const tbox_style_filter_list *tbox_style_backdrop_filters_of(const tbox_style *style) {
    return style->backdrop_filters != NULL ? style->backdrop_filters : &tbox_style_filters_initial;
}

const tbox_style_shape_outside *tbox_style_shape_outside_of(const tbox_style *style) {
    return style->shape_outside != NULL ? style->shape_outside : &tbox_style_shape_outside_initial;
}

const tbox_style_offset_path *tbox_style_offset_path_of(const tbox_style *style) {
    return style->offset_path != NULL ? style->offset_path : &tbox_style_offset_path_initial;
}

static const tbox_style_animation_lists tbox_style_animation_lists_initial = { 0 };

const tbox_style_animation_lists *tbox_style_animation_lists_of(const tbox_style *style) {
    return style->animation_lists != NULL ? style->animation_lists : &tbox_style_animation_lists_initial;
}

static const tbox_style_markers tbox_style_markers_initial = { 0 };
static const tbox_style_background_source tbox_style_background_source_initial = { 0 };
static const tbox_style_font_settings tbox_style_font_settings_initial = { 0 };
#define TBOX_STYLE_ZERO_PX { .kind = TBOX_STYLE_LENGTH_PX }
static const tbox_style_scroll_spacing tbox_style_scroll_spacing_initial = {
    { TBOX_STYLE_ZERO_PX, TBOX_STYLE_ZERO_PX, TBOX_STYLE_ZERO_PX, TBOX_STYLE_ZERO_PX },
    { TBOX_STYLE_ZERO_PX, TBOX_STYLE_ZERO_PX, TBOX_STYLE_ZERO_PX, TBOX_STYLE_ZERO_PX },
};
#undef TBOX_STYLE_ZERO_PX

const tbox_style_scroll_spacing *tbox_style_scroll_spacing_of(const tbox_style *style) {
    return style != NULL && style->scroll_spacing != NULL ? style->scroll_spacing : &tbox_style_scroll_spacing_initial;
}

static const tbox_style_grid_placement tbox_style_grid_placement_initial = { 0 };

const tbox_style_grid_placement *tbox_style_grid_placement_of(const tbox_style *style) {
    return style->grid_placement != NULL ? style->grid_placement : &tbox_style_grid_placement_initial;
}

/* Field by field: a length's padding bytes are unspecified. */
static bool tbox_style_length_same(tbox_style_length a, tbox_style_length b) {
    return a.kind == b.kind && a.value == b.value && a.px_offset == b.px_offset && a.bounds == b.bounds && a.clamp_min == b.clamp_min && a.clamp_max == b.clamp_max;
}

const tbox_style_font_settings *tbox_style_font_settings_of(const tbox_style *style) {
    return style != NULL && style->font_settings != NULL ? style->font_settings : &tbox_style_font_settings_initial;
}

static const tbox_style_transforms tbox_style_transforms_initial = { .offset_position = { .mode = 2 }, .offset_anchor = { .mode = 1 } };

const tbox_style_transforms *tbox_style_transforms_of(const tbox_style *style) {
    return style->transforms != NULL ? style->transforms : &tbox_style_transforms_initial;
}

const tbox_style_background_source *tbox_style_background_source_of(const tbox_style *style) {
    return style->background_source != NULL ? style->background_source : &tbox_style_background_source_initial;
}

const tbox_style_markers *tbox_style_markers_of(const tbox_style *style) {
    return style != NULL && style->markers != NULL ? style->markers : &tbox_style_markers_initial;
}

const void *tbox_style_group_get(const tbox_style *style, tbox_style_group group) {
    switch (group) {
    case TBOX_STYLE_GROUP_SVG:
        return tbox_style_svg_paint_of(style);
    case TBOX_STYLE_GROUP_MASKS:
        return tbox_style_masks_of(style);
    case TBOX_STYLE_GROUP_GRID:
        return tbox_style_grid_templates_of(style);
    case TBOX_STYLE_GROUP_BORDER_IMAGE:
        return tbox_style_border_image_of(style);
    case TBOX_STYLE_GROUP_ANIMATION:
        return tbox_style_animation_lists_of(style);
    case TBOX_STYLE_GROUP_MARKERS:
        return tbox_style_markers_of(style);
    case TBOX_STYLE_GROUP_BACKGROUND:
        return tbox_style_background_source_of(style);
    case TBOX_STYLE_GROUP_TRANSFORMS:
        return tbox_style_transforms_of(style);
    case TBOX_STYLE_GROUP_FONT:
        return tbox_style_font_settings_of(style);
    case TBOX_STYLE_GROUP_SCROLL:
        return tbox_style_scroll_spacing_of(style);
    case TBOX_STYLE_GROUP_GRID_PLACEMENT:
        return tbox_style_grid_placement_of(style);
    case TBOX_STYLE_GROUP_INLINE:
    case TBOX_STYLE_GROUP_COUNT:
        break;
    }
    return style;
}

void *tbox_style_group_copy(tbox_arena *arena, const void *current, size_t size) {
    void *copy = arena != NULL ? tbox_arena_alloc(arena, size) : NULL;
    if (copy != NULL)
        memcpy(copy, current, size);
    return copy;
}

void *tbox_style_group_edit(tbox_style *style, tbox_style_group group, tbox_arena *arena) {
    switch (group) {
    case TBOX_STYLE_GROUP_SVG: {
        tbox_style_svg_paint *copy = tbox_style_group_copy(arena, tbox_style_svg_paint_of(style), sizeof(*copy));
        if (copy != NULL) style->svg_paint = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_MASKS: {
        tbox_style_masks *copy = tbox_style_group_copy(arena, tbox_style_masks_of(style), sizeof(*copy));
        if (copy != NULL)
            style->masks = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_GRID: {
        tbox_style_grid_templates *copy = tbox_style_group_copy(arena, tbox_style_grid_templates_of(style), sizeof(*copy));
        if (copy != NULL)
            style->grid_templates = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_BORDER_IMAGE: {
        tbox_style_border_image *copy = tbox_style_group_copy(arena, tbox_style_border_image_of(style), sizeof(*copy));
        if (copy != NULL)
            style->border_image = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_ANIMATION: {
        tbox_style_animation_lists *copy = tbox_style_group_copy(arena, tbox_style_animation_lists_of(style), sizeof(*copy));
        if (copy != NULL)
            style->animation_lists = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_MARKERS: {
        tbox_style_markers *copy = tbox_style_group_copy(arena, tbox_style_markers_of(style), sizeof(*copy));
        if (copy != NULL)
            style->markers = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_BACKGROUND: {
        tbox_style_background_source *copy = tbox_style_group_copy(arena, tbox_style_background_source_of(style), sizeof(*copy));
        if (copy != NULL)
            style->background_source = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_TRANSFORMS: {
        tbox_style_transforms *copy = tbox_style_group_copy(arena, tbox_style_transforms_of(style), sizeof(*copy));
        if (copy != NULL)
            style->transforms = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_FONT: {
        tbox_style_font_settings *copy = tbox_style_group_copy(arena, tbox_style_font_settings_of(style), sizeof(*copy));
        if (copy != NULL)
            style->font_settings = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_SCROLL: {
        tbox_style_scroll_spacing *copy = tbox_style_group_copy(arena, tbox_style_scroll_spacing_of(style), sizeof(*copy));
        if (copy != NULL)
            style->scroll_spacing = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_GRID_PLACEMENT: {
        tbox_style_grid_placement *copy = tbox_style_group_copy(arena, tbox_style_grid_placement_of(style), sizeof(*copy));
        if (copy != NULL)
            style->grid_placement = copy;
        return copy;
    }
    case TBOX_STYLE_GROUP_INLINE:
    case TBOX_STYLE_GROUP_COUNT:
        break;
    }
    return NULL;
}

void tbox_style_group_set(tbox_style *style, tbox_style_group group, tbox_arena *arena, size_t offset, const void *value, size_t size) {
    if (memcmp((const char *)tbox_style_group_get(style, group) + offset, value, size) == 0)
        return;
    char *copy = tbox_style_group_edit(style, group, arena);
    if (copy != NULL)
        memcpy(copy + offset, value, size);
}

static void tbox_style_init_layer(tbox_style_background_layer *layer) {
    *layer = tbox_style_layer_initial;
}

/* A <blend-mode> keyword; false (leaving `out` alone) for anything else. */
static bool tbox_style_parse_blend_mode(tbox_string_view raw, tbox_style_blend_mode *out) {
    static const char *const modes[] = { "normal", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn", "hard-light", "soft-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity" };
    raw                              = tbox_string_view_trim_ascii_space(raw);
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); m++)
        if (tbox_style_is(raw, modes[m])) {
            *out = (tbox_style_blend_mode)m;
            return true;
        }
    return false;
}

/* Aliases share ordinary cascade precedence, including !important. */
static const tbox_css_resolved_declaration *tbox_style_composition_decl(const tbox_css_computed_style *computed, const char *name) {
    const tbox_css_resolved_declaration *plain = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(name));
    char prefixed[64];
    snprintf(prefixed, sizeof(prefixed), "-webkit-%s", name);
    const tbox_css_resolved_declaration *webkit = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(prefixed));
    return tbox_style_border_longhand_wins(webkit, plain) ? webkit : plain;
}

static void tbox_style_init_mask_layer(tbox_style_mask_layer *layer) {
    *layer = tbox_style_mask_layer_initial;
}

static bool tbox_style_mask_operator(tbox_string_view value, bool legacy, tbox_style_mask_composite *out) {
    static const char *const standard[] = { "add", "subtract", "intersect", "exclude" };
    static const char *const webkit[] = { "source-over", "source-out", "source-in", "xor" };
    for (size_t i = 0; i < 4; i++) {
        if (tbox_style_is(value, legacy ? webkit[i] : standard[i])) {
            *out = (tbox_style_mask_composite)i;
            return true;
        }
    }
    return false;
}

static bool tbox_style_mask_box(tbox_string_view value, tbox_style_background_origin *origin, tbox_style_background_clip *clip) {
    if (tbox_style_is(value, "border-box")) {
        *origin = TBOX_STYLE_BACKGROUND_ORIGIN_BORDER_BOX;
        *clip = TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX;
    } else if (tbox_style_is(value, "padding-box")) {
        *origin = TBOX_STYLE_BACKGROUND_ORIGIN_PADDING_BOX;
        *clip = TBOX_STYLE_BACKGROUND_CLIP_PADDING_BOX;
    } else if (tbox_style_is(value, "content-box")) {
        *origin = TBOX_STYLE_BACKGROUND_ORIGIN_CONTENT_BOX;
        *clip = TBOX_STYLE_BACKGROUND_CLIP_CONTENT_BOX;
    } else return false;
    return true;
}

static bool tbox_style_parse_mask_layer(tbox_string_view value, const tbox_style_units *units, tbox_css_rgba color, tbox_style_mask_layer *out) {
    tbox_style_init_mask_layer(out);
    tbox_string_view tokens[24];
    size_t count = tbox_style_tokens(value, tokens, 24), boxes = 0;
    bool image = false, position = false, repeat = false, mode = false, composite = false;
    if (count == 0 || count >= 24) return false;
    for (size_t i = 0; i < count;) {
        tbox_style_background_origin origin;
        tbox_style_background_clip clip;
        if (!position && tbox_style_is_position_token(tokens[i], units)) {
            size_t begin = i++;
            while (i < count && i - begin < 4 && tbox_style_is_position_token(tokens[i], units)) i++;
            if (!tbox_style_parse_position(tokens + begin, i - begin, units, out->source.position)) return false;
            position = true;
            if (i < count && tbox_style_is(tokens[i], "/")) {
                begin = ++i;
                while (i < count && i - begin < 2 && (tbox_style_is(tokens[i], "auto") || tbox_style_is(tokens[i], "cover") || tbox_style_is(tokens[i], "contain") || tbox_style_is_position_token(tokens[i], units))) i++;
                if (!tbox_style_parse_background_size(tokens + begin, i - begin, units, &out->source.size_kind, out->source.size)) return false;
            }
        } else if (!repeat && tbox_style_is_repeat_token(tokens[i])) {
            size_t begin = i++;
            if (i < count && tbox_style_is_repeat_token(tokens[i])) i++;
            if (!tbox_style_parse_background_repeat(tokens + begin, i - begin, &out->source.repeat_x, &out->source.repeat_y, &out->source.repeat_mode_x, &out->source.repeat_mode_y)) return false;
            repeat = true;
        } else if (!mode && (tbox_style_is(tokens[i], "alpha") || tbox_style_is(tokens[i], "luminance") || tbox_style_is(tokens[i], "match-source"))) {
            out->luminance = tbox_style_is(tokens[i++], "luminance");
            mode = true;
        } else if (!composite && tbox_style_mask_operator(tokens[i], false, &out->composite)) {
            composite = true;
            i++;
        } else if (boxes < (out->no_clip ? 1u : 2u) && tbox_style_mask_box(tokens[i], &origin, &clip)) {
            if (boxes++ == 0) out->origin = origin;
            if (!out->no_clip) out->clip = clip;
            i++;
        } else if (boxes < 2 && !out->no_clip && tbox_style_is(tokens[i], "no-clip")) {
            out->no_clip = true;
            i++;
        } else if (!image && tbox_style_parse_background_image(tokens[i], units, color, out->source.image, &out->source.gradient)) {
            image = true;
            i++;
        } else return false;
    }
    return true;
}

/* Lists repeat independently to the number of mask-image layers. */
static bool tbox_style_mask_longhand(tbox_string_view name, tbox_string_view value, const tbox_style_units *units, tbox_css_rgba color, tbox_style_mask_layer *layer, bool legacy) {
    tbox_string_view tokens[5];
    size_t n = tbox_style_tokens(value, tokens, 5);
    if (tbox_style_is(name, "mask-image")) return tbox_style_parse_background_image(value, units, color, layer->source.image, &layer->source.gradient);
    if (tbox_style_is(name, "mask-size")) return tbox_style_parse_background_size(tokens, n, units, &layer->source.size_kind, layer->source.size);
    if (tbox_style_is(name, "mask-position")) return tbox_style_parse_position(tokens, n, units, layer->source.position);
    if (tbox_style_is(name, "mask-repeat")) return tbox_style_parse_background_repeat(tokens, n, &layer->source.repeat_x, &layer->source.repeat_y, &layer->source.repeat_mode_x, &layer->source.repeat_mode_y);
    if (tbox_style_is(name, "mask-composite")) return tbox_style_mask_operator(value, legacy, &layer->composite);
    if (tbox_style_is(name, "mask-mode")) {
        if (!tbox_style_is(value, "alpha") && !tbox_style_is(value, "luminance") && !tbox_style_is(value, "match-source")) return false;
        layer->luminance = tbox_style_is(value, "luminance");
        return true;
    }
    tbox_style_background_origin origin;
    tbox_style_background_clip clip;
    if (tbox_style_is(name, "mask-clip") && tbox_style_is(value, "no-clip")) {
        layer->no_clip = true;
        return true;
    }
    if (!tbox_style_mask_box(value, &origin, &clip)) return false;
    if (tbox_style_is(name, "mask-origin")) layer->origin = origin;
    else layer->clip = clip, layer->no_clip = false;
    return true;
}

static bool tbox_style_parse_reflection(tbox_string_view value, const tbox_style_units *units, tbox_css_rgba color, tbox_style_reflection *out) {
    *out = (tbox_style_reflection){ 0 };
    out->offset.kind = TBOX_STYLE_LENGTH_PX;
    if (tbox_style_is(value, "none")) return true;
    tbox_string_view tokens[4];
    size_t count = tbox_style_tokens(value, tokens, 4);
    if (count == 0 || count > 3) return false;
    static const char *const directions[] = { "above", "below", "left", "right" };
    for (size_t i = 0; i < 4; i++)
        if (tbox_style_is(tokens[0], directions[i])) out->direction = (tbox_style_reflect_direction)(i + 1);
    if (out->direction == TBOX_STYLE_REFLECT_NONE) return false;
    size_t i = 1;
    tbox_style_length offset;
    if (i < count && tbox_style_parse_spacing_length(tokens[i], units, &offset) && offset.kind != TBOX_STYLE_LENGTH_AUTO) {
        out->offset = offset;
        i++;
    }
    if (i < count) {
        if (!tbox_style_parse_background_image(tokens[i++], units, color, out->image, &out->gradient)) return false;
    }
    return i == count;
}

/* The properties the declaration validators know, sorted for a binary
 * search: composition (masks, box-reflect, box-decoration-break), SVG
 * paint, paint (paint-order, markers, mask-type), motion path, OpenType
 * and inline (initial-letter, hanging-punctuation). -webkit- names are
 * matched by prefix. */
static const char *const tbox_style_checked_properties[] = {
    "accent-color", "all", "background-color", "block-size",
    "border-block-color", "border-block-end-color", "border-block-start-color", "border-bottom-color",
    "border-color", "border-inline-color", "border-inline-end-color", "border-inline-start-color",
    "border-left-color", "border-right-color", "border-top-color", "bottom",
    "box-decoration-break", "box-reflect", "caret-color", "color",
    "column-rule-color", "display", "fill", "fill-opacity",
    "fill-rule", "font-feature-settings", "font-language-override", "font-palette",
    "font-size", "font-variant", "font-variant-alternates", "font-variant-east-asian",
    "font-variant-ligatures", "font-variant-numeric", "font-weight", "hanging-punctuation",
    "height", "initial-letter", "inline-size", "inset",
    "inset-block", "inset-block-end", "inset-block-start", "inset-inline",
    "inset-inline-end", "inset-inline-start", "left", "margin",
    "margin-block", "margin-block-end", "margin-block-start", "margin-bottom",
    "margin-inline", "margin-inline-end", "margin-inline-start", "margin-left",
    "margin-right", "margin-top", "marker", "marker-end",
    "marker-mid", "marker-start", "mask", "mask-clip",
    "mask-composite", "mask-image", "mask-mode", "mask-origin",
    "mask-position", "mask-repeat", "mask-size", "mask-type",
    "max-block-size", "max-height", "max-inline-size", "max-width",
    "min-block-size", "min-height", "min-inline-size", "min-width",
    "offset", "offset-anchor", "offset-distance", "offset-path",
    "offset-position", "offset-rotate", "opacity", "outline-color",
    "overflow", "overflow-x", "overflow-y",
    "overscroll-behavior", "overscroll-behavior-block", "overscroll-behavior-inline", "overscroll-behavior-x", "overscroll-behavior-y",
    "padding", "padding-block", "padding-block-end", "padding-block-start",
    "padding-bottom", "padding-inline", "padding-inline-end", "padding-inline-start",
    "padding-left", "padding-right", "padding-top", "paint-order",
    "right", "scroll-behavior", "scroll-snap-align", "scroll-snap-stop", "scroll-snap-type",
    "stroke", "stroke-dasharray", "stroke-dashoffset",
    "stroke-linecap", "stroke-linejoin", "stroke-miterlimit", "stroke-opacity",
    "stroke-width", "text-decoration-color", "text-emphasis-color", "top",
    "width",
};

/* strcmp order over the ASCII-lowercased bytes. */
static int tbox_style_compare_name(tbox_string_view name, const char *other) {
    size_t i = 0;
    for (; i < name.size && other[i] != '\0'; i++) {
        unsigned char a = (unsigned char)tbox_ascii_to_lower(name.data[i]), b = (unsigned char)other[i];
        if (a != b)
            return a < b ? -1 : 1;
    }
    return i < name.size ? 1 : other[i] != '\0' ? -1 : 0;
}

const char *tbox_style_checked_property(size_t index) {
    return index < sizeof(tbox_style_checked_properties) / sizeof(tbox_style_checked_properties[0]) ? tbox_style_checked_properties[index] : NULL;
}

bool tbox_style_declaration_checked(tbox_string_view property) {
    property = tbox_string_view_trim_ascii_space(property);
    if (tbox_string_view_starts_with_ascii_ci(property, "-webkit-"))
        return true;
    size_t low = 0, high = sizeof(tbox_style_checked_properties) / sizeof(tbox_style_checked_properties[0]);
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        int order     = tbox_style_compare_name(property, tbox_style_checked_properties[middle]);
        if (order == 0)
            return true;
        if (order < 0)
            high = middle;
        else
            low = middle + 1;
    }
    return false;
}

bool tbox_style_declaration_valid(tbox_string_view property, tbox_string_view value) {
    if (!tbox_style_declaration_checked(property)) return true;
    return tbox_style_values_declaration_valid(property, value) &&
        tbox_style_opentype_declaration_valid(property, value) &&
        tbox_style_paint_declaration_valid(property, value) &&
        tbox_style_motion_declaration_valid(property, value) &&
        tbox_style_composition_declaration_valid(property, value) &&
        tbox_style_inline_declaration_valid(property, value) &&
        tbox_style_svg_declaration_valid(property, value);
}

bool tbox_style_composition_declaration_valid(tbox_string_view name, tbox_string_view value) {
    bool legacy = tbox_string_view_starts_with_ascii_ci(name, "-webkit-");
    if (legacy) name.data += 8, name.size -= 8;
    static const char *const properties[] = { "mask", "mask-image", "mask-size", "mask-position", "mask-repeat", "mask-mode", "mask-origin", "mask-clip", "mask-composite", "box-reflect", "box-decoration-break" };
    bool known = false;
    for (size_t i = 0; i < sizeof(properties) / sizeof(properties[0]); i++) known |= tbox_style_is(name, properties[i]);
    if (!known) return true;
    value = tbox_string_view_trim_ascii_space(value);
    for (size_t i = 0; i + 4 <= value.size; i++)
        if (tbox_string_view_equal_ascii_ci(tbox_string_view_make(value.data + i, 4), tbox_string_view_from_cstr("var("))) return true;
    if (tbox_style_is(value, "inherit") || tbox_style_is(value, "initial") || tbox_style_is(value, "unset") || tbox_style_is(value, "revert") || tbox_style_is(value, "revert-layer")) return true;
    tbox_style_units units = { .font_size = 16.0, .root_font_size = 16.0, .viewport_width = 800.0, .viewport_height = 600.0, .container_inline = -1.0, .container_block = -1.0, .zoom = 1.0 };
    if (tbox_style_is(name, "box-decoration-break")) return tbox_style_is(value, "slice") || tbox_style_is(value, "clone");
    if (tbox_style_is(name, "box-reflect")) {
        tbox_style_reflection reflect;
        return tbox_style_parse_reflection(value, &units, (tbox_css_rgba){ 0, 0, 0, 255 }, &reflect);
    }
    tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
    size_t count = tbox_style_split_top_level(value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
    if (count == 0) return false;
    for (size_t i = 0; i < count; i++) {
        tbox_style_mask_layer layer;
        tbox_style_init_mask_layer(&layer);
        if (tbox_style_is(name, "mask")) {
            if (!tbox_style_parse_mask_layer(parts[i], &units, (tbox_css_rgba){ 0, 0, 0, 255 }, &layer)) return false;
        } else if (!tbox_style_mask_longhand(name, parts[i], &units, (tbox_css_rgba){ 0, 0, 0, 255 }, &layer, legacy)) return false;
    }
    return true;
}

static void tbox_style_resolve_mask(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style *style, tbox_arena *arena) {
    static const char *const names[] = { "mask-image", "mask-size", "mask-position", "mask-repeat", "mask-mode", "mask-origin", "mask-clip", "mask-composite" };
    const tbox_css_resolved_declaration *shorthand = tbox_style_composition_decl(computed, "mask");
    const tbox_css_resolved_declaration *longhands[sizeof(names) / sizeof(names[0])];
    bool declared = shorthand != NULL;
    for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); n++) {
        longhands[n] = tbox_style_composition_decl(computed, names[n]);
        declared     = declared || longhands[n] != NULL;
    }
    /* Nothing declared: the group stays NULL, read as the initial layers. */
    tbox_style_masks *masks = declared ? tbox_style_group_edit(style, TBOX_STYLE_GROUP_MASKS, arena) : NULL;
    if (masks != NULL) {
        if (shorthand != NULL) {
            tbox_style_mask_layer parsed[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
            tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
            size_t count = tbox_style_split_top_level(shorthand->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
            bool valid = count > 0;
            for (size_t l = 0; valid && l < count; l++) valid = tbox_style_parse_mask_layer(parts[l], units, style->color, &parsed[l]);
            if (valid) {
                for (size_t l = 0; l < TBOX_STYLE_MAX_BACKGROUND_LAYERS; l++) masks->layers[l] = parsed[l % count];
                masks->count = count;
            } else shorthand = NULL;
        }
        for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); n++) {
            const tbox_css_resolved_declaration *decl = longhands[n];
            if (!tbox_style_border_longhand_wins(decl, shorthand)) continue;
            tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
            size_t count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
            tbox_style_mask_layer parsed[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
            memcpy(parsed, masks->layers, sizeof(parsed));
            bool valid = count > 0, legacy = tbox_string_view_starts_with_ascii_ci(decl->property, "-webkit-");
            for (size_t l = 0; valid && l < TBOX_STYLE_MAX_BACKGROUND_LAYERS; l++)
                valid = tbox_style_mask_longhand(tbox_string_view_from_cstr(names[n]), parts[l % count], units, style->color, &parsed[l], legacy);
            if (valid) {
                memcpy(masks->layers, parsed, sizeof(parsed));
                if (n == 0) masks->count = count;
            }
        }
    }
    const tbox_style_masks *resolved = tbox_style_masks_of(style);
    style->has_mask = false;
    for (size_t l = 0; l < resolved->count; l++)
        style->has_mask |= resolved->layers[l].source.image[0] != '\0' || resolved->layers[l].source.gradient.kind != TBOX_STYLE_GRADIENT_NONE;
    style->mask_luminance = resolved->layers[0].luminance;
    const tbox_css_resolved_declaration *decl = tbox_style_composition_decl(computed, "box-reflect");
    tbox_style_reflection reflect;
    style->box_reflect = NULL; /* initial: none */
    if (decl != NULL && tbox_style_parse_reflection(decl->value, units, style->color, &reflect)) style->box_reflect = tbox_style_group_copy(arena, &reflect, sizeof(reflect));
    decl = tbox_style_composition_decl(computed, "box-decoration-break");
    if (decl != NULL && (tbox_style_is(decl->value, "clone") || tbox_style_is(decl->value, "slice"))) style->box_decoration_clone = tbox_style_is(decl->value, "clone");
}

static void tbox_style_resolve_background(const tbox_css_computed_style *computed, const tbox_style_units *units, tbox_style *style, tbox_arena *arena) {
    tbox_style_background_layer layers[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
    size_t layer_count = 1;
    for (size_t l = 0; l < TBOX_STYLE_MAX_BACKGROUND_LAYERS; l++)
        tbox_style_init_layer(&layers[l]);
    tbox_css_rgba background_color                 = { 0, 0, 0, 0 };
    tbox_style_background_clip background_clip     = TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX;
    tbox_style_background_origin background_origin = TBOX_STYLE_BACKGROUND_ORIGIN_PADDING_BOX;

    const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("background"));
    if (shorthand != NULL) {
        tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
        size_t part_count = tbox_style_split_top_level(shorthand->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
        tbox_style_background_layer parsed[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
        tbox_css_rgba parsed_color                 = background_color;
        tbox_style_background_clip parsed_clip     = background_clip;
        tbox_style_background_origin parsed_origin = background_origin;
        bool valid                                 = part_count > 0;
        for (size_t l = 0; valid && l < part_count; l++) {
            tbox_style_init_layer(&parsed[l]);
            tbox_string_view tokens[16];
            size_t count      = tbox_style_tokens(parts[l], tokens, 16);
            valid             = count > 0;
            size_t i          = 0;
            size_t boxes_seen = 0;
            while (valid && i < count) {
                tbox_css_rgba color;
                if (tbox_style_is_position_token(tokens[i], units)) {
                    size_t begin = i;
                    while (i < count && i - begin < 4 && tbox_style_is_position_token(tokens[i], units))
                        i++;
                    valid = tbox_style_parse_position(tokens + begin, i - begin, units, parsed[l].position);
                    if (valid && i < count && tokens[i].size == 1 && tokens[i].data[0] == '/') {
                        size_t size_start = ++i;
                        while (i < count && i - size_start < 2 && !tbox_style_is_repeat_token(tokens[i]) && (tbox_style_is(tokens[i], "auto") || tbox_style_is(tokens[i], "cover") || tbox_style_is(tokens[i], "contain") || tbox_style_is_position_token(tokens[i], units)))
                            i++;
                        valid = tbox_style_parse_background_size(tokens + size_start, i - size_start, units, &parsed[l].size_kind, parsed[l].size);
                    }
                } else if (tbox_style_is_repeat_token(tokens[i])) {
                    size_t begin = i;
                    while (i < count && i - begin < 2 && tbox_style_is_repeat_token(tokens[i]))
                        i++;
                    valid = tbox_style_parse_background_repeat(tokens + begin, i - begin, &parsed[l].repeat_x, &parsed[l].repeat_y, &parsed[l].repeat_mode_x, &parsed[l].repeat_mode_y);
                } else if (tbox_style_parse_background_image(tokens[i], units, style->color, parsed[l].image, &parsed[l].gradient)) {
                    i++;
                } else if (tbox_style_is(tokens[i], "border-box") || tbox_style_is(tokens[i], "padding-box") || tbox_style_is(tokens[i], "content-box")) {
                    /* One box sets origin and clip; a second sets the clip
                     * (of the first layer only: both apply per element). */
                    tbox_style_background_clip clip = tbox_style_is(tokens[i], "padding-box") ? TBOX_STYLE_BACKGROUND_CLIP_PADDING_BOX : tbox_style_is(tokens[i], "content-box") ? TBOX_STYLE_BACKGROUND_CLIP_CONTENT_BOX : TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX;
                    if (l == 0) {
                        if (!boxes_seen)
                            parsed_origin = clip == TBOX_STYLE_BACKGROUND_CLIP_PADDING_BOX ? TBOX_STYLE_BACKGROUND_ORIGIN_PADDING_BOX : clip == TBOX_STYLE_BACKGROUND_CLIP_CONTENT_BOX ? TBOX_STYLE_BACKGROUND_ORIGIN_CONTENT_BOX : TBOX_STYLE_BACKGROUND_ORIGIN_BORDER_BOX;
                        parsed_clip = clip;
                        boxes_seen++;
                    }
                    i++;
                } else if (tbox_style_is(tokens[i], "scroll") || tbox_style_is(tokens[i], "fixed") || tbox_style_is(tokens[i], "local")) {
                    parsed[l].attachment_fixed = tbox_style_is(tokens[i], "fixed");
                    i++;
                } else if (l == part_count - 1 && tbox_style_parse_edge_color(tokens[i], style->color, &color)) {
                    parsed_color = color;
                    i++;
                } else {
                    valid = false;
                }
            }
        }
        if (valid) {
            memcpy(layers, parsed, part_count * sizeof(parsed[0]));
            layer_count       = part_count;
            background_color  = parsed_color;
            background_clip   = parsed_clip;
            background_origin = parsed_origin;
        } else {
            shorthand = NULL;
        }
    }

    /* Longhands beat the shorthand only with higher cascade priority. */
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("background-color"));
    tbox_css_rgba color;
    if (tbox_style_border_longhand_wins(decl, shorthand) && tbox_style_parse_edge_color(decl->value, style->color, &color))
        background_color = color;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("background-image"));
    if (tbox_style_border_longhand_wins(decl, shorthand)) {
        tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
        size_t count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
        if (count > 0) {
            for (size_t l = 0; l < count; l++)
                if (!tbox_style_parse_background_image(parts[l], units, style->color, layers[l].image, &layers[l].gradient))
                    tbox_style_parse_background_image(tbox_string_view_from_cstr("none"), units, style->color, layers[l].image, &layers[l].gradient);
            for (size_t l = count; l < layer_count; l++)
                tbox_style_parse_background_image(tbox_string_view_from_cstr("none"), units, style->color, layers[l].image, &layers[l].gradient);
            layer_count = count;
        }
    }
    /* The per-layer longhands: their lists repeat over the layers. */
    static const char *const lists[5] = { "background-size", "background-position", "background-repeat", "background-attachment", NULL };
    for (int k = 0; lists[k] != NULL; k++) {
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(lists[k]));
        if (!tbox_style_border_longhand_wins(decl, shorthand))
            continue;
        tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
        size_t count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
        for (size_t l = 0; count > 0 && l < layer_count; l++) {
            tbox_string_view tokens[4];
            size_t token_count = tbox_style_tokens(parts[l % count], tokens, 4);
            if (token_count == 0)
                continue;
            if (k == 0)
                tbox_style_parse_background_size(tokens, token_count, units, &layers[l].size_kind, layers[l].size);
            else if (k == 1)
                tbox_style_parse_position(tokens, token_count, units, layers[l].position);
            else if (k == 2)
                tbox_style_parse_background_repeat(tokens, token_count, &layers[l].repeat_x, &layers[l].repeat_y, &layers[l].repeat_mode_x, &layers[l].repeat_mode_y);
            else if (token_count == 1 && (tbox_style_is(tokens[0], "fixed") || tbox_style_is(tokens[0], "scroll") || tbox_style_is(tokens[0], "local")))
                layers[l].attachment_fixed = tbox_style_is(tokens[0], "fixed");
        }
    }
    static const char *const axes[2] = { "background-position-x", "background-position-y" };
    for (int axis = 0; axis < 2; axis++) {
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(axes[axis]));
        if (!tbox_style_border_longhand_wins(decl, shorthand))
            continue;
        tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
        size_t count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
        for (size_t l = 0; count > 0 && l < layer_count; l++) {
            tbox_style_length length;
            if (tbox_style_parse_object_position_component(parts[l % count], units, axis == 0, &length))
                layers[l].position[axis] = length;
        }
    }
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("background-origin"));
    if (tbox_style_border_longhand_wins(decl, shorthand)) {
        if (tbox_style_is(decl->value, "padding-box"))
            background_origin = TBOX_STYLE_BACKGROUND_ORIGIN_PADDING_BOX;
        else if (tbox_style_is(decl->value, "content-box"))
            background_origin = TBOX_STYLE_BACKGROUND_ORIGIN_CONTENT_BOX;
        else if (tbox_style_is(decl->value, "border-box"))
            background_origin = TBOX_STYLE_BACKGROUND_ORIGIN_BORDER_BOX;
    }
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("background-clip"));
    if (tbox_style_border_longhand_wins(decl, shorthand)) {
        if (tbox_style_is(decl->value, "padding-box"))
            background_clip = TBOX_STYLE_BACKGROUND_CLIP_PADDING_BOX;
        else if (tbox_style_is(decl->value, "content-box"))
            background_clip = TBOX_STYLE_BACKGROUND_CLIP_CONTENT_BOX;
        else if (tbox_style_is(decl->value, "border-box"))
            background_clip = TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX;
    }

    style->background_color  = background_color;
    style->background_clip   = background_clip;
    style->background_origin = background_origin;
    style->background_source = NULL;
    if (layers[0].image[0] != '\0' || layers[0].gradient.kind != TBOX_STYLE_GRADIENT_NONE) {
        tbox_style_background_source *source = tbox_arena_alloc(arena, sizeof(*source));
        if (source != NULL) {
            memcpy(source->image, layers[0].image, sizeof(source->image));
            source->gradient         = layers[0].gradient;
            style->background_source = source;
        }
    }
    style->background_size_kind        = layers[0].size_kind;
    style->background_size[0]          = layers[0].size[0];
    style->background_size[1]          = layers[0].size[1];
    style->background_position[0]      = layers[0].position[0];
    style->background_position[1]      = layers[0].position[1];
    style->background_repeat_x         = layers[0].repeat_x;
    style->background_repeat_y         = layers[0].repeat_y;
    style->background_repeat_mode_x    = layers[0].repeat_mode_x;
    style->background_repeat_mode_y    = layers[0].repeat_mode_y;
    style->background_attachment_fixed = layers[0].attachment_fixed;
    /* background-blend-mode: not part of the shorthand, a list repeated
     * over the layers. */
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("background-blend-mode"));
    if (decl != NULL) {
        tbox_string_view parts[TBOX_STYLE_MAX_BACKGROUND_LAYERS];
        size_t count = tbox_style_split_top_level(decl->value, ',', parts, TBOX_STYLE_MAX_BACKGROUND_LAYERS);
        for (size_t l = 0; count > 0 && l < (layer_count > 0 ? layer_count : 1); l++)
            tbox_style_parse_blend_mode(parts[l % count], &layers[l].blend_mode);
    }
    style->background_blend_mode  = layers[0].blend_mode;
    style->background_layer_count = layer_count;
    style->background_layers      = NULL;
    if (layer_count > 1) {
        tbox_style_background_layers *extra = tbox_style_group_copy(arena, &tbox_style_background_layers_initial, sizeof(*extra));
        if (extra != NULL) {
            for (size_t l = 1; l < layer_count; l++)
                extra->layers[l - 1] = layers[l];
            style->background_layers = extra;
        }
    }
}

/* ---- shadows ---- */

/* A comma-separated shadow list, or `none` (count 0). Each entry follows
 * tbox_style_parse_shadow; `inset` is only accepted when `allow_inset`. */
static bool tbox_style_parse_shadow_list(tbox_string_view raw, const tbox_style_units *units, tbox_css_rgba current_color, int max_lengths, bool allow_inset, tbox_style_shadow out[TBOX_STYLE_MAX_SHADOWS], size_t *out_count) {
    if (tbox_style_is(raw, "none")) {
        *out_count = 0;
        return true;
    }
    tbox_string_view parts[TBOX_STYLE_MAX_SHADOWS];
    size_t count = tbox_style_split_top_level(raw, ',', parts, TBOX_STYLE_MAX_SHADOWS);
    if (count == 0)
        return false;
    tbox_style_shadow parsed[TBOX_STYLE_MAX_SHADOWS];
    for (size_t i = 0; i < count; i++) {
        double lengths[4];
        tbox_css_rgba color;
        bool inset = false;
        if (!tbox_style_parse_shadow(parts[i], units, current_color, max_lengths, lengths, &color, &inset) || (inset && !allow_inset))
            return false;
        parsed[i] = (tbox_style_shadow){ lengths[0], lengths[1], lengths[2], lengths[3], color, inset };
    }
    memcpy(out, parsed, count * sizeof(parsed[0]));
    *out_count = count;
    return true;
}

/* ---- border-radius with an optional `/ vertical` part ---- */

/* ---- transform: translate ---- */

/* The `translate` property: `none` or `x [y [z]]` (z ignored). */
static bool tbox_style_parse_translate(tbox_string_view raw, const tbox_style_units *units, tbox_style_length *out_x, tbox_style_length *out_y) {
    tbox_style_length x = { TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 }, y = x;
    if (!tbox_style_is(raw, "none")) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(raw, tokens, 3);
        if (count == 0 || !tbox_style_parse_spacing_length(tokens[0], units, &x) || x.kind == TBOX_STYLE_LENGTH_AUTO || (count > 1 && (!tbox_style_parse_spacing_length(tokens[1], units, &y) || y.kind == TBOX_STYLE_LENGTH_AUTO)))
            return false;
    }
    *out_x = x;
    *out_y = y;
    return true;
}

/* ---- font weight / stretch ---- */

/* CSS Fonts' relative weight table for bolder/lighter. */
static int tbox_style_relative_weight(int inherited, bool bolder) {
    if (bolder)
        return inherited < 350 ? 400 : inherited < 550 ? 700 : inherited < 900 ? 900 : inherited;
    return inherited < 100 ? inherited : inherited < 550 ? 100 : inherited < 750 ? 400 : 700;
}

static bool tbox_style_parse_font_weight(tbox_string_view raw, int inherited, int *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    double number;
    if (tbox_style_is(value, "normal"))
        *out = 400;
    else if (tbox_style_is(value, "bold"))
        *out = 700;
    else if (tbox_style_is(value, "bolder"))
        *out = tbox_style_relative_weight(inherited, true);
    else if (tbox_style_is(value, "lighter"))
        *out = tbox_style_relative_weight(inherited, false);
    else if (tbox_style_parse_number(value, &number) && number >= 1.0 && number <= 1000.0)
        *out = (int)(number + 0.5);
    else
        return false;
    return true;
}

static const struct {
    const char *name;
    double percent;
} tbox_style_font_stretches[] = {
    { "ultra-condensed", 50.0  },
    { "extra-condensed", 62.5  },
    { "condensed",       75.0  },
    { "semi-condensed",  87.5  },
    { "normal",          100.0 },
    { "semi-expanded",   112.5 },
    { "expanded",        125.0 },
    { "extra-expanded",  150.0 },
    { "ultra-expanded",  200.0 },
};

static bool tbox_style_parse_font_stretch(tbox_string_view raw, double *out) {
    tbox_string_view value = tbox_string_view_trim_ascii_space(raw);
    for (size_t i = 0; i < sizeof(tbox_style_font_stretches) / sizeof(tbox_style_font_stretches[0]); i++) {
        if (tbox_style_is(value, tbox_style_font_stretches[i].name)) {
            *out = tbox_style_font_stretches[i].percent;
            return true;
        }
    }
    double percent;
    if (value.size > 1 && value.data[value.size - 1] == '%' && tbox_style_parse_number(tbox_string_view_make(value.data, value.size - 1), &percent) && percent > 0.0) {
        *out = percent;
        return true;
    }
    return false;
}

/* ---- cursor ---- */

static const tbox_style_keyword tbox_style_cursors[] = {
    { "auto",          TBOX_STYLE_CURSOR_AUTO        },
    { "default",       TBOX_STYLE_CURSOR_DEFAULT     },
    { "pointer",       TBOX_STYLE_CURSOR_POINTER     },
    { "text",          TBOX_STYLE_CURSOR_TEXT        },
    { "vertical-text", TBOX_STYLE_CURSOR_TEXT        },
    { "move",          TBOX_STYLE_CURSOR_MOVE        },
    { "all-scroll",    TBOX_STYLE_CURSOR_MOVE        },
    { "wait",          TBOX_STYLE_CURSOR_WAIT        },
    { "progress",      TBOX_STYLE_CURSOR_PROGRESS    },
    { "copy",          TBOX_STYLE_CURSOR_COPY        },
    { "zoom-in",       TBOX_STYLE_CURSOR_ZOOM_IN     },
    { "zoom-out",      TBOX_STYLE_CURSOR_ZOOM_OUT    },
    { "help",          TBOX_STYLE_CURSOR_HELP        },
    { "crosshair",     TBOX_STYLE_CURSOR_CROSSHAIR   },
    { "cell",          TBOX_STYLE_CURSOR_CROSSHAIR   },
    { "not-allowed",   TBOX_STYLE_CURSOR_NOT_ALLOWED },
    { "no-drop",       TBOX_STYLE_CURSOR_NOT_ALLOWED },
    { "grab",          TBOX_STYLE_CURSOR_GRAB        },
    { "grabbing",      TBOX_STYLE_CURSOR_GRABBING    },
    { "col-resize",    TBOX_STYLE_CURSOR_COL_RESIZE  },
    { "row-resize",    TBOX_STYLE_CURSOR_ROW_RESIZE  },
    { "ew-resize",     TBOX_STYLE_CURSOR_EW_RESIZE   },
    { "e-resize",      TBOX_STYLE_CURSOR_EW_RESIZE   },
    { "w-resize",      TBOX_STYLE_CURSOR_EW_RESIZE   },
    { "ns-resize",     TBOX_STYLE_CURSOR_NS_RESIZE   },
    { "n-resize",      TBOX_STYLE_CURSOR_NS_RESIZE   },
    { "s-resize",      TBOX_STYLE_CURSOR_NS_RESIZE   },
    { "nwse-resize",   TBOX_STYLE_CURSOR_NWSE_RESIZE },
    { "nw-resize",     TBOX_STYLE_CURSOR_NWSE_RESIZE },
    { "se-resize",     TBOX_STYLE_CURSOR_NWSE_RESIZE },
    { "nesw-resize",   TBOX_STYLE_CURSOR_NESW_RESIZE },
    { "ne-resize",     TBOX_STYLE_CURSOR_NESW_RESIZE },
    { "sw-resize",     TBOX_STYLE_CURSOR_NESW_RESIZE },
    { "none",          TBOX_STYLE_CURSOR_NONE        },
};

/* `cursor: [url(...) [x y],]* <keyword>`: url() entries are skipped, the
 * fallback keyword decides. */
static bool tbox_style_parse_cursor(tbox_string_view raw, tbox_style_cursor *out) {
    tbox_string_view parts[8];
    size_t count = tbox_style_split_top_level(raw, ',', parts, 8);
    int value;
    if (count == 0 || !tbox_style_lookup(parts[count - 1], tbox_style_cursors, sizeof(tbox_style_cursors) / sizeof(tbox_style_cursors[0]), &value))
        return false;
    *out = (tbox_style_cursor)value;
    return true;
}

/* `aspect-ratio: auto | <ratio> | auto && <ratio>`, a ratio being
 * `w / h` or a single number. The `auto &&` form behaves as the ratio. */
static bool tbox_style_parse_aspect_ratio(tbox_string_view raw, double *out) {
    tbox_string_view tokens[4];
    size_t count = tbox_style_tokens(raw, tokens, 4);
    if (count == 1 && tbox_style_is(tokens[0], "auto")) {
        *out = 0.0;
        return true;
    }
    size_t start = 0;
    if (count > 1 && tbox_style_is(tokens[0], "auto"))
        start = 1;
    else if (count > 1 && tbox_style_is(tokens[count - 1], "auto"))
        count--;
    double width, height = 1.0;
    if (count - start == 1) {
        if (!tbox_style_parse_number(tokens[start], &width))
            return false;
    } else if (count - start == 3 && tokens[start + 1].size == 1 && tokens[start + 1].data[0] == '/') {
        if (!tbox_style_parse_number(tokens[start], &width) || !tbox_style_parse_number(tokens[start + 2], &height))
            return false;
    } else {
        return false;
    }
    if (width <= 0.0 || height <= 0.0)
        return false;
    *out = width / height;
    return true;
}

/* white-space-collapse, text-wrap-mode and the text-wrap shorthand,
 * folded into the white_space mode (CSS Text 4 makes white-space their
 * shorthand; each competes with it by cascade priority). `balance`/
 * `pretty` wrap; balance also evens out line lengths. */
static void tbox_style_resolve_white_space_longhands(const tbox_css_computed_style *computed, const tbox_css_resolved_declaration *white_space, const tbox_style *parent_style, tbox_style *style) {
    style->text_wrap_balance    = parent_style != NULL && parent_style->text_wrap_balance;
    tbox_style_white_space mode = style->white_space;
    /* Decompose: collapse 0 collapse, 1 preserve, 2 preserve-breaks,
     * 3 break-spaces; wrap true/false. */
    int collapse                              = mode == TBOX_STYLE_WHITE_SPACE_PRE || mode == TBOX_STYLE_WHITE_SPACE_PRE_WRAP ? 1 : mode == TBOX_STYLE_WHITE_SPACE_PRE_LINE ? 2 : mode == TBOX_STYLE_WHITE_SPACE_BREAK_SPACES ? 3 : 0;
    bool wrap                                 = !(mode == TBOX_STYLE_WHITE_SPACE_NOWRAP || mode == TBOX_STYLE_WHITE_SPACE_PRE);
    bool changed                              = false;
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("white-space-collapse"));
    if (tbox_style_border_longhand_wins(decl, white_space)) {
        static const tbox_style_keyword collapses[] = {
            { "collapse",        0 },
            { "preserve",        1 },
            { "preserve-breaks", 2 },
            { "break-spaces",    3 },
            { "preserve-spaces", 1 }
        };
        changed |= tbox_style_lookup(decl->value, collapses, TBOX_STYLE_COUNT(collapses), &collapse);
    }
    static const char *const wraps[2]                   = { "text-wrap", "text-wrap-mode" };
    const tbox_css_resolved_declaration *wrap_shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-wrap"));
    for (int w = 0; w < 2; w++) {
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(wraps[w]));
        if (!tbox_style_border_longhand_wins(decl, white_space))
            continue;
        tbox_string_view tokens[2];
        size_t count = tbox_style_tokens(decl->value, tokens, 2);
        for (size_t i = 0; i < count; i++) {
            if (tbox_style_is(tokens[i], "nowrap"))
                wrap = false, changed = true;
            else if (tbox_style_is(tokens[i], "wrap") || tbox_style_is(tokens[i], "pretty") || tbox_style_is(tokens[i], "stable") || tbox_style_is(tokens[i], "auto"))
                wrap = true, changed = true, style->text_wrap_balance = w == 0 ? false : style->text_wrap_balance;
            else if (w == 0 && tbox_style_is(tokens[i], "balance"))
                wrap = true, changed = true, style->text_wrap_balance = true;
        }
    }
    decl                                                 = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-wrap-style"));
    const tbox_css_resolved_declaration *wrap_style_base = white_space;
    tbox_style_claim(wrap_shorthand, &wrap_style_base);
    if (tbox_style_border_longhand_wins(decl, wrap_style_base)) {
        if (tbox_style_is(decl->value, "balance"))
            style->text_wrap_balance = true;
        else if (tbox_style_is(decl->value, "auto"))
            style->text_wrap_balance = false;
    }
    if (!changed)
        return;
    static const tbox_style_white_space modes[4][2] = {
        { TBOX_STYLE_WHITE_SPACE_NOWRAP,   TBOX_STYLE_WHITE_SPACE_NORMAL       },
        { TBOX_STYLE_WHITE_SPACE_PRE,      TBOX_STYLE_WHITE_SPACE_PRE_WRAP     },
        { TBOX_STYLE_WHITE_SPACE_PRE_LINE, TBOX_STYLE_WHITE_SPACE_PRE_LINE     }, /* no non-wrapping pre-line mode */
        { TBOX_STYLE_WHITE_SPACE_PRE,      TBOX_STYLE_WHITE_SPACE_BREAK_SPACES },
    };
    style->white_space = modes[collapse][wrap ? 1 : 0];
}

double tbox_style_filter_extent(const tbox_style_filter_list *filters) {
    double extent = 0.0;
    for (size_t i = 0; filters != NULL && i < filters->count; i++) {
        const tbox_style_filter_op *op = &filters->ops[i];
        if (op->kind == TBOX_STYLE_FILTER_BLUR)
            extent += 3.0 * op->radius;
        else if (op->kind == TBOX_STYLE_FILTER_DROP_SHADOW)
            extent += fmax(fabs(op->shadow.offset_x), fabs(op->shadow.offset_y)) + 1.5 * op->shadow.blur;
    }
    return ceil(extent);
}

bool tbox_style_needs_layer(const tbox_style *style) {
    return style != NULL && (style->opacity < 1.0 || tbox_style_filters_of(style)->spreads || style->mix_blend_mode != TBOX_STYLE_BLEND_NORMAL || style->has_mask || tbox_style_box_reflect_of(style)->direction != TBOX_STYLE_REFLECT_NONE || style->isolation_isolate || tbox_style_clip_path_of(style)->kind == TBOX_STYLE_CLIP_PATH_POLYGON);
}

/* ---- transform ---- */

bool tbox_style_has_transform(const tbox_style *style) {
    if (style == NULL)
        return false;
    if (tbox_style_offset_path_of(style)->kind != TBOX_STYLE_OFFSET_PATH_NONE || style->rotate_angle != 0.0 || style->has_scale || style->translate_x.value != 0.0 || style->translate_x.px_offset != 0.0 || style->translate_y.value != 0.0 || style->translate_y.px_offset != 0.0)
        return true;
    for (size_t i = 0; i < TBOX_STYLE_MAX_TRANSFORMS; i++)
        if (tbox_style_transforms_of(style)->functions[i].kind != TBOX_STYLE_TRANSFORM_NONE)
            return true;
    return false;
}

/* m = m * (a b c d e f): `next` applies before what m already holds. */
static void tbox_style_affine_then(double m[6], double a, double b, double c, double d, double e, double f) {
    double r[6] = {
        m[0] * a + m[2] * b,        m[1] * a + m[3] * b,
        m[0] * c + m[2] * d,        m[1] * c + m[3] * d,
        m[0] * e + m[2] * f + m[4], m[1] * e + m[3] * f + m[5],
    };
    memcpy(m, r, sizeof(r));
}

static void tbox_style_affine_rotate(double m[6], double degrees) {
    double r = degrees * 3.14159265358979323846 / 180.0;
    double c = cos(r), s = sin(r);
    /* exact quarter turns: no stray 1e-17 off the axes */
    if (fmod(degrees, 90.0) == 0.0) {
        c = round(c);
        s = round(s);
    }
    tbox_style_affine_then(m, c, s, -s, c, 0.0, 0.0);
}

bool tbox_style_transform_matrix(const tbox_style *style, double x, double y, double width, double height, const double offset[6], double out[6]) {
    double m[6] = { 1.0, 0.0, 0.0, 1.0, 0.0, 0.0 };
    memcpy(out, m, sizeof(m));
    if (!tbox_style_has_transform(style))
        return false;
    double ox = x + tbox_style_length_resolve(style->transform_origin[0], width);
    double oy = y + tbox_style_length_resolve(style->transform_origin[1], height);
    tbox_style_affine_then(m, 1.0, 0.0, 0.0, 1.0, ox, oy);
    tbox_style_affine_then(m, 1.0, 0.0, 0.0, 1.0, tbox_style_length_resolve(style->translate_x, width), tbox_style_length_resolve(style->translate_y, height));
    if (style->rotate_angle != 0.0) {
        const double *axis = style->rotate_axis;
        double length = sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        if (length == 0.0 || (axis[0] == 0.0 && axis[1] == 0.0)) {
            tbox_style_affine_rotate(m, axis[2] < 0.0 ? -style->rotate_angle : style->rotate_angle);
        } else {
            /* rotate3d() flattened: the 2D part of its matrix */
            double ux = axis[0] / length, uy = axis[1] / length, uz = axis[2] / length;
            double half = style->rotate_angle * 3.14159265358979323846 / 360.0;
            double sc = sin(half) * cos(half), sq = sin(half) * sin(half);
            tbox_style_affine_then(m, 1.0 - 2.0 * (uy * uy + uz * uz) * sq, 2.0 * (ux * uy * sq + uz * sc), 2.0 * (ux * uy * sq - uz * sc), 1.0 - 2.0 * (ux * ux + uz * uz) * sq, 0.0, 0.0);
        }
    }
    if (style->has_scale)
        tbox_style_affine_then(m, style->scale[0], 0.0, 0.0, style->scale[1], 0.0, 0.0);
    if (offset != NULL)
        tbox_style_affine_then(m, offset[0], offset[1], offset[2], offset[3], offset[4], offset[5]);
    for (size_t i = 0; i < TBOX_STYLE_MAX_TRANSFORMS; i++) {
        const tbox_style_transform_function *f = &tbox_style_transforms_of(style)->functions[i];
        const double *v = f->v;
        switch (f->kind) {
        case TBOX_STYLE_TRANSFORM_TRANSLATE:
            tbox_style_affine_then(m, 1.0, 0.0, 0.0, 1.0, width * v[0] / 100.0 + v[1], height * v[2] / 100.0 + v[3]);
            break;
        case TBOX_STYLE_TRANSFORM_ROTATE:
            tbox_style_affine_rotate(m, v[0]);
            break;
        case TBOX_STYLE_TRANSFORM_SCALE:
            tbox_style_affine_then(m, v[0], 0.0, 0.0, v[1], 0.0, 0.0);
            break;
        case TBOX_STYLE_TRANSFORM_SKEW:
            tbox_style_affine_then(m, 1.0, tan(v[1] * 3.14159265358979323846 / 180.0), tan(v[0] * 3.14159265358979323846 / 180.0), 1.0, 0.0, 0.0);
            break;
        case TBOX_STYLE_TRANSFORM_MATRIX:
            tbox_style_affine_then(m, v[0], v[1], v[2], v[3], v[4], v[5]);
            break;
        case TBOX_STYLE_TRANSFORM_NONE:
            break;
        }
    }
    tbox_style_affine_then(m, 1.0, 0.0, 0.0, 1.0, -ox, -oy);
    for (int i = 0; i < 6; i++)
        if (!isfinite(m[i]))
            return false;
    memcpy(out, m, sizeof(m));
    return m[0] != 1.0 || m[1] != 0.0 || m[2] != 0.0 || m[3] != 1.0 || m[4] != 0.0 || m[5] != 0.0;
}

/* ---- clip ---- */

/* ---- clip-path ---- */

static void tbox_style_finish_overflow(tbox_style *style) {
    /* visible/clip stay non-scrollable together. Paired with a scrollable
     * value, they compute to auto/hidden respectively (CSS Overflow 3). */
    bool scrollable_x = style->overflow_x != TBOX_STYLE_OVERFLOW_Y_VISIBLE && style->overflow_x != TBOX_STYLE_OVERFLOW_Y_CLIP;
    bool scrollable_y = style->overflow_y != TBOX_STYLE_OVERFLOW_Y_VISIBLE && style->overflow_y != TBOX_STYLE_OVERFLOW_Y_CLIP;
    if (scrollable_y) {
        if (style->overflow_x == TBOX_STYLE_OVERFLOW_Y_VISIBLE) style->overflow_x = TBOX_STYLE_OVERFLOW_Y_AUTO;
        else if (style->overflow_x == TBOX_STYLE_OVERFLOW_Y_CLIP) style->overflow_x = TBOX_STYLE_OVERFLOW_Y_HIDDEN;
    }
    if (scrollable_x) {
        if (style->overflow_y == TBOX_STYLE_OVERFLOW_Y_VISIBLE) style->overflow_y = TBOX_STYLE_OVERFLOW_Y_AUTO;
        else if (style->overflow_y == TBOX_STYLE_OVERFLOW_Y_CLIP) style->overflow_y = TBOX_STYLE_OVERFLOW_Y_HIDDEN;
    }
}

static const tbox_style_keyword tbox_style_overflows[] = {
    { "visible", TBOX_STYLE_OVERFLOW_Y_VISIBLE },
    { "auto",    TBOX_STYLE_OVERFLOW_Y_AUTO    },
    { "scroll",  TBOX_STYLE_OVERFLOW_Y_SCROLL  },
    { "hidden",  TBOX_STYLE_OVERFLOW_Y_HIDDEN  },
    { "clip",    TBOX_STYLE_OVERFLOW_Y_CLIP    },
};

static const tbox_style_keyword tbox_style_text_align_lasts[] = {
    { "auto",    TBOX_STYLE_TEXT_ALIGN_LAST_AUTO    },
    { "left",    TBOX_STYLE_TEXT_ALIGN_LAST_LEFT    },
    { "start",   TBOX_STYLE_TEXT_ALIGN_LAST_START   },
    { "center",  TBOX_STYLE_TEXT_ALIGN_LAST_CENTER  },
    { "right",   TBOX_STYLE_TEXT_ALIGN_LAST_RIGHT   },
    { "end",     TBOX_STYLE_TEXT_ALIGN_LAST_END     },
    { "justify", TBOX_STYLE_TEXT_ALIGN_LAST_JUSTIFY },
};

/* color-scheme: normal | [light | dark]+ only?. The environment prefers
 * light, so the used scheme is dark only when `dark` is listed without
 * `light`; an invalid value or a CSS-wide keyword keeps the parent's. */
static bool tbox_style_resolve_color_scheme(const tbox_css_computed_style *computed, const tbox_style *parent_style) {
    bool dark                                 = parent_style != NULL && parent_style->color_scheme_dark;
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("color-scheme"));
    if (decl == NULL)
        return dark;
    tbox_string_view tokens[4];
    size_t count = tbox_style_tokens(decl->value, tokens, 4);
    if (count == 1 && tbox_style_is(tokens[0], "normal"))
        return false;
    bool light = false, has_dark = false;
    for (size_t i = 0; i < count; i++) {
        if (tbox_style_is(tokens[i], "light"))
            light = true;
        else if (tbox_style_is(tokens[i], "dark"))
            has_dark = true;
        else if (!tbox_style_is(tokens[i], "only"))
            return dark;
    }
    return count > 0 && (light || has_dark) ? has_dark && !light : dark;
}

static const tbox_style_keyword tbox_style_user_selects[] = {
    { "auto",    TBOX_STYLE_USER_SELECT_AUTO },
    { "none",    TBOX_STYLE_USER_SELECT_NONE },
    { "text",    TBOX_STYLE_USER_SELECT_TEXT },
    { "all",     TBOX_STYLE_USER_SELECT_ALL  },
    { "contain", TBOX_STYLE_USER_SELECT_TEXT },
};

/* Properties with no interplay with the rest of tbox_style_resolve:
 * tab-size, list-style-position, user-select, cursor, aspect-ratio,
 * line-clamp, z-index, text-align-last, empty-cells, table-layout and the
 * translate transforms. */
static void tbox_style_resolve_extras(const tbox_css_computed_style *computed, const tbox_style_units *units, const tbox_style *parent_style, tbox_style *style, tbox_arena *arena) {
    const tbox_css_resolved_declaration *decl;
    int value;

    /* tab-size: inheritable, a nonnegative number of spaces or a length. */
    style->tab_size        = parent_style != NULL && parent_style->tab_size > 0.0 ? parent_style->tab_size : 8.0;
    style->tab_size_length = parent_style != NULL && parent_style->tab_size > 0.0 && parent_style->tab_size_length;
    decl                   = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("tab-size"));
    if (decl != NULL) {
        double number;
        tbox_style_length length;
        if (tbox_style_parse_number(tbox_string_view_trim_ascii_space(decl->value), &number) && number >= 0.0)
            style->tab_size = number, style->tab_size_length = false;
        else if (tbox_style_parse_spacing_length(decl->value, units, &length) && length.kind == TBOX_STYLE_LENGTH_PX && length.value >= 0.0)
            style->tab_size = length.value, style->tab_size_length = true;
    }

    /* list-style-position, also from the list-style shorthand (which resets
     * it to outside when omitted). Inheritable. */
    style->list_style_inside                       = parent_style != NULL && parent_style->list_style_inside;
    const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style"));
    if (shorthand != NULL) {
        tbox_string_view tokens[4];
        size_t count             = tbox_style_tokens(shorthand->value, tokens, 4);
        style->list_style_inside = false;
        for (size_t i = 0; i < count; i++)
            if (tbox_style_is(tokens[i], "inside"))
                style->list_style_inside = true;
    }
    /* list-style-image (and a url() in the list-style shorthand). */
    char list_image[sizeof(style->markers->list_style_image)];
    memcpy(list_image, tbox_style_markers_of(style)->list_style_image, sizeof(list_image));
    if (shorthand != NULL) {
        tbox_string_view tokens[4];
        size_t count  = tbox_style_tokens(shorthand->value, tokens, 4);
        list_image[0] = '\0';
        for (size_t i = 0; i < count; i++)
            tbox_style_parse_url(tokens[i], list_image, sizeof(list_image));
    }
    const tbox_css_resolved_declaration *image_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style-image"));
    if (tbox_style_border_longhand_wins(image_decl, shorthand)) {
        char url[256];
        if (tbox_style_is(image_decl->value, "none"))
            list_image[0] = '\0';
        else if (tbox_style_parse_url(tbox_string_view_trim_ascii_space(image_decl->value), url, sizeof(url)))
            memcpy(list_image, url, sizeof(url));
    }
    tbox_style_group_set(style, TBOX_STYLE_GROUP_MARKERS, arena, offsetof(tbox_style_markers, list_style_image), list_image, sizeof(list_image));
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style-position"));
    if (tbox_style_border_longhand_wins(decl, shorthand)) {
        if (tbox_style_is(decl->value, "inside"))
            style->list_style_inside = true;
        else if (tbox_style_is(decl->value, "outside"))
            style->list_style_inside = false;
    }

    /* user-select: `auto` takes the parent's none/all, as CSS's used
     * value does; not inherited otherwise. */
    style->user_select = parent_style != NULL && (parent_style->user_select == TBOX_STYLE_USER_SELECT_NONE || parent_style->user_select == TBOX_STYLE_USER_SELECT_ALL) ? parent_style->user_select : TBOX_STYLE_USER_SELECT_AUTO;
    decl               = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("user-select"));
    if (decl == NULL)
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("-webkit-user-select"));
    if (decl != NULL && tbox_style_lookup(decl->value, tbox_style_user_selects, TBOX_STYLE_COUNT(tbox_style_user_selects), &value))
        style->user_select = (tbox_style_user_select)value;

    /* scrollbar-color: auto | <thumb> <track> (inherited);
     * scrollbar-width: auto | thin | none. */
    style->scrollbar_thumb_color = parent_style != NULL ? parent_style->scrollbar_thumb_color : (tbox_css_rgba){ 0, 0, 0, 0 };
    style->scrollbar_track_color = parent_style != NULL ? parent_style->scrollbar_track_color : (tbox_css_rgba){ 0, 0, 0, 0 };
    decl                         = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scrollbar-color"));
    if (decl != NULL) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(decl->value, tokens, 3);
        tbox_css_rgba thumb, track;
        if (count == 1 && tbox_style_is(tokens[0], "auto")) {
            style->scrollbar_thumb_color = style->scrollbar_track_color = (tbox_css_rgba){ 0, 0, 0, 0 };
        } else if (count == 2 && tbox_style_parse_edge_color(tokens[0], style->color, &thumb) && tbox_style_parse_edge_color(tokens[1], style->color, &track)) {
            style->scrollbar_thumb_color = thumb;
            style->scrollbar_track_color = track;
        }
    }
    style->color_scheme_dark = tbox_style_resolve_color_scheme(computed, parent_style);
    style->scrollbar_width   = TBOX_STYLE_SCROLLBAR_WIDTH_AUTO;
    decl                     = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scrollbar-width"));
    if (decl != NULL) {
        if (tbox_style_is(decl->value, "thin"))
            style->scrollbar_width = TBOX_STYLE_SCROLLBAR_WIDTH_THIN;
        else if (tbox_style_is(decl->value, "none"))
            style->scrollbar_width = TBOX_STYLE_SCROLLBAR_WIDTH_NONE;
    }
    style->scrollbar_gutter_stable = false;
    decl                           = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scrollbar-gutter"));
    if (decl != NULL && tbox_style_is(decl->value, "stable"))
        style->scrollbar_gutter_stable = true;

    decl                          = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scroll-behavior"));
    style->scroll_behavior_smooth = decl != NULL && tbox_style_is(decl->value, "smooth");

    /* Snap type uses physical axes; target alignment retains block/inline. */
    style->scroll_snap_type = style->scroll_snap_type_x = TBOX_STYLE_SCROLL_SNAP_NONE;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scroll-snap-type"));
    if (decl != NULL) {
        tbox_string_view tokens[3];
        size_t n = tbox_style_tokens(decl->value, tokens, 3);
        if (n == 1 || n == 2) {
            bool vertical_writing = style->writing_mode != TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB;
            bool both = tbox_style_is(tokens[0], "both");
            bool x = both || tbox_style_is(tokens[0], "x") ||
                tbox_style_is(tokens[0], vertical_writing ? "block" : "inline");
            bool y = both || tbox_style_is(tokens[0], "y") ||
                tbox_style_is(tokens[0], vertical_writing ? "inline" : "block");
            bool mandatory = n == 2 && tbox_style_is(tokens[1], "mandatory");
            bool strictness = n == 1 || mandatory || tbox_style_is(tokens[1], "proximity");
            if (strictness) {
                tbox_style_scroll_snap_type type = mandatory ? TBOX_STYLE_SCROLL_SNAP_MANDATORY : TBOX_STYLE_SCROLL_SNAP_PROXIMITY;
                if (x) style->scroll_snap_type_x = type;
                if (y) style->scroll_snap_type = type;
            }
        }
    }
    style->scroll_snap_align = style->scroll_snap_align_inline = TBOX_STYLE_SCROLL_SNAP_ALIGN_NONE;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scroll-snap-align"));
    if (decl != NULL) {
        static const tbox_style_keyword aligns[] = {
            {"none", TBOX_STYLE_SCROLL_SNAP_ALIGN_NONE}, {"start", TBOX_STYLE_SCROLL_SNAP_ALIGN_START},
            {"end", TBOX_STYLE_SCROLL_SNAP_ALIGN_END}, {"center", TBOX_STYLE_SCROLL_SNAP_ALIGN_CENTER},
        };
        tbox_string_view tokens[3];
        size_t n = tbox_style_tokens(decl->value, tokens, 3);
        int block, inline_value;
        if ((n == 1 || n == 2) && tbox_style_lookup(tokens[0], aligns, TBOX_STYLE_COUNT(aligns), &block) &&
            tbox_style_lookup(tokens[n - 1], aligns, TBOX_STYLE_COUNT(aligns), &inline_value)) {
            style->scroll_snap_align = (tbox_style_scroll_snap_align)block;
            style->scroll_snap_align_inline = (tbox_style_scroll_snap_align)inline_value;
        }
    }
    decl                           = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scroll-snap-stop"));
    style->scroll_snap_stop_always = decl != NULL && tbox_style_is(decl->value, "always");

    /* resize: none | both | horizontal | vertical | block | inline. */
    static const tbox_style_keyword resizes[] = {
        { "none",       TBOX_STYLE_RESIZE_NONE       },
        { "both",       TBOX_STYLE_RESIZE_BOTH       },
        { "horizontal", TBOX_STYLE_RESIZE_HORIZONTAL },
        { "inline",     TBOX_STYLE_RESIZE_HORIZONTAL },
        { "vertical",   TBOX_STYLE_RESIZE_VERTICAL   },
        { "block",      TBOX_STYLE_RESIZE_VERTICAL   },
    };
    style->resize = TBOX_STYLE_RESIZE_NONE;
    decl          = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("resize"));
    if (decl != NULL && tbox_style_lookup(decl->value, resizes, sizeof(resizes) / sizeof(resizes[0]), &value))
        style->resize = (tbox_style_resize)value;

    /* Physical shorthand axes, with logical aliases mapped by writing mode. */
    static const tbox_style_keyword overscrolls[] = {
        {"auto", TBOX_STYLE_OVERSCROLL_AUTO}, {"contain", TBOX_STYLE_OVERSCROLL_CONTAIN}, {"none", TBOX_STYLE_OVERSCROLL_NONE},
    };
    static const char *const overscroll_names[] = {"overscroll-behavior", "overscroll-behavior-y", "overscroll-behavior-x",
        "overscroll-behavior-block", "overscroll-behavior-inline"};
    const tbox_css_resolved_declaration *overscroll_winners[2] = {NULL, NULL};
    style->overscroll_y = style->overscroll_x = TBOX_STYLE_OVERSCROLL_AUTO;
    for (size_t n = 0; n < TBOX_STYLE_COUNT(overscroll_names); n++) {
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(overscroll_names[n]));
        if (decl == NULL) continue;
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(decl->value, tokens, 3);
        int values[2];
        if (count == 0 || count > (n == 0 ? 2u : 1u) ||
            !tbox_style_lookup(tokens[0], overscrolls, TBOX_STYLE_COUNT(overscrolls), &values[0])) continue;
        values[1] = values[0];
        if (count == 2 && !tbox_style_lookup(tokens[1], overscrolls, TBOX_STYLE_COUNT(overscrolls), &values[1])) continue;
        bool logical_x = style->writing_mode != TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB;
        for (int axis = 0; axis < 2; axis++) {
            bool horizontal = axis != 0;
            if (n != 0 && horizontal != (n == 2 || (n == 3 && logical_x) || (n == 4 && !logical_x))) continue;
            if (tbox_style_claim(decl, &overscroll_winners[axis])) {
                tbox_style_overscroll axis_value = (tbox_style_overscroll)values[n == 0 && !horizontal ? 1 : 0];
                if (horizontal) style->overscroll_x = axis_value;
                else style->overscroll_y = axis_value;
            }
        }
    }

    style->cursor = parent_style != NULL ? parent_style->cursor : TBOX_STYLE_CURSOR_AUTO;
    decl          = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("cursor"));
    if (decl != NULL)
        tbox_style_parse_cursor(decl->value, &style->cursor);

    style->aspect_ratio = 0.0;
    decl                = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("aspect-ratio"));
    if (decl != NULL)
        tbox_style_parse_aspect_ratio(decl->value, &style->aspect_ratio);

    /* line-clamp / -webkit-line-clamp: `none` or a positive integer. The
     * -webkit- form normally needs `display: -webkit-box` too; that
     * display is accepted (as block) for it. */
    style->line_clamp                  = 0;
    static const char *const clamps[2] = { "-webkit-line-clamp", "line-clamp" };
    for (int i = 0; i < 2; i++) {
        decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(clamps[i]));
        int lines;
        if (decl == NULL)
            continue;
        if (tbox_style_is(decl->value, "none"))
            style->line_clamp = 0;
        else if (tbox_style_parse_integer(decl->value, &lines) && lines > 0)
            style->line_clamp = lines;
    }

    style->z_index      = 0;
    style->z_index_auto = true;
    decl                = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("z-index"));
    if (decl != NULL) {
        int z;
        if (tbox_style_parse_integer(decl->value, &z))
            style->z_index = z, style->z_index_auto = false;
    }

    style->text_align_last = parent_style != NULL ? parent_style->text_align_last : TBOX_STYLE_TEXT_ALIGN_LAST_AUTO;
    decl                   = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-align-last"));
    if (decl != NULL && tbox_style_lookup(decl->value, tbox_style_text_align_lasts, TBOX_STYLE_COUNT(tbox_style_text_align_lasts), &value))
        style->text_align_last = (tbox_style_text_align_last)value;

    /* text-justify: none | auto | inter-word | inter-character; spacing
     * goes between words only, so inter-character acts as auto. */
    style->text_justify_none = parent_style != NULL && parent_style->text_justify_none;
    decl                     = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-justify"));
    if (decl != NULL) {
        if (tbox_style_is(decl->value, "none"))
            style->text_justify_none = true;
        else if (tbox_style_is(decl->value, "auto") || tbox_style_is(decl->value, "inter-word") || tbox_style_is(decl->value, "inter-character"))
            style->text_justify_none = false;
    }

    style->empty_cells_hide = parent_style != NULL && parent_style->empty_cells_hide;
    decl                    = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("empty-cells"));
    if (decl != NULL) {
        if (tbox_style_is(decl->value, "hide"))
            style->empty_cells_hide = true;
        else if (tbox_style_is(decl->value, "show"))
            style->empty_cells_hide = false;
    }
    decl                      = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("table-layout"));
    style->table_layout_fixed = decl != NULL && tbox_style_is(decl->value, "fixed");

    tbox_style_resolve_motion(computed, units, style, arena);

    /* translate, rotate, scale and transform make one transform
     * (tbox_style_transform_matrix); none of them inherits. */
    style->translate_x = style->translate_y = (tbox_style_length){ TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 };
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("translate"));
    if (decl != NULL)
        tbox_style_parse_translate(decl->value, units, &style->translate_x, &style->translate_y);
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("rotate"));
    if (decl != NULL)
        tbox_style_parse_rotate(decl->value, units, style->rotate_axis, &style->rotate_angle);
    style->scale[0] = style->scale[1] = 1.0;
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("scale"));
    if (decl != NULL)
        tbox_style_parse_scale(decl->value, units, &style->has_scale, style->scale);
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transform"));
    tbox_style_transform_function functions[TBOX_STYLE_MAX_TRANSFORMS];
    if (decl != NULL && tbox_style_parse_transform(decl->value, units, functions))
        tbox_style_group_set(style, TBOX_STYLE_GROUP_TRANSFORMS, arena, offsetof(tbox_style_transforms, functions), functions, sizeof(functions));
    style->transform_origin[0] = style->transform_origin[1] = (tbox_style_length){ TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 };
    decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transform-origin"));
    if (decl != NULL)
        tbox_style_parse_transform_origin(decl->value, units, style->transform_origin);
}

tbox_style tbox_style_resolve(tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed) {
    return tbox_style_resolve_in_viewport(arena, node, parent_style, computed, 0.0, 0.0);
}

/* The declared (non-keyword) values; tbox_style_resolve_in_viewport adds
 * the CSS-wide keywords on top. */

static void tbox_style_propagate_node_decoration(tbox_style *style, const tbox_html_node *node, const tbox_style *parent) {
    tbox_style_propagate_decoration(style, parent);
    if (node != NULL && node->type == TBOX_HTML_NODE_ELEMENT &&
        tbox_string_view_equal_cstr(node->element.tag_name, "table") &&
        tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS)
        style->decoration_propagated.lines = 0;
}

/* var() substitution first (custom properties come from the cascade like
 * any declaration), then light-dark() by the element's color scheme, then
 * CSS-wide keywords, then the declared values. */
static void tbox_style_resolve_full_base(tbox_style *style, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height, tbox_arena *arena, const tbox_style_font_metrics *metrics, const tbox_style *declared_initial, const tbox_css_rgba *quirks_color) {
    const tbox_style_custom_properties *inherited = parent_style != NULL ? parent_style->custom_properties : NULL;
    bool vars = tbox_style_vars_present(computed), light_dark = tbox_style_light_dark_present(computed);
    if (!vars && !light_dark) {
        tbox_style_resolve_keywords(style, arena, node, parent_style, computed, viewport_width, viewport_height, metrics, declared_initial, quirks_color);
        style->custom_properties = inherited;
        tbox_style_propagate_node_decoration(style, node, parent_style);
        return;
    }
    const tbox_style_custom_properties *own = inherited;
    tbox_css_computed_style substituted     = *computed;
    /* Whether *style already holds the style of `substituted`, computed
     * along the way: computing a whole style is the costly part. */
    bool have_style = false;
    if (vars && !tbox_style_vars_registered_present(computed)) {
        /* Without @property, substitution is plain text: no units needed. */
        substituted = tbox_style_vars_substitute(computed, NULL, inherited, arena, &own, true);
    } else if (vars) {
        tbox_style_resolve_keywords(style, arena, node, parent_style, computed, viewport_width, viewport_height, metrics, declared_initial, quirks_color);
        /* Registered lengths are substituted unzoomed: the property that
         * uses them applies the element's zoom when it parses them. */
        double zoom            = tbox_style_zoom(style);
        tbox_style_units units = { style->font_size / zoom, style->root_font_size, viewport_width, viewport_height, style->direction_rtl, -1.0, -1.0, 1.0, TBOX_STYLE_FRAME_NONE, style->ex_ratio, style->ch_ratio, tbox_style_writing_mode_frame(style->root_writing_mode) };
        substituted = tbox_style_vars_substitute(computed, &units, inherited, arena, &own, true);
        /* A substituted font-size can change the environment of registered
         * em/rem lengths. Recompute those from the original declarations. */
        tbox_style_resolve_keywords(style, arena, node, parent_style, &substituted, viewport_width, viewport_height, metrics, declared_initial, quirks_color);
        have_style       = true;
        double font_zoom = tbox_style_zoom(style);
        if (style->font_size / font_zoom != units.font_size || style->root_font_size != units.root_font_size) {
            units.font_size      = style->font_size / font_zoom;
            units.root_font_size = style->root_font_size;
            substituted          = tbox_style_vars_substitute(computed, &units, inherited, arena, &own, true);
            have_style           = false;
        }
    }
    /* var() may have brought a light-dark() in. */
    if (light_dark || tbox_style_light_dark_present(&substituted)) {
        substituted = tbox_style_light_dark_substitute(&substituted, tbox_style_resolve_color_scheme(&substituted, parent_style), arena);
        have_style  = false;
    }
    if (!have_style)
        tbox_style_resolve_keywords(style, arena, node, parent_style, &substituted, viewport_width, viewport_height, metrics, declared_initial, quirks_color);
    style->custom_properties = own;
    tbox_style_propagate_node_decoration(style, node, parent_style);
}

typedef struct tbox_style_rollback_context {
    const tbox_html_node *node;
    const tbox_style *parent, *initial;
    double width, height;
    tbox_arena *arena;
    const tbox_style_font_metrics *metrics;
    const tbox_css_rgba *quirks_color;
} tbox_style_rollback_context;

static void tbox_style_rollback_resolve(tbox_style *out, const tbox_css_computed_style *computed, const void *userdata) {
    const tbox_style_rollback_context *ctx = userdata;
    tbox_style_resolve_full_base(out, ctx->node, ctx->parent, computed, ctx->width, ctx->height, ctx->arena, ctx->metrics, ctx->initial, ctx->quirks_color);
}

static void tbox_style_blockify(tbox_style *style, const tbox_html_node *node, const tbox_style *parent) {
    if (style->display >= TBOX_STYLE_DISPLAY_TABLE_CAPTION && style->display <= TBOX_STYLE_DISPLAY_TABLE_CELL && tbox_style_html_image_node(node))
        style->display = TBOX_STYLE_DISPLAY_INLINE;
    style->display_before_blockification = style->display;
    style->display_blockified = false;
    if (style->display == TBOX_STYLE_DISPLAY_NONE) return;
    bool item = parent != NULL && (parent->display == TBOX_STYLE_DISPLAY_FLEX || parent->display == TBOX_STYLE_DISPLAY_INLINE_FLEX ||
        parent->display == TBOX_STYLE_DISPLAY_GRID || parent->display == TBOX_STYLE_DISPLAY_INLINE_GRID);
    bool root = node != NULL && node->type == TBOX_HTML_NODE_ELEMENT && node->parent != NULL && node->parent->type == TBOX_HTML_NODE_DOCUMENT &&
        tbox_style_is(node->element.tag_name, "html");
    if (!item && !root && style->float_side == TBOX_STYLE_FLOAT_NONE && style->position != TBOX_STYLE_POSITION_ABSOLUTE && style->position != TBOX_STYLE_POSITION_FIXED) return;
    if (!style->display_table_override && node != NULL && node->type == TBOX_HTML_NODE_ELEMENT && tbox_style_is(node->element.tag_name, "table") &&
        (style->display == TBOX_STYLE_DISPLAY_BLOCK || style->display == TBOX_STYLE_DISPLAY_INLINE_BLOCK)) style->display = TBOX_STYLE_DISPLAY_TABLE;
    style->display_table_override = true;
    switch (style->display) {
    case TBOX_STYLE_DISPLAY_INLINE_TABLE: style->display = TBOX_STYLE_DISPLAY_TABLE; break;
    case TBOX_STYLE_DISPLAY_INLINE_FLEX: style->display = TBOX_STYLE_DISPLAY_FLEX; break;
    case TBOX_STYLE_DISPLAY_INLINE_GRID: style->display = TBOX_STYLE_DISPLAY_GRID; break;
    case TBOX_STYLE_DISPLAY_INLINE_BLOCK:
        style->display_flow_root = false;
        style->display = TBOX_STYLE_DISPLAY_BLOCK;
        break;
    case TBOX_STYLE_DISPLAY_INLINE:
    case TBOX_STYLE_DISPLAY_TABLE_CAPTION:
    case TBOX_STYLE_DISPLAY_TABLE_COLUMN_GROUP:
    case TBOX_STYLE_DISPLAY_TABLE_COLUMN:
    case TBOX_STYLE_DISPLAY_TABLE_ROW_GROUP:
    case TBOX_STYLE_DISPLAY_TABLE_HEADER_GROUP:
    case TBOX_STYLE_DISPLAY_TABLE_FOOTER_GROUP:
    case TBOX_STYLE_DISPLAY_TABLE_ROW:
    case TBOX_STYLE_DISPLAY_TABLE_CELL:
        style->display = TBOX_STYLE_DISPLAY_BLOCK;
        break;
    default: break;
    }
    style->display_blockified = style->display != style->display_before_blockification;
}

static void tbox_style_resolve_full(tbox_style *style, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height, tbox_arena *arena, const tbox_style_font_metrics *metrics, const tbox_style *declared_initial, const tbox_css_rgba *quirks_color) {
    if (node == NULL || node->type != TBOX_HTML_NODE_ELEMENT ||
        !tbox_string_view_equal_cstr(node->element.tag_name, "table") ||
        tbox_html_document_compat_mode(node->owner_document) != TBOX_HTML_QUIRKS) quirks_color = NULL;
    tbox_style_resolve_full_base(style, node, parent_style, computed, viewport_width, viewport_height, arena, metrics, declared_initial, quirks_color);
    tbox_style_rollback_context ctx = {node, parent_style, declared_initial, viewport_width, viewport_height, arena, metrics, quirks_color};
    if (tbox_style_rollbacks_present(computed, parent_style != NULL ? parent_style->custom_properties : NULL, arena))
        tbox_style_rollbacks_apply(style, parent_style, computed, arena, tbox_style_rollback_resolve, &ctx, viewport_width, viewport_height, quirks_color != NULL);
    tbox_style_finish_overflow(style);
    tbox_style_blockify(style, node, parent_style);
}

unsigned int tbox_style_decoration_lines(const tbox_style *style) {
    if (style->text_decoration_lines != 0 || style->text_decoration == TBOX_STYLE_TEXT_DECORATION_NONE)
        return style->text_decoration_lines;
    return style->text_decoration == TBOX_STYLE_TEXT_DECORATION_UNDERLINE ? 1u : style->text_decoration == TBOX_STYLE_TEXT_DECORATION_LINE_THROUGH ? 2u : 4u;
}

void tbox_style_propagate_decoration(tbox_style *style, const tbox_style *parent) {
    style->decoration_propagated.lines = 0;
    bool atomic = style->display == TBOX_STYLE_DISPLAY_INLINE_BLOCK || style->display == TBOX_STYLE_DISPLAY_INLINE_FLEX || style->display == TBOX_STYLE_DISPLAY_INLINE_GRID || style->display == TBOX_STYLE_DISPLAY_INLINE_TABLE;
    if (parent == NULL || atomic || style->float_side != TBOX_STYLE_FLOAT_NONE || style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED)
        return;
    style->decoration_propagated = parent->decoration_propagated;
    unsigned int own = tbox_style_decoration_lines(parent);
    if (own != 0) {
        style->decoration_propagated.lines |= own;
        style->decoration_propagated.style     = parent->text_decoration_style;
        style->decoration_propagated.color     = parent->text_decoration_color;
        style->decoration_propagated.thickness = parent->text_decoration_thickness;
    }
}

tbox_style tbox_style_resolve_in_viewport(tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height) {
    tbox_style style;
    tbox_style_resolve_full(&style, node, parent_style, computed, viewport_width, viewport_height, arena, NULL, NULL, NULL);
    return style;
}

/* `declared_initial`: the style tbox_style_resolve_declared gives an
 * element with nothing declared, for this viewport (NULL: computed here).
 * It is the same for every element, so a tree resolution computes it once. */
static void tbox_style_resolve_keywords(tbox_style *style, tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height, const tbox_style_font_metrics *metrics, const tbox_style *declared_initial, const tbox_css_rgba *quirks_color) {
    if (!tbox_style_keywords_present(computed)) {
        tbox_style_resolve_declared(style, arena, node, parent_style, computed, viewport_width, viewport_height, metrics, quirks_color);
        tbox_style_finish_float(style, parent_style);
        return;
    }
    tbox_css_computed_style stripped = tbox_style_keywords_strip(computed);
    tbox_style_resolve_declared(style, arena, node, parent_style, &stripped, viewport_width, viewport_height, metrics, quirks_color);
    tbox_style initial;
    if (declared_initial != NULL) {
        initial = *declared_initial;
    } else {
        tbox_css_computed_style empty = { NULL, 0, NULL, { 0 } };
        tbox_style_resolve_declared(&initial, arena, NULL, NULL, &empty, viewport_width, viewport_height, NULL, NULL);
    }
    /* CSS initial values the resolved "nothing declared" style doesn't
     * carry: display is `inline` (an undeclared element defaults to block
     * here), border widths are `medium` (stored as 0 while the style is
     * none), and border/outline/decoration colors are currentColor. */
    if (quirks_color != NULL) initial.color = *quirks_color;
    initial.display = TBOX_STYLE_DISPLAY_INLINE;
    for (size_t i = 0; i < 4; i++) {
        initial.border_widths[i] = 3.0;
        initial.border_colors[i] = style->color;
    }
    initial.border_width          = 3.0;
    initial.border_color          = style->color;
    initial.outline_color         = style->color;
    initial.text_decoration_color = style->color;
    tbox_style_keywords_apply(style, parent_style, &initial, computed, arena);
    tbox_style_keywords_release(&stripped);
    tbox_style_finish_float(style, parent_style);
}

/* `container-type` value into *out; false when invalid. */
static bool tbox_style_parse_container_type(tbox_string_view value, tbox_css_container_type *out) {
    value = tbox_string_view_trim_ascii_space(value);
    if (tbox_style_is(value, "normal"))
        *out = TBOX_CSS_CONTAINER_NORMAL;
    else if (tbox_style_is(value, "size"))
        *out = TBOX_CSS_CONTAINER_SIZE;
    else if (tbox_style_is(value, "inline-size"))
        *out = TBOX_CSS_CONTAINER_INLINE_SIZE;
    else
        return false;
    return true;
}

/* `container-name` value (`none` or idents) into `out`, space-separated;
 * false when invalid. */
static bool tbox_style_parse_container_name(tbox_string_view value, char out[64]) {
    tbox_string_view tokens[8];
    size_t count = tbox_style_tokens(value, tokens, 8);
    if (count == 0 || count > 7)
        return false;
    if (count == 1 && tbox_style_is(tokens[0], "none")) {
        out[0] = '\0';
        return true;
    }
    char names[64];
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        tbox_string_view name = tokens[i];
        if (tbox_style_is(name, "none") || tbox_style_is(name, "and") || tbox_style_is(name, "or") || tbox_style_is(name, "not") || tbox_style_is(name, "default"))
            return false;
        for (size_t c = 0; c < name.size; c++) {
            char ch = name.data[c];
            bool ident = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == '_' || (unsigned char)ch >= 0x80 || (c > 0 && ch >= '0' && ch <= '9');
            if (!ident)
                return false;
        }
        if (used + name.size + 2 > sizeof(names))
            break; /* truncated: the later names are dropped */
        if (used > 0)
            names[used++] = ' ';
        memcpy(names + used, name.data, name.size);
        used += name.size;
    }
    names[used] = '\0';
    memcpy(out, names, used + 1);
    return true;
}

/* `container: <name> [/ <type>]` and its longhands, by cascade priority. */
static void tbox_style_resolve_container(const tbox_css_computed_style *computed, tbox_style *style) {
    const tbox_css_resolved_declaration *shorthand = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("container"));
    const tbox_css_resolved_declaration *type      = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("container-type"));
    const tbox_css_resolved_declaration *name      = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("container-name"));
    if (shorthand != NULL) {
        tbox_string_view value = shorthand->value;
        size_t slash = 0;
        while (slash < value.size && value.data[slash] != '/')
            slash++;
        tbox_css_container_type parsed_type = TBOX_CSS_CONTAINER_NORMAL;
        char parsed_name[64];
        bool valid = tbox_style_parse_container_name(tbox_string_view_make(value.data, slash), parsed_name);
        if (valid && slash < value.size)
            valid = tbox_style_parse_container_type(tbox_string_view_make(value.data + slash + 1, value.size - slash - 1), &parsed_type);
        if (valid) {
            if (type == NULL || tbox_css_cascade_priority_compare(shorthand, type) > 0)
                style->container_type = parsed_type;
            if (name == NULL || tbox_css_cascade_priority_compare(shorthand, name) > 0)
                memcpy(style->container_name, parsed_name, sizeof(parsed_name));
        }
    }
    if (type != NULL && (shorthand == NULL || tbox_css_cascade_priority_compare(type, shorthand) > 0))
        tbox_style_parse_container_type(type->value, &style->container_type);
    if (name != NULL && (shorthand == NULL || tbox_css_cascade_priority_compare(name, shorthand) > 0))
        tbox_style_parse_container_name(name->value, style->container_name);
}

/* cq* units of an element: its parent's nearest container per axis --
 * inline-size or size for the inline axis, size for the block axis --
 * once that container has been laid out. */
static void tbox_style_container_units(const tbox_style *parent_style, tbox_style_units *units) {
    if (parent_style == NULL)
        return;
    bool inline_found = false, block_found = false;
    for (const tbox_css_query_container *c = parent_style->query_container; c != NULL && !(inline_found && block_found); c = c->parent) {
        if (!inline_found && c->type != TBOX_CSS_CONTAINER_NORMAL) {
            inline_found            = true;
            units->container_inline = c->width;
        }
        if (!block_found && c->type == TBOX_CSS_CONTAINER_SIZE) {
            block_found            = true;
            units->container_block = c->height;
        }
    }
}

double tbox_style_zoom(const tbox_style *style) {
    return style != NULL && style->zoom > 0.0 ? style->zoom : 1.0;
}

/* `zoom: normal | <number> | <percentage>`, the element's own factor;
 * negative values are invalid and 0 means 1, as in browsers. `reset` is
 * not supported. */
static double tbox_style_resolve_own_zoom(const tbox_css_computed_style *computed) {
    const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("zoom"));
    if (decl == NULL)
        return 1.0;
    tbox_string_view value = tbox_string_view_trim_ascii_space(decl->value);
    double factor;
    if (value.size > 1 && value.data[value.size - 1] == '%' && tbox_style_parse_number(tbox_string_view_make(value.data, value.size - 1), &factor))
        factor /= 100.0;
    else if (!tbox_style_parse_number(value, &factor))
        return 1.0;
    return factor > 0.0 && isfinite(factor) ? factor : 1.0;
}

tbox_style_resize tbox_style_resize_allowed(const tbox_style *style, bool textarea) {
    if (style == NULL || style->display == TBOX_STYLE_DISPLAY_NONE)
        return TBOX_STYLE_RESIZE_NONE;
    if (!textarea && (style->overflow_y == TBOX_STYLE_OVERFLOW_Y_VISIBLE || style->overflow_y == TBOX_STYLE_OVERFLOW_Y_CLIP) &&
        (style->overflow_x == TBOX_STYLE_OVERFLOW_Y_VISIBLE || style->overflow_x == TBOX_STYLE_OVERFLOW_Y_CLIP))
        return TBOX_STYLE_RESIZE_NONE;
    return style->resize;
}

static void tbox_style_resolve_declared(tbox_style *style, tbox_arena *arena, const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_computed_style *computed, double viewport_width, double viewport_height, const tbox_style_font_metrics *metrics, const tbox_css_rgba *quirks_color) {
    /* `node` is used below by width/height's image HTML-attribute
     * fallback (tbox_style_resolve_img_dimension_attribute) -- every other
     * property here is still a pure function of `computed`/`parent_style`,
     * unchanged from v0's original "kept in the signature for per-tag
     * defaults later" stance (see docs/dev/historico.md). */

    /* Zeroed first, so every field this function doesn't set explicitly
     * has a defined (zero) initial value. */
    memset(style, 0, sizeof(*style));

    /* display: v0's initial value is BLOCK, not CSS2.1's spec-correct
     * `inline` -- see the comment on tbox_style.display in style.h. */
    style->display                   = node != NULL && node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_cstr(node->element.tag_name, "svg") ? TBOX_STYLE_DISPLAY_INLINE_BLOCK : TBOX_STYLE_DISPLAY_BLOCK;
    style->overflow_y                = TBOX_STYLE_OVERFLOW_Y_VISIBLE;
    style->box_sizing                = TBOX_STYLE_BOX_SIZING_CONTENT_BOX;
    style->visibility_hidden         = parent_style != NULL && parent_style->visibility_hidden;
    style->visibility_collapse       = parent_style != NULL && parent_style->visibility_collapse;
    style->text_overflow             = TBOX_STYLE_TEXT_OVERFLOW_CLIP;
    style->background_clip           = TBOX_STYLE_BACKGROUND_CLIP_BORDER_BOX;
    style->object_fit                = TBOX_STYLE_OBJECT_FIT_FILL;
    style->image_rendering_pixelated = parent_style != NULL && parent_style->image_rendering_pixelated;

    const tbox_css_resolved_declaration *image_rendering = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("image-rendering"));
    if (image_rendering != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(image_rendering->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("pixelated")) || tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("crisp-edges")))
            style->image_rendering_pixelated = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("auto")))
            style->image_rendering_pixelated = false;
    }

    const tbox_css_resolved_declaration *object_fit = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("object-fit"));
    if (object_fit != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(object_fit->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("contain")))
            style->object_fit = TBOX_STYLE_OBJECT_FIT_CONTAIN;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("cover")))
            style->object_fit = TBOX_STYLE_OBJECT_FIT_COVER;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("none")))
            style->object_fit = TBOX_STYLE_OBJECT_FIT_NONE;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("scale-down")))
            style->object_fit = TBOX_STYLE_OBJECT_FIT_SCALE_DOWN;
    }

    const tbox_css_resolved_declaration *sizing_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("box-sizing"));
    if (sizing_decl != NULL && tbox_string_view_equal_ascii_ci(tbox_string_view_trim_ascii_space(sizing_decl->value), tbox_string_view_from_cstr("border-box")))
        style->box_sizing = TBOX_STYLE_BOX_SIZING_BORDER_BOX;
    const tbox_css_resolved_declaration *visibility_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("visibility"));
    if (visibility_decl != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(visibility_decl->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("hidden")))
            style->visibility_hidden = true, style->visibility_collapse = false;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("collapse")))
            style->visibility_hidden = true, style->visibility_collapse = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("visible")))
            style->visibility_hidden = false, style->visibility_collapse = false;
    }
    /* text-overflow: clip | ellipsis | "<string>"; of a two-value form
     * (left and right ends) only the end one applies, text being LTR. */
    const tbox_css_resolved_declaration *text_overflow_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-overflow"));
    if (text_overflow_decl != NULL) {
        tbox_string_view tokens[2];
        size_t count = tbox_style_tokens(text_overflow_decl->value, tokens, 2);
        if (count > 0) {
            tbox_string_view end = tokens[count - 1];
            if (tbox_style_is(end, "ellipsis")) {
                style->text_overflow = TBOX_STYLE_TEXT_OVERFLOW_ELLIPSIS;
            } else if (end.size >= 2 && (end.data[0] == '"' || end.data[0] == '\'') && end.data[end.size - 1] == end.data[0]) {
                size_t n            = tbox_utf8_copy_truncated(style->text_overflow_string, sizeof(style->text_overflow_string), tbox_string_view_make(end.data + 1, end.size - 2));
                style->text_overflow = n > 0 ? TBOX_STYLE_TEXT_OVERFLOW_ELLIPSIS : TBOX_STYLE_TEXT_OVERFLOW_CLIP;
            }
        }
    }

    /* `overflow` takes one value for both axes or `x y`; `overflow-x`/
     * `overflow-y` compete with it by cascade priority. `scroll` keeps its
     * always-visible bar; clip stays non-scrollable. */
    style->overflow_x                                    = TBOX_STYLE_OVERFLOW_Y_VISIBLE;
    const tbox_css_resolved_declaration *overflow_short = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("overflow"));
    if (overflow_short != NULL) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(overflow_short->value, tokens, 3);
        int x, y;
        if ((count == 1 || count == 2) && tbox_style_lookup(tokens[0], tbox_style_overflows, TBOX_STYLE_COUNT(tbox_style_overflows), &x) && tbox_style_lookup(tokens[count - 1], tbox_style_overflows, TBOX_STYLE_COUNT(tbox_style_overflows), &y)) {
            style->overflow_x = (tbox_style_overflow)x;
            style->overflow_y = (tbox_style_overflow_y)y;
        } else {
            overflow_short = NULL;
        }
    }
    static const char *const overflow_axes[2] = { "overflow-x", "overflow-y" };
    for (int axis = 0; axis < 2; axis++) {
        const tbox_css_resolved_declaration *decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(overflow_axes[axis]));
        int value;
        if (tbox_style_border_longhand_wins(decl, overflow_short) && tbox_style_lookup(decl->value, tbox_style_overflows, TBOX_STYLE_COUNT(tbox_style_overflows), &value)) {
            if (axis == 0)
                style->overflow_x = (tbox_style_overflow)value;
            else
                style->overflow_y = (tbox_style_overflow_y)value;
        }
    }
    style->white_space                                = parent_style != NULL ? parent_style->white_space : TBOX_STYLE_WHITE_SPACE_AUTO;
    const tbox_css_resolved_declaration *white_space = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("white-space"));
    if (white_space == NULL && node != NULL && node->type == TBOX_HTML_NODE_ELEMENT &&
        (tbox_style_is(node->element.tag_name, "td") || tbox_style_is(node->element.tag_name, "th")) &&
        tbox_html_node_get_attribute(node, tbox_string_view_from_cstr("nowrap")) != NULL) {
        tbox_style_length width_hint = tbox_style_cell_dimension_attribute(node, "width");
        style->white_space = tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS && width_hint.kind == TBOX_STYLE_LENGTH_PX ?
            TBOX_STYLE_WHITE_SPACE_NORMAL : TBOX_STYLE_WHITE_SPACE_NOWRAP;
    }
    if (white_space != NULL) {
        static const struct {
            const char *name;
            tbox_style_white_space value;
        } modes[] = {
            { "normal",       TBOX_STYLE_WHITE_SPACE_NORMAL       },
            { "nowrap",       TBOX_STYLE_WHITE_SPACE_NOWRAP       },
            { "pre",          TBOX_STYLE_WHITE_SPACE_PRE          },
            { "pre-wrap",     TBOX_STYLE_WHITE_SPACE_PRE_WRAP     },
            { "pre-line",     TBOX_STYLE_WHITE_SPACE_PRE_LINE     },
            { "break-spaces", TBOX_STYLE_WHITE_SPACE_BREAK_SPACES },
        };
        tbox_string_view value = tbox_string_view_trim_ascii_space(white_space->value);
        for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++)
            if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr(modes[i].name)))
                style->white_space = modes[i].value;
    }
    tbox_style_resolve_white_space_longhands(computed, white_space, parent_style, style);
    style->overflow_wrap_break_word                     = parent_style != NULL && parent_style->overflow_wrap_break_word;
    style->overflow_wrap_anywhere                       = parent_style != NULL && parent_style->overflow_wrap_anywhere;
    const tbox_css_resolved_declaration *overflow_wrap = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("overflow-wrap"));
    tbox_style_claim(tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("word-wrap")), &overflow_wrap);
    if (overflow_wrap != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(overflow_wrap->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("anywhere"))) {
            style->overflow_wrap_break_word = true;
            style->overflow_wrap_anywhere   = true;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("break-word"))) {
            style->overflow_wrap_break_word = true;
            style->overflow_wrap_anywhere   = false;
        } else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("normal"))) {
            style->overflow_wrap_break_word = false;
            style->overflow_wrap_anywhere   = false;
        }
    }
    style->word_break_all      = parent_style != NULL && parent_style->word_break_all;
    style->word_break_keep_all = parent_style != NULL && parent_style->word_break_keep_all;
    /* line-break: anywhere breaks between any two characters; auto, loose,
     * normal and strict only differ for CJK punctuation, so they act alike. */
    style->line_break_anywhere                       = parent_style != NULL && parent_style->line_break_anywhere;
    const tbox_css_resolved_declaration *line_break = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("line-break"));
    if (line_break != NULL) {
        if (tbox_style_is(line_break->value, "anywhere"))
            style->line_break_anywhere = true;
        else if (tbox_style_is(line_break->value, "auto") || tbox_style_is(line_break->value, "loose") || tbox_style_is(line_break->value, "normal") || tbox_style_is(line_break->value, "strict"))
            style->line_break_anywhere = false;
    }
    style->hyphens_none                           = parent_style != NULL && parent_style->hyphens_none;
    const tbox_css_resolved_declaration *hyphens = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("hyphens"));
    if (hyphens == NULL)
        hyphens = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("-webkit-hyphens"));
    if (hyphens != NULL) {
        if (tbox_style_is(hyphens->value, "none"))
            style->hyphens_none = true;
        else if (tbox_style_is(hyphens->value, "manual") || tbox_style_is(hyphens->value, "auto"))
            style->hyphens_none = false;
    }
    /* hyphenate-character: auto | <string>; an empty string also means
     * auto, since "" is how the field spells auto. */
    if (parent_style != NULL)
        memcpy(style->hyphenate_character, parent_style->hyphenate_character, sizeof(style->hyphenate_character));
    else
        style->hyphenate_character[0] = '\0';
    const tbox_css_resolved_declaration *hyphenate = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("hyphenate-character"));
    if (hyphenate != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(hyphenate->value);
        if (tbox_style_is(value, "auto")) {
            style->hyphenate_character[0] = '\0';
        } else if (value.size >= 2 && (value.data[0] == '"' || value.data[0] == '\'') && value.data[value.size - 1] == value.data[0]) {
            tbox_utf8_copy_truncated(style->hyphenate_character, sizeof(style->hyphenate_character), tbox_string_view_make(value.data + 1, value.size - 2));
        }
    }
    const tbox_css_resolved_declaration *word_break = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("word-break"));
    if (word_break != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(word_break->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("break-all")))
            style->word_break_all = true, style->word_break_keep_all = false;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("keep-all")))
            style->word_break_all = false, style->word_break_keep_all = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("normal")) || tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("break-word")))
            style->word_break_all = false, style->word_break_keep_all = false;
    }
    style->text_transform                                = parent_style != NULL ? parent_style->text_transform : TBOX_STYLE_TEXT_TRANSFORM_NONE;
    const tbox_css_resolved_declaration *text_transform = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-transform"));
    if (text_transform != NULL) {
        static const struct {
            const char *name;
            tbox_style_text_transform value;
        } transforms[] = {
            { "none",       TBOX_STYLE_TEXT_TRANSFORM_NONE       },
            { "uppercase",  TBOX_STYLE_TEXT_TRANSFORM_UPPERCASE  },
            { "lowercase",  TBOX_STYLE_TEXT_TRANSFORM_LOWERCASE  },
            { "capitalize", TBOX_STYLE_TEXT_TRANSFORM_CAPITALIZE },
        };
        tbox_string_view value = tbox_string_view_trim_ascii_space(text_transform->value);
        for (size_t i = 0; i < sizeof(transforms) / sizeof(transforms[0]); i++)
            if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr(transforms[i].name)))
                style->text_transform = transforms[i].value;
    }
    style->list_style_type                               = tbox_style_resolve_list_style_type(computed, parent_style != NULL ? parent_style->list_style_type : TBOX_STYLE_LIST_STYLE_AUTO);
    style->markers = parent_style != NULL ? parent_style->markers : NULL;
    if (parent_style != NULL)
        style->counter_styles = parent_style->counter_styles;
    const tbox_css_resolved_declaration *list_type = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style-type"));
    const tbox_css_resolved_declaration *list_short = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("list-style"));
    tbox_string_view custom_type = {0};
    if (tbox_style_border_longhand_wins(list_type, list_short)) custom_type = list_type->value;
    else if (list_short != NULL) {
        tbox_string_view tokens[4];
        size_t count = tbox_style_tokens(list_short->value, tokens, 4);
        for (size_t i = 0; i < count; i++) {
            tbox_style_list_style_type builtin;
            if (!tbox_style_parse_list_style_type(tokens[i], &builtin) && !tbox_style_is(tokens[i], "inside") && !tbox_style_is(tokens[i], "outside") &&
                !(tokens[i].size >= 4 && tbox_string_view_starts_with_ascii_ci(tokens[i], "url("))) custom_type = tokens[i];
        }
    }
    tbox_style_list_style_type builtin_type;
    if (tbox_style_counter_type_valid(custom_type) && !tbox_style_parse_list_style_type(custom_type, &builtin_type)) {
        style->list_style_type = TBOX_STYLE_LIST_STYLE_CUSTOM;
        char custom[sizeof(style->markers->list_style_custom)];
        memcpy(custom, tbox_style_markers_of(style)->list_style_custom, sizeof(custom));
        tbox_utf8_copy_truncated(custom, sizeof(custom), custom_type);
        tbox_style_group_set(style, TBOX_STYLE_GROUP_MARKERS, arena, offsetof(tbox_style_markers, list_style_custom), custom, sizeof(custom));
    }
    style->pointer_events_none                           = parent_style != NULL && parent_style->pointer_events_none;
    const tbox_css_resolved_declaration *pointer_events = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("pointer-events"));
    if (pointer_events != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(pointer_events->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("none")))
            style->pointer_events_none = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("auto")))
            style->pointer_events_none = false;
    }
    const tbox_css_resolved_declaration *display_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("display"));
    style->display_table_override = display_decl != NULL || tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("all")) != NULL;
    if (display_decl != NULL) {
        tbox_style_display parsed;
        if (tbox_style_parse_display(display_decl->value, &parsed)) {
            style->display           = parsed;
            style->display_list_item = tbox_style_is(display_decl->value, "list-item");
            style->display_flow_root = tbox_style_is(display_decl->value, "flow-root") || tbox_style_is(display_decl->value, "block flow-root");
        }
    }

    /* font-size: . Inheritable through the parent's already-resolved
     * value (not re-parsed); falls back to the CSS2.1-ish 16px initial
     * value with no parent -- same default already used by Fonte/Texto
     * since v0. MOVIDO v8: precisa ser calculado antes de
     * width/height/margin/padding/offset, já que `em` nessas propriedades
     *  resolve contra este mesmo `style->font_size`. */
    double parent_font_size        = (parent_style != NULL) ? parent_style->font_size : 16.0;
    /* zoom: the element's own factor times the inherited effective one.
     * Inherited lengths (the parent's font size first) are scaled by the
     * own factor only; absolute units by the effective one (units.zoom). */
    double own_zoom = tbox_style_resolve_own_zoom(computed);
    style->zoom      = tbox_style_zoom(parent_style) * own_zoom;
    parent_font_size *= own_zoom;
    tbox_style_font_shorthand font = tbox_style_parse_font_shorthand(computed);
    tbox_string_view font_storage;
    double root_font_size = parent_style != NULL ? parent_style->root_font_size : 16.0;
    /* direction (inheritable) comes first: the logical properties below
     * map onto physical sides through it. */
    const tbox_css_resolved_declaration *direction = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("direction"));
    /* The HTML `dir` attribute is a user-agent rule, below any CSS. */
    const tbox_html_attribute *dir = node != NULL ? tbox_html_node_get_attribute(node, tbox_string_view_from_cstr("dir")) : NULL;
    if (direction != NULL && (tbox_style_is(direction->value, "rtl") || tbox_style_is(direction->value, "ltr")))
        style->direction_rtl = tbox_style_is(direction->value, "rtl");
    else if (dir != NULL && (tbox_style_is(dir->value, "rtl") || tbox_style_is(dir->value, "ltr")))
        style->direction_rtl = tbox_style_is(dir->value, "rtl");
    else
        style->direction_rtl = parent_style != NULL && parent_style->direction_rtl;
    /* unicode-bidi (not inherited). Below any CSS, the HTML rendering
     * rules: <bdo> overrides (isolating when it has `dir`), <bdi> and
     * `dir=auto` isolate with the direction of their first strong
     * character (plaintext), any other `dir` isolates. */
    const tbox_css_resolved_declaration *unicode_bidi = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("unicode-bidi"));
    static const char *const unicode_bidi_names[]     = { "normal", "embed", "isolate", "bidi-override", "isolate-override", "plaintext" };
    bool unicode_bidi_declared                        = false;
    for (size_t i = 0; unicode_bidi != NULL && i < sizeof(unicode_bidi_names) / sizeof(unicode_bidi_names[0]); i++)
        if (tbox_style_is(unicode_bidi->value, unicode_bidi_names[i])) {
            style->unicode_bidi    = (tbox_style_unicode_bidi)i;
            unicode_bidi_declared = true;
        }
    if (!unicode_bidi_declared) {
        bool element = node != NULL && node->type == TBOX_HTML_NODE_ELEMENT;
        bool dir_set = dir != NULL && (tbox_style_is(dir->value, "rtl") || tbox_style_is(dir->value, "ltr"));
        bool dir_auto = dir != NULL && tbox_style_is(dir->value, "auto");
        if (element && tbox_string_view_equal_cstr(node->element.tag_name, "bdo"))
            style->unicode_bidi = dir_set ? TBOX_STYLE_UNICODE_BIDI_ISOLATE_OVERRIDE : TBOX_STYLE_UNICODE_BIDI_BIDI_OVERRIDE;
        else if (dir_auto || (element && tbox_string_view_equal_cstr(node->element.tag_name, "bdi") && !dir_set))
            style->unicode_bidi = TBOX_STYLE_UNICODE_BIDI_PLAINTEXT;
        else if (dir_set)
            style->unicode_bidi = TBOX_STYLE_UNICODE_BIDI_ISOLATE;
        else
            style->unicode_bidi = TBOX_STYLE_UNICODE_BIDI_NORMAL;
    }
    /* writing-mode and text-orientation (inheritable) come first too:
     * logical sides and sizes follow the frame. */
    style->writing_mode     = parent_style != NULL ? parent_style->writing_mode : TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB;
    style->text_orientation = parent_style != NULL ? parent_style->text_orientation : TBOX_STYLE_TEXT_ORIENTATION_MIXED;
    const tbox_css_resolved_declaration *writing_mode = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("writing-mode"));
    if (writing_mode != NULL) {
        static const tbox_style_keyword modes[] = {
            { "horizontal-tb", TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB },
            { "vertical-rl",   TBOX_STYLE_WRITING_MODE_VERTICAL_RL   },
            { "vertical-lr",   TBOX_STYLE_WRITING_MODE_VERTICAL_LR   },
            { "sideways-rl",   TBOX_STYLE_WRITING_MODE_SIDEWAYS_RL   },
            { "sideways-lr",   TBOX_STYLE_WRITING_MODE_SIDEWAYS_LR   },
            { "lr",            TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB },
            { "lr-tb",         TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB },
            { "rl",            TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB },
            { "rl-tb",         TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB },
            { "tb",            TBOX_STYLE_WRITING_MODE_VERTICAL_RL   },
            { "tb-rl",         TBOX_STYLE_WRITING_MODE_VERTICAL_RL   },
        };
        int mode;
        if (tbox_style_lookup(writing_mode->value, modes, sizeof(modes) / sizeof(modes[0]), &mode))
            style->writing_mode = (tbox_style_writing_mode)mode;
    }
    const tbox_css_resolved_declaration *orientation = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-orientation"));
    if (orientation != NULL) {
        static const tbox_style_keyword orientations[] = {
            { "mixed",          TBOX_STYLE_TEXT_ORIENTATION_MIXED    },
            { "upright",        TBOX_STYLE_TEXT_ORIENTATION_UPRIGHT  },
            { "sideways",       TBOX_STYLE_TEXT_ORIENTATION_SIDEWAYS },
            { "sideways-right", TBOX_STYLE_TEXT_ORIENTATION_SIDEWAYS },
        };
        int value;
        if (tbox_style_lookup(orientation->value, orientations, sizeof(orientations) / sizeof(orientations[0]), &value))
            style->text_orientation = (tbox_style_text_orientation)value;
    }
    const tbox_css_resolved_declaration *combine = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-combine-upright"));
    style->text_combine_upright = false;
    if (combine != NULL && tbox_style_is(combine->value, "all"))
        style->text_combine_upright = true;
    style->root_writing_mode = parent_style != NULL ? parent_style->root_writing_mode : style->writing_mode;
    /* root_font_size is kept unzoomed, so rem follows this element's zoom. */
    tbox_style_units units = { parent_font_size, root_font_size * style->zoom, viewport_width, viewport_height, style->direction_rtl, -1.0, -1.0, style->zoom, tbox_style_writing_mode_frame(style->writing_mode), parent_style != NULL ? parent_style->ex_ratio : 0.0, parent_style != NULL ? parent_style->ch_ratio : 0.0, tbox_style_writing_mode_frame(style->root_writing_mode) };
    tbox_style_container_units(parent_style, &units);
    style->font_size        = tbox_style_resolve_font_size(tbox_style_font_value(computed, &font, "font-size", &font_storage), parent_font_size, &units);
    /* font-synthesis: none | [weight || style || small-caps || position],
     * and its auto | none longhands. Only small-caps and position matter:
     * weight and style are never synthesized. */
    style->font_synthesis_no_small_caps                        = parent_style != NULL && parent_style->font_synthesis_no_small_caps;
    style->font_synthesis_no_position                          = parent_style != NULL && parent_style->font_synthesis_no_position;
    const tbox_css_resolved_declaration *synthesis_winners[2] = { NULL, NULL };
    const tbox_css_resolved_declaration *synthesis            = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("font-synthesis"));
    if (synthesis != NULL) {
        tbox_string_view tokens[5];
        size_t count   = tbox_style_tokens(synthesis->value, tokens, 5);
        bool listed[2] = { false, false }, valid = count >= 1 && count <= 4;
        for (size_t t = 0; t < count && valid; t++) {
            if (tbox_style_is(tokens[t], "small-caps"))
                listed[0] = true;
            else if (tbox_style_is(tokens[t], "position"))
                listed[1] = true;
            else
                valid = (count == 1 && tbox_style_is(tokens[t], "none")) || tbox_style_is(tokens[t], "weight") || tbox_style_is(tokens[t], "style");
        }
        if (valid && tbox_style_claim(synthesis, &synthesis_winners[0]))
            style->font_synthesis_no_small_caps = !listed[0];
        if (valid && tbox_style_claim(synthesis, &synthesis_winners[1]))
            style->font_synthesis_no_position = !listed[1];
    }
    static const char *const synthesis_longhands[2] = { "font-synthesis-small-caps", "font-synthesis-position" };
    for (size_t i = 0; i < 2; i++) {
        synthesis = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(synthesis_longhands[i]));
        if (synthesis == NULL || !(tbox_style_is(synthesis->value, "auto") || tbox_style_is(synthesis->value, "none")) || !tbox_style_claim(synthesis, &synthesis_winners[i]))
            continue;
        bool off = tbox_style_is(synthesis->value, "none");
        if (i == 0)
            style->font_synthesis_no_small_caps = off;
        else
            style->font_synthesis_no_position = off;
    }

    /* font-variant-position: normal | sub | super, synthesized -- the size
     * shrinks only where the value changes, so nesting doesn't compound. */
    tbox_style_resolve_opentype(computed, parent_style, font.decl, font.variant, style, arena);
    if (style->font_variant_position != TBOX_STYLE_FONT_VARIANT_POSITION_NORMAL && !style->font_synthesis_no_position && style->font_variant_position != (parent_style != NULL ? parent_style->font_variant_position : TBOX_STYLE_FONT_VARIANT_POSITION_NORMAL))
        style->font_size /= 1.2;
    style->root_font_size                                 = parent_style != NULL ? parent_style->root_font_size : style->font_size / style->zoom;
    units.font_size                                      = style->font_size;
    /* font-family: . Same inheritance mechanism as `text-align`/
     * `font-weight` -- a recognized declaration wins (the whole list,
     * names unquoted -- see tbox_style_parse_font_family); otherwise inherits the parent's
     * already-resolved value; otherwise falls back to the initial value ""
     * (no override) with no parent. Resolved before any other length, since
     * ex and ch depend on the face it picks. */
    const tbox_string_view *family_value = tbox_style_font_value(computed, &font, "font-family", &font_storage);
    char parsed_font_family[sizeof(style->font_family)];
    if (family_value != NULL && tbox_style_parse_font_family(*family_value, parsed_font_family, sizeof(parsed_font_family))) {
        memcpy(style->font_family, parsed_font_family, sizeof(style->font_family));
    } else if (parent_style != NULL) {
        memcpy(style->font_family, parent_style->font_family, sizeof(style->font_family));
    } else {
        style->font_family[0] = '\0';
    }
    /* As in browsers, the generic monospace family has its own medium
     * (13px against 16px). A font size derived from a keyword (the initial
     * medium, small, ... and em/%/larger/smaller of such a size) follows the
     * family's medium: <pre> and <code> come out at 13px, nested ones don't
     * shrink again, and a `font: 16px monospace` stays at 16px. */
    {
        const tbox_string_view *size_value = tbox_style_font_value(computed, &font, "font-size", &font_storage);
        int kind              = size_value != NULL ? tbox_style_font_size_kind(*size_value) : 2;
        bool parent_keyword   = parent_style == NULL || parent_style->font_size_keyword;
        style->font_size_keyword = kind == 1 || (kind == 2 && parent_keyword);
        double ratio          = strcmp(style->font_family, "monospace") == 0 ? 13.0 / 16.0 : 1.0;
        double parent_ratio   = parent_style != NULL && strcmp(parent_style->font_family, "monospace") == 0 ? 13.0 / 16.0 : 1.0;
        double scale          = kind == 1 ? ratio : style->font_size_keyword ? ratio / parent_ratio : 1.0;
        if (scale != 1.0) {
            style->font_size *= scale;
            units.font_size = style->font_size;
        }
    }
    /* ex/ch ratios: inherited along with the family, measured where it
     * changes (or at the root). font-size above used the parent's. */
    style->ex_ratio = parent_style != NULL ? parent_style->ex_ratio : 0.0;
    style->ch_ratio = parent_style != NULL ? parent_style->ch_ratio : 0.0;
    if (metrics != NULL && metrics->measure != NULL && (parent_style == NULL || strcmp(style->font_family, parent_style->font_family) != 0)) {
        double ex = 0.0, ch = 0.0;
        if (metrics->measure(metrics->userdata, style->font_family, &ex, &ch) && ex > 0.0 && ch > 0.0) {
            style->ex_ratio = ex;
            style->ch_ratio = ch;
        }
    }
    units.ex_ratio = style->ex_ratio;
    units.ch_ratio = style->ch_ratio;
    style->object_position[0]                             = (tbox_style_length){ TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 };
    style->object_position[1]                             = (tbox_style_length){ TBOX_STYLE_LENGTH_PERCENT, 50.0, 0.0, 0, 0.0, 0.0 };
    const tbox_css_resolved_declaration *object_position = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("object-position"));
    if (object_position != NULL)
        tbox_style_parse_object_position(object_position->value, &units, style->object_position);
    style->line_height_kind                    = parent_style != NULL ? parent_style->line_height_kind : TBOX_STYLE_LINE_HEIGHT_NORMAL;
    style->line_height_value                   = parent_style != NULL ? parent_style->line_height_value * (style->line_height_kind == TBOX_STYLE_LINE_HEIGHT_PX ? own_zoom : 1.0) : 0.0;
    const tbox_string_view *line_height_value = tbox_style_font_value(computed, &font, "line-height", &font_storage);
    if (line_height_value != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(*line_height_value);
        double multiplier;
        tbox_style_length length = { TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
        bool has_length          = tbox_style_parse_spacing_length(value, &units, &length);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("normal"))) {
            style->line_height_kind  = TBOX_STYLE_LINE_HEIGHT_NORMAL;
            style->line_height_value = 0.0;
        } else if (tbox_style_parse_number(value, &multiplier) && multiplier >= 0.0) {
            style->line_height_kind  = TBOX_STYLE_LINE_HEIGHT_NUMBER;
            style->line_height_value = multiplier;
        } else if (has_length && length.kind == TBOX_STYLE_LENGTH_PX && length.value >= 0.0) {
            style->line_height_kind  = TBOX_STYLE_LINE_HEIGHT_PX;
            style->line_height_value = length.value;
        } else if (has_length && length.kind == TBOX_STYLE_LENGTH_PERCENT && length.value >= 0.0) {
            style->line_height_kind  = TBOX_STYLE_LINE_HEIGHT_PX;
            style->line_height_value = style->font_size * length.value / 100.0;
        }
    }
    style->letter_spacing                                     = parent_style != NULL ? parent_style->letter_spacing * own_zoom : 0.0;
    const tbox_css_resolved_declaration *letter_spacing_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("letter-spacing"));
    if (letter_spacing_decl != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(letter_spacing_decl->value);
        tbox_style_length length;
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("normal")))
            style->letter_spacing = 0.0;
        else if (tbox_style_parse_spacing_length(value, &units, &length) && length.kind == TBOX_STYLE_LENGTH_PX)
            style->letter_spacing = length.value;
    }

    /* inline-size is the width in horizontal writing, the height in vertical. */
    bool vertical    = units.frame != TBOX_STYLE_FRAME_NONE;
    style->width      = tbox_style_resolve_logical_size(computed, "width", vertical ? "block-size" : "inline-size", &units, false, &style->width_keyword);
    style->height     = tbox_style_resolve_logical_size(computed, "height", vertical ? "inline-size" : "block-size", &units, false, &style->height_keyword);
    style->min_width  = tbox_style_resolve_logical_size(computed, "min-width", vertical ? "min-block-size" : "min-inline-size", &units, true, NULL);
    style->max_width  = tbox_style_resolve_logical_size(computed, "max-width", vertical ? "max-block-size" : "max-inline-size", &units, true, NULL);
    style->min_height = tbox_style_resolve_logical_size(computed, "min-height", vertical ? "min-inline-size" : "min-block-size", &units, true, NULL);
    style->max_height = tbox_style_resolve_logical_size(computed, "max-height", vertical ? "max-inline-size" : "max-block-size", &units, true, NULL);
    if (tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("width")) == NULL &&
        tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(vertical ? "block-size" : "inline-size")) == NULL) {
        tbox_style_length hint = tbox_style_cell_dimension_attribute(node, "width");
        if (hint.kind != TBOX_STYLE_LENGTH_AUTO) {
            style->width = hint;
            if (hint.kind == TBOX_STYLE_LENGTH_PX) style->width.value *= style->zoom;
        }
    }
    if (tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("height")) == NULL &&
        tbox_css_computed_style_find(computed, tbox_string_view_from_cstr(vertical ? "inline-size" : "block-size")) == NULL) {
        tbox_style_length hint = tbox_style_cell_dimension_attribute(node, "height");
        if (hint.kind != TBOX_STYLE_LENGTH_AUTO) {
            style->height = hint;
            if (hint.kind == TBOX_STYLE_LENGTH_PX) style->height.value *= style->zoom;
        }
    }
    if (style->width.kind == TBOX_STYLE_LENGTH_AUTO) {
        style->width = tbox_style_resolve_img_dimension_attribute(node, "width");
        style->width.value *= style->zoom;
    }
    if (style->height.kind == TBOX_STYLE_LENGTH_AUTO) {
        style->height = tbox_style_resolve_img_dimension_attribute(node, "height");
        style->height.value *= style->zoom;
    }

    for (int i = 0; i < 4; i++) {
        style->margin[i].kind   = TBOX_STYLE_LENGTH_PX;
        style->margin[i].value  = 0.0;
        style->padding[i].kind  = TBOX_STYLE_LENGTH_PX;
        style->padding[i].value = 0.0;
    }
    static const char *const margin_sides[4]  = { "margin-top", "margin-right", "margin-bottom", "margin-left" };
    static const char *const padding_sides[4] = { "padding-top", "padding-right", "padding-bottom", "padding-left" };
    tbox_style_resolve_box_edges(computed, "margin", margin_sides, &units, true, style->margin);
    tbox_style_resolve_box_edges(computed, "padding", padding_sides, &units, false, style->padding);
    tbox_style_scroll_spacing scroll = tbox_style_scroll_spacing_initial;
    static const char *const scroll_margin_sides[4]  = { "scroll-margin-top", "scroll-margin-right", "scroll-margin-bottom", "scroll-margin-left" };
    static const char *const scroll_padding_sides[4] = { "scroll-padding-top", "scroll-padding-right", "scroll-padding-bottom", "scroll-padding-left" };
    tbox_style_resolve_box_edges(computed, "scroll-margin", scroll_margin_sides, &units, false, scroll.scroll_margin);
    tbox_style_resolve_box_edges(computed, "scroll-padding", scroll_padding_sides, &units, true, scroll.scroll_padding);
    bool scroll_declared = false;
    for (int i = 0; i < 4; i++)
        scroll_declared = scroll_declared || !tbox_style_length_same(scroll.scroll_margin[i], tbox_style_scroll_spacing_initial.scroll_margin[i]) ||
                          !tbox_style_length_same(scroll.scroll_padding[i], tbox_style_scroll_spacing_initial.scroll_padding[i]);
    style->scroll_spacing = scroll_declared ? tbox_style_group_copy(arena, &scroll, sizeof(scroll)) : NULL;
    style->text_indent = parent_style != NULL ? parent_style->text_indent : (tbox_style_length){ TBOX_STYLE_LENGTH_PX, 0.0, 0.0, 0, 0.0, 0.0 };
    if (style->text_indent.kind == TBOX_STYLE_LENGTH_PX)
        style->text_indent.value *= own_zoom;
    else
        style->text_indent.px_offset *= own_zoom;
    /* text-indent: <length-percentage> && hanging? && each-line? */
    style->text_indent_hanging                        = parent_style != NULL && parent_style->text_indent_hanging;
    style->text_indent_each_line                      = parent_style != NULL && parent_style->text_indent_each_line;
    const tbox_css_resolved_declaration *indent_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-indent"));
    if (indent_decl != NULL) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(indent_decl->value, tokens, 3);
        tbox_style_length indent;
        bool have_length = false, hanging = false, each_line = false, valid = count > 0;
        for (size_t i = 0; i < count && valid; i++) {
            if (tbox_style_is(tokens[i], "hanging") && !hanging)
                hanging = true;
            else if (tbox_style_is(tokens[i], "each-line") && !each_line)
                each_line = true;
            else if (!have_length && tbox_style_parse_spacing_length(tokens[i], &units, &indent) && indent.kind != TBOX_STYLE_LENGTH_AUTO)
                have_length = true;
            else
                valid = false;
        }
        if (valid && have_length) {
            style->text_indent           = indent;
            style->text_indent_hanging   = hanging;
            style->text_indent_each_line = each_line;
        }
    }
    style->word_spacing                                     = parent_style != NULL ? parent_style->word_spacing * own_zoom : 0.0;
    const tbox_css_resolved_declaration *word_spacing_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("word-spacing"));
    if (word_spacing_decl != NULL) {
        tbox_style_length spacing;
        if (tbox_style_parse_spacing_length(tbox_string_view_trim_ascii_space(word_spacing_decl->value), &units, &spacing) && spacing.kind == TBOX_STYLE_LENGTH_PX)
            style->word_spacing = spacing.value;
        else if (tbox_string_view_equal_ascii_ci(tbox_string_view_trim_ascii_space(word_spacing_decl->value), tbox_string_view_from_cstr("normal")))
            style->word_spacing = 0.0;
    }

    /* color: inheritable. Falls back to the parent's resolved color when
     * undeclared/unparsable and there is a parent, otherwise to opaque
     * black (CSS2.1 leaves color's initial value UA-defined; black is the
     * conventional choice). */
    const tbox_css_resolved_declaration *color_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("color"));
    tbox_css_rgba color;
    if (color_decl == NULL && quirks_color != NULL) {
        style->color = *quirks_color;
    } else if (color_decl != NULL && tbox_css_color_parse(color_decl->value, &color)) {
        style->color = color;
    } else if (parent_style != NULL) {
        style->color = parent_style->color;
    } else {
        style->color.r = 0;
        style->color.g = 0;
        style->color.b = 0;
        style->color.a = 255;
    }

    /* background and its longhands: not inheritable; initial value is a
     * transparent color and no image. */
    tbox_style_resolve_background(computed, &units, style, arena);

    /* font-weight: numeric, inheritable; bolder/lighter are relative to
     * the inherited weight. font_weight_bold keeps the two-face view. */
    const tbox_string_view *weight_value = tbox_style_font_value(computed, &font, "font-weight", &font_storage);
    int inherited_weight                 = parent_style == NULL ? 400 : parent_style->font_weight > 0 ? parent_style->font_weight : parent_style->font_weight_bold ? 700 : 400;
    style->font_weight                    = inherited_weight;
    if (weight_value != NULL)
        tbox_style_parse_font_weight(*weight_value, inherited_weight, &style->font_weight);
    style->font_weight_bold = style->font_weight >= 600;

    style->font_stretch                    = parent_style != NULL && parent_style->font_stretch > 0.0 ? parent_style->font_stretch : 100.0;
    const tbox_string_view *stretch_value = tbox_style_font_value(computed, &font, "font-stretch", &font_storage);
    if (stretch_value != NULL)
        tbox_style_parse_font_stretch(*stretch_value, &style->font_stretch);
    style->font_kerning_none                      = parent_style != NULL && parent_style->font_kerning_none;
    const tbox_css_resolved_declaration *kerning = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("font-kerning"));
    if (kerning != NULL) {
        if (tbox_style_is(kerning->value, "none"))
            style->font_kerning_none = true;
        else if (tbox_style_is(kerning->value, "auto") || tbox_style_is(kerning->value, "normal"))
            style->font_kerning_none = false;
    }
    /* font-size-adjust: none | from-font | [ex-height]? <number>. Only the
     * ex-height metric is supported; from-font keeps the used font's own
     * aspect, i.e. no adjustment (an element has a single font here). */
    style->font_size_adjust                           = parent_style != NULL ? parent_style->font_size_adjust : 0.0;
    const tbox_css_resolved_declaration *size_adjust = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("font-size-adjust"));
    if (size_adjust != NULL) {
        tbox_string_view tokens[3];
        size_t count = tbox_style_tokens(size_adjust->value, tokens, 3);
        double number;
        if (count == 1 && (tbox_style_is(tokens[0], "none") || tbox_style_is(tokens[0], "from-font")))
            style->font_size_adjust = 0.0;
        else if ((count == 1 || (count == 2 && tbox_style_is(tokens[0], "ex-height"))) && tbox_style_parse_number(tokens[count - 1], &number) && number >= 0.0)
            style->font_size_adjust = number;
    }
    /* border: . Not inheritable -- always cascade-or-initial. Each
     * side's width/style/color takes the winning declaration among `border`,
     * `border-<side>`, the 1-4 value `border-width/-style/-color` and the
     * `border-<side>-width/-style/-color` longhands. */
    tbox_style_resolve_border_sides(computed, &units, style->color, style->border_widths, style->border_styles, style->border_colors);
    style->border_per_side = false;
    for (size_t i = 1; i < 4; i++) {
        if (style->border_widths[i] != style->border_widths[0] || style->border_styles[i] != style->border_styles[0] || !tbox_style_rgba_equal(style->border_colors[i], style->border_colors[0]))
            style->border_per_side = true;
    }
    style->border_width = style->border_widths[0];
    style->border_style = style->border_styles[0];
    style->border_color = style->border_colors[0];

    style->outline_width = 3.0;
    style->outline_style = TBOX_STYLE_BORDER_STYLE_NONE;
    style->outline_color = style->color;
    tbox_style_resolve_border(computed, "outline", false, &units, style->color, &style->outline_width, &style->outline_style, &style->outline_color);
    const tbox_css_resolved_declaration *outline       = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("outline"));
    const tbox_css_resolved_declaration *outline_width = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("outline-width"));
    if (tbox_style_border_longhand_wins(outline_width, outline)) {
        double parsed;
        if (tbox_style_parse_border_width(outline_width->value, &units, &parsed))
            style->outline_width = parsed;
    }
    const tbox_css_resolved_declaration *outline_style = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("outline-style"));
    if (tbox_style_border_longhand_wins(outline_style, outline)) {
        tbox_style_border_style parsed;
        if (tbox_style_parse_border_style(outline_style->value, false, &parsed))
            style->outline_style = parsed;
    }
    const tbox_css_resolved_declaration *outline_color = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("outline-color"));
    if (tbox_style_border_longhand_wins(outline_color, outline)) {
        tbox_css_rgba parsed;
        if (tbox_style_parse_edge_color(outline_color->value, style->color, &parsed))
            style->outline_color = parsed;
    }
    style->outline_offset                                = 0.0;
    const tbox_css_resolved_declaration *outline_offset = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("outline-offset"));
    if (outline_offset != NULL) {
        tbox_style_length parsed;
        if (tbox_style_parse_spacing_length(tbox_string_view_trim_ascii_space(outline_offset->value), &units, &parsed) && parsed.kind == TBOX_STYLE_LENGTH_PX)
            style->outline_offset = parsed.value;
    }

    /* position + offsets: . Not inheritable. */
    style->position                           = tbox_style_resolve_position(computed);
    static const char *const offset_sides[4] = { "top", "right", "bottom", "left" };
    for (int i = 0; i < 4; i++)
        style->offset[i] = (tbox_style_length){ TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    tbox_style_resolve_box_edges(computed, "inset", offset_sides, &units, true, style->offset);

    /* text-align: . Same inheritance mechanism as `font-weight`
     * above -- a recognized declaration wins; otherwise inherits the
     * parent's already-resolved value; otherwise falls back to the initial
     * value LEFT with no parent. */
    const tbox_css_resolved_declaration *text_align_decl = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-align"));
    tbox_style_text_align parsed_text_align;
    /* `start`/`end` (and the initial `start`) stay relative to the
     * direction through inheritance: a child with the other direction
     * resolves them again. */
    if (text_align_decl != NULL && tbox_style_parse_text_align(text_align_decl->value, &parsed_text_align)) {
        tbox_string_view value   = tbox_string_view_trim_ascii_space(text_align_decl->value);
        style->text_align_logical = tbox_style_is(value, "start") ? 1 : tbox_style_is(value, "end") ? 2 : 0;
        style->text_align         = parsed_text_align;
    } else if (parent_style != NULL) {
        style->text_align         = parent_style->text_align;
        style->text_align_logical = parent_style->text_align_logical;
    } else {
        style->text_align_logical = 1;
    }
    if (style->text_align_logical != 0)
        style->text_align = (style->text_align_logical == 1) != style->direction_rtl ? TBOX_STYLE_TEXT_ALIGN_LEFT : TBOX_STYLE_TEXT_ALIGN_RIGHT;

    /* An explicit normal value resets inherited italic text. */
    const tbox_string_view *font_style_value = tbox_style_font_value(computed, &font, "font-style", &font_storage);
    style->font_italic                        = parent_style != NULL && parent_style->font_italic;
    if (font_style_value != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(*font_style_value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("italic")) || tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("oblique")))
            style->font_italic = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("normal")))
            style->font_italic = false;
    }

    /* text-decoration / vertical-align: . Neither inherits --
     * always cascade-or-initial, same posture as background-color/border. */
    style->text_decoration           = TBOX_STYLE_TEXT_DECORATION_NONE;
    style->text_decoration_lines     = 0;
    style->text_decoration_style     = TBOX_STYLE_BORDER_STYLE_SOLID;
    style->text_decoration_color     = style->color;
    style->text_decoration_thickness = 1.0;
    tbox_style_resolve_text_decoration(computed, &units, style->color, &style->text_decoration, &style->text_decoration_lines, &style->text_decoration_style, &style->text_decoration_color, &style->text_decoration_thickness);
    const tbox_css_resolved_declaration *decoration      = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-decoration"));
    const tbox_css_resolved_declaration *decoration_line = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-decoration-line"));
    if (tbox_style_border_longhand_wins(decoration_line, decoration)) {
        unsigned int parsed;
        if (tbox_style_parse_decoration_lines(decoration_line->value, &parsed)) {
            style->text_decoration_lines = parsed;
            style->text_decoration       = (parsed & 1u) ? TBOX_STYLE_TEXT_DECORATION_UNDERLINE : (parsed & 2u) ? TBOX_STYLE_TEXT_DECORATION_LINE_THROUGH : (parsed & 4u) ? TBOX_STYLE_TEXT_DECORATION_OVERLINE : TBOX_STYLE_TEXT_DECORATION_NONE;
        }
    }
    const tbox_css_resolved_declaration *decoration_style = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-decoration-style"));
    if (tbox_style_border_longhand_wins(decoration_style, decoration)) {
        tbox_style_border_style parsed;
        if (tbox_style_parse_decoration_style(tbox_string_view_trim_ascii_space(decoration_style->value), &parsed))
            style->text_decoration_style = parsed;
    }
    const tbox_css_resolved_declaration *decoration_color = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-decoration-color"));
    if (tbox_style_border_longhand_wins(decoration_color, decoration)) {
        tbox_css_rgba parsed;
        if (tbox_style_parse_edge_color(decoration_color->value, style->color, &parsed))
            style->text_decoration_color = parsed;
    }
    const tbox_css_resolved_declaration *decoration_thickness = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-decoration-thickness"));
    if (tbox_style_border_longhand_wins(decoration_thickness, decoration)) {
        double parsed;
        if (tbox_style_parse_decoration_thickness(decoration_thickness->value, &units, &parsed))
            style->text_decoration_thickness = parsed;
    }
    /* text-underline-offset: inheritable; `auto` keeps the default
     * position, a percentage is relative to the element's font size. */
    style->text_underline_offset                           = parent_style != NULL ? parent_style->text_underline_offset : (tbox_style_length){ TBOX_STYLE_LENGTH_AUTO, 0.0, 0.0, 0, 0.0, 0.0 };
    const tbox_css_resolved_declaration *underline_offset = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-underline-offset"));
    if (underline_offset != NULL) {
        tbox_style_length parsed;
        if (tbox_style_parse_spacing_length(tbox_string_view_trim_ascii_space(underline_offset->value), &units, &parsed)) {
            if (parsed.kind == TBOX_STYLE_LENGTH_PERCENT)
                parsed = (tbox_style_length){ TBOX_STYLE_LENGTH_PX, style->font_size * parsed.value / 100.0, 0.0, 0, 0.0, 0.0 };
            style->text_underline_offset = parsed;
        }
    }
    style->text_underline_position_under                     = parent_style != NULL && parent_style->text_underline_position_under;
    const tbox_css_resolved_declaration *underline_position = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-underline-position"));
    if (underline_position != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(underline_position->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("under")))
            style->text_underline_position_under = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("auto")))
            style->text_underline_position_under = false;
    }
    tbox_style_resolve_text_emphasis(computed, parent_style, style);
    tbox_style_resolve_paint(computed, parent_style, &units, style, arena);
    tbox_style_resolve_svg(computed, parent_style, &units, style, arena);
    if (tbox_svg_is_element(node)) {
        if ((tbox_svg_tag(node, "svg") || tbox_svg_tag(node, "symbol")) &&
            tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("overflow")) == NULL &&
            tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("overflow-x")) == NULL &&
            tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("overflow-y")) == NULL)
            style->overflow_x = style->overflow_y = TBOX_STYLE_OVERFLOW_Y_HIDDEN;
    }

    style->vertical_align = tbox_style_resolve_vertical_align(computed, &units, &style->vertical_align_length);
    /* Synthesized font-variant-position moves glyphs only: atomic inlines
     * (inline-block, inline-flex, images) keep their baseline. */
    bool atomic_inline = style->display == TBOX_STYLE_DISPLAY_INLINE_BLOCK || style->display == TBOX_STYLE_DISPLAY_INLINE_FLEX || style->display == TBOX_STYLE_DISPLAY_INLINE_GRID || style->display == TBOX_STYLE_DISPLAY_INLINE_TABLE || (node != NULL && node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_ascii_ci(node->element.tag_name, tbox_string_view_from_cstr("img")));
    if (style->vertical_align == TBOX_STYLE_VERTICAL_ALIGN_BASELINE && style->font_variant_position != TBOX_STYLE_FONT_VARIANT_POSITION_NORMAL && !style->font_synthesis_no_position && !atomic_inline)
        style->vertical_align = style->font_variant_position == TBOX_STYLE_FONT_VARIANT_POSITION_SUB ? TBOX_STYLE_VERTICAL_ALIGN_SUB : TBOX_STYLE_VERTICAL_ALIGN_SUPER;
    const tbox_css_resolved_declaration *caption_side = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("caption-side"));
    style->caption_side                                = parent_style != NULL ? parent_style->caption_side : TBOX_STYLE_CAPTION_TOP;
    if (caption_side != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(caption_side->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("bottom")))
            style->caption_side = TBOX_STYLE_CAPTION_BOTTOM;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("top")))
            style->caption_side = TBOX_STYLE_CAPTION_TOP;
    }
    const tbox_css_resolved_declaration *collapse = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("border-collapse"));
    style->border_collapse                         = parent_style != NULL && parent_style->border_collapse;
    if (collapse != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(collapse->value);
        if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("collapse")))
            style->border_collapse = true;
        else if (tbox_string_view_equal_ascii_ci(value, tbox_string_view_from_cstr("separate")))
            style->border_collapse = false;
    }
    style->border_spacing_x                       = parent_style != NULL ? parent_style->border_spacing_x : 0.0;
    style->border_spacing_y                       = parent_style != NULL ? parent_style->border_spacing_y : 0.0;
    const tbox_css_resolved_declaration *spacing = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("border-spacing"));
    if (spacing != NULL) {
        tbox_string_view raw = tbox_string_view_trim_ascii_space(spacing->value);
        size_t split         = 0;
        while (split < raw.size && !tbox_ascii_is_space(raw.data[split]))
            split++;
        tbox_style_length first, second;
        if (tbox_style_parse_spacing_length(tbox_string_view_make(raw.data, split), &units, &first) && first.kind == TBOX_STYLE_LENGTH_PX && first.value >= 0.0) {
            tbox_string_view rest = split < raw.size ? tbox_string_view_trim_ascii_space(tbox_string_view_make(raw.data + split, raw.size - split)) : tbox_string_view_make(NULL, 0);
            if (rest.size == 0 || (tbox_style_parse_spacing_length(rest, &units, &second) && second.kind == TBOX_STYLE_LENGTH_PX && second.value >= 0.0)) {
                style->border_spacing_x = first.value;
                style->border_spacing_y = rest.size == 0 ? first.value : second.value;
            }
        }
    }

    /* border-radius / box-shadow: NOVO (visual fidelity). Neither inherits
     * -- always cascade-or-initial, same posture as border/background-color
     * above. */
    tbox_style_resolve_border_radius(computed, &units, style->border_radius_corners, style->border_radius_percent, style->border_radius_vertical, style->border_radius_vertical_percent);
    style->border_radius = style->border_radius_corners[0] == style->border_radius_corners[1] && style->border_radius_corners[0] == style->border_radius_corners[2] && style->border_radius_corners[0] == style->border_radius_corners[3] ? style->border_radius_corners[0] : 0.0;

    /* box-shadow: a list, first entry on top; the single fields mirror the
     * first entry. Not inheritable. */
    const tbox_css_resolved_declaration *box_shadow = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("box-shadow"));
    if (box_shadow != NULL)
        tbox_style_parse_shadow_list(box_shadow->value, &units, style->color, 4, true, style->box_shadows, &style->box_shadow_count);
    if (style->box_shadow_count > 0) {
        style->box_shadow_offset_x = style->box_shadows[0].offset_x;
        style->box_shadow_offset_y = style->box_shadows[0].offset_y;
        style->box_shadow_blur     = style->box_shadows[0].blur;
        style->box_shadow_spread   = style->box_shadows[0].spread;
        style->box_shadow_color    = style->box_shadows[0].color;
        style->box_shadow_inset    = style->box_shadows[0].inset;
    }

    /* text-shadow: inheritable, so an explicit `none` is what resets it. */
    if (parent_style != NULL) {
        memcpy(style->text_shadows, parent_style->text_shadows, sizeof(style->text_shadows));
        style->text_shadow_count = parent_style->text_shadow_count;
        if (style->text_shadow_count == 0 && parent_style->text_shadow_color.a > 0) {
            style->text_shadows[0]   = (tbox_style_shadow){ parent_style->text_shadow_offset_x, parent_style->text_shadow_offset_y, parent_style->text_shadow_blur, 0.0, parent_style->text_shadow_color, false };
            style->text_shadow_count = 1;
        }
    }
    const tbox_css_resolved_declaration *text_shadow = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("text-shadow"));
    if (text_shadow != NULL)
        tbox_style_parse_shadow_list(text_shadow->value, &units, style->color, 3, false, style->text_shadows, &style->text_shadow_count);
    if (style->text_shadow_count > 0) {
        style->text_shadow_offset_x = style->text_shadows[0].offset_x;
        style->text_shadow_offset_y = style->text_shadows[0].offset_y;
        style->text_shadow_blur     = style->text_shadows[0].blur;
        style->text_shadow_color    = style->text_shadows[0].color;
    }

    tbox_style_resolve_container(computed, style);
    style->query_container = parent_style != NULL ? parent_style->query_container : NULL;

    const tbox_css_resolved_declaration *isolation = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("isolation"));
    style->isolation_isolate                        = isolation != NULL && tbox_style_is(isolation->value, "isolate");
    style->opacity                                  = 1.0;
    const tbox_css_resolved_declaration *opacity   = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("opacity"));
    if (opacity != NULL) {
        tbox_string_view value = tbox_string_view_trim_ascii_space(opacity->value);
        bool percent           = value.size > 0 && value.data[value.size - 1] == '%';
        double parsed;
        bool valid = tbox_style_parse_number(percent ? tbox_string_view_make(value.data, value.size - 1) : value, &parsed);
        if (valid && percent)
            parsed /= 100.0;
        if (!valid)
            valid = tbox_style_parse_calc_number(value, &units, &parsed);
        if (valid && isfinite(parsed))
            style->opacity = parsed < 0.0 ? 0.0 : parsed > 1.0 ? 1.0 : parsed;
    }
    tbox_style_animation_lists lists = tbox_style_animation_lists_initial;
    tbox_style_resolve_transition(computed, &lists);
    tbox_style_resolve_animation(computed, &lists);
    style->animation_lists = lists.transition_count > 0 || lists.animation_count > 0 ? tbox_style_group_copy(arena, &lists, sizeof(lists)) : NULL;

    style->accent_color = tbox_style_resolve_control_color(computed, "accent-color", parent_style != NULL ? parent_style->accent_color : (tbox_css_rgba){ 0, 0, 0, 0 }, style->color);
    tbox_style_resolve_flex(computed, &units, style);
    tbox_style_resolve_grid(computed, &units, style, arena);
    tbox_style_resolve_columns(computed, &units, style);
    style->caret_color = tbox_style_resolve_control_color(computed, "caret-color", parent_style != NULL ? parent_style->caret_color : (tbox_css_rgba){ 0, 0, 0, 0 }, style->color);

    tbox_style_resolve_extras(computed, &units, parent_style, style, arena);
    if (tbox_svg_is_element(node) && !(tbox_svg_tag(node, "svg") && !tbox_svg_is_element(node->parent)) &&
        tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("transform-origin")) == NULL)
        style->transform_origin[0] = style->transform_origin[1] = (tbox_style_length){ .kind = TBOX_STYLE_LENGTH_PX };

    tbox_style_resolve_inline(computed, parent_style, style);
    tbox_style_matrix_identity(style->filter_matrix);
    const tbox_css_resolved_declaration *filter = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("filter"));
    style->filters = NULL;
    if (filter != NULL) {
        tbox_style_filter_list *filters = tbox_style_group_copy(arena, &tbox_style_filters_initial, sizeof(*filters));
        if (filters != NULL && tbox_style_parse_filter(filter->value, &units, style->color, filters)) {
            style->filters    = filters;
            style->has_filter = tbox_style_filter_matrix_of(filters, style->filter_matrix);
        }
    }
    style->backdrop_filters                        = NULL;
    style->has_backdrop_filter                     = false;
    const tbox_css_resolved_declaration *backdrop = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("backdrop-filter"));
    if (backdrop == NULL)
        backdrop = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("-webkit-backdrop-filter"));
    tbox_style_filter_list *backdrop_filters = backdrop != NULL ? tbox_style_group_copy(arena, &tbox_style_filters_initial, sizeof(*backdrop_filters)) : NULL;
    if (backdrop_filters != NULL && tbox_style_parse_filter(backdrop->value, &units, style->color, backdrop_filters)) {
        /* drop-shadow() has no meaning on a backdrop: dropped */
        size_t kept = 0;
        for (size_t i = 0; i < backdrop_filters->count; i++)
            if (backdrop_filters->ops[i].kind != TBOX_STYLE_FILTER_DROP_SHADOW)
                backdrop_filters->ops[kept++] = backdrop_filters->ops[i];
        backdrop_filters->count    = kept;
        style->backdrop_filters    = backdrop_filters;
        style->has_backdrop_filter = kept > 0;
    }
    style->mix_blend_mode                     = TBOX_STYLE_BLEND_NORMAL;
    const tbox_css_resolved_declaration *mix = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("mix-blend-mode"));
    if (mix != NULL)
        tbox_style_parse_blend_mode(mix->value, &style->mix_blend_mode);
    tbox_style_resolve_mask(computed, &units, style, arena);
    tbox_style_resolve_border_image(computed, &units, style, arena);
    tbox_style_resolve_float(computed, parent_style, &units, style, arena);
    const tbox_css_resolved_declaration *clip_path = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("clip-path"));
    const tbox_css_resolved_declaration *clip      = NULL;
    if (clip_path == NULL && (style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED))
        clip = tbox_css_computed_style_find(computed, tbox_string_view_from_cstr("clip"));
    if (clip_path != NULL || clip != NULL) {
        tbox_style_clip_path *shape = tbox_style_group_copy(arena, tbox_style_clip_path_of(style), sizeof(*shape));
        if (shape != NULL) {
            if (clip_path != NULL)
                tbox_style_parse_clip_path(clip_path->value, &units, shape);
            else
                tbox_style_parse_clip_rect(clip->value, &units, shape);
            style->clip_path = shape;
        }
    }
}

/* `::marker` of a list item: resolved like a child element of it, then
 * the properties a marker honors copied into the item's own style. */
static void tbox_style_resolve_marker(const tbox_html_node *node, tbox_style *style, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height, bool reduced_motion, tbox_arena *arena) {
    tbox_css_computed_style computed = tbox_css_cascade_resolve_pseudo_element_in_viewport(sources, source_count, node, "marker", 0, viewport_width, viewport_height, reduced_motion, &(tbox_css_query_context){ style->query_container, style->custom_properties });
    if (computed.count > 0) {
        tbox_style marker;
        tbox_style_resolve_full(&marker, NULL, style, &computed, viewport_width, viewport_height, arena, NULL, NULL, NULL);
        tbox_style_marker_overrides overrides;
        memset(&overrides, 0, sizeof(overrides));
        overrides.color       = marker.color;
        overrides.font_size   = marker.font_size;
        overrides.font_weight = marker.font_weight;
        overrides.italic      = marker.font_italic;
        memcpy(overrides.font_family, marker.font_family, sizeof(overrides.font_family));
        const tbox_css_resolved_declaration *content = tbox_css_computed_style_find(&computed, tbox_string_view_from_cstr("content"));
        if (content != NULL) {
            tbox_string_view value = tbox_string_view_trim_ascii_space(content->value);
            if (value.size >= 2 && (value.data[0] == '"' || value.data[0] == '\'') && value.data[value.size - 1] == value.data[0]) {
                tbox_utf8_copy_truncated(overrides.content, sizeof(overrides.content), tbox_string_view_make(value.data + 1, value.size - 2));
                overrides.has_content = true;
            } else if (tbox_style_is(value, "none")) {
                overrides.has_content = true;
            }
        }
        /* A style copied from its share model keeps the model's overrides
         * when they are the same, so the two stay alike. */
        if (style->marker == NULL || memcmp(style->marker, &overrides, sizeof(overrides)) != 0) {
            const tbox_style_marker_overrides *copy = tbox_style_group_copy(arena, &overrides, sizeof(overrides));
            if (copy != NULL)
                style->marker = copy;
        }
    }
    tbox_css_computed_style_destroy(&computed);
}

/* Recursive pre-order walk: a node's tbox_style_resolve always runs after
 * its parent's (parent_style is the parent's already-resolved style, kept
 * alive on this call's stack frame for as long as its subtree is being
 * walked), which is exactly what inheritance needs. TEXT/COMMENT/DOCTYPE/
 * DOCUMENT nodes have no style of their own -- they're walked through
 * (so ELEMENT descendants are still reached) but contribute no entry and
 * pass `parent_style` through unchanged. */
/* ::before (`which` 0) or ::after (1) of `node`: when its `content`
 * generates a box and it isn't display: none, its counters and quotes
 * advance, and a synthetic node with the pseudo-element's style joins the
 * table. Its display defaults to inline (an undeclared element here would
 * be a block). */
static void tbox_style_resolve_generated(const tbox_html_node *node, const tbox_style *style, int which, tbox_style_generated *generated, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height, bool reduced_motion, tbox_arena *arena, tbox_vector *items) {
    if (!tbox_style_generated_wants(generated, which))
        return;
    tbox_css_computed_style computed             = tbox_css_cascade_resolve_pseudo_element_in_viewport(sources, source_count, node, which == 0 ? "before" : "after", 0, viewport_width, viewport_height, reduced_motion, &(tbox_css_query_context){ style->query_container, style->custom_properties });
    const tbox_css_resolved_declaration *content = tbox_css_computed_style_find(&computed, tbox_string_view_from_cstr("content"));
    if (content != NULL && !tbox_style_is(content->value, "none") && !tbox_style_is(content->value, "normal")) {
        tbox_style pseudo;
        tbox_style_resolve_full(&pseudo, NULL, style, &computed, viewport_width, viewport_height, arena, NULL, NULL, NULL);
        if (tbox_css_computed_style_find(&computed, tbox_string_view_from_cstr("display")) == NULL)
            pseudo.display = TBOX_STYLE_DISPLAY_INLINE;
        if (pseudo.display != TBOX_STYLE_DISPLAY_NONE) {
            tbox_style_generated_counters(generated, node, &computed);
            const void *quotes = tbox_style_generated_quotes(generated, &computed);
            tbox_string_view text;
            bool has_box = tbox_style_generated_content(generated, node, &computed, &text);
            tbox_style_generated_restore_quotes(generated, quotes);
            const tbox_html_node *box_node = has_box ? tbox_style_generated_node(generated, node, which, text) : NULL;
            tbox_style *own = box_node != NULL ? tbox_arena_alloc(arena, sizeof(*own)) : NULL;
            if (own != NULL) {
                pseudo.generated        = (unsigned char)(which + 1);
                *own                    = pseudo;
                tbox_style_entry *entry = (tbox_style_entry *)tbox_vector_push(items);
                *entry                  = (tbox_style_entry){ box_node, own, true };
            }
        }
    }
    tbox_css_computed_style_destroy(&computed);
}

/* The pseudo inherits from the inline containing its first text, rather
 * than losing a nested span's font/color. Children have already resolved. */
static const tbox_style *tbox_style_first_text_parent(const tbox_html_node *node, const tbox_style *fallback, const tbox_style_table *table) {
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (child->type == TBOX_HTML_NODE_TEXT && tbox_string_view_trim_ascii_space(child->text.text).size > 0)
            return fallback;
        if (child->type != TBOX_HTML_NODE_ELEMENT)
            continue;
        const tbox_style *style = tbox_style_table_find(table, child);
        if (style == NULL || style->display == TBOX_STYLE_DISPLAY_NONE || style->float_side != TBOX_STYLE_FLOAT_NONE || style->position == TBOX_STYLE_POSITION_ABSOLUTE || style->position == TBOX_STYLE_POSITION_FIXED)
            continue;
        const tbox_style *found = tbox_style_first_text_parent(child, style, table);
        if (found != NULL)
            return found;
    }
    return NULL;
}

/* `generated` (NULL when the stylesheets have no ::before/::after) follows
 * the walk in document order for counters and quotes, skipping
 * display: none subtrees (`hidden`), which take no part in them. */
/* The measured query containers of the frame's first pass. */
typedef struct tbox_style_container_sizes {
    const tbox_style_container_size *items;
    size_t count;
} tbox_style_container_sizes;

/* `node`'s entry in the chain its descendants query, when its style makes
 * it a container (a size type or a name); else NULL. */
/* Whether an element styled `style` is a query container
 * (tbox_style_query_container gives it one). */
static bool tbox_style_is_query_container(const tbox_style *style) {
    return style->container_type != TBOX_CSS_CONTAINER_NORMAL || style->container_name[0] != '\0';
}

static bool tbox_style_has_marker_step(const tbox_html_node *node, const tbox_style *style) {
    return tbox_string_view_equal_cstr(node->element.tag_name, "li") || style->display_list_item;
}

/* Whether a per-node step of the tree walk (query container, ::marker,
 * control parts) may change the style of `node`, styled `style`: each
 * step's own entry condition. */
static bool tbox_style_has_node_steps(const tbox_html_node *node, const tbox_style *style) {
    return tbox_style_is_query_container(style) || tbox_style_has_marker_step(node, style) || tbox_style_has_parts(node, style);
}

static const tbox_css_query_container *tbox_style_query_container(const tbox_html_node *node, const tbox_style *style, const tbox_style_container_sizes *sizes, tbox_arena *arena) {
    if (!tbox_style_is_query_container(style))
        return NULL;
    tbox_css_query_container *container = (tbox_css_query_container *)tbox_arena_alloc(arena, sizeof(*container));
    if (container == NULL)
        return NULL;
    size_t name_size = strlen(style->container_name);
    char *names      = (char *)tbox_arena_alloc(arena, name_size + 1);
    if (names != NULL)
        memcpy(names, style->container_name, name_size + 1);
    container->parent            = style->query_container;
    container->names             = tbox_string_view_make(names, names != NULL ? name_size : 0);
    container->type              = style->container_type;
    container->width             = -1.0;
    container->height            = -1.0;
    container->font_size         = style->font_size;
    container->root_font_size    = style->root_font_size;
    container->custom_properties = style->custom_properties;
    for (size_t i = 0; sizes != NULL && i < sizes->count; i++)
        if (sizes->items[i].node == node) {
            container->width  = sizes->items[i].width;
            container->height = sizes->items[i].height;
            break;
        }
    return container;
}

/* Style sharing (docs/dev/decisoes.md): elements alike resolve alike.
 * Two elements with the same tag and attributes, parents of the same share
 * class and exactly the same cascade result (the same declarations of the
 * same rules) get the same tbox_style from tbox_style_resolve_full, so the
 * second one copies the first one's instead of converting the
 * declarations again. The cascade still runs for every element: it is
 * what proves the two alike. A share class names a set of elements whose
 * styles are equal; an element that copies joins its model's class.
 *
 * A model is an element whose entry still holds the style
 * tbox_style_resolve_full gave it after the per-node steps that follow
 * (marker, control parts, container): one those steps changed is not a
 * model. Its first-letter style is set later, per node, and not copied. */
typedef struct tbox_style_share_model {
    uint64_t hash, key_hash; /* with and without its cascade result */
    const tbox_html_node *node; /* its tag and attributes */
    size_t parent_class, share_class;
    const tbox_style *style; /* never written: its entries don't own it */
    /* Its cascade result, copied (the cascade frees its own): compared
     * against an element's, or taken as the result of an element whose
     * cascade is skipped. Owns nothing (reserved_ NULL). */
    tbox_css_computed_style computed;
    /* The evaluations of its cascade that read more than its key, and
     * the next model with the same key but other outcomes (`skips`). */
    const tbox_css_cascade_guard *guards;
    size_t guard_count;
    struct tbox_style_share_model *next_variant;
} tbox_style_share_model;

/* At most this many models with one key, told apart by their guards. */
#define TBOX_STYLE_SHARE_MAX_VARIANTS 8

/* `slots` holds the models by tag, attributes, parent class and cascade
 * result; `skips` the models by tag, attributes and parent class alone,
 * each slot a list of variants (next_variant): an element with a model's
 * key for which the model's guards hold (tbox_css_cascade_guards_hold)
 * skips its cascade. */
typedef struct tbox_style_share {
    tbox_style_share_model **slots, **skips;
    size_t mask, classes;
} tbox_style_share;

static uint64_t tbox_style_share_mix(uint64_t hash, const void *data, size_t size) {
    const unsigned char *bytes = data;
    for (size_t i = 0; i < size; i++) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/* The hash of an element's tag, attributes and parent class. */
static uint64_t tbox_style_share_key_hash(const tbox_html_node *node, size_t parent_class) {
    uint64_t hash = tbox_style_share_mix(14695981039346656037ull, &parent_class, sizeof(parent_class));
    hash          = tbox_style_share_mix(hash, node->element.tag_name.data, node->element.tag_name.size);
    for (size_t i = 0; i < node->element.attribute_count; i++) {
        const tbox_html_attribute *attribute = &node->element.attributes[i];
        hash = tbox_style_share_mix(hash, attribute->name.data, attribute->name.size);
        hash = tbox_style_share_mix(hash, "=", 1);
        hash = tbox_style_share_mix(hash, attribute->value.data, attribute->value.size);
    }
    return hash != 0 ? hash : 1;
}

/* `key_hash` (tbox_style_share_key_hash) extended with the cascade result. */
static uint64_t tbox_style_share_hash(uint64_t key_hash, const tbox_css_computed_style *computed) {
    uint64_t hash = key_hash;
    for (size_t i = 0; i < computed->count; i++) {
        const tbox_css_resolved_declaration *declaration = &computed->items[i];
        hash = tbox_style_share_mix(hash, declaration->property.data, declaration->property.size);
        hash = tbox_style_share_mix(hash, ":", 1);
        hash = tbox_style_share_mix(hash, declaration->value.data, declaration->value.size);
        hash = tbox_style_share_mix(hash, &declaration->ruleset, sizeof(declaration->ruleset));
    }
    return hash != 0 ? hash : 1;
}

/* Whether `model` has `node`'s tag, attributes and parent class. */
static bool tbox_style_share_key_matches(const tbox_style_share_model *model, uint64_t key_hash, const tbox_html_node *node, size_t parent_class) {
    const tbox_html_node *other = model->node;
    if (model->key_hash != key_hash || model->parent_class != parent_class ||
        !tbox_string_view_equal(other->element.tag_name, node->element.tag_name) || other->element.attribute_count != node->element.attribute_count)
        return false;
    for (size_t i = 0; i < node->element.attribute_count; i++)
        if (!tbox_string_view_equal(other->element.attributes[i].name, node->element.attributes[i].name) ||
            !tbox_string_view_equal(other->element.attributes[i].value, node->element.attributes[i].value))
            return false;
    return true;
}

static bool tbox_style_share_matches(const tbox_style_share_model *model, uint64_t hash, uint64_t key_hash, const tbox_html_node *node, size_t parent_class, const tbox_css_computed_style *computed) {
    if (model->hash != hash || model->computed.count != computed->count || !tbox_style_share_key_matches(model, key_hash, node, parent_class))
        return false;
    for (size_t i = 0; i < computed->count; i++) {
        const tbox_css_resolved_declaration *a  = &model->computed.items[i];
        const tbox_css_resolved_declaration *b  = &computed->items[i];
        if (a->ruleset != b->ruleset || a->registration != b->registration || a->origin != b->origin || a->important != b->important ||
            a->registered_default != b->registered_default || !tbox_string_view_equal(a->property, b->property) || !tbox_string_view_equal(a->value, b->value))
            return false;
    }
    return true;
}

/* The slot of the model alike `node`, or the empty one where it would go;
 * NULL without a table. */
static tbox_style_share_model **tbox_style_share_slot(tbox_style_share *share, uint64_t hash, uint64_t key_hash, const tbox_html_node *node, size_t parent_class, const tbox_css_computed_style *computed) {
    if (share == NULL || share->slots == NULL)
        return NULL;
    for (size_t slot = hash & share->mask;; slot = (slot + 1) & share->mask)
        if (share->slots[slot] == NULL || tbox_style_share_matches(share->slots[slot], hash, key_hash, node, parent_class, computed))
            return &share->slots[slot];
}

/* The slot in `skips` of the model with `node`'s tag, attributes and
 * parent class, or the empty one where it would go; NULL without one. */
static tbox_style_share_model **tbox_style_share_skip_slot(tbox_style_share *share, uint64_t key_hash, const tbox_html_node *node, size_t parent_class) {
    if (share == NULL || share->skips == NULL)
        return NULL;
    for (size_t slot = key_hash & share->mask;; slot = (slot + 1) & share->mask)
        if (share->skips[slot] == NULL || tbox_style_share_key_matches(share->skips[slot], key_hash, node, parent_class))
            return &share->skips[slot];
}

/* Appends `model` to the variants in `skip`, unless there are too many. */
static void tbox_style_share_add_variant(tbox_style_share_model **skip, tbox_style_share_model *model) {
    size_t variants = 0;
    while (*skip != NULL && variants < TBOX_STYLE_SHARE_MAX_VARIANTS)
        skip = &(*skip)->next_variant, variants++;
    if (*skip == NULL)
        *skip = model;
}

/* Records the element styled `style` as a model in `slot`, and as a
 * variant in `skip` too when given (its whole trace was recorded). Its
 * cascade result is copied: the one it lives in is freed. */
static void tbox_style_share_add(tbox_style_share_model **slot, tbox_style_share_model **skip, tbox_arena *arena, uint64_t hash, uint64_t key_hash, const tbox_html_node *node, size_t parent_class, size_t share_class, const tbox_style *style, const tbox_css_computed_style *computed, const tbox_css_cascade_trace *trace) {
    tbox_style_share_model *model         = tbox_arena_alloc(arena, sizeof(*model));
    tbox_css_resolved_declaration *copies = computed->count > 0 ? tbox_arena_alloc(arena, computed->count * sizeof(*copies)) : NULL;
    if (model == NULL || (computed->count > 0 && copies == NULL))
        return;
    for (size_t i = 0; i < computed->count; i++) {
        const tbox_css_resolved_declaration *declaration = &computed->items[i];
        char *text = tbox_arena_alloc(arena, declaration->property.size + declaration->value.size + 1);
        if (text == NULL)
            return;
        memcpy(text, declaration->property.data, declaration->property.size);
        memcpy(text + declaration->property.size, declaration->value.data, declaration->value.size);
        copies[i]          = *declaration;
        copies[i].property = tbox_string_view_make(text, declaration->property.size);
        copies[i].value    = tbox_string_view_make(text + declaration->property.size, declaration->value.size);
    }
    *model                    = (tbox_style_share_model){ .hash = hash, .key_hash = key_hash, .node = node, .parent_class = parent_class, .share_class = share_class, .style = style, .computed = *computed };
    model->computed.items     = copies;
    model->computed.reserved_ = NULL;
    model->guards             = trace->guards.data;
    model->guard_count        = trace->guards.length;
    *slot                     = model;
    if (skip != NULL)
        tbox_style_share_add_variant(skip, model);
}

/* The variant in the `skips` list `first` whose guards hold for `node`. */
static const tbox_style_share_model *tbox_style_share_variant(const tbox_style_share_model *first, const tbox_html_node *node, double viewport_width, double viewport_height, bool reduced_motion, const tbox_css_query_context *query) {
    for (const tbox_style_share_model *model = first; model != NULL; model = model->next_variant)
        if (tbox_css_cascade_guards_hold(model->guards, model->guard_count, node, viewport_width, viewport_height, reduced_motion, query))
            return model;
    return NULL;
}

/* Whether elements alike can point at one tbox_style: block-level ones.
 * Layout and Render tell inline elements apart by their style's address
 * (grouping words into runs, inline padding and borders), so each
 * inline-level element keeps its own. */
static bool tbox_style_shares_address(const tbox_style *style) {
    return style->display == TBOX_STYLE_DISPLAY_BLOCK || style->display == TBOX_STYLE_DISPLAY_FLEX ||
           style->display == TBOX_STYLE_DISPLAY_GRID || style->display == TBOX_STYLE_DISPLAY_NONE;
}

static void tbox_style_resolve_tree_walk(const tbox_html_node *node, const tbox_style *parent_style, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height, bool reduced_motion, tbox_arena *arena, tbox_vector *items, tbox_style_generated *generated, const tbox_style_counter_styles *counter_styles, bool hidden, const tbox_style_container_sizes *sizes, const tbox_style_font_metrics *metrics, const tbox_style *declared_initial, tbox_style_share *share, size_t parent_class, const tbox_css_rgba *quirks_color) {
    if (node == NULL) {
        return;
    }

    const tbox_style *effective_parent = parent_style;
    tbox_style node_style;
    /* The element's style: node_style, or its share model's as it is. */
    const tbox_style *current = &node_style;
    bool generating    = false;
    const void *quotes = NULL;
    size_t node_index = items->length;
    size_t node_class = parent_class;
    /* Whether the element may have ::before/::after/::first-letter. */
    bool allowed = node->type == TBOX_HTML_NODE_ELEMENT && tbox_style_generated_allowed(node);

    if (node->type == TBOX_HTML_NODE_ELEMENT) {
        tbox_css_query_context query = { parent_style != NULL ? parent_style->query_container : NULL, parent_style != NULL ? parent_style->custom_properties : NULL };
        /* SVG elements get per-node data after the walk (tbox_svg_prepare). */
        bool shareable                     = share != NULL && !tbox_svg_is_element(node);
        uint64_t key_hash                  = shareable ? tbox_style_share_key_hash(node, parent_class) : 0;
        tbox_style_share_model **skip_slot = shareable ? tbox_style_share_skip_slot(share, key_hash, node, parent_class) : NULL;
        /* A model with this element's key whose guards hold for it gives
         * this element's cascade result: skip the cascade (step C in
         * docs/dev/decisoes.md). */
        const tbox_style_share_model *found = skip_slot != NULL ? tbox_style_share_variant(*skip_slot, node, viewport_width, viewport_height, reduced_motion, &query) : NULL;
        tbox_css_cascade_trace trace        = { .complete = true };
        tbox_vector_init(&trace.guards, arena, sizeof(tbox_css_cascade_guard), 0);
        tbox_css_computed_style computed = found != NULL ? found->computed : tbox_css_cascade_resolve_traced(sources, source_count, node, viewport_width, viewport_height, reduced_motion, &query, shareable ? &trace : NULL);
        if (tbox_style_rollbacks_present(&computed, parent_style != NULL ? parent_style->custom_properties : NULL, arena)) {
            shareable = false; skip_slot = NULL;
        }
        uint64_t share_hash                 = shareable ? tbox_style_share_hash(key_hash, &computed) : 0;
        tbox_style_share_model **share_slot = shareable && found == NULL ? tbox_style_share_slot(share, share_hash, key_hash, node, parent_class, &computed) : NULL;
        if (found == NULL && share_slot != NULL && *share_slot != NULL) {
            found = *share_slot;
            /* Alike in its result, not in its guards: the same model, as
             * a variant for elements with these guards' outcomes. */
            tbox_style_share_model *variant = trace.complete && skip_slot != NULL ? tbox_arena_alloc(arena, sizeof(*variant)) : NULL;
            if (variant != NULL) {
                *variant              = *found;
                variant->guards       = trace.guards.data;
                variant->guard_count  = trace.guards.length;
                variant->next_variant = NULL;
                tbox_style_share_add_variant(skip_slot, variant);
            }
        }
        bool shared = found != NULL;
        tbox_style pristine;
        const tbox_style *model = shared ? found->style : NULL;
        /* Shared, with no per-node step that could change it: the model's
         * style is this element's as it is, so it is neither copied to
         * node_style nor compared after the steps. */
        bool as_model = shared && !tbox_style_has_node_steps(node, model);
        if (shared) {
            if (!as_model)
                memcpy(&node_style, model, sizeof(node_style));
            node_class = found->share_class;
        } else {
            tbox_style_resolve_full(&node_style, node, parent_style, &computed, viewport_width, viewport_height, arena, metrics, declared_initial, quirks_color);
            node_class = share != NULL ? ++share->classes : 0;
        }
        current = as_model ? model : &node_style;
        if (!as_model) {
            node_style.counter_styles = counter_styles;
            if (share_slot != NULL && !shared)
                memcpy(&pristine, &node_style, sizeof(node_style));
            const tbox_css_query_container *own_container = tbox_style_query_container(node, &node_style, sizes, arena);
            if (own_container != NULL)
                node_style.query_container = own_container;
        }
        hidden     = hidden || current->display == TBOX_STYLE_DISPLAY_NONE;
        generating = generated != NULL && !hidden;
        if (generating) {
            tbox_style_generated_counters(generated, node->parent, &computed);
            quotes = tbox_style_generated_quotes(generated, &computed);
        }
        if (!as_model) {
            if (tbox_style_has_marker_step(node, &node_style))
                tbox_style_resolve_marker(node, &node_style, sources, source_count, viewport_width, viewport_height, reduced_motion, arena);
            tbox_style_resolve_parts(node, &node_style, sources, source_count, viewport_width, viewport_height, reduced_motion, arena);
        }

        /* Whether the per-node steps above left the style as the model's
         * (or, for a new element, as converted): only then is it one
         * tbox_style for all such elements. */
        bool alike = as_model || ((shared || share_slot != NULL) && memcmp(shared ? model : &pristine, &node_style, sizeof(node_style)) == 0);
        if (shared && alike && tbox_style_shares_address(current)) {
            tbox_style_entry *entry = (tbox_style_entry *)tbox_vector_push(items);
            *entry                  = (tbox_style_entry){ node, model, false };
        } else {
            tbox_style *own = tbox_arena_alloc(arena, sizeof(*own));
            if (own != NULL) {
                memcpy(own, current, sizeof(*own));
                /* A model's style is never written: its own entry doesn't
                 * own it either. */
                bool model_now          = !shared && alike;
                tbox_style_entry *entry = (tbox_style_entry *)tbox_vector_push(items);
                *entry                  = (tbox_style_entry){ node, own, !model_now };
                if (model_now)
                    tbox_style_share_add(share_slot, trace.complete ? skip_slot : NULL, arena, share_hash, key_hash, node, parent_class, node_class, own, &computed, &trace);
            }
        }
        tbox_css_computed_style_destroy(&computed);

        effective_parent = current;
        generating       = generating && allowed;
        if (generating)
            tbox_style_resolve_generated(node, current, 0, generated, sources, source_count, viewport_width, viewport_height, reduced_motion, arena, items);
    }

    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        tbox_style_resolve_tree_walk(child, effective_parent, sources, source_count, viewport_width, viewport_height, reduced_motion, arena, items, generated, counter_styles, hidden, sizes, metrics, declared_initial, share, node_class, quirks_color);
    }

    if (node->type == TBOX_HTML_NODE_ELEMENT && !hidden && allowed) {
        tbox_css_computed_style computed = tbox_css_cascade_resolve_pseudo_element_in_viewport(sources, source_count, node, "first-letter", 0, viewport_width, viewport_height, reduced_motion, &(tbox_css_query_context){ current->query_container, current->custom_properties });
        if (computed.count > 0) {
            tbox_style_table table = { .items = items->data, .count = items->length };
            bool has_entry         = node_index < table.count && table.items[node_index].node == node;
            tbox_style *letter     = has_entry ? tbox_arena_alloc(arena, sizeof(*letter)) : NULL;
            if (letter != NULL) {
                const tbox_style *parent = tbox_style_first_text_parent(node, current, &table);
                tbox_style_resolve_full(letter, NULL, parent != NULL ? parent : current, &computed, viewport_width, viewport_height, arena, NULL, NULL, NULL);
                letter->display = letter->float_side == TBOX_STYLE_FLOAT_NONE ? TBOX_STYLE_DISPLAY_INLINE : TBOX_STYLE_DISPLAY_BLOCK;
                letter->position = TBOX_STYLE_POSITION_STATIC;
                tbox_style *own = tbox_style_table_mutable(&table, node_index, arena);
                if (own != NULL)
                    own->first_letter = letter;
            }
        }
        tbox_css_computed_style_destroy(&computed);
    }

    if (node->type == TBOX_HTML_NODE_ELEMENT && generated != NULL && !hidden) {
        if (generating)
            tbox_style_resolve_generated(node, current, 1, generated, sources, source_count, viewport_width, viewport_height, reduced_motion, arena, items);
        tbox_style_generated_leave(generated, node);
        tbox_style_generated_restore_quotes(generated, quotes);
    }
}

/* Open addressing over the entries: `slots` holds entry index + 1, 0 is
 * empty, and the table is at least twice as large as `count`. A node with
 * two entries keeps the first, as the linear scan finds it. `count` is the
 * table's at build time: a table grown later goes back to the scan. */
typedef struct tbox_style_table_index {
    size_t *slots;
    size_t mask;
    size_t count;
} tbox_style_table_index;

static size_t tbox_style_table_index_hash(const tbox_html_node *node) {
    uint64_t key = (uint64_t)(uintptr_t)node;
    key ^= key >> 33;
    key *= 0xff51afd7ed558ccdull;
    key ^= key >> 33;
    return (size_t)key;
}

static const tbox_style_table_index *tbox_style_table_index_build(tbox_arena *arena, const tbox_style_table *table) {
    if (table->count == 0 || table->count > SIZE_MAX / 4 / sizeof(size_t))
        return NULL;
    size_t capacity = 16;
    while (capacity < table->count * 2)
        capacity *= 2;
    tbox_style_table_index *index = tbox_arena_alloc(arena, sizeof(*index));
    size_t *slots                 = tbox_arena_alloc_zero(arena, capacity * sizeof(*slots));
    if (index == NULL || slots == NULL)
        return NULL;
    *index = (tbox_style_table_index){ slots, capacity - 1, table->count };
    for (size_t i = 0; i < table->count; i++) {
        const tbox_html_node *node = table->items[i].node;
        size_t slot                = tbox_style_table_index_hash(node) & index->mask;
        while (slots[slot] != 0 && table->items[slots[slot] - 1].node != node)
            slot = (slot + 1) & index->mask;
        if (slots[slot] == 0)
            slots[slot] = i + 1;
    }
    return index;
}

void tbox_style_table_reindex(tbox_arena *arena, tbox_style_table *table) {
    table->index_ = tbox_style_table_index_build(arena, table);
}

/* The ELEMENT nodes in `node`'s subtree, `node` included: the entries
 * tbox_style_resolve_tree_walk adds, before any ::before/::after. */
static size_t tbox_style_count_elements(const tbox_html_node *node) {
    if (node == NULL)
        return 0;
    size_t count = node->type == TBOX_HTML_NODE_ELEMENT ? 1 : 0;
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling)
        count += tbox_style_count_elements(child);
    return count;
}

tbox_style_table tbox_style_resolve_tree(tbox_arena *arena, const tbox_html_node *root, const tbox_css_cascade_source *sources, size_t source_count) {
    return tbox_style_resolve_tree_in_viewport(arena, root, sources, source_count, 0.0, 0.0);
}

tbox_style_table tbox_style_resolve_tree_in_viewport(tbox_arena *arena, const tbox_html_node *root, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height) {
    return tbox_style_resolve_tree_in_viewport_with_preferences(arena, root, sources, source_count, viewport_width, viewport_height, false, NULL, 0, NULL);
}

static tbox_css_rgba tbox_style_quirks_body_color(tbox_arena *arena, const tbox_html_node *root,
    const tbox_css_cascade_source *sources, size_t source_count, double width, double height, bool reduced_motion,
    const tbox_style_container_sizes *sizes, const tbox_style_font_metrics *metrics, const tbox_style *initial) {
    tbox_css_rgba color = {0, 0, 0, 255};
    const tbox_html_node *document = tbox_html_document_root(root->owner_document);
    const tbox_html_node *html = tbox_html_node_first_element_child(document);
    if (html == NULL || !tbox_string_view_equal_cstr(html->element.tag_name, "html")) return color;
    const tbox_html_node *body = NULL;
    for (const tbox_html_node *child = html->first_child; child != NULL; child = child->next_sibling)
        if (child->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_cstr(child->element.tag_name, "body")) { body = child; break; }
    if (body == NULL) return color;
    tbox_css_computed_style html_computed = tbox_css_cascade_resolve_in_viewport(sources, source_count, html, width, height, reduced_motion, NULL);
    tbox_style html_style;
    tbox_style_resolve_full(&html_style, html, NULL, &html_computed, width, height, arena, metrics, initial, NULL);
    const tbox_css_query_container *container = tbox_style_query_container(html, &html_style, sizes, arena);
    if (container != NULL) html_style.query_container = container;
    tbox_css_query_context query = {html_style.query_container, html_style.custom_properties};
    tbox_css_computed_style body_computed = tbox_css_cascade_resolve_in_viewport(sources, source_count, body, width, height, reduced_motion, &query);
    tbox_style body_style;
    tbox_style_resolve_full(&body_style, body, &html_style, &body_computed, width, height, arena, metrics, initial, NULL);
    color = body_style.color;
    tbox_css_computed_style_destroy(&body_computed);
    tbox_css_computed_style_destroy(&html_computed);
    return color;
}

tbox_style_table tbox_style_resolve_tree_in_viewport_with_preferences(tbox_arena *arena, const tbox_html_node *root, const tbox_css_cascade_source *sources, size_t source_count, double viewport_width, double viewport_height, bool reduced_motion, const tbox_style_container_size *container_sizes, size_t container_size_count, const tbox_style_font_metrics *font_metrics) {
    sources = tbox_css_cascade_prepare_layers(arena, sources, source_count, viewport_width, viewport_height, reduced_motion);
    tbox_style_container_sizes sizes = { container_sizes, container_size_count };
    /* One entry per element, reserved up front: in the arena a growing
     * vector leaves every outgrown copy behind (2-4x the table). Only
     * ::before/::after entries beyond that make it grow, once. */
    size_t element_count = tbox_style_count_elements(root);
    tbox_vector items;
    tbox_vector_init(&items, arena, sizeof(tbox_style_entry), element_count);
    /* Room for every element as a model, twice over; without it (no
     * memory) nothing is shared. */
    tbox_style_share share = { NULL, NULL, 0, 0 };
    size_t share_capacity  = 16;
    while (share_capacity < element_count * 2 && share_capacity <= SIZE_MAX / 4 / sizeof(*share.slots))
        share_capacity *= 2;
    share.slots = tbox_arena_alloc_zero(arena, share_capacity * sizeof(*share.slots));
    share.skips = tbox_arena_alloc_zero(arena, share_capacity * sizeof(*share.skips));
    share.mask  = share_capacity - 1;

    const tbox_style_counter_styles *counter_styles = tbox_style_counter_styles_create(arena, sources, source_count, viewport_width, viewport_height, reduced_motion);
    tbox_style_generated *generated = tbox_style_generated_create(arena, sources, source_count, counter_styles);
    /* What every element with nothing declared resolves to: the base of
     * the CSS-wide keywords (tbox_style_resolve_keywords). */
    tbox_style *declared_initial = tbox_arena_alloc(arena, sizeof(*declared_initial));
    if (declared_initial != NULL) {
        tbox_css_computed_style empty = { NULL, 0, NULL, { 0 } };
        tbox_style_resolve_declared(declared_initial, arena, NULL, NULL, &empty, viewport_width, viewport_height, NULL, NULL);
    }
    bool quirks = root != NULL && tbox_html_document_compat_mode(root->owner_document) == TBOX_HTML_QUIRKS;
    tbox_css_rgba body_color = quirks ? tbox_style_quirks_body_color(arena, root, sources, source_count,
        viewport_width, viewport_height, reduced_motion, &sizes, font_metrics, declared_initial) : (tbox_css_rgba){0,0,0,255};
    tbox_style_resolve_tree_walk(root, NULL, sources, source_count, viewport_width, viewport_height, reduced_motion, arena, &items, generated, counter_styles, false, &sizes, font_metrics, declared_initial, &share, 0, quirks ? &body_color : NULL);

    tbox_style_table table = { 0 };
    table.items = (tbox_style_entry *)items.data;
    table.count = items.length;
    tbox_svg_prepare(arena, root, sources, source_count, &table, viewport_width, viewport_height, reduced_motion);
    table.index_ = tbox_style_table_index_build(arena, &table);
    return table;
}

bool tbox_style_table_has_size_containers(const tbox_style_table *table) {
    for (size_t i = 0; table != NULL && i < table->count; i++)
        if (table->items[i].style->container_type != TBOX_CSS_CONTAINER_NORMAL && table->items[i].style->display != TBOX_STYLE_DISPLAY_NONE)
            return true;
    return false;
}

const tbox_style *tbox_style_table_find(const tbox_style_table *table, const tbox_html_node *node) {
    if (table == NULL || node == NULL) {
        return NULL;
    }
    const tbox_style_table_index *index = table->index_;
    if (index != NULL && index->count == table->count) {
        for (size_t slot = tbox_style_table_index_hash(node) & index->mask;; slot = (slot + 1) & index->mask) {
            size_t entry = index->slots[slot];
            if (entry == 0)
                break;
            if (table->items[entry - 1].node == node)
                return table->items[entry - 1].style;
        }
        return tbox_style_table_find(table->fallback, node);
    }
    for (size_t i = 0; i < table->count; i++) {
        if (table->items[i].node == node) {
            return table->items[i].style;
        }
    }
    return tbox_style_table_find(table->fallback, node);
}

tbox_style *tbox_style_table_mutable(tbox_style_table *table, size_t index, tbox_arena *arena) {
    if (table == NULL || index >= table->count)
        return NULL;
    tbox_style_entry *entry = &table->items[index];
    if (!entry->owned_) {
        tbox_style *own = tbox_arena_alloc(arena, sizeof(*own));
        if (own == NULL)
            return NULL;
        memcpy(own, entry->style, sizeof(*own));
        entry->style  = own;
        entry->owned_ = true;
    }
    return (tbox_style *)entry->style;
}

size_t tbox_style_frame_side(tbox_style_frame frame, size_t side) {
    static const size_t sides[4][4] = {
        { 0, 1, 2, 3 }, /* NONE */
        { 1, 2, 3, 0 }, /* ROTATE_CW: the frame's top is the right side */
        { 3, 2, 1, 0 }, /* TRANSPOSE: top is left, left is top */
        { 3, 0, 1, 2 }, /* ROTATE_CCW: top is left, left is bottom */
    };
    return (unsigned)frame < 4 && side < 4 ? sides[frame][side] : side;
}

size_t tbox_style_logical_side(const tbox_style_units *units, size_t side) {
    if (units->rtl && (side == 1 || side == 3))
        side = 4 - side;
    return tbox_style_frame_side(units->frame, side);
}

tbox_style_frame tbox_style_writing_mode_frame(tbox_style_writing_mode mode) {
    switch (mode) {
    case TBOX_STYLE_WRITING_MODE_VERTICAL_RL:
    case TBOX_STYLE_WRITING_MODE_SIDEWAYS_RL:
        return TBOX_STYLE_FRAME_ROTATE_CW;
    case TBOX_STYLE_WRITING_MODE_VERTICAL_LR:
        return TBOX_STYLE_FRAME_TRANSPOSE;
    case TBOX_STYLE_WRITING_MODE_SIDEWAYS_LR:
        return TBOX_STYLE_FRAME_ROTATE_CCW;
    case TBOX_STYLE_WRITING_MODE_HORIZONTAL_TB:
    default:
        return TBOX_STYLE_FRAME_NONE;
    }
}

double tbox_style_border_side_width(const tbox_style *style, size_t side) {
    if (style == NULL || side > 3)
        return 0.0;
    if (!style->border_per_side)
        return style->border_style != TBOX_STYLE_BORDER_STYLE_NONE ? style->border_width : 0.0;
    return style->border_styles[side] != TBOX_STYLE_BORDER_STYLE_NONE ? style->border_widths[side] : 0.0;
}

tbox_style_border_style tbox_style_border_side_style(const tbox_style *style, size_t side) {
    if (style == NULL || side > 3)
        return TBOX_STYLE_BORDER_STYLE_NONE;
    return style->border_per_side ? style->border_styles[side] : style->border_style;
}

tbox_css_rgba tbox_style_border_side_color(const tbox_style *style, size_t side) {
    if (style == NULL || side > 3)
        return (tbox_css_rgba){ 0, 0, 0, 0 };
    return style->border_per_side ? style->border_colors[side] : style->border_color;
}
