#include "tbox_ua_style.h"

#include <stdio.h>
#include <string.h>

#include "base/tbox_number.h"
#include "base/tbox_string.h"
#include "css_parser/tbox_css_stylesheet.h"

/* These types describe declarations before they enter the text-valued CSS
 * cascade. A declaration list keeps source order and supports repeated
 * properties; no "has_property" flags or fixed-size CSS buffers are needed. */
typedef enum tbox_ua_unit {
    TBOX_UA_UNIT_PX,
    TBOX_UA_UNIT_EM,
    TBOX_UA_UNIT_PERCENT,
    TBOX_UA_UNIT_AUTO,
} tbox_ua_unit;

typedef struct tbox_ua_length {
    double value;
    tbox_ua_unit unit;
} tbox_ua_length;

typedef struct tbox_ua_quad {
    tbox_ua_length top, right, bottom, left;
} tbox_ua_quad;

typedef struct tbox_ua_color {
    unsigned char r, g, b, a;
} tbox_ua_color;

typedef enum tbox_ua_border_style {
    TBOX_UA_BORDER_SOLID,
} tbox_ua_border_style;

typedef struct tbox_ua_border {
    tbox_ua_length width;
    tbox_ua_border_style style;
    tbox_ua_color color;
} tbox_ua_border;

typedef enum tbox_ua_keyword {
    TBOX_UA_KW_BLOCK,
    TBOX_UA_KW_INLINE,
    TBOX_UA_KW_INLINE_BLOCK,
    TBOX_UA_KW_NONE,
    TBOX_UA_KW_BOLD,
    TBOX_UA_KW_DISC,
    TBOX_UA_KW_DECIMAL,
    TBOX_UA_KW_ITALIC,
    TBOX_UA_KW_PRE,
    TBOX_UA_KW_MONOSPACE,
    TBOX_UA_KW_UNDERLINE,
    TBOX_UA_KW_LINE_THROUGH,
    TBOX_UA_KW_SUB,
    TBOX_UA_KW_SUPER,
    TBOX_UA_KW_CENTER,
    TBOX_UA_KW_MIDDLE,
    TBOX_UA_KW_INHERIT,
    TBOX_UA_KW_BORDER_BOX,
    TBOX_UA_KW_THIN,
    TBOX_UA_KW_CIRCLE,
    TBOX_UA_KW_SQUARE,
    TBOX_UA_KW_UNDERLINE_DOTTED,
    TBOX_UA_KW_OPEN_QUOTE,
    TBOX_UA_KW_CLOSE_QUOTE,
    TBOX_UA_KW_TABLE,
    TBOX_UA_KW_TABLE_ROW,
    TBOX_UA_KW_TABLE_CELL,
    TBOX_UA_KW_TABLE_CAPTION,
    TBOX_UA_KW_TABLE_COLUMN,
    TBOX_UA_KW_TABLE_COLUMN_GROUP,
    TBOX_UA_KW_TABLE_ROW_GROUP,
    TBOX_UA_KW_TABLE_HEADER_GROUP,
    TBOX_UA_KW_TABLE_FOOTER_GROUP,
} tbox_ua_keyword;

typedef enum tbox_ua_property {
    TBOX_UA_PROP_DISPLAY,
    TBOX_UA_PROP_MARGIN,
    TBOX_UA_PROP_FONT_SIZE,
    TBOX_UA_PROP_FONT_WEIGHT,
    TBOX_UA_PROP_PADDING,
    TBOX_UA_PROP_LIST_STYLE_TYPE,
    TBOX_UA_PROP_BORDER,
    TBOX_UA_PROP_WIDTH,
    TBOX_UA_PROP_HEIGHT,
    TBOX_UA_PROP_BACKGROUND_COLOR,
    TBOX_UA_PROP_BORDER_RADIUS,
    TBOX_UA_PROP_FONT_FAMILY,
    TBOX_UA_PROP_WHITE_SPACE,
    TBOX_UA_PROP_FONT_STYLE,
    TBOX_UA_PROP_COLOR,
    TBOX_UA_PROP_TEXT_DECORATION,
    TBOX_UA_PROP_VERTICAL_ALIGN,
    TBOX_UA_PROP_TEXT_ALIGN,
    TBOX_UA_PROP_BORDER_LEFT,
    TBOX_UA_PROP_OUTLINE,
    TBOX_UA_PROP_OUTLINE_OFFSET,
    TBOX_UA_PROP_MIN_HEIGHT,
    TBOX_UA_PROP_SCROLLBAR_WIDTH,
    /* Logical, so blocks and lists follow writing-mode and direction. */
    TBOX_UA_PROP_MARGIN_BLOCK,
    TBOX_UA_PROP_PADDING_INLINE_START,
    TBOX_UA_PROP_MARGIN_INLINE,
    TBOX_UA_PROP_CONTENT,
    TBOX_UA_PROP_BORDER_SPACING,
    TBOX_UA_PROP_BORDER_COLOR,
    TBOX_UA_PROP_BOX_SIZING,
} tbox_ua_property;

typedef enum tbox_ua_value_kind {
    TBOX_UA_VALUE_KEYWORD,
    TBOX_UA_VALUE_LENGTH,
    TBOX_UA_VALUE_QUAD,
    TBOX_UA_VALUE_BORDER,
    TBOX_UA_VALUE_COLOR,
} tbox_ua_value_kind;

typedef struct tbox_ua_declaration {
    tbox_ua_property property;
    tbox_ua_value_kind kind;
    union {
        tbox_ua_keyword keyword;
        tbox_ua_length length;
        tbox_ua_quad quad;
        tbox_ua_border border;
        tbox_ua_color color;
    } value;
} tbox_ua_declaration;

typedef enum tbox_ua_qualifier {
    TBOX_UA_QUALIFIER_NONE,
    TBOX_UA_QUALIFIER_FOCUS,
    TBOX_UA_QUALIFIER_INPUT_TYPE,
} tbox_ua_qualifier;

typedef struct tbox_ua_selector {
    const char *tag;
    tbox_ua_qualifier qualifier;
    const char *input_type;     /* only for INPUT_TYPE */
    const char *pseudo_class;   /* NULL, or a pseudo-class after the qualifier ("disabled") */
    const char *pseudo_element; /* NULL, or a control part ("slider-thumb") */
    const char *attribute;      /* NULL, or an attribute that must be present ("title") */
    const char *ancestors;      /* NULL, or space-separated ancestor tags: "ul ol" is `ul ol <tag>` */
} tbox_ua_selector;

typedef struct tbox_ua_rule {
    const tbox_ua_selector *selectors;
    size_t selector_count;
    const tbox_ua_declaration *declarations;
    size_t declaration_count;
} tbox_ua_rule;

