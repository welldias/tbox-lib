#ifndef TBOX_CSS_NESTING_H
#define TBOX_CSS_NESTING_H

#include <tbox/css_parser.h>
#include "base/tbox_arena.h"

struct tbox_css_nesting {
    tbox_css_selector *selectors;
    size_t count;
    unsigned specificity[3];
    bool names_scope;
};

tbox_css_nesting *tbox_css_nesting_create(tbox_arena *arena, tbox_css_selector *selectors, size_t count);
void tbox_css_selector_specificity_components(const tbox_css_selector *selector, unsigned out[3]);
bool tbox_css_selector_names_scope(const tbox_css_selector *selector);

#endif
