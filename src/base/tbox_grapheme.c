#include "tbox_grapheme.h"
#include "tbox_string.h"

enum {
    G_OTHER, G_CR, G_LF, G_CONTROL, G_EXTEND, G_ZWJ, G_RI,
    G_PREPEND, G_SPACING, G_L, G_V, G_T, G_LV, G_LVT
};
enum { I_EXTEND = 1, I_LINKER = 2, I_CONSONANT = 3 };

static const struct {
    uint32_t first, last;
    uint8_t properties;
} tbox_grapheme_ranges[] = {
#include "tbox_grapheme_tables.inc"
};

static uint8_t tbox_grapheme_properties(uint32_t cp) {
    if (cp < 0x80)
        return cp == '\r' ? G_CR : cp == '\n' ? G_LF : cp < 0x20 || cp == 0x7F ? G_CONTROL : G_OTHER;
    if (cp >= 0xAC00 && cp <= 0xD7A3)
        return (cp - 0xAC00) % 28 == 0 ? G_LV : G_LVT;
    size_t low = 0, high = sizeof(tbox_grapheme_ranges) / sizeof(tbox_grapheme_ranges[0]);
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (cp < tbox_grapheme_ranges[mid].first) high = mid;
        else if (cp > tbox_grapheme_ranges[mid].last) low = mid + 1;
        else return tbox_grapheme_ranges[mid].properties;
    }
    return 0;
}

static uint8_t tbox_grapheme_at(const char *data, size_t length, size_t at, size_t *next) {
    uint32_t cp;
    *next = tbox_utf8_decode(data, length, at, &cp);
    return tbox_grapheme_properties(cp);
}

/* -1 needs lookbehind; otherwise 0 joins and 1 breaks. GB3--GB9b. */
static int tbox_grapheme_pair(uint8_t a, uint8_t b) {
    a &= 15;
    b &= 15;
    if (a == G_CR && b == G_LF) return 0;
    if (a == G_CR || a == G_LF || a == G_CONTROL || b == G_CR || b == G_LF || b == G_CONTROL) return 1;
    if (a == G_L && (b == G_L || b == G_V || b == G_LV || b == G_LVT)) return 0;
    if ((a == G_LV || a == G_V) && (b == G_V || b == G_T)) return 0;
    if ((a == G_LVT || a == G_T) && b == G_T) return 0;
    if (b == G_EXTEND || b == G_ZWJ || b == G_SPACING || a == G_PREPEND) return 0;
    return -1;
}

size_t tbox_grapheme_next(const char *data, size_t length, size_t at) {
    if (data == NULL) return 0;
    if (at >= length) return length;
    uint8_t previous = tbox_grapheme_at(data, length, at, &at);
    bool ri_odd = (previous & 15) == G_RI;
    bool linker = ((previous >> 4) & 3) == I_LINKER;
    bool pictograph = (previous & 64) != 0, zwj_pictograph = false;
    while (at < length) {
        size_t next;
        uint8_t current = tbox_grapheme_at(data, length, at, &next);
        uint8_t gcb = current & 15, incb = (current >> 4) & 3;
        int pair = tbox_grapheme_pair(previous, current);
        bool joins = (incb == I_CONSONANT && linker) ||
            ((current & 64) != 0 && zwj_pictograph) ||
            (gcb == G_RI && (previous & 15) == G_RI && ri_odd);
        if (pair == 1 || (pair == -1 && !joins)) return at;
        zwj_pictograph = gcb == G_ZWJ && pictograph;
        pictograph = (current & 64) != 0 || (gcb == G_EXTEND && pictograph);
        linker = incb == I_LINKER || (incb == I_EXTEND && linker);
        ri_odd = gcb == G_RI && !ri_odd;
        previous = current;
        at = next;
    }
    return length;
}

bool tbox_grapheme_is_boundary(const char *data, size_t length, size_t at) {
    if (data == NULL || at == 0 || at >= length) return true;
    size_t before = tbox_utf8_previous(data, at), ignored;
    uint8_t previous = tbox_grapheme_at(data, length, before, &ignored);
    uint8_t current = tbox_grapheme_at(data, length, at, &ignored);
    int pair = tbox_grapheme_pair(previous, current);
    if (pair != -1) return pair == 1;
    /* GB9c in revision 49: Linker Extend* x Consonant. */
    if (((current >> 4) & 3) == I_CONSONANT) {
        size_t scan = at;
        while (scan > 0) {
            scan = tbox_utf8_previous(data, scan);
            uint8_t incb = (tbox_grapheme_at(data, length, scan, &ignored) >> 4) & 3;
            if (incb == I_LINKER) return false;
            if (incb != I_EXTEND) break;
        }
    }
    /* GB11: Extended_Pictographic Extend* ZWJ x Extended_Pictographic. */
    if ((current & 64) != 0 && (previous & 15) == G_ZWJ) {
        size_t scan = before;
        while (scan > 0) {
            scan = tbox_utf8_previous(data, scan);
            uint8_t properties = tbox_grapheme_at(data, length, scan, &ignored);
            if ((properties & 64) != 0) return false;
            if ((properties & 15) != G_EXTEND) break;
        }
    }
    if ((current & 15) == G_RI && (previous & 15) == G_RI) {
        size_t scan = at;
        bool odd = false;
        while (scan > 0) {
            scan = tbox_utf8_previous(data, scan);
            if ((tbox_grapheme_at(data, length, scan, &ignored) & 15) != G_RI) break;
            odd = !odd;
        }
        return !odd;
    }
    return true;
}

size_t tbox_grapheme_previous(const char *data, size_t length, size_t at) {
    if (data == NULL || at == 0) return 0;
    if (at > length) at = length;
    do {
        at = tbox_utf8_previous(data, at);
    } while (at > 0 && !tbox_grapheme_is_boundary(data, length, at));
    return at;
}

size_t tbox_grapheme_ceil(const char *data, size_t length, size_t at) {
    if (data == NULL) return 0;
    if (at > length) at = length;
    while (!tbox_grapheme_is_boundary(data, length, at))
        at = tbox_utf8_next(data, length, at);
    return at;
}

size_t tbox_grapheme_count(const char *data, size_t length) {
    if (data == NULL) return 0;
    size_t count = 0;
    for (size_t at = 0; at < length; at = tbox_grapheme_next(data, length, at)) count++;
    return count;
}
