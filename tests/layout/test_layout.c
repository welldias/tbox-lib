#include <tbox/layout.h>

#include <tbox/image.h>
#include <tbox/render.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/tbox_arena.h"
#include "font/tbox_font_measure.h"
#include "layout/tbox_layout_bidi.h"
#include "layout/tbox_layout_password.h"
#include "test_support.h"

/* baseline-alignment assertions below compare a run's rect.y
 * against a value computed independently in the test from
 * tbox_font_face_ascent/style->font_size -- both sides go through the same
 * double-precision arithmetic tbox_layout.c itself does, so exact equality
 * would normally hold, but a small epsilon avoids any brittleness from
 * operation-order/rounding differences between this file and
 * tbox_layout_build_line_runs's own expression. */
static bool tbox_test_double_approx_equal(double a, double b) {
    return fabs(a - b) < 1e-6;
}

static tbox_html_document *parse_html_cstr(const char *html) {
    return tbox_html_parse(html, strlen(html));
}

static tbox_css_stylesheet *parse_css_cstr(const char *css) {
    return tbox_css_parse(css, strlen(css));
}

/* Mirrors example/css_cascade_origins.c's / tests/font/test_font.c's
 * read_file() helper: reads the vendored LiberationSans-Regular.ttf into a
 * malloc'd buffer so the embedded font backend (no Fontconfig dependency)
 * can load it. */
static char *read_file(const char *path, size_t *out_size) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }

    long size = ftell(file);
    if (size < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }

    char *buffer = malloc((size_t)size);
    if (buffer == NULL) {
        fclose(file);
        return NULL;
    }

    size_t bytes_read = fread(buffer, 1, (size_t)size, file);
    fclose(file);
    if (bytes_read != (size_t)size) {
        free(buffer);
        return NULL;
    }

    *out_size = (size_t)size;
    return buffer;
}

#ifndef TBOX_TEST_LIBERATION_SANS_PATH
#define TBOX_TEST_LIBERATION_SANS_PATH "external/liberation-sans/LiberationSans-Regular.ttf"
#endif

#ifndef TBOX_TEST_ASSETS_DIR
#define TBOX_TEST_ASSETS_DIR "tests/assets"
#endif

static bool string_view_equal_cstr(tbox_string_view view, const char *cstr) {
    size_t len = strlen(cstr);
    return view.size == len && (len == 0 || memcmp(view.data, cstr, len) == 0);
}

static const tbox_layout_box *find_box_for_node(const tbox_layout_box *box, const tbox_html_node *node) {
    for (; box != NULL; box = box->next_sibling) {
        if (box->node == node)
            return box;
        const tbox_layout_box *child = find_box_for_node(box->first_child, node);
        if (child != NULL)
            return child;
    }
    return NULL;
}

/* Parsed tables contain an implicit tbody even when source omits it. */
static tbox_layout_box *first_table_row_box(const tbox_layout_box *table) {
    if (table == NULL) return NULL;
    for (tbox_layout_box *child = table->first_child; child != NULL; child = child->next_sibling) {
        if (child->node == NULL || child->node->type != TBOX_HTML_NODE_ELEMENT) continue;
        tbox_string_view tag = child->node->element.tag_name;
        if (string_view_equal_cstr(tag, "tr")) return child;
        if (string_view_equal_cstr(tag, "tbody") || string_view_equal_cstr(tag, "thead") || string_view_equal_cstr(tag, "tfoot")) {
            tbox_layout_box *row = first_table_row_box(child);
            if (row != NULL) return row;
        }
    }
    return NULL;
}

static const tbox_html_node *find_html_id(const tbox_html_node *node, const char *id) {
    for (; node != NULL; node = node->next_sibling) {
        if (node->type == TBOX_HTML_NODE_ELEMENT) {
            const tbox_html_attribute *attribute = tbox_html_node_get_attribute(node, tbox_string_view_make("id", 2));
            if (attribute != NULL && string_view_equal_cstr(attribute->value, id))
                return node;
        }
        const tbox_html_node *found = find_html_id(node->first_child, id);
        if (found != NULL)
            return found;
    }
    return NULL;
}

/*  (Tarefa 5): test-only resolver state/callback, same pattern as
 * tests/font/test_font.c's tbox_test_font_resolver_state/
 * tbox_test_font_resolver -- a plain local (stack) variable passed as
 * resolver_userdata, never a global/static mutable, per the project's "no
 * new global/static mutable state" rule. Always resolves to the same
 * vendored bytes already used by the rest of this file, no matter which
 * family/bold/italic is requested, and counts how many times it was
 * called -- used to prove (a) a declared `font-family` reaches
 * tbox_font_face_cache_get from the Layout Tree, and (b) a <p> with no
 * font-family at all never invokes the resolver (default/empty-family
 * fast path, untouched by v12). */
typedef struct tbox_test_layout_resolver_state {
    const void *font_data;
    size_t font_size;
    int calls;
} tbox_test_layout_resolver_state;

static bool tbox_test_layout_resolver(void *userdata, const tbox_font_query *query, const void **out_data, size_t *out_size, tbox_font_resolver_release_fn *out_release) {
    (void)query;
    (void)out_release;
    tbox_test_layout_resolver_state *state = userdata;
    state->calls++;
    *out_data = state->font_data;
    *out_size = state->font_size;
    return true;
}

int tbox_test_grid_run(tbox_font_face_cache *fonts);
int tbox_test_multicol_run(tbox_font_face_cache *fonts);
int tbox_test_flow_run(tbox_font_face_cache *fonts);
int tbox_test_inline_breaks_run(tbox_font_face_cache *fonts);
int tbox_test_positioned_run(tbox_font_face_cache *fonts);
int tbox_test_table_flow_run(tbox_font_face_cache *fonts);
int tbox_test_motion_layout_run(tbox_font_face_cache *fonts);
int tbox_test_inline_typography_run(tbox_font_face_cache *fonts);
int tbox_test_writing_mode_run(tbox_font_face_cache *fonts);

