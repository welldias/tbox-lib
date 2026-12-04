#include "tbox_html_tree_builder.h"

#include "base/tbox_string.h"
#include "tbox_html_entities.h"
#include "tbox_html_doctype.h"

static bool tbox_html_document_token_tag(const tbox_html_token *token, tbox_html_token_type type, const char *name) {
    return token->type == type && tbox_string_view_equal_ascii_ci(token->text, tbox_string_view_from_cstr(name));
}

static bool tbox_html_document_has_template(const tbox_html_tree_builder *builder) {
    for (size_t i = builder->open_elements.length; i-- > 1;)
        if (tbox_html_tree_builder_tag(*(tbox_html_node *const *)tbox_vector_at_const(&builder->open_elements, i), "template")) return true;
    return false;
}

static void tbox_html_document_merge(tbox_html_tree_builder *builder, tbox_html_node *node, const tbox_html_token *token) {
    if (tbox_html_document_has_template(builder)) return;
    for (size_t i = 0; i < token->attribute_count; i++) {
        const tbox_html_token_attribute *attribute = &token->attributes[i];
        if (tbox_html_node_get_attribute(node, attribute->name) == NULL)
            tbox_html_node_set_attribute(builder->document, node, attribute->name,
                tbox_html_decode_attribute_entities(&builder->document->arena, attribute->value));
    }
}

static tbox_html_node *tbox_html_document_implicit(tbox_html_tree_builder *builder, const char *name) {
    tbox_html_token token = { .type = TBOX_HTML_TOKEN_START_TAG, .text = tbox_string_view_from_cstr(name) };
    tbox_html_tree_builder_start(builder, &token);
    return tbox_html_tree_builder_top(builder);
}

static void tbox_html_document_decode(tbox_html_tree_builder *builder, tbox_html_token *token) {
    if (token->type == TBOX_HTML_TOKEN_TEXT && !builder->text_decoded) {
        token->text = tbox_html_decode_entities(&builder->document->arena, token->text);
        builder->text_decoded = true;
    }
}

/* Consume the leading character-token whitespace, keeping it in the
 * location prescribed by the current mode. Entities have already been
 * decoded, so &#32; is whitespace too and &amp;lt; is decoded only once. */
static void tbox_html_document_spaces(tbox_html_tree_builder *builder, tbox_html_token *token, tbox_html_node *target) {
    size_t count = 0;
    while (count < token->text.size && tbox_ascii_is_space(token->text.data[count])) count++;
    if (count != 0 && target != NULL) {
        if (builder->mode == TBOX_HTML_AFTER_BODY || builder->mode == TBOX_HTML_AFTER_HTML) {
            tbox_html_tree_builder_reconstruct(builder);
            target = tbox_html_tree_builder_top(builder);
        }
        tbox_html_tree_builder_insert(builder, tbox_html_text_create(builder->document, tbox_string_view_make(token->text.data, count)), target);
    }
    if (count != 0) token->text.data += count;
    token->text.size -= count;
}

static bool tbox_html_document_body_in_scope(const tbox_html_tree_builder *builder) {
    static const char *const boundaries[] = { "table", "td", "th", "caption", "template", "object", "select", "applet", "marquee" };
    for (size_t i = builder->open_elements.length; i-- > 1;) {
        const tbox_html_node *node = *(tbox_html_node *const *)tbox_vector_at_const(&builder->open_elements, i);
        if (node == builder->body) return true;
        for (size_t j = 0; j < sizeof(boundaries) / sizeof(boundaries[0]); j++)
            if (tbox_html_tree_builder_tag(node, boundaries[j])) return false;
    }
    return false;
}

static bool tbox_html_document_head_start(const tbox_html_token *token, bool after_head) {
    static const char *const names[] = { "base", "link", "meta", "script", "style", "template", "title", "noscript" };
    size_t count = after_head ? 6 : sizeof(names) / sizeof(names[0]);
    for (size_t i = 0; i < count; i++)
        if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, names[i])) return true;
    return false;
}

/* Document wrappers have explicit states; fragment parsing never calls
 * this dispatcher. Returning true hands the token to shared construction,
 * including EOF once all implicit wrappers have been created. */
