#include "css_cascade/tbox_css_cascade_internal.h"
#include "style/tbox_style_internal.h"

#include <string.h>
#include <math.h>
#include "base/tbox_number.h"
#include "css_parser/tbox_css_stylesheet.h"
#include "css_parser/tbox_css_tokenizer.h"

#include "base/tbox_arena.h"
#include "base/tbox_string.h"

static void tbox_style_registered_number(tbox_string_builder *b, double n, const char *unit) {
    char text[64];
    int count = tbox_number_format(text, sizeof(text), n, 15);
    if (count > 0 && (size_t)count < sizeof(text)) tbox_string_builder_append_view(b, tbox_string_view_make(text, (size_t)count));
    tbox_string_builder_append_view(b, tbox_string_view_from_cstr(unit));
}

bool tbox_style_registered_value(tbox_arena *arena, tbox_string_view syntax, tbox_string_view value,
    const tbox_style_units *units, tbox_string_view *out) {
    value = tbox_string_view_trim_ascii_space(value);
    if (tbox_string_view_equal_cstr(syntax, "*")) { *out = value; return true; }
    /* Relative initial values are outside this registration subset. */
    tbox_style_units initial = { 16, 16, 800, 600, false, -1.0, -1.0, 1.0, TBOX_STYLE_FRAME_NONE, 0.0, 0.0, TBOX_STYLE_FRAME_NONE };
    if (units == NULL) {
        static const char *const dependent[] = { "em", "rem", "ex", "ch", "vw", "vh", "vi", "vb", "vmin", "vmax", "svw", "svh", "svi", "svb", "svmin", "svmax", "lvw", "lvh", "lvi", "lvb", "lvmin", "lvmax", "dvw", "dvh", "dvi", "dvb", "dvmin", "dvmax", "cqw", "cqh", "cqi", "cqb", "cqmin", "cqmax", "currentcolor" };
        tbox_css_tokenizer tokenizer;
        tbox_css_token token;
        tbox_css_tokenizer_init(&tokenizer, value.data, value.size);
        do {
            tbox_css_tokenizer_next(&tokenizer, &token);
            if (token.type == TBOX_CSS_TOKEN_FUNCTION && tbox_style_is(token.text, "var")) return false;
            if (token.type == TBOX_CSS_TOKEN_IDENT)
                for (size_t i = 0; i < sizeof(dependent) / sizeof(dependent[0]); i++)
                    if (tbox_style_is(token.text, dependent[i])) return false;
        } while (token.type != TBOX_CSS_TOKEN_EOF);
        units = &initial;
    }
    tbox_string_builder b;
    tbox_string_builder_init(&b, arena, value.size + 32);
    double number;
    if (tbox_string_view_equal_cstr(syntax, "<color>")) {
        tbox_css_rgba color;
        if (!tbox_css_color_parse(value, &color)) return false;
        tbox_string_builder_append_view(&b, tbox_string_view_from_cstr("rgba("));
        tbox_style_registered_number(&b, color.r, ",");
        tbox_style_registered_number(&b, color.g, ",");
        tbox_style_registered_number(&b, color.b, ",");
        tbox_style_registered_number(&b, color.a / 255.0, ")");
    } else if (tbox_string_view_equal_cstr(syntax, "<number>") || tbox_string_view_equal_cstr(syntax, "<integer>")) {
        if (!tbox_number_parse(value, &number) &&
            (memchr(value.data, '%', value.size) != NULL || !tbox_style_parse_calc_number(value, units, &number))) return false;
        if (tbox_string_view_equal_cstr(syntax, "<integer>") && trunc(number) != number) return false;
        tbox_style_registered_number(&b, number, "");
    } else if (tbox_string_view_equal_cstr(syntax, "<angle>")) {
        if (!tbox_style_parse_angle(value, units, &number)) return false;
        tbox_style_registered_number(&b, number, "deg");
    } else if (tbox_string_view_equal_cstr(syntax, "<length>") || tbox_string_view_equal_cstr(syntax, "<percentage>") || tbox_string_view_equal_cstr(syntax, "<length-percentage>")) {
        tbox_style_length length;
        if (!tbox_style_parse_length(value, units, &length) || length.kind == TBOX_STYLE_LENGTH_AUTO || length.bounds != 0 || !isfinite(length.value) || !isfinite(length.px_offset)) return false;
        if (tbox_string_view_equal_cstr(syntax, "<length>") && length.kind != TBOX_STYLE_LENGTH_PX) return false;
        if (tbox_string_view_equal_cstr(syntax, "<percentage>") && (length.kind != TBOX_STYLE_LENGTH_PERCENT || length.px_offset != 0)) return false;
        if (length.kind == TBOX_STYLE_LENGTH_PX) tbox_style_registered_number(&b, length.value, "px");
        else if (length.px_offset == 0) tbox_style_registered_number(&b, length.value, "%");
        else {
            tbox_string_builder_append_view(&b, tbox_string_view_from_cstr("calc("));
            tbox_style_registered_number(&b, length.value, "% + ");
            tbox_style_registered_number(&b, length.px_offset, "px)");
        }
    } else return false;
    *out = tbox_string_builder_finish(&b);
    return true;
}

