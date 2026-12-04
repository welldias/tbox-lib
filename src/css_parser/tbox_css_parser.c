#include <stdlib.h>
#include <string.h>
#include "tbox_css_parser.h"

#include "base/tbox_number.h"
#include "base/tbox_string.h"
#include "base/tbox_vector.h"

/* Grammar implemented (CSS2.1 Appendix G.1, informal, trimmed):
 *
 *   stylesheet      : [ CDO | CDC | S | statement ]*
 *   statement       : ruleset | at_rule
 *   at_rule         : AT_KEYWORD <anything> [ block | ';' ]
 *                     -- @media, @container, @layer, @starting-style and true @supports
 *                        rules and top-level @font-face retained;
 *                        other contents discarded
 *   ruleset         : selector_group '{' declaration_list '}'
 *   selector_group  : selector [ ',' S* selector ]*
 *   selector        : compound [ combinator compound ]*
 *   combinator      : S* '>' S* | S* '+' S* | S* '~' S* | S+    (S+ alone = descendant)
 *   compound        : [ element_name | '*' ]? qualifier*
 *                   | qualifier+
 *   qualifier       : HASH | '.' IDENT | attrib | pseudo
 *   attrib          : '[' S* IDENT S* [ [ '=' | '~=' | '|=' ] S* [ IDENT | STRING ] S* ]? ']'
 *   pseudo          : ':' IDENT | ':' FUNCTION S* IDENT? S* ')'
 *                   | ':nth-child(' <an+b> ')' | ':nth-of-type(' <an+b> ')'
 *                   | ':nth-last-child(' <an+b> ')' | ':nth-last-of-type(' <an+b> ')'
 *   declaration_list: S* [ declaration? [ ';' S* declaration? ]* ]
 *   declaration     : IDENT S* ':' S* <raw tokens up to top-level ';' or '}'>
 *
 * Unlike tbox_xpath_parser (which hard-fails on the first syntax error via a
 * sticky has_error flag), CSS is defined to tolerate errors within a
 * stylesheet: a grammar production that can't match just returns false and
 * leaves resynchronization to its caller's recovery logic, instead of
 * aborting the whole parse. See tbox_css_parser_recover_ruleset,
 * tbox_css_parser_skip_at_rule and tbox_css_parser_skip_to_semicolon_or_rbrace. */

static void tbox_css_parser_advance(tbox_css_parser *parser) {
    tbox_css_tokenizer_next(&parser->tokenizer, &parser->current);
}

void tbox_css_parser_init(tbox_css_parser *parser, const char *input, size_t length, tbox_arena *arena) {
    tbox_css_tokenizer_init(&parser->tokenizer, input, length);
    parser->arena  = arena;
    parser->layers = NULL;
    parser->layers_out = NULL;
    parser->layers_out_count = 0;
    parser->layer_events = NULL;
    parser->layer_events_out = NULL;
    parser->layer_events_out_count = 0;
    parser->palettes = NULL;
    parser->palettes_out = NULL;
    parser->palettes_out_count = 0;
    parser->scope = NULL;
    parser->properties = NULL;
    parser->counter_styles = NULL;
    parser->selector_depth = 0;
    parser->selector_argument = false;
    parser->inside_has = false;
    parser->nesting = NULL;
    parser->declaration_parent = NULL;
    parser->relative_style = false;
    parser->relative_scope = false;
    parser->rule_depth = 0;
    parser->keyframes           = NULL;
    parser->keyframes_out       = NULL;
    parser->keyframes_out_count = 0;
    tbox_css_parser_advance(parser);
}

static tbox_string_view tbox_css_parser_copy(tbox_css_parser *parser, tbox_string_view view) {
    tbox_string_builder builder;
    tbox_string_builder_init(&builder, parser->arena, view.size);
    tbox_string_builder_append_view(&builder, view);
    return tbox_string_builder_finish(&builder);
}

static void tbox_css_parser_skip_s(tbox_css_parser *parser) {
    while (parser->current.type == TBOX_CSS_TOKEN_S) {
        tbox_css_parser_advance(parser);
    }
}

static bool tbox_css_token_can_start_simple_selector(tbox_css_token_type type) {
    switch (type) {
    case TBOX_CSS_TOKEN_IDENT:
    case TBOX_CSS_TOKEN_STAR:
    case TBOX_CSS_TOKEN_HASH:
    case TBOX_CSS_TOKEN_DOT:
    case TBOX_CSS_TOKEN_LBRACKET:
    case TBOX_CSS_TOKEN_COLON:
        return true;
    default:
        return false;
    }
}

/* '{'/'('/'[' vs '}'/')'/']' -- used where a whole block (any bracket kind)
 * must be skipped as one balanced unit (skip_block, and the declaration
 * value scanner in parse_declaration). FUNCTION counts as "opens" too: the
 * tokenizer folds a function call's opening '(' into the FUNCTION token
 * itself (ident( -- see TBOX_CSS_TOKEN_FUNCTION in tbox_css_token.h), so
 * without this, the FUNCTION's matching RPAREN would be counted by
 * tbox_css_token_closes below with no corresponding "opens" ever counted for
 * it, desyncing the depth counter by one per function call encountered while
 * skipping (e.g. rotate(0deg) inside a skipped @keyframes block). */
static bool tbox_css_token_opens(tbox_css_token_type type) {
    return type == TBOX_CSS_TOKEN_LBRACE || type == TBOX_CSS_TOKEN_LPAREN || type == TBOX_CSS_TOKEN_LBRACKET || type == TBOX_CSS_TOKEN_FUNCTION;
}

static bool tbox_css_token_closes(tbox_css_token_type type) {
    return type == TBOX_CSS_TOKEN_RBRACE || type == TBOX_CSS_TOKEN_RPAREN || type == TBOX_CSS_TOKEN_RBRACKET;
}

/* '('/'['/FUNCTION only -- used where scanning must stop AT a top-level '{'
 * rather than swallow it (skip_at_rule's prelude, recover_ruleset). Same
 * FUNCTION-consumes-its-own-'(' reasoning as tbox_css_token_opens above:
 * a function call appearing in an at-rule prelude (e.g. `@supports
 * (transform: rotate(45deg))`) must not leave this depth counter out of
 * sync with tbox_css_token_closes_nested's RPAREN handling either. */
static bool tbox_css_token_opens_nested(tbox_css_token_type type) {
    return type == TBOX_CSS_TOKEN_LPAREN || type == TBOX_CSS_TOKEN_LBRACKET || type == TBOX_CSS_TOKEN_FUNCTION;
}

static bool tbox_css_token_closes_nested(tbox_css_token_type type) {
    return type == TBOX_CSS_TOKEN_RPAREN || type == TBOX_CSS_TOKEN_RBRACKET;
}

/* Consumes tokens, tracking '{'/'('/'[' vs '}'/')'/']' depth, until either a
 * depth-0 ';' is seen (consumed) or a depth-0 '}' is seen (NOT consumed,
 * left for the caller) or EOF. Used to skip a malformed declaration. */
static void tbox_css_parser_skip_to_semicolon_or_rbrace(tbox_css_parser *parser) {
    int depth = 0;
    for (;;) {
        tbox_css_token_type type = parser->current.type;
        if (type == TBOX_CSS_TOKEN_EOF) {
            return;
        }
        if (depth == 0 && type == TBOX_CSS_TOKEN_SEMICOLON) {
            tbox_css_parser_advance(parser);
            return;
        }
        if (depth == 0 && type == TBOX_CSS_TOKEN_RBRACE) {
            return;
        }
        if (tbox_css_token_opens(type)) {
            depth++;
        } else if (tbox_css_token_closes(type) && depth > 0) {
            depth--;
        }
        tbox_css_parser_advance(parser);
    }
}

/* Current token must be '{'. Consumes it and everything up to and including
 * the matching '}'. Used to discard an at-rule's block, and to discard a
 * malformed ruleset's block once its selector-group failed to parse. */
static void tbox_css_parser_skip_block(tbox_css_parser *parser) {
    int depth = 0;
    do {
        tbox_css_token_type type = parser->current.type;
        if (type == TBOX_CSS_TOKEN_EOF) {
            return;
        }
        if (tbox_css_token_opens(type)) {
            depth++;
        } else if (tbox_css_token_closes(type) && depth > 0) {
            depth--;
        }
        tbox_css_parser_advance(parser);
    } while (depth > 0);
}

/* AT_KEYWORD already consumed by the caller. Skips the at-rule's prelude,
 * tracking only '('/'[' depth, until it finds a depth-0 '{' (delegates to
 * skip_block) or a depth-0 ';' (consumed) or EOF. */
static void tbox_css_parser_skip_at_rule(tbox_css_parser *parser) {
    int depth = 0;
    for (;;) {
        tbox_css_token_type type = parser->current.type;
        if (type == TBOX_CSS_TOKEN_EOF) {
            return;
        }
        if (depth == 0 && type == TBOX_CSS_TOKEN_LBRACE) {
            tbox_css_parser_skip_block(parser);
            return;
        }
        if (depth == 0 && type == TBOX_CSS_TOKEN_SEMICOLON) {
            tbox_css_parser_advance(parser);
            return;
        }
        if (tbox_css_token_opens_nested(type)) {
            depth++;
        } else if (tbox_css_token_closes_nested(type) && depth > 0) {
            depth--;
        }
        tbox_css_parser_advance(parser);
    }
}

