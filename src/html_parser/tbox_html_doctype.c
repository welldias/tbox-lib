#include "tbox_html_doctype.h"

#include "base/tbox_string.h"

static void tbox_html_doctype_spaces(const tbox_html_tokenizer *t, size_t *pos) {
    while (*pos < t->length && tbox_ascii_is_space(t->input[*pos])) (*pos)++;
}

/* Bogus DOCTYPE ignores bytes through the first '>', including quotes.
 * It must not itself set force-quirks: trailing junk after a complete
 * system identifier is an error that leaves that flag unchanged. */
static void tbox_html_doctype_bogus(tbox_html_tokenizer *t, size_t pos) {
    while (pos < t->length && t->input[pos] != '>') pos++;
    t->position = pos < t->length ? pos + 1 : pos;
}

static bool tbox_html_doctype_identifier(tbox_html_tokenizer *t, size_t *pos, tbox_string_view *identifier) {
    char quote = t->input[(*pos)++];
    size_t start = *pos;
    while (*pos < t->length && t->input[*pos] != quote && t->input[*pos] != '>') (*pos)++;
    *identifier = tbox_html_tokenizer_replace_nulls(t, start, *pos);
    if (*pos == t->length || t->input[*pos] == '>') return false;
    (*pos)++;
    return true;
}

void tbox_html_tokenizer_doctype(tbox_html_tokenizer *t, tbox_html_token *token, size_t pos) {
    *token = (tbox_html_token){ .type = TBOX_HTML_TOKEN_DOCTYPE };
    tbox_html_doctype_spaces(t, &pos);
    size_t start = pos;
    while (pos < t->length && !tbox_ascii_is_space(t->input[pos]) && t->input[pos] != '>') pos++;
    token->text = tbox_html_tokenizer_replace_nulls(t, start, pos);
    if (pos == start) token->force_quirks = true;
    tbox_html_doctype_spaces(t, &pos);
    if (pos == t->length) { token->force_quirks = true; t->position = pos; return; }
    if (t->input[pos] == '>') { t->position = pos + 1; return; }

    bool public_keyword = false;
    if (t->length - pos >= 6) {
        tbox_string_view keyword = tbox_string_view_make(t->input + pos, 6);
        public_keyword = tbox_string_view_equal_ascii_ci(keyword, tbox_string_view_from_cstr("PUBLIC"));
        if (!public_keyword && !tbox_string_view_equal_ascii_ci(keyword, tbox_string_view_from_cstr("SYSTEM"))) {
            token->force_quirks = true;
            tbox_html_doctype_bogus(t, pos);
            return;
        }
    } else {
        token->force_quirks = true;
        tbox_html_doctype_bogus(t, pos);
        return;
    }
    pos += 6;
    tbox_html_doctype_spaces(t, &pos);
    if (pos == t->length || (t->input[pos] != '\'' && t->input[pos] != '"')) {
        token->force_quirks = true;
        tbox_html_doctype_bogus(t, pos);
        return;
    }
    if (public_keyword) {
        token->public_identifier_present = true;
        if (!tbox_html_doctype_identifier(t, &pos, &token->public_identifier)) {
            token->force_quirks = true;
            t->position = pos < t->length ? pos + 1 : pos;
            return;
        }
        tbox_html_doctype_spaces(t, &pos);
        if (pos < t->length && t->input[pos] == '>') { t->position = pos + 1; return; }
        if (pos == t->length || (t->input[pos] != '\'' && t->input[pos] != '"')) {
            token->force_quirks = true;
            tbox_html_doctype_bogus(t, pos);
            return;
        }
    }
    token->system_identifier_present = true;
    if (!tbox_html_doctype_identifier(t, &pos, &token->system_identifier)) {
        token->force_quirks = true;
        t->position = pos < t->length ? pos + 1 : pos;
        return;
    }
    tbox_html_doctype_spaces(t, &pos);
    if (pos == t->length) token->force_quirks = true;
    tbox_html_doctype_bogus(t, pos);
}

static bool tbox_html_doctype_equal(tbox_string_view identifier, const char *literal) {
    return tbox_string_view_equal_ascii_ci(identifier, tbox_string_view_from_cstr(literal));
}

static bool tbox_html_doctype_prefix(tbox_string_view identifier, const char *literal) {
    tbox_string_view prefix = tbox_string_view_from_cstr(literal);
    return identifier.size >= prefix.size && tbox_string_view_equal_ascii_ci(tbox_string_view_make(identifier.data, prefix.size), prefix);
}