/* One element's own custom properties (`--name: value`), values already
 * free of var(); inherited ones are reached through `parent`. */
typedef struct tbox_style_custom_property {
    tbox_string_view name, value;
    bool valid;
} tbox_style_custom_property;

struct tbox_style_custom_properties {
    const tbox_style_custom_properties *parent;
    size_t count;
    tbox_style_custom_property items[];
};

#define TBOX_STYLE_VAR_MAX_DEPTH 16

static bool tbox_style_vars_is_custom(tbox_string_view property) {
    return property.size > 2 && property.data[0] == '-' && property.data[1] == '-';
}

static bool tbox_style_vars_mentions_var(tbox_string_view value) {
    for (size_t i = 0; i + 4 <= value.size; i++)
        if (tbox_string_view_equal_ascii_ci(tbox_string_view_make(value.data + i, 4), tbox_string_view_from_cstr("var(")))
            return true;
    return false;
}

bool tbox_style_vars_registered_present(const tbox_css_computed_style *computed) {
    for (size_t i = 0; computed != NULL && i < computed->count; i++)
        if (computed->items[i].registration != NULL)
            return true;
    return false;
}

bool tbox_style_vars_present(const tbox_css_computed_style *computed) {
    if (computed == NULL)
        return false;
    for (size_t i = 0; i < computed->count; i++)
        if (tbox_style_vars_is_custom(computed->items[i].property) || tbox_style_vars_mentions_var(computed->items[i].value))
            return true;
    return false;
}

typedef struct tbox_style_vars_context {
    tbox_arena *arena;
    const tbox_style_units *units;
    const tbox_css_computed_style *computed;
    const tbox_style_custom_properties *inherited;
    unsigned char *visited;
    bool *cyclic;
    size_t stack[TBOX_STYLE_VAR_MAX_DEPTH + 1];
    size_t stack_count;
} tbox_style_vars_context;

static bool tbox_style_vars_substitute_text(tbox_style_vars_context *ctx, tbox_string_view text, int depth, tbox_string_view *out);

/* The dependency graph includes references in unused fallbacks. Only
 * nodes on a cycle become invalid; a consumer can still use a fallback. */