static const char *tbox_ua_property_name(tbox_ua_property property) {
    switch (property) {
    case TBOX_UA_PROP_DISPLAY:
        return "display";
    case TBOX_UA_PROP_MARGIN:
        return "margin";
    case TBOX_UA_PROP_MARGIN_BLOCK:
        return "margin-block";
    case TBOX_UA_PROP_PADDING_INLINE_START:
        return "padding-inline-start";
    case TBOX_UA_PROP_MARGIN_INLINE:
        return "margin-inline";
    case TBOX_UA_PROP_CONTENT:
        return "content";
    case TBOX_UA_PROP_BORDER_SPACING:
        return "border-spacing";
    case TBOX_UA_PROP_FONT_SIZE:
        return "font-size";
    case TBOX_UA_PROP_FONT_WEIGHT:
        return "font-weight";
    case TBOX_UA_PROP_PADDING:
        return "padding";
    case TBOX_UA_PROP_LIST_STYLE_TYPE:
        return "list-style-type";
    case TBOX_UA_PROP_BORDER:
        return "border";
    case TBOX_UA_PROP_WIDTH:
        return "width";
    case TBOX_UA_PROP_HEIGHT:
        return "height";
    case TBOX_UA_PROP_BACKGROUND_COLOR:
        return "background-color";
    case TBOX_UA_PROP_BORDER_RADIUS:
        return "border-radius";
    case TBOX_UA_PROP_FONT_FAMILY:
        return "font-family";
    case TBOX_UA_PROP_WHITE_SPACE:
        return "white-space";
    case TBOX_UA_PROP_FONT_STYLE:
        return "font-style";
    case TBOX_UA_PROP_COLOR:
        return "color";
    case TBOX_UA_PROP_TEXT_DECORATION:
        return "text-decoration";
    case TBOX_UA_PROP_VERTICAL_ALIGN:
        return "vertical-align";
    case TBOX_UA_PROP_TEXT_ALIGN:
        return "text-align";
    case TBOX_UA_PROP_BORDER_LEFT:
        return "border-left";
    case TBOX_UA_PROP_OUTLINE:
        return "outline";
    case TBOX_UA_PROP_OUTLINE_OFFSET:
        return "outline-offset";
    case TBOX_UA_PROP_MIN_HEIGHT:
        return "min-height";
    case TBOX_UA_PROP_SCROLLBAR_WIDTH:
        return "scrollbar-width";
    case TBOX_UA_PROP_BORDER_COLOR:
        return "border-color";
    case TBOX_UA_PROP_BOX_SIZING:
        return "box-sizing";
    }
    return NULL;
}

static const char *tbox_ua_keyword_name(tbox_ua_keyword keyword) {
    switch (keyword) {
    case TBOX_UA_KW_BLOCK:
        return "block";
    case TBOX_UA_KW_INLINE:
        return "inline";
    case TBOX_UA_KW_INLINE_BLOCK:
        return "inline-block";
    case TBOX_UA_KW_TABLE: return "table";
    case TBOX_UA_KW_TABLE_ROW: return "table-row";
    case TBOX_UA_KW_TABLE_CELL: return "table-cell";
    case TBOX_UA_KW_TABLE_CAPTION: return "table-caption";
    case TBOX_UA_KW_TABLE_COLUMN: return "table-column";
    case TBOX_UA_KW_TABLE_COLUMN_GROUP: return "table-column-group";
    case TBOX_UA_KW_TABLE_ROW_GROUP: return "table-row-group";
    case TBOX_UA_KW_TABLE_HEADER_GROUP: return "table-header-group";
    case TBOX_UA_KW_TABLE_FOOTER_GROUP: return "table-footer-group";
    case TBOX_UA_KW_NONE:
        return "none";
    case TBOX_UA_KW_BOLD:
        return "bold";
    case TBOX_UA_KW_DISC:
        return "disc";
    case TBOX_UA_KW_DECIMAL:
        return "decimal";
    case TBOX_UA_KW_ITALIC:
        return "italic";
    case TBOX_UA_KW_PRE:
        return "pre";
    case TBOX_UA_KW_MONOSPACE:
        return "monospace";
    case TBOX_UA_KW_UNDERLINE:
        return "underline";
    case TBOX_UA_KW_LINE_THROUGH:
        return "line-through";
    case TBOX_UA_KW_SUB:
        return "sub";
    case TBOX_UA_KW_SUPER:
        return "super";
    case TBOX_UA_KW_CENTER:
        return "center";
    case TBOX_UA_KW_MIDDLE:
        return "middle";
    case TBOX_UA_KW_INHERIT:
        return "inherit";
    case TBOX_UA_KW_BORDER_BOX:
        return "border-box";
    case TBOX_UA_KW_THIN:
        return "thin";
    case TBOX_UA_KW_CIRCLE:
        return "circle";
    case TBOX_UA_KW_SQUARE:
        return "square";
    case TBOX_UA_KW_UNDERLINE_DOTTED:
        return "underline dotted";
    case TBOX_UA_KW_OPEN_QUOTE:
        return "open-quote";
    case TBOX_UA_KW_CLOSE_QUOTE:
        return "close-quote";
    }
    return NULL;
}

static tbox_ua_value_kind tbox_ua_expected_kind(tbox_ua_property property) {
    switch (property) {
    case TBOX_UA_PROP_MARGIN:
    case TBOX_UA_PROP_PADDING:
        return TBOX_UA_VALUE_QUAD;
    case TBOX_UA_PROP_FONT_SIZE:
    case TBOX_UA_PROP_WIDTH:
    case TBOX_UA_PROP_HEIGHT:
    case TBOX_UA_PROP_BORDER_RADIUS:
    case TBOX_UA_PROP_OUTLINE_OFFSET:
    case TBOX_UA_PROP_MIN_HEIGHT:
    case TBOX_UA_PROP_MARGIN_BLOCK:
    case TBOX_UA_PROP_MARGIN_INLINE:
    case TBOX_UA_PROP_PADDING_INLINE_START:
    case TBOX_UA_PROP_BORDER_SPACING:
        return TBOX_UA_VALUE_LENGTH;
    case TBOX_UA_PROP_BORDER:
    case TBOX_UA_PROP_BORDER_LEFT:
    case TBOX_UA_PROP_OUTLINE:
        return TBOX_UA_VALUE_BORDER;
    case TBOX_UA_PROP_COLOR:
    case TBOX_UA_PROP_BACKGROUND_COLOR:
    case TBOX_UA_PROP_BORDER_COLOR:
        return TBOX_UA_VALUE_COLOR;
    default:
        return TBOX_UA_VALUE_KEYWORD;
    }
}

