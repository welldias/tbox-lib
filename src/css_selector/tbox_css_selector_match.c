#include "tbox_css_selector_match.h"

#include <stdint.h>
#include <string.h>

#include "base/tbox_string.h"
#include "css_parser/tbox_css_parser.h"
#include "css_parser/tbox_css_nesting.h"
#include "html_parser/tbox_html_node.h"

/* Current hover target for the "hover" PSEUDO, set by
 * tbox_css_selector_set_hover_context. The one global/static mutable state
 * this file introduces (see <tbox/css_selector.h> and docs/dev/historico.md's
 * "`:hover` -- pseudo-classe dinâmica de verdade"): a single, non-partitioned
 * mouse pointer justifies "what's hovered now" being process-global rather
 * than threaded through every selector-matching signature. */
static const tbox_html_node *tbox_css_selector_hovered_node = NULL;
static const tbox_html_node *tbox_css_selector_focused_node = NULL;
static const tbox_html_node *tbox_css_selector_active_node = NULL;

void tbox_css_selector_set_hover_context(const tbox_html_node *hovered) {
    tbox_css_selector_hovered_node = hovered;
}

void tbox_css_selector_set_focus_context(const tbox_html_node *focused) {
    tbox_css_selector_focused_node = focused;
}

void tbox_css_selector_set_active_context(const tbox_html_node *active) {
    tbox_css_selector_active_node = active;
}

static const tbox_html_attribute *tbox_css_selector_find_attribute(const tbox_html_node *node, tbox_string_view name) {
    if (node->type != TBOX_HTML_NODE_ELEMENT) {
        return NULL;
    }
    for (size_t i = 0; i < node->element.attribute_count; i++) {
        const tbox_html_attribute *attribute = &node->element.attributes[i];
        if (tbox_string_view_equal_ascii_ci(attribute->name, name)) {
            return attribute;
        }
    }
    return NULL;
}

static const tbox_html_node *tbox_css_selector_prev_element_sibling(const tbox_html_node *node) {
    for (const tbox_html_node *sibling = node->prev_sibling; sibling != NULL; sibling = sibling->prev_sibling) {
        if (sibling->type == TBOX_HTML_NODE_ELEMENT) {
            return sibling;
        }
    }
    return NULL;
}

static const tbox_html_node *tbox_css_selector_next_element_sibling(const tbox_html_node *node) {
    for (const tbox_html_node *sibling = node->next_sibling; sibling != NULL; sibling = sibling->next_sibling) {
        if (sibling->type == TBOX_HTML_NODE_ELEMENT) {
            return sibling;
        }
    }
    return NULL;
}

static bool tbox_css_selector_has_same_type_sibling(const tbox_html_node *node, bool previous) {
    for (const tbox_html_node *sibling = previous ? node->prev_sibling : node->next_sibling;
         sibling != NULL;
         sibling = previous ? sibling->prev_sibling : sibling->next_sibling) {
        if (sibling->type == TBOX_HTML_NODE_ELEMENT &&
            tbox_string_view_equal_ascii_ci(sibling->element.tag_name, node->element.tag_name))
            return true;
    }
    return false;
}

typedef struct tbox_css_nesting_match {
    const tbox_css_nesting *nesting;
    const tbox_html_node *node;
    bool matched, contextual;
    struct tbox_css_nesting_match *next;
} tbox_css_nesting_match;

typedef struct tbox_css_match_state {
    bool initialized;
    tbox_arena arena;
    tbox_css_nesting_match **buckets;
} tbox_css_match_state;

static bool tbox_css_selector_match_impl(const tbox_css_selector *selector, const tbox_html_node *node,
    const tbox_html_node *root, bool *contextual, tbox_css_match_state *state);

