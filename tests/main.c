#include <stdio.h>
#include <string.h>

typedef int (*tbox_test_group_fn)(void);

typedef struct tbox_test_group {
    const char *name;
    tbox_test_group_fn run;
} tbox_test_group;

int tbox_test_arena_run(void);
int tbox_test_list_run(void);
int tbox_test_vector_run(void);
int tbox_test_string_run(void);
int tbox_test_number_run(void);
int tbox_test_bidi_run(void);
int tbox_test_grapheme_run(void);
int tbox_test_debug_run(void);
int tbox_test_html_parser_tokenizer_run(void);
int tbox_test_html_parser_tree_run(void);
int tbox_test_html_xpath_run(void);
int tbox_test_css_parser_tokenizer_run(void);
int tbox_test_css_parser_parser_run(void);
int tbox_test_css_selector_run(void);
int tbox_test_css_cascade_run(void);
int tbox_test_css_cascade_named_color_run(void);
int tbox_test_css_cascade_color_convert_run(void);
int tbox_test_css_cascade_color_parse_run(void);
int tbox_test_style_run(void);
int tbox_test_font_run(void);
int tbox_test_image_run(void);
int tbox_test_layout_run(void);
int tbox_test_render_run(void);
int tbox_test_output_raster_run(void);
int tbox_test_context_run(void);
int tbox_test_container_queries_run(void);

static const tbox_test_group tbox_test_groups[] = {
    { "arena",                     tbox_test_arena_run                     },
    { "list",                      tbox_test_list_run                      },
    { "vector",                    tbox_test_vector_run                    },
    { "string",                    tbox_test_string_run                    },
    { "number",                    tbox_test_number_run                    },
    { "bidi",                      tbox_test_bidi_run                      },
    { "grapheme",                  tbox_test_grapheme_run                  },
    { "debug",                     tbox_test_debug_run                     },
    { "html_parser_tokenizer",     tbox_test_html_parser_tokenizer_run     },
    { "html_parser_tree",          tbox_test_html_parser_tree_run          },
    { "html_xpath",                tbox_test_html_xpath_run                },
    { "css_parser_tokenizer",      tbox_test_css_parser_tokenizer_run      },
    { "css_parser_parser",         tbox_test_css_parser_parser_run         },
    { "css_selector",              tbox_test_css_selector_run              },
    { "css_cascade",               tbox_test_css_cascade_run               },
    { "css_cascade_named_color",   tbox_test_css_cascade_named_color_run   },
    { "css_cascade_color_convert", tbox_test_css_cascade_color_convert_run },
    { "css_cascade_color_parse",   tbox_test_css_cascade_color_parse_run   },
    { "style",                     tbox_test_style_run                     },
    { "font",                      tbox_test_font_run                      },
    { "image",                     tbox_test_image_run                     },
    { "layout",                    tbox_test_layout_run                    },
    { "render",                    tbox_test_render_run                    },
    { "output_raster",             tbox_test_output_raster_run             },
    { "context",                   tbox_test_context_run                   },
    { "container_queries",         tbox_test_container_queries_run         },
};

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <group>\n", argv[0]);
        return 2;
    }

    size_t group_count = sizeof(tbox_test_groups) / sizeof(tbox_test_groups[0]);
    for (size_t i = 0; i < group_count; i++) {
        if (strcmp(argv[1], tbox_test_groups[i].name) == 0) {
            return tbox_test_groups[i].run();
        }
    }

    fprintf(stderr, "unknown test group: %s\n", argv[1]);
    return 2;
}