static bool tbox_ua_keyword_matches_property(tbox_ua_property property, tbox_ua_keyword keyword) {
    switch (property) {
    case TBOX_UA_PROP_DISPLAY:
        return keyword == TBOX_UA_KW_BLOCK || keyword == TBOX_UA_KW_INLINE || keyword == TBOX_UA_KW_INLINE_BLOCK || keyword == TBOX_UA_KW_NONE ||
            (keyword >= TBOX_UA_KW_TABLE && keyword <= TBOX_UA_KW_TABLE_FOOTER_GROUP);
    case TBOX_UA_PROP_FONT_WEIGHT:
        return keyword == TBOX_UA_KW_BOLD;
    case TBOX_UA_PROP_LIST_STYLE_TYPE:
        return keyword == TBOX_UA_KW_DISC || keyword == TBOX_UA_KW_DECIMAL || keyword == TBOX_UA_KW_CIRCLE || keyword == TBOX_UA_KW_SQUARE;
    case TBOX_UA_PROP_FONT_FAMILY:
        return keyword == TBOX_UA_KW_MONOSPACE;
    case TBOX_UA_PROP_WHITE_SPACE:
        return keyword == TBOX_UA_KW_PRE;
    case TBOX_UA_PROP_FONT_STYLE:
        return keyword == TBOX_UA_KW_ITALIC;
    case TBOX_UA_PROP_TEXT_DECORATION:
        return keyword == TBOX_UA_KW_UNDERLINE || keyword == TBOX_UA_KW_LINE_THROUGH || keyword == TBOX_UA_KW_UNDERLINE_DOTTED;
    case TBOX_UA_PROP_CONTENT:
        return keyword == TBOX_UA_KW_OPEN_QUOTE || keyword == TBOX_UA_KW_CLOSE_QUOTE;
    case TBOX_UA_PROP_VERTICAL_ALIGN:
        return keyword == TBOX_UA_KW_SUB || keyword == TBOX_UA_KW_SUPER || keyword == TBOX_UA_KW_MIDDLE || keyword == TBOX_UA_KW_INHERIT;
    case TBOX_UA_PROP_TEXT_ALIGN:
        return keyword == TBOX_UA_KW_CENTER;
    case TBOX_UA_PROP_SCROLLBAR_WIDTH:
        return keyword == TBOX_UA_KW_THIN;
    case TBOX_UA_PROP_BOX_SIZING:
        return keyword == TBOX_UA_KW_BORDER_BOX;
    default:
        return false;
    }
}

static bool tbox_ua_format_length(tbox_ua_length length, char *buffer, size_t capacity) {
    const char *suffix = NULL;
    switch (length.unit) {
    case TBOX_UA_UNIT_PX:
        suffix = "px";
        break;
    case TBOX_UA_UNIT_EM:
        suffix = "em";
        break;
    case TBOX_UA_UNIT_PERCENT:
        suffix = "%";
        break;
    case TBOX_UA_UNIT_AUTO: {
        int written = snprintf(buffer, capacity, "auto");
        return written >= 0 && (size_t)written < capacity;
    }
    }
    if (suffix == NULL)
        return false;
    int number = tbox_number_format(buffer, capacity, length.value, 6);
    if (number < 0 || (size_t)number >= capacity)
        return false;
    int written = snprintf(buffer + number, capacity - (size_t)number, "%s", suffix);
    return written >= 0 && (size_t)written < capacity - (size_t)number;
}

static bool tbox_ua_format_color(tbox_ua_color color, char *buffer, size_t capacity) {
    if (color.a == 255) {
        int written = snprintf(buffer, capacity, "#%02x%02x%02x", color.r, color.g, color.b);
        return written >= 0 && (size_t)written < capacity;
    }
    char alpha[32];
    int alpha_length = tbox_number_format(alpha, sizeof(alpha), (double)color.a / 255.0, 17);
    if (alpha_length < 0 || (size_t)alpha_length >= sizeof(alpha))
        return false;
    int written = snprintf(buffer, capacity, "rgba(%u,%u,%u,%s)", color.r, color.g, color.b, alpha);
    return written >= 0 && (size_t)written < capacity;
}

static bool tbox_ua_format_value(const tbox_ua_declaration *declaration, char *buffer, size_t capacity) {
    if (declaration->kind != tbox_ua_expected_kind(declaration->property))
        return false;
    int written;
    switch (declaration->kind) {
    case TBOX_UA_VALUE_KEYWORD: {
        if (!tbox_ua_keyword_matches_property(declaration->property, declaration->value.keyword))
            return false;
        const char *name = tbox_ua_keyword_name(declaration->value.keyword);
        if (name == NULL)
            return false;
        written = snprintf(buffer, capacity, "%s", name);
        break;
    }
    case TBOX_UA_VALUE_LENGTH:
        return tbox_ua_format_length(declaration->value.length, buffer, capacity);
    case TBOX_UA_VALUE_QUAD: {
        char top[48], right[48], bottom[48], left[48];
        tbox_ua_quad quad = declaration->value.quad;
        if (!tbox_ua_format_length(quad.top, top, sizeof(top)) || !tbox_ua_format_length(quad.right, right, sizeof(right)) || !tbox_ua_format_length(quad.bottom, bottom, sizeof(bottom)) || !tbox_ua_format_length(quad.left, left, sizeof(left)))
            return false;
        written = snprintf(buffer, capacity, "%s %s %s %s", top, right, bottom, left);
        break;
    }
    case TBOX_UA_VALUE_BORDER: {
        char width[48], color[48];
        tbox_ua_border border = declaration->value.border;
        if (border.style != TBOX_UA_BORDER_SOLID || !tbox_ua_format_length(border.width, width, sizeof(width)) || !tbox_ua_format_color(border.color, color, sizeof(color)))
            return false;
        written = snprintf(buffer, capacity, "%s solid %s", width, color);
        break;
    }
    case TBOX_UA_VALUE_COLOR:
        return tbox_ua_format_color(declaration->value.color, buffer, capacity);
    default:
        return false;
    }
    return written >= 0 && (size_t)written < capacity;
}

static bool tbox_ua_copy_string(tbox_arena *arena, const char *source, tbox_string_view *out) {
    size_t length = strlen(source);
    char *copy    = tbox_arena_alloc(arena, length + 1);
    if (copy == NULL)
        return false;
    memcpy(copy, source, length + 1);
    *out = tbox_string_view_make(copy, length);
    return true;
}