static bool tbox_css_selector_matches_nesting(const tbox_css_nesting *nesting, const tbox_html_node *node,
    const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    if (nesting == NULL) return root != NULL ? node == root :
        node->parent != NULL && node->parent->type == TBOX_HTML_NODE_DOCUMENT;
    if (!state->initialized) {
        state->initialized = true;
        state->arena = tbox_arena_create(0);
        state->buckets = tbox_arena_alloc_zero(&state->arena, 128 * sizeof(*state->buckets));
    }
    size_t slot = (((uintptr_t)nesting >> 4) ^ ((uintptr_t)node >> 4)) & 127;
    for (const tbox_css_nesting_match *at = state->buckets != NULL ? state->buckets[slot] : NULL; at != NULL; at = at->next)
        if (at->nesting == nesting && at->node == node) {
            if (contextual != NULL && at->contextual) *contextual = true;
            return at->matched;
        }
    bool reads_context = false, matched = false;
    for (size_t i = 0; i < nesting->count && !matched; i++)
        matched = tbox_css_selector_match_impl(&nesting->selectors[i], node, root, &reads_context, state);
    if (contextual != NULL && reads_context) *contextual = true;
    if (state->buckets != NULL) {
        tbox_css_nesting_match *entry = tbox_arena_alloc(&state->arena, sizeof(*entry));
        if (entry != NULL) {
            *entry = (tbox_css_nesting_match){nesting, node, matched, reads_context, state->buckets[slot]};
            state->buckets[slot] = entry;
        }
    }
    return matched;
}

static bool tbox_css_selector_argument_matches(const tbox_css_simple_selector *item, const tbox_html_node *node,
    const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    for (size_t i = 0; i < item->argument_selector_count; i++)
        if (tbox_css_selector_match_impl(&item->argument_selectors[i], node, root, contextual, state)) return true;
    return false;
}

static bool tbox_css_selector_matches_nth(const tbox_html_node *node, const tbox_css_simple_selector *item, bool of_type, bool from_end,
    const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
    int64_t a, b;
    if (!tbox_css_parse_anb(item->pseudo_argument, &a, &b)) return false;
    if (item->argument_selector_count > 0 && !tbox_css_selector_argument_matches(item, node, root, contextual, state)) return false;
    int64_t index = 1;
    for (const tbox_html_node *sibling = from_end ? node->next_sibling : node->prev_sibling;
         sibling != NULL;
         sibling = from_end ? sibling->next_sibling : sibling->prev_sibling) {
        if (sibling->type == TBOX_HTML_NODE_ELEMENT &&
            (!of_type || tbox_string_view_equal_ascii_ci(sibling->element.tag_name, node->element.tag_name)) &&
            (item->argument_selector_count == 0 || tbox_css_selector_argument_matches(item, sibling, root, contextual, state)))
            index++;
    }
    if (a == 0) return index == b;
    int64_t difference = index - b;
    return difference % a == 0 && difference / a >= 0;
}

/* True if `token` appears as one whole whitespace-separated item of `list`
 * (used for CLASS and the '~=' attribute operator). Comparison is byte-exact
 * (case-sensitive), per CSS2.1. */
static bool tbox_css_selector_value_equal(tbox_string_view a, tbox_string_view b, bool insensitive) {
    return insensitive ? tbox_string_view_equal_ascii_ci(a, b) : tbox_string_view_equal(a, b);
}

static bool tbox_css_selector_prefix_equal(tbox_string_view value, tbox_string_view prefix, bool insensitive) {
    return value.size >= prefix.size && tbox_css_selector_value_equal(tbox_string_view_make(value.data, prefix.size), prefix, insensitive);
}

static bool tbox_css_selector_token_list_contains_case(tbox_string_view list, tbox_string_view token, bool insensitive) {
    size_t i = 0;
    while (i < list.size) {
        while (i < list.size && tbox_ascii_is_space(list.data[i])) {
            i++;
        }
        size_t start = i;
        while (i < list.size && !tbox_ascii_is_space(list.data[i])) {
            i++;
        }
        if (i > start) {
            tbox_string_view item = tbox_string_view_make(list.data + start, i - start);
            if (tbox_css_selector_value_equal(item, token, insensitive)) {
                return true;
            }
        }
    }
    return false;
}

/* '|=' : value equals `prefix`, or value equals prefix followed by '-'. */
static bool tbox_css_selector_dash_match(tbox_string_view value, tbox_string_view prefix, bool insensitive) {
    if (tbox_css_selector_value_equal(value, prefix, insensitive)) {
        return true;
    }
    return value.size > prefix.size && tbox_css_selector_prefix_equal(value, prefix, insensitive) && value.data[prefix.size] == '-';
}