/* The selector-group failed to parse, or didn't land on '{'. Skips forward
 * (tracking only '('/'[' depth) to the first depth-0 '{' (then skip_block)
 * or EOF -- i.e. "throw away up to and including this ruleset's block, if
 * it has one." */
static void tbox_css_parser_recover_ruleset(tbox_css_parser *parser) {
    int depth = 0;
    for (;;) {
        tbox_css_token_type type = parser->current.type;
        if (type == TBOX_CSS_TOKEN_EOF) {
            return;
        }
        if (depth == 0 && type == TBOX_CSS_TOKEN_LBRACE) {
            tbox_css_parser_skip_block(parser);
            return;
        }
        if (parser->declaration_parent != NULL && depth == 0 && (type == TBOX_CSS_TOKEN_SEMICOLON || type == TBOX_CSS_TOKEN_RBRACE)) {
            if (type == TBOX_CSS_TOKEN_SEMICOLON) tbox_css_parser_advance(parser);
            return;
        }
        if (tbox_css_token_opens_nested(type)) {
            depth++;
        } else if (tbox_css_token_closes_nested(type) && depth > 0) {
            depth--;
        }
        tbox_css_parser_advance(parser);
    }
}

static tbox_css_simple_selector *tbox_css_parser_push_simple_selector(tbox_vector *out, tbox_css_simple_selector_kind kind, tbox_css_combinator combinator, tbox_string_view name) {
    tbox_css_simple_selector *item = tbox_vector_push(out);
    item->kind                     = kind;
    item->combinator_before        = combinator;
    item->name                     = name;
    item->attribute_operator       = TBOX_CSS_ATTR_EXISTS;
    item->attribute_value          = tbox_string_view_make(NULL, 0);
    item->attribute_case_insensitive = false;
    item->attribute_case_sensitive = false;
    item->pseudo_argument          = tbox_string_view_make(NULL, 0);
    item->negated_selector         = NULL;
    item->argument_selectors       = NULL;
    item->argument_selector_count  = 0;
    item->functional               = false;
    item->nesting                  = NULL;
    return item;
}

/* attrib: '[' S* IDENT S* [ [ '=' | '~=' | '|=' ] S* [ IDENT | STRING ] S* ]? ']' */
static bool tbox_css_parser_parse_attribute_qualifier(tbox_css_parser *parser, tbox_vector *out, tbox_css_combinator combinator) {
    tbox_css_parser_advance(parser); /* '[' */
    tbox_css_parser_skip_s(parser);

    if (parser->current.type != TBOX_CSS_TOKEN_IDENT) {
        return false;
    }
    tbox_string_view name = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
    tbox_css_parser_advance(parser);
    tbox_css_parser_skip_s(parser);

    tbox_css_attribute_operator op = TBOX_CSS_ATTR_EXISTS;

    if (parser->current.type == TBOX_CSS_TOKEN_EQUALS) {
        op = TBOX_CSS_ATTR_EQUALS;
        tbox_css_parser_advance(parser);
    } else if (parser->current.type == TBOX_CSS_TOKEN_TILDE) {
        tbox_css_parser_advance(parser);
        if (parser->current.type != TBOX_CSS_TOKEN_EQUALS) {
            return false;
        }
        op = TBOX_CSS_ATTR_INCLUDES;
        tbox_css_parser_advance(parser);
    } else if (parser->current.type == TBOX_CSS_TOKEN_PIPE) {
        tbox_css_parser_advance(parser);
        if (parser->current.type != TBOX_CSS_TOKEN_EQUALS) {
            return false;
        }
        op = TBOX_CSS_ATTR_DASHMATCH;
        tbox_css_parser_advance(parser);
    } else if (parser->current.type == TBOX_CSS_TOKEN_STAR ||
               (parser->current.type == TBOX_CSS_TOKEN_DELIM && parser->current.text.size == 1 &&
                (parser->current.text.data[0] == '^' || parser->current.text.data[0] == '$'))) {
        char marker = parser->current.type == TBOX_CSS_TOKEN_STAR ? '*' : parser->current.text.data[0];
        tbox_css_parser_advance(parser);
        if (parser->current.type != TBOX_CSS_TOKEN_EQUALS) return false;
        op = marker == '^' ? TBOX_CSS_ATTR_PREFIX : marker == '$' ? TBOX_CSS_ATTR_SUFFIX : TBOX_CSS_ATTR_SUBSTRING;
        tbox_css_parser_advance(parser);
    }

    tbox_string_view value = tbox_string_view_make(NULL, 0);
    bool case_insensitive = false;
    bool case_sensitive = false;
    if (op != TBOX_CSS_ATTR_EXISTS) {
        tbox_css_parser_skip_s(parser);
        if (parser->current.type != TBOX_CSS_TOKEN_IDENT && parser->current.type != TBOX_CSS_TOKEN_STRING) {
            return false;
        }
        value = tbox_css_parser_copy(parser, parser->current.text);
        tbox_css_parser_advance(parser);
        tbox_css_parser_skip_s(parser);
        if (parser->current.type == TBOX_CSS_TOKEN_IDENT &&
            (tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("i")) ||
             tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("s")))) {
            case_insensitive = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("i"));
            case_sensitive = !case_insensitive;
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
        }
    }

    if (parser->current.type != TBOX_CSS_TOKEN_RBRACKET) {
        return false;
    }
    tbox_css_parser_advance(parser); /* ']' */

    tbox_css_simple_selector *item = tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_ATTRIBUTE, combinator, name);
    item->attribute_operator       = op;
    item->attribute_value          = value;
    item->attribute_case_insensitive = case_insensitive;
    item->attribute_case_sensitive = case_sensitive;
    return true;
}

static bool tbox_css_parser_parse_selector(tbox_css_parser *parser, tbox_css_selector *out_selector);

static bool tbox_css_parser_argument_branch(tbox_css_parser *parser, size_t start, size_t end,
    bool relative, tbox_css_selector *selector) {
    tbox_css_parser nested;
    tbox_css_parser_init(&nested, parser->tokenizer.input + start, end - start, parser->arena);
    nested.selector_depth = parser->selector_depth + 1;
    nested.selector_argument = true;
    nested.inside_has = parser->inside_has || relative;
    nested.nesting = parser->nesting;
    tbox_css_parser_skip_s(&nested);
    tbox_css_combinator leading = TBOX_CSS_COMBINATOR_DESCENDANT;
    if (relative) {
        if (nested.current.type == TBOX_CSS_TOKEN_GT) leading = TBOX_CSS_COMBINATOR_CHILD;
        else if (nested.current.type == TBOX_CSS_TOKEN_PLUS) leading = TBOX_CSS_COMBINATOR_ADJACENT_SIBLING;
        else if (nested.current.type == TBOX_CSS_TOKEN_TILDE) leading = TBOX_CSS_COMBINATOR_GENERAL_SIBLING;
        else leading = TBOX_CSS_COMBINATOR_NONE;
        if (leading != TBOX_CSS_COMBINATOR_NONE) {
            tbox_css_parser_advance(&nested);
            tbox_css_parser_skip_s(&nested);
        } else leading = TBOX_CSS_COMBINATOR_DESCENDANT;
    }
    if (!tbox_css_parser_parse_selector(&nested, selector) || nested.current.type != TBOX_CSS_TOKEN_EOF) return false;
    if (relative) selector->simple_selectors[0].combinator_before = leading;
    return true;
}

/* Split component values, not source characters: commas/parentheses inside
 * functions, attributes and strings belong to that branch. Failed branches
 * consume their entire component-value span before forgiving recovery. */
static bool tbox_css_parser_selector_arguments(tbox_css_parser *parser, tbox_css_simple_selector *item,
    size_t argument_start, bool forgiving, bool relative) {
    if (parser->selector_depth >= 64 || (relative && parser->inside_has)) return false;
    tbox_vector selectors;
    tbox_vector_init(&selectors, parser->arena, sizeof(tbox_css_selector), 0);
    tbox_css_token_type closers[64];
    size_t depth = 0, start = argument_start;
    bool valid = true;
    for (;;) {
        tbox_css_token_type type = parser->current.type;
        if (type == TBOX_CSS_TOKEN_EOF) return false;
        if (depth == 0 && (type == TBOX_CSS_TOKEN_COMMA || type == TBOX_CSS_TOKEN_RPAREN)) {
            tbox_css_selector selector;
            if (tbox_css_parser_argument_branch(parser, start, parser->current.offset, relative, &selector))
                *(tbox_css_selector *)tbox_vector_push(&selectors) = selector;
            else if (!forgiving) valid = false;
            if (type == TBOX_CSS_TOKEN_RPAREN) {
                item->pseudo_argument = tbox_css_parser_copy(parser, tbox_string_view_make(parser->tokenizer.input + argument_start, parser->current.offset - argument_start));
                tbox_css_parser_advance(parser);
                break;
            }
            start = parser->current.offset + 1;
        } else if (type == TBOX_CSS_TOKEN_FUNCTION || type == TBOX_CSS_TOKEN_LPAREN || type == TBOX_CSS_TOKEN_LBRACKET || type == TBOX_CSS_TOKEN_LBRACE) {
            if (depth == sizeof(closers) / sizeof(closers[0])) return false;
            closers[depth++] = type == TBOX_CSS_TOKEN_LBRACKET ? TBOX_CSS_TOKEN_RBRACKET :
                               type == TBOX_CSS_TOKEN_LBRACE ? TBOX_CSS_TOKEN_RBRACE : TBOX_CSS_TOKEN_RPAREN;
        } else if (depth > 0 && type == closers[depth - 1]) depth--;
        tbox_css_parser_advance(parser);
    }
    item->argument_selectors = selectors.data;
    item->argument_selector_count = selectors.length;
    item->functional = true;
    /* Preserve source compatibility for consumers inspecting the old
     * single-simple-selector form. Matching/specificity prefer the list. */
    if (tbox_string_view_equal_cstr(item->name, "not") && selectors.length == 1) {
        const tbox_css_selector *selector = selectors.data;
        if (selector->simple_selector_count == 1) item->negated_selector = selector->simple_selectors;
    }
    return valid;
}

