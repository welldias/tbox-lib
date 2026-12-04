#ifndef TBOX_BASE_GRAPHEME_H
#define TBOX_BASE_GRAPHEME_H

#include <stdbool.h>
#include <stddef.h>

/* Extended grapheme clusters, UAX #29 revision 49 (Unicode 18.0.0).
 * Offsets are UTF-8 codepoint boundaries, as returned by tbox_utf8_*.
 * next starts at a grapheme boundary; previous also accepts an offset
 * inside a grapheme. Empty/NULL text returns 0. No allocation or globals. */
size_t tbox_grapheme_next(const char *data, size_t length, size_t at);
size_t tbox_grapheme_previous(const char *data, size_t length, size_t at);
size_t tbox_grapheme_count(const char *data, size_t length);
bool tbox_grapheme_is_boundary(const char *data, size_t length, size_t at);

/* Normalize a codepoint offset after a mutation that joined neighbors. */
size_t tbox_grapheme_ceil(const char *data, size_t length, size_t at);

#endif
