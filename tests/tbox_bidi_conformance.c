/* Explicit Unicode conformance runner; official corpora are supplied by
 * path, never downloaded by CMake or ordinary ctest. */
#include "base/tbox_bidi.h"
#include "base/tbox_string.h"
#include <stdio.h>
#include <string.h>

#define TBOX_BIDI_TEST_MAX 1024

typedef struct tbox_bidi_test_case {
    uint32_t text[TBOX_BIDI_TEST_MAX], levels[TBOX_BIDI_TEST_MAX], order[TBOX_BIDI_TEST_MAX];
    size_t count, level_count, order_count;
} tbox_bidi_test_case;

static size_t numbers(const char *text, unsigned base, uint32_t *out, size_t capacity, bool levels) {
    size_t count = 0;
    while (*text != '\0') {
        if (tbox_ascii_is_space(*text)) { text++; continue; }
        if (count == capacity) return SIZE_MAX;
        if (levels && *text == 'x') { out[count++] = UINT32_MAX; text++; continue; }
        uint32_t value = 0;
        const char *from = text;
        while (tbox_ascii_is_hex_digit(*text)) {
            char c = tbox_ascii_to_lower(*text);
            unsigned digit = (unsigned)(c <= '9' ? c - '0' : c - 'a' + 10);
            if (digit >= base || value > (UINT32_MAX - digit) / base) return SIZE_MAX;
            value = value * base + digit;
            text++;
        }
        if (text == from || (*text != '\0' && !tbox_ascii_is_space(*text))) return SIZE_MAX;
        out[count++] = value;
    }
    return count;
}

static size_t classes(const char *text, uint32_t *out) {
    static const struct { const char *name; uint32_t cp; } representatives[] = {
        { "L", 0x61 }, { "R", 0x5D0 }, { "AL", 0x627 }, { "EN", 0x30 }, { "ES", 0x2B }, { "ET", 0x23 },
        { "AN", 0x660 }, { "CS", 0x2C }, { "NSM", 0x300 }, { "BN", 0xAD }, { "B", 0x2029 }, { "S", 0x9 },
        { "WS", 0x20 }, { "ON", 0x21 }, { "LRE", 0x202A }, { "LRO", 0x202D }, { "RLE", 0x202B }, { "RLO", 0x202E },
        { "PDF", 0x202C }, { "LRI", 0x2066 }, { "RLI", 0x2067 }, { "FSI", 0x2068 }, { "PDI", 0x2069 }
    };
    size_t count = 0;
    while (*text != '\0') {
        if (tbox_ascii_is_space(*text)) { text++; continue; }
        const char *from = text;
        while (*text != '\0' && !tbox_ascii_is_space(*text)) text++;
        size_t type = 0;
        for (; type < sizeof(representatives) / sizeof(representatives[0]); type++)
            if (tbox_string_view_equal_cstr(tbox_string_view_make(from, (size_t)(text - from)), representatives[type].name)) break;
        if (count == TBOX_BIDI_TEST_MAX || type == sizeof(representatives) / sizeof(representatives[0])) return SIZE_MAX;
        out[count++] = representatives[type].cp;
    }
    return count;
}

static bool check(const tbox_bidi_test_case *test, uint8_t paragraph, int expected_paragraph) {
    uint8_t levels[TBOX_BIDI_TEST_MAX], visible_levels[TBOX_BIDI_TEST_MAX], resolved;
    size_t order[TBOX_BIDI_TEST_MAX], indices[TBOX_BIDI_TEST_MAX], visible = 0;
    if (!tbox_bidi_resolve(test->text, test->count, paragraph, levels, &resolved)) return false;
    if (expected_paragraph >= 0 && resolved != expected_paragraph) return false;
    tbox_bidi_reset_line(test->text, 0, test->count, resolved, levels);
    for (size_t i = 0; i < test->count; i++) {
        if (test->levels[i] == UINT32_MAX) continue;
        if (test->levels[i] != levels[i]) return false;
        visible_levels[visible] = levels[i];
        indices[visible++] = i;
    }
    if (visible != test->order_count) return false;
    tbox_bidi_reorder(visible_levels, visible, order);
    for (size_t v = 0; v < visible; v++)
        if (indices[order[v]] != test->order[v]) return false;
    return true;
}