static bool tbox_css_selector_accepts_required(const tbox_html_node *node) {
    if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
    tbox_string_view tag = node->element.tag_name;
    if (tbox_string_view_equal_cstr(tag, "select") || tbox_string_view_equal_cstr(tag, "textarea")) return true;
    if (!tbox_string_view_equal_cstr(tag, "input")) return false;
    const tbox_html_attribute *type = tbox_css_selector_find_attribute(node, tbox_string_view_make("type", 4));
    if (type == NULL) return true;
    const char *excluded[] = { "hidden", "button", "submit", "reset", "image", "range", "color" };
    for (size_t i = 0; i < sizeof(excluded) / sizeof(excluded[0]); i++) {
        if (tbox_string_view_equal_ascii_ci(type->value, tbox_string_view_from_cstr(excluded[i]))) return false;
    }
    return true;
}

static bool tbox_css_selector_matches_lang(const tbox_html_node *node, tbox_string_view requested) {
    if (node->type != TBOX_HTML_NODE_ELEMENT || requested.size == 0) return false;
    for (const tbox_html_node *ancestor = node; ancestor != NULL; ancestor = ancestor->parent) {
        if (ancestor->type != TBOX_HTML_NODE_ELEMENT) continue;
        const tbox_html_attribute *lang = tbox_css_selector_find_attribute(ancestor, tbox_string_view_make("lang", 4));
        if (lang == NULL) continue;
        if (tbox_string_view_equal_ascii_ci(lang->value, requested)) return true;
        return lang->value.size > requested.size && lang->value.data[requested.size] == '-' &&
               tbox_string_view_equal_ascii_ci(tbox_string_view_make(lang->value.data, requested.size), requested);
    }
    return false;
}

/* Whether matching the pseudo-class `name` below reads more than the
 * element's and its ancestors' tags and attributes (see
 * tbox_css_selector_matches_traced): its position, its children, runtime
 * state. A pseudo-class added below that reads any of those belongs here;
 * the others (:not, :scope, :lang, :required, :link...) and those that
 * never match don't. */
