#ifndef TBOX_FONT_FALLBACK_H
#define TBOX_FONT_FALLBACK_H

#include "tbox_font_measure.h"

bool tbox_font_needs_glyph(uint32_t cp);
bool tbox_font_supports_cluster(const tbox_font_face *face, tbox_string_view text, bool variants);
const tbox_font_face *tbox_font_fallback_match(const tbox_font_face *cascade, tbox_string_view cluster);
unsigned tbox_font_cache_generation(const tbox_font_face_cache *cache);
void tbox_font_fallback_clear(tbox_font_face *face);
size_t tbox_font_fallback_run(tbox_font_face *face, tbox_string_view text, double letter_spacing, tbox_font_direction direction, tbox_glyph *out, size_t capacity, double *out_width);

#endif