/* pseudo: ':' IDENT | ':' FUNCTION S* IDENT? S* ')', plus an+b arguments
 * for the four nth-* structural selectors. */
static bool tbox_css_parser_parse_pseudo_qualifier(tbox_css_parser *parser, tbox_vector *out, tbox_css_combinator combinator) {
    tbox_css_parser_advance(parser); /* ':' */

    /* A pseudo-element ("::marker"): kept as a PSEUDO item named with its
     * "::" prefix. Selector matching never matches one; the cascade
     * resolves them separately (tbox_css_cascade_resolve_pseudo_element). */
    if (parser->current.type == TBOX_CSS_TOKEN_COLON) {
        tbox_css_parser_advance(parser);
        /* A functional pseudo-element with one identifier argument
         * ("::picker(select)"), kept as "::picker(select)": lowercased,
         * spaces around the argument dropped. */
        if (parser->current.type == TBOX_CSS_TOKEN_FUNCTION) {
            tbox_string_view function = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
            if (parser->current.type != TBOX_CSS_TOKEN_IDENT)
                return false;
            tbox_string_view argument = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
            if (parser->current.type != TBOX_CSS_TOKEN_RPAREN)
                return false;
            tbox_css_parser_advance(parser);
            size_t size  = 2 + function.size + 1 + argument.size + 1;
            char *buffer = (char *)tbox_arena_alloc(parser->arena, size);
            if (buffer == NULL)
                return false;
            buffer[0] = buffer[1] = ':';
            memcpy(buffer + 2, function.data, function.size);
            buffer[2 + function.size] = '(';
            memcpy(buffer + 3 + function.size, argument.data, argument.size);
            buffer[size - 1] = ')';
            tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, combinator, tbox_string_view_make(buffer, size));
            return true;
        }
        if (parser->current.type != TBOX_CSS_TOKEN_IDENT)
            return false;
        tbox_string_view lower = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
        char *buffer           = (char *)tbox_arena_alloc(parser->arena, lower.size + 2);
        if (buffer == NULL)
            return false;
        buffer[0] = buffer[1] = ':';
        memcpy(buffer + 2, lower.data, lower.size);
        tbox_css_parser_advance(parser);
        tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, combinator, tbox_string_view_make(buffer, lower.size + 2));
        return true;
    }

    if (parser->current.type == TBOX_CSS_TOKEN_IDENT) {
        tbox_string_view name = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
        tbox_css_parser_advance(parser);
        static const char *const require_function[] = { "is", "where", "not", "has", "lang", "nth-child",
            "nth-last-child", "nth-of-type", "nth-last-of-type" };
        for (size_t i = 0; i < sizeof(require_function) / sizeof(require_function[0]); i++)
            if (tbox_string_view_equal_cstr(name, require_function[i])) return false;
        /* CSS2's one-colon :before/:after/:first-line/:first-letter are the
         * same pseudo-elements as their "::" forms. */
        static const char *const legacy[] = { "before", "after", "first-line", "first-letter" };
        for (size_t i = 0; i < sizeof(legacy) / sizeof(legacy[0]); i++)
            if (tbox_string_view_equal_cstr(name, legacy[i])) {
                char *buffer = (char *)tbox_arena_alloc(parser->arena, name.size + 2);
                if (buffer == NULL)
                    return false;
                buffer[0] = buffer[1] = ':';
                memcpy(buffer + 2, name.data, name.size);
                name = tbox_string_view_make(buffer, name.size + 2);
                break;
            }
        tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, combinator, name);
        return true;
    }

    if (parser->current.type == TBOX_CSS_TOKEN_FUNCTION) {
        tbox_string_view name = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
        size_t argument_start = parser->current.offset + parser->current.text.size + 1;
        tbox_css_parser_advance(parser);
        bool is = tbox_string_view_equal_cstr(name, "is");
        bool where = tbox_string_view_equal_cstr(name, "where");
        bool not = tbox_string_view_equal_cstr(name, "not");
        bool has = tbox_string_view_equal_cstr(name, "has");
        if (is || where || not || has) {
            tbox_css_simple_selector *item = tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, combinator, name);
            return tbox_css_parser_selector_arguments(parser, item, argument_start, is || where, has);
        }
        if (tbox_string_view_equal_cstr(name, "nth-child") || tbox_string_view_equal_cstr(name, "nth-of-type") ||
            tbox_string_view_equal_cstr(name, "nth-last-child") || tbox_string_view_equal_cstr(name, "nth-last-of-type")) {
            bool of = false, space = false;
            bool child = tbox_string_view_equal_cstr(name, "nth-child") || tbox_string_view_equal_cstr(name, "nth-last-child");
            while (parser->current.type != TBOX_CSS_TOKEN_RPAREN && parser->current.type != TBOX_CSS_TOKEN_EOF) {
                tbox_css_token_type type = parser->current.type;
                if (type == TBOX_CSS_TOKEN_IDENT && space && tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("of"))) {
                    of = true;
                    break;
                }
                if (type != TBOX_CSS_TOKEN_S && type != TBOX_CSS_TOKEN_IDENT && type != TBOX_CSS_TOKEN_NUMBER &&
                    type != TBOX_CSS_TOKEN_PLUS && !(type == TBOX_CSS_TOKEN_DELIM && parser->current.text.size == 1 && parser->current.text.data[0] == '-')) return false;
                space = type == TBOX_CSS_TOKEN_S;
                tbox_css_parser_advance(parser);
            }
            if ((!of && parser->current.type != TBOX_CSS_TOKEN_RPAREN) || (of && !child)) return false;
            tbox_string_view argument = tbox_css_parser_copy(parser, tbox_string_view_make(parser->tokenizer.input + argument_start, parser->current.offset - argument_start));
            int64_t a, b;
            if (!tbox_css_parse_anb(argument, &a, &b)) return false;
            tbox_css_simple_selector *item = tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, combinator, name);
            if (of) {
                size_t list_start = parser->current.offset + parser->current.text.size;
                tbox_css_parser_advance(parser);
                if (!tbox_css_parser_selector_arguments(parser, item, list_start, false, false)) return false;
            } else tbox_css_parser_advance(parser);
            item->pseudo_argument = argument;
            item->functional = true;
            return true;
        }
        tbox_css_parser_skip_s(parser);

        tbox_string_view argument = tbox_string_view_make(NULL, 0);
        if (parser->current.type == TBOX_CSS_TOKEN_IDENT ||
            (tbox_string_view_equal_cstr(name, "lang") && parser->current.type == TBOX_CSS_TOKEN_STRING)) {
            argument = tbox_css_parser_copy(parser, parser->current.text);
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
        }

        if (parser->current.type != TBOX_CSS_TOKEN_RPAREN) {
            return false;
        }
        tbox_css_parser_advance(parser); /* ')' */

        tbox_css_simple_selector plain = { .kind = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, .name = name };
        if (tbox_css_selector_pseudo_supported(&plain) ||
            (tbox_string_view_equal_cstr(name, "lang") && argument.size == 0)) return false;

        tbox_css_simple_selector *item = tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, combinator, name);
        item->pseudo_argument          = argument;
        item->functional               = true;
        return true;
    }

    return false;
}

/* compound: [ element_name | '*' ]? qualifier* | qualifier+
 * Every qualifier fused onto this compound (no combinator/whitespace between
 * them in the source) after the first item gets combinator_before == NONE;
 * only the very first item pushed carries `combinator`. */