static bool tbox_css_selector_pseudo_reads_context(tbox_string_view name) {
    static const char *const names[] = { "first-child", "last-child", "only-child", "root", "first-of-type", "last-of-type", "only-of-type", "nth-child", "nth-of-type",
                                         "nth-last-child", "nth-last-of-type", "empty", "disabled", "enabled", "hover", "active", "focus", "focus-visible", "focus-within", "checked" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (tbox_string_view_equal_ascii_ci(name, tbox_string_view_from_cstr(names[i])))
            return true;
    return false;
}

static bool tbox_css_selector_matches_suffix(const tbox_css_simple_selector *items, size_t count,
    const tbox_html_node *node, const tbox_html_node *root, bool relative, const tbox_html_node *anchor, bool *contextual, tbox_css_match_state *state);

static bool tbox_css_selector_matches_has(const tbox_css_simple_selector *item, const tbox_html_node *node,
    const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    if (contextual != NULL) *contextual = true;
    for (size_t i = 0; i < item->argument_selector_count; i++) {
        const tbox_css_selector *selector = &item->argument_selectors[i];
        if (selector->simple_selector_count == 0) continue;
        tbox_css_combinator leading = selector->simple_selectors[0].combinator_before;
        bool siblings = leading == TBOX_CSS_COMBINATOR_ADJACENT_SIBLING || leading == TBOX_CSS_COMBINATOR_GENERAL_SIBLING;
        const tbox_html_node *boundary = siblings ? node->parent : node;
        const tbox_html_node *candidate = siblings ? node->next_sibling : node->first_child;
        while (candidate != NULL && candidate != boundary) {
            if (candidate->type == TBOX_HTML_NODE_ELEMENT && tbox_css_selector_matches_suffix(selector->simple_selectors,
                selector->simple_selector_count, candidate, root, false, node, contextual, state)) return true;
            if (candidate->first_child != NULL) { candidate = candidate->first_child; continue; }
            while (candidate != boundary && candidate->next_sibling == NULL) candidate = candidate->parent;
            candidate = candidate == boundary ? NULL : candidate->next_sibling;
        }
    }
    return false;
}

static bool tbox_css_selector_matches_simple_selector(const tbox_css_simple_selector *item, const tbox_html_node *node, const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    if (contextual != NULL && item->kind == TBOX_CSS_SIMPLE_SELECTOR_PSEUDO && tbox_css_selector_pseudo_reads_context(item->name))
        *contextual = true;
    switch (item->kind) {
    case TBOX_CSS_SIMPLE_SELECTOR_TYPE:
        return node->type == TBOX_HTML_NODE_ELEMENT && tbox_string_view_equal_ascii_ci(node->element.tag_name, item->name);

    case TBOX_CSS_SIMPLE_SELECTOR_UNIVERSAL:
        return node->type == TBOX_HTML_NODE_ELEMENT;

    case TBOX_CSS_SIMPLE_SELECTOR_ID: {
        const tbox_html_attribute *id = tbox_css_selector_find_attribute(node, tbox_string_view_make("id", 2));
        bool quirks = tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS;
        return id != NULL && tbox_css_selector_value_equal(id->value, item->name, quirks);
    }

    case TBOX_CSS_SIMPLE_SELECTOR_CLASS: {
        const tbox_html_attribute *class_attr = tbox_css_selector_find_attribute(node, tbox_string_view_make("class", 5));
        bool quirks = tbox_html_document_compat_mode(node->owner_document) == TBOX_HTML_QUIRKS;
        return class_attr != NULL && tbox_css_selector_token_list_contains_case(class_attr->value, item->name, quirks);
    }

    case TBOX_CSS_SIMPLE_SELECTOR_ATTRIBUTE: {
        const tbox_html_attribute *attribute = tbox_css_selector_find_attribute(node, item->name);
        if (attribute == NULL) {
            return false;
        }
        switch (item->attribute_operator) {
        case TBOX_CSS_ATTR_EXISTS:
            return true;
        case TBOX_CSS_ATTR_EQUALS:
            if (tbox_string_view_equal_cstr(node->element.tag_name, "input") &&
                tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_make("type", 4)) && !item->attribute_case_sensitive)
                return tbox_string_view_equal_ascii_ci(attribute->value, item->attribute_value);
            return tbox_css_selector_value_equal(attribute->value, item->attribute_value, item->attribute_case_insensitive);
        case TBOX_CSS_ATTR_INCLUDES:
            return tbox_css_selector_token_list_contains_case(attribute->value, item->attribute_value, item->attribute_case_insensitive);
        case TBOX_CSS_ATTR_DASHMATCH:
            return tbox_css_selector_dash_match(attribute->value, item->attribute_value, item->attribute_case_insensitive);
        case TBOX_CSS_ATTR_PREFIX:
            return item->attribute_value.size > 0 && tbox_css_selector_prefix_equal(attribute->value, item->attribute_value, item->attribute_case_insensitive);
        case TBOX_CSS_ATTR_SUFFIX:
            return item->attribute_value.size > 0 && attribute->value.size >= item->attribute_value.size &&
                   tbox_css_selector_value_equal(tbox_string_view_make(attribute->value.data + attribute->value.size - item->attribute_value.size, item->attribute_value.size), item->attribute_value, item->attribute_case_insensitive);
        case TBOX_CSS_ATTR_SUBSTRING:
            if (item->attribute_value.size == 0 || item->attribute_value.size > attribute->value.size) return false;
            for (size_t i = 0; i <= attribute->value.size - item->attribute_value.size; i++)
                if (tbox_css_selector_value_equal(tbox_string_view_make(attribute->value.data + i, item->attribute_value.size), item->attribute_value, item->attribute_case_insensitive)) return true;
            return false;
        }
        return false;
    }

    case TBOX_CSS_SIMPLE_SELECTOR_PSEUDO:
        if (tbox_string_view_equal_cstr(item->name, "&"))
            return tbox_css_selector_matches_nesting(item->nesting, node, root, contextual, state);
        if (item->functional && tbox_string_view_equal_cstr(item->name, "has"))
            return tbox_css_selector_matches_has(item, node, root, contextual, state);
        if (item->functional && (tbox_string_view_equal_cstr(item->name, "is") ||
            tbox_string_view_equal_cstr(item->name, "where") || tbox_string_view_equal_cstr(item->name, "not"))) {
            bool matched = false;
            for (size_t i = 0; i < item->argument_selector_count && !matched; i++)
                matched = tbox_css_selector_match_impl(&item->argument_selectors[i], node, root, contextual, state);
            return tbox_string_view_equal_cstr(item->name, "not") ? !matched : matched;
        }
        /* Structural selectors and the context's current hover/focus nodes
         * are supported here. Other pseudo-classes never match. */
        if (tbox_string_view_equal_cstr(item->name, "scope")) return root != NULL ? node == root :
            node->type == TBOX_HTML_NODE_ELEMENT && node->parent != NULL && node->parent->type == TBOX_HTML_NODE_DOCUMENT;
        if (tbox_string_view_equal_cstr(item->name, "not")) {
            return item->negated_selector != NULL && node->type == TBOX_HTML_NODE_ELEMENT &&
                   !tbox_css_selector_matches_simple_selector(item->negated_selector, node, root, contextual, state);
        }
        if (tbox_string_view_equal_cstr(item->name, "lang"))
            return tbox_css_selector_matches_lang(node, item->pseudo_argument);
        if (tbox_string_view_equal_cstr(item->name, "first-child")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && tbox_css_selector_prev_element_sibling(node) == NULL;
        }
        if (tbox_string_view_equal_cstr(item->name, "last-child")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && tbox_css_selector_next_element_sibling(node) == NULL;
        }
        if (tbox_string_view_equal_cstr(item->name, "only-child")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && tbox_css_selector_prev_element_sibling(node) == NULL && tbox_css_selector_next_element_sibling(node) == NULL;
        }
        if (tbox_string_view_equal_cstr(item->name, "root")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && node->parent != NULL &&
                   node->parent->type == TBOX_HTML_NODE_DOCUMENT &&
                   tbox_css_selector_prev_element_sibling(node) == NULL && tbox_css_selector_next_element_sibling(node) == NULL;
        }
        if (tbox_string_view_equal_cstr(item->name, "first-of-type")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && !tbox_css_selector_has_same_type_sibling(node, true);
        }
        if (tbox_string_view_equal_cstr(item->name, "last-of-type")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && !tbox_css_selector_has_same_type_sibling(node, false);
        }
        if (tbox_string_view_equal_cstr(item->name, "only-of-type")) {
            return node->type == TBOX_HTML_NODE_ELEMENT && !tbox_css_selector_has_same_type_sibling(node, true) &&
                   !tbox_css_selector_has_same_type_sibling(node, false);
        }
        if (tbox_string_view_equal_cstr(item->name, "nth-child"))
            return tbox_css_selector_matches_nth(node, item, false, false, root, contextual, state);
        if (tbox_string_view_equal_cstr(item->name, "nth-of-type"))
            return tbox_css_selector_matches_nth(node, item, true, false, root, contextual, state);
        if (tbox_string_view_equal_cstr(item->name, "nth-last-child"))
            return tbox_css_selector_matches_nth(node, item, false, true, root, contextual, state);
        if (tbox_string_view_equal_cstr(item->name, "nth-last-of-type"))
            return tbox_css_selector_matches_nth(node, item, true, true, root, contextual, state);
        if (tbox_string_view_equal_cstr(item->name, "empty")) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling)
                if (child->type == TBOX_HTML_NODE_ELEMENT || child->type == TBOX_HTML_NODE_TEXT) return false;
            return true;
        }
        if (tbox_string_view_equal_cstr(item->name, "disabled") || tbox_string_view_equal_cstr(item->name, "enabled")) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            tbox_string_view tag = node->element.tag_name;
            bool control = tbox_string_view_equal_cstr(tag, "button") || tbox_string_view_equal_cstr(tag, "input") ||
                           tbox_string_view_equal_cstr(tag, "select") || tbox_string_view_equal_cstr(tag, "textarea") ||
                           tbox_string_view_equal_cstr(tag, "option") || tbox_string_view_equal_cstr(tag, "optgroup") ||
                           tbox_string_view_equal_cstr(tag, "fieldset");
            if (!control) return false;
            bool disabled = tbox_html_node_disabled(node);
            return tbox_string_view_equal_cstr(item->name, "disabled") ? disabled : !disabled;
        }
        if (tbox_string_view_equal_cstr(item->name, "required") || tbox_string_view_equal_cstr(item->name, "optional")) {
            if (!tbox_css_selector_accepts_required(node)) return false;
            bool required = tbox_css_selector_find_attribute(node, tbox_string_view_make("required", 8)) != NULL;
            return tbox_string_view_equal_cstr(item->name, "required") ? required : !required;
        }
        if (tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_make("hover", 5))) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            for (const tbox_html_node *ancestor = tbox_css_selector_hovered_node; ancestor != NULL; ancestor = ancestor->parent)
                if (ancestor == node) return true;
            return false;
        }
        if (tbox_string_view_equal_cstr(item->name, "active")) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            for (const tbox_html_node *ancestor = tbox_css_selector_active_node; ancestor != NULL; ancestor = ancestor->parent)
                if (ancestor == node) return true;
            return false;
        }
        if (tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_make("focus", 5))) {
            return node == tbox_css_selector_focused_node;
        }
        if (tbox_string_view_equal_cstr(item->name, "focus-visible")) {
            return node == tbox_css_selector_focused_node &&
                   node->type == TBOX_HTML_NODE_ELEMENT && node->element.focus_visible;
        }
        if (tbox_string_view_equal_cstr(item->name, "focus-within")) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            for (const tbox_html_node *ancestor = tbox_css_selector_focused_node; ancestor != NULL; ancestor = ancestor->parent)
                if (ancestor == node) return true;
            return false;
        }
        if (tbox_string_view_equal_cstr(item->name, "link") || tbox_string_view_equal_cstr(item->name, "any-link")) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            tbox_string_view tag = node->element.tag_name;
            return (tbox_string_view_equal_cstr(tag, "a") || tbox_string_view_equal_cstr(tag, "area") ||
                    tbox_string_view_equal_cstr(tag, "link")) &&
                   tbox_css_selector_find_attribute(node, tbox_string_view_make("href", 4)) != NULL;
        }
        if (tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_make("checked", 7))) {
            if (node->type != TBOX_HTML_NODE_ELEMENT) return false;
            /* An option is checked when chosen in its select now, not by
             * its `selected` attribute (see tbox_html_node.selectedness). */
            if (tbox_string_view_equal_cstr(node->element.tag_name, "option"))
                return node->element.selectedness;
            if (!tbox_string_view_equal_cstr(node->element.tag_name, "input")) return false;
            const tbox_html_attribute *type = tbox_css_selector_find_attribute(node, tbox_string_view_make("type", 4));
            return type != NULL &&
                   (tbox_string_view_equal_ascii_ci(type->value, tbox_string_view_make("checkbox", 8)) ||
                    tbox_string_view_equal_ascii_ci(type->value, tbox_string_view_make("radio", 5))) &&
                   tbox_css_selector_find_attribute(node, tbox_string_view_make("checked", 7)) != NULL;
        }
        return false;
    }

    return false;
}

