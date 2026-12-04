#include "tbox_style_internal.h"

#include <math.h>
#include "base/tbox_string.h"
#include "css_parser/tbox_css_tokenizer.h"

static bool tbox_style_value_is_one(tbox_string_view value, const char *const *words, size_t count) {
    for (size_t i = 0; i < count; i++) if (tbox_style_is(value, words[i])) return true;
    return false;
}

static int tbox_style_value_deferred(tbox_string_view value) {
    tbox_css_tokenizer tokenizer;
    tbox_css_token token;
    bool found = false;
    tbox_css_tokenizer_init(&tokenizer, value.data, value.size);
    do {
        tbox_css_tokenizer_next(&tokenizer, &token);
        if (token.type == TBOX_CSS_TOKEN_FUNCTION && tbox_style_is(token.text, "var")) {
            found = true;
            do { tbox_css_tokenizer_next(&tokenizer, &token); } while (token.type == TBOX_CSS_TOKEN_S);
            if (token.type != TBOX_CSS_TOKEN_IDENT || token.text.size <= 2 || token.text.data[0] != '-' || token.text.data[1] != '-') return -1;
            do { tbox_css_tokenizer_next(&tokenizer, &token); } while (token.type == TBOX_CSS_TOKEN_S);
            if (token.type != TBOX_CSS_TOKEN_COMMA && token.type != TBOX_CSS_TOKEN_RPAREN) return -1;
        }
    } while (token.type != TBOX_CSS_TOKEN_EOF);
    return found ? 1 : 0;
}

static bool tbox_style_value_color(tbox_string_view value, unsigned depth) {
    tbox_css_rgba color;
    if (tbox_style_is(value, "currentColor") || tbox_css_color_parse(value, &color)) return true;
    tbox_string_view args, parts[2];
    if (depth >= 16 || !tbox_style_function_args(value, "light-dark", &args) ||
        tbox_style_split_top_level(args, ',', parts, 2) != 2) return false;
    return tbox_style_value_color(parts[0], depth + 1) && tbox_style_value_color(parts[1], depth + 1);
}

static bool tbox_style_value_length(tbox_string_view value, const tbox_style_units *units, bool allow_auto, bool negative) {
    tbox_style_length length;
    if (!tbox_style_parse_spacing_length(value, units, &length)) return false;
    if (length.kind == TBOX_STYLE_LENGTH_AUTO) return allow_auto;
    if (negative || value.data[0] != '-') return true;
    /* Literal negatives are outside nonnegative grammars. Math functions
     * are valid syntax and clamp at computation/use time. */
    return length.value >= 0.0;
}