static bool tbox_css_parser_parse_compound(tbox_css_parser *parser, tbox_vector *out, tbox_css_combinator combinator) {
    bool pushed_any = false;

    if (parser->current.type == TBOX_CSS_TOKEN_IDENT) {
        tbox_string_view name = tbox_string_copy_lower_ascii(parser->arena, parser->current.text);
        tbox_css_parser_advance(parser);
        tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_TYPE, combinator, name);
        pushed_any = true;
    } else if (parser->current.type == TBOX_CSS_TOKEN_STAR) {
        tbox_css_parser_advance(parser);
        tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_UNIVERSAL, combinator, tbox_string_view_make(NULL, 0));
        pushed_any = true;
    }

    for (;;) {
        tbox_css_combinator qualifier_combinator = pushed_any ? TBOX_CSS_COMBINATOR_NONE : combinator;

        if (parser->current.type == TBOX_CSS_TOKEN_DELIM && tbox_string_view_equal_cstr(parser->current.text, "&")) {
            tbox_css_simple_selector *item = tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, qualifier_combinator, tbox_string_view_from_cstr("&"));
            item->nesting = parser->nesting;
            tbox_css_parser_advance(parser);
            pushed_any = true;
        } else if (parser->current.type == TBOX_CSS_TOKEN_HASH) {
            tbox_string_view name = tbox_css_parser_copy(parser, parser->current.text);
            tbox_css_parser_advance(parser);
            tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_ID, qualifier_combinator, name);
            pushed_any = true;
        } else if (parser->current.type == TBOX_CSS_TOKEN_DOT) {
            tbox_css_parser_advance(parser);
            if (parser->current.type != TBOX_CSS_TOKEN_IDENT) {
                return false;
            }
            tbox_string_view name = tbox_css_parser_copy(parser, parser->current.text);
            tbox_css_parser_advance(parser);
            tbox_css_parser_push_simple_selector(out, TBOX_CSS_SIMPLE_SELECTOR_CLASS, qualifier_combinator, name);
            pushed_any = true;
        } else if (parser->current.type == TBOX_CSS_TOKEN_LBRACKET) {
            if (!tbox_css_parser_parse_attribute_qualifier(parser, out, qualifier_combinator)) {
                return false;
            }
            pushed_any = true;
        } else if (parser->current.type == TBOX_CSS_TOKEN_COLON) {
            if (!tbox_css_parser_parse_pseudo_qualifier(parser, out, qualifier_combinator)) {
                return false;
            }
            pushed_any = true;
        } else {
            break;
        }
    }

    return pushed_any;
}

/* selector: compound [ combinator compound ]*
 * S is the one place this has to consult the raw token type instead of
 * blindly skipping it, since S alone (with no '>'/'+'/'~' following) is itself
 * the descendant-combinator signal. */
static bool tbox_css_parser_span_nesting(const tbox_css_parser *parser, size_t start, size_t end) {
    tbox_css_tokenizer tokenizer;
    tbox_css_token token;
    tbox_css_tokenizer_init(&tokenizer, parser->tokenizer.input + start, end - start);
    while (tbox_css_tokenizer_next(&tokenizer, &token) && token.type != TBOX_CSS_TOKEN_EOF)
        if (token.type == TBOX_CSS_TOKEN_DELIM && tbox_string_view_equal_cstr(token.text, "&")) return true;
    return false;
}

static bool tbox_css_parser_parse_selector(tbox_css_parser *parser, tbox_css_selector *out_selector) {
    tbox_vector simple_selectors;
    tbox_vector_init(&simple_selectors, parser->arena, sizeof(tbox_css_simple_selector), 0);

    tbox_css_combinator combinator = TBOX_CSS_COMBINATOR_NONE;
    size_t start = parser->current.offset;
    bool leading = (parser->relative_style || parser->relative_scope) && (parser->current.type == TBOX_CSS_TOKEN_GT ||
        parser->current.type == TBOX_CSS_TOKEN_PLUS || parser->current.type == TBOX_CSS_TOKEN_TILDE);
    if (leading) {
        tbox_css_simple_selector *item = tbox_css_parser_push_simple_selector(&simple_selectors, TBOX_CSS_SIMPLE_SELECTOR_PSEUDO,
            TBOX_CSS_COMBINATOR_NONE, tbox_string_view_from_cstr(parser->relative_style ? "&" : "scope"));
        item->nesting = parser->nesting;
        combinator = parser->current.type == TBOX_CSS_TOKEN_GT ? TBOX_CSS_COMBINATOR_CHILD :
            parser->current.type == TBOX_CSS_TOKEN_PLUS ? TBOX_CSS_COMBINATOR_ADJACENT_SIBLING : TBOX_CSS_COMBINATOR_GENERAL_SIBLING;
        tbox_css_parser_advance(parser);
        tbox_css_parser_skip_s(parser);
    }

    for (;;) {
        if (!tbox_css_parser_parse_compound(parser, &simple_selectors, combinator)) {
            return false;
        }
        if (parser->selector_argument) {
            for (size_t i = 0; i < simple_selectors.length; i++) {
                const tbox_css_simple_selector *item = tbox_vector_at_const(&simple_selectors, i);
                if (item->kind == TBOX_CSS_SIMPLE_SELECTOR_PSEUDO &&
                    ((item->name.size >= 2 && item->name.data[0] == ':') || !tbox_css_selector_pseudo_supported(item))) return false;
            }
        }

        if (parser->current.type == TBOX_CSS_TOKEN_S) {
            tbox_css_parser_advance(parser);
            if (parser->current.type == TBOX_CSS_TOKEN_GT) {
                combinator = TBOX_CSS_COMBINATOR_CHILD;
                tbox_css_parser_advance(parser);
                tbox_css_parser_skip_s(parser);
                continue;
            }
            if (parser->current.type == TBOX_CSS_TOKEN_PLUS) {
                combinator = TBOX_CSS_COMBINATOR_ADJACENT_SIBLING;
                tbox_css_parser_advance(parser);
                tbox_css_parser_skip_s(parser);
                continue;
            }
            if (parser->current.type == TBOX_CSS_TOKEN_TILDE) {
                combinator = TBOX_CSS_COMBINATOR_GENERAL_SIBLING;
                tbox_css_parser_advance(parser);
                tbox_css_parser_skip_s(parser);
                continue;
            }
            if (tbox_css_token_can_start_simple_selector(parser->current.type) ||
                (parser->current.type == TBOX_CSS_TOKEN_DELIM && tbox_string_view_equal_cstr(parser->current.text, "&"))) {
                combinator = TBOX_CSS_COMBINATOR_DESCENDANT;
                continue;
            }
            break; /* trailing S before ',' / '{' / garbage -- selector is done */
        }
        if (parser->current.type == TBOX_CSS_TOKEN_GT) {
            combinator = TBOX_CSS_COMBINATOR_CHILD;
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
            continue;
        }
        if (parser->current.type == TBOX_CSS_TOKEN_PLUS) {
            combinator = TBOX_CSS_COMBINATOR_ADJACENT_SIBLING;
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
            continue;
        }
        if (parser->current.type == TBOX_CSS_TOKEN_TILDE) {
            combinator = TBOX_CSS_COMBINATOR_GENERAL_SIBLING;
            tbox_css_parser_advance(parser);
            tbox_css_parser_skip_s(parser);
            continue;
        }
        break;
    }

    if (parser->relative_style && !leading && !tbox_css_parser_span_nesting(parser, start, parser->current.offset)) {
        tbox_css_simple_selector *items = tbox_arena_alloc(parser->arena, (simple_selectors.length + 1) * sizeof(*items));
        if (items == NULL) return false;
        items[0] = (tbox_css_simple_selector){ .kind = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO,
            .name = tbox_string_view_from_cstr("&"), .nesting = parser->nesting };
        memcpy(items + 1, simple_selectors.data, simple_selectors.length * sizeof(*items));
        items[1].combinator_before = TBOX_CSS_COMBINATOR_DESCENDANT;
        simple_selectors.data = items;
        simple_selectors.length++;
    }
    out_selector->simple_selectors      = simple_selectors.data;
    out_selector->simple_selector_count = simple_selectors.length;
    return true;
}

/* selector_group: selector [ ',' S* selector ]* */
static bool tbox_css_parser_parse_selector_group(tbox_css_parser *parser, tbox_vector *out_selectors) {
    for (;;) {
        tbox_css_selector selector;
        if (!tbox_css_parser_parse_selector(parser, &selector)) {
            return false;
        }
        *(tbox_css_selector *)tbox_vector_push(out_selectors) = selector;

        if (parser->current.type != TBOX_CSS_TOKEN_COMMA) {
            return true;
        }
        tbox_css_parser_advance(parser);
        tbox_css_parser_skip_s(parser);
    }
}

/* declaration: IDENT S* ':' S* <raw tokens up to top-level ';' or '}'>
 *
 * STRING/URL tokens are already atomic (the tokenizer swallows their
 * internal ';'/'{'/'}'/quotes as part of one token), so this only needs to
 * track '('/'['/'{' vs ')'/']'/'}' depth at the *token* level -- it never
 * needs to special-case string/URL contents itself. Uses
 * tokenizer.position (the byte cursor after consuming a token), not
 * token.text.size, to find the end of the raw slice: STRING/URL/HASH/
 * AT_KEYWORD tokens all strip delimiters from .text, so .text.size alone
 * would under-count the source bytes actually consumed.
 *
 * Worked example: `content: ";";` -- the ';' inside the STRING token never
 * desynchronizes anything because it's part of one atomic STRING token; the
 * captured raw value is `";"`, quotes included.
 *
 * Worked example: `color red; margin: 0;` -- `color` isn't followed by ':',
 * so this falls into skip_to_semicolon_or_rbrace and discards `color red;`
 * whole; the next call starts fresh at `margin` and succeeds normally. */
