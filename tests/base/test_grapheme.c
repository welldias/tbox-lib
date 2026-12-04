#include "base/tbox_grapheme.h"
#include "base/tbox_string.h"
#include "test_support.h"
#include <stdio.h>
#include <string.h>

int tbox_test_grapheme_run(void) {
    int failures = 0;
    FILE *file = fopen(TBOX_TEST_UNICODE_DIR "/GraphemeBreakTest.txt", "r");
    TBOX_TEST_REQUIRE(file != NULL);
    char line[8192];
    size_t cases = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        char text[2048];
        size_t boundaries[512], count = 0, size = 0;
        for (size_t i = 0; line[i] != '\0' && line[i] != '#' && line[i] != '\n';) {
            if (line[i] == ' ' || line[i] == '\t' || line[i] == '\r') { i++; continue; }
            if (strncmp(line + i, "\xc3\xb7", 2) == 0) {
                TBOX_TEST_REQUIRE(count < sizeof(boundaries) / sizeof(boundaries[0]));
                boundaries[count++] = size;
                i += 2;
            } else if (strncmp(line + i, "\xc3\x97", 2) == 0) i += 2;
            else {
                uint32_t cp = 0;
                size_t from = i;
                while (tbox_ascii_is_hex_digit(line[i])) {
                    char c = tbox_ascii_to_lower(line[i++]);
                    cp = cp * 16 + (uint32_t)(c <= '9' ? c - '0' : c - 'a' + 10);
                }
                TBOX_TEST_REQUIRE(i > from && size + 4 <= sizeof(text));
                size += tbox_utf8_encode(text + size, sizeof(text) - size, cp);
            }
        }
        if (count == 0) continue;
        cases++;
        TBOX_TEST_REQUIRE(boundaries[0] == 0 && boundaries[count - 1] == size);
        size_t next_boundary = 0;
        for (size_t at = 0;; at = tbox_utf8_next(text, size, at)) {
            bool expected = next_boundary < count && boundaries[next_boundary] == at;
            TBOX_TEST_ASSERT_MSG(tbox_grapheme_is_boundary(text, size, at) == expected, line);
            if (expected) next_boundary++;
            if (at == size) break;
            size_t ceiling = next_boundary < count ? boundaries[next_boundary] : size;
            TBOX_TEST_ASSERT_MSG(tbox_grapheme_ceil(text, size, at) == (expected ? at : ceiling), line);
        }
        for (size_t b = 1; b < count; b++) {
            TBOX_TEST_ASSERT_MSG(tbox_grapheme_next(text, size, boundaries[b - 1]) == boundaries[b], line);
            TBOX_TEST_ASSERT_MSG(tbox_grapheme_previous(text, size, boundaries[b]) == boundaries[b - 1], line);
        }
    }
    TBOX_TEST_ASSERT(!ferror(file));
    fclose(file);
    TBOX_TEST_ASSERT(cases > 700);
    TBOX_TEST_ASSERT(tbox_grapheme_next(NULL, 0, 0) == 0);
    TBOX_TEST_ASSERT(tbox_grapheme_previous(NULL, 0, 0) == 0);
    TBOX_TEST_ASSERT(tbox_grapheme_ceil(NULL, 0, 0) == 0);
    /* Maximal invalid UTF-8 subparts follow the base decoder's U+FFFD. */
    const char malformed[] = { (char)0xF0, (char)0x9F, 'a', (char)0xCC, (char)0x81 };
    TBOX_TEST_ASSERT(tbox_grapheme_next(malformed, sizeof(malformed), 0) == 2);
    TBOX_TEST_ASSERT(tbox_grapheme_next(malformed, sizeof(malformed), 2) == sizeof(malformed));
    TBOX_TEST_ASSERT(tbox_grapheme_previous(malformed, sizeof(malformed), sizeof(malformed)) == 2);
    return failures;
}
