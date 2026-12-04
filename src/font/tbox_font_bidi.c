#include "tbox_font_bidi.h"
#include "base/tbox_grapheme.h"
#include "base/tbox_string.h"
#include <float.h>
#include <math.h>
#include <string.h>

bool tbox_text_bidi_resolve(tbox_arena *arena, tbox_string_view text, uint8_t base, bool override, tbox_text_bidi_paragraph *out) {
    *out = (tbox_text_bidi_paragraph){ .text = text, .base = base == 1 ? 1 : 0 };
    size_t count = tbox_string_view_codepoint_count(text);
    if (count >= SIZE_MAX / sizeof(size_t) - 1) return false;
    uint32_t *codepoints = tbox_arena_alloc(arena, count * sizeof(*codepoints));
    size_t *offsets = tbox_arena_alloc(arena, (count + 1) * sizeof(*offsets));
    uint8_t *levels = tbox_arena_alloc(arena, count);
    if (offsets == NULL || (count > 0 && (codepoints == NULL || levels == NULL))) return false;
    size_t i = 0;
    for (size_t at = 0; at < text.size; i++) {
        offsets[i] = at;
        at = tbox_utf8_decode(text.data, text.size, at, &codepoints[i]);
    }
    offsets[count] = text.size;
    if (!tbox_bidi_resolve(codepoints, count, base, levels, &out->base)) return false;
    if (override && count > 0) memset(levels, out->base, count);
    out->codepoints = codepoints;
    out->offsets = offsets;
    out->levels = levels;
    out->count = count;
    return true;
}

static size_t tbox_text_bidi_index(const tbox_text_bidi_paragraph *paragraph, size_t byte) {
    size_t low = 0, high = paragraph->count + 1;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (paragraph->offsets[mid] < byte) low = mid + 1;
        else high = mid;
    }
    return low;
}

bool tbox_text_bidi_make_line(tbox_arena *arena, const tbox_text_bidi_paragraph *paragraph, size_t start, size_t end, const tbox_font_face *face, double letter_spacing, tbox_text_bidi_line *out) {
    *out = (tbox_text_bidi_line){ .base = paragraph->base };
    if (start > end || end > paragraph->text.size || paragraph->offsets == NULL) return false;
    size_t first = tbox_text_bidi_index(paragraph, start), last = tbox_text_bidi_index(paragraph, end);
    if (first > paragraph->count || last > paragraph->count || paragraph->offsets[first] != start || paragraph->offsets[last] != end) return false;
    out->text = tbox_string_view_make(paragraph->text.data != NULL ? paragraph->text.data + start : NULL, end - start);
    size_t count = last - first;
    if (count == 0) return true;
    if (count > SIZE_MAX / sizeof(tbox_text_bidi_run) || count > SIZE_MAX / sizeof(tbox_text_bidi_piece) || end - start == SIZE_MAX) return false;
    uint8_t *levels = tbox_arena_alloc(arena, count), *run_levels = tbox_arena_alloc(arena, count);
    size_t *order = tbox_arena_alloc(arena, count * sizeof(*order));
    tbox_text_bidi_run *logical = tbox_arena_alloc_zero(arena, count * sizeof(*logical));
    tbox_text_bidi_run *visual = tbox_arena_alloc(arena, count * sizeof(*visual));
    tbox_text_bidi_piece *pieces = tbox_arena_alloc(arena, count * sizeof(*pieces));
    unsigned char *boundaries = tbox_arena_alloc_zero(arena, out->text.size + 1);
    if (levels == NULL || run_levels == NULL || order == NULL || logical == NULL || visual == NULL || pieces == NULL || boundaries == NULL) return false;
    memcpy(levels, paragraph->levels + first, count);
    tbox_bidi_reset_line(paragraph->codepoints + first, 0, count, paragraph->base, levels);
    boundaries[0] = 1;
    for (size_t at = 0; at < out->text.size;) { at = tbox_grapheme_next(out->text.data, out->text.size, at); boundaries[at] = 1; }
    size_t runs = 0;
    for (size_t i = 0; i < count;) {
        size_t next = i + 1;
        while (next < count && levels[next] == levels[i]) next++;
        tbox_text_bidi_run *run = &logical[runs];
        run->start = paragraph->offsets[first + i] - start;
        run->end = paragraph->offsets[first + next] - start;
        run->level = run_levels[runs] = levels[i];
        tbox_glyph *glyphs;
        if (!tbox_font_shape(arena, face, tbox_string_view_make(out->text.data + run->start, run->end - run->start), letter_spacing,
            (run->level & 1) ? TBOX_FONT_DIRECTION_RTL : TBOX_FONT_DIRECTION_LTR, 0, 0, &glyphs, &run->glyph_count, &run->width)) return false;
        run->glyphs = glyphs;
        runs++;
        i = next;
    }
    tbox_bidi_reorder(run_levels, runs, order);
    size_t piece_count = 0;
    double x = 0;
    for (size_t v = 0; v < runs; v++) {
        visual[v] = logical[order[v]];
        tbox_text_bidi_run *run = &visual[v];
        run->x = x;
        x += run->width;
        bool rtl = (run->level & 1) != 0;
        tbox_text_measurer measurer;
        tbox_text_measurer_init_direction(&measurer, face, letter_spacing, out->text.data + run->start, run->end - run->start,
            rtl ? TBOX_FONT_DIRECTION_RTL : TBOX_FONT_DIRECTION_LTR);
        size_t from = piece_count;
        while (measurer.at < measurer.length) {
            size_t begin = run->start + measurer.at;
            double before = measurer.width;
            do { tbox_text_measurer_step(&measurer); }
            while (measurer.at < measurer.length && !boundaries[run->start + measurer.at]);
            size_t finish = run->start + measurer.at;
            double a = rtl ? run->x + run->width - measurer.width : run->x + before;
            double b = rtl ? run->x + run->width - before : run->x + measurer.width;
            pieces[piece_count++] = (tbox_text_bidi_piece){ begin, finish, fmin(a, b), fmax(a, b), rtl, boundaries[begin] != 0, boundaries[finish] != 0 };
        }
        tbox_text_measurer_finish(&measurer);
        if (rtl) for (size_t a = 0; a < (piece_count - from) / 2; a++) {
            size_t b = piece_count - a - 1;
            tbox_text_bidi_piece swap = pieces[from + a]; pieces[from + a] = pieces[b]; pieces[b] = swap;
        }
    }
    out->runs = visual;
    out->run_count = runs;
    out->pieces = pieces;
    out->piece_count = piece_count;
    out->width = x;
    return true;
}

