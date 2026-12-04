#include "tbox_css_nesting.h"

#include <limits.h>
#include "base/tbox_string.h"

static void tbox_css_specificity_add(unsigned out[3], const unsigned extra[3]) {
    for (size_t i = 0; i < 3; i++) out[i] = extra[i] > UINT_MAX - out[i] ? UINT_MAX : out[i] + extra[i];
}

static void tbox_css_specificity_max(unsigned out[3], const unsigned other[3]) {
    for (size_t i = 0; i < 3; i++) {
        if (out[i] > other[i]) return;
        if (out[i] < other[i]) {
            for (size_t j = 0; j < 3; j++) out[j] = other[j];
            return;
        }
    }
}

void tbox_css_selector_specificity_components(const tbox_css_selector *selector, unsigned out[3]) {
    for (size_t i = 0; i < 3; i++) out[i] = 0;
    for (size_t i = 0; selector != NULL && i < selector->simple_selector_count; i++) {
        const tbox_css_simple_selector *item = &selector->simple_selectors[i];
        unsigned extra[3] = {0};
        switch (item->kind) {
        case TBOX_CSS_SIMPLE_SELECTOR_ID: extra[0] = 1; break;
        case TBOX_CSS_SIMPLE_SELECTOR_CLASS:
        case TBOX_CSS_SIMPLE_SELECTOR_ATTRIBUTE: extra[1] = 1; break;
        case TBOX_CSS_SIMPLE_SELECTOR_TYPE: extra[2] = 1; break;
        case TBOX_CSS_SIMPLE_SELECTOR_UNIVERSAL: break;
        case TBOX_CSS_SIMPLE_SELECTOR_PSEUDO:
            if (tbox_string_view_equal_cstr(item->name, "&")) {
                if (item->nesting != NULL) tbox_css_specificity_add(extra, item->nesting->specificity);
            } else if (tbox_string_view_equal_cstr(item->name, "where")) break;
            else if (item->functional && (tbox_string_view_equal_cstr(item->name, "is") ||
                tbox_string_view_equal_cstr(item->name, "not") || tbox_string_view_equal_cstr(item->name, "has") ||
                tbox_string_view_equal_cstr(item->name, "nth-child") || tbox_string_view_equal_cstr(item->name, "nth-last-child"))) {
                for (size_t j = 0; j < item->argument_selector_count; j++) {
                    unsigned nested[3];
                    tbox_css_selector_specificity_components(&item->argument_selectors[j], nested);
                    tbox_css_specificity_max(extra, nested);
                }
                if (tbox_string_view_equal_cstr(item->name, "nth-child") || tbox_string_view_equal_cstr(item->name, "nth-last-child")) {
                    const unsigned pseudo[3] = {0, 1, 0};
                    tbox_css_specificity_add(extra, pseudo);
                }
            } else if (tbox_string_view_equal_cstr(item->name, "not") && item->negated_selector != NULL) {
                tbox_css_selector legacy = { item->negated_selector, 1 };
                tbox_css_selector_specificity_components(&legacy, extra);
            } else if ((item->name.size > 2 && item->name.data[0] == ':' && item->name.data[1] == ':') ||
                       tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_from_cstr("before")) ||
                       tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_from_cstr("after")) ||
                       tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_from_cstr("first-line")) ||
                       tbox_string_view_equal_ascii_ci(item->name, tbox_string_view_from_cstr("first-letter"))) extra[2] = 1;
            else extra[1] = 1;
            break;
        }
        tbox_css_specificity_add(out, extra);
    }
}

bool tbox_css_selector_names_scope(const tbox_css_selector *selector) {
    for (size_t i = 0; i < selector->simple_selector_count; i++) {
        const tbox_css_simple_selector *item = &selector->simple_selectors[i];
        if (item->kind != TBOX_CSS_SIMPLE_SELECTOR_PSEUDO) continue;
        if (tbox_string_view_equal_cstr(item->name, "scope")) return true;
        if (tbox_string_view_equal_cstr(item->name, "&") && (item->nesting == NULL || item->nesting->names_scope)) return true;
        for (size_t j = 0; j < item->argument_selector_count; j++)
            if (tbox_css_selector_names_scope(&item->argument_selectors[j])) return true;
        if (item->negated_selector != NULL && item->argument_selector_count == 0) {
            tbox_css_selector legacy = { item->negated_selector, 1 };
            if (tbox_css_selector_names_scope(&legacy)) return true;
        }
    }
    return false;
}

tbox_css_nesting *tbox_css_nesting_create(tbox_arena *arena, tbox_css_selector *selectors, size_t count) {
    tbox_css_nesting *nesting = tbox_arena_alloc_zero(arena, sizeof(*nesting));
    if (nesting == NULL) return NULL;
    nesting->selectors = selectors;
    nesting->count = count;
    for (size_t i = 0; i < count; i++) {
        unsigned spec[3];
        tbox_css_selector_specificity_components(&selectors[i], spec);
        tbox_css_specificity_max(nesting->specificity, spec);
        nesting->names_scope |= tbox_css_selector_names_scope(&selectors[i]);
    }
    return nesting;
}
