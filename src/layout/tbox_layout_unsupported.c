#include "tbox_layout_internal.h"

/* Explicitly deferred HTML elements. These are presentation strings, never
 * DOM children: fallback content and resource URLs remain untouched. */
const char *tbox_layout_unsupported_message(const tbox_html_node *node) {
    if (node == NULL || node->type != TBOX_HTML_NODE_ELEMENT ||
        (node->element.tag_name.size != 5 && node->element.tag_name.size != 6))
        return NULL;
    static const struct {
        const char *tag;
        const char *message;
    } elements[] = {
        { "audio", "<audio> is not supported yet." },
        { "video", "<video> is not supported yet." },
        { "object", "<object> is not supported yet." },
        { "embed", "<embed> is not supported yet." },
        { "track", "<track> is not supported yet." },
    };
    for (size_t i = 0; i < sizeof(elements) / sizeof(elements[0]); i++)
        if (tbox_layout_tag(node, elements[i].tag))
            return elements[i].message;
    return NULL;
}