static bool tbox_ua_build_selector(tbox_arena *arena, const tbox_ua_selector *definition, tbox_css_selector *selector) {
    tbox_string_view ancestors[4];
    size_t ancestor_count = 0;
    for (tbox_string_view rest = tbox_string_view_from_cstr(definition->ancestors != NULL ? definition->ancestors : ""); rest.size > 0;) {
        size_t length = 0;
        while (length < rest.size && rest.data[length] != ' ')
            length++;
        if (length > 0) {
            if (ancestor_count == sizeof(ancestors) / sizeof(ancestors[0]))
                return false;
            ancestors[ancestor_count++] = tbox_string_view_make(rest.data, length);
        }
        rest = tbox_string_view_make(rest.data + length, rest.size - length);
        if (rest.size > 0)
            rest = tbox_string_view_make(rest.data + 1, rest.size - 1);
    }
    size_t part_count          = ancestor_count + 1 + (definition->qualifier != TBOX_UA_QUALIFIER_NONE) + (definition->attribute != NULL) + (definition->pseudo_class != NULL) + (definition->pseudo_element != NULL);
    selector->simple_selectors = tbox_arena_alloc_zero(arena, part_count * sizeof(tbox_css_simple_selector));
    if (selector->simple_selectors == NULL)
        return false;
    selector->simple_selector_count = part_count;

    for (size_t a = 0; a < ancestor_count; a++) {
        tbox_css_simple_selector *ancestor = &selector->simple_selectors[a];
        char name[32];
        if (ancestors[a].size >= sizeof(name))
            return false;
        memcpy(name, ancestors[a].data, ancestors[a].size);
        name[ancestors[a].size]     = '\0';
        ancestor->kind              = TBOX_CSS_SIMPLE_SELECTOR_TYPE;
        ancestor->combinator_before = a == 0 ? TBOX_CSS_COMBINATOR_NONE : TBOX_CSS_COMBINATOR_DESCENDANT;
        if (!tbox_ua_copy_string(arena, name, &ancestor->name))
            return false;
    }
    tbox_css_simple_selector *tag = &selector->simple_selectors[ancestor_count];
    tag->combinator_before        = ancestor_count > 0 ? TBOX_CSS_COMBINATOR_DESCENDANT : TBOX_CSS_COMBINATOR_NONE;
    if (strcmp(definition->tag, "*") == 0) {
        tag->kind = TBOX_CSS_SIMPLE_SELECTOR_UNIVERSAL;
        tag->name = tbox_string_view_make(NULL, 0);
    } else {
        tag->kind = TBOX_CSS_SIMPLE_SELECTOR_TYPE;
        if (!tbox_ua_copy_string(arena, definition->tag, &tag->name))
            return false;
    }

    size_t next = ancestor_count + 1;
    if (definition->attribute != NULL) {
        tbox_css_simple_selector *attribute = &selector->simple_selectors[next++];
        attribute->kind                     = TBOX_CSS_SIMPLE_SELECTOR_ATTRIBUTE;
        attribute->combinator_before        = TBOX_CSS_COMBINATOR_NONE;
        attribute->attribute_operator       = TBOX_CSS_ATTR_EXISTS;
        if (!tbox_ua_copy_string(arena, definition->attribute, &attribute->name))
            return false;
    }
    if (definition->qualifier != TBOX_UA_QUALIFIER_NONE) {
        tbox_css_simple_selector *qualifier = &selector->simple_selectors[next++];
        qualifier->combinator_before        = TBOX_CSS_COMBINATOR_NONE;
        if (definition->qualifier == TBOX_UA_QUALIFIER_FOCUS) {
            qualifier->kind = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO;
            if (!tbox_ua_copy_string(arena, "focus", &qualifier->name))
                return false;
        } else if (definition->qualifier == TBOX_UA_QUALIFIER_INPUT_TYPE && definition->input_type != NULL) {
            qualifier->kind               = TBOX_CSS_SIMPLE_SELECTOR_ATTRIBUTE;
            qualifier->attribute_operator = TBOX_CSS_ATTR_EQUALS;
            if (!tbox_ua_copy_string(arena, "type", &qualifier->name) || !tbox_ua_copy_string(arena, definition->input_type, &qualifier->attribute_value))
                return false;
        } else {
            return false;
        }
    }
    if (definition->pseudo_class != NULL) {
        tbox_css_simple_selector *pseudo = &selector->simple_selectors[next++];
        pseudo->kind                     = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO;
        pseudo->combinator_before        = TBOX_CSS_COMBINATOR_NONE;
        if (!tbox_ua_copy_string(arena, definition->pseudo_class, &pseudo->name))
            return false;
    }
    if (definition->pseudo_element != NULL) {
        /* Named with its "::" prefix, as the CSS parser stores it. */
        char name[64];
        int length                       = snprintf(name, sizeof(name), "::%s", definition->pseudo_element);
        tbox_css_simple_selector *pseudo = &selector->simple_selectors[next++];
        pseudo->kind                     = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO;
        pseudo->combinator_before        = TBOX_CSS_COMBINATOR_NONE;
        if (length < 0 || (size_t)length >= sizeof(name) || !tbox_ua_copy_string(arena, name, &pseudo->name))
            return false;
    }
    return true;
}

static tbox_css_stylesheet *tbox_ua_build_stylesheet(const tbox_ua_rule *rules, size_t rule_count) {
    tbox_css_stylesheet *stylesheet = tbox_css_stylesheet_create_empty();
    if (stylesheet == NULL)
        return NULL;
    tbox_arena *arena    = &stylesheet->arena;
    stylesheet->rulesets = tbox_arena_alloc_zero(arena, rule_count * sizeof(tbox_css_ruleset));
    if (stylesheet->rulesets == NULL)
        goto fail;
    stylesheet->ruleset_count = rule_count;

    for (size_t r = 0; r < rule_count; ++r) {
        const tbox_ua_rule *definition = &rules[r];
        tbox_css_ruleset *ruleset      = &stylesheet->rulesets[r];
        ruleset->selector_count        = definition->selector_count;
        ruleset->selectors             = tbox_arena_alloc_zero(arena, ruleset->selector_count * sizeof(tbox_css_selector));
        ruleset->declaration_count     = definition->declaration_count;
        ruleset->declarations          = tbox_arena_alloc_zero(arena, ruleset->declaration_count * sizeof(tbox_css_declaration));
        if (ruleset->selectors == NULL || ruleset->declarations == NULL)
            goto fail;

        for (size_t s = 0; s < ruleset->selector_count; ++s) {
            if (!tbox_ua_build_selector(arena, &definition->selectors[s], &ruleset->selectors[s]))
                goto fail;
        }
        for (size_t d = 0; d < ruleset->declaration_count; ++d) {
            const tbox_ua_declaration *source = &definition->declarations[d];
            tbox_css_declaration *target      = &ruleset->declarations[d];
            const char *property              = tbox_ua_property_name(source->property);
            char value[256];
            if (property == NULL || !tbox_ua_format_value(source, value, sizeof(value)) || !tbox_ua_copy_string(arena, property, &target->property) || !tbox_ua_copy_string(arena, value, &target->value))
                goto fail;
        }
    }
    if (!tbox_css_stylesheet_index_rules(stylesheet))
        goto fail;
    return stylesheet;

fail:
    tbox_css_stylesheet_destroy(stylesheet);
    return NULL;
}

tbox_ua_style_config tbox_ua_style_config_default(void) {
    tbox_ua_style_config config;
    config.font.base_px         = 16.0;
    config.font.heading_em[0]   = 2.0;
    config.font.heading_em[1]   = 1.5;
    config.font.heading_em[2]   = 1.17;
    config.font.heading_em[3]   = 1.0;
    config.font.heading_em[4]   = 0.83;
    config.font.heading_em[5]   = 0.67;
    config.margin.heading_px[0] = 21.0;
    config.margin.heading_px[1] = 19.0;
    config.margin.heading_px[2] = 18.0;
    config.margin.heading_px[3] = 21.0;
    config.margin.heading_px[4] = 22.0;
    config.margin.heading_px[5] = 25.0;
    config.margin.paragraph_px  = 16.0;
    config.margin.body_px       = 8.0;
    config.margin.list_px       = 16.0;
    config.margin.hr_px         = 8.0;
    config.list_padding_left_px = 40.0;
    config.hr_height_px         = 2.0;
    return config;
}

/* Compact initializers keep the fixed UA rules readable. Numeric values are
 * still real typed lengths, not preformatted CSS fragments. */
#define UA_KW(property, kw)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (property), TBOX_UA_VALUE_KEYWORD, {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   \
            .keyword = (kw)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    \
        }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    }