static void tbox_style_vars_visit(tbox_style_vars_context *ctx, size_t index) {
    if (ctx->visited == NULL || ctx->cyclic == NULL) {
        ctx->visited = tbox_arena_alloc_zero(ctx->arena, ctx->computed->count);
        ctx->cyclic = tbox_arena_alloc_zero(ctx->arena, ctx->computed->count * sizeof(*ctx->cyclic));
        if (ctx->visited == NULL || ctx->cyclic == NULL) return;
    }
    if (ctx->visited[index] == 2) return;
    if (ctx->visited[index] == 1) {
        bool cycle = false;
        for (size_t i = 0; i < ctx->stack_count; i++) {
            cycle |= ctx->stack[i] == index;
            if (cycle) ctx->cyclic[ctx->stack[i]] = true;
        }
        return;
    }
    if (ctx->stack_count == TBOX_STYLE_VAR_MAX_DEPTH + 1) { ctx->cyclic[ctx->stack[0]] = true; return; }
    ctx->visited[index] = 1;
    ctx->stack[ctx->stack_count++] = index;
    tbox_string_view value = ctx->computed->items[index].value;
    tbox_css_tokenizer tokenizer;
    tbox_css_token token;
    tbox_css_tokenizer_init(&tokenizer, value.data, value.size);
    for (;;) {
        tbox_css_tokenizer_next(&tokenizer, &token);
        if (token.type == TBOX_CSS_TOKEN_EOF) break;
        if (token.type != TBOX_CSS_TOKEN_FUNCTION || !tbox_style_is(token.text, "var")) continue;
        do { tbox_css_tokenizer_next(&tokenizer, &token); } while (token.type == TBOX_CSS_TOKEN_S);
        if (token.type != TBOX_CSS_TOKEN_IDENT || !tbox_style_vars_is_custom(token.text)) continue;
        for (size_t i = 0; i < ctx->computed->count; i++)
            if (tbox_string_view_equal(ctx->computed->items[i].property, token.text)) { tbox_style_vars_visit(ctx, i); break; }
    }
    ctx->stack_count--;
    ctx->visited[index] = 2;
}

static bool tbox_style_vars_inherited(const tbox_style_vars_context *ctx, tbox_string_view name, tbox_string_view *out) {
    for (const tbox_style_custom_properties *set = ctx->inherited; set != NULL; set = set->parent)
        for (size_t i = 0; i < set->count; i++)
            if (tbox_string_view_equal(set->items[i].name, name)) { *out = set->items[i].value; return set->items[i].valid; }
    return false;
}

static bool tbox_style_vars_declaration(tbox_style_vars_context *ctx, const tbox_css_resolved_declaration *decl, int depth, tbox_string_view *out) {
    if (depth > TBOX_STYLE_VAR_MAX_DEPTH) return false;
    const tbox_css_property_rule *rule = decl->registration;
    tbox_string_view value;
    bool valid = !decl->registered_default && tbox_style_vars_substitute_text(ctx, decl->value, depth + 1, &value);
    if (valid) value = tbox_string_view_trim_ascii_space(value);
    if (valid && tbox_css_cascade_is_rollback(value)) {
        tbox_css_resolved_declaration boundary = *decl;
        boundary.value = value;
        tbox_css_cascade_history history = tbox_css_cascade_history_of(ctx->computed);
        const tbox_css_resolved_declaration *next = NULL;
        for (size_t i = 0; i < history.count; i++)
            if (tbox_string_view_equal(history.items[i].property, decl->property) && tbox_css_cascade_rollback_allows(&history.items[i], &boundary) &&
                (next == NULL || tbox_css_cascade_priority_compare(&history.items[i], next) >= 0)) next = &history.items[i];
        if (next != NULL) return tbox_style_vars_declaration(ctx, next, depth + 1, out);
        value = tbox_string_view_from_cstr("unset");
    }
    bool inherit = (valid && tbox_style_is(value, "inherit")) ||
        ((rule == NULL || rule->inherits) && (decl->registered_default || (valid && tbox_style_is(value, "unset"))));
    if (inherit && tbox_style_vars_inherited(ctx, decl->property, out)) return true;
    if (rule == NULL) {
        if (!valid || inherit || tbox_style_is(value, "initial")) return false;
        *out = value;
        return true;
    }
    if (valid && !inherit && !tbox_style_is(value, "initial") && !tbox_style_is(value, "unset") &&
        tbox_style_registered_value(ctx->arena, rule->syntax, value, ctx->units, out)) return true;
    *out = rule->initial;
    return out->size > 0;
}

