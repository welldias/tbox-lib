#include "tbox_font_fallback.h"
#include "tbox_font_face_internal.h"
#include "base/tbox_bidi.h"
#include "base/tbox_grapheme.h"
#include "base/tbox_string.h"
#include "base/tbox_unicode.h"
#include <stdlib.h>
#include <string.h>

#define TBOX_FONT_FALLBACK_SLOTS 128
#define TBOX_FONT_FALLBACK_KEY 64

struct tbox_font_fallback_entry {
    uint64_t hash;
    char text[TBOX_FONT_FALLBACK_KEY];
    size_t length;
    const tbox_font_face *face; /* NULL remembers a failed full-cluster match */
};

bool tbox_font_needs_glyph(uint32_t cp) {
    return cp >= 0x20 && !(cp >= 0x7F && cp <= 0x9F) && !tbox_unicode_is_default_ignorable(cp);
}

bool tbox_font_supports_cluster(const tbox_font_face *face, tbox_string_view text, bool variants) {
    if (face == NULL) return false;
    uint32_t base = 0;
    bool selector_seen = false;
    for (size_t at = 0; at < text.size;) {
        uint32_t cp;
        at = tbox_utf8_decode(text.data, text.size, at, &cp);
        if (tbox_unicode_is_variation_selector(cp)) {
            if (variants && base != 0 && !selector_seen && FT_Face_GetCharVariantIndex(face->ft_face, base, cp) == 0 &&
                FT_Face_GetCharVariantIsDefault(face->ft_face, base, cp) != 1) return false;
            selector_seen = true;
            continue;
        }
        if (tbox_font_needs_glyph(cp) && FT_Get_Char_Index(face->ft_face, cp) == 0) return false;
        base = cp;
        selector_seen = false;
    }
    return true;
}

void tbox_font_fallback_clear(tbox_font_face *face) {
    free(face->fallback_matches);
    face->fallback_matches = NULL;
    face->fallback_match_count = 0;
    face->installed_count = 0;
}

static const tbox_font_face *tbox_font_choose(tbox_font_face *face, tbox_string_view cluster) {
    if (tbox_font_supports_cluster(face, cluster, true)) return face;
    if (face->owner == NULL) return NULL;
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < cluster.size; i++) { hash ^= (unsigned char)cluster.data[i]; hash *= 1099511628211ull; }
    if (hash == 0) hash = 1;
    if (face->fallback_matches == NULL && cluster.size <= TBOX_FONT_FALLBACK_KEY)
        face->fallback_matches = calloc(TBOX_FONT_FALLBACK_SLOTS, sizeof(*face->fallback_matches));
    struct tbox_font_fallback_entry *slot = NULL;
    if (face->fallback_matches != NULL && cluster.size <= TBOX_FONT_FALLBACK_KEY) {
        size_t index = (size_t)hash & (TBOX_FONT_FALLBACK_SLOTS - 1);
        while (face->fallback_matches[index].hash != 0) {
            struct tbox_font_fallback_entry *entry = &face->fallback_matches[index];
            if (entry->hash == hash && entry->length == cluster.size && memcmp(entry->text, cluster.data, cluster.size) == 0) return entry->face;
            index = (index + 1) & (TBOX_FONT_FALLBACK_SLOTS - 1);
        }
        if (face->fallback_match_count < TBOX_FONT_FALLBACK_SLOTS / 2) slot = &face->fallback_matches[index];
    }
    const tbox_font_face *selected = tbox_font_fallback_match(face, cluster);
    if (slot != NULL) {
        slot->hash = hash;
        slot->length = cluster.size;
        memcpy(slot->text, cluster.data, cluster.size);
        slot->face = selected;
        face->fallback_match_count++;
    }
    return selected;
}

typedef struct tbox_font_span {
    size_t start, end, cluster;
    const tbox_font_face *face;
    bool partial;
} tbox_font_span;

