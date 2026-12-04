#ifndef TBOX_HTML_PARSER_ENTITIES_H
#define TBOX_HTML_PARSER_ENTITIES_H

#include <tbox/string_view.h>

#include "base/tbox_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Copies `text` into `arena`, decoding HTML numeric/named references,
 * including two-codepoint names, legacy semicolon-less names and the C1
 * replacement table. Unknown references pass through literally.
 * A numeric codepoint that decodes to 0, a surrogate (0xD800-0xDFFF), or a
 * value > 0x10FFFF becomes the Unicode replacement character (U+FFFD)
 * instead of producing invalid UTF-8. */
tbox_string_view tbox_html_decode_entities(tbox_arena *arena, tbox_string_view text);

/* In attributes a legacy name followed by '=' or an ASCII letter/digit
 * stays literal, as required by the HTML tokenizer's attribute context. */
tbox_string_view tbox_html_decode_attribute_entities(tbox_arena *arena, tbox_string_view text);

#ifdef __cplusplus
}
#endif

#endif /* TBOX_HTML_PARSER_ENTITIES_H */