static bool tbox_css_parser_parse_declaration(tbox_css_parser *parser, tbox_vector *out_declarations) {
    if (parser->current.type != TBOX_CSS_TOKEN_IDENT) {
        tbox_css_parser_skip_to_semicolon_or_rbrace(parser);
        return false;
    }
    tbox_string_view raw_property = parser->current.text;
    tbox_string_view property = raw_property.size > 2 && raw_property.data[0] == '-' && raw_property.data[1] == '-' ?
        tbox_css_parser_copy(parser, raw_property) : tbox_string_copy_lower_ascii(parser->arena, raw_property);
    tbox_css_parser_advance(parser);
    tbox_css_parser_skip_s(parser);

    if (parser->current.type != TBOX_CSS_TOKEN_COLON) {
        tbox_css_parser_skip_to_semicolon_or_rbrace(parser);
        return false;
    }
    tbox_css_parser_advance(parser);
    tbox_css_parser_skip_s(parser);

    size_t value_start          = parser->current.offset;
    size_t last_significant_end = value_start;
    int depth                   = 0;

    while (parser->current.type != TBOX_CSS_TOKEN_EOF && !(depth == 0 && (parser->current.type == TBOX_CSS_TOKEN_SEMICOLON || parser->current.type == TBOX_CSS_TOKEN_RBRACE))) {
        tbox_css_token_type type = parser->current.type;

        if (tbox_css_token_opens(type)) {
            depth++;
        } else if (tbox_css_token_closes(type) && depth > 0) {
            depth--;
        }

        /* tokenizer.position is, right now (before advancing), the byte
         * offset just past the *current* token -- advancing would move it
         * past whatever token comes next instead, which is why this capture
         * has to happen here and not after tbox_css_parser_advance below. */
        if (type != TBOX_CSS_TOKEN_S) {
            last_significant_end = parser->tokenizer.position;
        }

        tbox_css_parser_advance(parser);
    }

    tbox_string_view raw_value = tbox_string_view_make(parser->tokenizer.input + value_start, last_significant_end - value_start);

    tbox_css_declaration *declaration = tbox_vector_push(out_declarations);
    declaration->property             = property;
    declaration->value                = tbox_css_parser_copy(parser, raw_value);

    if (parser->current.type == TBOX_CSS_TOKEN_SEMICOLON) {
        tbox_css_parser_advance(parser);
    }

    return true;
}

/* declaration_list: S* [ declaration? [ ';' S* declaration? ]* ]
 * Current token is '{' on entry; consumes through the matching '}' (or EOF)
 * itself. */
static void tbox_css_parser_parse_declaration_list(tbox_css_parser *parser, tbox_css_ruleset *out_ruleset) {
    tbox_css_parser_advance(parser); /* '{' */

    tbox_vector declarations;
    tbox_vector_init(&declarations, parser->arena, sizeof(tbox_css_declaration), 0);

    while (parser->current.type != TBOX_CSS_TOKEN_RBRACE && parser->current.type != TBOX_CSS_TOKEN_EOF) {
        if (parser->current.type == TBOX_CSS_TOKEN_S || parser->current.type == TBOX_CSS_TOKEN_SEMICOLON) {
            tbox_css_parser_advance(parser);
            continue;
        }
        tbox_css_parser_parse_declaration(parser, &declarations);
    }

    if (parser->current.type == TBOX_CSS_TOKEN_RBRACE) {
        tbox_css_parser_advance(parser);
    }

    out_ruleset->declarations      = declarations.data;
    out_ruleset->declaration_count = declarations.length;
}

/* ruleset: selector_group '{' declaration_list '}'
 *
 * Worked example: `1bad { color: red; } p { color: blue; }` -- parse_compound
 * fails on the leading NUMBER token, so parse_selector_group fails having
 * consumed nothing; recover_ruleset then scans forward to the next
 * top-level '{' and discards that whole block, resynchronizing exactly at
 * `p { ... }`, which then parses normally.
 *
 * Worked example: `p, { color: red; }` -- the second selector attempt (after
 * the comma) fails immediately on '{', so the *whole* selector_group fails
 * even though `p` alone parsed fine; recover_ruleset discards the entire
 * `{ color: red; }` block, dropping the rule completely -- this matches
 * CSS2.1's rule that an error anywhere in a selector group invalidates the
 * whole ruleset. */
/* ---- @layer ----
 * A layer is a node under its parent layer (0: the stylesheet itself),
 * created at its first mention; ids are index + 1. A named layer is found
 * again by (parent, name); each anonymous `@layer { }` is a new node. */
static size_t tbox_css_parser_layer_child(tbox_css_parser *parser, size_t parent, tbox_string_view name, const tbox_css_media_condition *media) {
    size_t count = tbox_vector_length(parser->layers);
    size_t id = count + 1;
    for (size_t i = 0; i < count && name.size > 0; i++) {
        const tbox_css_layer_node *node = tbox_vector_at(parser->layers, i);
        if (node->parent == parent && tbox_string_view_equal(node->name, name)) {
            id = i + 1;
            break;
        }
    }
    if (id > count) {
        tbox_css_layer_node *node = tbox_vector_push(parser->layers);
        node->name                = tbox_css_parser_copy(parser, name);
        node->parent              = parent;
        node->rank                = 0;
    }
    tbox_css_layer_event *event = tbox_vector_push(parser->layer_events);
    *event = (tbox_css_layer_event){id, media};
    return id;
}

/* The node for dotted `name` ("a.b.c") under `parent`, creating it. */
static size_t tbox_css_parser_layer_path(tbox_css_parser *parser, size_t parent, tbox_string_view name, const tbox_css_media_condition *media) {
    size_t start = 0;
    for (size_t i = 0; i <= name.size; i++)
        if (i == name.size || name.data[i] == '.') {
            parent = tbox_css_parser_layer_child(parser, parent, tbox_string_view_make(name.data + start, i - start), media);
            start  = i + 1;
        }
    return parent;
}

/* One `IDENT ['.' IDENT]*` layer name at the current token, as the raw
 * source text; false (nothing consumed beyond it) when malformed. */
static bool tbox_css_parser_layer_name(tbox_css_parser *parser, tbox_string_view *out) {
    tbox_css_parser_skip_s(parser);
    if (parser->current.type != TBOX_CSS_TOKEN_IDENT)
        return false;
    size_t start = parser->current.offset;
    size_t end   = start + parser->current.text.size;
    tbox_css_parser_advance(parser);
    while (parser->current.type == TBOX_CSS_TOKEN_DOT) {
        tbox_css_parser_advance(parser);
        if (parser->current.type != TBOX_CSS_TOKEN_IDENT || parser->current.offset != end + 1)
            return false;
        end = parser->current.offset + parser->current.text.size;
        tbox_css_parser_advance(parser);
    }
    *out = tbox_string_view_make(parser->tokenizer.input + start, end - start);
    return true;
}

/* Post-order ranks: a layer's sublayers come before the layer's own rules,
 * siblings in order of first mention. */
static void tbox_css_parser_rank_layers(tbox_vector *layers, size_t parent, unsigned *ranks, unsigned *counter) {
    size_t count = tbox_vector_length(layers);
    for (size_t i = 0; i < count; i++) {
        const tbox_css_layer_node *node = tbox_vector_at(layers, i);
        if (node->parent != parent)
            continue;
        tbox_css_parser_rank_layers(layers, i + 1, ranks, counter);
        ranks[i + 1] = ++*counter;
    }
}

static void tbox_css_parser_parse_rules(tbox_css_parser *parser, tbox_vector *rulesets, tbox_vector *faces, const tbox_css_media_condition *media, bool nested, size_t layer, bool starting, bool style_body);

/* Parenthesized selector group in an @scope prelude. */
static bool tbox_css_parser_scope_bound(tbox_css_parser *parser, bool limit, tbox_css_selector **out, size_t *count) {
    if (parser->current.type != TBOX_CSS_TOKEN_LPAREN) return false;
    size_t start = parser->current.offset + 1;
    int depth = 1;
    tbox_css_parser_advance(parser);
    while (parser->current.type != TBOX_CSS_TOKEN_EOF) {
        if (parser->current.type == TBOX_CSS_TOKEN_RPAREN && --depth == 0) break;
        if (parser->current.type == TBOX_CSS_TOKEN_LPAREN || parser->current.type == TBOX_CSS_TOKEN_FUNCTION) depth++;
        tbox_css_parser_advance(parser);
    }
    if (depth != 0) return false;
    size_t end = parser->current.offset;
    tbox_css_parser bound;
    tbox_css_parser_init(&bound, parser->tokenizer.input + start, end - start, parser->arena);
    bound.nesting = limit ? NULL : parser->nesting;
    bound.relative_style = bound.nesting != NULL;
    bound.relative_scope = limit || parser->scope != NULL;
    bound.selector_argument = true; /* strict list, without pseudo-elements */
    tbox_vector selectors;
    tbox_vector_init(&selectors, parser->arena, sizeof(tbox_css_selector), 0);
    bool valid = tbox_css_parser_parse_selector_group(&bound, &selectors) && bound.current.type == TBOX_CSS_TOKEN_EOF;
    if (valid) { *out = selectors.data; *count = selectors.length; }
    tbox_css_parser_advance(parser);
    tbox_css_parser_skip_s(parser);
    for (size_t i = 0; valid && i < *count; i++)
        for (size_t j = 0; j < (*out)[i].simple_selector_count; j++) {
            const tbox_css_simple_selector *item = &(*out)[i].simple_selectors[j];
            if (item->kind == TBOX_CSS_SIMPLE_SELECTOR_PSEUDO && item->name.size > 1 && item->name.data[0] == ':' && item->name.data[1] == ':') valid = false;
        }
    return valid;
}

