#include "tbox_layout_internal.h"

static bool tbox_layout_grapheme_barrier(const tbox_layout_word *word) {
    if (word->positioned || word->floating != NULL) return false;
    return word->hard_break || word->image != NULL || word->atomic != NULL ||
        (word->atomic_node != NULL && !word->positioned && word->floating == NULL);
}

/* A map shared by adjacent source words keeps style boundaries transparent
 * to segmentation. Only non-ASCII groups of two or more words need it. */
void tbox_layout_prepare_graphemes(tbox_vector *words) {
    tbox_layout_word *items = words->data;
    size_t from = 0;
    while (from < words->length) {
        if (tbox_layout_grapheme_barrier(&items[from]) || items[from].positioned || items[from].floating != NULL || items[from].text.size == 0) { from++; continue; }
        size_t end = from, bytes = 0, texts = 0;
        bool non_ascii = false, prepared = true;
        for (; end < words->length; end++) {
            const tbox_layout_word *word = &items[end];
            if (tbox_layout_grapheme_barrier(word)) break;
            if (word->positioned || word->floating != NULL || word->text.size == 0) continue;
            if (end != from && (!word->no_space_before || word->explicit_break_before)) break;
            if (word->text.size > SIZE_MAX - bytes - 1) return;
            bytes += word->text.size;
            texts++;
            prepared = prepared && word->grapheme_boundaries != NULL;
            for (size_t i = 0; i < word->text.size && !non_ascii; i++)
                non_ascii = (unsigned char)word->text.data[i] >= 0x80;
        }
        if (texts > 1 && non_ascii && !prepared) {
            char *text = tbox_arena_alloc(words->arena, bytes);
            unsigned char *boundaries = tbox_arena_alloc_zero(words->arena, bytes + 1);
            if (text == NULL || boundaries == NULL) return;
            size_t at = 0;
            for (size_t i = from; i < end; i++) {
                tbox_layout_word *word = &items[i];
                if (word->positioned || word->floating != NULL) continue;
                if (word->text.size > 0) memcpy(text + at, word->text.data, word->text.size);
                at += word->text.size;
            }
            boundaries[0] = 1;
            for (at = 0; at < bytes;) {
                at = tbox_grapheme_next(text, bytes, at);
                boundaries[at] = 1;
            }
            at = 0;
            for (size_t i = from; i < end; i++) {
                tbox_layout_word *word = &items[i];
                if (word->positioned || word->floating != NULL) continue;
                if (word->text.size > 0) {
                    word->grapheme_boundaries = boundaries + at;
                    if (!boundaries[at]) {
                        word->no_space_before = true;
                        word->break_before = false;
                    }
                }
                at += word->text.size;
            }
        }
        from = end > from ? end : from + 1;
    }
}

size_t tbox_layout_word_next_grapheme(const tbox_layout_word *word, size_t at) {
    if (word->grapheme_boundaries == NULL)
        return tbox_grapheme_next(word->text.data, word->text.size, at);
    if (at >= word->text.size) return word->text.size;
    do {
        at = tbox_utf8_next(word->text.data, word->text.size, at);
    } while (at < word->text.size && !word->grapheme_boundaries[at]);
    return at;
}