static bool tbox_style_vars_lookup(tbox_style_vars_context *ctx, tbox_string_view name, int depth, tbox_string_view *out) {
    if (depth > TBOX_STYLE_VAR_MAX_DEPTH) return false;
    for (size_t i = 0; i < ctx->computed->count; i++) {
        const tbox_css_resolved_declaration *decl = &ctx->computed->items[i];
        if (!tbox_string_view_equal(decl->property, name)) continue;
        tbox_style_vars_visit(ctx, i);
        if (ctx->cyclic != NULL && ctx->cyclic[i]) {
            if (decl->registration == NULL) return false;
            *out = decl->registration->initial;
            return out->size > 0;
        }
        return tbox_style_vars_declaration(ctx, decl, depth, out);
    }
    return tbox_style_vars_inherited(ctx, name, out);
}

bool tbox_style_vars_value(tbox_arena *arena, const tbox_style_units *units, tbox_string_view value,
    const tbox_css_computed_style *computed, const tbox_style_custom_properties *inherited, tbox_string_view *out) {
    tbox_style_vars_context ctx = {.arena = arena, .units = units, .computed = computed, .inherited = inherited};
    return tbox_style_vars_substitute_text(&ctx, value, 0, out);
}

bool tbox_style_rollbacks_present(const tbox_css_computed_style *computed,
    const tbox_style_custom_properties *inherited, tbox_arena *arena) {
    tbox_css_cascade_history history = tbox_css_cascade_history_of(computed);
    tbox_style_vars_context ctx = {.arena = arena, .computed = computed, .inherited = inherited};
    for (size_t i = 0; i < history.count; i++) {
        tbox_string_view value;
        if (tbox_style_vars_substitute_text(&ctx, history.items[i].value, 0, &value) && tbox_css_cascade_is_rollback(value)) return true;
    }
    return false;
}

bool tbox_style_custom_property_get(const tbox_style_custom_properties *set, tbox_string_view name, tbox_string_view *out) {
    for (; set != NULL; set = set->parent)
        for (size_t i = 0; i < set->count; i++)
            if (tbox_string_view_equal(set->items[i].name, name)) {
                *out = set->items[i].value;
                return set->items[i].valid;
            }
    return false;
}

/* Copy source slices around real function tokens. Separating substitutions
 * preserves token boundaries: var(--n)px must never become one dimension.
 * STRING/URL tokens stay literal, and commas/parentheses inside them do
 * not terminate a fallback. */
static bool tbox_style_vars_substitute_text(tbox_style_vars_context *ctx, tbox_string_view text, int depth, tbox_string_view *out) {
    if (!tbox_style_vars_mentions_var(text)) { *out = text; return true; }
    if (depth > TBOX_STYLE_VAR_MAX_DEPTH) return false;
    tbox_string_builder builder;
    tbox_string_builder_init(&builder, ctx->arena, text.size + 16);
    tbox_css_tokenizer tokenizer;
    tbox_css_token token;
    tbox_css_tokenizer_init(&tokenizer, text.data, text.size);
    size_t copied = 0;
    for (;;) {
        tbox_css_tokenizer_next(&tokenizer, &token);
        if (token.type == TBOX_CSS_TOKEN_EOF) break;
        if (token.type != TBOX_CSS_TOKEN_FUNCTION || !tbox_style_is(token.text, "var")) continue;
        size_t function = token.offset;
        do { tbox_css_tokenizer_next(&tokenizer, &token); } while (token.type == TBOX_CSS_TOKEN_S);
        if (token.type != TBOX_CSS_TOKEN_IDENT || !tbox_style_vars_is_custom(token.text)) return false;
        tbox_string_view name = token.text;
        do { tbox_css_tokenizer_next(&tokenizer, &token); } while (token.type == TBOX_CSS_TOKEN_S);
        bool fallback = token.type == TBOX_CSS_TOKEN_COMMA;
        size_t start = token.offset + 1;
        if (!fallback && token.type != TBOX_CSS_TOKEN_RPAREN) return false;
        if (fallback) {
            size_t nesting = 1;
            for (;;) {
                tbox_css_tokenizer_next(&tokenizer, &token);
                if (token.type == TBOX_CSS_TOKEN_EOF) return false;
                if (token.type == TBOX_CSS_TOKEN_FUNCTION || token.type == TBOX_CSS_TOKEN_LPAREN || token.type == TBOX_CSS_TOKEN_LBRACKET || token.type == TBOX_CSS_TOKEN_LBRACE) nesting++;
                else if (token.type == TBOX_CSS_TOKEN_RPAREN || token.type == TBOX_CSS_TOKEN_RBRACKET || token.type == TBOX_CSS_TOKEN_RBRACE) {
                    if (--nesting == 0) break;
                }
            }
        }
        size_t end = token.offset;
        tbox_string_view value;
        if (!tbox_style_vars_lookup(ctx, name, depth, &value)) {
            if (!fallback || !tbox_style_vars_substitute_text(ctx, tbox_string_view_make(text.data + start, end - start), depth + 1, &value)) return false;
        }
        tbox_string_builder_append_view(&builder, tbox_string_view_make(text.data + copied, function - copied));
        tbox_string_builder_append_byte(&builder, ' ');
        tbox_string_builder_append_view(&builder, value);
        tbox_string_builder_append_byte(&builder, ' ');
        copied = end + 1;
    }
    tbox_string_builder_append_view(&builder, tbox_string_view_make(text.data + copied, text.size - copied));
    *out = tbox_string_view_trim_ascii_space(tbox_string_builder_finish(&builder));
    return true;
}