#define UA_LEN(property, amount, unit)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (property), TBOX_UA_VALUE_LENGTH, {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    \
            .length = {(amount), (unit) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
        }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    }
#define UA_QUAD(property, top, right, bottom, left)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (property), TBOX_UA_VALUE_QUAD, {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
            .quad = {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
                { (top),    TBOX_UA_UNIT_PX },                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    \
                { (right),  TBOX_UA_UNIT_PX },                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  \
                { (bottom), TBOX_UA_UNIT_PX },                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 \
                { (left),   TBOX_UA_UNIT_PX }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    \
            }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  \
        }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    }
#define UA_COLOR(property, red, green, blue)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (property), TBOX_UA_VALUE_COLOR, {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     \
            .color = { (red), (green), (blue), 255 }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           \
        }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    }
#define UA_BORDER(width, red, green, blue)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        TBOX_UA_PROP_BORDER, TBOX_UA_VALUE_BORDER, {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           \
            .border = {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        \
                { (width), TBOX_UA_UNIT_PX },                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  \
                TBOX_UA_BORDER_SOLID,                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
                { (red), (green), (blue), 255 }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                \
            }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  \
        }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    }

#define UA_DECLARATIONS(...)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   \
    (const tbox_ua_declaration[]) {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            \
        __VA_ARGS__                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            \
    }
#define UA_DECLARATION_COUNT(...) (sizeof(UA_DECLARATIONS(__VA_ARGS__)) / sizeof(tbox_ua_declaration))
#define UA_RULE_1(tag, ...) { (const tbox_ua_selector[]){ { (tag), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL } }, 1, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
#define UA_RULE_2(tag_a, tag_b, ...)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (const tbox_ua_selector[]){ { (tag_a), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (tag_b), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL } }, \
         2, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         \
            }
#define UA_RULE_3(a, b, c, ...)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (const tbox_ua_selector[]){ { (a), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (b), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (c), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL } }, \
         3, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              \
    }
#define UA_RULE_4(a, b, c, d, ...)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (const tbox_ua_selector[]){ { (a), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (b), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (c), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (d), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL } }, \
         4, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           \
    }
#define UA_RULE_5(a, b, c, d, e, ...)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (const tbox_ua_selector[]){ { (a), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (b), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (c), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (d), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (e), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL } }, \
         5, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        \
    }
#define UA_RULE_6(a, b, c, d, e, f, ...)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (const tbox_ua_selector[]){ { (a), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (b), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (c), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (d), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (e), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL }, { (f), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, NULL } }, \
         6, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     \
    }
#define UA_RULE_FOCUS(tag, ...) { (const tbox_ua_selector[]){ { (tag), TBOX_UA_QUALIFIER_FOCUS, NULL, NULL, NULL, NULL, NULL } }, 1, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
#define UA_RULE_INPUT_TYPE(input_type, ...) { (const tbox_ua_selector[]){ { "input", TBOX_UA_QUALIFIER_INPUT_TYPE, (input_type), NULL, NULL, NULL, NULL } }, 1, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
/* Control parts: `tag::part`, `input[type=t]::part`, `input[type=t]:state::part`. */
#define UA_RULE_TAG_STATE(tag, state, ...) { (const tbox_ua_selector[]){ { (tag), TBOX_UA_QUALIFIER_NONE, NULL, (state), NULL, NULL, NULL } }, 1, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
#define UA_RULE_TAG_PART(tag, part, ...) { (const tbox_ua_selector[]){ { (tag), TBOX_UA_QUALIFIER_NONE, NULL, NULL, (part), NULL, NULL } }, 1, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
#define UA_RULE_INPUT_PART(input_type, state, part, ...) { (const tbox_ua_selector[]){ { "input", TBOX_UA_QUALIFIER_INPUT_TYPE, (input_type), (state), (part), NULL, NULL } }, 1, UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
/* `tag[attribute]`, `tag::part` with ancestors ("ul ol" = `ul ol tag`),
 * and a rule over a parenthesized selector array. */
#define UA_SEL_ATTR(tag, attribute) { (tag), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, (attribute), NULL }
#define UA_SEL_DESC(ancestors, tag) { (tag), TBOX_UA_QUALIFIER_NONE, NULL, NULL, NULL, NULL, (ancestors) }
#define UA_SEL_PART(tag, part) { (tag), TBOX_UA_QUALIFIER_NONE, NULL, NULL, (part), NULL, NULL }
/* `tag:state` and `input[type=t]:state`. */
#define UA_SEL_STATE(tag, state) { (tag), TBOX_UA_QUALIFIER_NONE, NULL, (state), NULL, NULL, NULL }
#define UA_SEL_INPUT_STATE(input_type, state) { "input", TBOX_UA_QUALIFIER_INPUT_TYPE, (input_type), (state), NULL, NULL, NULL }
#define UA_COLOR_A(property, red, green, blue, alpha) { (property), TBOX_UA_VALUE_COLOR, { .color = { (red), (green), (blue), (alpha) } } }
#define UA_RULE_SELECTORS(count, selectors, ...) { (selectors), (count), UA_DECLARATIONS(__VA_ARGS__), UA_DECLARATION_COUNT(__VA_ARGS__) }
#define UA_BORDER_SIDE(property, width, red, green, blue)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
        (property), TBOX_UA_VALUE_BORDER, {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    \
            .border = {                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        \
                { (width), TBOX_UA_UNIT_PX },                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  \
                TBOX_UA_BORDER_SOLID,                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          \
                { (red), (green), (blue), 255 }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                \
            }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  \
        }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      \
    }

/* Focus ring: an outline over the 1px border and 1px beyond it, in the UA
 * border's gray. An outline takes no layout space, so focusing a control
 * moves nothing (a thicker border would grow the box and shift its content
 * and neighbors). A document `border-color` leaves it gray; only
 * `outline-color` changes it. */
#define UA_FOCUS_RING UA_BORDER_SIDE(TBOX_UA_PROP_OUTLINE, 2, 128, 128, 128), UA_LEN(TBOX_UA_PROP_OUTLINE_OFFSET, -1, TBOX_UA_UNIT_PX)