static void tbox_font_span_push(tbox_font_span *spans, size_t *count, size_t start, size_t end, size_t cluster, const tbox_font_face *face, bool partial) {
    if (*count > 0 && !partial && !spans[*count - 1].partial && spans[*count - 1].face == face) spans[*count - 1].end = end;
    else spans[(*count)++] = (tbox_font_span){ start, end, cluster, face, partial };
}

static tbox_font_direction tbox_font_fallback_direction(tbox_string_view text) {
    unsigned isolates = 0;
    for (size_t at = 0; at < text.size;) {
        uint32_t cp;
        at = tbox_utf8_decode(text.data, text.size, at, &cp);
        tbox_bidi_class type = tbox_bidi_class_of(cp);
        if (type == TBOX_BIDI_LRI || type == TBOX_BIDI_RLI || type == TBOX_BIDI_FSI) { isolates++; continue; }
        if (type == TBOX_BIDI_PDI && isolates > 0) { isolates--; continue; }
        if (isolates > 0) continue;
        if (type == TBOX_BIDI_L) return TBOX_FONT_DIRECTION_LTR;
        if (type == TBOX_BIDI_R || type == TBOX_BIDI_AL) return TBOX_FONT_DIRECTION_RTL;
    }
    return TBOX_FONT_DIRECTION_LTR;
}

size_t tbox_font_fallback_run(tbox_font_face *face, tbox_string_view text, double letter_spacing, tbox_font_direction direction, tbox_glyph *out, size_t capacity, double *out_width) {
    if (face->owner == NULL || tbox_font_supports_cluster(face, text, true))
        return tbox_font_run_raw(face, text, letter_spacing, direction, out, capacity, out_width, false);
    tbox_font_span *spans = text.size <= SIZE_MAX / sizeof(*spans) ? malloc(text.size * sizeof(*spans)) : NULL;
    if (spans == NULL) return tbox_font_run_raw(face, text, letter_spacing, direction, out, capacity, out_width, false);
    size_t span_count = 0;
    for (size_t at = 0; at < text.size;) {
        size_t end = tbox_grapheme_next(text.data, text.size, at);
        const tbox_font_face *selected = tbox_font_choose(face, tbox_string_view_make(text.data + at, end - at));
        if (selected != NULL) tbox_font_span_push(spans, &span_count, at, end, at, selected, false);
        else {
            for (size_t cp = at; cp < end;) {
                size_t next = tbox_utf8_next(text.data, text.size, cp);
                selected = tbox_font_choose(face, tbox_string_view_make(text.data + cp, next - cp));
                tbox_font_span_push(spans, &span_count, cp, next, at, selected != NULL ? selected : face, true);
                cp = next;
            }
        }
        at = end;
    }
    if (direction == TBOX_FONT_DIRECTION_AUTO) direction = tbox_font_fallback_direction(text);
    bool rtl = direction == TBOX_FONT_DIRECTION_RTL;
    double pen = 0;
    size_t count = 0;
    for (size_t n = 0; n < span_count; n++) {
        size_t index = rtl ? span_count - n - 1 : n;
        const tbox_font_span *span = &spans[index];
        size_t room = count < capacity ? capacity - count : 0;
        double width;
        size_t glyphs = tbox_font_run_raw((tbox_font_face *)span->face, tbox_string_view_make(text.data + span->start, span->end - span->start), span->partial ? 0 : letter_spacing,
            direction, room > 0 ? out + count : NULL, room, &width, span->partial);
        size_t written = glyphs < room ? glyphs : room;
        for (size_t g = 0; g < written; g++) {
            tbox_glyph *glyph = &out[count + g];
            glyph->x += pen;
            glyph->cluster += (uint32_t)span->start;
            glyph->font = span->face != face ? span->face : NULL;
        }
        bool last_partial = span->partial && (n + 1 == span_count || spans[rtl ? index - 1 : index + 1].cluster != span->cluster);
        if (last_partial) {
            width += letter_spacing;
            if (written == glyphs && glyphs > 0) out[count + glyphs - 1].advance += letter_spacing;
        }
        count += glyphs;
        pen += width;
    }
    free(spans);
    *out_width = pen;
    return count;
}