tbox_css_computed_style tbox_style_vars_substitute(const tbox_css_computed_style *computed, const tbox_style_units *units, const tbox_style_custom_properties *inherited, tbox_arena *arena, const tbox_style_custom_properties **out_own, bool keep_own) {
    tbox_css_computed_style result = { NULL, 0, NULL, { 0 } };
    *out_own                       = inherited;
    if (computed == NULL || computed->count == 0)
        return result;
    result.items = (tbox_css_resolved_declaration *)tbox_arena_alloc(arena, computed->count * sizeof(tbox_css_resolved_declaration));
    if (result.items == NULL)
        return result;

    size_t own = 0;
    for (size_t i = 0; i < computed->count; i++)
        if (tbox_style_vars_is_custom(computed->items[i].property))
            own++;
    tbox_style_custom_properties *set = NULL;
    if (own > 0 && keep_own) {
        set = (tbox_style_custom_properties *)tbox_arena_alloc(arena, sizeof(tbox_style_custom_properties) + own * sizeof(tbox_style_custom_property));
        if (set != NULL) {
            set->parent = inherited;
            set->count  = 0;
        }
    }

    tbox_style_vars_context ctx = {.arena = arena, .units = units, .computed = computed, .inherited = inherited};
    for (size_t i = 0; i < computed->count; i++) {
        const tbox_css_resolved_declaration *decl = &computed->items[i];
        tbox_string_view value;
        bool custom = tbox_style_vars_is_custom(decl->property);
        bool valid = custom ? tbox_style_vars_lookup(&ctx, decl->property, 0, &value) :
            tbox_style_vars_substitute_text(&ctx, decl->value, 0, &value);
        if (valid && !custom) valid = tbox_style_declaration_valid(decl->property, value);
        if (tbox_style_vars_is_custom(decl->property)) {
            /* An invalid own value must also mask a grandparent's value. */
            if (set != NULL) {
                if (!valid) value = tbox_string_view_make(NULL, 0);
                tbox_string_builder copy;
                tbox_string_builder_init(&copy, arena, value.size + 1);
                tbox_string_builder_append_view(&copy, tbox_string_view_trim_ascii_space(value));
                tbox_string_builder name;
                tbox_string_builder_init(&name, arena, decl->property.size + 1);
                tbox_string_builder_append_view(&name, decl->property);
                set->items[set->count++] = (tbox_style_custom_property){ tbox_string_builder_finish(&name), tbox_string_builder_finish(&copy), valid };
            }
            continue;
        }
        result.items[result.count] = *decl;
        /* Invalid at computed-value time: the property behaves as unset. */
        result.items[result.count].value = valid ? value : tbox_string_view_from_cstr("unset");
        result.count++;
    }
    if (set != NULL && set->count > 0)
        *out_own = set;
    tbox_css_computed_style_index(&result);
    return result;
}

