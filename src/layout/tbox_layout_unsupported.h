#ifndef TBOX_LAYOUT_UNSUPPORTED_H
#define TBOX_LAYOUT_UNSUPPORTED_H

#include <tbox/html_parser.h>

/* NULL for ordinary elements. Descendants of a placeholder have no UI. */
const char *tbox_layout_unsupported_message(const tbox_html_node *node);

#endif
