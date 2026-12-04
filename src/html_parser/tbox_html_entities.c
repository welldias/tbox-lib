#include "tbox_html_entities.h"

#include <stdbool.h>
#include <stddef.h>

#include "base/tbox_string.h"

typedef struct tbox_html_entity {
    const char *name;
    int codepoint;
    int second;
} tbox_html_entity;

/* Sorted WHATWG names, including the legacy spellings without semicolons. */
static const tbox_html_entity tbox_html_entities[] = {
#include "tbox_html_entities.inc"
};

/* `start` points right after "&#". `out_end` includes the optional ';';
 * the returned codepoint already includes HTML replacement rules. */
static bool tbox_html_parse_numeric_reference(tbox_string_view text, size_t start, size_t *out_end, int *out_codepoint) {
    size_t i    = start;
    bool is_hex = false;
    if (i < text.size && (text.data[i] == 'x' || text.data[i] == 'X')) {
        is_hex = true;
        i++;
    }

    size_t digit_start  = i;
    unsigned long value = 0;
    bool overflowed     = false;
    while (i < text.size) {
        char c = text.data[i];
        int digit;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (is_hex && c >= 'a' && c <= 'f') {
            digit = 10 + (c - 'a');
        } else if (is_hex && c >= 'A' && c <= 'F') {
            digit = 10 + (c - 'A');
        } else {
            break;
        }

        if (value > 0x10FFFFul) {
            overflowed = true;
        } else {
            value = value * (unsigned long)(is_hex ? 16 : 10) + (unsigned long)digit;
        }
        i++;
    }

    if (i == digit_start) {
        return false; /* no digits */
    }
    *out_end = i < text.size && text.data[i] == ';' ? i + 1 : i;
    if (overflowed || value > 0x10FFFFul || value == 0 || (value >= 0xD800ul && value <= 0xDFFFul)) {
        *out_codepoint = 0xFFFD;
    } else {
        *out_codepoint = (int)value;
        /* HTML's historical C1 replacements, including unmapped controls. */
        static const int c1[] = {
            0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021,
            0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F,
            0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
            0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178,
        };
        if (value >= 0x80 && value <= 0x9F)
            *out_codepoint = c1[value - 0x80];
    }
    return true;
}

/* Binary search over the generated case-sensitive spellings. */
static const tbox_html_entity *tbox_html_find_entity(tbox_string_view name) {
    size_t low = 0, high = sizeof(tbox_html_entities) / sizeof(tbox_html_entities[0]);
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        const tbox_html_entity *entity = &tbox_html_entities[mid];
        int order = tbox_string_view_compare(name, tbox_string_view_from_cstr(entity->name));
        if (order == 0) return entity;
        if (order < 0) high = mid;
        else low = mid + 1;
    }
    return NULL;
}

static bool tbox_html_reference_alnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static const tbox_html_entity *tbox_html_parse_named_reference(tbox_string_view text, size_t start, size_t *out_end, bool attribute) {
    size_t i = start;
    /* The longest WHATWG name is 32 bytes including its semicolon. Bound
     * work even for an adversarial megabyte-long unknown reference. */
    while (i < text.size && i - start < 32 && tbox_html_reference_alnum(text.data[i])) {
        i++;
    }
    if (i < text.size && text.data[i] == ';') i++;
    while (i > start) {
        const tbox_html_entity *entity = tbox_html_find_entity(tbox_string_view_make(text.data + start, i - start));
        if (entity != NULL) {
            if (attribute && text.data[i - 1] != ';' && i < text.size &&
                (tbox_html_reference_alnum(text.data[i]) || text.data[i] == '=')) return NULL;
            *out_end = i;
            return entity;
        }
        i--;
    }
    return NULL;
}

static tbox_string_view tbox_html_decode_entities_in(tbox_arena *arena, tbox_string_view text, bool attribute) {
    tbox_string_builder builder;
    tbox_string_builder_init(&builder, arena, text.size);

    size_t pos = 0;
    while (pos < text.size) {
        size_t amp = pos;
        while (amp < text.size && text.data[amp] != '&') {
            amp++;
        }
        if (amp > pos) {
            tbox_string_builder_append_view(&builder, tbox_string_view_make(text.data + pos, amp - pos));
        }
        if (amp >= text.size) {
            break;
        }

        bool handled = false;
        size_t end;
        int codepoint;
        if (amp + 1 < text.size && text.data[amp + 1] == '#') {
            if (tbox_html_parse_numeric_reference(text, amp + 2, &end, &codepoint)) {
                tbox_string_builder_append_codepoint(&builder, codepoint);
                pos     = end;
                handled = true;
            }
        } else {
            const tbox_html_entity *entity = tbox_html_parse_named_reference(text, amp + 1, &end, attribute);
            if (entity != NULL) {
                tbox_string_builder_append_codepoint(&builder, entity->codepoint);
                if (entity->second != 0) tbox_string_builder_append_codepoint(&builder, entity->second);
                pos = end;
                handled = true;
            }
        }

        if (!handled) {
            tbox_string_builder_append_byte(&builder, '&');
            pos = amp + 1;
        }
    }

    return tbox_string_builder_finish(&builder);
}

tbox_string_view tbox_html_decode_entities(tbox_arena *arena, tbox_string_view text) {
    return tbox_html_decode_entities_in(arena, text, false);
}

tbox_string_view tbox_html_decode_attribute_entities(tbox_arena *arena, tbox_string_view text) {
    return tbox_html_decode_entities_in(arena, text, true);
}