static bool tbox_css_selector_matches_compound(const tbox_css_simple_selector *items, size_t start, size_t end, const tbox_html_node *node, const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    for (size_t i = start; i < end; i++) {
        if (!tbox_css_selector_matches_simple_selector(&items[i], node, root, contextual, state)) {
            return false;
        }
    }
    return true;
}

/* Tests whether `node` satisfies items[0..count) as a selector suffix: the
 * rightmost compound (items[compound_start..count)) must match `node`
 * itself; if a compound precedes it, its connecting combinator says where to
 * look for a node satisfying items[0..compound_start) -- CHILD only checks
 * node->parent, ADJACENT_SIBLING only the immediately preceding element
 * sibling, GENERAL_SIBLING every preceding element sibling, and DESCENDANT
 * backtracks over every ancestor in turn (matching
 * one ancestor to the previous compound does not guarantee the rest of the
 * chain resolves from there, so this must keep trying ancestors rather than
 * stopping at the first one that matches). */
static bool tbox_css_selector_matches_suffix(const tbox_css_simple_selector *items, size_t count, const tbox_html_node *node, const tbox_html_node *root, bool relative, const tbox_html_node *anchor, bool *contextual, tbox_css_match_state *state) {
    if (relative && node == root) return false;
    if (count == 0) {
        return true;
    }
    if (node == NULL || node->type != TBOX_HTML_NODE_ELEMENT) {
        return false;
    }

    size_t compound_start = count - 1;
    while (compound_start > 0 && items[compound_start].combinator_before == TBOX_CSS_COMBINATOR_NONE) {
        compound_start--;
    }

    if (!tbox_css_selector_matches_compound(items, compound_start, count, node, root, contextual, state)) {
        return false;
    }
    if (compound_start == 0) {
        if (anchor == NULL) return true;
        switch (items[0].combinator_before) {
        case TBOX_CSS_COMBINATOR_CHILD: return node->parent == anchor;
        case TBOX_CSS_COMBINATOR_ADJACENT_SIBLING: return tbox_css_selector_prev_element_sibling(node) == anchor;
        case TBOX_CSS_COMBINATOR_GENERAL_SIBLING:
            for (const tbox_html_node *at = node->prev_sibling; at != NULL; at = at->prev_sibling)
                if (at == anchor) return true;
            return false;
        case TBOX_CSS_COMBINATOR_DESCENDANT:
            for (const tbox_html_node *at = node->parent; at != NULL; at = at->parent)
                if (at == anchor) return true;
            return false;
        case TBOX_CSS_COMBINATOR_NONE: return false;
        }
    }

    /* A sibling combinator reads the element's position among its
     * siblings, which its tag and attributes don't tell. */
    if (contextual != NULL && (items[compound_start].combinator_before == TBOX_CSS_COMBINATOR_ADJACENT_SIBLING || items[compound_start].combinator_before == TBOX_CSS_COMBINATOR_GENERAL_SIBLING))
        *contextual = true;
    switch (items[compound_start].combinator_before) {
    case TBOX_CSS_COMBINATOR_CHILD:
        return tbox_css_selector_matches_suffix(items, compound_start, node->parent, root, relative, anchor, contextual, state);

    case TBOX_CSS_COMBINATOR_ADJACENT_SIBLING:
        return tbox_css_selector_matches_suffix(items, compound_start, tbox_css_selector_prev_element_sibling(node), root, relative, anchor, contextual, state);

    case TBOX_CSS_COMBINATOR_GENERAL_SIBLING:
        for (const tbox_html_node *sibling = tbox_css_selector_prev_element_sibling(node); sibling != NULL;
             sibling = tbox_css_selector_prev_element_sibling(sibling)) {
            if (tbox_css_selector_matches_suffix(items, compound_start, sibling, root, relative, anchor, contextual, state)) return true;
        }
        return false;

    case TBOX_CSS_COMBINATOR_DESCENDANT:
        for (const tbox_html_node *ancestor = node->parent; ancestor != NULL; ancestor = ancestor->parent) {
            if (tbox_css_selector_matches_suffix(items, compound_start, ancestor, root, relative, anchor, contextual, state)) {
                return true;
            }
            if (relative && ancestor == root) break;
        }
        return false;

    case TBOX_CSS_COMBINATOR_NONE:
        break; /* unreachable: compound_start > 0 implies a combinator ended the scan above */
    }
    return false;
}