tbox_html_compat_mode tbox_html_doctype_mode(const tbox_html_token *token) {
    /* HTML Living Standard, initial insertion mode (2026-12-03).
     * These legacy identifiers are data, not a list of supported elements. */
    static const char *const quirks_prefixes[] = {
        "+//Silmaril//dtd html Pro v0r11 19970101//",
        "-//AS//DTD HTML 3.0 asWedit + extensions//",
        "-//AdvaSoft Ltd//DTD HTML 3.0 asWedit + extensions//",
        "-//IETF//DTD HTML 2.0 Level 1//",
        "-//IETF//DTD HTML 2.0 Level 2//",
        "-//IETF//DTD HTML 2.0 Strict Level 1//",
        "-//IETF//DTD HTML 2.0 Strict Level 2//",
        "-//IETF//DTD HTML 2.0 Strict//",
        "-//IETF//DTD HTML 2.0//",
        "-//IETF//DTD HTML 2.1E//",
        "-//IETF//DTD HTML 3.0//",
        "-//IETF//DTD HTML 3.2 Final//",
        "-//IETF//DTD HTML 3.2//",
        "-//IETF//DTD HTML 3//",
        "-//IETF//DTD HTML Level 0//",
        "-//IETF//DTD HTML Level 1//",
        "-//IETF//DTD HTML Level 2//",
        "-//IETF//DTD HTML Level 3//",
        "-//IETF//DTD HTML Strict Level 0//",
        "-//IETF//DTD HTML Strict Level 1//",
        "-//IETF//DTD HTML Strict Level 2//",
        "-//IETF//DTD HTML Strict Level 3//",
        "-//IETF//DTD HTML Strict//",
        "-//IETF//DTD HTML//",
        "-//Metrius//DTD Metrius Presentational//",
        "-//Microsoft//DTD Internet Explorer 2.0 HTML Strict//",
        "-//Microsoft//DTD Internet Explorer 2.0 HTML//",
        "-//Microsoft//DTD Internet Explorer 2.0 Tables//",
        "-//Microsoft//DTD Internet Explorer 3.0 HTML Strict//",
        "-//Microsoft//DTD Internet Explorer 3.0 HTML//",
        "-//Microsoft//DTD Internet Explorer 3.0 Tables//",
        "-//Netscape Comm. Corp.//DTD HTML//",
        "-//Netscape Comm. Corp.//DTD Strict HTML//",
        "-//O'Reilly and Associates//DTD HTML 2.0//",
        "-//O'Reilly and Associates//DTD HTML Extended 1.0//",
        "-//O'Reilly and Associates//DTD HTML Extended Relaxed 1.0//",
        "-//SQ//DTD HTML 2.0 HoTMetaL + extensions//",
        "-//SoftQuad Software//DTD HoTMetaL PRO 6.0::19990601::extensions to HTML 4.0//",
        "-//SoftQuad//DTD HoTMetaL PRO 4.0::19971010::extensions to HTML 4.0//",
        "-//Spyglass//DTD HTML 2.0 Extended//",
        "-//Sun Microsystems Corp.//DTD HotJava HTML//",
        "-//Sun Microsystems Corp.//DTD HotJava Strict HTML//",
        "-//W3C//DTD HTML 3 1995-03-24//",
        "-//W3C//DTD HTML 3.2 Draft//",
        "-//W3C//DTD HTML 3.2 Final//",
        "-//W3C//DTD HTML 3.2//",
        "-//W3C//DTD HTML 3.2S Draft//",
        "-//W3C//DTD HTML 4.0 Frameset//",
        "-//W3C//DTD HTML 4.0 Transitional//",
        "-//W3C//DTD HTML Experimental 19960712//",
        "-//W3C//DTD HTML Experimental 970421//",
        "-//W3C//DTD W3 HTML//",
        "-//W3O//DTD W3 HTML 3.0//",
        "-//WebTechs//DTD Mozilla HTML 2.0//",
        "-//WebTechs//DTD Mozilla HTML//",
    };
    if (token->force_quirks || !tbox_html_doctype_equal(token->text, "html")) return TBOX_HTML_QUIRKS;
    tbox_string_view public_id = token->public_identifier;
    if (tbox_html_doctype_equal(public_id, "-//W3O//DTD W3 HTML Strict 3.0//EN//") ||
        tbox_html_doctype_equal(public_id, "-/W3C/DTD HTML 4.0 Transitional/EN") ||
        tbox_html_doctype_equal(public_id, "HTML") ||
        tbox_html_doctype_equal(token->system_identifier, "http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd")) return TBOX_HTML_QUIRKS;
    for (size_t i = 0; i < sizeof(quirks_prefixes) / sizeof(quirks_prefixes[0]); i++)
        if (tbox_html_doctype_prefix(public_id, quirks_prefixes[i])) return TBOX_HTML_QUIRKS;
    bool html4 = tbox_html_doctype_prefix(public_id, "-//W3C//DTD HTML 4.01 Frameset//") ||
                 tbox_html_doctype_prefix(public_id, "-//W3C//DTD HTML 4.01 Transitional//");
    if (html4 && (!token->system_identifier_present || token->system_identifier.size == 0)) return TBOX_HTML_QUIRKS;
    if (html4 || tbox_html_doctype_prefix(public_id, "-//W3C//DTD XHTML 1.0 Frameset//") ||
                 tbox_html_doctype_prefix(public_id, "-//W3C//DTD XHTML 1.0 Transitional//")) return TBOX_HTML_LIMITED_QUIRKS;
    return TBOX_HTML_NO_QUIRKS;
}
