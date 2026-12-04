#ifndef TBOX_HTML_PARSER_TREE_BUILDER_H
#define TBOX_HTML_PARSER_TREE_BUILDER_H

#include <tbox/html_parser.h>

#include "base/tbox_vector.h"
#include "tbox_html_document.h"
#include "tbox_html_tokenizer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tbox_html_formatting_entry {
    tbox_html_node *node; /* NULL for a marker */
    tbox_html_node *marker_owner;
} tbox_html_formatting_entry;

typedef enum tbox_html_document_mode {
    TBOX_HTML_INITIAL,
    TBOX_HTML_BEFORE_HTML,
    TBOX_HTML_BEFORE_HEAD,
    TBOX_HTML_IN_HEAD,
    TBOX_HTML_IN_HEAD_NOSCRIPT,
    TBOX_HTML_AFTER_HEAD,
    TBOX_HTML_IN_BODY,
    TBOX_HTML_AFTER_BODY,
    TBOX_HTML_AFTER_HTML,
} tbox_html_document_mode;

typedef struct tbox_html_tree_builder {
    tbox_html_document *document;
    tbox_html_tokenizer tokenizer;
    tbox_vector open_elements; /* tbox_html_node* stack; top = last element */
    bool foster_parenting;
    tbox_vector active_formatting; /* tbox_html_formatting_entry */
    bool document_mode;
    bool text_decoded;
    bool redirect_to_head;
    tbox_html_document_mode mode;
    tbox_html_node *html, *head, *body;
    tbox_html_node *fragment_context; /* an owned, temporary wrapper */
} tbox_html_tree_builder;

void tbox_html_tree_builder_init(tbox_html_tree_builder *builder, const char *input, size_t length, tbox_html_document *document);

/* Consumes every token from the tokenizer and returns the document's root
 * (DOCUMENT) node. */
tbox_html_node *tbox_html_tree_builder_run(tbox_html_tree_builder *builder);

/* Internal tree-construction helpers, shared with insertion/formatting. */
tbox_html_node *tbox_html_tree_builder_top(tbox_html_tree_builder *builder);
void tbox_html_tree_builder_push(tbox_html_tree_builder *builder, tbox_html_node *node);
bool tbox_html_tree_builder_tag(const tbox_html_node *node, const char *tag);
bool tbox_html_tree_builder_in_table(const tbox_html_tree_builder *builder);
bool tbox_html_tree_builder_space(tbox_string_view text);
void tbox_html_tree_builder_insert(tbox_html_tree_builder *builder, tbox_html_node *node, tbox_html_node *target);
void tbox_html_tree_builder_pop_to(tbox_html_tree_builder *builder, size_t length);
bool tbox_html_tree_builder_html_context(const tbox_html_tree_builder *builder);
void tbox_html_tree_builder_formatting_mark(tbox_html_tree_builder *builder, tbox_html_node *node);
void tbox_html_tree_builder_formatting_clear(tbox_html_tree_builder *builder, const tbox_html_node *owner);
void tbox_html_tree_builder_formatting_start(tbox_html_tree_builder *builder, tbox_string_view tag);
void tbox_html_tree_builder_formatting_add(tbox_html_tree_builder *builder, tbox_html_node *node);
void tbox_html_tree_builder_reconstruct(tbox_html_tree_builder *builder);
bool tbox_html_tree_builder_adopt(tbox_html_tree_builder *builder, tbox_string_view subject);
void tbox_html_tree_builder_start(tbox_html_tree_builder *builder, const tbox_html_token *token);
bool tbox_html_tree_builder_document_token(tbox_html_tree_builder *builder, tbox_html_token *token);

#ifdef __cplusplus
}
#endif

#endif /* TBOX_HTML_PARSER_TREE_BUILDER_H */