static void tbox_css_parser_parse_scope(tbox_css_parser *parser, tbox_vector *rulesets, tbox_vector *faces,
    const tbox_css_media_condition *media, size_t layer, bool starting) {
    tbox_css_scope *scope = tbox_arena_alloc_zero(parser->arena, sizeof(*scope));
    scope->parent = parser->scope;
    scope->source_offset = parser->current.offset;
    tbox_css_parser_skip_s(parser);
    bool valid = true;
    if (parser->current.type == TBOX_CSS_TOKEN_LPAREN)
        valid = tbox_css_parser_scope_bound(parser, false, &scope->start, &scope->start_count);
    if (valid && parser->current.type == TBOX_CSS_TOKEN_IDENT && tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("to"))) {
        tbox_css_parser_advance(parser);
        tbox_css_parser_skip_s(parser);
        valid = tbox_css_parser_scope_bound(parser, true, &scope->limit, &scope->limit_count);
    }
    if (!valid || parser->current.type != TBOX_CSS_TOKEN_LBRACE) {
        tbox_css_parser_skip_at_rule(parser);
        return;
    }
    const tbox_css_nesting *parent = parser->nesting;
    const tbox_css_nesting *declaration_parent = parser->declaration_parent;
    bool relative_scope = parser->relative_scope;
    /* A scope resets the parent of '&'. Direct declarations select the
     * root with zero specificity, independently of the outer style rule. */
    tbox_css_simple_selector *item = tbox_arena_alloc_zero(parser->arena, sizeof(*item));
    *item = (tbox_css_simple_selector){ .kind = TBOX_CSS_SIMPLE_SELECTOR_PSEUDO, .name = tbox_string_view_from_cstr("&") };
    tbox_css_selector *selector = tbox_arena_alloc(parser->arena, sizeof(*selector));
    *selector = (tbox_css_selector){item, 1};
    parser->declaration_parent = tbox_css_nesting_create(parser->arena, selector, 1);
    parser->nesting = NULL;
    parser->relative_scope = true;
    parser->scope = scope;
    tbox_css_parser_advance(parser);
    tbox_css_parser_parse_rules(parser, rulesets, faces, media, true, layer, starting, false);
    parser->scope = scope->parent;
    parser->nesting = parent;
    parser->declaration_parent = declaration_parent;
    parser->relative_scope = relative_scope;
}

/* Descriptor rules are kept independently from selector rules. */
static void tbox_css_parser_parse_registration(tbox_css_parser *parser, bool property, const tbox_css_media_condition *media) {
    tbox_css_parser_skip_s(parser);
    if (parser->current.type != TBOX_CSS_TOKEN_IDENT) {
        tbox_css_parser_skip_at_rule(parser);
        return;
    }
    tbox_string_view name = tbox_css_parser_copy(parser, parser->current.text);
    tbox_css_parser_advance(parser);
    tbox_css_parser_skip_s(parser);
    if (parser->current.type != TBOX_CSS_TOKEN_LBRACE) {
        tbox_css_parser_skip_at_rule(parser);
        return;
    }
    tbox_css_ruleset block = {0};
    tbox_css_parser_parse_declaration_list(parser, &block);
    if (!property) {
        if (tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr("none")) ||
            tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr("decimal"))) return;
        tbox_css_named_rule *rule = tbox_arena_alloc_zero(parser->arena, sizeof(*rule));
        *rule = (tbox_css_named_rule){ name, block.declarations, block.declaration_count, media, parser->counter_styles };
        parser->counter_styles = rule;
        return;
    }
    if (name.size <= 2 || name.data[0] != '-' || name.data[1] != '-') return;
    tbox_css_property_rule rule = { .name = name, .media = media, .next = parser->properties };
    bool has_inherits = false;
    for (size_t i = 0; i < block.declaration_count; i++) {
        const tbox_css_declaration *d = &block.declarations[i];
        if (tbox_string_view_equal_cstr(d->property, "syntax")) {
            tbox_string_view v = d->value;
            if (v.size >= 2 && (v.data[0] == '\'' || v.data[0] == '"') && v.data[v.size - 1] == v.data[0])
                rule.syntax = tbox_string_view_make(v.data + 1, v.size - 2);
        } else if (tbox_string_view_equal_cstr(d->property, "inherits")) {
            if (tbox_string_view_equal_ascii_ci(d->value, tbox_string_view_from_cstr("true")) || tbox_string_view_equal_ascii_ci(d->value, tbox_string_view_from_cstr("false"))) {
                has_inherits = true;
                rule.inherits = tbox_string_view_equal_ascii_ci(d->value, tbox_string_view_from_cstr("true"));
            }
        } else if (tbox_string_view_equal_cstr(d->property, "initial-value")) rule.initial = d->value;
    }
    tbox_string_view initial;
    if (!has_inherits || rule.syntax.size == 0 ||
        (!tbox_string_view_equal_cstr(rule.syntax, "*") && rule.initial.size == 0) ||
        !tbox_style_registered_value(parser->arena, rule.syntax, rule.initial, NULL, &initial)) return;
    rule.initial = initial;
    tbox_css_property_rule *copy = tbox_arena_alloc(parser->arena, sizeof(*copy));
    *copy = rule;
    parser->properties = copy;
}

/* AT_KEYWORD `layer` already consumed: `@layer a, b.c;` declares layers in
 * order, `@layer a { ... }` / `@layer { ... }` holds rules. A malformed
 * prelude declares nothing and is skipped. */
static void tbox_css_parser_parse_layer(tbox_css_parser *parser, tbox_vector *rulesets, tbox_vector *faces, const tbox_css_media_condition *media, size_t layer, bool starting) {
    tbox_css_parser_skip_s(parser);
    if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
        size_t anonymous = tbox_css_parser_layer_child(parser, layer, tbox_string_view_make(NULL, 0), media);
        tbox_css_parser_advance(parser);
        tbox_css_parser_parse_rules(parser, rulesets, faces, media, true, anonymous, starting, false);
        return;
    }
    tbox_string_view names[32];
    size_t count = 0;
    bool valid   = true;
    for (;;) {
        if (count == sizeof(names) / sizeof(names[0]) || !tbox_css_parser_layer_name(parser, &names[count])) {
            valid = false;
            break;
        }
        count++;
        tbox_css_parser_skip_s(parser);
        if (parser->current.type != TBOX_CSS_TOKEN_COMMA)
            break;
        tbox_css_parser_advance(parser);
    }
    if (valid && count == 1 && parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
        size_t node = tbox_css_parser_layer_path(parser, layer, names[0], media);
        tbox_css_parser_advance(parser);
        tbox_css_parser_parse_rules(parser, rulesets, faces, media, true, node, starting, false);
        return;
    }
    if (valid && parser->current.type == TBOX_CSS_TOKEN_SEMICOLON) {
        for (size_t i = 0; i < count; i++)
            tbox_css_parser_layer_path(parser, layer, names[i], media);
        tbox_css_parser_advance(parser);
        return;
    }
    tbox_css_parser_skip_at_rule(parser);
}

/* AT_KEYWORD `keyframes` already consumed: `<name> { <keyframe>* }`, each
 * `<from|to|percentage>#  { declarations }`. A keyframe with a bad
 * selector is dropped alone; a bad name drops the rule. */