bool tbox_css_selector_matches(const tbox_css_selector *selector, const tbox_html_node *node) {
    if (selector == NULL || node == NULL) {
        return false;
    }
    return tbox_css_selector_matches_scoped(selector, node, NULL);
}

bool tbox_css_selector_matches_scoped(const tbox_css_selector *selector, const tbox_html_node *node, const tbox_html_node *root) {
    return tbox_css_selector_matches_traced(selector, node, root, NULL);
}

static bool tbox_css_selector_match_impl(const tbox_css_selector *selector, const tbox_html_node *node,
    const tbox_html_node *root, bool *contextual, tbox_css_match_state *state) {
    if (selector == NULL || node == NULL) return false;
    bool relative = root != NULL && !tbox_css_selector_names_scope(selector);
    return tbox_css_selector_matches_suffix(selector->simple_selectors, selector->simple_selector_count, node, root, relative, NULL, contextual, state);
}

bool tbox_css_selector_matches_traced(const tbox_css_selector *selector, const tbox_html_node *node, const tbox_html_node *root, bool *contextual) {
    tbox_css_match_state state = {0};
    bool matched = tbox_css_selector_match_impl(selector, node, root, contextual, &state);
    if (state.initialized) tbox_arena_destroy(&state.arena);
    return matched;
}