int main(int argc, char **argv) {
    bool properties = argc == 3 && strcmp(argv[1], "--classes") == 0;
    if (argc != 2 && !properties) {
        fputs("Usage: tbox_bidi_conformance [--classes] <Unicode-test-file>\n", stderr);
        return 2;
    }
    const char *path = argv[properties ? 2 : 1];
    FILE *file = fopen(path, "r");
    if (file == NULL) { perror(path); return 2; }
    char line[8192];
    tbox_bidi_test_case test = {0};
    size_t line_number = 0, cases = 0, failures = 0;
    bool malformed = false;
    while (fgets(line, sizeof(line), file) != NULL) {
        line_number++;
        if (strlen(line) == sizeof(line) - 1) { malformed = true; break; }
        char *comment = strchr(line, '#');
        if (comment != NULL) *comment = '\0';
        char *start = line;
        while (tbox_ascii_is_space(*start)) start++;
        if (*start == '\0') continue;
        if (properties && *start == '@') {
            if (strncmp(start, "@Levels:", 8) == 0) test.level_count = numbers(start + 8, 10, test.levels, TBOX_BIDI_TEST_MAX, true);
            if (strncmp(start, "@Reorder:", 9) == 0) test.order_count = numbers(start + 9, 10, test.order, TBOX_BIDI_TEST_MAX, false);
            continue;
        }
        char *fields[5] = { start };
        size_t field_count = 1;
        for (char *at = start; *at != '\0'; at++) {
            if (*at != ';') continue;
            if (field_count == 5) { malformed = true; break; }
            *at = '\0';
            fields[field_count++] = at + 1;
        }
        if (malformed || field_count != (properties ? 2u : 5u)) { malformed = true; break; }
        uint32_t paragraph[1], expected[1];
        unsigned bits = 0;
        if (properties) {
            test.count = classes(fields[0], test.text);
            if (numbers(fields[1], 16, paragraph, 1, false) != 1) { malformed = true; break; }
            bits = paragraph[0];
        } else {
            test.count = numbers(fields[0], 16, test.text, TBOX_BIDI_TEST_MAX, false);
            if (numbers(fields[1], 10, paragraph, 1, false) != 1 || numbers(fields[2], 10, expected, 1, false) != 1 || paragraph[0] > 2) { malformed = true; break; }
            test.level_count = numbers(fields[3], 10, test.levels, TBOX_BIDI_TEST_MAX, true);
            test.order_count = numbers(fields[4], 10, test.order, TBOX_BIDI_TEST_MAX, false);
        }
        if (test.count == SIZE_MAX || test.count != test.level_count || test.order_count == SIZE_MAX) { malformed = true; break; }
        for (unsigned mode = 0; mode < (properties ? 3u : 1u); mode++) {
            if (properties && (bits & (1u << mode)) == 0) continue;
            uint8_t base = properties ? (mode == 0 ? TBOX_BIDI_LEVEL_AUTO : (uint8_t)(mode - 1)) : paragraph[0] == 2 ? TBOX_BIDI_LEVEL_AUTO : (uint8_t)paragraph[0];
            cases++;
            if (!check(&test, base, properties ? -1 : (int)expected[0])) {
                if (failures < 20) fprintf(stderr, "%s:%zu: mismatch (paragraph %u)\n", path, line_number, base);
                failures++;
            }
        }
    }
    if (ferror(file)) malformed = true;
    fclose(file);
    if (malformed) { fprintf(stderr, "%s:%zu: invalid or oversized test record\n", path, line_number); return 2; }
    printf("%zu cases, %zu failures\n", cases, failures);
    return failures != 0 || cases == 0;
}
