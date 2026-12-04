#include "tbox_layout_internal.h"

tbox_layout_margin_strut tbox_layout_margin_make(double value) {
    return (tbox_layout_margin_strut){value > 0 ? value : 0, value < 0 ? value : 0};
}

tbox_layout_margin_strut tbox_layout_margin_join(tbox_layout_margin_strut a, tbox_layout_margin_strut b) {
    return (tbox_layout_margin_strut){a.positive > b.positive ? a.positive : b.positive,
        a.negative < b.negative ? a.negative : b.negative};
}

double tbox_layout_margin_value(tbox_layout_margin_strut value) {
    return value.positive + value.negative;
}
