#ifndef TBOX_HTML_DOCTYPE_H
#define TBOX_HTML_DOCTYPE_H

#include <tbox/html_parser.h>
#include "tbox_html_tokenizer.h"

void tbox_html_tokenizer_doctype(tbox_html_tokenizer *tokenizer, tbox_html_token *token, size_t after_keyword);
tbox_html_compat_mode tbox_html_doctype_mode(const tbox_html_token *token);

#endif
