#include <stdlib.h>

#include <tbox/html_parser.h>

#include "base/tbox_string.h"
#include "tbox_html_document.h"
#include "tbox_html_tree_builder.h"

/* HTML input preprocessing: CRLF and lone CR become LF, before tokenizing
 * text, attributes, comments or raw text. A leading UTF-8 BOM is ignored. */
static tbox_string_view tbox_html_preprocess_input(tbox_arena *arena, tbox_string_view source) {
    if (source.size >= 3 && (unsigned char)source.data[0] == 0xEF &&
        (unsigned char)source.data[1] == 0xBB && (unsigned char)source.data[2] == 0xBF) {
        source.data += 3;
        source.size -= 3;
    }
    size_t first = 0;
    while (first < source.size && source.data[first] != '\r') first++;
    if (first == source.size) return source;
    tbox_string_builder normalized;
    tbox_string_builder_init(&normalized, arena, source.size);
    tbox_string_builder_append_view(&normalized, tbox_string_view_make(source.data, first));
    for (size_t i = first; i < source.size; i++) {
        char c = source.data[i];
        if (c == '\r') {
            c = '\n';
            if (i + 1 < source.size && source.data[i + 1] == '\n') i++;
        }
        tbox_string_builder_append_byte(&normalized, c);
    }
    return tbox_string_builder_finish(&normalized);
}

static tbox_html_document *tbox_html_parse_in(const char *input, size_t length, bool document_mode, const tbox_html_node *context) {
    tbox_html_document *document = malloc(sizeof(tbox_html_document));
    if (document == NULL) {
        return NULL;
    }

    document->arena = tbox_arena_create(0);
    document->root  = NULL;
    document->revision = 0;
    document->compat_mode = context != NULL ? tbox_html_document_compat_mode(context->owner_document) : TBOX_HTML_NO_QUIRKS;

    /* Malformed UTF-8 becomes U+FFFD once, here, so every later stage
     * (layout, measurement, editing) sees valid text. */
    tbox_string_view source = tbox_utf8_sanitize(&document->arena, tbox_string_view_make(input, length));
    source = tbox_html_preprocess_input(&document->arena, source);
    tbox_html_tree_builder builder;
    tbox_html_tree_builder_init(&builder, source.data, source.size, document);
    builder.document_mode = document_mode;
    if (context != NULL) builder.fragment_context = tbox_html_node_clone(document, context, false);
    document->root = tbox_html_tree_builder_run(&builder);

    return document;
}

tbox_html_document *tbox_html_parse(const char *input, size_t length) {
    return tbox_html_parse_in(input, length, false, NULL);
}

tbox_html_document *tbox_html_parse_document(const char *input, size_t length) {
    return tbox_html_parse_in(input, length, true, NULL);
}

tbox_html_document *tbox_html_parse_fragment(const char *input, size_t length, const tbox_html_node *context) {
    if (context == NULL || context->type != TBOX_HTML_NODE_ELEMENT) return NULL;
    return tbox_html_parse_in(input, length, false, context);
}

const tbox_html_node *tbox_html_document_root(const tbox_html_document *document) {
    return document->root;
}

tbox_html_compat_mode tbox_html_document_compat_mode(const tbox_html_document *document) {
    return document != NULL ? document->compat_mode : TBOX_HTML_NO_QUIRKS;
}

uint64_t tbox_html_document_revision(const tbox_html_document *document) {
    return document != NULL ? document->revision : 0;
}

void tbox_html_document_destroy(tbox_html_document *document) {
    if (document == NULL) {
        return;
    }
    tbox_arena_destroy(&document->arena);
    free(document);
}