static bool tbox_css_selector_scope_bound_matches(const tbox_css_selector *selectors, size_t count,
    const tbox_html_node *node, const tbox_html_node *root, bool *contextual) {
    for (size_t i = 0; i < count; i++)
        if (tbox_css_selector_matches_traced(&selectors[i], node, root, contextual)) return true;
    return false;
}

static bool tbox_css_selector_scope_instance(const tbox_css_scope *scope, const tbox_html_node *node,
    const tbox_html_node *root, unsigned depth, bool *contextual) {
    if (depth > 64 || root->type != TBOX_HTML_NODE_ELEMENT) return false;
    bool start = false;
    if (scope->parent != NULL) {
        for (const tbox_html_node *outer = root; outer != NULL; outer = outer->parent) {
            if (!tbox_css_selector_scope_instance(scope->parent, node, outer, depth + 1, contextual)) continue;
            if (scope->start_count > 0 ? tbox_css_selector_scope_bound_matches(scope->start, scope->start_count, root, outer, contextual) : root == outer) {
                start = true;
                break;
            }
        }
    } else if (scope->start_count > 0) start = tbox_css_selector_scope_bound_matches(scope->start, scope->start_count, root, NULL, contextual);
    else if (scope->implicit_root != NULL) {
        /* One node's identity, not its tag and attributes. */
        if (contextual != NULL) *contextual = true;
        start = root == scope->implicit_root;
    }
    else start = root->parent != NULL && root->parent->type == TBOX_HTML_NODE_DOCUMENT;
    if (!start) return false;
    for (const tbox_html_node *n = node; n != NULL && n != root; n = n->parent) {
        if (tbox_css_selector_scope_bound_matches(scope->limit, scope->limit_count, n, root, contextual)) return false;
    }
    return true;
}