/* ---- light-dark() ---- */

static const char tbox_style_light_dark_name[] = "light-dark(";

/* Offset of the next `light-dark(` in `text` from `from`, or text.size. */
static size_t tbox_style_light_dark_find(tbox_string_view text, size_t from) {
    size_t length = sizeof(tbox_style_light_dark_name) - 1;
    for (size_t i = from; i + length <= text.size; i++) {
        bool boundary = i == 0 || !((text.data[i - 1] >= 'a' && text.data[i - 1] <= 'z') || (text.data[i - 1] >= 'A' && text.data[i - 1] <= 'Z') || text.data[i - 1] == '-');
        if (boundary && tbox_string_view_equal_ascii_ci(tbox_string_view_make(text.data + i, length), tbox_string_view_from_cstr(tbox_style_light_dark_name)))
            return i;
    }
    return text.size;
}

bool tbox_style_light_dark_present(const tbox_css_computed_style *computed) {
    if (computed == NULL)
        return false;
    for (size_t i = 0; i < computed->count; i++)
        if (tbox_style_light_dark_find(computed->items[i].value, 0) < computed->items[i].value.size)
            return true;
    return false;
}

/* `text` with its light-dark() calls replaced, innermost arguments
 * included (the chosen argument is substituted again). */
static bool tbox_style_light_dark_text(tbox_arena *arena, tbox_string_view text, bool dark, int depth, tbox_string_view *out) {
    size_t at = tbox_style_light_dark_find(text, 0);
    if (at == text.size) {
        *out = text;
        return true;
    }
    if (depth > TBOX_STYLE_VAR_MAX_DEPTH)
        return false;
    tbox_string_builder builder;
    tbox_string_builder_init(&builder, arena, text.size);
    size_t done = 0;
    while (at < text.size) {
        size_t open = at + sizeof(tbox_style_light_dark_name) - 1, comma = 0, close = 0;
        int nesting = 0;
        for (size_t i = open; i < text.size && close == 0; i++) {
            char c = text.data[i];
            if (c == '(')
                nesting++;
            else if (c == ')' && nesting > 0)
                nesting--;
            else if (c == ')')
                close = i;
            else if (c == ',' && nesting == 0) {
                if (comma != 0)
                    return false; /* more than two arguments */
                comma = i;
            }
        }
        if (close == 0 || comma == 0)
            return false;
        tbox_string_view chosen = dark ? tbox_string_view_make(text.data + comma + 1, close - comma - 1) : tbox_string_view_make(text.data + open, comma - open);
        chosen                  = tbox_string_view_trim_ascii_space(chosen);
        if (chosen.size == 0 || !tbox_style_light_dark_text(arena, chosen, dark, depth + 1, &chosen))
            return false;
        tbox_string_builder_append_view(&builder, tbox_string_view_make(text.data + done, at - done));
        tbox_string_builder_append_view(&builder, chosen);
        done = close + 1;
        at   = tbox_style_light_dark_find(text, done);
    }
    tbox_string_builder_append_view(&builder, tbox_string_view_make(text.data + done, text.size - done));
    *out = tbox_string_builder_finish(&builder);
    return true;
}

tbox_css_computed_style tbox_style_light_dark_substitute(const tbox_css_computed_style *computed, bool dark, tbox_arena *arena) {
    tbox_css_computed_style result = { NULL, 0, NULL, { 0 } };
    if (computed == NULL || computed->count == 0)
        return result;
    result.items = (tbox_css_resolved_declaration *)tbox_arena_alloc(arena, computed->count * sizeof(tbox_css_resolved_declaration));
    if (result.items == NULL)
        return result;
    for (size_t i = 0; i < computed->count; i++) {
        tbox_string_view value;
        result.items[i]       = computed->items[i];
        result.items[i].value = tbox_style_light_dark_text(arena, computed->items[i].value, dark, 0, &value) ? value : tbox_string_view_from_cstr("unset");
    }
    result.count = computed->count;
    tbox_css_computed_style_index(&result);
    return result;
}