int tbox_test_layout_run(void) {
    int failures = 0;

    size_t font_size = 0;
    char *font_data  = read_file(TBOX_TEST_LIBERATION_SANS_PATH, &font_size);
    TBOX_TEST_ASSERT_MSG(font_data != NULL, "failed to read vendored LiberationSans-Regular.ttf");
    if (font_data == NULL) {
        return failures + 1;
    }

    /* tbox_layout_build now takes a tbox_font_face_cache, not a
     * single tbox_font_face -- both the "regular" and "bold" slots are built
     * from the SAME bytes here (this test never cares whether bold actually
     * *looks* different, only that it resolves to a DIFFERENT tbox_font_face
     * pointer than regular -- which the cache guarantees regardless of
     * whether the underlying bytes happen to be identical, since (bold,
     * size_px) is the cache key). */
    tbox_font_face_cache *fonts = tbox_font_face_cache_create(font_data, font_size, font_data, font_size, NULL, NULL, NULL);
    TBOX_TEST_ASSERT_MSG(fonts != NULL, "failed to create font face cache");
    if (fonts == NULL) {
        free(font_data);
        return failures + 1;
    }

    const tbox_font_face *regular_16 = tbox_font_face_cache_get(fonts, tbox_string_view_make(NULL, 0), false, false, 16.0);
    TBOX_TEST_ASSERT_MSG(regular_16 != NULL, "failed to resolve the regular 16px face");

    /* Password masking: one mark per codepoint, and the width the context
     * uses for the caret equals the measured width of the drawn mask. */
    if (regular_16 != NULL) {
        tbox_arena arena      = tbox_arena_create(0);
        tbox_string_view text = tbox_string_view_make("a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80", 10);
        tbox_string_view mask = tbox_layout_password_mask(&arena, regular_16, text);
        tbox_string_view mark = tbox_layout_password_glyph(regular_16);
        TBOX_TEST_ASSERT(mask.size == 4 * mark.size);
        double drawn = tbox_font_measure_text_spaced(regular_16, mask, 1.5);
        TBOX_TEST_ASSERT(tbox_layout_password_width(regular_16, text, 1.5) == drawn);
        TBOX_TEST_ASSERT(tbox_layout_password_width(regular_16, tbox_string_view_make("", 0), 1.5) == 0.0);
        tbox_arena_destroy(&arena);
    }

    /* 1: an explicit width/height in px is used as-is. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div>x</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("div { width: 200px; height: 100px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT(box->content_box.width == 200.0);
            TBOX_TEST_ASSERT(box->content_box.height == 100.0);
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 2: no `width` declared -> AUTO fills the containing block (the
     * viewport, for a root-level box). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div>x</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT(box->content_box.width == 800.0);
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 3: two sibling <div>s stack vertically -- the second's margin_box.y
     * equals the first's margin_box.height (no gap, no overlap). */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div><div class=\"b\">y</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { height: 30px; } .b { height: 40px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *first  = outer_box->first_child;
            const tbox_layout_box *second = outer_box->last_child;
            TBOX_TEST_ASSERT(first != NULL && second != NULL && first != second);
            if (first != NULL && second != NULL) {
                TBOX_TEST_ASSERT(second->margin_box.y == first->margin_box.height);
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 4: <h1>oi</h1>, short text that fits on one line -> exactly 1
     * text_run, content_box.height == that one line's height, text == "oi",
     * run->font is the regular 16px face (h1's own resolved style, no CSS
     * declared -> initial font-size/font-weight). */
    {
        tbox_html_document *doc    = parse_html_cstr("<h1>oi</h1>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "short text that fits on one line must produce exactly 1 text_run");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "oi"), "h1's single run should be \"oi\"");
                TBOX_TEST_ASSERT(box->text_runs[0].font == regular_16);
                TBOX_TEST_ASSERT(box->content_box.height == tbox_font_face_line_height(regular_16));
                TBOX_TEST_ASSERT(box->text_runs[0].rect.height == tbox_font_face_line_height(regular_16));
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 5: <p>oi mundo</p> inside a wider container -> content_box.width
     * follows the container's width, NOT a "fits the text" width, even
     * though the text is much shorter than 800px (the D4 rule). */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>oi mundo</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->content_box.width == 800.0, "text must never shrink the box's width");
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "\"oi mundo\" must fit on a single line at 800px");
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 6: <span>texto</span> is outside the fixed text-tag list -> the box
     * exists (a container), but text_run_count is 0 and text_runs is NULL --
     * the loose TEXT child is never shown. */
    {
        tbox_html_document *doc    = parse_html_cstr("<span>texto</span>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT(box->text_run_count == 0);
            TBOX_TEST_ASSERT(box->text_runs == NULL);
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 6b:  regression check -- a <div> with loose text inside still
     * gets zero text_runs (the fixed h1-h6/p tag list is unchanged; a <div>
     * never gets text-box treatment, no matter what's inside it). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div>texto solto</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 0, "a <div> with loose text must still produce zero text_runs");
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 7: display:none produces no box at all, and doesn't contribute height
     * to the parent's auto-height sum -- a parent with a display:none child
     * plus a normal child has the same auto-height as if the hidden one
     * weren't there. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"hidden\">a</div><div class=\"visible\">b</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = tbox_html_document_root(doc)->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".hidden { display: none; height: 500px; } .visible { height: 40px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            TBOX_TEST_ASSERT_MSG(outer_box->content_box.height == 40.0, "display:none child must not contribute to auto-height");
            TBOX_TEST_ASSERT(outer_box->first_child != NULL && outer_box->first_child == outer_box->last_child);
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 8: a container <div> with two <h1> children and no explicit height
     * gets content_box.height == the sum of both children's
     * margin_box.height (auto/shrink-to-fit). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><h1>a</h1><h1>b</h1></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        const tbox_html_node *div  = root->first_child;
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *box = tbox_layout_build(&arena, div, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT(box->first_child != NULL && box->last_child != NULL && box->first_child != box->last_child);
            if (box->first_child != NULL && box->last_child != NULL) {
                double expected = box->first_child->margin_box.height + box->last_child->margin_box.height;
                TBOX_TEST_ASSERT(box->content_box.height == expected);
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 9: text wider than the container wraps onto 2+ lines, each
     * at a strictly increasing y (real line breaking happened, not just one
     * overflowing line). */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>one two three four five six seven eight nine ten</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("p { width: 60px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count >= 2, "text much wider than a 60px container must wrap onto 2+ lines/runs");
            if (box->text_run_count >= 2) {
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].rect.y > box->text_runs[0].rect.y, "a later line's run must sit strictly below an earlier line's");
                TBOX_TEST_ASSERT(box->text_runs[0].rect.x == box->content_box.x);
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 10: box auto-height grows proportionally with the number of
     * lines: a <p> forced onto 3 lines is (roughly) 3x the height of the
     * same text on a single line, since every line here shares one face
     * (same font-size/weight throughout), so height == line_count *
     * line_height exactly. */
    {
        tbox_html_document *doc_one    = parse_html_cstr("<p>hi</p>");
        const tbox_html_node *root_one = tbox_html_document_root(doc_one);
        tbox_css_stylesheet *sheet_one = parse_css_cstr("");

        tbox_arena arena_one               = tbox_arena_create(0);
        tbox_css_cascade_source source_one = { sheet_one, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table_one         = tbox_style_resolve_tree(&arena_one, root_one, &source_one, 1);
        tbox_layout_box *box_one           = tbox_layout_build(&arena_one, root_one, &table_one, fonts, NULL, 800.0, 600.0);

        tbox_html_document *doc_three    = parse_html_cstr("<p>alpha beta gamma delta epsilon zeta eta theta</p>");
        const tbox_html_node *root_three = tbox_html_document_root(doc_three);
        tbox_css_stylesheet *sheet_three = parse_css_cstr("p { width: 70px; }");

        tbox_arena arena_three               = tbox_arena_create(0);
        tbox_css_cascade_source source_three = { sheet_three, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table_three         = tbox_style_resolve_tree(&arena_three, root_three, &source_three, 1);
        const tbox_layout_box *box_three     = tbox_layout_build(&arena_three, root_three, &table_three, fonts, NULL, 800.0, 600.0);

        TBOX_TEST_ASSERT(box_one != NULL && box_three != NULL);
        if (box_one != NULL && box_three != NULL) {
            TBOX_TEST_ASSERT(box_one->text_run_count == 1);
            TBOX_TEST_ASSERT_MSG(box_three->text_run_count >= 3, "test setup: 8 short words at 70px must wrap onto at least 3 lines");
            if (box_three->text_run_count >= 3) {
                double expected = (double)box_three->text_run_count * box_one->content_box.height;
                TBOX_TEST_ASSERT_MSG(box_three->content_box.height == expected, "auto-height must be exactly line_count * line_height when every line shares one face");
            }
        }

        tbox_arena_destroy(&arena_one);
        tbox_css_stylesheet_destroy(sheet_one);
        tbox_html_document_destroy(doc_one);
        tbox_arena_destroy(&arena_three);
        tbox_css_stylesheet_destroy(sheet_three);
        tbox_html_document_destroy(doc_three);
    }

    /* 11: a single word wider than the container's whole width
     * still yields exactly one run (no forced mid-word break), with
     * rect.width exceeding the available content width (visual overflow). */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>supercalifragilisticexpialidocious</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("p { width: 10px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "a single word alone on a line must never be split into multiple runs");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].rect.width > box->content_box.width, "an overlong single word must overflow the content box's width, not be broken mid-word");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "supercalifragilisticexpialidocious"), "the overlong word must be kept whole");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 12: a <p> with a <b> child produces (at least) two runs,
     * the plain-text run and the bold run, with DIFFERENT font pointers --
     * this is how <b> renders bold within an otherwise-regular <p>. `b` has
     * no default `display: inline` yet (no UA stylesheet until Tarefa 4),
     * so the test declares it explicitly, same as any other inline element
     * would need to at this tier. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>plain <b>bold</b></p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("b { display: inline; font-weight: bold; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "\"plain \" + \"bold\" must merge into exactly two runs (one per face) on one line");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "plain"), "the first run must be the plain-text word");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[1].text, "bold"), "the second run must be the bold word");
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].font != box->text_runs[1].font, "the bold run must resolve to a DIFFERENT face pointer than the plain run");
                TBOX_TEST_ASSERT(box->text_runs[0].font == regular_16);
                TBOX_TEST_ASSERT(box->text_runs[1].font == tbox_font_face_cache_get(fonts, tbox_string_view_make(NULL, 0), true, false, 16.0));
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 13: an <h1> with a larger declared font-size resolves to a
     * face whose measured width/line-height genuinely differ from a <p>'s
     * regular-size face -- proving font-size actually flows through to text
     * measurement (tbox_font_face_cache_get + tbox_font_measure_text), not
     * just sitting unused on the style struct. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><h1>Hi</h1><p>Hi</p></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("h1 { font-size: 32px; } p { font-size: 16px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            tbox_layout_box *h1_box = box->first_child;
            tbox_layout_box *p_box  = box->last_child;
            TBOX_TEST_ASSERT(h1_box != NULL && p_box != NULL && h1_box != p_box);
            if (h1_box != NULL && p_box != NULL) {
                TBOX_TEST_ASSERT(h1_box->text_run_count == 1 && p_box->text_run_count == 1);
                if (h1_box->text_run_count == 1 && p_box->text_run_count == 1) {
                    const tbox_font_face *h1_face = h1_box->text_runs[0].font;
                    const tbox_font_face *p_face  = p_box->text_runs[0].font;
                    TBOX_TEST_ASSERT_MSG(h1_face != p_face, "a 32px h1 and a 16px p must resolve to different face pointers");
                    TBOX_TEST_ASSERT_MSG(tbox_font_face_line_height(h1_face) > tbox_font_face_line_height(p_face), "the larger font-size must produce a taller line-height");
                    TBOX_TEST_ASSERT_MSG(tbox_font_measure_text(h1_face, tbox_string_view_make("Hi", 2)) > tbox_font_measure_text(p_face, tbox_string_view_make("Hi", 2)), "the same text must measure wider in the larger face");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 14: `border: 3px solid black` grows border_box 3px past
     * padding_box on every side, and (width: auto) shrinks content_width by
     * an extra 6px (2 * 3px) compared to the same element with no border. */
    {
        tbox_html_document *doc_border    = parse_html_cstr("<div>x</div>");
        const tbox_html_node *root_border = tbox_html_document_root(doc_border);
        tbox_css_stylesheet *sheet_border = parse_css_cstr("div { border: 3px solid black; }");

        tbox_arena arena_border               = tbox_arena_create(0);
        tbox_css_cascade_source source_border = { sheet_border, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table_border         = tbox_style_resolve_tree(&arena_border, root_border, &source_border, 1);
        const tbox_layout_box *box_border     = tbox_layout_build(&arena_border, root_border, &table_border, fonts, NULL, 800.0, 600.0);

        tbox_html_document *doc_plain    = parse_html_cstr("<div>x</div>");
        const tbox_html_node *root_plain = tbox_html_document_root(doc_plain);
        tbox_css_stylesheet *sheet_plain = parse_css_cstr("");

        tbox_arena arena_plain               = tbox_arena_create(0);
        tbox_css_cascade_source source_plain = { sheet_plain, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table_plain         = tbox_style_resolve_tree(&arena_plain, root_plain, &source_plain, 1);
        const tbox_layout_box *box_plain     = tbox_layout_build(&arena_plain, root_plain, &table_plain, fonts, NULL, 800.0, 600.0);

        TBOX_TEST_ASSERT(box_border != NULL && box_plain != NULL);
        if (box_border != NULL && box_plain != NULL) {
            TBOX_TEST_ASSERT_MSG(box_border->border_box.x == box_border->padding_box.x - 3.0, "left border must grow border_box 3px past padding_box");
            TBOX_TEST_ASSERT_MSG(box_border->border_box.y == box_border->padding_box.y - 3.0, "top border must grow border_box 3px past padding_box");
            TBOX_TEST_ASSERT_MSG(box_border->border_box.width == box_border->padding_box.width + 6.0, "border_box width must exceed padding_box width by 2*3px (left+right)");
            TBOX_TEST_ASSERT_MSG(box_border->border_box.height == box_border->padding_box.height + 6.0, "border_box height must exceed padding_box height by 2*3px (top+bottom)");
            TBOX_TEST_ASSERT_MSG(box_border->content_box.width == box_plain->content_box.width - 6.0, "width:auto must shrink content_width by an extra 2*border_width when bordered");
        }

        tbox_arena_destroy(&arena_border);
        tbox_css_stylesheet_destroy(sheet_border);
        tbox_html_document_destroy(doc_border);
        tbox_arena_destroy(&arena_plain);
        tbox_css_stylesheet_destroy(sheet_plain);
        tbox_html_document_destroy(doc_plain);
    }

    /* 15: no effective border (no `border` declared at all, or a
     * declared but unrecognized style like `wavy`) keeps the v0-v3
     * identity border_box == padding_box exactly. */
    {
        const char *cases[] = { "", "div { border: 5px wavy red; }" };
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            tbox_html_document *doc    = parse_html_cstr("<div>x</div>");
            const tbox_html_node *root = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet = parse_css_cstr(cases[i]);

            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

            const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(box != NULL);
            if (box != NULL) {
                TBOX_TEST_ASSERT_MSG(box->border_box.x == box->padding_box.x && box->border_box.y == box->padding_box.y && box->border_box.width == box->padding_box.width && box->border_box.height == box->padding_box.height, "no effective border (absent, or an unsupported border-style) must keep border_box == padding_box");
            }

            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    }

    /* 16: `position: relative; top: 10px; left: 5px;` shifts
     * content_box/padding_box/border_box/margin_box all by (5, 10) versus
     * the static position, but the NEXT sibling is positioned exactly as if
     * the shifted box hadn't moved (same cursor_y it would get without
     * `position: relative`). */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div><div class=\"b\">y</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { height: 30px; position: relative; top: 10px; left: 5px; } .b { height: 40px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *first  = outer_box->first_child;
            const tbox_layout_box *second = outer_box->last_child;
            TBOX_TEST_ASSERT(first != NULL && second != NULL && first != second);
            if (first != NULL && second != NULL) {
                TBOX_TEST_ASSERT_MSG(first->content_box.x == outer_box->content_box.x + 5.0, "left: 5px must shift content_box.x by +5");
                TBOX_TEST_ASSERT_MSG(first->content_box.y == outer_box->content_box.y + 10.0, "top: 10px must shift content_box.y by +10");
                TBOX_TEST_ASSERT_MSG(first->padding_box.x == outer_box->content_box.x + 5.0, "padding_box must shift by the same (5, 10)");
                TBOX_TEST_ASSERT_MSG(first->border_box.x == outer_box->content_box.x + 5.0, "border_box must shift by the same (5, 10)");
                TBOX_TEST_ASSERT_MSG(first->margin_box.x == outer_box->content_box.x + 5.0, "margin_box must shift by the same (5, 10)");
                TBOX_TEST_ASSERT_MSG(first->margin_box.y == outer_box->content_box.y + 10.0, "margin_box.y must shift by the same (5, 10)");
                /* the shift never pushes the next sibling: `second` lands at
                 * exactly the same y it would without `position: relative`
                 * (right after the first box's UNSHIFTED 30px height). */
                TBOX_TEST_ASSERT_MSG(second->margin_box.y == outer_box->content_box.y + 30.0, "position:relative must not move the next sibling's flow position");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 17: a child of a `position: relative` parent shifts along
     * automatically (it inherits the parent's offset via the parent's
     * already-shifted children_container, no separate offset propagation
     * needed). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div class=\"outer\"><div class=\"inner\">x</div></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(".outer { position: relative; top: 10px; left: 5px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.x == outer_box->content_box.x, "a child of a shifted parent must land inside the parent's already-shifted content box");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 18: `top: 20%` against a containing block with an
     * indefinite (AUTO) height must resolve to 0, not NaN/crash. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { position: relative; top: 20%; height: 10px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.y == outer_box->content_box.y, "top:20% against an AUTO-height container must resolve to 0, not NaN");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 19: two block siblings with margin-bottom:10px (first) /
     * margin-top:20px (second) collapse into a single 20px gap between the
     * end of the first's border_box and the start of the second's
     * border_box -- NOT the 30px sum v0-v3 produced. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div><div class=\"b\">y</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { height: 30px; margin: 0px 0px 10px 0px; } .b { height: 40px; margin: 20px 0px 0px 0px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            tbox_layout_box *first  = outer_box->first_child;
            tbox_layout_box *second = outer_box->last_child;
            TBOX_TEST_ASSERT(first != NULL && second != NULL && first != second);
            if (first != NULL && second != NULL) {
                double gap = second->border_box.y - (first->border_box.y + first->border_box.height);
                TBOX_TEST_ASSERT_MSG(gap == 20.0, "adjacent siblings' margins must collapse to max(10, 20) == 20, not sum to 30");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 20: opposite signs combine the positive and negative contributions,
     * leaving a 5px gap (10 + (-5)). */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div><div class=\"b\">y</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { height: 30px; margin: 0px 0px 10px 0px; } .b { height: 40px; margin: -5px 0px 0px 0px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            tbox_layout_box *first  = outer_box->first_child;
            tbox_layout_box *second = outer_box->last_child;
            TBOX_TEST_ASSERT(first != NULL && second != NULL && first != second);
            if (first != NULL && second != NULL) {
                double gap = second->border_box.y - (first->border_box.y + first->border_box.height);
                TBOX_TEST_ASSERT_MSG(gap == 5.0, "opposite signs combine their contributions (10 + -5 == 5)");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 21: the FIRST child of a parent never collapses its top
     * margin with anything, even a large one: it lands exactly
     * margin-top px below the parent's content box top. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { height: 10px; margin: 50px 0px 0px 0px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *first = outer_box->first_child;
            TBOX_TEST_ASSERT(first != NULL);
            if (first != NULL) {
                TBOX_TEST_ASSERT_MSG(first->border_box.y == outer_box->content_box.y + 50.0, "the first child's top margin must never collapse with anything, even a large one");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 22: `position: absolute` child of a `position: relative`
     * parent positions against the PARENT'S padding_box (not the viewport,
     * not the parent's content_box) -- see docs/dev/historico.md "Layout Tree --
     * containing block posicionado". The parent has non-zero padding so its
     * padding_box origin differs from both its content_box origin and
     * (0, 0), making this a discriminating test. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div class=\"outer\"><div class=\"inner\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".outer { position: relative; width: 300px; height: 200px; padding: 10px; } .inner { position: absolute; top: 5px; left: 7px; width: 50px; height: 20px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.x == outer_box->padding_box.x + 7.0, "absolute child must position against the parent's padding_box, not content_box/viewport");
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.y == outer_box->padding_box.y + 5.0, "absolute child's top must be measured from the parent's padding_box");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 23: `position: absolute` with NO positioned ancestor
     * positions against the viewport (the initial containing block), not
     * its immediate DOM parent -- even though that parent has a margin that
     * would shift its own content_box away from the viewport origin. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div class=\"outer\"><div class=\"inner\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".outer { width: 300px; height: 200px; margin: 0px 0px 0px 50px; } .inner { position: absolute; top: 15px; left: 20px; width: 50px; height: 10px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            TBOX_TEST_ASSERT_MSG(outer_box->content_box.x == 50.0, "test setup: outer's own content_box.x must be shifted by its 50px left margin");

            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.x == 20.0, "absolute with no positioned ancestor must position against the viewport (x=0+left), not the parent's shifted content_box");
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.y == 15.0, "same, vertically");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 24: `position: fixed` nested inside a `position: relative`
     * ancestor still positions against the viewport, ignoring that
     * ancestor entirely -- different from `absolute` (test 22 above). The
     * relative ancestor is shifted (left: 100px) so this is discriminating:
     * a bug that let FIXED see the relative ancestor as its containing
     * block would land the fixed child 100px further right than expected. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div class=\"outer\"><div class=\"inner\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".outer { position: relative; left: 100px; width: 300px; height: 200px; } .inner { position: fixed; top: 15px; left: 20px; width: 50px; height: 10px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            TBOX_TEST_ASSERT_MSG(outer_box->content_box.x == 100.0, "test setup: outer's relative shift must land it at x=100");

            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.x == 20.0, "fixed must ignore the relative ancestor and position against the viewport (x=0+left)");
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.y == 15.0, "same, vertically");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 25: `position: sticky` stays at its normal-flow position in the
     * Layout Tree -- unlike `relative`, its offsets are thresholds applied
     * by Context against the scrollport (tbox_context_apply_sticky), not a
     * shift. So it sits exactly where relative's box would be without the
     * (5, 10) offsets. */
    {
        tbox_html_document *doc_relative     = parse_html_cstr("<div><div class=\"a\">x</div></div>");
        const tbox_html_node *root_relative  = tbox_html_document_root(doc_relative);
        const tbox_html_node *outer_relative = root_relative->first_child;
        tbox_css_stylesheet *sheet_relative  = parse_css_cstr(".a { height: 30px; width: 40px; position: relative; top: 10px; left: 5px; }");

        tbox_arena arena_relative                 = tbox_arena_create(0);
        tbox_css_cascade_source source_relative   = { sheet_relative, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table_relative           = tbox_style_resolve_tree(&arena_relative, root_relative, &source_relative, 1);
        const tbox_layout_box *outer_box_relative = tbox_layout_build(&arena_relative, outer_relative, &table_relative, fonts, NULL, 800.0, 600.0);

        tbox_html_document *doc_sticky     = parse_html_cstr("<div><div class=\"a\">x</div></div>");
        const tbox_html_node *root_sticky  = tbox_html_document_root(doc_sticky);
        const tbox_html_node *outer_sticky = root_sticky->first_child;
        tbox_css_stylesheet *sheet_sticky  = parse_css_cstr(".a { height: 30px; width: 40px; position: sticky; top: 10px; left: 5px; }");

        tbox_arena arena_sticky                 = tbox_arena_create(0);
        tbox_css_cascade_source source_sticky   = { sheet_sticky, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table_sticky           = tbox_style_resolve_tree(&arena_sticky, root_sticky, &source_sticky, 1);
        const tbox_layout_box *outer_box_sticky = tbox_layout_build(&arena_sticky, outer_sticky, &table_sticky, fonts, NULL, 800.0, 600.0);

        TBOX_TEST_ASSERT(outer_box_relative != NULL && outer_box_sticky != NULL);
        if (outer_box_relative != NULL && outer_box_sticky != NULL) {
            const tbox_layout_box *relative_box = outer_box_relative->first_child;
            const tbox_layout_box *sticky_box   = outer_box_sticky->first_child;
            TBOX_TEST_ASSERT(relative_box != NULL && sticky_box != NULL);
            if (relative_box != NULL && sticky_box != NULL) {
                TBOX_TEST_ASSERT_MSG(relative_box->content_box.x == sticky_box->content_box.x + 5.0 && relative_box->content_box.y == sticky_box->content_box.y + 10.0 && relative_box->content_box.width == sticky_box->content_box.width && relative_box->content_box.height == sticky_box->content_box.height, "sticky keeps its flow position, relative shifts by its offsets");
                TBOX_TEST_ASSERT(relative_box->border_box.x == sticky_box->border_box.x + 5.0 && relative_box->border_box.y == sticky_box->border_box.y + 10.0);
                TBOX_TEST_ASSERT(relative_box->margin_box.x == sticky_box->margin_box.x + 5.0 && relative_box->margin_box.y == sticky_box->margin_box.y + 10.0);
            }
        }

        tbox_arena_destroy(&arena_relative);
        tbox_css_stylesheet_destroy(sheet_relative);
        tbox_html_document_destroy(doc_relative);
        tbox_arena_destroy(&arena_sticky);
        tbox_css_stylesheet_destroy(sheet_sticky);
        tbox_html_document_destroy(doc_sticky);
    }

    /* 26: an `absolute`/`fixed` child does not add to the
     * parent's auto-height (its 500px height must NOT appear in the
     * parent's summed content_box.height), and does not participate in
     * margin collapsing with either flow sibling even though it sits
     * between them in document order -- the gap between the two flow
     * siblings must still collapse to max(10, 20) == 20, exactly as if the
     * out-of-flow sibling weren't there (see test 19). The out-of-flow
     * child must still be linked normally into first_child/next_sibling/
     * last_child. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div><div class=\"a\">x</div><div class=\"pos\">y</div><div class=\"b\">z</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root->first_child;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".a { height: 30px; margin: 0px 0px 10px 0px; } .pos { position: absolute; top: 0px; left: 0px; width: 20px; height: 500px; } .b { height: 40px; margin: 20px 0px 0px 0px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            TBOX_TEST_ASSERT_MSG(outer_box->content_box.height == 90.0, "a 500px absolute child must not inflate the parent's auto-height (30 + collapsed-20 + 40 == 90)");

            tbox_layout_box *a_box         = outer_box->first_child;
            const tbox_layout_box *pos_box = a_box != NULL ? a_box->next_sibling : NULL;
            tbox_layout_box *b_box         = outer_box->last_child;
            TBOX_TEST_ASSERT(a_box != NULL && pos_box != NULL && b_box != NULL && pos_box->next_sibling == b_box);
            if (a_box != NULL && b_box != NULL) {
                double gap = b_box->border_box.y - (a_box->border_box.y + a_box->border_box.height);
                TBOX_TEST_ASSERT_MSG(gap == 20.0, "the out-of-flow sibling between them must not disturb margin collapsing between the two flow siblings");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 27: `width: auto` on an `absolute` box fills the
     * containing block (minus its own margin/padding/border), rather than
     * shrinking to its content -- the documented CSS 10.3.7 simplification
     * (docs/dev/historico.md "Layout Tree -- geometria de absolute/fixed"). The
     * SAME box's `height: auto` comes out as the (unchanged since v0)
     * flow auto-height formula: the sum of every child box's margin_box
     * height -- docs/dev/historico.md documents content_height as "inalterado ...
     * AUTO continua sendo a soma dos filhos ... exatamente como hoje" for
     * absolute/fixed too -- only content_width reuses the flow AUTO formula
     * in a way that happens to fill rather than shrink.
     *
     *  update: `.inner`'s content is the loose TEXT "x" (no
     * ELEMENT child at all) -- pre-v14 this was silently ignored (the
     * fixed-text-tag debt this version fixes), so the auto-height sum came
     * out as 0 with zero children counted. Now "x" triggers exactly ONE
     * anonymous box (see tbox_layout_build_anonymous_box), so the sum is
     * that one box's own height (a single line at the default 16px face) --
     * proving the auto-height formula itself is unchanged, just now correctly
     * counting the anonymous box like any other child. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div class=\"outer\"><div class=\"inner\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".outer { position: relative; width: 300px; height: 200px; padding: 10px; } .inner { position: absolute; top: 0px; left: 0px; width: auto; height: auto; margin: 5px; padding: 3px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                /* width:auto without both left and right is shrink-to-fit
                 * (CSS2.1 10.3.7): the max-content of "x", well under the
                 * 304px the containing block would leave. */
                TBOX_TEST_ASSERT_MSG(fabs(inner_box->content_box.width - tbox_font_measure_text(regular_16, (tbox_string_view){ "x", 1 })) < 0.5, "width:auto on an absolute box with only left must shrink to its content");
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.height == tbox_font_face_line_height(regular_16), "height:auto must now sum in the anonymous box built for the loose \"x\" text -- a single line at the default face");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 28: all-auto insets use the block flow's static position, at the
     * content edge rather than the positioned ancestor's padding edge. */
    {
        tbox_html_document *doc     = parse_html_cstr("<div class=\"outer\"><div class=\"inner\">x</div></div>");
        const tbox_html_node *root  = tbox_html_document_root(doc);
        const tbox_html_node *outer = root;
        tbox_css_stylesheet *sheet  = parse_css_cstr(".outer { position: relative; width: 300px; height: 200px; padding: 10px; } .inner { position: absolute; width: 50px; height: 20px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *outer_box = tbox_layout_build(&arena, outer, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(outer_box != NULL);
        if (outer_box != NULL) {
            const tbox_layout_box *inner_box = outer_box->first_child;
            TBOX_TEST_ASSERT(inner_box != NULL);
            if (inner_box != NULL) {
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.x == outer_box->content_box.x, "all-AUTO horizontal insets use the content edge");
                TBOX_TEST_ASSERT_MSG(inner_box->content_box.y == outer_box->content_box.y, "all-AUTO vertical insets use the flow cursor");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 29: <ul><li>oi mundo</li></ul>: <li> is now on the fixed
     * text-tag list, so its box gets the same text-box treatment as a <p>
     * (see test 5). tbox_layout_push_list_marker now prepends the
     * bullet "•" (U+2022) as the FIRST word of this <li> (its direct parent
     * is <ul>), so the merged run (marker + "oi" + "mundo" all share the
     * <li>'s own face, so they land in a single run, same as before) is now
     * "• oi mundo", not "oi mundo" -- an intentional v8 behavior change, see
     * docs/dev/historico.md "v8 -- Layout Tree -- marcador de <li>". */
    {
        tbox_html_document *doc    = parse_html_cstr("<ul><li>oi mundo</li></ul>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; }") /* the marker as the first word */;

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *ul_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul_box != NULL);
        if (ul_box != NULL) {
            const tbox_layout_box *li_box = ul_box->first_child;
            TBOX_TEST_ASSERT_MSG(li_box != NULL, "<ul> must have the <li> as its first child box");
            if (li_box != NULL) {
                TBOX_TEST_ASSERT_MSG(li_box->node != NULL && string_view_equal_cstr(li_box->node->element.tag_name, "li"), "test setup: first child box must be the <li>");
                TBOX_TEST_ASSERT_MSG(li_box->text_run_count == 1, "<li> is on the fixed text-tag list now -- \"\xE2\x80\xA2 oi mundo\" must fit on a single run (marker + text share the same face)");
                if (li_box->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(li_box->text_runs[0].text, "\xE2\x80\xA2 oi mundo"), "the <li>'s run must be prefixed with the bullet marker ahead of its own text content");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 30: <ul><li>um</li><li>dois</li><li>três</li></ul>: three
     * sibling <li> boxes, each with its OWN text_run_count == 1 and its own
     * correct text -- not a single box with the three words concatenated.
     * each <li>'s single run is now prefixed with the bullet
     * marker (its direct parent is <ul>) ahead of its own word. */
    {
        tbox_html_document *doc    = parse_html_cstr("<ul><li>um</li><li>dois</li><li>três</li></ul>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; }") /* the marker as the first word */;

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *ul_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul_box != NULL);
        if (ul_box != NULL) {
            tbox_layout_box *first       = ul_box->first_child;
            tbox_layout_box *second      = first != NULL ? first->next_sibling : NULL;
            const tbox_layout_box *third = second != NULL ? second->next_sibling : NULL;
            TBOX_TEST_ASSERT_MSG(first != NULL && second != NULL && third != NULL, "<ul> must have three <li> sibling boxes");
            if (first != NULL && second != NULL && third != NULL) {
                TBOX_TEST_ASSERT(third->next_sibling == NULL);

                TBOX_TEST_ASSERT_MSG(first->text_run_count == 1, "first <li> must have its own single run");
                TBOX_TEST_ASSERT_MSG(second->text_run_count == 1, "second <li> must have its own single run");
                TBOX_TEST_ASSERT_MSG(third->text_run_count == 1, "third <li> must have its own single run");
                if (first->text_run_count == 1 && second->text_run_count == 1 && third->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(first->text_runs[0].text, "\xE2\x80\xA2 um"), "first <li>'s run must be prefixed with the bullet marker, and must not include the other items' words");
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(second->text_runs[0].text, "\xE2\x80\xA2 dois"), "second <li>'s text must be its own (with its own bullet), not concatenated");
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(third->text_runs[0].text, "\xE2\x80\xA2 três"), "third <li>'s text must be its own (with its own bullet), not concatenated");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 31:  regression -- <ul><li>texto</li></ul> with no CSS at all:
     * the <ul> box itself is still a plain container (text_run_count == 0,
     * same pattern as test 6's <span>) -- <ul> does NOT become a text tag,
     * only <li> does. */
    {
        tbox_html_document *doc    = parse_html_cstr("<ul><li>texto</li></ul>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; }") /* the marker as the first word */;

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *ul_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul_box != NULL);
        if (ul_box != NULL) {
            TBOX_TEST_ASSERT_MSG(ul_box->text_run_count == 0, "<ul> must not become a text tag just because Tarefa 1 added <li> to the list");
            TBOX_TEST_ASSERT(ul_box->text_runs == NULL);
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 32: <ul><li>um</li></ul>: the marker word ("•") and the
     * <li>'s own word ("um") share the exact same face (the <li>'s own,
     * since no CSS is declared) -- tbox_layout_build_line_runs only starts a
     * new run when the face changes, so in practice they land in a SINGLE
     * merged run, "\xE2\x80\xA2 um", not two separate text_runs. Verified
     * against the actual code behavior (not assumed) -- see the sibling
     * comment on test 29 above for the same reasoning applied there. */
    {
        tbox_html_document *doc    = parse_html_cstr("<ul><li>um</li></ul>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; }") /* the marker as the first word */;

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *ul_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul_box != NULL);
        if (ul_box != NULL) {
            const tbox_layout_box *li_box = ul_box->first_child;
            TBOX_TEST_ASSERT_MSG(li_box != NULL, "<ul> must have the <li> as its first child box");
            if (li_box != NULL) {
                TBOX_TEST_ASSERT_MSG(li_box->text_run_count == 1, "marker + \"um\" share the same face -- they must merge into a single run");
                if (li_box->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(li_box->text_runs[0].text, "\xE2\x80\xA2 um"), "the <li>'s only run must begin with the bullet marker, followed by its own text");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 33: <ol><li>um</li><li>dois</li><li>três</li></ol>: each
     * <li>'s marker is "N." where N counts <li> siblings of the same <ol> in
     * document order, 1-based, never restarting -- "1.", "2.", "3." in that
     * exact order. Same face-merging behavior as test 32 above, so each
     * <li> still produces a single run. */
    {
        tbox_html_document *doc    = parse_html_cstr("<ol><li>um</li><li>dois</li><li>três</li></ol>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; }") /* the marker as the first word */;

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *ol_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ol_box != NULL);
        if (ol_box != NULL) {
            tbox_layout_box *first       = ol_box->first_child;
            tbox_layout_box *second      = first != NULL ? first->next_sibling : NULL;
            const tbox_layout_box *third = second != NULL ? second->next_sibling : NULL;
            TBOX_TEST_ASSERT_MSG(first != NULL && second != NULL && third != NULL, "<ol> must have three <li> sibling boxes");
            if (first != NULL && second != NULL && third != NULL) {
                TBOX_TEST_ASSERT_MSG(first->text_run_count == 1 && second->text_run_count == 1 && third->text_run_count == 1, "each <ol> <li> must have its own single merged run");
                if (first->text_run_count == 1 && second->text_run_count == 1 && third->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(first->text_runs[0].text, "1. um"), "first <li> must be numbered \"1.\", not reset or skipped");
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(second->text_runs[0].text, "2. dois"), "second <li> must be numbered \"2.\", incrementing from the first");
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(third->text_runs[0].text, "3. três"), "third <li> must be numbered \"3.\", incrementing from the second");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* list-style-type picks the marker; the fourth <li> shows counters past
     * the first cycle (alpha) and multi-letter numerals (roman). */
    {
        static const struct {
            const char *css;
            const char *expected[4];
        } cases[] = {
            { "li { list-style-position: inside; } ol { list-style-type: lower-alpha; }",                                         { "a. x", "b. x", "c. x", "d. x" }                                         },
            { "li { list-style-position: inside; } ol { list-style-type: decimal-leading-zero; }",                                { "01. x", "02. x", "03. x", "04. x" }                                   },
            { "li { list-style-position: inside; } ol { list-style-type: lower-greek; }",                                       { "α. x", "β. x", "γ. x", "δ. x" }                                       },
            { "li { list-style-position: inside; } ol { list-style: upper-roman inside; }",                                       { "I. x", "II. x", "III. x", "IV. x" }                                     },
            { "li { list-style-position: inside; } ol { list-style-type: lower-roman; } li + li + li { list-style-type: none; }", { "i. x", "ii. x", "x", "x" }                                              },
            { "li { list-style-position: inside; } ol { list-style-type: disc; }",                                                { "\xE2\x80\xA2 x", "\xE2\x80\xA2 x", "\xE2\x80\xA2 x", "\xE2\x80\xA2 x" } },
            { "li { list-style-position: inside; } ol { list-style-type: decimal; list-style: square; }",                         { NULL, NULL, NULL, NULL }                                                 },
        };
        for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
            tbox_html_document *doc        = parse_html_cstr("<ol><li>x</li><li>x</li><li>x</li><li>x</li></ol>");
            const tbox_html_node *root     = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet     = parse_css_cstr(cases[c].css);
            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
            tbox_layout_box *ol_box        = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(ol_box != NULL);
            size_t i = 0;
            for (const tbox_layout_box *li = ol_box != NULL ? ol_box->first_child : NULL; li != NULL; li = li->next_sibling, i++) {
                TBOX_TEST_ASSERT(li->text_run_count == 1);
                if (li->text_run_count != 1)
                    continue;
                if (cases[c].expected[i] != NULL) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(li->text_runs[0].text, cases[c].expected[i]), cases[c].css);
                } else {
                    /* square: U+25AA when the face has it, else the bullet */
                    const char *square = tbox_font_face_has_glyph(li->text_runs[0].font, 0x25AA) ? "\xE2\x96\xAA x" : "\xE2\x80\xA2 x";
                    TBOX_TEST_ASSERT(string_view_equal_cstr(li->text_runs[0].text, square));
                }
            }
            TBOX_TEST_ASSERT(i == 4);
            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
        tbox_html_document *doc = parse_html_cstr("<ul><li>x</li><li>x</li></ul>");
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; } li:first-child { list-style-type: disclosure-open; } li:last-child { list-style-type: disclosure-closed; }");
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table = tbox_style_resolve_tree(&arena, tbox_html_document_root(doc), &source, 1);
        tbox_layout_box *ul = tbox_layout_build(&arena, tbox_html_document_root(doc), &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul != NULL && ul->first_child != NULL && ul->first_child->next_sibling != NULL);
        if (ul != NULL && ul->first_child != NULL && ul->first_child->next_sibling != NULL) {
            const tbox_layout_box *open = ul->first_child, *closed = open->next_sibling;
            TBOX_TEST_ASSERT(open->text_run_count > 0 && closed->text_run_count > 0);
            if (open->text_run_count > 0 && closed->text_run_count > 0) {
                const char *open_text = tbox_font_face_has_glyph(open->text_runs[0].font, 0x25BE) ? "▾ x" : "• x";
                const char *closed_text = tbox_font_face_has_glyph(closed->text_runs[0].font, 0x25B8) ? "▸ x" : "• x";
                TBOX_TEST_ASSERT(string_view_equal_cstr(open->text_runs[0].text, open_text));
                TBOX_TEST_ASSERT(string_view_equal_cstr(closed->text_runs[0].text, closed_text));
            }
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* text-transform rewrites the measured text; inline children inherit
     * it and can reset it. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>olá mundo <span>são paulo</span> <b>fim</b></p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { text-transform: uppercase; } span { display: inline; text-transform: capitalize; }"
                                                        " b { display: inline; text-transform: none; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL && box->text_run_count == 3);
        if (box != NULL && box->text_run_count == 3) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[0].text, "OLÁ MUNDO"));
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[1].text, "São Paulo"));
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[2].text, "fim"));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* word-break: break-all fills each line up to the width, breaking
     * inside words; without it the long word moves to its own line. */
    {
        for (int all = 0; all < 2; all++) {
            tbox_html_document *doc        = parse_html_cstr("<p>ab cdefghijklmnopqrstuvwxyz</p>");
            const tbox_html_node *root     = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet     = parse_css_cstr(all ? "p { width: 100px; word-break: break-all; }" : "p { width: 100px; }");
            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
            tbox_layout_box *box           = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(box != NULL && box->text_run_count >= 2);
            if (box != NULL && box->text_run_count >= 2) {
                const tbox_layout_text_run *first = &box->text_runs[0];
                if (!all) {
                    TBOX_TEST_ASSERT(string_view_equal_cstr(first->text, "ab"));
                } else {
                    TBOX_TEST_ASSERT(first->text.size > 3 && first->text.data[0] == 'a' && first->text.data[2] == ' ');
                    TBOX_TEST_ASSERT(first->rect.width <= 100.0);
                    size_t total = 0;
                    for (size_t r = 0; r < box->text_run_count; r++) {
                        TBOX_TEST_ASSERT(box->text_runs[r].rect.width <= 100.0);
                        total += box->text_runs[r].text.size;
                    }
                    TBOX_TEST_ASSERT(total == strlen("ab cdefghijklmnopqrstuvwxyz"));
                }
            }
            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    }

    /* white-space on an ordinary element: pre keeps spaces and breaks only
     * at newlines, pre-wrap also wraps at the width, pre-line collapses
     * spaces but keeps newlines, nowrap stays on one line. */
    {
        static const struct {
            const char *css;
            size_t runs;
            const char *first;
            const char *last;
        } cases[] = {
            { "p { white-space: pre; width: 60px; }",       2, "a  b   c",  "  d e"     },
            { "p { white-space: pre-line; width: 400px; }", 2, "a b c",     "d e"       },
            { "p { white-space: nowrap; width: 60px; }",    1, "a b c d e", "a b c d e" },
            { "p { white-space: pre-wrap; width: 400px; }", 2, "a  b   c",  "  d e"     },
        };
        for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
            tbox_html_document *doc        = parse_html_cstr("<p>a  b   c\n  d e</p>");
            const tbox_html_node *root     = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet     = parse_css_cstr(cases[c].css);
            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
            const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT_MSG(box != NULL && box->text_run_count == cases[c].runs, cases[c].css);
            if (box != NULL && box->text_run_count == cases[c].runs) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, cases[c].first), cases[c].css);
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[cases[c].runs - 1].text, cases[c].last), cases[c].css);
                if (cases[c].runs == 2)
                    TBOX_TEST_ASSERT(box->text_runs[1].rect.y > box->text_runs[0].rect.y);
            }
            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    }

    /* pre-wrap wraps at spaces inside a line, and the extra spaces of a gap
     * hang at the end of the broken line. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>aaaa   bbbb</p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { white-space: pre-wrap; width: 50px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL && box->text_run_count == 2);
        if (box != NULL && box->text_run_count == 2) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[0].text, "aaaa  "));
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[1].text, "bbbb"));
            TBOX_TEST_ASSERT(box->text_runs[1].rect.x == box->text_runs[0].rect.x);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Per-side borders offset the content box by each side's own width. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("div { width: 100px; height: 50px; border-style: solid; border-width: 1px 2px 3px 4px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT(box->content_box.x - box->border_box.x == 4.0);
            TBOX_TEST_ASSERT(box->content_box.y - box->border_box.y == 1.0);
            TBOX_TEST_ASSERT(box->border_box.width == 106.0 && box->border_box.height == 54.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A block child inside a paragraph-like text tag splits it: anonymous
     * boxes around the block (CSS 2.1 9.2.1.1). A list item with a nested
     * list keeps its marker in the first anonymous box; one that starts
     * with a block hangs the marker in its own runs. */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div><p id=\"p\">antes <span id=\"b\" class=\"b\">bloco</span> depois</p>"
            "<ul><li id=\"li\">Item<ul><li>sub</li></ul></li><li id=\"li2\"><p id=\"inner\">par</p></li></ul>"
            "<p id=\"plain\">so <span>texto</span></p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("span { display: inline; } .b { display: block; } p { width: 300px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);

        const tbox_layout_box *p = find_box_for_node(layout, find_html_id(root, "p"));
        TBOX_TEST_ASSERT(p != NULL && p->text_run_count == 0 && p->first_child != NULL);
        if (p != NULL && p->first_child != NULL) {
            const tbox_layout_box *before = p->first_child, *block = before->next_sibling;
            const tbox_layout_box *after  = block != NULL ? block->next_sibling : NULL;
            TBOX_TEST_ASSERT(before->node == NULL && before->text_run_count == 1 && string_view_equal_cstr(before->text_runs[0].text, "antes"));
            TBOX_TEST_ASSERT(block != NULL && block->node == find_html_id(root, "b") && block->border_box.y >= before->border_box.y + before->border_box.height);
            TBOX_TEST_ASSERT(after != NULL && after->node == NULL && after->text_run_count == 1 && string_view_equal_cstr(after->text_runs[0].text, "depois"));
            TBOX_TEST_ASSERT(after != NULL && after->border_box.y >= block->border_box.y + block->border_box.height);
        }

        const tbox_layout_box *li = find_box_for_node(layout, find_html_id(root, "li"));
        TBOX_TEST_ASSERT(li != NULL && li->first_child != NULL && li->first_child->node == NULL);
        if (li != NULL && li->first_child != NULL) {
            const tbox_layout_box *anon = li->first_child;
            TBOX_TEST_ASSERT(anon->text_run_count == 2 && string_view_equal_cstr(anon->text_runs[0].text, "Item") && anon->text_runs[1].rect.x < anon->content_box.x); /* "Item", hanging marker */
            TBOX_TEST_ASSERT(anon->next_sibling != NULL && anon->next_sibling->node != NULL); /* the nested <ul> */
        }
        const tbox_layout_box *li2 = find_box_for_node(layout, find_html_id(root, "li2"));
        TBOX_TEST_ASSERT(li2 != NULL && li2->text_run_count == 1 && li2->first_child != NULL && li2->first_child->node == find_html_id(root, "inner"));

        const tbox_layout_box *plain = find_box_for_node(layout, find_html_id(root, "plain"));
        TBOX_TEST_ASSERT(plain != NULL && plain->first_child == NULL && plain->text_run_count >= 1); /* still one inline context */
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* ::before/::after in layout: inline generated text joins the line
     * (with its own style), a block one splits a paragraph, and the
     * caller's DOM is left exactly as it was. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><p id=\"i\">meio</p><p id=\"b\">texto</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { width: 300px; } #i::before { content: \"[\"; color: red; } #i::after { content: \"]\"; }"
                                                        "#b::before { content: \"\"; display: block; height: 10px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_html_node *pi       = find_html_id(root, "i");
        const tbox_html_node *pb       = find_html_id(root, "b");
        const tbox_html_node *first_i  = pi->first_child, *last_i = pi->last_child;
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(pi->first_child == first_i && pi->last_child == last_i && first_i->next_sibling == NULL && first_i->prev_sibling == NULL);
        const tbox_layout_box *bi = find_box_for_node(layout, pi);
        TBOX_TEST_ASSERT(bi != NULL && bi->text_run_count == 3);
        if (bi != NULL && bi->text_run_count == 3) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(bi->text_runs[0].text, "[") && bi->text_runs[0].style->color.r == 255);
            TBOX_TEST_ASSERT(string_view_equal_cstr(bi->text_runs[1].text, "meio") && string_view_equal_cstr(bi->text_runs[2].text, "]"));
            TBOX_TEST_ASSERT(bi->text_runs[1].rect.x > bi->text_runs[0].rect.x); /* no space: glued */
        }
        const tbox_layout_box *bb = find_box_for_node(layout, pb);
        TBOX_TEST_ASSERT(bb != NULL && bb->first_child != NULL && bb->first_child->style->generated == 1);
        if (bb != NULL && bb->first_child != NULL) {
            TBOX_TEST_ASSERT(bb->first_child->border_box.height == 10.0);
            TBOX_TEST_ASSERT(bb->first_child->next_sibling != NULL && bb->first_child->next_sibling->node == NULL); /* anonymous "texto" */
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* font-size-adjust: the face is rescaled so its x-height is
     * adjust * font-size; `none` keeps the declared size. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><p id=\"a\">xxxx</p><p id=\"n\">xxxx</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { font-size: 20px; } #a { font-size-adjust: ex-height 0.7; } #n { font-size-adjust: none; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *a       = find_box_for_node(layout, find_html_id(root, "a"));
        const tbox_layout_box *n       = find_box_for_node(layout, find_html_id(root, "n"));
        TBOX_TEST_ASSERT(a != NULL && a->text_run_count == 1 && n != NULL && n->text_run_count == 1);
        if (a != NULL && a->text_run_count == 1 && n != NULL && n->text_run_count == 1) {
            double adjusted = tbox_font_face_x_height(a->text_runs[0].font), plain = tbox_font_face_x_height(n->text_runs[0].font);
            TBOX_TEST_ASSERT(plain > 0.0 && plain < 14.0);
            TBOX_TEST_ASSERT(fabs(adjusted - 14.0) < 0.75);
            TBOX_TEST_ASSERT(a->text_runs[0].rect.width > n->text_runs[0].rect.width);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* text-justify: none keeps justified lines at the start; line-break:
     * anywhere breaks inside words like break-all. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><p id=\"j\">aa bb cc dd ee ff gg hh ii jj</p><p id=\"a\">ab cdefghijklmnopqrstuvwxyz</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { width: 100px; } #j { text-align: justify; text-justify: none; } #a { line-break: anywhere; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *j       = find_box_for_node(layout, find_html_id(root, "j"));
        const tbox_layout_box *a       = find_box_for_node(layout, find_html_id(root, "a"));
        TBOX_TEST_ASSERT(j != NULL && j->text_run_count >= 2 && a != NULL && a->text_run_count >= 2);
        if (j != NULL && j->text_run_count >= 2)
            TBOX_TEST_ASSERT(j->text_runs[0].rect.x + j->text_runs[0].rect.width < j->content_box.x + j->content_box.width - 1.0);
        if (a != NULL && a->text_run_count >= 2)
            TBOX_TEST_ASSERT(a->text_runs[0].text.size > 3 && a->text_runs[0].rect.width <= 100.0);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* text-align: justify stretches every line but the last to the full
     * width; the last line stays left-aligned. Each line stays one run:
     * the widened gaps live in the glyph positions. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>aa bb cc dd ee ff gg hh ii jj</p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { width: 100px; text-align: justify; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL && box->text_run_count >= 2);
        if (box != NULL && box->text_run_count >= 2) {
            const tbox_layout_text_run *line = &box->text_runs[0];
            TBOX_TEST_ASSERT(line->glyph_count > 0 && line->text.size > 0 && line->glyphs[0].x == 0.0);
            if (line->glyph_count > 0) {
                const tbox_glyph *end_glyph = &line->glyphs[line->glyph_count - 1];
                TBOX_TEST_ASSERT(tbox_test_double_approx_equal(end_glyph->x + end_glyph->advance, line->rect.width));
            }
            double right      = box->content_box.x + box->content_box.width;
            double last_y     = box->text_runs[box->text_run_count - 1].rect.y;
            size_t full_lines = 0;
            for (size_t i = 0; i + 1 < box->text_run_count; i++) {
                const tbox_layout_text_run *run  = &box->text_runs[i];
                const tbox_layout_text_run *next = &box->text_runs[i + 1];
                if (next->rect.y != run->rect.y) {
                    TBOX_TEST_ASSERT(tbox_test_double_approx_equal(run->rect.x + run->rect.width, right));
                    full_lines++;
                }
            }
            TBOX_TEST_ASSERT(full_lines >= 1);
            const tbox_layout_text_run *last = &box->text_runs[box->text_run_count - 1];
            TBOX_TEST_ASSERT(last->rect.y == last_y && last->rect.x + last->rect.width < right - 1.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Anonymous text boxes inherit text properties from their container
     * (here text-transform and letter-spacing on the bare text next to an
     * inline element). */
    {
        tbox_html_document *doc        = parse_html_cstr("<div>abc <b>def</b></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("div { text-transform: uppercase; letter-spacing: 2px; } b { display: inline; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *anon    = box != NULL ? box->first_child : NULL;
        TBOX_TEST_ASSERT(anon != NULL && anon->node == NULL && anon->text_run_count == 2);
        if (anon != NULL && anon->text_run_count == 2) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(anon->text_runs[0].text, "ABC"));
            TBOX_TEST_ASSERT(string_view_equal_cstr(anon->text_runs[1].text, "DEF"));
            TBOX_TEST_ASSERT(anon->style->letter_spacing == 2.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* An absolute box with auto size stretches between left/right and
     * top/bottom. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><section></section></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("div { position: relative; width: 300px; height: 100px; }"
                                                        " section { position: absolute; inset: 10px 20px 30px 40px; padding: 5px; border: 1px solid; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *abs     = box != NULL ? box->first_child : NULL;
        TBOX_TEST_ASSERT(abs != NULL);
        if (abs != NULL) {
            TBOX_TEST_ASSERT(abs->border_box.x == box->padding_box.x + 40.0);
            TBOX_TEST_ASSERT(abs->border_box.y == box->padding_box.y + 10.0);
            TBOX_TEST_ASSERT(abs->border_box.width == 240.0);
            TBOX_TEST_ASSERT(abs->border_box.height == 60.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* inline elements nest to any depth, each keeping its own
     * style, and display:none inside an inline element hides its text. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>a <b>b <i>c</i><span>x</span></b></p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("b, i { display: inline; } b { font-weight: bold; }"
                                                        " i { font-size: 20px; } span { display: none; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL && box->text_run_count == 3);
        if (box != NULL && box->text_run_count == 3) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[1].text, "b"));
            TBOX_TEST_ASSERT(string_view_equal_cstr(box->text_runs[2].text, "c"));
            TBOX_TEST_ASSERT(box->text_runs[2].style->font_size == 20.0 && box->text_runs[2].style->font_weight_bold);
            TBOX_TEST_ASSERT(box->text_runs[1].style->font_size == 16.0 && box->text_runs[1].style->font_weight_bold);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* words from different nodes only get a space between them
     * when the source has whitespace there: "a<b>b</b>" touches, " c"
     * doesn't. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>a<b>b</b> c</p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("b { display: inline; font-weight: bold; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL && box->text_run_count == 3);
        if (box != NULL && box->text_run_count == 3) {
            const tbox_layout_text_run *r = box->text_runs;
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(r[1].rect.x, r[0].rect.x + r[0].rect.width));
            TBOX_TEST_ASSERT(r[2].rect.x > r[1].rect.x + r[1].rect.width + 1.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* an inline-block shrinks to its content, sits between the
     * surrounding words, shares their baseline and becomes a child box of
     * the text box. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p>ab <span>cd</span> ef</p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("span { display: inline-block; padding: 5px; border: 1px solid; margin: 0 3px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *ib      = box != NULL ? box->first_child : NULL;
        TBOX_TEST_ASSERT(box != NULL && box->text_run_count == 2 && ib != NULL && ib->parent == box);
        if (box != NULL && box->text_run_count == 2 && ib != NULL && ib->text_run_count == 1) {
            const tbox_layout_text_run *ab = &box->text_runs[0], *ef = &box->text_runs[1];
            const tbox_layout_text_run *cd = &ib->text_runs[0];
            double cd_width                = tbox_font_measure_text(cd->font, tbox_string_view_make("cd", 2));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(ib->border_box.width, cd_width + 12.0));
            TBOX_TEST_ASSERT(ib->margin_box.x > ab->rect.x + ab->rect.width);
            TBOX_TEST_ASSERT(ef->rect.x > ib->margin_box.x + ib->margin_box.width);
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(ib->border_box.x, ib->margin_box.x + 3.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(cd->rect.y + tbox_font_face_ascent(cd->font), ab->rect.y + tbox_font_face_ascent(ab->font)));
            TBOX_TEST_ASSERT(box->content_box.height >= ib->margin_box.height);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* loose inline-blocks in a block container go through the
     * anonymous box; a sized one keeps its size, wraps to the next line when
     * it doesn't fit, honours vertical-align: middle, and an auto-width one
     * is as wide as its widest block child but never wider than the line. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div>xx <em></em> <u><div id=a></div><div id=b></div></u> <s>word word word word word word word word word</s></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("div { width: 200px; } em, u, s { display: inline-block; }"
                                                        " em { width: 150px; height: 20px; vertical-align: middle; }"
                                                        " #a { width: 80px; height: 5px; } #b { width: 120px; height: 5px; } s { text-decoration: none; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *anon    = box != NULL ? box->first_child : NULL;
        const tbox_layout_box *em      = anon != NULL ? anon->first_child : NULL;
        const tbox_layout_box *u       = em != NULL ? em->next_sibling : NULL;
        const tbox_layout_box *s_box   = u != NULL ? u->next_sibling : NULL;
        TBOX_TEST_ASSERT(anon != NULL && anon->node == NULL && em != NULL && u != NULL && s_box != NULL);
        if (s_box != NULL) {
            TBOX_TEST_ASSERT(em->border_box.width == 150.0 && em->border_box.height == 20.0);
            TBOX_TEST_ASSERT(u->border_box.width == 120.0);
            TBOX_TEST_ASSERT(u->border_box.y > em->border_box.y + 10.0); /* wrapped below */
            const tbox_layout_box *s_text = s_box->first_child;
            TBOX_TEST_ASSERT(s_box->border_box.width <= 200.0 && s_text != NULL && s_text->text_run_count > 1);
            const tbox_layout_text_run *xx = &anon->text_runs[0];
            double center                  = em->border_box.y + em->border_box.height / 2.0;
            double baseline                = xx->rect.y + tbox_font_face_ascent(xx->font);
            TBOX_TEST_ASSERT(center < baseline && center > xx->rect.y);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* text-align centers a line holding only an inline-block. */
    {
        tbox_html_document *doc        = parse_html_cstr("<p><span></span></p>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { width: 300px; text-align: center; } span { display: inline-block; width: 100px; height: 10px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *ib      = box != NULL ? box->first_child : NULL;
        TBOX_TEST_ASSERT(ib != NULL);
        if (ib != NULL)
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(ib->border_box.x, box->content_box.x + 100.0));
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* flexbox. Each case lays out `html` against `css` in an
     * 800px viewport and checks the resulting geometry of the flex
     * container's children (found through the container, the first box
     * with node id "c"). */
    {
        static const struct {
            const char *html, *css;
            size_t children;
            double x[4], y[4], w[4], h[4]; /* border boxes relative to the container's content box; NAN-free: -1 = skip */
        } cases[] = {
            /* grow: basis 0, 1:2 */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; width: 300px; } i, b { display: block; flex-basis: 0; height: 10px; }"
                " i { flex-grow: 1; } b { flex-grow: 2; }",                                                    2, { 0, 100 },      { 0, 0 },       { 100, 200 },      { 10, 10 }     },
            /* shrink with a min-width that freezes the first item */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; width: 200px; } i, b { display: block; width: 150px; height: 10px; }"
                " i { min-width: 120px; }",                                                                    2, { 0, 120 },      { 0, 0 },       { 120, 80 },       { 10, 10 }     },
            /* gap + space-between, and align-items center in a definite height */
            { "<div id=c><i></i><b></b><u></u></div>",
             "#c { display: flex; width: 300px; height: 50px; gap: 10px; justify-content: space-between;"
                " align-items: center; } i, b, u { display: block; width: 20px; height: 10px; }",              3, { 0, 140, 280 }, { 20, 20, 20 }, { 20, 20, 20 },    { 10, 10, 10 } },
            /* stretch (default) fills the line; flex-end on one item */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; height: 40px; } i, b { display: block; width: 20px; }"
                " b { height: 10px; align-self: flex-end; }",                                                  2, { 0, 20 },       { 0, 30 },      { 20, 20 },        { 40, 10 }     },
            /* wrap: the third item starts a second line */
            { "<div id=c><i></i><b></b><u></u></div>",
             "#c { display: flex; flex-wrap: wrap; width: 300px; row-gap: 5px; }"
                " i, b, u { display: block; width: 120px; height: 10px; }",                                    3, { 0, 120, 0 },   { 0, 0, 15 },   { 120, 120, 120 }, { 10, 10, 10 } },
            /* column: stacking, stretch in width, auto container height */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; flex-direction: column; width: 100px; gap: 4px; }"
                " i, b { display: block; height: 10px; } b { height: 20px; }",                                 2, { 0, 0 },        { 0, 14 },      { 100, 100 },      { 10, 20 }     },
            /* column with a definite height grows its items */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; flex-direction: column; width: 100px; height: 100px; }"
                " i, b { display: block; flex: 1; }",                                                          2, { 0, 0 },        { 0, 50 },      { 100, 100 },      { 50, 50 }     },
            /* an auto margin pushes the rest to the end */
            { "<div id=c><i></i><b></b><u></u></div>",
             "#c { display: flex; width: 300px; } i, b, u { display: block; width: 20px; height: 10px; }"
                " b { margin-left: auto; }",                                                                   3, { 0, 260, 280 }, { 0, 0, 0 },    { 20, 20, 20 },    { 10, 10, 10 } },
            /* order and row-reverse: children follow order, placed from the right */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; flex-direction: row-reverse; width: 300px; }"
                " i, b { display: block; width: 20px; height: 10px; } i { order: 1; }",                        2, { 280, 260 },    { 0, 0 },       { 20, 20 },        { 10, 10 }     },
            /* an absolute child is not an item */
            { "<div id=c><i></i><b></b></div>",
             "#c { display: flex; position: relative; width: 300px; height: 30px; }"
                " i { display: block; width: 20px; height: 10px; }"
                " b { display: block; position: absolute; left: 50px; top: 5px; width: 10px; height: 10px; }", 2, { 0, 50 },       { 0, 5 },       { 20, 10 },        { 10, 10 }     },
        };
        for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
            tbox_html_document *doc        = parse_html_cstr(cases[c].html);
            const tbox_html_node *root     = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet     = parse_css_cstr(cases[c].css);
            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
            const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
            size_t i                       = 0;
            for (const tbox_layout_box *child = box != NULL ? box->first_child : NULL; child != NULL; child = child->next_sibling, i++) {
                if (i >= cases[c].children)
                    break;
                double x = child->border_box.x - box->content_box.x, y = child->border_box.y - box->content_box.y;
                char message[160];
                snprintf(message, sizeof(message), "case %zu child %zu: got %.2f %.2f %.2f %.2f", c, i, x, y, child->border_box.width, child->border_box.height);
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(x, cases[c].x[i]) && tbox_test_double_approx_equal(y, cases[c].y[i]) && tbox_test_double_approx_equal(child->border_box.width, cases[c].w[i]) && tbox_test_double_approx_equal(child->border_box.height, cases[c].h[i]), message);
            }
            TBOX_TEST_ASSERT_MSG(i == cases[c].children, cases[c].css);
            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    }

    /* an absolute descendant of a flex item resolves against the
     * right containing block whether the item is rebuilt in place (its
     * containing block is the flex container) or moved (the item itself
     * is positioned). */
    {
        tbox_html_document *doc        = parse_html_cstr("<div id=c><div id=a></div><div id=b><em></em></div><div id=r><em></em></div></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#c { display: flex; position: relative; width: 300px; height: 40px; padding: 5px; }"
                                                        " #a { width: 50px; } #b, #r { flex: 1; } #r { position: relative; }"
                                                        " em { display: block; position: absolute; left: 10px; top: 2px; width: 5px; height: 5px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *a       = box != NULL ? box->first_child : NULL;
        const tbox_layout_box *b       = a != NULL ? a->next_sibling : NULL;
        const tbox_layout_box *r       = b != NULL ? b->next_sibling : NULL;
        TBOX_TEST_ASSERT(r != NULL && b->first_child != NULL && r->first_child != NULL);
        if (r != NULL && b->first_child != NULL && r->first_child != NULL) {
            TBOX_TEST_ASSERT(b->first_child->border_box.x == box->padding_box.x + 10.0);
            TBOX_TEST_ASSERT(b->first_child->border_box.y == box->padding_box.y + 2.0);
            TBOX_TEST_ASSERT(r->first_child->border_box.x == r->padding_box.x + 10.0);
            TBOX_TEST_ASSERT(r->border_box.x == box->content_box.x + 175.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* loose text in a flex container is an anonymous item; a
     * nowrap row's auto height follows its tallest item; inline-flex
     * shrinks to its items and flows inside the line. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><div id=c>text <i></i></div><p>a <span><b></b><u></u></span> z</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#c { display: flex; width: 300px; } i { display: block; width: 30px; height: 40px; }"
                                                        " span { display: inline-flex; column-gap: 5px; } b, u { display: block; width: 10px; height: 10px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *body    = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *flex    = body != NULL ? body->first_child : NULL;
        const tbox_layout_box *p       = flex != NULL ? flex->next_sibling : NULL;
        TBOX_TEST_ASSERT(flex != NULL && p != NULL);
        if (flex != NULL && p != NULL) {
            const tbox_layout_box *text = flex->first_child;
            const tbox_layout_box *item = text != NULL ? text->next_sibling : NULL;
            TBOX_TEST_ASSERT(text != NULL && text->node == NULL && text->text_run_count == 1 && item != NULL);
            if (item != NULL) {
                TBOX_TEST_ASSERT(tbox_test_double_approx_equal(item->border_box.x, text->border_box.x + text->border_box.width));
                TBOX_TEST_ASSERT(flex->content_box.height == 40.0);
            }
            const tbox_layout_box *span = p->first_child;
            TBOX_TEST_ASSERT(span != NULL && span->border_box.width == 25.0);
            if (span != NULL && p->text_run_count == 2)
                TBOX_TEST_ASSERT(span->border_box.x > p->text_runs[0].rect.x + p->text_runs[0].rect.width && span->border_box.x < p->text_runs[1].rect.x);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* an <img> laid out as a box (display: block, a flex item) is
     * a replaced element sized from its image, with its own margins and
     * aspect ratio. */
    {
        tbox_image_cache *images = tbox_image_cache_create(TBOX_TEST_ASSETS_DIR);
        TBOX_TEST_ASSERT(images != NULL);
        if (images != NULL) {
            tbox_html_document *doc        = parse_html_cstr("<div><img id=a src=\"black.png\"><section><img id=b src=\"yellow.png\"><i></i></section></div>");
            const tbox_html_node *root     = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet     = parse_css_cstr("#a { display: block; } section { display: flex; width: 300px; align-items: flex-start; }"
                                                            " #b { height: 50px; margin-left: 10px; } i { display: block; flex: 1; height: 5px; }");
            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
            const tbox_layout_box *div     = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
            const tbox_layout_box *a       = div != NULL ? div->first_child : NULL;
            const tbox_layout_box *section = a != NULL ? a->next_sibling : NULL;
            const tbox_layout_box *b       = section != NULL ? section->first_child : NULL;
            const tbox_layout_box *i       = b != NULL ? b->next_sibling : NULL;
            TBOX_TEST_ASSERT(a != NULL && i != NULL);
            if (a != NULL && i != NULL) {
                TBOX_TEST_ASSERT(a->border_box.width == 200.0 && a->border_box.height == 200.0);
                TBOX_TEST_ASSERT(a->text_run_count == 1 && a->text_runs[0].image != NULL);
                TBOX_TEST_ASSERT(b->border_box.width == 50.0 && b->border_box.height == 50.0);
                TBOX_TEST_ASSERT(b->border_box.x == section->content_box.x + 10.0);
                TBOX_TEST_ASSERT(b->text_run_count == 1 && b->text_runs[0].rect.width == 50.0);
                TBOX_TEST_ASSERT(i->border_box.width == 240.0);
            }
            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
            tbox_image_cache_destroy(images);
        }
    }

    /* an absolute descendant of an inline-block resolves against
     * the positioned ancestor outside it, at the inline-block's final place;
     * a `middle` inline-block taller than the text grows its line. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><p>text <span><em></em></span></p><p>x <u></u> y</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("div { position: relative; width: 300px; padding: 3px; } p { margin: 0; }"
                                                        " span { display: inline-block; width: 40px; height: 10px; }"
                                                        " em { display: block; position: absolute; left: 7px; top: 4px; width: 2px; height: 2px; }"
                                                        " u { display: inline-block; width: 20px; height: 60px; vertical-align: middle; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *div     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *p1      = div != NULL ? div->first_child : NULL;
        const tbox_layout_box *p2      = p1 != NULL ? p1->next_sibling : NULL;
        const tbox_layout_box *span    = p1 != NULL ? p1->first_child : NULL;
        const tbox_layout_box *em      = span != NULL ? span->first_child : NULL;
        const tbox_layout_box *u       = p2 != NULL ? p2->first_child : NULL;
        TBOX_TEST_ASSERT(em != NULL && u != NULL);
        if (em != NULL && u != NULL) {
            TBOX_TEST_ASSERT(em->border_box.x == div->padding_box.x + 7.0);
            TBOX_TEST_ASSERT(em->border_box.y == div->padding_box.y + 4.0);
            TBOX_TEST_ASSERT(span->border_box.x > p1->content_box.x);
            TBOX_TEST_ASSERT(u->border_box.y >= p2->content_box.y - 0.001);
            TBOX_TEST_ASSERT(u->border_box.y + u->border_box.height <= p2->content_box.y + p2->content_box.height + 0.001);
            TBOX_TEST_ASSERT(p2->content_box.height >= 60.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* without a definite height, a column flex container still
     * flexes into its min-height, and a single-line row stretches and
     * centers within its min-height. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><section id=col><i></i><b></b></section><section id=row><i></i><u></u></section></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#col { display: flex; flex-direction: column; width: 100px; min-height: 200px; }"
                                                        " #col i { display: block; height: 20px; } #col b { display: block; flex: 1; }"
                                                        " #row { display: flex; min-height: 60px; } #row i { display: block; width: 10px; }"
                                                        " #row u { display: block; width: 10px; height: 20px; align-self: center; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *div     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *col     = div != NULL ? div->first_child : NULL;
        const tbox_layout_box *row     = col != NULL ? col->next_sibling : NULL;
        TBOX_TEST_ASSERT(col != NULL && row != NULL && col->first_child != NULL && row->first_child != NULL);
        if (col != NULL && row != NULL && col->first_child != NULL && row->first_child != NULL) {
            TBOX_TEST_ASSERT(col->content_box.height == 200.0);
            TBOX_TEST_ASSERT(col->first_child->next_sibling->border_box.height == 180.0);
            TBOX_TEST_ASSERT(row->content_box.height == 60.0);
            TBOX_TEST_ASSERT(row->first_child->border_box.height == 60.0);
            TBOX_TEST_ASSERT(row->first_child->next_sibling->border_box.y == row->content_box.y + 20.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* list-style-position: outside (the initial value) hangs the marker
     * left of the content box as a run of its own, while the text keeps
     * the whole line; inside makes it the first word. */
    {
        tbox_html_document *doc        = parse_html_cstr("<ul><li>oi mundo</li><li class=\"in\">oi mundo</li></ul>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("ul { padding: 0 0 0 40px; } .in { list-style-position: inside; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *ul_box  = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *outside = ul_box != NULL ? ul_box->first_child : NULL;
        const tbox_layout_box *inside  = outside != NULL ? outside->next_sibling : NULL;
        TBOX_TEST_ASSERT(outside != NULL && inside != NULL);
        if (outside != NULL && inside != NULL) {
            TBOX_TEST_ASSERT(outside->text_run_count == 2);
            if (outside->text_run_count == 2) {
                TBOX_TEST_ASSERT(string_view_equal_cstr(outside->text_runs[0].text, "oi mundo"));
                TBOX_TEST_ASSERT(outside->text_runs[0].rect.x == outside->content_box.x);
                TBOX_TEST_ASSERT(string_view_equal_cstr(outside->text_runs[1].text, "\xE2\x80\xA2"));
                TBOX_TEST_ASSERT(outside->text_runs[1].rect.x + outside->text_runs[1].rect.width < outside->content_box.x);
                TBOX_TEST_ASSERT(outside->text_runs[1].rect.y == outside->text_runs[0].rect.y);
            }
            TBOX_TEST_ASSERT(inside->text_run_count == 1 && string_view_equal_cstr(inside->text_runs[0].text, "\xE2\x80\xA2 oi mundo"));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Named, string and anonymous counter styles reach actual marker runs,
     * including an inherited custom type and a block-first list item. */
    {
        tbox_html_document *doc = parse_html_cstr("<ol><li>A</li><li class='in'>B</li><li class='block'><div>C</div></li><li class='string'>D</li><li class='anonymous'>E</li></ol>");
        tbox_css_stylesheet *sheet = parse_css_cstr("@counter-style custom { system:cyclic; symbols:'*' '+'; prefix:'['; suffix:'] '; } ol { padding-left:40px; list-style-type:custom; } .in { list-style-position:inside; } .string { list-style-type:'!'; } .anonymous { list-style-type:symbols(cyclic 'x' 'y'); }");
        tbox_arena arena = tbox_arena_create(0);
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *ol = tbox_layout_build(&arena, root, &table, fonts, NULL, 800, 600);
        TBOX_TEST_REQUIRE(ol != NULL && ol->first_child != NULL);
        const tbox_layout_box *li = ol->first_child;
        TBOX_TEST_REQUIRE(li->text_run_count == 2);
        TBOX_TEST_ASSERT(string_view_equal_cstr(li->text_runs[1].text, "[*] "));
        li = li->next_sibling;
        TBOX_TEST_REQUIRE(li != NULL && li->text_run_count == 1);
        TBOX_TEST_ASSERT(string_view_equal_cstr(li->text_runs[0].text, "[+] B"));
        li = li->next_sibling;
        TBOX_TEST_REQUIRE(li != NULL && li->first_child != NULL);
        TBOX_TEST_ASSERT(li->text_run_count == 1);
        if (li->text_run_count == 1)
            TBOX_TEST_ASSERT(string_view_equal_cstr(li->text_runs[0].text, "[*] "));
        li = li->next_sibling;
        TBOX_TEST_REQUIRE(li != NULL && li->text_run_count == 2);
        TBOX_TEST_ASSERT(string_view_equal_cstr(li->text_runs[1].text, "!"));
        li = li->next_sibling;
        TBOX_TEST_REQUIRE(li != NULL && li->text_run_count == 2);
        TBOX_TEST_ASSERT(string_view_equal_cstr(li->text_runs[1].text, "x "));
        tbox_arena_destroy(&arena); tbox_css_stylesheet_destroy(sheet); tbox_html_document_destroy(doc);
    }

    /* 34: <ul><li></li></ul>, an EMPTY <li>: intentional
     * behavior change from v7 -- an empty text-tag box used to have
     * word_count == 0 and thus text_run_count == 0 (the "no words at all"
     * path in tbox_layout_build_text_runs). Now the marker itself is a
     * word, so the <li> has word_count == 1 (just "•") and takes the normal
     * line-breaking path, producing text_run_count == 1 -- a single run
     * containing only the bullet. This matches a real browser (an empty
     * <li></li> still shows an empty bullet), and is NOT a bug to "fix" by
     * preserving the old text_run_count == 0. */
    {
        tbox_html_document *doc    = parse_html_cstr("<ul><li></li></ul>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *ul_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul_box != NULL);
        if (ul_box != NULL) {
            const tbox_layout_box *li_box = ul_box->first_child;
            TBOX_TEST_ASSERT_MSG(li_box != NULL, "<ul> must have the empty <li> as its first child box");
            if (li_box != NULL) {
                TBOX_TEST_ASSERT_MSG(li_box->text_run_count == 1, "an empty <li> inside <ul> must now have text_run_count == 1 (just the marker), not 0 like v7");
                if (li_box->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(li_box->text_runs[0].text, "\xE2\x80\xA2"), "the empty <li>'s only run must be the bare bullet marker, no trailing text");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 35:  regression -- <p>texto</p> continues with NO marker at
     * all: <li> is the only tag list_marker ever touches, so a <p> (also on
     * the fixed text-tag list, see tbox_layout_is_text_tag) must render its
     * text exactly as before, unprefixed. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>texto</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "<p>texto</p> must still produce a single run");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "texto"), " regression: <p> must never gain a list marker -- text must be exactly \"texto\"");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 36:  regression -- <h1>texto</h1> continues with NO marker,
     * same reasoning as test 35 above but for another fixed text tag. */
    {
        tbox_html_document *doc    = parse_html_cstr("<h1>texto</h1>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "<h1>texto</h1> must still produce a single run");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "texto"), " regression: <h1> must never gain a list marker -- text must be exactly \"texto\"");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 37:  regression -- <div><li>solto</li></div>: a <li> whose
     * DIRECT parent is neither <ul> nor <ol> (here, a <div>) must get NO
     * marker at all -- deliberate simplification documented in
     * docs/dev/historico.md's "v8 -- Escopo" (a loose/malformed <li> is not
     * treated as "always disc" the way real CSS does). The <li> itself is
     * still on the fixed text-tag list (tbox_layout_is_text_tag doesn't
     * care about the parent), so it still gets a text box -- just without a
     * marker prefix. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><li>solto</li></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            const tbox_layout_box *li_box = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(li_box != NULL, "<div> must have the <li> as its first child box");
            if (li_box != NULL) {
                TBOX_TEST_ASSERT_MSG(li_box->text_run_count == 1, "a loose <li> (parent isn't <ul>/<ol>) must still get a text box, just no marker");
                if (li_box->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(li_box->text_runs[0].text, "solto"), " regression: a <li> whose direct parent is not <ul>/<ol> must get NO marker prefix");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 38:  -- <p>um<br>dois</p>: the <br> forces a line break, so
     * "um" and "dois" land in two SEPARATE text_runs on two different lines
     * (different rect.y), not merged into one "um dois" run the way a plain
     * space between them would. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>um<br>dois</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "<br> must force \"um\"/\"dois\" onto two separate runs, not merge them into one");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "um"), "the first run must be \"um\"");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[1].text, "dois"), "the second run must be \"dois\"");
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].rect.y > box->text_runs[0].rect.y, "the run after <br> must sit on a strictly lower line");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 39:  -- <p>um<br><br>tres</p>: two CONSECUTIVE <br>s must
     * produce a genuine blank line between "um" and "tres" -- not just a
     * single line break. Since a blank line produces no run of its own (the
     * word range between the two hard breaks is empty), this is verified
     * indirectly: the gap between "um"'s and "tres"'s runs must be exactly
     * TWO line-heights (one line's worth for "um" itself, plus one full
     * blank line's worth), not one -- a bug collapsing "<br><br>" into a
     * single break would only advance by one line-height. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>um<br><br>tres</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "a blank line between two <br>s produces no run of its own -- only \"um\" and \"tres\" render");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "um"), "the first run must be \"um\"");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[1].text, "tres"), "the second run must be \"tres\"");
                double line_height = tbox_font_face_line_height(regular_16);
                double gap         = box->text_runs[1].rect.y - box->text_runs[0].rect.y;
                TBOX_TEST_ASSERT_MSG(gap == 2.0 * line_height, "\"<br><br>\" must occupy 3 lines total (um / blank / tres) -- a 2-line-height gap between \"um\" and \"tres\", not 1");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 40:  -- <p>x<br></p>: a <br> at the very END of the text, with
     * nothing after it, must NOT create a phantom blank final line -- just
     * one run, "x", and nothing else (the tbox_layout_break_lines
     * `line_start < word_count` guard). */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>x<br></p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "a trailing <br> with nothing after it must NOT create a phantom blank line/run");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "x"), "the only run must be \"x\"");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 41:  -- <pre>a    b</pre> (4 literal spaces between "a" and
     * "b"): <pre> must preserve internal whitespace verbatim -- the run's
     * text must contain all 4 spaces, not collapse them down to 1 the way
     * <p>/h1-h6/<li> already do (tbox_string_collapse_whitespace). Exact
     * string comparison, not a substring check. */
    {
        tbox_html_document *doc    = parse_html_cstr("<pre>a    b</pre>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "a single physical <pre> line with no '\\n' must produce exactly one run");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "a    b"), "<pre> must preserve all 4 internal spaces literally, not collapse them to 1");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 42:  -- <pre>linha um\nlinha dois</pre> (a literal '\n' in the
     * HTML source): the '\n' must split the text into two separate
     * runs/lines (different rect.y), each keeping its own internal space
     * ("linha um"/"linha dois" each still has one un-collapsed space of
     * their own) -- entirely without any <br>. */
    {
        tbox_html_document *doc    = parse_html_cstr("<pre>linha um\nlinha dois</pre>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "a literal '\\n' inside <pre> must split into two runs, without any <br>");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "linha um"), "the first line's run must be \"linha um\"");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[1].text, "linha dois"), "the second line's run must be \"linha dois\"");
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].rect.y > box->text_runs[0].rect.y, "the second physical line must sit strictly below the first");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 43:  -- a <pre> physical line far wider than the container's
     * available_width must NOT wrap (CSS `white-space: pre`, not
     * `pre-wrap`) -- exactly one run for that line, its rect.width
     * exceeding content_box.width, even though the line has plenty of
     * spaces a normal <p> would happily wrap on. Proof of the `no_wrap`
     * flag threaded into tbox_layout_break_lines. */
    {
        tbox_html_document *doc    = parse_html_cstr("<pre>linha muito comprida dentro do pre nao deveria quebrar</pre>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("pre { width: 10px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "a <pre> line, however wide, must never wrap onto more than one run/line");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].rect.width > box->content_box.width, "the overlong <pre> line must overflow the 10px content box rather than wrap");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "linha muito comprida dentro do pre nao deveria quebrar"), "the whole physical line must be kept intact, spaces and all");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 44:  -- <div style="text-align: center;"><p>oi</p></div>:
     * `text-align` is inheritable (Tarefa 1), so the <p> (no `text-align` of
     * its own) inherits CENTER from its parent <div>. The "oi" run's
     * rect.x must land to the RIGHT of where it would sit for `left` (i.e.
     * past the <p>'s own content_box.x), shifted by exactly
     * (available_width - line_width) / 2 -- derived here from the actually
     * measured word width and the <p>'s own resolved geometry, never a
     * hardcoded pixel number. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div style=\"text-align: center;\"><p>oi</p></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            tbox_layout_box *p_box = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(p_box != NULL, "<div> must have the <p> as its first child box");
            if (p_box != NULL) {
                TBOX_TEST_ASSERT_MSG(p_box->text_run_count == 1, "\"oi\" must fit on a single run/line");
                if (p_box->text_run_count == 1) {
                    double word_width      = tbox_font_measure_text(regular_16, tbox_string_view_make("oi", 2));
                    double available_width = p_box->content_box.width;
                    double expected_offset = (available_width - word_width) / 2.0;
                    TBOX_TEST_ASSERT_MSG(expected_offset > 0.0, "test setup: \"oi\" must be far narrower than the container for this to be a discriminating test");
                    double expected_x = p_box->content_box.x + expected_offset;
                    TBOX_TEST_ASSERT_MSG(p_box->text_runs[0].rect.x == expected_x, "inherited text-align: center must shift the run's rect.x by (available_width - line_width) / 2 past content_box.x");
                    TBOX_TEST_ASSERT_MSG(p_box->text_runs[0].rect.x > p_box->content_box.x, "the centered run must sit strictly to the right of where a left-aligned run would start");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 45:  regression -- <p>texto normal</p>, no <br>/text-align at
     * all: must render exactly as every prior version -- a single run,
     * rect.x == content_box.x (no accidental offset from the new
     * text-align post-processing step, since style->text_align defaults to
     * the initial LEFT and that branch is skipped entirely). */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>texto normal</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "\"texto normal\" must fit on a single run, unchanged from prior versions");
            if (box->text_run_count == 1) {
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "texto normal"), "the run's text must be exactly \"texto normal\"");
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].rect.x == box->content_box.x, "default (left) text-align must never offset rect.x");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 46:  regression -- <ul><li>item</li></ul>: the v8 list-marker
     * pipeline must be entirely unaffected by <pre>/<br>/text-align -- <li>
     * must not have accidentally fallen onto the <pre> (no-word-splitting)
     * code path just because both are on the fixed text-tag list now. */
    {
        tbox_html_document *doc    = parse_html_cstr("<ul><li>item</li></ul>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("li { list-style-position: inside; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *ul_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(ul_box != NULL);
        if (ul_box != NULL) {
            const tbox_layout_box *li_box = ul_box->first_child;
            TBOX_TEST_ASSERT_MSG(li_box != NULL, "<ul> must have the <li> as its first child box");
            if (li_box != NULL) {
                TBOX_TEST_ASSERT_MSG(li_box->text_run_count == 1, " regression: the v8 marker + text must still merge into a single run");
                if (li_box->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(li_box->text_runs[0].text, "\xE2\x80\xA2 item"), "the <li>'s run must still be prefixed with the bullet marker, unaffected by the <pre>/<br>/text-align changes");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 47:  (Tarefa 5) -- <p style="font-family: Verdana;">x</p>: the
     * style="" declared font-family must flow all the way through the
     * Layout Tree's tbox_font_face_cache_get calls (Tarefa 2's
     * style->font_family, threaded by this task) to the face actually
     * chosen for the run -- proven by identity against a direct
     * tbox_font_face_cache_get(fonts, "Verdana", false, 16.0) call using
     * the SAME cache. Needs its own cache (built with a test resolver, same
     * pattern as tests/font/test_font.c) since the shared `fonts` cache
     * above has resolver == NULL and would fail to resolve any non-empty
     * family. */
    {
        tbox_test_layout_resolver_state resolver_state = {
            .font_data = font_data,
            .font_size = font_size,
            .calls     = 0,
        };
        tbox_font_face_cache *family_fonts = tbox_font_face_cache_create(font_data, font_size, font_data, font_size, tbox_test_layout_resolver, &resolver_state, NULL);
        TBOX_TEST_ASSERT_MSG(family_fonts != NULL, "failed to create font face cache with test resolver");

        if (family_fonts != NULL) {
            tbox_html_document *doc    = parse_html_cstr("<p style=\"font-family: Verdana;\">x</p>");
            const tbox_html_node *root = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet = parse_css_cstr("");

            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

            const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, family_fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(box != NULL);
            if (box != NULL) {
                TBOX_TEST_ASSERT_MSG(box->text_run_count == 1, "\"x\" must fit on a single run");
                if (box->text_run_count == 1) {
                    const tbox_font_face *expected = tbox_font_face_cache_get(family_fonts, tbox_string_view_make("Verdana", strlen("Verdana")), false, false, 16.0);
                    TBOX_TEST_ASSERT_MSG(box->text_runs[0].font == expected, "the declared style=\"font-family: Verdana;\" must reach the face chosen by the Layout Tree");
                }
            }

            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);

            /* 48:  (Tarefa 5) regression -- a plain <p> with NO
             * font-family declared anywhere resolves style->font_family ==
             * "" (Tarefa 2), so tbox_font_face_cache_get must take the
             * default/empty-family fast path and never call the resolver at
             * all -- even on a cache that HAS a resolver configured (this
             * same family_fonts cache, used by test 47 above). Uses the
             * SAME resolver_state so the call count is directly comparable
             * -- it must still read exactly 1 (from test 47's single
             * resolve), not 2. */
            tbox_html_document *doc_plain    = parse_html_cstr("<p>x</p>");
            const tbox_html_node *root_plain = tbox_html_document_root(doc_plain);
            tbox_css_stylesheet *sheet_plain = parse_css_cstr("");

            tbox_arena arena_plain               = tbox_arena_create(0);
            tbox_css_cascade_source source_plain = { sheet_plain, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table_plain         = tbox_style_resolve_tree(&arena_plain, root_plain, &source_plain, 1);

            int calls_before = resolver_state.calls;

            const tbox_layout_box *box_plain = tbox_layout_build(&arena_plain, root_plain, &table_plain, family_fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(box_plain != NULL);
            if (box_plain != NULL) {
                TBOX_TEST_ASSERT_MSG(box_plain->text_run_count == 1, "\"x\" must fit on a single run");
                if (box_plain->text_run_count == 1) {
                    const tbox_font_face *default_regular_16 = tbox_font_face_cache_get(family_fonts, tbox_string_view_make(NULL, 0), false, false, 16.0);
                    TBOX_TEST_ASSERT_MSG(box_plain->text_runs[0].font == default_regular_16, "a <p> with no font-family declared must keep resolving the same default (empty-family) face");
                }
            }
            TBOX_TEST_ASSERT_MSG(resolver_state.calls == calls_before, "a <p> with no font-family declared must never invoke the resolver (default/empty-family fast path)");

            tbox_arena_destroy(&arena_plain);
            tbox_css_stylesheet_destroy(sheet_plain);
            tbox_html_document_destroy(doc_plain);

            tbox_font_face_cache_destroy(family_fonts);
        }
    }

    /* 49:  -- <p style="font-family: Verdana;"><i>italic</i> normal</p>:
     * font_italic reaches face selection -- the <i> run resolves to a
     * DIFFERENT face pointer than the plain run even though weight/size/
     * family are all identical (only italic differs). Needs its own
     * resolver-backed cache (same pattern as test 47) since the default
     * empty-family fast path deliberately ignores `italic` (see
     * tbox_font_face_cache_get's doc comment: the default family never had
     * an italic face of its own) -- a non-empty, shared font-family is
     * required to actually exercise the italic axis. */
    {
        tbox_test_layout_resolver_state resolver_state = {
            .font_data = font_data,
            .font_size = font_size,
            .calls     = 0,
        };
        tbox_font_face_cache *italic_fonts = tbox_font_face_cache_create(font_data, font_size, font_data, font_size, tbox_test_layout_resolver, &resolver_state, NULL);
        TBOX_TEST_ASSERT_MSG(italic_fonts != NULL, "failed to create font face cache with test resolver");

        if (italic_fonts != NULL) {
            tbox_html_document *doc    = parse_html_cstr("<p style=\"font-family: Verdana;\"><i>italic</i> normal</p>");
            const tbox_html_node *root = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet = parse_css_cstr("i { display: inline; font-style: italic; }");

            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

            const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, italic_fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(box != NULL);
            if (box != NULL) {
                TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "\"italic\" + \"normal\" must merge into exactly two runs (one per face) on one line");
                if (box->text_run_count == 2) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "italic"), "the first run must be the italic word");
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[1].text, "normal"), "the second run must be the plain word");
                    TBOX_TEST_ASSERT_MSG(box->text_runs[0].font != box->text_runs[1].font, "the <i> run must resolve to a DIFFERENT face pointer than the plain run, even with identical weight/size/family");

                    const tbox_font_face *expected_italic = tbox_font_face_cache_get(italic_fonts, tbox_string_view_make("Verdana", strlen("Verdana")), false, true, 16.0);
                    const tbox_font_face *expected_normal = tbox_font_face_cache_get(italic_fonts, tbox_string_view_make("Verdana", strlen("Verdana")), false, false, 16.0);
                    TBOX_TEST_ASSERT(box->text_runs[0].font == expected_italic);
                    TBOX_TEST_ASSERT(box->text_runs[1].font == expected_normal);
                }
            }

            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);

            tbox_font_face_cache_destroy(italic_fonts);
        }
    }

    /* 50:  -- <p>Normal <small>pequeno</small></p>: a run whose
     * face is SMALLER than the line's dominant face gets shifted DOWN by
     * exactly `line->ascent - tbox_font_face_ascent(small_face)` so its own
     * baseline lines up with the rest of the line instead of "floating"
     * high, aligned to the line's TOP like every run before v13. Declares
     * `font-size: 50%` directly (TASKS.md: fine to author this manually
     * instead of depending on the real UA stylesheet's `small { font-size:
     * 80%; }`, which Tarefa 5 owns) so this stays isolated from that other
     * task. Verified with the EXACT formula, not just "is different". */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>Normal <small>pequeno</small></p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("small { display: inline; font-size: 50%; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "\"Normal\" + \"pequeno\" must merge into exactly two runs (one per face) on one line");
            if (box->text_run_count == 2) {
                const tbox_font_face *small_face = tbox_font_face_cache_get(fonts, tbox_string_view_make(NULL, 0), false, false, 8.0);
                TBOX_TEST_ASSERT_MSG(small_face != NULL, "failed to resolve the 8px (50% of 16px) small face");
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].font == small_face, "the <small> run must resolve to the 50%-of-16px face");

                double ascent_normal = tbox_font_face_ascent(regular_16);
                double ascent_small  = tbox_font_face_ascent(small_face);
                TBOX_TEST_ASSERT_MSG(ascent_normal >= ascent_small, "a 16px face's ascent must be at least as large as an 8px face's -- otherwise this test's premise doesn't hold");
                double line_ascent = ascent_normal > ascent_small ? ascent_normal : ascent_small;

                double line_y            = box->content_box.y;
                double expected_normal_y = line_y + (line_ascent - ascent_normal);
                double expected_small_y  = line_y + (line_ascent - ascent_small);

                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(box->text_runs[0].rect.y, expected_normal_y), "the normal-size run's rect.y must equal line_y + (line->ascent - its own ascent)");
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(box->text_runs[1].rect.y, expected_small_y), "the <small> run's rect.y must equal line_y + (line->ascent - its own ascent)");
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].rect.y > box->text_runs[0].rect.y, "the smaller run must sit LOWER (larger rect.y) than the line's dominant baseline, not float at the line's top");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 51:  -- <p>Normal <sub>baixo</sub></p>: `vertical-align: sub`
     * adds `+ 0.15 * font_size` ON TOP OF baseline alignment. Declares ONLY
     * `vertical-align: sub` (no font-size change), so this run shares the
     * SAME face as the plain run -- isolating the sub/sup term from test
     * 50's face-size-driven baseline-alignment term (which is exactly 0
     * here, since both runs share one face/ascent): the ENTIRE rect.y
     * difference between the two runs must be exactly `0.15 * font_size`. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>Normal <sub>baixo</sub></p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("sub { display: inline; vertical-align: sub; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "\"Normal\" + \"baixo\" must still be TWO runs (style differs) even though the face is identical");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].font == box->text_runs[1].font, "the <sub> run shares the SAME face as the plain run here (no font-size change declared)");

                double expected_extra = 0.15 * 16.0;
                double actual_extra   = box->text_runs[1].rect.y - box->text_runs[0].rect.y;
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(actual_extra, expected_extra), "the <sub> run must sit exactly 0.15 * font_size BELOW the plain run's rect.y");
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(box->text_runs[0].rect.y, box->content_box.y), "the plain run must still sit exactly at line_y (same face as the line's other run, zero baseline-alignment offset)");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 52:  -- <p>Normal <sup>alto</sup></p>: `vertical-align: super`
     * subtracts `0.35 * font_size` past baseline alignment (moves UP, the
     * opposite sign of test 51's SUB). Same isolation strategy: no
     * font-size change declared, so both runs share one face/ascent and the
     * entire rect.y difference is exactly the sup term. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>Normal <sup>alto</sup></p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("sup { display: inline; vertical-align: super; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "\"Normal\" + \"alto\" must still be TWO runs (style differs) even though the face is identical");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].font == box->text_runs[1].font, "the <sup> run shares the SAME face as the plain run here (no font-size change declared)");

                double expected_extra = -0.35 * 16.0;
                double actual_extra   = box->text_runs[1].rect.y - box->text_runs[0].rect.y;
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(actual_extra, expected_extra), "the <sup> run must sit exactly 0.35 * font_size ABOVE the plain run's rect.y");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* vertical-align lengths raise the run; text-top/text-bottom line a
     * smaller run's top/bottom up with the block font's own run. */
    {
        const char *css[] = {
            "span { display: inline; vertical-align: 4px; }",
            "span { display: inline; vertical-align: -0.5em; }",
            "span { display: inline; font-size: 8px; vertical-align: text-top; }",
            "span { display: inline; font-size: 8px; vertical-align: text-bottom; }",
        };
        for (size_t i = 0; i < sizeof(css) / sizeof(css[0]); i++) {
            tbox_html_document *doc    = parse_html_cstr("<p>Normal <span>alto</span></p>");
            const tbox_html_node *root = tbox_html_document_root(doc);
            tbox_css_stylesheet *sheet = parse_css_cstr(css[i]);

            tbox_arena arena               = tbox_arena_create(0);
            tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
            tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

            tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
            TBOX_TEST_ASSERT(box != NULL && box->text_run_count == 2);
            if (box != NULL && box->text_run_count == 2) {
                const tbox_layout_text_run *plain = &box->text_runs[0];
                const tbox_layout_text_run *span  = &box->text_runs[1];
                double extra                      = span->rect.y - plain->rect.y;
                if (i == 0)
                    TBOX_TEST_ASSERT(tbox_test_double_approx_equal(extra, -4.0));
                if (i == 1)
                    TBOX_TEST_ASSERT(tbox_test_double_approx_equal(extra, 8.0));
                if (i == 2)
                    TBOX_TEST_ASSERT(tbox_test_double_approx_equal(extra, 0.0));
                if (i == 3)
                    TBOX_TEST_ASSERT(tbox_test_double_approx_equal(span->rect.y + tbox_font_face_line_height(span->font), plain->rect.y + tbox_font_face_line_height(plain->font)));
            }

            tbox_arena_destroy(&arena);
            tbox_css_stylesheet_destroy(sheet);
            tbox_html_document_destroy(doc);
        }
    }

    /* 53:  regression -- <p>um<br>dois</p>, all text sharing ONE
     * face/style (no <small>/<sub>/<sup>/<mark> anywhere): every run's
     * rect.y stays EXACTLY `line_y` (zero baseline-alignment offset, zero
     * vertical-align offset) -- proves v0-v12 didn't regress now that
     * rect.y is a computed expression instead of `line_y` copied verbatim.
     * Also checks run->style is populated (never NULL) and points at the
     * SAME style that decided the run's face -- here, the <p>'s own. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p>um<br>dois</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "\"um\" and \"dois\" must be two runs, one per line");
            if (box->text_run_count == 2) {
                double line_height = tbox_font_face_line_height(regular_16);
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].rect.y == box->content_box.y, "the first line's run must sit EXACTLY at line_y (zero offset when every run shares one face)");
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].rect.y == box->content_box.y + line_height, "the second line's run must sit EXACTLY at its own line_y, same zero-offset rule");
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].style == box->style, "run->style must be populated with the SAME style that decided the run's face -- here, the <p>'s own resolved style");
                TBOX_TEST_ASSERT_MSG(box->text_runs[1].style == box->style, "run->style must be populated with the SAME style that decided the run's face -- here, the <p>'s own resolved style");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 54:  -- <p><mark>x</mark> normal</p> where BOTH resolve to
     * the IDENTICAL face (no weight/size/family/italic declared on `mark`)
     * -- style is now ALSO part of the run-merge key (not just face), so
     * this still produces TWO separate runs, not one merged run: Render
     * Pipeline needs a distinct run->style per stretch for the <mark>
     * background highlight, which a merged run couldn't carry. */
    {
        tbox_html_document *doc    = parse_html_cstr("<p><mark>x</mark> normal</p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("mark { display: inline; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(box != NULL);
        if (box != NULL) {
            TBOX_TEST_ASSERT_MSG(box->text_run_count == 2, "<mark> must still produce a SEPARATE run from the plain text even though both resolve to the identical face -- style is now part of the merge key too");
            if (box->text_run_count == 2) {
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].font == box->text_runs[1].font, "both runs must share the IDENTICAL face -- <mark> declares no weight/size/family/italic override");
                TBOX_TEST_ASSERT_MSG(box->text_runs[0].style != box->text_runs[1].style, "the two runs must carry DIFFERENT style pointers (the <mark>'s own vs. the <p>'s), even with an identical face");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[0].text, "x"), "the first run must be the <mark> word");
                TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(box->text_runs[1].text, "normal"), "the second run must be the plain word");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 55:  -- <div><strong>Bold</strong></div>: an inline element
     * SOLTO directly inside a block container, with no <p>/h1-h6/li/pre
     * wrapping it at all, must now produce visible text -- the whole point
     * of v14's fix. The div's ONLY child box is an ANONYMOUS one
     * (box->node == NULL), reusing the same inline formatting context a
     * real text-tag element already uses. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><strong>Bold</strong></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("strong { display: inline; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            const tbox_layout_box *anon = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(anon != NULL, "a loose <strong> with no wrapping text tag must still produce a child box");
            if (anon != NULL) {
                TBOX_TEST_ASSERT_MSG(anon->node == NULL, "the box built for loose inline content must be ANONYMOUS (node == NULL)");
                TBOX_TEST_ASSERT_MSG(anon->text_run_count == 1, "\"Bold\" must fit on a single run");
                if (anon->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(anon->text_runs[0].text, "Bold"), "the anonymous box's run must be the <strong>'s own text");
                }
                TBOX_TEST_ASSERT_MSG(anon->next_sibling == NULL, "the div must have exactly ONE child box -- the anonymous box for the whole loose sequence");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 56:  regression -- <div><p>a</p>\n  <p>b</p></div>: the
     * whitespace-only TEXT node sitting between the two <p>s must NOT
     * trigger an anonymous box (it never becomes non-empty after
     * tbox_string_collapse_whitespace) -- the div's children stay exactly
     * the two <p> boxes, in document order, immediately stacked with no
     * gap (same "no margin declared" geometry test 3 above already
     * exercises for two plain <div>s). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><p>a</p>\n  <p>b</p></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            const tbox_layout_box *p1 = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(p1 != NULL, "the div must have a first child box");
            if (p1 != NULL) {
                TBOX_TEST_ASSERT_MSG(p1->node != NULL && string_view_equal_cstr(p1->node->element.tag_name, "p"), "the FIRST child box must be the real <p> element, not an anonymous box for the whitespace before it");
                TBOX_TEST_ASSERT_MSG(p1->text_run_count == 1 && string_view_equal_cstr(p1->text_runs[0].text, "a"), "the first <p>'s own text must be \"a\"");

                const tbox_layout_box *p2 = p1->next_sibling;
                TBOX_TEST_ASSERT_MSG(p2 != NULL, "the div must have a second child box");
                if (p2 != NULL) {
                    TBOX_TEST_ASSERT_MSG(p2->node != NULL && string_view_equal_cstr(p2->node->element.tag_name, "p"), "the SECOND child box must be the real <p> element, not an anonymous box for the whitespace between the two <p>s");
                    TBOX_TEST_ASSERT_MSG(p2->text_run_count == 1 && string_view_equal_cstr(p2->text_runs[0].text, "b"), "the second <p>'s own text must be \"b\"");
                    TBOX_TEST_ASSERT_MSG(p2->margin_box.y == p1->margin_box.height, "the two <p>s must stack with NO gap -- no anonymous box was inserted for the whitespace-only text between them");
                    TBOX_TEST_ASSERT_MSG(p2->next_sibling == NULL, "the div must have EXACTLY two child boxes -- no anonymous box after the second <p> either");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 57:  -- the exact mixed pattern html-text-formatting.html exercises: a <div>
     * with a loose inline element (<small>) as its FIRST child, followed by
     * two block <p>s. Produces THREE child boxes in document order: an
     * anonymous box for the <small>'s text, then the two <p> boxes --
     * proving anonymous and real block boxes interleave correctly and
     * document order/geometry (increasing, non-overlapping Y) is
     * preserved. */
    {
        tbox_html_document *doc    = parse_html_cstr("<div><small>Small</small><p>a</p><p>b</p></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("small { display: inline; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            const tbox_layout_box *anon = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(anon != NULL, "the div must have a first child box (the anonymous box for the loose <small>)");
            if (anon != NULL) {
                TBOX_TEST_ASSERT_MSG(anon->node == NULL, "the FIRST child box must be anonymous (the loose <small>'s text)");
                TBOX_TEST_ASSERT_MSG(anon->text_run_count == 1 && string_view_equal_cstr(anon->text_runs[0].text, "Small"), "the anonymous box's run must be the <small>'s own text");

                const tbox_layout_box *p1 = anon->next_sibling;
                TBOX_TEST_ASSERT_MSG(p1 != NULL && p1->node != NULL && string_view_equal_cstr(p1->node->element.tag_name, "p"), "the SECOND child box must be the real first <p>");
                if (p1 != NULL) {
                    TBOX_TEST_ASSERT_MSG(p1->margin_box.y == anon->margin_box.height, "the first <p> must sit immediately below the anonymous box, no overlap/gap (anonymous box has no margin)");

                    const tbox_layout_box *p2 = p1->next_sibling;
                    TBOX_TEST_ASSERT_MSG(p2 != NULL && p2->node != NULL && string_view_equal_cstr(p2->node->element.tag_name, "p"), "the THIRD child box must be the real second <p>");
                    if (p2 != NULL) {
                        TBOX_TEST_ASSERT_MSG(p2->margin_box.y == p1->margin_box.y + p1->margin_box.height, "the second <p> must sit immediately below the first, no overlap/gap");
                        TBOX_TEST_ASSERT_MSG(p2->next_sibling == NULL, "the div must have EXACTLY three child boxes -- anonymous, <p>, <p>, in document order");
                    }
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 58:  -- <div>texto <span style="display:none">oculto</span>
     * mais texto</div>: a display:none ELEMENT sitting in the MIDDLE of a
     * loose-inline sequence is transparent to the sequence-detection scan
     * (per docs/dev/historico.md's algorithm) -- it neither starts nor ends the
     * sequence, so the text before AND after it merge into a SINGLE
     * anonymous box, not two separate ones. The hidden element itself
     * contributes no words (same display:none treatment as anywhere else). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div>texto <span style=\"display:none;\">oculto</span> mais texto</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            const tbox_layout_box *anon = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(anon != NULL, "the div must have a first child box");
            if (anon != NULL) {
                TBOX_TEST_ASSERT_MSG(anon->node == NULL, "the child box must be anonymous");
                TBOX_TEST_ASSERT_MSG(anon->text_run_count == 1, "the text before and after the hidden <span> must merge into a SINGLE run -- the display:none element never breaks the sequence");
                if (anon->text_run_count == 1) {
                    TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(anon->text_runs[0].text, "texto mais texto"), "the hidden <span>'s text must contribute nothing -- only \"texto\" and \"mais texto\" survive, joined as one run");
                }
                TBOX_TEST_ASSERT_MSG(anon->next_sibling == NULL, "the div must have EXACTLY one child box -- one anonymous box for the whole sequence");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* An out-of-flow sibling does not split the surrounding line, and
     * its own text lives in an independently positioned child box. */
    {
        tbox_html_document *doc = parse_html_cstr("<div>antes <span style=\"position:absolute;\">flutuante</span> depois</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_REQUIRE(div_box != NULL && div_box->first_child != NULL);
        const tbox_layout_box *line = div_box->first_child;
        TBOX_TEST_REQUIRE(line->text_run_count == 1);
        TBOX_TEST_ASSERT(string_view_equal_cstr(line->text_runs[0].text, "antes depois"));
        const tbox_html_node *span = root->first_child->first_child->next_sibling;
        const tbox_layout_box *positioned = find_box_for_node(div_box, span);
        TBOX_TEST_REQUIRE(positioned != NULL);
        TBOX_TEST_ASSERT(positioned->style->position == TBOX_STYLE_POSITION_ABSOLUTE);
        TBOX_TEST_ASSERT(line->next_sibling == NULL);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 60:  -- the anonymous box's synthesized style inherits ONLY
     * the six inheritable tbox_style fields (color/font_family/
     * font_weight_bold/font_italic/font_size/text_align) from the
     * container, and NOTHING else -- proven with two separate documents:
     * (a) <div style="color: red; font-weight: bold;">texto solto</div>
     * must reach the resulting run's style with color red and
     * font_weight_bold true (inheritable properties DO flow through); (b)
     * <div style="background-color: blue; border: 1px solid black;">texto
     * solto</div> must NOT give the anonymous box itself (not the text
     * inside it -- the BOX) any background/border of its own, proving it
     * never paints a second copy of the container's background/border (see
     * docs/dev/historico.md's "Escopo" rationale for why the alternative --
     * reusing the container's own tbox_style* outright -- was rejected). */
    {
        tbox_html_document *doc    = parse_html_cstr("<div style=\"color: red; font-weight: bold;\">texto solto</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            tbox_layout_box *anon = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(anon != NULL && anon->node == NULL, "the div's loose text must produce an anonymous child box");
            if (anon != NULL && anon->text_run_count == 1) {
                const tbox_style *run_style = anon->text_runs[0].style;
                TBOX_TEST_ASSERT_MSG(run_style->color.r == 255 && run_style->color.g == 0 && run_style->color.b == 0 && run_style->color.a == 255, "the anonymous box's run must inherit the container's declared color: red");
                TBOX_TEST_ASSERT_MSG(run_style->font_weight_bold == true, "the anonymous box's run must inherit the container's declared font-weight: bold");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }
    {
        tbox_html_document *doc    = parse_html_cstr("<div style=\"background-color: blue; border: 1px solid black;\">texto solto</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(div_box != NULL);
        if (div_box != NULL) {
            const tbox_layout_box *anon = div_box->first_child;
            TBOX_TEST_ASSERT_MSG(anon != NULL && anon->node == NULL, "the div's loose text must produce an anonymous child box");
            if (anon != NULL) {
                TBOX_TEST_ASSERT_MSG(anon->style->background_color.a == 0, "the anonymous box ITSELF must have a transparent background -- background-color is NOT inheritable, and reusing the container's own style would have double-painted its blue background");
                TBOX_TEST_ASSERT_MSG(anon->style->border_style == TBOX_STYLE_BORDER_STYLE_NONE, "the anonymous box ITSELF must have no border of its own -- border is NOT inheritable, and reusing the container's own style would have double-painted its black border");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* NOVO (image support): <img> as an inline "word" -- black.png/
     * yellow.png (tests/assets/, also used by tests/assets/html-images.html's real
     * regression fixture) are known 200x200 RGBA fixtures. */
    {
        tbox_image_cache *images = tbox_image_cache_create(TBOX_TEST_ASSETS_DIR);
        TBOX_TEST_ASSERT(images != NULL);
        if (images != NULL) {
            /* 1: both width/height AUTO falls back to the image's intrinsic
             * pixel dimensions. */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><img src=\"black.png\"></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon != NULL && anon->text_run_count == 1, "a lone <img> under a block container must produce one run in its anonymous box");
                    if (anon != NULL && anon->text_run_count == 1) {
                        TBOX_TEST_ASSERT_MSG(anon->text_runs[0].image != NULL, "the run must carry the decoded image");
                        TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(anon->text_runs[0].rect.width, 200.0) && tbox_test_double_approx_equal(anon->text_runs[0].rect.height, 200.0), "both-AUTO must resolve to black.png's own 200x200 intrinsic size");
                    }
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* 2: bare HTML width/height attributes (no style="") override
             * AUTO -- see tbox_style_resolve_img_dimension_attribute in
             * src/style/tbox_style.c, same behavior tests/assets/html-images.html's
             * first <img> (width="100" height="100") exercises for real. */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><img src=\"black.png\" width=\"50\" height=\"50\"></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon != NULL && anon->text_run_count == 1, "a lone <img> must still produce one run");
                    if (anon != NULL && anon->text_run_count == 1) {
                        TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(anon->text_runs[0].rect.width, 50.0) && tbox_test_double_approx_equal(anon->text_runs[0].rect.height, 50.0), "HTML width/height attributes must override the intrinsic 200x200 size");
                    }
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* 3: a CSS declaration wins over the HTML attribute (CSS always
             * has priority over the "presentational hint" attribute
             * fallback). */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><img src=\"black.png\" width=\"50\" height=\"50\" style=\"width:10px;height:10px;\"></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon != NULL && anon->text_run_count == 1, "a lone <img> must still produce one run");
                    if (anon != NULL && anon->text_run_count == 1) {
                        TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(anon->text_runs[0].rect.width, 10.0) && tbox_test_double_approx_equal(anon->text_runs[0].rect.height, 10.0), "an inline style=\"\" declaration must win over the width/height attributes");
                    }
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* 4: a missing/undecodable src with NO `alt` attribute
             * contributes nothing -- no run at all, same as an empty text
             * word, never a crash. */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><img src=\"does-not-exist.png\"></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon == NULL || anon->text_run_count == 0, "a missing src with no alt must contribute zero runs, never crash");
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* 4b: a missing/undecodable src WITH a non-empty `alt` falls
             * back to that text, rendered as an ordinary text run (not an
             * image run) -- the exact tests/assets/html-images.html scenario
             * (`<img src="notfound.png" alt="Image not found">`). */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><img src=\"does-not-exist.png\" alt=\"Image not found\"></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon != NULL && anon->text_run_count == 1, "a missing src WITH alt text must produce one text run");
                    if (anon != NULL && anon->text_run_count == 1) {
                        TBOX_TEST_ASSERT_MSG(anon->text_runs[0].image == NULL, "the alt-text fallback must be an ordinary TEXT run, not an image run");
                        TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(anon->text_runs[0].text, "Image not found"), "the fallback run's text must be the alt attribute's value");
                    }
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* 4c: alt="" (explicitly empty -- the standard "decorative
             * image" marker) contributes nothing, same as no alt at all. */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><img src=\"does-not-exist.png\" alt=\"\"></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon == NULL || anon->text_run_count == 0, "an explicitly empty alt=\"\" must contribute zero runs, same as no alt at all");
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* 5: <a><img></a> -- the bounded one-level img-in-inline
             * extension (tests/assets/html-images.html's linked-image case). The
             * <a> itself is display:inline with no <img> sibling text, so
             * this must still produce exactly one image run, not a
             * flattened-to-empty-text run. */
            {
                tbox_html_document *doc    = parse_html_cstr("<div><a href=\"x\"><img src=\"yellow.png\" width=\"20\" height=\"20\"></a></div>");
                const tbox_html_node *root = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet = parse_css_cstr("a { display: inline; } img { display: inline; }");

                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

                const tbox_layout_box *div_box = tbox_layout_build(&arena, root, &table, fonts, images, 800.0, 600.0);
                TBOX_TEST_ASSERT(div_box != NULL);
                if (div_box != NULL) {
                    const tbox_layout_box *anon = div_box->first_child;
                    TBOX_TEST_ASSERT_MSG(anon != NULL && anon->text_run_count == 1, "<a><img></a> must produce exactly one image run");
                    if (anon != NULL && anon->text_run_count == 1) {
                        TBOX_TEST_ASSERT_MSG(anon->text_runs[0].image != NULL, "the run must carry the decoded image, not be flattened to empty text");
                        TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(anon->text_runs[0].rect.width, 20.0) && tbox_test_double_approx_equal(anon->text_runs[0].rect.height, 20.0), "the nested <img>'s own width/height attributes must still apply");
                    }
                }

                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            /* Percentage max-width on an inline image uses the text box's
             * available width; min-width wins when both limits conflict. */
            {
                tbox_html_document *doc        = parse_html_cstr("<div><img src='black.png'></div>");
                const tbox_html_node *root     = tbox_html_document_root(doc);
                tbox_css_stylesheet *sheet     = parse_css_cstr("div { width: 100px; } img { display: inline; max-width: 50%; min-width: 60px; }");
                tbox_arena arena               = tbox_arena_create(0);
                tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
                tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
                const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, images, 800.0, 600.0);
                const tbox_layout_box *anon    = layout != NULL ? layout->first_child : NULL;
                TBOX_TEST_ASSERT(anon != NULL && anon->text_run_count == 1);
                if (anon != NULL && anon->text_run_count == 1)
                    TBOX_TEST_ASSERT(tbox_test_double_approx_equal(anon->text_runs[0].rect.width, 60.0));
                tbox_arena_destroy(&arena);
                tbox_css_stylesheet_destroy(sheet);
                tbox_html_document_destroy(doc);
            }

            tbox_image_cache_destroy(images);
        }
    }

    /* NOVO (table support): <table>/<tr>/<th>/<td> -- real column-aligned
     * tables (see docs/dev/historico.md's table-support section). */

    /* 1: two columns, content-proportional widths that sum to exactly the
     * table's own content width, laid out side by side (not stacked). */
    {
        tbox_html_document *doc    = parse_html_cstr("<table><tr><td>Hi</td><td>Hello there, a much longer cell</td></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(table_box != NULL);
        if (table_box != NULL) {
            tbox_layout_box *row_box = first_table_row_box(table_box);
            TBOX_TEST_ASSERT_MSG(row_box != NULL && row_box->next_sibling == NULL, "the table must have exactly one row box");
            if (row_box != NULL) {
                tbox_layout_box *cell1       = row_box->first_child;
                const tbox_layout_box *cell2 = cell1 != NULL ? cell1->next_sibling : NULL;
                TBOX_TEST_ASSERT_MSG(cell1 != NULL && cell2 != NULL && cell2->next_sibling == NULL, "the row must have exactly two cells");
                if (cell1 != NULL && cell2 != NULL) {
                    TBOX_TEST_ASSERT_MSG(cell2->border_box.width > cell1->border_box.width, "the column with longer text must be wider");
                    TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(cell1->border_box.width + cell2->border_box.width, table_box->content_box.width), "columns must sum to exactly the table's own content width");
                    TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(cell1->border_box.x, table_box->content_box.x), "the first column must start at the table's own content edge");
                    TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(cell2->border_box.x, cell1->border_box.x + cell1->border_box.width), "the second column must start right after the first one ends");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 2: every cell empty (natural width 0) falls back to an equal share
     * per column, never a divide-by-zero/crash. */
    {
        tbox_html_document *doc    = parse_html_cstr("<table><tr><td></td><td></td><td></td></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(table_box != NULL);
        if (table_box != NULL && first_table_row_box(table_box) != NULL) {
            tbox_layout_box *cell1       = first_table_row_box(table_box)->first_child;
            tbox_layout_box *cell2       = cell1 != NULL ? cell1->next_sibling : NULL;
            const tbox_layout_box *cell3 = cell2 != NULL ? cell2->next_sibling : NULL;
            TBOX_TEST_ASSERT(cell1 != NULL && cell2 != NULL && cell3 != NULL);
            if (cell1 != NULL && cell2 != NULL && cell3 != NULL) {
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(cell1->border_box.width, cell2->border_box.width) && tbox_test_double_approx_equal(cell2->border_box.width, cell3->border_box.width), "all-empty cells must fall back to an equal-share column width");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 3: a ragged row (fewer cells than the widest row) gets only as many
     * cell boxes as it actually has -- and that cell still uses the SAME
     * table-wide column width as the row above it, never a width computed
     * from its own row in isolation. */
    {
        tbox_html_document *doc    = parse_html_cstr("<table><tr><td>A</td><td>B</td><td>C</td></tr><tr><td>Only one</td></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(table_box != NULL);
        if (table_box != NULL) {
            tbox_layout_box *row1       = first_table_row_box(table_box);
            const tbox_layout_box *row2 = row1 != NULL ? row1->next_sibling : NULL;
            TBOX_TEST_ASSERT_MSG(row1 != NULL && row2 != NULL && row2->next_sibling == NULL, "the table must have exactly two row boxes");
            if (row1 != NULL && row2 != NULL) {
                const tbox_layout_box *row1_cell1 = row1->first_child;
                const tbox_layout_box *row2_cell1 = row2->first_child;
                TBOX_TEST_ASSERT_MSG(row2_cell1 != NULL && row2_cell1->next_sibling == NULL, "the ragged row must have exactly one cell box, not padded with empty ones");
                TBOX_TEST_ASSERT(row1_cell1 != NULL);
                if (row1_cell1 != NULL && row2_cell1 != NULL) {
                    TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(row1_cell1->border_box.width, row2_cell1->border_box.width), "a ragged row's cell must use the SAME table-wide column width as the row above it");
                }
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A row's px height is its minimum height: it grows a row of short
     * cells, gives a row without cells its height, and never shrinks a
     * taller row -- in the plain table layout and in the grid one
     * (border-collapse). */
    for (int collapsed = 0; collapsed < 2; collapsed++) {
        tbox_html_document *doc    = parse_html_cstr("<table><tr class='tall'><td>A</td></tr><tr class='empty'></tr><tr class='low'><td>B</td></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(collapsed ? "table { border-collapse: collapse; } .tall { height: 50px; } .empty { height: 30px; } .low { height: 1px; }"
                                                              : "table { border-spacing: 0; } .tall { height: 50px; } .empty { height: 30px; } .low { height: 1px; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        tbox_layout_box *table_box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *tall    = table_box != NULL ? first_table_row_box(table_box) : NULL;
        const tbox_layout_box *empty   = tall != NULL ? tall->next_sibling : NULL;
        const tbox_layout_box *low     = empty != NULL ? empty->next_sibling : NULL;
        TBOX_TEST_REQUIRE(tall != NULL && empty != NULL && low != NULL);
        TBOX_TEST_ASSERT(tbox_test_double_approx_equal(tall->border_box.height, 50.0));
        TBOX_TEST_ASSERT(tbox_test_double_approx_equal(empty->border_box.height, 30.0) && tbox_test_double_approx_equal(empty->border_box.y, tall->border_box.y + 50.0));
        TBOX_TEST_ASSERT(low->border_box.height > 1.0 && tbox_test_double_approx_equal(low->border_box.y, empty->border_box.y + 30.0));

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* The long ragged row and wide final header must leave enough room for
     * styled inline words in the middle column. */
    {
        tbox_html_document *doc        = parse_html_cstr("<table><tr><th>Name</th><th>Role</th><th>Years Years Years</th></tr>"
                                                         "<tr><td>Alice</td><td id='role'>Senior <b>Backend</b> Engineer</td><td>5</td></tr>"
                                                         "<tr><td>Carol -- ragged row, só esta célula (sem Role/Years)</td></tr></table>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("table { width: 500px; border: 1px solid black; }"
                                                        "th, td { border: 1px solid gray; padding: 4px; }"
                                                        "th { font-weight: bold; text-align: center; }"
                                                        "b { display: inline; font-weight: bold; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        tbox_layout_box *table_box     = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *role    = find_box_for_node(table_box, find_html_id(root, "role"));
        TBOX_TEST_ASSERT(role != NULL && role->text_run_count == 3);
        if (role != NULL && role->text_run_count == 3) {
            TBOX_TEST_ASSERT_MSG(string_view_equal_cstr(role->text_runs[0].text, "Senior") && string_view_equal_cstr(role->text_runs[1].text, "Backend"), "the first two role runs must be Senior and Backend");
            TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(role->text_runs[0].rect.y, role->text_runs[1].rect.y), "Senior and Backend must fit on the same line");
            TBOX_TEST_ASSERT_MSG(role->text_runs[2].rect.y > role->text_runs[1].rect.y, "Engineer may wrap to the next line");
        }
        TBOX_TEST_ASSERT(table_box != NULL && first_table_row_box(table_box) != NULL);
        if (table_box != NULL && first_table_row_box(table_box) != NULL) {
            tbox_layout_box *header = first_table_row_box(table_box);
            tbox_layout_box *years  = header->last_child;
            TBOX_TEST_ASSERT(years != NULL && years->text_run_count > 0);
            if (years != NULL && years->text_run_count > 0) {
                for (size_t i = 0; i < years->text_run_count; i++) {
                    const tbox_layout_text_run *run = &years->text_runs[i];
                    TBOX_TEST_ASSERT_MSG(run->rect.x + run->rect.width <= years->content_box.x + years->content_box.width + 1e-6, "each Years run must fit inside its own cell");
                }
            }
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 4: a wrapping cell sets the row height, and the short cell's border
     * stretches to the same bottom edge while its text stays on one line. */
    {
        tbox_html_document *doc    = parse_html_cstr("<table style=\"width:100px;\"><tr><td>Short</td><td>This is a much longer piece of text with many separate words that will wrap across several lines when squeezed into a narrow column</td></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(table_box != NULL && first_table_row_box(table_box) != NULL);
        if (table_box != NULL && first_table_row_box(table_box) != NULL) {
            tbox_layout_box *row_box     = first_table_row_box(table_box);
            tbox_layout_box *cell1       = row_box->first_child;
            const tbox_layout_box *cell2 = cell1 != NULL ? cell1->next_sibling : NULL;
            TBOX_TEST_ASSERT(cell1 != NULL && cell2 != NULL);
            if (cell1 != NULL && cell2 != NULL) {
                TBOX_TEST_ASSERT_MSG(cell2->text_run_count > 1 && cell2->text_runs[cell2->text_run_count - 1].rect.y > cell2->text_runs[0].rect.y, "the long-text cell must wrap across multiple lines");
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(cell1->border_box.y + cell1->border_box.height, cell2->border_box.y + cell2->border_box.height), "both cells' borders must reach the same row bottom");
                TBOX_TEST_ASSERT_MSG(tbox_test_double_approx_equal(row_box->content_box.height, cell2->margin_box.height), "the row's own height must match its cells' stretched height");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 5: <th> resolves bold + centered by default (UA stylesheet), unlike
     * <td>. */
    {
        tbox_html_document *doc    = parse_html_cstr("<table><tr><th>Header</th></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        /* This harness resolves style against ONLY the CSS given here, no
         * UA stylesheet layered in (unlike the real tbox_context_open
         * pipeline) -- th's bold/center default is normally a UA rule
         * (tbox_ua_stylesheet_create), so it must be restated here. */
        tbox_css_stylesheet *sheet = parse_css_cstr("th { font-weight: bold; text-align: center; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(table_box != NULL && first_table_row_box(table_box) != NULL && first_table_row_box(table_box)->first_child != NULL);
        if (table_box != NULL && first_table_row_box(table_box) != NULL && first_table_row_box(table_box)->first_child != NULL) {
            const tbox_layout_box *th_box = first_table_row_box(table_box)->first_child;
            TBOX_TEST_ASSERT_MSG(th_box->style->font_weight_bold, "<th> must be bold by default");
            TBOX_TEST_ASSERT_MSG(th_box->style->text_align == TBOX_STYLE_TEXT_ALIGN_CENTER, "<th> must be centered by default");
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 6: a <td> is a real text tag -- inline children (<b>) still produce
     * separate text runs with a distinct (bold) face, exactly like the
     * same markup inside a <p>. */
    {
        tbox_html_document *doc    = parse_html_cstr("<table><tr><td>Texto <b>negrito</b></td></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        /* No UA stylesheet in this harness (see the <th> test above) --
         * <b>'s "display: inline; font-weight: bold;" is normally a UA
         * rule, restated here. */
        tbox_css_stylesheet *sheet = parse_css_cstr("b { display: inline; font-weight: bold; }");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT(table_box != NULL && first_table_row_box(table_box) != NULL && first_table_row_box(table_box)->first_child != NULL);
        if (table_box != NULL && first_table_row_box(table_box) != NULL && first_table_row_box(table_box)->first_child != NULL) {
            const tbox_layout_box *td_box = first_table_row_box(table_box)->first_child;
            TBOX_TEST_ASSERT_MSG(td_box->text_run_count == 2, "a <td> with a <b> child must produce two runs, exactly like the same markup inside a <p>");
            if (td_box->text_run_count == 2) {
                TBOX_TEST_ASSERT(string_view_equal_cstr(td_box->text_runs[0].text, "Texto"));
                TBOX_TEST_ASSERT(string_view_equal_cstr(td_box->text_runs[1].text, "negrito"));
                TBOX_TEST_ASSERT_MSG(td_box->text_runs[1].font != td_box->text_runs[0].font, "the <b> run must use a different (bold) face than the plain-text run");
            }
        }

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* 7: an empty table (no rows) and a table with only empty rows (no
     * cells anywhere) must both produce zero row/cell boxes, never crash. */
    {
        tbox_html_document *doc    = parse_html_cstr("<table></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        TBOX_TEST_ASSERT_MSG(table_box != NULL && table_box->first_child == NULL, "an empty table must produce a box with no children, never crash");

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    {
        tbox_html_document *doc    = parse_html_cstr("<table><tr></tr></table>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("");

        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);

        const tbox_layout_box *table_box = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *row = first_table_row_box(table_box);
        TBOX_TEST_ASSERT_MSG(row != NULL && row->first_child == NULL && row->next_sibling == NULL, "an empty row in the implicit tbody must have no cell boxes");

        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Explicit sections, columns, caption and merged cells share one grid. */
    {
        const char *html                 = "<table id='t'><caption id='cap'>Totals</caption>"
                                           "<colgroup id='cg'><col id='c1'><col id='c2'></colgroup>"
                                           "<thead id='head'><tr><th>A</th><th>B</th><th>C</th></tr></thead>"
                                           "<tbody id='body'><tr><td id='tall' rowspan='2'>X</td>"
                                           "<td id='wide' colspan='2'>Y</td></tr>"
                                           "<tr><td id='lower'>Z</td><td>Q</td></tr></tbody>"
                                           "<tfoot id='foot'><tr><td colspan='3'>End</td></tr></tfoot></table>";
        tbox_html_document *doc          = parse_html_cstr(html);
        const tbox_html_node *root       = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet       = parse_css_cstr("table { width: 300px; border-collapse: collapse; border: 1px solid black; caption-side: bottom; }"
                                                          "#c1 { width: 60px; background-color: red; } #c2 { width: 120px; }");
        tbox_arena arena                 = tbox_arena_create(0);
        tbox_css_cascade_source source   = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved        = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout    = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *table_box = find_box_for_node(layout, find_html_id(root, "t"));
        const tbox_layout_box *caption   = find_box_for_node(layout, find_html_id(root, "cap"));
        const tbox_layout_box *head      = find_box_for_node(layout, find_html_id(root, "head"));
        const tbox_layout_box *body      = find_box_for_node(layout, find_html_id(root, "body"));
        const tbox_layout_box *foot      = find_box_for_node(layout, find_html_id(root, "foot"));
        const tbox_layout_box *col1      = find_box_for_node(layout, find_html_id(root, "c1"));
        const tbox_layout_box *col2      = find_box_for_node(layout, find_html_id(root, "c2"));
        const tbox_layout_box *tall      = find_box_for_node(layout, find_html_id(root, "tall"));
        const tbox_layout_box *wide      = find_box_for_node(layout, find_html_id(root, "wide"));
        const tbox_layout_box *lower     = find_box_for_node(layout, find_html_id(root, "lower"));
        TBOX_TEST_ASSERT(table_box != NULL && caption != NULL && head != NULL && body != NULL && foot != NULL);
        TBOX_TEST_ASSERT(col1 != NULL && col2 != NULL && tall != NULL && wide != NULL && lower != NULL);
        if (table_box != NULL && caption != NULL && head != NULL && body != NULL && foot != NULL && col1 != NULL && col2 != NULL && tall != NULL && wide != NULL && lower != NULL) {
            TBOX_TEST_ASSERT(head->border_box.y < body->border_box.y && body->border_box.y < foot->border_box.y);
            TBOX_TEST_ASSERT(caption->border_box.y >= foot->border_box.y + foot->border_box.height);
            TBOX_TEST_ASSERT(col2->border_box.width > col1->border_box.width);
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(wide->border_box.x, col2->border_box.x));
            TBOX_TEST_ASSERT(wide->border_box.width > col2->border_box.width);
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(lower->border_box.x, wide->border_box.x));
            TBOX_TEST_ASSERT(tall->border_box.height > wide->border_box.height);
            TBOX_TEST_ASSERT(table_box->table_edge_count > 0 && table_box->table_suppress_border);
            tbox_display_list display = tbox_render_build_display_list(&arena, layout);
            bool painted_column = false, painted_grid_edge = false;
            for (size_t op = 0; op < display.count; op++) {
                if (display.items[op].kind != TBOX_PAINT_FILL_RECT)
                    continue;
                if (display.items[op].color.r == 255 && display.items[op].color.g == 0 && display.items[op].rect.x == col1->border_box.x && display.items[op].rect.width == col1->border_box.width)
                    painted_column = true;
                if (display.items[op].color.r == 0 && display.items[op].color.g == 0 && display.items[op].color.b == 0 && display.items[op].rect.height == 1.0)
                    painted_grid_edge = true;
            }
            TBOX_TEST_ASSERT(painted_column && painted_grid_edge);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Separate border spacing and block content inside a cell. */
    {
        tbox_html_document *doc           = parse_html_cstr("<table id='t'><tbody><tr><td id='blocks'><div>First</div><p>Second</p></td>"
                                                            "<td id='short'>Short</td></tr></tbody></table>");
        const tbox_html_node *root        = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet        = parse_css_cstr("table { width: 300px; border-spacing: 6px 8px; }"
                                                           "#short { vertical-align: bottom; }");
        tbox_arena arena                  = tbox_arena_create(0);
        tbox_css_cascade_source source    = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout     = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *table_box  = find_box_for_node(layout, find_html_id(root, "t"));
        const tbox_layout_box *blocks     = find_box_for_node(layout, find_html_id(root, "blocks"));
        const tbox_layout_box *short_cell = find_box_for_node(layout, find_html_id(root, "short"));
        TBOX_TEST_ASSERT(table_box != NULL && blocks != NULL && short_cell != NULL);
        if (table_box != NULL && blocks != NULL && short_cell != NULL) {
            TBOX_TEST_ASSERT(blocks->first_child != NULL && blocks->first_child->next_sibling != NULL);
            TBOX_TEST_ASSERT(blocks->border_box.x >= table_box->content_box.x + 6.0);
            TBOX_TEST_ASSERT(short_cell->border_box.x >= blocks->border_box.x + blocks->border_box.width + 6.0);
            TBOX_TEST_ASSERT(short_cell->text_run_count > 0);
            if (short_cell->text_run_count > 0)
                TBOX_TEST_ASSERT(short_cell->text_runs[0].rect.y > blocks->border_box.y);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A zero rowspan stops at its section; hidden rows and cells occupy no grid slots. */
    {
        tbox_html_document *doc        = parse_html_cstr("<table><tbody><tr><td id='span' rowspan='0'>A</td><td>B</td></tr>"
                                                         "<tr id='hidden'><td>Ignored</td></tr>"
                                                         "<tr><td id='hidden-cell'>Skip</td><td id='next'>C</td></tr></tbody>"
                                                         "<tfoot><tr><td id='foot'>D</td></tr></tfoot></table>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#hidden, #hidden-cell { display: none; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *span    = find_box_for_node(layout, find_html_id(root, "span"));
        const tbox_layout_box *next    = find_box_for_node(layout, find_html_id(root, "next"));
        const tbox_layout_box *foot    = find_box_for_node(layout, find_html_id(root, "foot"));
        TBOX_TEST_ASSERT(find_box_for_node(layout, find_html_id(root, "hidden")) == NULL);
        TBOX_TEST_ASSERT(find_box_for_node(layout, find_html_id(root, "hidden-cell")) == NULL);
        TBOX_TEST_ASSERT(span != NULL && next != NULL && foot != NULL);
        if (span != NULL && next != NULL && foot != NULL) {
            TBOX_TEST_ASSERT(next->border_box.x > span->border_box.x);
            TBOX_TEST_ASSERT(span->border_box.y + span->border_box.height <= foot->border_box.y);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Rows with omitted sections gain tbody and align with explicit groups. */
    {
        tbox_html_document *doc      = parse_html_cstr("<table><colgroup id='group' span='2'></colgroup>"
                                                       "<tr><td id='a'>A</td><td>A2</td></tr>"
                                                       "<tbody><tr><td id='b'>B</td><td>B2</td></tr></tbody>"
                                                       "<tr><td id='c'>C</td><td>C2</td></tr></table>");
        const tbox_html_node *root   = tbox_html_document_root(doc);
        const tbox_html_node *a_node = find_html_id(root, "a");
        TBOX_TEST_ASSERT(a_node != NULL && a_node->parent != NULL && a_node->parent->parent != NULL &&
            tbox_string_view_equal_cstr(a_node->parent->parent->element.tag_name, "tbody") &&
            a_node->parent->parent->parent == root->first_child);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#group { width: 80px; background-color: yellow; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *a       = find_box_for_node(layout, a_node);
        const tbox_layout_box *b       = find_box_for_node(layout, find_html_id(root, "b"));
        const tbox_layout_box *c       = find_box_for_node(layout, find_html_id(root, "c"));
        const tbox_layout_box *group   = find_box_for_node(layout, find_html_id(root, "group"));
        TBOX_TEST_ASSERT(a != NULL && b != NULL && c != NULL && group != NULL);
        if (a != NULL && b != NULL && c != NULL && group != NULL) {
            TBOX_TEST_ASSERT(a->border_box.y < b->border_box.y && b->border_box.y < c->border_box.y);
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(a->border_box.x, b->border_box.x) && tbox_test_double_approx_equal(b->border_box.x, c->border_box.x));
            TBOX_TEST_ASSERT(group->border_box.width >= 160.0);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* nowrap keeps a whole line even when its measured text exceeds width;
     * normal restores wrapping on a descendant. */
    {
        tbox_html_document *doc           = parse_html_cstr("<div id='outer'><p id='nowrap'>one two three four</p>"
                                                            "<p id='normal'>one two three four</p></div>");
        const tbox_html_node *root        = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet        = parse_css_cstr("#outer { white-space: nowrap; } p { width: 55px; }"
                                                           "#normal { white-space: normal; }");
        tbox_arena arena                  = tbox_arena_create(0);
        tbox_css_cascade_source source    = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout     = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 300.0, 200.0);
        const tbox_layout_box *nowrap_box = find_box_for_node(layout, find_html_id(root, "nowrap"));
        const tbox_layout_box *normal_box = find_box_for_node(layout, find_html_id(root, "normal"));
        TBOX_TEST_ASSERT(nowrap_box != NULL && normal_box != NULL);
        if (nowrap_box != NULL && normal_box != NULL) {
            TBOX_TEST_ASSERT(nowrap_box->text_run_count == 1);
            TBOX_TEST_ASSERT(normal_box->text_run_count > 1);
            TBOX_TEST_ASSERT(normal_box->content_box.height > nowrap_box->content_box.height);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Indentation consumes first-line width; word spacing moves both the
     * measured line break and the painted start of following words. */
    {
        tbox_html_document *doc         = parse_html_cstr("<div><p id='plain'>one two three</p><p id='spaced'>one two three</p>"
                                                          "<p id='indented'>one two three</p></div>");
        const tbox_html_node *root      = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet      = parse_css_cstr("p { width: 100px; white-space: nowrap; }"
                                                         "#spaced { word-spacing: 10px; } #indented { text-indent: 20px; }");
        tbox_arena arena                = tbox_arena_create(0);
        tbox_css_cascade_source source  = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved       = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout   = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 300.0, 200.0);
        const tbox_layout_box *plain    = find_box_for_node(layout, find_html_id(root, "plain"));
        const tbox_layout_box *spaced   = find_box_for_node(layout, find_html_id(root, "spaced"));
        const tbox_layout_box *indented = find_box_for_node(layout, find_html_id(root, "indented"));
        TBOX_TEST_ASSERT(plain != NULL && spaced != NULL && indented != NULL);
        if (plain != NULL && spaced != NULL && indented != NULL) {
            TBOX_TEST_ASSERT(plain->text_run_count == 1);
            /* word-spacing keeps one run; "two" starts more than 10px after
             * "one" ends, in the glyph positions. */
            TBOX_TEST_ASSERT(spaced->text_run_count == 1);
            if (spaced->text_run_count == 1 && plain->text_run_count == 1) {
                const tbox_layout_text_run *run = &spaced->text_runs[0];
                TBOX_TEST_ASSERT(run->glyph_count == 13 && string_view_equal_cstr(run->text, "one two three"));
                if (run->glyph_count == 13) {
                    double gap = run->glyphs[4].x - (run->glyphs[2].x + run->glyphs[2].advance);
                    TBOX_TEST_ASSERT(gap > 10.0);
                    TBOX_TEST_ASSERT(run->glyphs[4].cluster == 4);
                }
                TBOX_TEST_ASSERT(tbox_test_double_approx_equal(run->rect.width, plain->text_runs[0].rect.width + 20.0));
            }
            TBOX_TEST_ASSERT(indented->text_run_count == 1);
            if (indented->text_run_count == 1)
                TBOX_TEST_ASSERT(tbox_test_double_approx_equal(indented->text_runs[0].rect.x, indented->content_box.x + 20.0));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    {
        tbox_html_document *doc         = parse_html_cstr("<div><p id='plain'>one two</p><p id='indented'>one two</p></div>");
        const tbox_html_node *root      = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet      = parse_css_cstr("p { width: 65px; } #indented { text-indent: 20px; }");
        tbox_arena arena                = tbox_arena_create(0);
        tbox_css_cascade_source source  = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved       = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout   = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 300.0, 200.0);
        const tbox_layout_box *plain    = find_box_for_node(layout, find_html_id(root, "plain"));
        const tbox_layout_box *indented = find_box_for_node(layout, find_html_id(root, "indented"));
        TBOX_TEST_ASSERT(plain != NULL && indented != NULL);
        if (plain != NULL && indented != NULL) {
            TBOX_TEST_ASSERT(plain->text_run_count == 1);
            TBOX_TEST_ASSERT(indented->text_run_count == 2);
            if (indented->text_run_count == 2)
                TBOX_TEST_ASSERT(indented->text_runs[1].rect.y > indented->text_runs[0].rect.y);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Width constraints apply before children are laid out. Percentages use
     * the containing block, and min-width wins if it exceeds max-width. */
    {
        tbox_html_document *doc         = parse_html_cstr("<div id='host'><p id='max'>Text</p><p id='min'>Text</p>"
                                                          "<p id='percent'>Text</p><p id='conflict'>Text</p></div>");
        const tbox_html_node *root      = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet      = parse_css_cstr("#host { width: 200px; }"
                                                         "#max { width: 180px; max-width: 100px; }"
                                                         "#min { width: 20px; min-width: 80px; }"
                                                         "#percent { max-width: 50%; }"
                                                         "#conflict { width: 50px; min-width: 120px; max-width: 80px; }");
        tbox_arena arena                = tbox_arena_create(0);
        tbox_css_cascade_source source  = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved       = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout   = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 400.0, 300.0);
        const tbox_layout_box *max      = find_box_for_node(layout, find_html_id(root, "max"));
        const tbox_layout_box *min      = find_box_for_node(layout, find_html_id(root, "min"));
        const tbox_layout_box *percent  = find_box_for_node(layout, find_html_id(root, "percent"));
        const tbox_layout_box *conflict = find_box_for_node(layout, find_html_id(root, "conflict"));
        TBOX_TEST_ASSERT(max != NULL && min != NULL && percent != NULL && conflict != NULL);
        if (max != NULL && min != NULL && percent != NULL && conflict != NULL) {
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(max->content_box.width, 100.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(min->content_box.width, 80.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(percent->content_box.width, 100.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(conflict->content_box.width, 120.0));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A table's max-width limits the grid, while a column's min-width is
     * included before cell positions are assigned. */
    {
        tbox_html_document *doc        = parse_html_cstr("<table id='grid'><colgroup><col id='first'><col></colgroup>"
                                                         "<tr><td id='a'>A</td><td id='b'>B</td></tr></table>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#grid { width: 200px; max-width: 120px; }"
                                                        "#first { min-width: 80px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 400.0, 300.0);
        const tbox_layout_box *grid    = find_box_for_node(layout, find_html_id(root, "grid"));
        const tbox_layout_box *a       = find_box_for_node(layout, find_html_id(root, "a"));
        const tbox_layout_box *b       = find_box_for_node(layout, find_html_id(root, "b"));
        TBOX_TEST_ASSERT(grid != NULL && a != NULL && b != NULL);
        if (grid != NULL && a != NULL && b != NULL) {
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(grid->content_box.width, 120.0));
            TBOX_TEST_ASSERT(a->border_box.width >= 80.0);
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(b->border_box.x, a->border_box.x + a->border_box.width));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A fieldset's legend sits on its top border: the legend starts at the
     * fieldset's top, the border runs through its middle and the content
     * follows it after padding-top. */
    {
        tbox_html_document *doc = parse_html_cstr("<fieldset id='f'><legend id='l'>Legend</legend><div id='d'>x</div></fieldset>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("#f { display: block; border: 2px solid black; padding: 6px 12px 10px; margin: 0; } #l { display: inline-block; padding: 0 2px; } #d { height: 20px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *f = find_box_for_node(layout, find_html_id(root, "f"));
        const tbox_layout_box *l = find_box_for_node(layout, find_html_id(root, "l"));
        const tbox_layout_box *d = find_box_for_node(layout, find_html_id(root, "d"));
        TBOX_TEST_REQUIRE(f != NULL && l != NULL && d != NULL);
        double h = l->margin_box.height;
        TBOX_TEST_ASSERT(fabs(l->margin_box.y - f->margin_box.y) < 1e-9);
        TBOX_TEST_ASSERT(fabs(f->border_box.y - (f->margin_box.y + (h - 2.0) / 2.0)) < 1e-9);
        TBOX_TEST_ASSERT(fabs(d->margin_box.y - (l->margin_box.y + h + 6.0)) < 1e-6);
        TBOX_TEST_ASSERT(fabs(f->margin_box.y + f->margin_box.height - (d->margin_box.y + 20.0 + 10.0 + 2.0)) < 1e-6);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A block legend (the UA display) shrinks to its content, and inline
     * content after it starts on a line of its own below it. */
    {
        tbox_html_document *doc = parse_html_cstr("<fieldset id='f'><legend id='l'>Legend</legend><span id='s'>x</span></fieldset>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("#f { display: block; border: 2px solid black; padding: 6px; margin: 0; } #l { display: block; padding: 0 2px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *f = find_box_for_node(layout, find_html_id(root, "f"));
        const tbox_layout_box *l = find_box_for_node(layout, find_html_id(root, "l"));
        TBOX_TEST_REQUIRE(f != NULL && l != NULL);
        TBOX_TEST_ASSERT(l->border_box.width < 200.0 && l->border_box.width > 4.0);
        double text_top = 1e300;
        for (const tbox_layout_box *box = f->first_child; box != NULL; box = box->next_sibling)
            for (size_t i = 0; i < box->text_run_count; i++)
                if (box != l && box->text_runs[i].rect.y < text_top) text_top = box->text_runs[i].rect.y;
        TBOX_TEST_ASSERT(text_top >= l->margin_box.y + l->margin_box.height);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* A color input sits on its line like one centered line of text: its
     * middle matches a text field's whatever their heights. */
    {
        tbox_html_document *doc = parse_html_cstr("<p><input id='c' type='color'><input id='t' value='x'></p>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("input { display: inline-block; border: 1px solid black; } #c { width: 48px; height: 30px; padding: 2px; } #t { width: 100px; padding: 4px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *c = find_box_for_node(layout, find_html_id(root, "c"));
        const tbox_layout_box *t = find_box_for_node(layout, find_html_id(root, "t"));
        TBOX_TEST_REQUIRE(c != NULL && t != NULL);
        double c_middle = c->border_box.y + c->border_box.height / 2.0;
        double t_middle = t->border_box.y + t->border_box.height / 2.0;
        TBOX_TEST_ASSERT(fabs(c_middle - t_middle) < 1.0);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Automatic table layout: an auto-width table shrinks to its content,
     * a percentage column takes its share, the UA spacing is 2px, and a
     * collapsed row still sizes the columns. */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div><table id='auto'><tr><td>aa</td><td>bb</td></tr></table>"
            "<table id='pct'><tr><td id='p70'>a</td><td>b</td><td>c</td></tr></table>"
            "<table id='col'><tr><td id='short'>x</td></tr><tr id='hidden'><td>a much longer hidden cell</td></tr></table></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("table { border-spacing: 2px; } #pct { width: 400px; } #p70 { width: 70%; } #hidden { visibility: collapse; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *autot   = find_box_for_node(layout, find_html_id(root, "auto"));
        const tbox_layout_box *p70     = find_box_for_node(layout, find_html_id(root, "p70"));
        const tbox_layout_box *shortc  = find_box_for_node(layout, find_html_id(root, "short"));
        TBOX_TEST_REQUIRE(autot != NULL && p70 != NULL && shortc != NULL);
        TBOX_TEST_ASSERT(autot->content_box.width < 100.0);
        TBOX_TEST_ASSERT(fabs(p70->border_box.width - (400.0 - 8.0) * 0.7) < 1.0);
        TBOX_TEST_ASSERT(shortc->border_box.width > 100.0);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Plain direct-row tables also grow to satisfy a cell's min-width. */
    {
        tbox_html_document *doc        = parse_html_cstr("<table id='grid'><tr><td id='a'>A</td><td id='b'>B</td></tr></table>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#grid { width: 60px; } #a { min-width: 80px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 400.0, 300.0);
        const tbox_layout_box *grid    = find_box_for_node(layout, find_html_id(root, "grid"));
        const tbox_layout_box *a       = find_box_for_node(layout, find_html_id(root, "a"));
        const tbox_layout_box *b       = find_box_for_node(layout, find_html_id(root, "b"));
        TBOX_TEST_ASSERT(grid != NULL && a != NULL && b != NULL);
        if (grid != NULL && a != NULL && b != NULL) {
            TBOX_TEST_ASSERT(a->content_box.width >= 80.0);
            TBOX_TEST_ASSERT(grid->content_box.width >= a->border_box.width + b->border_box.width);
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(b->border_box.x, a->border_box.x + a->border_box.width));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Border-box dimensions include padding and border; line-height and
     * letter-spacing affect both line geometry and measured run width. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><p id='sized'>Hi</p><p id='line'>one<br>two</p>"
                                                         "<p id='spaced'>WWW</p><p id='ellip'>ABCDEFGHIJKLM</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("#sized { box-sizing: border-box; width: 120px; height: 40px;"
                                                        " padding: 10px; border: 2px solid black; }"
                                                        "#line { line-height: 30px; }"
                                                        "#spaced { letter-spacing: 4px; }"
                                                        "#ellip { width: 40px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 300.0, 300.0);
        const tbox_layout_box *sized   = find_box_for_node(layout, find_html_id(root, "sized"));
        const tbox_layout_box *line    = find_box_for_node(layout, find_html_id(root, "line"));
        const tbox_layout_box *spaced  = find_box_for_node(layout, find_html_id(root, "spaced"));
        const tbox_layout_box *ellip   = find_box_for_node(layout, find_html_id(root, "ellip"));
        TBOX_TEST_ASSERT(sized != NULL && line != NULL && spaced != NULL && ellip != NULL);
        if (sized != NULL && line != NULL && spaced != NULL && ellip != NULL) {
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(sized->border_box.width, 120.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(sized->border_box.height, 40.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(sized->content_box.width, 96.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(sized->content_box.height, 16.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(line->content_box.height, 60.0));
            TBOX_TEST_ASSERT(line->text_run_count == 2);
            if (line->text_run_count == 2)
                TBOX_TEST_ASSERT(tbox_test_double_approx_equal(line->text_runs[1].rect.y - line->text_runs[0].rect.y, 30.0));
            TBOX_TEST_ASSERT(spaced->text_run_count == 1);
            if (spaced->text_run_count == 1)
                TBOX_TEST_ASSERT(tbox_test_double_approx_equal(spaced->text_runs[0].rect.width, tbox_font_measure_text_spaced(spaced->text_runs[0].font, spaced->text_runs[0].text, 4.0)));
            TBOX_TEST_ASSERT(ellip->text_run_count > 0);
            if (ellip->text_run_count > 0) {
                const tbox_layout_text_run *last = &ellip->text_runs[ellip->text_run_count - 1];
                TBOX_TEST_ASSERT(string_view_equal_cstr(last->text, "\xe2\x80\xa6") || string_view_equal_cstr(last->text, "..."));
                TBOX_TEST_ASSERT(last->rect.x + last->rect.width <= ellip->content_box.x + ellip->content_box.width + 1e-6);
                TBOX_TEST_ASSERT(last->glyph_count > 0);
            }
            /* The cut run keeps one glyph per remaining character, ending
             * at its width, and its text ends where the dropped glyphs
             * began. */
            TBOX_TEST_ASSERT(ellip->text_run_count == 2);
            if (ellip->text_run_count == 2) {
                const tbox_layout_text_run *cut = &ellip->text_runs[0];
                TBOX_TEST_ASSERT(cut->text.size > 0 && cut->text.size < 13 && cut->glyph_count == cut->text.size);
                if (cut->glyph_count > 0) {
                    const tbox_glyph *end = &cut->glyphs[cut->glyph_count - 1];
                    TBOX_TEST_ASSERT(end->x + end->advance == cut->rect.width);
                }
            }
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Height constraints change the visible box without losing the full
     * content height needed for overflow-y: auto. */
    {
        tbox_html_document *doc         = parse_html_cstr("<div id='host'><div id='min'></div><div id='max'></div>"
                                                          "<div id='percent'></div><div id='conflict'></div>"
                                                          "<div id='border'></div><div id='scroll'>"
                                                          "<p>one</p><p>two</p><p>three</p></div></div>");
        const tbox_html_node *root      = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet      = parse_css_cstr("#host { height: 200px; }"
                                                         "#min { height: 20px; min-height: 80px; }"
                                                         "#max { height: 180px; max-height: 100px; }"
                                                         "#percent { height: 150px; max-height: 50%; }"
                                                         "#conflict { height: 50px; min-height: 120px; max-height: 80px; }"
                                                         "#border { box-sizing: border-box; height: 20px; min-height: 60px;"
                                                         " padding: 10px; border: 2px solid black; }"
                                                         "#scroll { max-height: 40px; overflow-y: auto; }"
                                                         "#scroll p { height: 25px; margin: 0; }");
        tbox_arena arena                = tbox_arena_create(0);
        tbox_css_cascade_source source  = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved       = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout   = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 400.0, 300.0);
        const tbox_layout_box *min      = find_box_for_node(layout, find_html_id(root, "min"));
        const tbox_layout_box *max      = find_box_for_node(layout, find_html_id(root, "max"));
        const tbox_layout_box *percent  = find_box_for_node(layout, find_html_id(root, "percent"));
        const tbox_layout_box *conflict = find_box_for_node(layout, find_html_id(root, "conflict"));
        const tbox_layout_box *border   = find_box_for_node(layout, find_html_id(root, "border"));
        const tbox_layout_box *scroll   = find_box_for_node(layout, find_html_id(root, "scroll"));
        TBOX_TEST_ASSERT(min && max && percent && conflict && border && scroll);
        if (min && max && percent && conflict && border && scroll) {
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(min->content_box.height, 80.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(max->content_box.height, 100.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(percent->content_box.height, 100.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(conflict->content_box.height, 120.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(border->border_box.height, 60.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(border->content_box.height, 36.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(scroll->content_box.height, 40.0));
            TBOX_TEST_ASSERT(tbox_test_double_approx_equal(scroll->scroll_content_height, 75.0));
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* break-word splits only overlong text, preserving every UTF-8 byte;
     * normal and nowrap retain their existing overflow behavior. */
    {
        tbox_html_document *doc        = parse_html_cstr("<div><p id='normal'>supercalifragilisticexpialidocious</p>"
                                                         "<p id='wrapped'>supercalifragilisticexpialidocious</p>"
                                                         "<p id='nowrap'>supercalifragilisticexpialidocious</p>"
                                                         "<p id='utf8'>éééééééééééééééé</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("p { width: 50px; } #wrapped, #utf8 { overflow-wrap: break-word; }"
                                                        "#nowrap { overflow-wrap: break-word; white-space: nowrap; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 300.0, 300.0);
        const tbox_layout_box *normal  = find_box_for_node(layout, find_html_id(root, "normal"));
        const tbox_layout_box *wrapped = find_box_for_node(layout, find_html_id(root, "wrapped"));
        const tbox_layout_box *nowrap  = find_box_for_node(layout, find_html_id(root, "nowrap"));
        const tbox_layout_box *utf8    = find_box_for_node(layout, find_html_id(root, "utf8"));
        TBOX_TEST_ASSERT(normal && wrapped && nowrap && utf8);
        if (normal && wrapped && nowrap && utf8) {
            const char *long_word = "supercalifragilisticexpialidocious";
            TBOX_TEST_ASSERT(normal->text_run_count == 1 && normal->text_runs[0].rect.width > 50.0);
            TBOX_TEST_ASSERT(nowrap->text_run_count == 1 && nowrap->text_runs[0].rect.width > 50.0);
            TBOX_TEST_ASSERT(wrapped->text_run_count > 1);
            size_t offset = 0;
            for (size_t i = 0; i < wrapped->text_run_count; i++) {
                const tbox_layout_text_run *run = &wrapped->text_runs[i];
                TBOX_TEST_ASSERT(run->rect.width <= 50.0 + 1e-6);
                TBOX_TEST_ASSERT(offset + run->text.size <= strlen(long_word));
                if (offset + run->text.size <= strlen(long_word))
                    TBOX_TEST_ASSERT(memcmp(run->text.data, long_word + offset, run->text.size) == 0);
                offset += run->text.size;
            }
            TBOX_TEST_ASSERT(offset == strlen(long_word));
            TBOX_TEST_ASSERT(utf8->text_run_count > 1);
            size_t codepoints = 0;
            for (size_t i = 0; i < utf8->text_run_count; i++) {
                const tbox_layout_text_run *run = &utf8->text_runs[i];
                TBOX_TEST_ASSERT(run->text.size % 2 == 0);
                TBOX_TEST_ASSERT(run->rect.width <= 50.0 + 1e-6);
                for (size_t j = 0; j + 1 < run->text.size; j += 2) {
                    TBOX_TEST_ASSERT((unsigned char)run->text.data[j] == 0xc3);
                    TBOX_TEST_ASSERT((unsigned char)run->text.data[j + 1] == 0xa9);
                    codepoints++;
                }
            }
            TBOX_TEST_ASSERT(codepoints == 16);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* anywhere contributes codepoint breaks to a flex item's automatic
     * minimum width; break-word keeps the whole word as its minimum. */
    {
        tbox_html_document *doc = parse_html_cstr("<main><div class='row'><div id='break'>supercalifragilisticexpialidocious</div><div class='badge'>side</div></div>"
            "<div class='row'><div id='any'>supercalifragilisticexpialidocious</div><div class='badge'>side</div></div></main>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(".row { display:flex; width:200px; } .badge { flex:0 0 40px; }"
            "#break, #any { flex:1 1 auto; } #break { overflow-wrap:break-word; } #any { overflow-wrap:anywhere; }");
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table resolved = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 300.0, 300.0);
        const tbox_layout_box *break_box = find_box_for_node(layout, find_html_id(root, "break"));
        const tbox_layout_box *any_box = find_box_for_node(layout, find_html_id(root, "any"));
        TBOX_TEST_ASSERT(break_box != NULL && any_box != NULL);
        if (break_box != NULL && any_box != NULL) {
            TBOX_TEST_ASSERT(break_box->content_box.width > any_box->content_box.width);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* New style attributes in layout: text-align-last, line-clamp,
     * aspect-ratio, translate, table-layout: fixed, break-spaces/tab-size
     * and small-caps. */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div>"
            "<p id=\"last\">aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo pp qq</p>"
            "<p id=\"clamp\">aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo pp qq rr ss tt uu vv ww xx yy zz</p>"
            "<div id=\"ratio\"></div><div id=\"move\"></div>"
            "<table id=\"fixed\"><tr><td id=\"c1\">a</td><td id=\"c2\">uma celula com bastante texto</td></tr></table>"
            "<p id=\"tabs\">\ta</p><p id=\"bs\">aa    bb</p><p id=\"caps\">Ab</p>"
            "</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(
            "p { width: 100px; font-size: 16px; }"
            "#last { text-align: justify; text-align-last: right; }"
            "#clamp { line-clamp: 2; }"
            "#ratio { width: 200px; aspect-ratio: 4 / 1; }"
            "#move { width: 50px; height: 20px; transform: translate(10px, 50%); }"
            "#fixed { table-layout: fixed; width: 300px; } #c1 { width: 60px; }"
            "#tabs { white-space: pre; tab-size: 4; } #bs { white-space: break-spaces; width: 400px; }"
            "#caps { font-variant: small-caps; width: 400px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);

        const tbox_layout_box *last = find_box_for_node(layout, find_html_id(root, "last"));
        TBOX_TEST_ASSERT(last != NULL && last->text_run_count > 1);
        if (last != NULL && last->text_run_count > 1) {
            const tbox_layout_text_run *final = &last->text_runs[last->text_run_count - 1];
            double right = last->content_box.x + last->content_box.width;
            TBOX_TEST_ASSERT(final->rect.x + final->rect.width > right - 0.5); /* last line flush right */
        }

        const tbox_layout_box *clamp = find_box_for_node(layout, find_html_id(root, "clamp"));
        TBOX_TEST_ASSERT(clamp != NULL);
        if (clamp != NULL && clamp->text_run_count > 0) {
            const tbox_layout_text_run *mark = &clamp->text_runs[clamp->text_run_count - 1];
            TBOX_TEST_ASSERT(string_view_equal_cstr(mark->text, "\xE2\x80\xA6") || string_view_equal_cstr(mark->text, "..."));
            double line = clamp->text_runs[0].rect.height;
            TBOX_TEST_ASSERT(clamp->content_box.height > 1.5 * line && clamp->content_box.height < 2.5 * line);
        }

        const tbox_layout_box *ratio = find_box_for_node(layout, find_html_id(root, "ratio"));
        TBOX_TEST_ASSERT(ratio != NULL && ratio->content_box.height == 50.0);

        const tbox_layout_box *move = find_box_for_node(layout, find_html_id(root, "move"));
        const tbox_layout_box *before = ratio;
        TBOX_TEST_ASSERT(move != NULL && before != NULL);
        if (move != NULL && before != NULL) {
            TBOX_TEST_ASSERT(move->border_box.x == before->border_box.x + 10.0);
            TBOX_TEST_ASSERT(move->border_box.y == before->margin_box.y + before->margin_box.height + 10.0);
        }

        const tbox_layout_box *c1 = find_box_for_node(layout, find_html_id(root, "c1"));
        const tbox_layout_box *c2 = find_box_for_node(layout, find_html_id(root, "c2"));
        TBOX_TEST_ASSERT(c1 != NULL && c2 != NULL);
        if (c1 != NULL && c2 != NULL) {
            TBOX_TEST_ASSERT(c1->border_box.width > 59.0 && c1->border_box.width < 61.0);
            TBOX_TEST_ASSERT(c2->border_box.width > 230.0);
        }

        const tbox_layout_box *tabs = find_box_for_node(layout, find_html_id(root, "tabs"));
        TBOX_TEST_ASSERT(tabs != NULL && tabs->text_run_count == 1 && string_view_equal_cstr(tabs->text_runs[0].text, "    a"));

        const tbox_layout_box *bs = find_box_for_node(layout, find_html_id(root, "bs"));
        TBOX_TEST_ASSERT(bs != NULL && bs->text_run_count == 1 && string_view_equal_cstr(bs->text_runs[0].text, "aa    bb"));

        const tbox_layout_box *caps = find_box_for_node(layout, find_html_id(root, "caps"));
        TBOX_TEST_ASSERT(caps != NULL && caps->text_run_count == 2);
        if (caps != NULL && caps->text_run_count == 2) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(caps->text_runs[0].text, "A") && string_view_equal_cstr(caps->text_runs[1].text, "B"));
            TBOX_TEST_ASSERT(caps->text_runs[1].font != caps->text_runs[0].font);
        }
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Break opportunities after a hyphen and a slash, also for
     * min-content; none before a digit nor inside "//". */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div><p id=\"hy\">xx ease-out</p><p id=\"url\">http://ab.com/cd</p><p id=\"num\">aaaaaaa-1</p>"
            "<div id=\"min\">aaaa-bbbb</div><div id=\"whole\">aaaabbbb</div></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(
            "p { font-size: 16px; width: 60px; } #min, #whole { width: min-content; font-size: 16px; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
        const tbox_layout_box *hy      = find_box_for_node(layout, find_html_id(root, "hy"));
        const tbox_layout_box *url     = find_box_for_node(layout, find_html_id(root, "url"));
        const tbox_layout_box *num     = find_box_for_node(layout, find_html_id(root, "num"));
        TBOX_TEST_REQUIRE(hy != NULL && url != NULL && num != NULL);
        TBOX_TEST_ASSERT(hy->text_run_count == 2 && string_view_equal_cstr(hy->text_runs[1].text, "out"));
        TBOX_TEST_ASSERT(url->text_run_count >= 2 && string_view_equal_cstr(url->text_runs[0].text, "http://"));
        TBOX_TEST_ASSERT(num->text_run_count == 1);
        const tbox_layout_box *min   = find_box_for_node(layout, find_html_id(root, "min"));
        const tbox_layout_box *whole = find_box_for_node(layout, find_html_id(root, "whole"));
        TBOX_TEST_REQUIRE(min != NULL && whole != NULL);
        TBOX_TEST_ASSERT(min->content_box.width < whole->content_box.width * 0.75);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Intrinsic width keywords, hanging indent, soft hyphens, balance and
     * display: list-item markers. */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div>"
            "<div id=\"min\">aa bbbb c</div><div id=\"max\">aa bbbb c</div><div id=\"fit\">aa bbbb c</div>"
            "<p id=\"hang\">aa bb cc dd ee ff gg hh ii jj</p>"
            "<p id=\"shy\">xx extra&shy;ordinario</p>"
            "<p id=\"shy2\">xx extra&shy;ordinario</p>"
            "<p id=\"bal\">aa bb cc dd ee ff gg hh</p>"
            "<p id=\"item\">texto</p>"
            "</div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(
            "#min { width: min-content; } #max { width: max-content; } #fit { width: fit-content; }"
            "p { font-size: 16px; }"
            "#hang { width: 120px; text-indent: 20px hanging; }"
            "#shy, #shy2 { width: 90px; } #shy2 { hyphenate-character: \"~\"; }"
            "#bal { width: 120px; text-wrap: balance; }"
            "#item { display: list-item; list-style-type: square; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);

        const tbox_layout_box *min = find_box_for_node(layout, find_html_id(root, "min"));
        const tbox_layout_box *max = find_box_for_node(layout, find_html_id(root, "max"));
        const tbox_layout_box *fit = find_box_for_node(layout, find_html_id(root, "fit"));
        TBOX_TEST_ASSERT(min != NULL && max != NULL && fit != NULL);
        if (min != NULL && max != NULL && fit != NULL) {
            TBOX_TEST_ASSERT(min->content_box.width < max->content_box.width);
            TBOX_TEST_ASSERT(fit->content_box.width == max->content_box.width && max->content_box.width < 200.0);
        }

        const tbox_layout_box *hang = find_box_for_node(layout, find_html_id(root, "hang"));
        TBOX_TEST_ASSERT(hang != NULL && hang->text_run_count >= 2);
        if (hang != NULL && hang->text_run_count >= 2) {
            TBOX_TEST_ASSERT(hang->text_runs[0].rect.x == hang->content_box.x);
            TBOX_TEST_ASSERT(hang->text_runs[1].rect.x == hang->content_box.x + 20.0);
        }

        const tbox_layout_box *shy = find_box_for_node(layout, find_html_id(root, "shy"));
        TBOX_TEST_ASSERT(shy != NULL && shy->text_run_count == 2);
        if (shy != NULL && shy->text_run_count == 2) {
            TBOX_TEST_ASSERT(string_view_equal_cstr(shy->text_runs[0].text, "xx extra-"));
            TBOX_TEST_ASSERT(string_view_equal_cstr(shy->text_runs[1].text, "ordinario"));
        }
        const tbox_layout_box *shy2 = find_box_for_node(layout, find_html_id(root, "shy2"));
        TBOX_TEST_ASSERT(shy2 != NULL && shy2->text_run_count == 2);
        if (shy2 != NULL && shy2->text_run_count == 2)
            TBOX_TEST_ASSERT(string_view_equal_cstr(shy2->text_runs[0].text, "xx extra~"));

        const tbox_layout_box *bal = find_box_for_node(layout, find_html_id(root, "bal"));
        TBOX_TEST_ASSERT(bal != NULL && bal->text_run_count == 2);
        if (bal != NULL && bal->text_run_count == 2) {
            double first = bal->text_runs[0].rect.width, second = bal->text_runs[1].rect.width;
            TBOX_TEST_ASSERT(first - second < 30.0 && second - first < 30.0); /* about equal */
        }

        const tbox_layout_box *item = find_box_for_node(layout, find_html_id(root, "item"));
        TBOX_TEST_ASSERT(item != NULL && item->text_run_count == 2);
        if (item != NULL && item->text_run_count == 2)
            TBOX_TEST_ASSERT(item->text_runs[1].rect.x < item->content_box.x);
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Inherited OpenType options reach anonymous inline boxes, not just
     * explicit spans. Their run width must match the selected face. */
    {
        size_t ot_size = 0;
        char *ot_data = read_file(TBOX_TEST_ASSETS_DIR "/opentype-sans.ttf", &ot_size);
        TBOX_TEST_REQUIRE(ot_data != NULL);
        tbox_font_face_cache *ot_fonts = tbox_font_face_cache_create(ot_data, ot_size, ot_data, ot_size, NULL, NULL, NULL);
        free(ot_data);
        TBOX_TEST_REQUIRE(ot_fonts != NULL);
        tbox_html_document *doc = parse_html_cstr("<section><div id='on'>office<p></p></div><div id='off'>office<p></p></div></section>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr("section, div, p { display: block; } div { font-size: 24px; } #off { font-variant-ligatures: none; font-language-override: 'TRK'; }");
        tbox_arena arena = tbox_arena_create(0);
        tbox_css_cascade_source source = {sheet, TBOX_CSS_ORIGIN_AUTHOR};
        tbox_style_table table = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout = tbox_layout_build(&arena, root, &table, ot_fonts, NULL, 800, 600);
        const tbox_layout_box *on = find_box_for_node(layout, find_html_id(root, "on"));
        const tbox_layout_box *off = find_box_for_node(layout, find_html_id(root, "off"));
        TBOX_TEST_REQUIRE(on != NULL && off != NULL && on->first_child != NULL && off->first_child != NULL);
        on = on->first_child;
        off = off->first_child;
        TBOX_TEST_REQUIRE(on->text_run_count == 1 && off->text_run_count == 1);
        TBOX_TEST_ASSERT(on->text_runs[0].glyph_count == (TBOX_TEST_COMPLEX_SHAPING ? 4u : 6u));
        TBOX_TEST_ASSERT(off->text_runs[0].glyph_count == 6);
        const tbox_style *style = tbox_style_table_find(&table, find_html_id(root, "off"));
        const tbox_font_face *face = tbox_layout_style_face(ot_fonts, style);
        TBOX_TEST_ASSERT(face == off->text_runs[0].font && face != on->text_runs[0].font);
        TBOX_TEST_ASSERT(off->text_runs[0].rect.width == tbox_font_measure_text(face, tbox_string_view_make("office", 6)));
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
        tbox_font_face_cache_destroy(ot_fonts);
    }

    failures += tbox_test_grid_run(fonts);
    failures += tbox_test_inline_typography_run(fonts);
    /* Floats (CSS 2.1 section 9.5): lines beside a float are shortened
     * while the block itself passes under it; floats stack side by side
     * and drop below when they do not fit; clear; a flow-root contains its
     * float and an overflow block sits beside it; a float among the words
     * of a paragraph; shape-outside: circle() lets lines in near its top. */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div><div class='g'><div id='a'><div id='f1'></div><p id='p1'>aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo pp qq rr ss tt uu vv ww xx yy zz</p></div></div>"
            "<div class='g'><div id='b'><div class='s' id='s1'></div><div class='s' id='s2'></div><div class='s' id='s3'></div><div class='s' id='s4'></div>"
            "<div id='cl'>x</div></div></div>"
            "<div class='g'><div id='root'><div class='t'></div>x</div>"
            "<div id='plain'><div class='t'></div>x</div></div>"
            "<div class='g'><div id='c'><div id='f2'></div><div id='ovf'>x</div></div></div>"
            "<div class='g'><div id='d'><p id='p2'>aa bb <span id='f3'></span>cc dd ee ff gg hh ii jj kk ll mm nn oo pp</p></div></div>"
            "<div class='g'><div id='e'><div id='circ'></div><p id='p3'>aa bb cc dd ee ff gg hh ii jj kk ll mm nn oo pp qq rr ss tt uu vv ww xx yy zz aa bb cc dd ee ff gg hh ii jj kk</p></div></div></div>");
        const tbox_html_node *root = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet = parse_css_cstr(
            "body { margin: 0; } div, p { margin: 0; } .g { display: flow-root; } p { font-size: 16px; line-height: 20px; }"
            "#a, #b, #c, #d, #e { width: 300px; }"
            "#f1 { float: left; width: 50px; height: 50px; margin-right: 10px; }"
            ".s { float: left; width: 90px; height: 30px; } #s4 { float: right; width: 100px; height: 40px; }"
            "#cl { clear: both; height: 10px; }"
            "#root { display: flow-root; width: 100px; } #plain { width: 100px; } .t { float: left; width: 20px; height: 80px; }"
            "#f2 { float: right; width: 80px; height: 40px; } #ovf { overflow: hidden; }"
            "#f3 { float: right; width: 40px; height: 30px; }"
            "#circ { float: left; width: 100px; height: 100px; shape-outside: circle(); }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table resolved      = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &resolved, fonts, NULL, 800.0, 600.0);
#define FLOAT_BOX(id) find_box_for_node(layout, find_html_id(root, id))
        const tbox_layout_box *a = FLOAT_BOX("a"), *f1 = FLOAT_BOX("f1"), *p1 = FLOAT_BOX("p1");
        TBOX_TEST_ASSERT(a != NULL && f1 != NULL && p1 != NULL);
        if (a != NULL && f1 != NULL && p1 != NULL && p1->text_run_count > 3) {
            TBOX_TEST_ASSERT(f1->margin_box.x == a->content_box.x && f1->margin_box.y == a->content_box.y);
            TBOX_TEST_ASSERT(p1->border_box.x == a->content_box.x && p1->border_box.width == 300.0); /* the block passes under */
            TBOX_TEST_ASSERT(p1->text_runs[0].rect.x == a->content_box.x + 60.0);                     /* its lines do not */
            const tbox_layout_text_run *last = &p1->text_runs[p1->text_run_count - 1];
            TBOX_TEST_ASSERT(last->rect.y >= f1->margin_box.y + 50.0 && last->rect.x == a->content_box.x);
            TBOX_TEST_ASSERT(a->content_box.height == p1->margin_box.height); /* a plain block does not contain the float */
        }
        const tbox_layout_box *b = FLOAT_BOX("b"), *s1 = FLOAT_BOX("s1"), *s2 = FLOAT_BOX("s2"), *s3 = FLOAT_BOX("s3"), *s4 = FLOAT_BOX("s4"), *cl = FLOAT_BOX("cl");
        TBOX_TEST_ASSERT(b != NULL && s1 != NULL && s2 != NULL && s3 != NULL && s4 != NULL && cl != NULL);
        if (b != NULL && s1 != NULL && s2 != NULL && s3 != NULL && s4 != NULL && cl != NULL) {
            double x = b->content_box.x, y = b->content_box.y;
            TBOX_TEST_ASSERT(s1->margin_box.x == x && s2->margin_box.x == x + 90.0 && s3->margin_box.x == x + 180.0);
            TBOX_TEST_ASSERT(s3->margin_box.y == y);
            /* 100px do not fit in the 30px left: below the floats, at the right. */
            TBOX_TEST_ASSERT(s4->margin_box.y == y + 30.0 && s4->margin_box.x == x + 200.0);
            TBOX_TEST_ASSERT(cl->border_box.y == y + 70.0); /* clear: both */
        }
        const tbox_layout_box *flow_root = FLOAT_BOX("root"), *plain = FLOAT_BOX("plain");
        TBOX_TEST_ASSERT(flow_root != NULL && plain != NULL);
        if (flow_root != NULL && plain != NULL) {
            TBOX_TEST_ASSERT(flow_root->content_box.height == 80.0);
            TBOX_TEST_ASSERT(plain->content_box.height < 80.0);
        }
        const tbox_layout_box *c = FLOAT_BOX("c"), *f2 = FLOAT_BOX("f2"), *ovf = FLOAT_BOX("ovf");
        TBOX_TEST_ASSERT(c != NULL && f2 != NULL && ovf != NULL);
        if (c != NULL && f2 != NULL && ovf != NULL) {
            TBOX_TEST_ASSERT(f2->margin_box.x == c->content_box.x + 220.0);
            TBOX_TEST_ASSERT(ovf->border_box.x == c->content_box.x && ovf->border_box.width == 220.0);
            TBOX_TEST_ASSERT(c->content_box.height < 40.0);
        }
        const tbox_layout_box *d = FLOAT_BOX("d"), *p2 = FLOAT_BOX("p2"), *f3 = FLOAT_BOX("f3");
        TBOX_TEST_ASSERT(d != NULL && p2 != NULL && f3 != NULL);
        if (d != NULL && p2 != NULL && f3 != NULL && p2->text_run_count > 0) {
            TBOX_TEST_ASSERT(f3->parent == p2);
            TBOX_TEST_ASSERT(f3->margin_box.x == d->content_box.x + 260.0 && f3->margin_box.y == p2->content_box.y);
            TBOX_TEST_ASSERT(p2->text_runs[0].rect.x + p2->text_runs[0].rect.width <= f3->margin_box.x);
            /* the words around the float stay on one line */
            TBOX_TEST_ASSERT(p2->text_runs[0].text.size > 8 && memcmp(p2->text_runs[0].text.data, "aa bb cc", 8) == 0);
        }
        const tbox_layout_box *e = FLOAT_BOX("e"), *p3 = FLOAT_BOX("p3");
        TBOX_TEST_ASSERT(e != NULL && p3 != NULL);
        if (e != NULL && p3 != NULL && p3->text_run_count >= 4) {
            double first = p3->text_runs[0].rect.x - e->content_box.x, third = p3->text_runs[2].rect.x - e->content_box.x;
            TBOX_TEST_ASSERT(first < 100.0 && first > 50.0); /* the circle is narrow at its top */
            TBOX_TEST_ASSERT(third > first && third <= 100.0);
        }
#undef FLOAT_BOX
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    /* Bidi (docs/09-texto-e-fontes.md, "Texto bidirecional"): <bdo dir=rtl>
     * draws its text right to left; an rtl paragraph puts a Hebrew word
     * right of the Latin one that follows it; an isolate keeps the number
     * after it on its own side; pure left-to-right text keeps one run. */
    {
        tbox_html_document *doc = parse_html_cstr(
            "<div><p id=\"bdo\">ab <bdo dir=\"rtl\">cd ef</bdo> gh</p>"
            "<p id=\"rtl\" style=\"direction: rtl\">\xd7\x90\xd7\x91 cd</p>"
            "<p id=\"normal\">u <span style=\"direction: rtl\">\xd7\x90</span> 5</p>"
            "<p id=\"isolate\">u <span dir=\"rtl\">\xd7\x90</span> 5</p>"
            "<p id=\"plain\">ab <span>cd</span> ef</p></div>");
        const tbox_html_node *root     = tbox_html_document_root(doc);
        tbox_css_stylesheet *sheet     = parse_css_cstr("div, p { display: block; } p { width: 300px; } span, bdo { display: inline; }");
        tbox_arena arena               = tbox_arena_create(0);
        tbox_css_cascade_source source = { sheet, TBOX_CSS_ORIGIN_AUTHOR };
        tbox_style_table table         = tbox_style_resolve_tree(&arena, root, &source, 1);
        const tbox_layout_box *layout  = tbox_layout_build(&arena, root, &table, fonts, NULL, 800.0, 600.0);

        const tbox_layout_box *bdo = find_box_for_node(layout, find_html_id(root, "bdo"));
        TBOX_TEST_REQUIRE(bdo != NULL && bdo->text_run_count == 3);
        const tbox_layout_text_run *reversed = &bdo->text_runs[1];
        TBOX_TEST_ASSERT(string_view_equal_cstr(reversed->text, "cd ef"));
        TBOX_TEST_ASSERT(reversed->glyph_count == 5 && reversed->glyphs[0].cluster == 4 && reversed->glyphs[4].cluster == 0);
        TBOX_TEST_ASSERT(reversed->glyphs[0].x < reversed->glyphs[4].x);
        TBOX_TEST_ASSERT(bdo->text_runs[0].rect.x < reversed->rect.x && reversed->rect.x < bdo->text_runs[2].rect.x);

        const tbox_layout_box *rtl = find_box_for_node(layout, find_html_id(root, "rtl"));
        TBOX_TEST_REQUIRE(rtl != NULL && rtl->text_run_count == 1);
        const tbox_layout_text_run *mixed = &rtl->text_runs[0];
        TBOX_TEST_ASSERT(mixed->glyph_count == 5 && mixed->glyphs[0].cluster == 5); /* "cd" leftmost */
        TBOX_TEST_ASSERT(mixed->glyphs[4].cluster == 0);                            /* alef rightmost */
        TBOX_TEST_ASSERT(mixed->rect.x + mixed->rect.width > rtl->content_box.x + rtl->content_box.width - 1.0); /* start = right */

        /* "u א 5": with normal the number joins the Hebrew run (5 left of
         * alef); isolated, it stays after it. */
        const tbox_layout_box *normal  = find_box_for_node(layout, find_html_id(root, "normal"));
        const tbox_layout_box *isolate = find_box_for_node(layout, find_html_id(root, "isolate"));
        TBOX_TEST_REQUIRE(normal != NULL && isolate != NULL && normal->text_run_count == 3 && isolate->text_run_count == 3);
        TBOX_TEST_ASSERT(string_view_equal_cstr(normal->text_runs[1].text, "5") && string_view_equal_cstr(normal->text_runs[2].text, "\xd7\x90"));
        TBOX_TEST_ASSERT(string_view_equal_cstr(isolate->text_runs[1].text, "\xd7\x90") && string_view_equal_cstr(isolate->text_runs[2].text, "5"));

        const tbox_layout_box *plain = find_box_for_node(layout, find_html_id(root, "plain"));
        TBOX_TEST_REQUIRE(plain != NULL && plain->text_run_count == 3);
        TBOX_TEST_ASSERT(string_view_equal_cstr(plain->text_runs[0].text, "ab") && plain->text_runs[0].glyphs[0].cluster == 0);

        /* The caret of an input: plain text is the prefix width; after the
         * Hebrew word in "אב cd" (rtl) it sits at that word's left edge. */
        const tbox_font_face *face = regular_16;
        tbox_string_view value     = tbox_string_view_make("\xd7\x90\xd7\x91 cd", 7);
        TBOX_TEST_ASSERT(tbox_layout_bidi_caret_x(face, 0.0, tbox_string_view_make("abc", 3), 2, false) == tbox_text_prefix_width(face, 0.0, tbox_string_view_make("abc", 3), 2));
        double total = tbox_font_measure_text(face, value);
        double hebrew = tbox_font_measure_text(face, tbox_string_view_make("\xd7\x90\xd7\x91", 4));
        TBOX_TEST_ASSERT(tbox_test_double_approx_equal(tbox_layout_bidi_caret_x(face, 0.0, value, 0, true), total));
        TBOX_TEST_ASSERT(tbox_test_double_approx_equal(tbox_layout_bidi_caret_x(face, 0.0, value, 4, true), total - hebrew));
        tbox_arena_destroy(&arena);
        tbox_css_stylesheet_destroy(sheet);
        tbox_html_document_destroy(doc);
    }

    failures += tbox_test_flow_run(fonts);
    failures += tbox_test_inline_breaks_run(fonts);
    failures += tbox_test_positioned_run(fonts);
    failures += tbox_test_table_flow_run(fonts);
    failures += tbox_test_multicol_run(fonts);
    failures += tbox_test_motion_layout_run(fonts);
    failures += tbox_test_writing_mode_run(fonts);
    tbox_font_face_cache_destroy(fonts);
    free(font_data);

    return failures;
}