bool tbox_style_values_declaration_valid(tbox_string_view name, tbox_string_view value) {
    value = tbox_string_view_trim_ascii_space(value);
    if (value.size == 0) return false;
    static const char *const wide[] = {"initial", "inherit", "unset", "revert", "revert-layer"};
    if (tbox_style_value_is_one(value, wide, sizeof(wide) / sizeof(wide[0]))) return true;
    int deferred = tbox_style_value_deferred(value);
    if (deferred != 0) return deferred > 0;
    if (tbox_style_is(name, "all")) return false;
    if (tbox_style_is(name, "overflow") || tbox_style_is(name, "overflow-x") || tbox_style_is(name, "overflow-y")) {
        static const char *const values[] = {"visible", "hidden", "clip", "auto", "scroll"};
        tbox_string_view tokens[3];
        size_t n = tbox_style_tokens(value, tokens, 3);
        if (n == 0 || n > (tbox_style_is(name, "overflow") ? 2u : 1u)) return false;
        for (size_t i = 0; i < n; i++)
            if (!tbox_style_value_is_one(tokens[i], values, sizeof(values) / sizeof(values[0]))) return false;
        return true;
    }
    if (tbox_style_is(name, "scroll-snap-type")) {
        if (tbox_style_is(value, "none")) return true;
        static const char *const axes[] = {"x", "y", "block", "inline", "both"};
        tbox_string_view tokens[3];
        size_t n = tbox_style_tokens(value, tokens, 3);
        return (n == 1 || n == 2) && tbox_style_value_is_one(tokens[0], axes, sizeof(axes) / sizeof(axes[0])) &&
            (n == 1 || tbox_style_is(tokens[1], "mandatory") || tbox_style_is(tokens[1], "proximity"));
    }
    if (tbox_style_is(name, "scroll-snap-align") || tbox_string_view_starts_with_ascii_ci(name, "overscroll-behavior")) {
        static const char *const aligns[] = {"none", "start", "end", "center"};
        static const char *const overscrolls[] = {"auto", "contain", "none"};
        bool snap = tbox_style_is(name, "scroll-snap-align");
        tbox_string_view tokens[3];
        size_t n = tbox_style_tokens(value, tokens, 3);
        if (n == 0 || n > (snap || tbox_style_is(name, "overscroll-behavior") ? 2u : 1u)) return false;
        for (size_t i = 0; i < n; i++)
            if (!tbox_style_value_is_one(tokens[i], snap ? aligns : overscrolls, snap ? 4 : 3)) return false;
        return true;
    }
    if (tbox_style_is(name, "scroll-snap-stop")) return tbox_style_is(value, "normal") || tbox_style_is(value, "always");
    if (tbox_style_is(name, "scroll-behavior")) return tbox_style_is(value, "auto") || tbox_style_is(value, "smooth");
    if (tbox_style_is(name, "display")) { tbox_style_display display; return tbox_style_parse_display(value, &display); }
    const tbox_style_units units = {.font_size = 16, .root_font_size = 16, .viewport_width = 800, .viewport_height = 600,
        .container_inline = 100, .container_block = 100, .zoom = 1};
    static const char *const colors[] = {"color", "background-color", "outline-color", "column-rule-color", "text-decoration-color", "text-emphasis-color"};
    if (tbox_style_value_is_one(name, colors, sizeof(colors) / sizeof(colors[0]))) return tbox_style_value_color(value, 0);
    if (tbox_style_is(name, "accent-color") || tbox_style_is(name, "caret-color"))
        return tbox_style_is(value, "auto") || tbox_style_value_color(value, 0);
    if (tbox_string_view_starts_with_ascii_ci(name, "border") && name.size >= 6 &&
        tbox_style_is(tbox_string_view_make(name.data + name.size - 6, 6), "-color")) {
        tbox_string_view colors_list[4];
        size_t count = tbox_style_tokens(value, colors_list, 4);
        size_t max = tbox_style_is(name, "border-color") ? 4 : tbox_style_is(name, "border-inline-color") || tbox_style_is(name, "border-block-color") ? 2 : 1;
        if (count == 0 || count > max) return false;
        for (size_t i = 0; i < count; i++) if (!tbox_style_value_color(colors_list[i], 0)) return false;
        return true;
    }
    if (tbox_style_is(name, "opacity")) {
        double number;
        bool percent = value.data[value.size - 1] == '%';
        return tbox_style_parse_number(percent ? tbox_string_view_make(value.data, value.size - 1) : value, &number) ||
            tbox_style_parse_calc_number(value, &units, &number);
    }
    if (tbox_style_is(name, "font-size")) { double size; return tbox_style_parse_font_size(value, 16, &units, &size); }
    if (tbox_style_is(name, "font-weight")) {
        static const char *const weights[] = {"normal", "bold", "bolder", "lighter"};
        double weight;
        return tbox_style_value_is_one(value, weights, sizeof(weights) / sizeof(weights[0])) ||
            (tbox_style_parse_number(value, &weight) && weight >= 1 && weight <= 1000);
    }
    static const char *const sizes[] = {"width", "height", "inline-size", "block-size", "min-width", "min-height", "min-inline-size", "min-block-size", "max-width", "max-height", "max-inline-size", "max-block-size"};
    if (tbox_style_value_is_one(name, sizes, sizeof(sizes) / sizeof(sizes[0]))) {
        bool minimum = tbox_string_view_starts_with_ascii_ci(name, "min-"), maximum = tbox_string_view_starts_with_ascii_ci(name, "max-");
        static const char *const intrinsic[] = {"min-content", "max-content", "fit-content", "-webkit-fit-content", "-moz-fit-content"};
        if (!minimum && !maximum && tbox_style_value_is_one(value, intrinsic, sizeof(intrinsic) / sizeof(intrinsic[0]))) return true;
        if (maximum && tbox_style_is(value, "none")) return true;
        return tbox_style_value_length(value, &units, !maximum, false);
    }
    bool margin = tbox_string_view_starts_with_ascii_ci(name, "margin"), padding = tbox_string_view_starts_with_ascii_ci(name, "padding");
    bool inset = tbox_string_view_starts_with_ascii_ci(name, "inset");
    static const char *const physical[] = {"top", "right", "bottom", "left"};
    bool side = tbox_style_value_is_one(name, physical, sizeof(physical) / sizeof(physical[0]));
    if (margin || padding || inset || side) {
        size_t max = tbox_style_is(name, "margin") || tbox_style_is(name, "padding") || tbox_style_is(name, "inset") ? 4 :
            tbox_style_is(name, "margin-inline") || tbox_style_is(name, "margin-block") || tbox_style_is(name, "padding-inline") ||
            tbox_style_is(name, "padding-block") || tbox_style_is(name, "inset-inline") || tbox_style_is(name, "inset-block") ? 2 : 1;
        tbox_string_view tokens[4];
        size_t count = tbox_style_tokens(value, tokens, 4);
        if (count == 0 || count > max) return false;
        for (size_t i = 0; i < count; i++)
            if (!tbox_style_value_length(tokens[i], &units, !padding, !padding)) return false;
        return true;
    }
    return true; /* Specialized families own their validators. */
}