tbox_css_stylesheet *tbox_ua_stylesheet_create(tbox_ua_style_config config) {
    /* One rule per original ruleset, in the original order. Keeping a
     * separate declaration for every property preserves cascade order. */
    const tbox_ua_rule rules[] = {
        UA_RULE_1("body", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_QUAD(TBOX_UA_PROP_MARGIN, config.margin.body_px, config.margin.body_px, config.margin.body_px, config.margin.body_px), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.base_px / 16.0, TBOX_UA_UNIT_EM)),
        UA_RULE_1("div", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("article", "aside", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("main", "nav", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("header", "footer", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("section", "search", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("hgroup", "address", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("figure", "figcaption", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("html", "form", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("blockquote", "menu", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("dl", "dt", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_1("dd", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_2("details", "summary", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_1("summary", UA_QUAD(TBOX_UA_PROP_PADDING, 2, 0, 2, 18)),
        /* As browsers: padding 0.35em 0.75em 0.625em at 16px, 2px inline
         * margins, a 2px inline padding around the legend. */
        UA_RULE_1("fieldset", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_BORDER(1, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_PADDING, 6, 12, 10, 12), UA_QUAD(TBOX_UA_PROP_MARGIN, 0, 2, 0, 2)),
        UA_RULE_1("legend", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_QUAD(TBOX_UA_PROP_PADDING, 0, 2, 0, 2)),
        UA_RULE_1("ruby", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK)),
        UA_RULE_1("rt", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_LEN(TBOX_UA_PROP_FONT_SIZE, 50, TBOX_UA_UNIT_PERCENT)),
        UA_RULE_1("rp", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_NONE)),
        UA_RULE_1("h1", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.heading_em[0], TBOX_UA_UNIT_EM), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.heading_px[0], TBOX_UA_UNIT_PX)),
        UA_RULE_1("h2", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.heading_em[1], TBOX_UA_UNIT_EM), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.heading_px[1], TBOX_UA_UNIT_PX)),
        UA_RULE_1("h3", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.heading_em[2], TBOX_UA_UNIT_EM), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.heading_px[2], TBOX_UA_UNIT_PX)),
        UA_RULE_1("h4", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.heading_em[3], TBOX_UA_UNIT_EM), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.heading_px[3], TBOX_UA_UNIT_PX)),
        UA_RULE_1("h5", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.heading_em[4], TBOX_UA_UNIT_EM), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.heading_px[4], TBOX_UA_UNIT_PX)),
        UA_RULE_1("h6", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_FONT_SIZE, config.font.heading_em[5], TBOX_UA_UNIT_EM), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.heading_px[5], TBOX_UA_UNIT_PX)),
        UA_RULE_1("p", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.paragraph_px, TBOX_UA_UNIT_PX)),
        UA_RULE_2("ul", "ol", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.list_px, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_PADDING_INLINE_START, config.list_padding_left_px, TBOX_UA_UNIT_PX)),
        UA_RULE_1("ul", UA_KW(TBOX_UA_PROP_LIST_STYLE_TYPE, TBOX_UA_KW_DISC)),
        UA_RULE_1("ol", UA_KW(TBOX_UA_PROP_LIST_STYLE_TYPE, TBOX_UA_KW_DECIMAL)),
        /* Nested lists: no block margins; an unordered list's bullet turns
         * to a circle one level down and a square two or more levels down. */
        UA_RULE_SELECTORS(4, ((const tbox_ua_selector[]){ UA_SEL_DESC("ul", "ul"), UA_SEL_DESC("ol", "ul"), UA_SEL_DESC("ul", "ol"), UA_SEL_DESC("ol", "ol") }), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, 0, TBOX_UA_UNIT_PX)),
        UA_RULE_SELECTORS(2, ((const tbox_ua_selector[]){ UA_SEL_DESC("ul", "ul"), UA_SEL_DESC("ol", "ul") }), UA_KW(TBOX_UA_PROP_LIST_STYLE_TYPE, TBOX_UA_KW_CIRCLE)),
        UA_RULE_SELECTORS(4, ((const tbox_ua_selector[]){ UA_SEL_DESC("ul ul", "ul"), UA_SEL_DESC("ul ol", "ul"), UA_SEL_DESC("ol ul", "ul"), UA_SEL_DESC("ol ol", "ul") }), UA_KW(TBOX_UA_PROP_LIST_STYLE_TYPE, TBOX_UA_KW_SQUARE)),
        UA_RULE_2("blockquote", "figure", UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.paragraph_px, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_MARGIN_INLINE, config.list_padding_left_px, TBOX_UA_UNIT_PX)),
        UA_RULE_1("address", UA_KW(TBOX_UA_PROP_FONT_STYLE, TBOX_UA_KW_ITALIC)),
        UA_RULE_1("li", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK)),
        UA_RULE_1("button", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK), UA_BORDER(1, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_PADDING, 4, 4, 4, 4), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 4, TBOX_UA_UNIT_PX)),
        UA_RULE_FOCUS("button", UA_FOCUS_RING),
        UA_RULE_1("input", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK), UA_LEN(TBOX_UA_PROP_WIDTH, 240, TBOX_UA_UNIT_PX), UA_BORDER(1, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_PADDING, 4, 4, 4, 4), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 4, TBOX_UA_UNIT_PX)),
        UA_RULE_FOCUS("input", UA_FOCUS_RING),
        UA_RULE_INPUT_TYPE("checkbox", UA_LEN(TBOX_UA_PROP_WIDTH, 12, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 12, TBOX_UA_UNIT_PX), UA_QUAD(TBOX_UA_PROP_PADDING, 0, 0, 0, 0), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 2, TBOX_UA_UNIT_PX)),
        UA_RULE_INPUT_TYPE("color", UA_LEN(TBOX_UA_PROP_WIDTH, 48, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 24, TBOX_UA_UNIT_PX), UA_QUAD(TBOX_UA_PROP_PADDING, 2, 2, 2, 2), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("date", UA_LEN(TBOX_UA_PROP_WIDTH, 120, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("datetime-local", UA_LEN(TBOX_UA_PROP_WIDTH, 175, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("time", UA_LEN(TBOX_UA_PROP_WIDTH, 92, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("week", UA_LEN(TBOX_UA_PROP_WIDTH, 105, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("file", UA_LEN(TBOX_UA_PROP_WIDTH, 240, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 24, TBOX_UA_UNIT_PX), UA_QUAD(TBOX_UA_PROP_PADDING, 2, 2, 2, 2), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("hidden", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_NONE)),
        UA_RULE_INPUT_TYPE("image", UA_LEN(TBOX_UA_PROP_WIDTH, 0, TBOX_UA_UNIT_AUTO), UA_QUAD(TBOX_UA_PROP_PADDING, 0, 0, 0, 0), UA_BORDER(0, 128, 128, 128), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 0, TBOX_UA_UNIT_PX)),
        UA_RULE_INPUT_TYPE("month", UA_LEN(TBOX_UA_PROP_WIDTH, 100, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("number", UA_LEN(TBOX_UA_PROP_WIDTH, 120, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("radio", UA_LEN(TBOX_UA_PROP_WIDTH, 12, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 12, TBOX_UA_UNIT_PX), UA_QUAD(TBOX_UA_PROP_PADDING, 0, 0, 0, 0), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 7, TBOX_UA_UNIT_PX)),
        UA_RULE_INPUT_TYPE("range", UA_LEN(TBOX_UA_PROP_WIDTH, 160, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 20, TBOX_UA_UNIT_PX), UA_QUAD(TBOX_UA_PROP_PADDING, 0, 0, 0, 0), UA_BORDER(0, 128, 128, 128), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 0, TBOX_UA_UNIT_PX)),
        UA_RULE_INPUT_TYPE("reset", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("search", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_INPUT_TYPE("submit", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_1("select", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK), UA_LEN(TBOX_UA_PROP_WIDTH, 240, TBOX_UA_UNIT_PX), UA_BORDER(1, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_PADDING, 4, 4, 4, 4), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 4, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_FOCUS("select", UA_FOCUS_RING),
        UA_RULE_1("textarea", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK), UA_BORDER(1, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_PADDING, 4, 4, 4, 4), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 4, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_FOCUS("textarea", UA_FOCUS_RING),
        /* Disabled controls (as Firefox draws them): gray text, which also
         * grays checkbox/radio marks, the select arrow and the number and
         * search icons; a faint border; white backgrounds at half alpha. */
        UA_RULE_SELECTORS(4, ((const tbox_ua_selector[]){ UA_SEL_STATE("input", "disabled"), UA_SEL_STATE("button", "disabled"), UA_SEL_STATE("select", "disabled"), UA_SEL_STATE("textarea", "disabled") }), UA_COLOR(TBOX_UA_PROP_COLOR, 109, 109, 109), UA_COLOR(TBOX_UA_PROP_BORDER_COLOR, 220, 221, 225)),
        UA_RULE_SELECTORS(15, ((const tbox_ua_selector[]){ UA_SEL_STATE("select", "disabled"), UA_SEL_STATE("textarea", "disabled"), UA_SEL_INPUT_STATE("checkbox", "disabled"), UA_SEL_INPUT_STATE("color", "disabled"), UA_SEL_INPUT_STATE("date", "disabled"), UA_SEL_INPUT_STATE("datetime-local", "disabled"), UA_SEL_INPUT_STATE("time", "disabled"), UA_SEL_INPUT_STATE("week", "disabled"), UA_SEL_INPUT_STATE("file", "disabled"), UA_SEL_INPUT_STATE("month", "disabled"), UA_SEL_INPUT_STATE("number", "disabled"), UA_SEL_INPUT_STATE("radio", "disabled"), UA_SEL_INPUT_STATE("reset", "disabled"), UA_SEL_INPUT_STATE("search", "disabled"), UA_SEL_INPUT_STATE("submit", "disabled") }), UA_COLOR_A(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255, 128)),
        UA_RULE_2("progress", "meter", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK), UA_LEN(TBOX_UA_PROP_WIDTH, 160, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 16, TBOX_UA_UNIT_PX)),
        UA_RULE_1("hr", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_LEN(TBOX_UA_PROP_HEIGHT, config.hr_height_px, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_MARGIN, config.margin.hr_px, 0, config.margin.hr_px, 0)),
        UA_RULE_1("pre", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_BLOCK), UA_KW(TBOX_UA_PROP_FONT_FAMILY, TBOX_UA_KW_MONOSPACE), UA_KW(TBOX_UA_PROP_WHITE_SPACE, TBOX_UA_KW_PRE), UA_LEN(TBOX_UA_PROP_MARGIN_BLOCK, config.margin.paragraph_px, TBOX_UA_UNIT_PX)),
        UA_RULE_2("b", "strong", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD)),
        UA_RULE_2("i", "em", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_FONT_STYLE, TBOX_UA_KW_ITALIC)),
        UA_RULE_1("span", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE)),
        UA_RULE_1("a", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE)),
        /* Only a link (an <a> with href) looks like one. */
        UA_RULE_TAG_STATE("a", "any-link", UA_COLOR(TBOX_UA_PROP_COLOR, 0, 0, 255), UA_KW(TBOX_UA_PROP_TEXT_DECORATION, TBOX_UA_KW_UNDERLINE)),
        UA_RULE_1("svg", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK)),
        UA_RULE_1("img", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE)),
        UA_RULE_1("small", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_LEN(TBOX_UA_PROP_FONT_SIZE, 80, TBOX_UA_UNIT_PERCENT)),
        UA_RULE_1("mark", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 0)),
        UA_RULE_1("del", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_TEXT_DECORATION, TBOX_UA_KW_LINE_THROUGH)),
        UA_RULE_1("ins", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_TEXT_DECORATION, TBOX_UA_KW_UNDERLINE)),
        UA_RULE_1("sub", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_LEN(TBOX_UA_PROP_FONT_SIZE, 75, TBOX_UA_UNIT_PERCENT), UA_KW(TBOX_UA_PROP_VERTICAL_ALIGN, TBOX_UA_KW_SUB)),
        UA_RULE_1("sup", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_LEN(TBOX_UA_PROP_FONT_SIZE, 75, TBOX_UA_UNIT_PERCENT), UA_KW(TBOX_UA_PROP_VERTICAL_ALIGN, TBOX_UA_KW_SUPER)),
        UA_RULE_6("abbr", "acronym", "bdi", "bdo", "data", "time", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE)),
        UA_RULE_4("font", "label", "q", "wbr", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE)),
        UA_RULE_SELECTORS(2, ((const tbox_ua_selector[]){ UA_SEL_ATTR("abbr", "title"), UA_SEL_ATTR("acronym", "title") }), UA_KW(TBOX_UA_PROP_TEXT_DECORATION, TBOX_UA_KW_UNDERLINE_DOTTED)),
        UA_RULE_TAG_PART("input", "placeholder", UA_COLOR(TBOX_UA_PROP_COLOR, 117, 117, 117)),
        UA_RULE_TAG_PART("textarea", "placeholder", UA_COLOR(TBOX_UA_PROP_COLOR, 117, 117, 117)),
        UA_RULE_TAG_PART("q", "before", UA_KW(TBOX_UA_PROP_CONTENT, TBOX_UA_KW_OPEN_QUOTE)),
        UA_RULE_TAG_PART("q", "after", UA_KW(TBOX_UA_PROP_CONTENT, TBOX_UA_KW_CLOSE_QUOTE)),
        UA_RULE_1("output", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE)),
        UA_RULE_1("u", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_TEXT_DECORATION, TBOX_UA_KW_UNDERLINE)),
        UA_RULE_2("s", "strike", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_TEXT_DECORATION, TBOX_UA_KW_LINE_THROUGH)),
        UA_RULE_4("code", "kbd", "samp", "tt", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_FONT_FAMILY, TBOX_UA_KW_MONOSPACE)),
        UA_RULE_3("cite", "dfn", "var", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_KW(TBOX_UA_PROP_FONT_STYLE, TBOX_UA_KW_ITALIC)),
        UA_RULE_1("big", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE), UA_LEN(TBOX_UA_PROP_FONT_SIZE, 1.2, TBOX_UA_UNIT_EM)),
        UA_RULE_5("head", "title", "template", "dialog", "datalist", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_NONE)),
        UA_RULE_5("audio", "video", "object", "embed", "track", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_INLINE_BLOCK), UA_BORDER(1, 128, 128, 128), UA_QUAD(TBOX_UA_PROP_PADDING, 8, 8, 8, 8), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 245, 245, 245)),
        UA_RULE_SELECTORS(1, ((const tbox_ua_selector[]){ UA_SEL_ATTR("*", "hidden") }), UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_NONE)),
        UA_RULE_1("table", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE)),
        UA_RULE_1("tr", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_ROW)),
        UA_RULE_2("td", "th", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_CELL)),
        UA_RULE_1("thead", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_HEADER_GROUP)),
        UA_RULE_1("tbody", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_ROW_GROUP)),
        UA_RULE_1("tfoot", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_FOOTER_GROUP)),
        UA_RULE_1("caption", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_CAPTION)),
        UA_RULE_1("col", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_COLUMN)),
        UA_RULE_1("colgroup", UA_KW(TBOX_UA_PROP_DISPLAY, TBOX_UA_KW_TABLE_COLUMN_GROUP)),
        UA_RULE_1("caption", UA_KW(TBOX_UA_PROP_TEXT_ALIGN, TBOX_UA_KW_CENTER)),
        UA_RULE_1("th", UA_KW(TBOX_UA_PROP_FONT_WEIGHT, TBOX_UA_KW_BOLD), UA_KW(TBOX_UA_PROP_TEXT_ALIGN, TBOX_UA_KW_CENTER)),
        UA_RULE_1("table", UA_LEN(TBOX_UA_PROP_BORDER_SPACING, 2, TBOX_UA_UNIT_PX), UA_KW(TBOX_UA_PROP_BOX_SIZING, TBOX_UA_KW_BORDER_BOX)),
        UA_RULE_2("td", "th", UA_QUAD(TBOX_UA_PROP_PADDING, 1, 1, 1, 1)),
        UA_RULE_3("thead", "tbody", "tfoot", UA_KW(TBOX_UA_PROP_VERTICAL_ALIGN, TBOX_UA_KW_MIDDLE)),
        UA_RULE_3("tr", "td", "th", UA_KW(TBOX_UA_PROP_VERTICAL_ALIGN, TBOX_UA_KW_INHERIT)),
        UA_RULE_SELECTORS(1, ((const tbox_ua_selector[]){ UA_SEL_DESC("table >", "tr") }), UA_KW(TBOX_UA_PROP_VERTICAL_ALIGN, TBOX_UA_KW_MIDDLE)),
        /* Control parts (docs/10-formularios-e-controles.md, "Partes dos
         * controles"). Fills, thumbs and marks declare no color: they
         * default to accent-color in the painters. */
        UA_RULE_INPUT_PART("range", NULL, "slider-track", UA_LEN(TBOX_UA_PROP_HEIGHT, 4, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 205, 210, 216)),
        UA_RULE_INPUT_PART("range", NULL, "slider-thumb", UA_LEN(TBOX_UA_PROP_WIDTH, 14, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 14, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 50, TBOX_UA_UNIT_PERCENT)),
        UA_RULE_INPUT_PART("range", "disabled", "slider-track", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 232, 234, 238)),
        UA_RULE_INPUT_PART("range", "disabled", "slider-fill", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 193, 195, 204)),
        UA_RULE_INPUT_PART("range", "disabled", "slider-thumb", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 143, 143, 157)),
        UA_RULE_TAG_PART("progress", "slider-track", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 205, 210, 216)),
        UA_RULE_TAG_PART("meter", "slider-track", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 205, 210, 216)),
        /* The open <select> list (docs/10-formularios-e-controles.md,
         * "Lista do select"): its box, and the <option>/<optgroup> rows,
         * the highlighted option matching :hover. */
        UA_RULE_TAG_PART("select", "picker(select)", UA_BORDER(1, 105, 112, 122), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 255, 255, 255)),
        UA_RULE_2("option", "optgroup", UA_QUAD(TBOX_UA_PROP_PADDING, 4, 7, 4, 7)),
        UA_RULE_TAG_STATE("option", "hover", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 65, 115, 195), UA_COLOR(TBOX_UA_PROP_COLOR, 255, 255, 255)),
        UA_RULE_TAG_STATE("option", "disabled", UA_COLOR(TBOX_UA_PROP_COLOR, 145, 145, 145)),
        UA_RULE_TAG_STATE("optgroup", "disabled", UA_COLOR(TBOX_UA_PROP_COLOR, 145, 145, 145)),
        UA_RULE_TAG_PART("select", "picker-icon", UA_LEN(TBOX_UA_PROP_WIDTH, 10, TBOX_UA_UNIT_PX), UA_LEN(TBOX_UA_PROP_HEIGHT, 6, TBOX_UA_UNIT_PX)),
        UA_RULE_INPUT_PART("number", NULL, "step-control", UA_LEN(TBOX_UA_PROP_WIDTH, 16, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 238, 240, 243), UA_BORDER_SIDE(TBOX_UA_PROP_BORDER_LEFT, 1, 175, 180, 188)),
        UA_RULE_INPUT_PART("search", NULL, "clear-icon", UA_LEN(TBOX_UA_PROP_WIDTH, 16, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 245, 246, 248)),
        UA_RULE_INPUT_PART("file", NULL, "file-selector-button", UA_LEN(TBOX_UA_PROP_WIDTH, 88, TBOX_UA_UNIT_PX), UA_BORDER(1, 118, 124, 134), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 3, TBOX_UA_UNIT_PX), UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 240, 242, 246), UA_COLOR(TBOX_UA_PROP_COLOR, 25, 25, 25)),
        UA_RULE_INPUT_PART("file", "disabled", "file-selector-button", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 232, 232, 232), UA_COLOR(TBOX_UA_PROP_COLOR, 140, 140, 140)),
        /* Scrollbar of any scrolling box, discreet by default: thin, a
         * transparent track (the painter's fallback, so scrollbar-color
         * still colors it) and a pill thumb inset 1px, transparent around
         * it on any background. The colors otherwise come from
         * scrollbar-color in the painter. */
        UA_RULE_1("*", UA_KW(TBOX_UA_PROP_SCROLLBAR_WIDTH, TBOX_UA_KW_THIN)),
        UA_RULE_TAG_PART("*", "-tbox-scrollbar-thumb", UA_QUAD(TBOX_UA_PROP_MARGIN, 1, 1, 1, 1), UA_LEN(TBOX_UA_PROP_BORDER_RADIUS, 50, TBOX_UA_UNIT_PERCENT), UA_LEN(TBOX_UA_PROP_MIN_HEIGHT, 18, TBOX_UA_UNIT_PX)),
        UA_RULE_TAG_PART("input", "selection", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 130, 175, 235)),
        UA_RULE_TAG_PART("textarea", "selection", UA_COLOR(TBOX_UA_PROP_BACKGROUND_COLOR, 130, 175, 235)),
    };

    return tbox_ua_build_stylesheet(rules, sizeof(rules) / sizeof(rules[0]));
}

#undef UA_KW
#undef UA_LEN
#undef UA_QUAD
#undef UA_COLOR
#undef UA_BORDER
#undef UA_DECLARATIONS
#undef UA_DECLARATION_COUNT
#undef UA_RULE_1
#undef UA_RULE_2
#undef UA_RULE_3
#undef UA_RULE_4
#undef UA_RULE_5
#undef UA_RULE_6
#undef UA_RULE_FOCUS
#undef UA_RULE_INPUT_TYPE
#undef UA_RULE_TAG_PART
#undef UA_RULE_TAG_STATE
#undef UA_RULE_INPUT_PART
#undef UA_BORDER_SIDE
#undef UA_SEL_ATTR
#undef UA_SEL_DESC
#undef UA_SEL_PART
#undef UA_SEL_STATE
#undef UA_SEL_INPUT_STATE
#undef UA_COLOR_A
#undef UA_RULE_SELECTORS
#undef UA_FOCUS_RING