bool tbox_html_tree_builder_document_token(tbox_html_tree_builder *builder, tbox_html_token *token) {
    for (;;) {
        if (builder->redirect_to_head) {
            if (tbox_html_tree_builder_top(builder) != builder->head && token->type != TBOX_HTML_TOKEN_EOF) return true;
            tbox_html_tree_builder_pop_to(builder, 2); /* document, html */
            builder->redirect_to_head = false;
        }
        if (token->type == TBOX_HTML_TOKEN_DOCTYPE && builder->mode != TBOX_HTML_INITIAL) return false;
        if (builder->html != NULL && tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "html")) {
            tbox_html_document_merge(builder, builder->html, token);
            return false;
        }
        if (builder->body != NULL && tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "body")) {
            tbox_html_document_merge(builder, builder->body, token);
            return false;
        }
        switch (builder->mode) {
        case TBOX_HTML_INITIAL:
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, NULL);
                if (token->text.size == 0) return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT) return true;
            builder->mode = TBOX_HTML_BEFORE_HTML;
            if (token->type == TBOX_HTML_TOKEN_DOCTYPE) {
                builder->document->compat_mode = tbox_html_doctype_mode(token);
                return true;
            }
            builder->document->compat_mode = TBOX_HTML_QUIRKS;
            break;
        case TBOX_HTML_BEFORE_HTML:
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, NULL);
                if (token->text.size == 0) return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT) return true;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "html")) {
                tbox_html_tree_builder_start(builder, token);
                builder->html = tbox_html_tree_builder_top(builder);
                builder->mode = TBOX_HTML_BEFORE_HEAD;
                return false;
            }
            if (token->type == TBOX_HTML_TOKEN_END_TAG &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "head") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "body") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "html") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "br")) return false;
            builder->html = tbox_html_document_implicit(builder, "html");
            builder->mode = TBOX_HTML_BEFORE_HEAD;
            break;
        case TBOX_HTML_BEFORE_HEAD:
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, NULL);
                if (token->text.size == 0) return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT) return true;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "head")) {
                tbox_html_tree_builder_start(builder, token);
                builder->head = tbox_html_tree_builder_top(builder);
                builder->mode = TBOX_HTML_IN_HEAD;
                return false;
            }
            if (token->type == TBOX_HTML_TOKEN_END_TAG &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "head") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "body") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "html") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "br")) return false;
            builder->head = tbox_html_document_implicit(builder, "head");
            builder->mode = TBOX_HTML_IN_HEAD;
            break;
        case TBOX_HTML_IN_HEAD:
            if (tbox_html_tree_builder_top(builder) != builder->head) {
                if (token->type != TBOX_HTML_TOKEN_EOF) return true; /* raw text or a template subtree */
                tbox_html_tree_builder_pop_to(builder, 2);
                builder->mode = TBOX_HTML_AFTER_HEAD;
                break;
            }
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, builder->head);
                if (token->text.size == 0) return false;
            }
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "noscript")) {
                tbox_html_tree_builder_start(builder, token);
                builder->mode = TBOX_HTML_IN_HEAD_NOSCRIPT;
                return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT || tbox_html_document_head_start(token, false)) return true;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "head")) return false;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "head")) {
                tbox_html_tree_builder_pop_to(builder, 2);
                builder->mode = TBOX_HTML_AFTER_HEAD;
                return false;
            }
            if (token->type == TBOX_HTML_TOKEN_END_TAG &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "body") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "html") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "br")) return false;
            tbox_html_tree_builder_pop_to(builder, 2);
            builder->mode = TBOX_HTML_AFTER_HEAD;
            break;
        case TBOX_HTML_IN_HEAD_NOSCRIPT: {
            tbox_html_node *current = tbox_html_tree_builder_top(builder);
            /* A style/raw-text child retains the original insertion mode. */
            if (!tbox_html_tree_builder_tag(current, "noscript") && token->type != TBOX_HTML_TOKEN_EOF) return true;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "noscript")) {
                tbox_html_tree_builder_pop_to(builder, 3); /* document, html, head */
                builder->mode = TBOX_HTML_IN_HEAD;
                return false;
            }
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, current);
                if (token->text.size == 0) return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT ||
                tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "link") ||
                tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "meta") ||
                tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "style")) return true;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "head") ||
                tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "noscript") ||
                (token->type == TBOX_HTML_TOKEN_END_TAG && !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "br"))) return false;
            tbox_html_tree_builder_pop_to(builder, 3);
            builder->mode = TBOX_HTML_IN_HEAD;
            break; /* reprocess body content or EOF in head */
        }
        case TBOX_HTML_AFTER_HEAD:
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, builder->html);
                if (token->text.size == 0) return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT) return true;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "body")) {
                tbox_html_tree_builder_start(builder, token);
                builder->body = tbox_html_tree_builder_top(builder);
                builder->mode = TBOX_HTML_IN_BODY;
                return false;
            }
            if (tbox_html_document_head_start(token, true)) {
                tbox_html_tree_builder_push(builder, builder->head);
                builder->redirect_to_head = true;
                return true;
            }
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "head")) return false;
            if (token->type == TBOX_HTML_TOKEN_END_TAG &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "body") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "html") &&
                !tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "br")) return false;
            builder->body = tbox_html_document_implicit(builder, "body");
            builder->mode = TBOX_HTML_IN_BODY;
            break;
        case TBOX_HTML_IN_BODY:
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_START_TAG, "head")) return false;
            if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "body") ||
                tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "html")) {
                if (!tbox_html_document_body_in_scope(builder)) return false;
                builder->mode = TBOX_HTML_AFTER_BODY;
                if (tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "body")) return false;
                break;
            }
            return true;
        case TBOX_HTML_AFTER_BODY:
        case TBOX_HTML_AFTER_HTML:
            tbox_html_document_decode(builder, token);
            if (token->type == TBOX_HTML_TOKEN_TEXT) {
                tbox_html_document_spaces(builder, token, tbox_html_tree_builder_top(builder));
                if (token->text.size == 0) return false;
            }
            if (token->type == TBOX_HTML_TOKEN_COMMENT) {
                tbox_html_node *comment = tbox_html_text_create(builder->document, token->text);
                comment->type = TBOX_HTML_NODE_COMMENT;
                tbox_html_node_append_child(builder->mode == TBOX_HTML_AFTER_BODY ? builder->html : builder->document->root, comment);
                return false;
            }
            if (token->type == TBOX_HTML_TOKEN_EOF) return true;
            if (builder->mode == TBOX_HTML_AFTER_BODY && tbox_html_document_token_tag(token, TBOX_HTML_TOKEN_END_TAG, "html")) {
                builder->mode = TBOX_HTML_AFTER_HTML;
                return false;
            }
            builder->mode = TBOX_HTML_IN_BODY;
            break;
        }
    }
}
