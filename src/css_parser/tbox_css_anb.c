#include "tbox_css_parser.h"

#include <stdint.h>
#include "base/tbox_string.h"

static void tbox_css_anb_spaces(tbox_string_view text, size_t *at) {
    for (;;) {
        while (*at < text.size && tbox_ascii_is_space(text.data[*at])) (*at)++;
        if (*at + 1 >= text.size || text.data[*at] != '/' || text.data[*at + 1] != '*') return;
        *at += 2;
        while (*at + 1 < text.size && !(text.data[*at] == '*' && text.data[*at + 1] == '/')) (*at)++;
        *at = *at + 1 < text.size ? *at + 2 : text.size;
    }
}

static bool tbox_css_anb_digits(tbox_string_view text, size_t *at, int64_t *number) {
    size_t start = *at;
    *number = 0;
    while (*at < text.size && text.data[*at] >= '0' && text.data[*at] <= '9') {
        int digit = text.data[(*at)++] - '0';
        if (*number > (INT32_MAX - digit) / 10) return false;
        *number = *number * 10 + digit;
    }
    return *at > start;
}

bool tbox_css_parse_anb(tbox_string_view text, int64_t *a, int64_t *b) {
    if (text.size == 0) return false;
    size_t at = 0;
    tbox_css_anb_spaces(text, &at);
    size_t word = at;
    while (at < text.size && ((text.data[at] >= 'a' && text.data[at] <= 'z') ||
                             (text.data[at] >= 'A' && text.data[at] <= 'Z'))) at++;
    tbox_string_view keyword = tbox_string_view_make(text.data + word, at - word);
    if (tbox_string_view_equal_ascii_ci(keyword, tbox_string_view_from_cstr("odd")) ||
        tbox_string_view_equal_ascii_ci(keyword, tbox_string_view_from_cstr("even"))) {
        *a = 2;
        *b = keyword.size == 3 ? 1 : 0;
        tbox_css_anb_spaces(text, &at);
        return at == text.size;
    }
    at = word;
    int sign = 1;
    if (at < text.size && (text.data[at] == '+' || text.data[at] == '-')) sign = text.data[at++] == '-' ? -1 : 1;
    bool digits = at < text.size && text.data[at] >= '0' && text.data[at] <= '9';
    int64_t number = 1;
    if (digits && !tbox_css_anb_digits(text, &at, &number)) return false;
    if (at < text.size && (text.data[at] == 'n' || text.data[at] == 'N')) {
        at++;
        *a = sign * number;
        *b = 0;
        tbox_css_anb_spaces(text, &at);
        if (at == text.size) return true;
        if (text.data[at] != '+' && text.data[at] != '-') return false;
        sign = text.data[at++] == '-' ? -1 : 1;
        tbox_css_anb_spaces(text, &at);
        if (!tbox_css_anb_digits(text, &at, &number)) return false;
        *b = sign * number;
    } else {
        if (!digits) return false;
        *a = 0;
        *b = sign * number;
    }
    tbox_css_anb_spaces(text, &at);
    return at == text.size;
}