static void tbox_css_parser_parse_keyframes(tbox_css_parser *parser, const tbox_css_media_condition *media) {
    tbox_css_parser_skip_s(parser);
    if (parser->current.type != TBOX_CSS_TOKEN_IDENT && parser->current.type != TBOX_CSS_TOKEN_STRING) {
        tbox_css_parser_skip_at_rule(parser);
        return;
    }
    tbox_string_view name = tbox_css_parser_copy(parser, parser->current.text);
    bool reserved = parser->current.type == TBOX_CSS_TOKEN_IDENT &&
                    (tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr("none")) || tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr("initial")) ||
                     tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr("inherit")) || tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr("unset")));
    tbox_css_parser_advance(parser);
    tbox_css_parser_skip_s(parser);
    if (reserved || parser->current.type != TBOX_CSS_TOKEN_LBRACE) {
        tbox_css_parser_skip_at_rule(parser);
        return;
    }
    tbox_css_parser_advance(parser);
    tbox_vector frames;
    tbox_vector_init(&frames, parser->arena, sizeof(tbox_css_keyframe), 0);
    for (;;) {
        while (parser->current.type == TBOX_CSS_TOKEN_S || parser->current.type == TBOX_CSS_TOKEN_SEMICOLON)
            tbox_css_parser_advance(parser);
        if (parser->current.type == TBOX_CSS_TOKEN_EOF)
            break;
        if (parser->current.type == TBOX_CSS_TOKEN_RBRACE) {
            tbox_css_parser_advance(parser);
            break;
        }
        double offsets[16];
        size_t offset_count = 0;
        bool valid = true;
        for (;;) {
            tbox_css_parser_skip_s(parser);
            double offset = -1.0;
            if (parser->current.type == TBOX_CSS_TOKEN_IDENT) {
                if (tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("from"))) offset = 0.0;
                else if (tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("to"))) offset = 1.0;
                tbox_css_parser_advance(parser);
            } else if (parser->current.type == TBOX_CSS_TOKEN_NUMBER) {
                double percent;
                if (!tbox_number_parse(parser->current.text, &percent)) percent = -1.0;
                tbox_css_parser_advance(parser);
                if (parser->current.type == TBOX_CSS_TOKEN_DELIM && parser->current.text.size == 1 && parser->current.text.data[0] == '%') {
                    tbox_css_parser_advance(parser);
                    if (percent >= 0.0 && percent <= 100.0) offset = percent / 100.0;
                }
            }
            if (offset < 0.0 || offset_count == sizeof(offsets) / sizeof(offsets[0])) valid = false;
            else offsets[offset_count++] = offset;
            tbox_css_parser_skip_s(parser);
            if (!valid || parser->current.type != TBOX_CSS_TOKEN_COMMA) break;
            tbox_css_parser_advance(parser);
        }
        if (!valid || parser->current.type != TBOX_CSS_TOKEN_LBRACE) {
            /* drop this keyframe: up to its block, or to the rule's '}' */
            int depth = 0;
            while (parser->current.type != TBOX_CSS_TOKEN_EOF && !(depth == 0 && (parser->current.type == TBOX_CSS_TOKEN_LBRACE || parser->current.type == TBOX_CSS_TOKEN_RBRACE))) {
                if (tbox_css_token_opens_nested(parser->current.type)) depth++;
                else if (tbox_css_token_closes_nested(parser->current.type) && depth > 0) depth--;
                tbox_css_parser_advance(parser);
            }
            if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) tbox_css_parser_skip_block(parser);
            continue;
        }
        tbox_css_ruleset block = {0};
        tbox_css_parser_parse_declaration_list(parser, &block);
        for (size_t i = 0; i < offset_count; i++) {
            tbox_css_keyframe *frame = tbox_vector_push(&frames);
            if (frame == NULL) break;
            frame->offset            = offsets[i];
            frame->declarations      = block.declarations;
            frame->declaration_count = block.declaration_count;
        }
    }
    size_t count = tbox_vector_length(&frames);
    if (count == 0 || parser->keyframes == NULL)
        return;
    tbox_css_keyframe *items = frames.data;
    for (size_t i = 1; i < count; i++) /* stable insertion sort by offset */
        for (size_t j = i; j > 0 && items[j - 1].offset > items[j].offset; j--) {
            tbox_css_keyframe swap = items[j - 1];
            items[j - 1] = items[j];
            items[j] = swap;
        }
    tbox_css_keyframes_rule *rule = tbox_vector_push(parser->keyframes);
    if (rule == NULL) return;
    rule->name        = name;
    rule->frames      = items;
    rule->frame_count = count;
    rule->media       = media;
}

/* A declaration starts with IDENT ':' and has no top-level block before
 * its terminator, except custom properties, whose values may contain {}. */
static bool tbox_css_parser_style_declaration(const tbox_css_parser *parser) {
    if (parser->current.type != TBOX_CSS_TOKEN_IDENT) return false;
    bool custom = parser->current.text.size > 2 && parser->current.text.data[0] == '-' && parser->current.text.data[1] == '-';
    tbox_css_tokenizer look = parser->tokenizer;
    tbox_css_token token;
    do { tbox_css_tokenizer_next(&look, &token); } while (token.type == TBOX_CSS_TOKEN_S);
    if (custom && token.type == TBOX_CSS_TOKEN_COLON) return true;
    size_t depth = 0;
    for (;;) {
        if (token.type == TBOX_CSS_TOKEN_EOF) return true;
        if (depth == 0 && (token.type == TBOX_CSS_TOKEN_RBRACE || token.type == TBOX_CSS_TOKEN_SEMICOLON)) return true;
        if (depth == 0 && token.type == TBOX_CSS_TOKEN_LBRACE) return false;
        if (tbox_css_token_opens_nested(token.type)) depth++;
        else if (tbox_css_token_closes_nested(token.type) && depth > 0) depth--;
        tbox_css_tokenizer_next(&look, &token);
    }
}

static void tbox_css_parser_emit_segment(tbox_css_parser *parser, tbox_vector *rulesets, tbox_vector *declarations,
    const tbox_css_media_condition *media, size_t layer, bool starting, bool *emitted) {
    if (parser->declaration_parent == NULL || (declarations->length == 0 && *emitted)) return;
    tbox_css_ruleset rule = { .selectors = parser->declaration_parent->selectors, .selector_count = parser->declaration_parent->count,
        .declarations = declarations->data, .declaration_count = declarations->length, .media = media,
        .scope = parser->scope, .layer = (unsigned)layer, .starting_style = starting };
    *(tbox_css_ruleset *)tbox_vector_push(rulesets) = rule;
    tbox_vector_init(declarations, parser->arena, sizeof(tbox_css_declaration), 0);
    *emitted = true;
}

static void tbox_css_parser_parse_style_rule(tbox_css_parser *parser, tbox_vector *rulesets, tbox_vector *faces,
    const tbox_css_media_condition *media, size_t layer, bool starting, tbox_vector *declarations, bool *emitted) {
    tbox_vector selectors;
    tbox_vector_init(&selectors, parser->arena, sizeof(tbox_css_selector), 0);
    bool previous_relative = parser->relative_style;
    parser->relative_style = parser->nesting != NULL;
    bool valid = tbox_css_parser_parse_selector_group(parser, &selectors) && parser->current.type == TBOX_CSS_TOKEN_LBRACE;
    parser->relative_style = previous_relative;
    if (!valid) { tbox_css_parser_recover_ruleset(parser); return; }
    tbox_css_parser_emit_segment(parser, rulesets, declarations, media, layer, starting, emitted);
    const tbox_css_nesting *parent = parser->nesting;
    const tbox_css_nesting *declaration_parent = parser->declaration_parent;
    bool relative_scope = parser->relative_scope;
    parser->nesting = tbox_css_nesting_create(parser->arena, selectors.data, selectors.length);
    parser->declaration_parent = parser->nesting;
    parser->relative_scope = false;
    tbox_css_parser_advance(parser);
    tbox_css_parser_parse_rules(parser, rulesets, faces, media, true, layer, starting, true);
    parser->nesting = parent;
    parser->declaration_parent = declaration_parent;
    parser->relative_scope = relative_scope;
}

/* stylesheet: [ CDO | CDC | S | statement ]*
 * Forward-progress invariant: every iteration either consumes at least one
 * S/CDO/CDC/AT_KEYWORD token, or calls parse_ruleset, which -- whether it
 * succeeds or calls recover_ruleset -- always leaves the tokenizer strictly
 * past where it started (recovery always finds a block to discard or
 * reaches EOF). So the parser can never spin without making progress on
 * malformed input. */