static size_t tbox_text_bidi_edge(const tbox_text_bidi_piece *piece, bool right, bool *trailing) {
    *trailing = piece->rtl ? !right : right;
    return *trailing ? piece->end : piece->start;
}

static bool tbox_text_bidi_edge_valid(const tbox_text_bidi_piece *piece, bool right) {
    return piece->rtl == right ? piece->start_boundary : piece->end_boundary;
}

double tbox_text_bidi_caret(const tbox_text_bidi_line *line, size_t offset, bool trailing) {
    for (int pass = 0; pass < 2; pass++, trailing = !trailing) {
        for (size_t i = 0; i < line->piece_count; i++) {
            const tbox_text_bidi_piece *piece = &line->pieces[i];
            if (trailing && piece->end == offset && piece->end_boundary) return piece->rtl ? piece->left : piece->right;
            if (!trailing && piece->start == offset && piece->start_boundary) return piece->rtl ? piece->right : piece->left;
        }
    }
    return 0;
}

size_t tbox_text_bidi_hit(const tbox_text_bidi_line *line, double x, bool *trailing) {
    size_t found = 0;
    bool affinity = false, best_inside = false;
    double distance = DBL_MAX;
    for (size_t i = 0; i < line->piece_count; i++) {
        const tbox_text_bidi_piece *piece = &line->pieces[i];
        bool inside = piece->right > piece->left && x >= piece->left && x <= piece->right;
        for (int right = 0; right <= 1; right++) {
            if (!tbox_text_bidi_edge_valid(piece, right != 0)) continue;
            double d = fabs(x - (right ? piece->right : piece->left));
            if (d < distance - 1e-7 || (fabs(d - distance) <= 1e-7 && (inside || !best_inside))) {
                distance = d;
                best_inside = inside;
                found = tbox_text_bidi_edge(piece, right != 0, &affinity);
            }
        }
    }
    if (trailing != NULL) *trailing = affinity;
    return found;
}

size_t tbox_text_bidi_move(const tbox_text_bidi_line *line, size_t offset, bool trailing, bool right, bool *out_trailing) {
    double current = tbox_text_bidi_caret(line, offset, trailing), nearest = DBL_MAX;
    size_t found = offset;
    bool affinity = trailing;
    for (size_t i = 0; i < line->piece_count; i++) {
        const tbox_text_bidi_piece *piece = &line->pieces[i];
        if (!tbox_text_bidi_edge_valid(piece, right)) continue;
        double delta = right ? piece->right - current : current - piece->left;
        if (delta > 1e-7 && delta < nearest) {
            nearest = delta;
            found = tbox_text_bidi_edge(piece, right, &affinity);
        }
    }
    if (out_trailing != NULL) *out_trailing = affinity;
    return found;
}

size_t tbox_text_bidi_selection(const tbox_text_bidi_line *line, size_t start, size_t end, tbox_text_interval *out, size_t capacity) {
    size_t count = 0;
    tbox_text_interval interval = {0};
    for (size_t i = 0; i < line->piece_count; i++) {
        const tbox_text_bidi_piece *piece = &line->pieces[i];
        if (piece->end <= start || piece->start >= end || piece->right <= piece->left) continue;
        if (count > 0 && piece->left <= interval.right + 1e-7) {
            if (piece->right > interval.right) interval.right = piece->right;
        } else {
            if (count > 0 && count <= capacity) out[count - 1] = interval;
            interval = (tbox_text_interval){ piece->left, piece->right };
            count++;
        }
    }
    if (count > 0 && count <= capacity) out[count - 1] = interval;
    return count;
}

bool tbox_text_bidi_flatten(tbox_arena *arena, const tbox_text_bidi_line *line, const tbox_glyph **glyphs, size_t *count) {
    *glyphs = NULL; *count = 0;
    size_t total = 0;
    for (size_t r = 0; r < line->run_count; r++) {
        if (line->runs[r].glyph_count > SIZE_MAX / sizeof(tbox_glyph) - total) return false;
        total += line->runs[r].glyph_count;
    }
    if (total == 0) return true;
    tbox_glyph *all = tbox_arena_alloc(arena, total * sizeof(*all));
    if (all == NULL) return false;
    size_t at = 0;
    for (size_t r = 0; r < line->run_count; r++) for (size_t g = 0; g < line->runs[r].glyph_count; g++) {
        all[at] = line->runs[r].glyphs[g];
        all[at].x += line->runs[r].x;
        all[at++].cluster += (uint32_t)line->runs[r].start;
    }
    *glyphs = all; *count = total;
    return true;
}
