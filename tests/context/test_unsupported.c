#include <string.h>
#include <tbox/tbox.h>

#include "base/tbox_string.h"
#include "context/tbox_context_internal.h"
#include "test_support.h"

static const tbox_layout_box *tbox_unsupported_box(const tbox_layout_box *box, const tbox_html_node *node) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node == node) return box;
        const tbox_layout_box *found = tbox_unsupported_box(box->first_child, node);
        if (found != NULL) return found;
    }
    return NULL;
}

int tbox_test_unsupported_run(tbox_font_face_cache *fonts) {
    int failures = 0;
    const char *html = "<body><audio id='a' src='missing.wav'>Audio fallback</audio>"
        "<video id='v' src='missing.webm'><track src='missing.vtt'>Video fallback</video>"
        "<object id='o' data='missing.html'><p id='fallback' style='position:absolute'>Fallback</p><button id='inactive'>Hidden button</button></object>"
        "<embed id='e' src='missing.pdf'><track id='t' src='missing.vtt'>"
        "<audio id='hidden' hidden></audio><video id='none'></video>"
        "<p>Before <object id='inline'>Fallback</object> after</p></body>";
    const char *css = "body{margin:0}#none{display:none}#a{display:block;width:320px}"
        "#v{display:grid;width:320px}#o{display:flex;width:320px}#inline{display:inline}";
    tbox_context *ctx = tbox_context_open(html, strlen(html), css, strlen(css), fonts, NULL);
    TBOX_TEST_REQUIRE(ctx != NULL);
    uint64_t revision = tbox_html_document_revision(ctx->document);
    for (size_t frame = 0; frame < 2; frame++) {
        tbox_display_list list;
        tbox_context_run_frame(ctx, 800, 600, &list);
        static const struct { const char *id; const char *message; } cases[] = {
            { "#a", "<audio> is not supported yet." },
            { "#v", "<video> is not supported yet." },
            { "#o", "<object> is not supported yet." },
            { "#e", "<embed> is not supported yet." },
            { "#t", "<track> is not supported yet." },
            { "#inline", "<object> is not supported yet." },
        };
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            tbox_css_selector_node_set nodes = tbox_css_selector_select(tbox_html_document_root(ctx->document), cases[i].id, strlen(cases[i].id));
            TBOX_TEST_ASSERT(nodes.count == 1);
            const tbox_layout_box *box = nodes.count == 1 ? tbox_unsupported_box(ctx->root, nodes.items[0]) : NULL;
            TBOX_TEST_ASSERT(box != NULL);
            if (box != NULL) {
                char message[128];
                size_t length = 0;
                for (size_t r = 0; r < box->text_run_count; r++) {
                    tbox_string_view text = box->text_runs[r].text;
                    if (length + text.size + 1 >= sizeof(message)) break;
                    if (r != 0) message[length++] = ' ';
                    memcpy(message + length, text.data, text.size);
                    length += text.size;
                }
                message[length] = '\0';
                TBOX_TEST_ASSERT_MSG(strcmp(message, cases[i].message) == 0, cases[i].id);
                TBOX_TEST_ASSERT(box->border_box.width > 16 && box->border_box.height > 16);
                TBOX_TEST_ASSERT(box->first_child == NULL);
            }
            tbox_css_selector_node_set_destroy(&nodes);
        }
        const char *hidden_selector = "#hidden,#none,#fallback,#inactive";
        tbox_css_selector_node_set hidden = tbox_css_selector_select(tbox_html_document_root(ctx->document), hidden_selector, strlen(hidden_selector));
        TBOX_TEST_ASSERT(hidden.count == 4);
        for (size_t i = 0; i < hidden.count; i++) {
            TBOX_TEST_ASSERT(tbox_unsupported_box(ctx->root, hidden.items[i]) == NULL);
            TBOX_TEST_ASSERT(!tbox_context_focusable(ctx, hidden.items[i]));
        }
        tbox_css_selector_node_set_destroy(&hidden);
        TBOX_TEST_ASSERT(tbox_html_document_revision(ctx->document) == revision);
        for (size_t i = 0; i < list.count; i++)
            if (list.items[i].kind == TBOX_PAINT_TEXT_RUN) {
                TBOX_TEST_ASSERT(!tbox_string_view_equal_cstr(list.items[i].text, "Fallback"));
                TBOX_TEST_ASSERT(!tbox_string_view_equal_cstr(list.items[i].text, "Audio fallback"));
            }
    }
    tbox_context_close(ctx);
    return failures;
}