/* Enumerate root instances, including overlapping scopes. Parent scopes
 * must enclose both this root and the subject; limits are exclusive. */
bool tbox_css_selector_scope_matches(const tbox_css_scope *scope, const tbox_html_node *node,
    const tbox_css_selector *selector, size_t *hops, bool *contextual) {
    if (scope == NULL) return node != NULL && tbox_css_selector_matches_traced(selector, node, NULL, contextual);
    size_t distance = 1;
    for (const tbox_html_node *root = node; root != NULL; root = root->parent, distance++) {
        if (!tbox_css_selector_scope_instance(scope, node, root, 0, contextual) || !tbox_css_selector_matches_traced(selector, node, root, contextual)) continue;
        *hops = distance;
        return true;
    }
    return false;
}

static void tbox_css_selector_collect_recursive(const tbox_html_node *node, const tbox_css_selector *selectors, size_t selector_count, const tbox_css_scope *scope, tbox_vector *out) {
    for (const tbox_html_node *child = node->first_child; child != NULL; child = child->next_sibling) {
        if (child->type == TBOX_HTML_NODE_ELEMENT) {
            for (size_t i = 0; i < selector_count; i++) {
                size_t hops;
                if (tbox_css_selector_scope_matches(scope, child, &selectors[i], &hops, NULL)) {
                    *(const tbox_html_node **)tbox_vector_push(out) = child;
                    break;
                }
            }
        }
        tbox_css_selector_collect_recursive(child, selectors, selector_count, scope, out);
    }
}

void tbox_css_selector_collect_matching_nodes(const tbox_html_node *root, const tbox_css_selector *selectors, size_t selector_count, const tbox_css_scope *scope, tbox_vector *out) {
    if (root == NULL) {
        return;
    }
    tbox_css_selector_collect_recursive(root, selectors, selector_count, scope, out);
}