static void tbox_css_parser_parse_rules(tbox_css_parser *parser, tbox_vector *rulesets, tbox_vector *faces, const tbox_css_media_condition *media, bool nested, size_t layer, bool starting, bool style_body) {
    if (parser->rule_depth >= 64) {
        size_t depth = 1;
        while (parser->current.type != TBOX_CSS_TOKEN_EOF && depth > 0) {
            if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) depth++;
            else if (parser->current.type == TBOX_CSS_TOKEN_RBRACE) depth--;
            tbox_css_parser_advance(parser);
        }
        return;
    }
    parser->rule_depth++;
    tbox_vector declarations;
    tbox_vector_init(&declarations, parser->arena, sizeof(tbox_css_declaration), 0);
    bool emitted = !style_body;
    for (;;) {
        while (parser->current.type == TBOX_CSS_TOKEN_S || parser->current.type == TBOX_CSS_TOKEN_CDO || parser->current.type == TBOX_CSS_TOKEN_CDC) {
            tbox_css_parser_advance(parser);
        }
        if (parser->current.type == TBOX_CSS_TOKEN_EOF) {
            break;
        }
        if (nested && parser->current.type == TBOX_CSS_TOKEN_RBRACE) {
            tbox_css_parser_advance(parser);
            break;
        }
        if (parser->declaration_parent != NULL && parser->current.type == TBOX_CSS_TOKEN_SEMICOLON) {
            tbox_css_parser_advance(parser);
            continue;
        }
        if (parser->declaration_parent != NULL && tbox_css_parser_style_declaration(parser)) {
            tbox_css_parser_parse_declaration(parser, &declarations);
            continue;
        }
        if (parser->current.type == TBOX_CSS_TOKEN_AT_KEYWORD) {
            tbox_css_parser_emit_segment(parser, rulesets, &declarations, media, layer, starting, &emitted);
            bool is_scope = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("scope"));
            bool is_property = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("property"));
            bool is_counter_style = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("counter-style"));
            bool is_container = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("container"));
            bool is_media = is_container || tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("media"));
            bool is_palette = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("font-palette-values"));
            bool is_font_face = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("font-face"));
            bool is_layer = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("layer"));
            bool is_starting = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("starting-style"));
            bool is_supports = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("supports"));
            bool is_keyframes = tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("keyframes")) ||
                                tbox_string_view_equal_ascii_ci(parser->current.text, tbox_string_view_from_cstr("-webkit-keyframes"));
            tbox_css_parser_advance(parser);
            if (parser->nesting != NULL && (is_property || is_counter_style || is_palette || is_font_face || is_keyframes)) {
                tbox_css_parser_skip_at_rule(parser);
                continue;
            }
            if (is_scope) {
                tbox_css_parser_parse_scope(parser, rulesets, faces, media, layer, starting);
                continue;
            }
            if (is_property || is_counter_style) {
                tbox_css_parser_parse_registration(parser, is_property, media);
                continue;
            }
            if (is_keyframes) {
                tbox_css_parser_parse_keyframes(parser, media);
                continue;
            }
            if (is_starting) {
                /* @starting-style { rules }: kept, flagged for the starting
                 * style only (see tbox_css_ruleset.starting_style). */
                tbox_css_parser_skip_s(parser);
                if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
                    tbox_css_parser_advance(parser);
                    tbox_css_parser_parse_rules(parser, rulesets, faces, media, true, layer, true, false);
                } else tbox_css_parser_skip_at_rule(parser);
                continue;
            }
            if (is_layer) {
                tbox_css_parser_parse_layer(parser, rulesets, faces, media, layer, starting);
                continue;
            }
            if (is_palette) {
                tbox_css_parser_skip_s(parser);
                tbox_string_view name = parser->current.text;
                bool valid = parser->current.type == TBOX_CSS_TOKEN_IDENT && name.size > 2 && name.data[0] == '-' && name.data[1] == '-';
                if (valid) {
                    name = tbox_css_parser_copy(parser, name);
                    tbox_css_parser_advance(parser);
                    tbox_css_parser_skip_s(parser);
                }
                if (valid && parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
                    tbox_css_ruleset block = {0};
                    tbox_css_parser_parse_declaration_list(parser, &block);
                    tbox_css_font_palette_rule *palette = tbox_vector_push(parser->palettes);
                    if (palette != NULL) *palette = (tbox_css_font_palette_rule){name, block.declarations, block.declaration_count, media};
                } else tbox_css_parser_skip_at_rule(parser);
                continue;
            }
            if (is_font_face) {
                while (parser->current.type == TBOX_CSS_TOKEN_S) tbox_css_parser_advance(parser);
                if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
                    tbox_css_ruleset block = {0};
                    tbox_css_parser_parse_declaration_list(parser, &block);
                    if (media == NULL) {
                        tbox_css_font_face_rule *face = tbox_vector_push(faces);
                        face->declarations = block.declarations;
                        face->declaration_count = block.declaration_count;
                    }
                } else tbox_css_parser_skip_at_rule(parser);
                continue;
            }
            if (is_supports) {
                /* @supports <condition> { rules }: decided here, once --
                 * what tbox supports never changes (tbox_css_supports). */
                size_t start = parser->current.offset;
                int depth = 0;
                while (parser->current.type != TBOX_CSS_TOKEN_EOF) {
                    tbox_css_token_type type = parser->current.type;
                    if (depth == 0 && (type == TBOX_CSS_TOKEN_LBRACE || type == TBOX_CSS_TOKEN_SEMICOLON)) break;
                    if (tbox_css_token_opens_nested(type)) depth++;
                    else if (tbox_css_token_closes_nested(type) && depth > 0) depth--;
                    tbox_css_parser_advance(parser);
                }
                if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
                    tbox_string_view condition = tbox_string_view_make(parser->tokenizer.input + start, parser->current.offset - start);
                    if (tbox_css_supports(condition)) {
                        tbox_css_parser_advance(parser);
                        tbox_css_parser_parse_rules(parser, rulesets, faces, media, true, layer, starting, false);
                    } else tbox_css_parser_skip_block(parser);
                } else if (parser->current.type == TBOX_CSS_TOKEN_SEMICOLON) tbox_css_parser_advance(parser);
                continue;
            }
            if (is_media) {
                size_t start = parser->current.offset;
                int depth = 0;
                while (parser->current.type != TBOX_CSS_TOKEN_EOF) {
                    tbox_css_token_type type = parser->current.type;
                    if (depth == 0 && (type == TBOX_CSS_TOKEN_LBRACE || type == TBOX_CSS_TOKEN_SEMICOLON)) break;
                    if (tbox_css_token_opens_nested(type)) depth++;
                    else if (tbox_css_token_closes_nested(type) && depth > 0) depth--;
                    tbox_css_parser_advance(parser);
                }
                if (parser->current.type == TBOX_CSS_TOKEN_LBRACE) {
                    size_t end = parser->current.offset;
                    tbox_css_media_condition *condition = tbox_arena_alloc(parser->arena, sizeof(*condition));
                    if (condition != NULL) {
                        condition->query = tbox_css_parser_copy(parser, tbox_string_view_make(parser->tokenizer.input + start, end - start));
                        condition->parent = media;
                        condition->container = is_container;
                        tbox_css_parser_advance(parser);
                        tbox_css_parser_parse_rules(parser, rulesets, faces, condition, true, layer, starting, false);
                    } else {
                        tbox_css_parser_skip_block(parser);
                    }
                } else if (parser->current.type == TBOX_CSS_TOKEN_SEMICOLON) tbox_css_parser_advance(parser);
                continue;
            }
            tbox_css_parser_skip_at_rule(parser);
            continue;
        }

        tbox_css_parser_parse_style_rule(parser, rulesets, faces, media, layer, starting, &declarations, &emitted);
    }
    tbox_css_parser_emit_segment(parser, rulesets, &declarations, media, layer, starting, &emitted);
    parser->rule_depth--;
}

void tbox_css_parser_run(tbox_css_parser *parser, tbox_css_ruleset **out_rulesets, size_t *out_ruleset_count, tbox_css_font_face_rule **out_faces, size_t *out_face_count) {
    tbox_vector rulesets;
    tbox_vector_init(&rulesets, parser->arena, sizeof(tbox_css_ruleset), 0);
    tbox_vector faces;
    tbox_vector_init(&faces, parser->arena, sizeof(tbox_css_font_face_rule), 0);
    tbox_vector layers;
    tbox_vector_init(&layers, parser->arena, sizeof(tbox_css_layer_node), 0);
    parser->layers = &layers;
    tbox_vector layer_events;
    tbox_vector_init(&layer_events, parser->arena, sizeof(tbox_css_layer_event), 0);
    parser->layer_events = &layer_events;
    tbox_vector keyframes;
    tbox_vector_init(&keyframes, parser->arena, sizeof(tbox_css_keyframes_rule), 0);
    parser->keyframes = &keyframes;
    tbox_vector palettes;
    tbox_vector_init(&palettes, parser->arena, sizeof(tbox_css_font_palette_rule), 0);
    parser->palettes = &palettes;
    tbox_css_parser_parse_rules(parser, &rulesets, &faces, NULL, false, 0, false, false);
    parser->keyframes           = NULL;
    parser->palettes = NULL;
    parser->palettes_out = palettes.length > 0 ? palettes.data : NULL;
    parser->palettes_out_count = palettes.length;
    parser->keyframes_out       = keyframes.length > 0 ? keyframes.data : NULL;
    parser->keyframes_out_count = keyframes.length;
    size_t layer_count = tbox_vector_length(&layers);
    if (layer_count > 0) {
        unsigned *ranks = tbox_arena_alloc_zero(parser->arena, (layer_count + 1) * sizeof(unsigned));
        unsigned counter = 0;
        if (ranks != NULL)
            tbox_css_parser_rank_layers(&layers, 0, ranks, &counter);
        for (size_t i = 0; i < layer_count; i++) {
            tbox_css_layer_node *node = tbox_vector_at(&layers, i);
            node->rank = ranks != NULL ? ranks[i + 1] : 0;
        }
        for (size_t i = 0; i < tbox_vector_length(&rulesets); i++) {
            tbox_css_ruleset *ruleset = tbox_vector_at(&rulesets, i);
            ruleset->layer            = ruleset->layer != 0 && ranks != NULL ? ranks[ruleset->layer] : 0;
        }
    }
    parser->layers = NULL;
    parser->layers_out = layers.data;
    parser->layers_out_count = layers.length;
    parser->layer_events = NULL;
    parser->layer_events_out = layer_events.data;
    parser->layer_events_out_count = layer_events.length;

    *out_rulesets      = rulesets.data;
    *out_ruleset_count = rulesets.length;
    *out_faces = faces.data;
    *out_face_count = faces.length;
}

/* selector_group with no trailing declaration block; see the header comment
 * for the hard-fail-on-error rationale. */
bool tbox_css_parser_parse_standalone_selector_group(const char *input, size_t length, tbox_arena *arena, tbox_css_selector **out_selectors, size_t *out_count, size_t *out_error_offset) {
    tbox_css_parser parser;
    tbox_css_parser_init(&parser, input, length, arena);
    tbox_css_parser_skip_s(&parser);

    tbox_vector selectors;
    tbox_vector_init(&selectors, arena, sizeof(tbox_css_selector), 0);

    if (!tbox_css_parser_parse_selector_group(&parser, &selectors)) {
        if (out_error_offset != NULL) {
            *out_error_offset = parser.current.offset;
        }
        return false;
    }

    tbox_css_parser_skip_s(&parser);
    if (parser.current.type != TBOX_CSS_TOKEN_EOF) {
        if (out_error_offset != NULL) {
            *out_error_offset = parser.current.offset;
        }
        return false;
    }

    *out_selectors = selectors.data;
    *out_count     = selectors.length;
    return true;
}
