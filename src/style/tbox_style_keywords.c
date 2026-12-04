#include "css_cascade/tbox_css_cascade_internal.h"
#include "style/tbox_style_internal.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>

#include "base/tbox_string.h"
#include "base/tbox_number.h"

/* One tbox_style member (or array element) a property sets, or one member
 * of an out-of-line group (offset and size then within the group). */
typedef struct tbox_style_field {
    size_t offset, size;
    tbox_style_group group;
} tbox_style_field;

#define TBOX_STYLE_FIELD(member) { offsetof(tbox_style, member), sizeof(((tbox_style *)0)->member), TBOX_STYLE_GROUP_INLINE }
#define TBOX_STYLE_GROUP_FIELD(group, type, member) { offsetof(type, member), sizeof(((type *)0)->member), group }
#define TBOX_STYLE_MASKS_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_MASKS, tbox_style_masks, member)
#define TBOX_STYLE_GRID_FIELD(member)  TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_GRID, tbox_style_grid_templates, member)
#define TBOX_STYLE_BORDER_IMAGE_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_BORDER_IMAGE, tbox_style_border_image, member)
#define TBOX_STYLE_MARKERS_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_MARKERS, tbox_style_markers, member)
#define TBOX_STYLE_BACKGROUND_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_BACKGROUND, tbox_style_background_source, member)
#define TBOX_STYLE_TRANSFORMS_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_TRANSFORMS, tbox_style_transforms, member)
#define TBOX_STYLE_FONT_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_FONT, tbox_style_font_settings, member)
#define TBOX_STYLE_GRID_PLACEMENT_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_GRID_PLACEMENT, tbox_style_grid_placement, member)
#define TBOX_STYLE_ANIMATION_FIELD(member) TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_ANIMATION, tbox_style_animation_lists, member)
/* A whole out-of-line group: overlaps every field of it. */
#define TBOX_STYLE_WHOLE_GROUP(group, type) { 0, sizeof(type), group }
#define TBOX_STYLE_MAX_FIELDS 24

typedef struct tbox_style_property_fields {
    const char *name;
    bool inherited;
    tbox_style_field fields[TBOX_STYLE_MAX_FIELDS]; /* ends at the first zero size */
} tbox_style_property_fields;

/* Every property with a fixed set of fields. Box-side families (margin,
 * padding, inset, border) are matched by tbox_style_side_fields instead. */
static const tbox_style_property_fields tbox_style_properties[] = {
    { "fill", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, fill) } },
    { "stroke", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, stroke) } },
    { "stroke-width", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, width) } },
    { "stroke-dashoffset", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, dashoffset) } },
    { "stroke-dasharray", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, dashes), TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, dash_count) } },
    { "fill-opacity", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, fill_opacity) } },
    { "stroke-opacity", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, stroke_opacity) } },
    { "stroke-miterlimit", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, miterlimit) } },
    { "stroke-linecap", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, linecap) } },
    { "stroke-linejoin", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, linejoin) } },
    { "fill-rule", true, { TBOX_STYLE_GROUP_FIELD(TBOX_STYLE_GROUP_SVG, tbox_style_svg_paint, evenodd) } },
    { "marker", true, { TBOX_STYLE_MARKERS_FIELD(marker_urls) } },
    { "marker-start", true, { TBOX_STYLE_MARKERS_FIELD(marker_urls[0]) } },
    { "marker-mid", true, { TBOX_STYLE_MARKERS_FIELD(marker_urls[1]) } },
    { "marker-end", true, { TBOX_STYLE_MARKERS_FIELD(marker_urls[2]) } },
    { "mask-type", false, { TBOX_STYLE_FIELD(mask_type_alpha) } },
    { "paint-order", true, { TBOX_STYLE_FIELD(paint_order) } },
    { "-webkit-text-stroke", true, { TBOX_STYLE_FIELD(text_stroke_width), TBOX_STYLE_FIELD(text_stroke_color), TBOX_STYLE_FIELD(text_stroke_current_color) } },
    { "-webkit-text-stroke-width", true, { TBOX_STYLE_FIELD(text_stroke_width) } },
    { "-webkit-text-stroke-color", true, { TBOX_STYLE_FIELD(text_stroke_color), TBOX_STYLE_FIELD(text_stroke_current_color) } },

    { "display",                    false, { TBOX_STYLE_FIELD(display), TBOX_STYLE_FIELD(display_list_item), TBOX_STYLE_FIELD(display_flow_root) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "overflow",                   false, { TBOX_STYLE_FIELD(overflow_x), TBOX_STYLE_FIELD(overflow_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "overflow-x",                 false, { TBOX_STYLE_FIELD(overflow_x) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "overflow-y",                 false, { TBOX_STYLE_FIELD(overflow_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "box-sizing",                 false, { TBOX_STYLE_FIELD(box_sizing) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "visibility",                 true,  { TBOX_STYLE_FIELD(visibility_hidden), TBOX_STYLE_FIELD(visibility_collapse) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "text-overflow",              false, { TBOX_STYLE_FIELD(text_overflow), TBOX_STYLE_FIELD(text_overflow_string) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "white-space",                true,  { TBOX_STYLE_FIELD(white_space) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "white-space-collapse",       true,  { TBOX_STYLE_FIELD(white_space) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "text-wrap-mode",             true,  { TBOX_STYLE_FIELD(white_space) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "text-wrap",                  true,  { TBOX_STYLE_FIELD(white_space), TBOX_STYLE_FIELD(text_wrap_balance) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "text-wrap-style",            true,  { TBOX_STYLE_FIELD(text_wrap_balance) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "tab-size",                   true,  { TBOX_STYLE_FIELD(tab_size) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "overflow-wrap",              true,  { TBOX_STYLE_FIELD(overflow_wrap_break_word), TBOX_STYLE_FIELD(overflow_wrap_anywhere) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        },
    { "word-wrap",                  true,  { TBOX_STYLE_FIELD(overflow_wrap_break_word), TBOX_STYLE_FIELD(overflow_wrap_anywhere) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        },
    { "word-break",                 true,  { TBOX_STYLE_FIELD(word_break_all), TBOX_STYLE_FIELD(word_break_keep_all) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "line-break",                 true,  { TBOX_STYLE_FIELD(line_break_anywhere) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       },
    { "text-transform",             true,  { TBOX_STYLE_FIELD(text_transform) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            },
    { "hyphens",                    true,  { TBOX_STYLE_FIELD(hyphens_none) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "hyphenate-character",        true,  { TBOX_STYLE_FIELD(hyphenate_character) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       },
    { "list-style",                 true,  { TBOX_STYLE_FIELD(list_style_type), TBOX_STYLE_MARKERS_FIELD(list_style_custom), TBOX_STYLE_FIELD(list_style_inside), TBOX_STYLE_MARKERS_FIELD(list_style_image) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "list-style-image",           true,  { TBOX_STYLE_MARKERS_FIELD(list_style_image) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "list-style-type",            true,  { TBOX_STYLE_FIELD(list_style_type), TBOX_STYLE_MARKERS_FIELD(list_style_custom) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "list-style-position",        true,  { TBOX_STYLE_FIELD(list_style_inside) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "pointer-events",             true,  { TBOX_STYLE_FIELD(pointer_events_none) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       },
    { "user-select",                false, { TBOX_STYLE_FIELD(user_select) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "cursor",                     true,  { TBOX_STYLE_FIELD(cursor) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "width",                      false, { TBOX_STYLE_FIELD(width), TBOX_STYLE_FIELD(width_keyword) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "inline-size",                false, { TBOX_STYLE_FIELD(width), TBOX_STYLE_FIELD(width_keyword) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "height",                     false, { TBOX_STYLE_FIELD(height), TBOX_STYLE_FIELD(height_keyword) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "block-size",                 false, { TBOX_STYLE_FIELD(height), TBOX_STYLE_FIELD(height_keyword) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "min-width",                  false, { TBOX_STYLE_FIELD(min_width) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "min-inline-size",            false, { TBOX_STYLE_FIELD(min_width) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "max-width",                  false, { TBOX_STYLE_FIELD(max_width) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "max-inline-size",            false, { TBOX_STYLE_FIELD(max_width) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "min-height",                 false, { TBOX_STYLE_FIELD(min_height) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "min-block-size",             false, { TBOX_STYLE_FIELD(min_height) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "max-height",                 false, { TBOX_STYLE_FIELD(max_height) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "max-block-size",             false, { TBOX_STYLE_FIELD(max_height) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "aspect-ratio",               false, { TBOX_STYLE_FIELD(aspect_ratio) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "text-indent",                true,  { TBOX_STYLE_FIELD(text_indent), TBOX_STYLE_FIELD(text_indent_hanging), TBOX_STYLE_FIELD(text_indent_each_line) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "word-spacing",               true,  { TBOX_STYLE_FIELD(word_spacing) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "letter-spacing",             true,  { TBOX_STYLE_FIELD(letter_spacing) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            },
    { "line-height",                true,  { TBOX_STYLE_FIELD(line_height_kind), TBOX_STYLE_FIELD(line_height_value) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "color",                      true,  { TBOX_STYLE_FIELD(color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "background-color",           false, { TBOX_STYLE_FIELD(background_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "background",                 false, { TBOX_STYLE_FIELD(background_color), TBOX_STYLE_BACKGROUND_FIELD(image), TBOX_STYLE_BACKGROUND_FIELD(gradient), TBOX_STYLE_FIELD(background_size), TBOX_STYLE_FIELD(background_size_kind), TBOX_STYLE_FIELD(background_position), TBOX_STYLE_FIELD(background_repeat_x), TBOX_STYLE_FIELD(background_repeat_y), TBOX_STYLE_FIELD(background_repeat_mode_x), TBOX_STYLE_FIELD(background_repeat_mode_y), TBOX_STYLE_FIELD(background_attachment_fixed), TBOX_STYLE_FIELD(background_clip), TBOX_STYLE_FIELD(background_origin), TBOX_STYLE_FIELD(background_layers), TBOX_STYLE_FIELD(background_layer_count) } },
    { "background-image",           false, { TBOX_STYLE_BACKGROUND_FIELD(image), TBOX_STYLE_BACKGROUND_FIELD(gradient), TBOX_STYLE_FIELD(background_layers), TBOX_STYLE_FIELD(background_layer_count) }                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "background-size",            false, { TBOX_STYLE_FIELD(background_size), TBOX_STYLE_FIELD(background_size_kind) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "background-position",        false, { TBOX_STYLE_FIELD(background_position) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       },
    { "background-position-x",      false, { TBOX_STYLE_FIELD(background_position[0]) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "background-position-y",      false, { TBOX_STYLE_FIELD(background_position[1]) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "background-repeat",          false, { TBOX_STYLE_FIELD(background_repeat_x), TBOX_STYLE_FIELD(background_repeat_y), TBOX_STYLE_FIELD(background_repeat_mode_x), TBOX_STYLE_FIELD(background_repeat_mode_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                        },
    { "background-attachment",      false, { TBOX_STYLE_FIELD(background_attachment_fixed), TBOX_STYLE_FIELD(background_layers) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "background-clip",            false, { TBOX_STYLE_FIELD(background_clip) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "background-origin",          false, { TBOX_STYLE_FIELD(background_origin) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "font-size",                  true,  { TBOX_STYLE_FIELD(font_size) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "font-weight",                true,  { TBOX_STYLE_FIELD(font_weight), TBOX_STYLE_FIELD(font_weight_bold) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "font-family",                true,  { TBOX_STYLE_FIELD(font_family) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "font-style",                 true,  { TBOX_STYLE_FIELD(font_italic) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "font-stretch",               true,  { TBOX_STYLE_FIELD(font_stretch) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "font-variant", true, { TBOX_STYLE_FIELD(font_small_caps), TBOX_STYLE_FIELD(font_variant_ligatures), TBOX_STYLE_FIELD(font_variant_numeric), TBOX_STYLE_FIELD(font_variant_east_asian), TBOX_STYLE_FIELD(font_variant_alternates), TBOX_STYLE_FIELD(font_variant_position) } },
    { "font-variant-caps",          true,  { TBOX_STYLE_FIELD(font_small_caps) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "font-variant-position",      true,  { TBOX_STYLE_FIELD(font_variant_position) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "font-feature-settings", true, { TBOX_STYLE_FONT_FIELD(font_feature_settings) } },
    { "font-variant-ligatures", true, { TBOX_STYLE_FIELD(font_variant_ligatures) } },
    { "font-variant-numeric", true, { TBOX_STYLE_FIELD(font_variant_numeric) } },
    { "font-variant-east-asian", true, { TBOX_STYLE_FIELD(font_variant_east_asian) } },
    { "font-variant-alternates", true, { TBOX_STYLE_FIELD(font_variant_alternates) } },
    { "font-language-override", true, { TBOX_STYLE_FIELD(font_language_override) } },
    { "font-palette", true, { TBOX_STYLE_FONT_FIELD(font_palette) } },
    { "font-synthesis",             true,  { TBOX_STYLE_FIELD(font_synthesis_no_small_caps), TBOX_STYLE_FIELD(font_synthesis_no_position) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "font-synthesis-small-caps",  true,  { TBOX_STYLE_FIELD(font_synthesis_no_small_caps) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "font-synthesis-position",    true,  { TBOX_STYLE_FIELD(font_synthesis_no_position) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "font-kerning",               true,  { TBOX_STYLE_FIELD(font_kerning_none) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "font-size-adjust",           true,  { TBOX_STYLE_FIELD(font_size_adjust) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "font",                       true,  { TBOX_STYLE_FIELD(font_size), TBOX_STYLE_FIELD(font_weight), TBOX_STYLE_FIELD(font_weight_bold), TBOX_STYLE_FIELD(font_family), TBOX_STYLE_FIELD(font_italic), TBOX_STYLE_FIELD(font_stretch), TBOX_STYLE_FIELD(font_small_caps), TBOX_STYLE_FIELD(line_height_kind), TBOX_STYLE_FIELD(line_height_value), TBOX_STYLE_FIELD(font_variant_ligatures), TBOX_STYLE_FIELD(font_variant_numeric), TBOX_STYLE_FIELD(font_variant_east_asian), TBOX_STYLE_FIELD(font_variant_alternates), TBOX_STYLE_FIELD(font_variant_position), TBOX_STYLE_FONT_FIELD(font_feature_settings), TBOX_STYLE_FIELD(font_language_override), TBOX_STYLE_FONT_FIELD(font_palette) }                                                                                                                                                                                                                                                                                                    },
    { "outline",                    false, { TBOX_STYLE_FIELD(outline_width), TBOX_STYLE_FIELD(outline_style), TBOX_STYLE_FIELD(outline_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "outline-width",              false, { TBOX_STYLE_FIELD(outline_width) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "outline-style",              false, { TBOX_STYLE_FIELD(outline_style) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "outline-color",              false, { TBOX_STYLE_FIELD(outline_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "outline-offset",             false, { TBOX_STYLE_FIELD(outline_offset) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            },
    { "position",                   false, { TBOX_STYLE_FIELD(position) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "z-index",                    false, { TBOX_STYLE_FIELD(z_index), TBOX_STYLE_FIELD(z_index_auto) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "text-align",                 true,  { TBOX_STYLE_FIELD(text_align), TBOX_STYLE_FIELD(text_align_logical) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "direction",                  true,  { TBOX_STYLE_FIELD(direction_rtl) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "writing-mode",               true , { TBOX_STYLE_FIELD(writing_mode) } },
    { "text-orientation",           true , { TBOX_STYLE_FIELD(text_orientation) } },
    { "text-combine-upright",       false, { TBOX_STYLE_FIELD(text_combine_upright) } },
    { "unicode-bidi",               false, { TBOX_STYLE_FIELD(unicode_bidi) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "text-align-last",            true,  { TBOX_STYLE_FIELD(text_align_last) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "text-justify",               true,  { TBOX_STYLE_FIELD(text_justify_none) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "text-decoration",            false, { TBOX_STYLE_FIELD(text_decoration), TBOX_STYLE_FIELD(text_decoration_lines), TBOX_STYLE_FIELD(text_decoration_style), TBOX_STYLE_FIELD(text_decoration_color), TBOX_STYLE_FIELD(text_decoration_thickness) }                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "text-decoration-line",       false, { TBOX_STYLE_FIELD(text_decoration), TBOX_STYLE_FIELD(text_decoration_lines) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  },
    { "text-decoration-style",      false, { TBOX_STYLE_FIELD(text_decoration_style) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "text-decoration-color",      false, { TBOX_STYLE_FIELD(text_decoration_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "text-decoration-thickness",  false, { TBOX_STYLE_FIELD(text_decoration_thickness) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "text-underline-offset",      true,  { TBOX_STYLE_FIELD(text_underline_offset) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "text-underline-position",    true,  { TBOX_STYLE_FIELD(text_underline_position_under) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "text-emphasis",              true,  { TBOX_STYLE_FIELD(text_emphasis_mark), TBOX_STYLE_FIELD(text_emphasis_open), TBOX_STYLE_FIELD(text_emphasis_string), TBOX_STYLE_FIELD(text_emphasis_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "text-emphasis-style",        true,  { TBOX_STYLE_FIELD(text_emphasis_mark), TBOX_STYLE_FIELD(text_emphasis_open), TBOX_STYLE_FIELD(text_emphasis_string) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "text-emphasis-color",        true,  { TBOX_STYLE_FIELD(text_emphasis_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       },
    { "text-emphasis-position",     true,  { TBOX_STYLE_FIELD(text_emphasis_under) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       },
    { "vertical-align",             false, { TBOX_STYLE_FIELD(vertical_align), TBOX_STYLE_FIELD(vertical_align_length) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "caption-side",               true,  { TBOX_STYLE_FIELD(caption_side) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "border-collapse",            true,  { TBOX_STYLE_FIELD(border_collapse) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "border-spacing",             true,  { TBOX_STYLE_FIELD(border_spacing_x), TBOX_STYLE_FIELD(border_spacing_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      },
    { "empty-cells",                true,  { TBOX_STYLE_FIELD(empty_cells_hide) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "table-layout",               false, { TBOX_STYLE_FIELD(table_layout_fixed) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        },
    { "border-radius",              false, { TBOX_STYLE_FIELD(border_radius_corners), TBOX_STYLE_FIELD(border_radius_percent), TBOX_STYLE_FIELD(border_radius_vertical), TBOX_STYLE_FIELD(border_radius_vertical_percent) }                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "border-top-left-radius",     false, { TBOX_STYLE_FIELD(border_radius_corners[0]), TBOX_STYLE_FIELD(border_radius_percent[0]), TBOX_STYLE_FIELD(border_radius_vertical[0]), TBOX_STYLE_FIELD(border_radius_vertical_percent[0]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-start-start-radius",  false, { TBOX_STYLE_FIELD(border_radius_corners[0]), TBOX_STYLE_FIELD(border_radius_percent[0]), TBOX_STYLE_FIELD(border_radius_vertical[0]), TBOX_STYLE_FIELD(border_radius_vertical_percent[0]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-top-right-radius",    false, { TBOX_STYLE_FIELD(border_radius_corners[1]), TBOX_STYLE_FIELD(border_radius_percent[1]), TBOX_STYLE_FIELD(border_radius_vertical[1]), TBOX_STYLE_FIELD(border_radius_vertical_percent[1]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-start-end-radius",    false, { TBOX_STYLE_FIELD(border_radius_corners[1]), TBOX_STYLE_FIELD(border_radius_percent[1]), TBOX_STYLE_FIELD(border_radius_vertical[1]), TBOX_STYLE_FIELD(border_radius_vertical_percent[1]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-bottom-right-radius", false, { TBOX_STYLE_FIELD(border_radius_corners[2]), TBOX_STYLE_FIELD(border_radius_percent[2]), TBOX_STYLE_FIELD(border_radius_vertical[2]), TBOX_STYLE_FIELD(border_radius_vertical_percent[2]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-end-end-radius",      false, { TBOX_STYLE_FIELD(border_radius_corners[2]), TBOX_STYLE_FIELD(border_radius_percent[2]), TBOX_STYLE_FIELD(border_radius_vertical[2]), TBOX_STYLE_FIELD(border_radius_vertical_percent[2]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-bottom-left-radius",  false, { TBOX_STYLE_FIELD(border_radius_corners[3]), TBOX_STYLE_FIELD(border_radius_percent[3]), TBOX_STYLE_FIELD(border_radius_vertical[3]), TBOX_STYLE_FIELD(border_radius_vertical_percent[3]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "border-end-start-radius",    false, { TBOX_STYLE_FIELD(border_radius_corners[3]), TBOX_STYLE_FIELD(border_radius_percent[3]), TBOX_STYLE_FIELD(border_radius_vertical[3]), TBOX_STYLE_FIELD(border_radius_vertical_percent[3]) }                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "box-shadow",                 false, { TBOX_STYLE_FIELD(box_shadow_offset_x), TBOX_STYLE_FIELD(box_shadow_offset_y), TBOX_STYLE_FIELD(box_shadow_blur), TBOX_STYLE_FIELD(box_shadow_spread), TBOX_STYLE_FIELD(box_shadow_color), TBOX_STYLE_FIELD(box_shadow_inset), TBOX_STYLE_FIELD(box_shadows), TBOX_STYLE_FIELD(box_shadow_count) }                                                                                                                                                                                                                                                                                                             },
    { "text-shadow",                true,  { TBOX_STYLE_FIELD(text_shadow_offset_x), TBOX_STYLE_FIELD(text_shadow_offset_y), TBOX_STYLE_FIELD(text_shadow_blur), TBOX_STYLE_FIELD(text_shadow_color), TBOX_STYLE_FIELD(text_shadows), TBOX_STYLE_FIELD(text_shadow_count) }                                                                                                                                                                                                                                                                                                                                                                                },
    { "opacity",                    false, { TBOX_STYLE_FIELD(opacity) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "mask", false, { TBOX_STYLE_FIELD(has_mask), TBOX_STYLE_FIELD(mask_luminance), TBOX_STYLE_WHOLE_GROUP(TBOX_STYLE_GROUP_MASKS, tbox_style_masks) } },
    { "-webkit-mask", false, { TBOX_STYLE_FIELD(has_mask), TBOX_STYLE_FIELD(mask_luminance), TBOX_STYLE_WHOLE_GROUP(TBOX_STYLE_GROUP_MASKS, tbox_style_masks) } },
    { "mask-image", false, { TBOX_STYLE_FIELD(has_mask), TBOX_STYLE_MASKS_FIELD(count), TBOX_STYLE_MASKS_FIELD(layers[0].source.image), TBOX_STYLE_MASKS_FIELD(layers[0].source.gradient), TBOX_STYLE_MASKS_FIELD(layers[1].source.image), TBOX_STYLE_MASKS_FIELD(layers[1].source.gradient), TBOX_STYLE_MASKS_FIELD(layers[2].source.image), TBOX_STYLE_MASKS_FIELD(layers[2].source.gradient), TBOX_STYLE_MASKS_FIELD(layers[3].source.image), TBOX_STYLE_MASKS_FIELD(layers[3].source.gradient) } },
    { "-webkit-mask-image", false, { TBOX_STYLE_FIELD(has_mask), TBOX_STYLE_MASKS_FIELD(count), TBOX_STYLE_MASKS_FIELD(layers[0].source.image), TBOX_STYLE_MASKS_FIELD(layers[0].source.gradient), TBOX_STYLE_MASKS_FIELD(layers[1].source.image), TBOX_STYLE_MASKS_FIELD(layers[1].source.gradient), TBOX_STYLE_MASKS_FIELD(layers[2].source.image), TBOX_STYLE_MASKS_FIELD(layers[2].source.gradient), TBOX_STYLE_MASKS_FIELD(layers[3].source.image), TBOX_STYLE_MASKS_FIELD(layers[3].source.gradient) } },
    { "mask-mode", false, { TBOX_STYLE_FIELD(mask_luminance), TBOX_STYLE_MASKS_FIELD(layers[0].luminance), TBOX_STYLE_MASKS_FIELD(layers[1].luminance), TBOX_STYLE_MASKS_FIELD(layers[2].luminance), TBOX_STYLE_MASKS_FIELD(layers[3].luminance) } },
    { "-webkit-mask-mode", false, { TBOX_STYLE_FIELD(mask_luminance), TBOX_STYLE_MASKS_FIELD(layers[0].luminance), TBOX_STYLE_MASKS_FIELD(layers[1].luminance), TBOX_STYLE_MASKS_FIELD(layers[2].luminance), TBOX_STYLE_MASKS_FIELD(layers[3].luminance) } },
    { "mask-size", false, { TBOX_STYLE_MASKS_FIELD(layers[0].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[0].source.size), TBOX_STYLE_MASKS_FIELD(layers[1].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[1].source.size), TBOX_STYLE_MASKS_FIELD(layers[2].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[2].source.size), TBOX_STYLE_MASKS_FIELD(layers[3].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[3].source.size) } },
    { "-webkit-mask-size", false, { TBOX_STYLE_MASKS_FIELD(layers[0].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[0].source.size), TBOX_STYLE_MASKS_FIELD(layers[1].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[1].source.size), TBOX_STYLE_MASKS_FIELD(layers[2].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[2].source.size), TBOX_STYLE_MASKS_FIELD(layers[3].source.size_kind), TBOX_STYLE_MASKS_FIELD(layers[3].source.size) } },
    { "mask-position", false, { TBOX_STYLE_MASKS_FIELD(layers[0].source.position), TBOX_STYLE_MASKS_FIELD(layers[1].source.position), TBOX_STYLE_MASKS_FIELD(layers[2].source.position), TBOX_STYLE_MASKS_FIELD(layers[3].source.position) } },
    { "-webkit-mask-position", false, { TBOX_STYLE_MASKS_FIELD(layers[0].source.position), TBOX_STYLE_MASKS_FIELD(layers[1].source.position), TBOX_STYLE_MASKS_FIELD(layers[2].source.position), TBOX_STYLE_MASKS_FIELD(layers[3].source.position) } },
    { "mask-repeat", false, { TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_mode_y), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_mode_y), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_mode_y), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_mode_y) } },
    { "-webkit-mask-repeat", false, { TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[0].source.repeat_mode_y), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[1].source.repeat_mode_y), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[2].source.repeat_mode_y), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_x), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_y), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_mode_x), TBOX_STYLE_MASKS_FIELD(layers[3].source.repeat_mode_y) } },
    { "mask-origin", false, { TBOX_STYLE_MASKS_FIELD(layers[0].origin), TBOX_STYLE_MASKS_FIELD(layers[1].origin), TBOX_STYLE_MASKS_FIELD(layers[2].origin), TBOX_STYLE_MASKS_FIELD(layers[3].origin) } },
    { "-webkit-mask-origin", false, { TBOX_STYLE_MASKS_FIELD(layers[0].origin), TBOX_STYLE_MASKS_FIELD(layers[1].origin), TBOX_STYLE_MASKS_FIELD(layers[2].origin), TBOX_STYLE_MASKS_FIELD(layers[3].origin) } },
    { "mask-clip", false, { TBOX_STYLE_MASKS_FIELD(layers[0].clip), TBOX_STYLE_MASKS_FIELD(layers[0].no_clip), TBOX_STYLE_MASKS_FIELD(layers[1].clip), TBOX_STYLE_MASKS_FIELD(layers[1].no_clip), TBOX_STYLE_MASKS_FIELD(layers[2].clip), TBOX_STYLE_MASKS_FIELD(layers[2].no_clip), TBOX_STYLE_MASKS_FIELD(layers[3].clip), TBOX_STYLE_MASKS_FIELD(layers[3].no_clip) } },
    { "-webkit-mask-clip", false, { TBOX_STYLE_MASKS_FIELD(layers[0].clip), TBOX_STYLE_MASKS_FIELD(layers[0].no_clip), TBOX_STYLE_MASKS_FIELD(layers[1].clip), TBOX_STYLE_MASKS_FIELD(layers[1].no_clip), TBOX_STYLE_MASKS_FIELD(layers[2].clip), TBOX_STYLE_MASKS_FIELD(layers[2].no_clip), TBOX_STYLE_MASKS_FIELD(layers[3].clip), TBOX_STYLE_MASKS_FIELD(layers[3].no_clip) } },
    { "mask-composite", false, { TBOX_STYLE_MASKS_FIELD(layers[0].composite), TBOX_STYLE_MASKS_FIELD(layers[1].composite), TBOX_STYLE_MASKS_FIELD(layers[2].composite), TBOX_STYLE_MASKS_FIELD(layers[3].composite) } },
    { "-webkit-mask-composite", false, { TBOX_STYLE_MASKS_FIELD(layers[0].composite), TBOX_STYLE_MASKS_FIELD(layers[1].composite), TBOX_STYLE_MASKS_FIELD(layers[2].composite), TBOX_STYLE_MASKS_FIELD(layers[3].composite) } },
    { "box-reflect", false, { TBOX_STYLE_FIELD(box_reflect) } },
    { "-webkit-box-reflect", false, { TBOX_STYLE_FIELD(box_reflect) } },
    { "box-decoration-break", false, { TBOX_STYLE_FIELD(box_decoration_clone) } },
    { "-webkit-box-decoration-break", false, { TBOX_STYLE_FIELD(box_decoration_clone) } },
    { "initial-letter", false, { TBOX_STYLE_FIELD(initial_letter_size), TBOX_STYLE_FIELD(initial_letter_sink) } },
    { "hanging-punctuation", true, { TBOX_STYLE_FIELD(hanging_punctuation) } },
    { "isolation",                  false, { TBOX_STYLE_FIELD(isolation_isolate) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "container",                  false, { TBOX_STYLE_FIELD(container_type), TBOX_STYLE_FIELD(container_name) } },
    { "container-type",             false, { TBOX_STYLE_FIELD(container_type) } },
    { "container-name",             false, { TBOX_STYLE_FIELD(container_name) } },
    { "filter",                     false, { TBOX_STYLE_FIELD(has_filter), TBOX_STYLE_FIELD(filter_matrix), TBOX_STYLE_FIELD(filters) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "backdrop-filter",            false, { TBOX_STYLE_FIELD(has_backdrop_filter), TBOX_STYLE_FIELD(backdrop_filters) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "mix-blend-mode",             false, { TBOX_STYLE_FIELD(mix_blend_mode) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            },
    { "border-image",               false, { TBOX_STYLE_FIELD(has_border_image), TBOX_STYLE_WHOLE_GROUP(TBOX_STYLE_GROUP_BORDER_IMAGE, tbox_style_border_image) } },
    { "border-image-source",        false, { TBOX_STYLE_FIELD(has_border_image), TBOX_STYLE_BORDER_IMAGE_FIELD(image), TBOX_STYLE_BORDER_IMAGE_FIELD(gradient) } },
    { "border-image-slice",         false, { TBOX_STYLE_BORDER_IMAGE_FIELD(slice), TBOX_STYLE_BORDER_IMAGE_FIELD(fill) } },
    { "border-image-width",         false, { TBOX_STYLE_BORDER_IMAGE_FIELD(width) } },
    { "border-image-outset",        false, { TBOX_STYLE_BORDER_IMAGE_FIELD(outset) } },
    { "border-image-repeat",        false, { TBOX_STYLE_BORDER_IMAGE_FIELD(repeat) } },
    { "background-blend-mode",      false, { TBOX_STYLE_FIELD(background_blend_mode) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "transition",                 false, { TBOX_STYLE_ANIMATION_FIELD(transitions), TBOX_STYLE_ANIMATION_FIELD(transition_count) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "animation",                  false, { TBOX_STYLE_ANIMATION_FIELD(animations), TBOX_STYLE_ANIMATION_FIELD(animation_count) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "clip-path",                  false, { TBOX_STYLE_FIELD(clip_path) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "offset", false, { TBOX_STYLE_FIELD(offset_path), TBOX_STYLE_FIELD(offset_distance), TBOX_STYLE_TRANSFORMS_FIELD(offset_position), TBOX_STYLE_TRANSFORMS_FIELD(offset_anchor), TBOX_STYLE_FIELD(offset_rotate) } },
    { "offset-path", false, { TBOX_STYLE_FIELD(offset_path) } },
    { "offset-distance", false, { TBOX_STYLE_FIELD(offset_distance) } },
    { "offset-position", false, { TBOX_STYLE_TRANSFORMS_FIELD(offset_position) } },
    { "offset-anchor", false, { TBOX_STYLE_TRANSFORMS_FIELD(offset_anchor) } },
    { "offset-rotate", false, { TBOX_STYLE_FIELD(offset_rotate) } },
    { "transform",                  false, { TBOX_STYLE_TRANSFORMS_FIELD(functions) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "rotate",                     false, { TBOX_STYLE_FIELD(rotate_axis), TBOX_STYLE_FIELD(rotate_angle) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "scale",                      false, { TBOX_STYLE_FIELD(has_scale), TBOX_STYLE_FIELD(scale) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "transform-origin",           false, { TBOX_STYLE_FIELD(transform_origin) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "float",                      false, { TBOX_STYLE_FIELD(float_side) } },
    { "clear",                      false, { TBOX_STYLE_FIELD(clear) } },
    { "shape-outside",              false, { TBOX_STYLE_FIELD(shape_outside) } },
    { "shape-margin",               false, { TBOX_STYLE_FIELD(shape_margin) } },
    { "shape-image-threshold",      false, { TBOX_STYLE_FIELD(shape_image_threshold) } },
    { "translate",                  false, { TBOX_STYLE_FIELD(translate_x), TBOX_STYLE_FIELD(translate_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "object-fit",                 false, { TBOX_STYLE_FIELD(object_fit) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "object-position",            false, { TBOX_STYLE_FIELD(object_position) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "image-rendering",            true,  { TBOX_STYLE_FIELD(image_rendering_pixelated) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "accent-color",               true,  { TBOX_STYLE_FIELD(accent_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "color-scheme",               true,  { TBOX_STYLE_FIELD(color_scheme_dark) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "caret-color",                true,  { TBOX_STYLE_FIELD(caret_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "scrollbar-color",            true,  { TBOX_STYLE_FIELD(scrollbar_thumb_color), TBOX_STYLE_FIELD(scrollbar_track_color) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            },
    { "scrollbar-width",            false, { TBOX_STYLE_FIELD(scrollbar_width) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "scrollbar-gutter",           false, { TBOX_STYLE_FIELD(scrollbar_gutter_stable) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "overscroll-behavior",        false, { TBOX_STYLE_FIELD(overscroll_y), TBOX_STYLE_FIELD(overscroll_x) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "scroll-behavior",            false, { TBOX_STYLE_FIELD(scroll_behavior_smooth) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "scroll-snap-type",           false, { TBOX_STYLE_FIELD(scroll_snap_type), TBOX_STYLE_FIELD(scroll_snap_type_x) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "scroll-snap-align",          false, { TBOX_STYLE_FIELD(scroll_snap_align), TBOX_STYLE_FIELD(scroll_snap_align_inline) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         },
    { "scroll-snap-stop",           false, { TBOX_STYLE_FIELD(scroll_snap_stop_always) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "resize",                     false, { TBOX_STYLE_FIELD(resize) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "overscroll-behavior-x", false, { TBOX_STYLE_FIELD(overscroll_x) } },
    { "overscroll-behavior-inline", false, { TBOX_STYLE_FIELD(overscroll_x) } },
    { "overscroll-behavior-y",      false, { TBOX_STYLE_FIELD(overscroll_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "overscroll-behavior-block",  false, { TBOX_STYLE_FIELD(overscroll_y) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              },
    { "line-clamp",                 false, { TBOX_STYLE_FIELD(line_clamp) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "-webkit-line-clamp",         false, { TBOX_STYLE_FIELD(line_clamp) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "flex-direction",             false, { TBOX_STYLE_FIELD(flex_direction) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            },
    { "flex-wrap",                  false, { TBOX_STYLE_FIELD(flex_wrap) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "flex-flow",                  false, { TBOX_STYLE_FIELD(flex_direction), TBOX_STYLE_FIELD(flex_wrap) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "grid-template-columns", false, { TBOX_STYLE_GRID_FIELD(grid_template_columns), TBOX_STYLE_GRID_FIELD(grid_units[0]) } },
    { "grid-template-rows", false, { TBOX_STYLE_GRID_FIELD(grid_template_rows), TBOX_STYLE_GRID_FIELD(grid_units[1]) } },
    { "grid-template-areas", false, { TBOX_STYLE_GRID_FIELD(grid_template_areas) } },
    { "grid-auto-columns", false, { TBOX_STYLE_GRID_FIELD(grid_auto_columns), TBOX_STYLE_GRID_FIELD(grid_units[2]) } },
    { "grid-auto-rows", false, { TBOX_STYLE_GRID_FIELD(grid_auto_rows), TBOX_STYLE_GRID_FIELD(grid_units[3]) } },
    { "grid-auto-flow", false, { TBOX_STYLE_FIELD(grid_auto_flow_column), TBOX_STYLE_FIELD(grid_auto_flow_dense) } },
    { "grid-row-start", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_row_start) } },
    { "grid-row-end", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_row_end) } },
    { "grid-column-start", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_column_start) } },
    { "grid-column-end", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_column_end) } },
    { "grid-row", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_row_start), TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_row_end) } },
    { "grid-column", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_column_start), TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_column_end) } },
    { "grid-area", false, { TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_row_start), TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_column_start), TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_row_end), TBOX_STYLE_GRID_PLACEMENT_FIELD(grid_column_end) } },
    { "grid-template", false, { TBOX_STYLE_GRID_FIELD(grid_template_rows), TBOX_STYLE_GRID_FIELD(grid_units[1]), TBOX_STYLE_GRID_FIELD(grid_template_columns), TBOX_STYLE_GRID_FIELD(grid_units[0]), TBOX_STYLE_GRID_FIELD(grid_template_areas) } },
    { "grid", false, { TBOX_STYLE_GRID_FIELD(grid_template_rows), TBOX_STYLE_GRID_FIELD(grid_units[1]), TBOX_STYLE_GRID_FIELD(grid_template_columns), TBOX_STYLE_GRID_FIELD(grid_units[0]), TBOX_STYLE_GRID_FIELD(grid_template_areas), TBOX_STYLE_GRID_FIELD(grid_auto_rows), TBOX_STYLE_GRID_FIELD(grid_units[3]), TBOX_STYLE_GRID_FIELD(grid_auto_columns), TBOX_STYLE_GRID_FIELD(grid_units[2]), TBOX_STYLE_FIELD(grid_auto_flow_column), TBOX_STYLE_FIELD(grid_auto_flow_dense) } },
    { "justify-items", false, { TBOX_STYLE_FIELD(justify_items) } },
    { "justify-self", false, { TBOX_STYLE_FIELD(justify_self) } },
    { "justify-content",            false, { TBOX_STYLE_FIELD(justify_content) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           },
    { "align-content",              false, { TBOX_STYLE_FIELD(align_content) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             },
    { "align-items",                false, { TBOX_STYLE_FIELD(align_items) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "align-self",                 false, { TBOX_STYLE_FIELD(align_self) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "place-content",              false, { TBOX_STYLE_FIELD(align_content), TBOX_STYLE_FIELD(justify_content) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          },
    { "place-items",                false, { TBOX_STYLE_FIELD(align_items), TBOX_STYLE_FIELD(justify_items) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "place-self",                 false, { TBOX_STYLE_FIELD(align_self), TBOX_STYLE_FIELD(justify_self) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "gap",                        false, { TBOX_STYLE_FIELD(row_gap), TBOX_STYLE_FIELD(column_gap) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
    { "row-gap",                    false, { TBOX_STYLE_FIELD(row_gap) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   },
    { "columns", false, { TBOX_STYLE_FIELD(column_count), TBOX_STYLE_FIELD(column_width) } },
    { "column-count", false, { TBOX_STYLE_FIELD(column_count) } },
    { "column-width", false, { TBOX_STYLE_FIELD(column_width) } },
    { "column-fill", false, { TBOX_STYLE_FIELD(column_fill) } },
    { "column-span", false, { TBOX_STYLE_FIELD(column_span_all) } },
    { "column-rule", false, { TBOX_STYLE_FIELD(column_rule_width), TBOX_STYLE_FIELD(column_rule_style), TBOX_STYLE_FIELD(column_rule_color) } },
    { "column-rule-width", false, { TBOX_STYLE_FIELD(column_rule_width) } },
    { "column-rule-style", false, { TBOX_STYLE_FIELD(column_rule_style) } },
    { "column-rule-color", false, { TBOX_STYLE_FIELD(column_rule_color) } },
    { "break-before", false, { TBOX_STYLE_FIELD(break_before) } },
    { "break-after", false, { TBOX_STYLE_FIELD(break_after) } },
    { "break-inside", false, { TBOX_STYLE_FIELD(break_inside) } },
    { "column-gap",                 false, { TBOX_STYLE_FIELD(column_gap) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "flex",                       false, { TBOX_STYLE_FIELD(flex_grow), TBOX_STYLE_FIELD(flex_shrink), TBOX_STYLE_FIELD(flex_basis) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    },
    { "flex-grow",                  false, { TBOX_STYLE_FIELD(flex_grow) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 },
    { "flex-shrink",                false, { TBOX_STYLE_FIELD(flex_shrink) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               },
    { "flex-basis",                 false, { TBOX_STYLE_FIELD(flex_basis) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                },
    { "order",                      false, { TBOX_STYLE_FIELD(order) }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     },
};

/* Box-side suffixes in the engine's horizontal left-to-right writing mode,
 * as side indices (top, right, bottom, left). */
static const struct {
    const char *suffix;
    int sides[2];
    size_t count;
} tbox_style_side_suffixes[] = {
    { "-top",          { 0, 0 }, 1 },
    { "-right",        { 1, 0 }, 1 },
    { "-bottom",       { 2, 0 }, 1 },
    { "-left",         { 3, 0 }, 1 },
    { "-block",        { 0, 2 }, 2 },
    { "-inline",       { 3, 1 }, 2 },
    { "-block-start",  { 0, 0 }, 1 },
    { "-block-end",    { 2, 0 }, 1 },
    { "-inline-start", { 3, 0 }, 1 },
    { "-inline-end",   { 1, 0 }, 1 },
};

static bool tbox_style_equal_ci(tbox_string_view a, const char *b) {
    return tbox_string_view_equal_ascii_ci(a, tbox_string_view_from_cstr(b));
}

static bool tbox_style_has_prefix_ci(tbox_string_view text, const char *prefix, tbox_string_view *rest) {
    if (!tbox_string_view_starts_with_ascii_ci(text, prefix))
        return false;
    size_t length = strlen(prefix);
    *rest         = tbox_string_view_make(text.data + length, text.size - length);
    return true;
}

/* Side indices for "" (all four sides) or one of the suffixes above. */
static size_t tbox_style_sides(tbox_string_view suffix, int out[4]) {
    if (suffix.size == 0) {
        for (int i = 0; i < 4; i++)
            out[i] = i;
        return 4;
    }
    for (size_t i = 0; i < sizeof(tbox_style_side_suffixes) / sizeof(tbox_style_side_suffixes[0]); i++) {
        if (tbox_style_equal_ci(suffix, tbox_style_side_suffixes[i].suffix)) {
            for (size_t j = 0; j < tbox_style_side_suffixes[i].count; j++)
                out[j] = tbox_style_side_suffixes[i].sides[j];
            return tbox_style_side_suffixes[i].count;
        }
    }
    return 0;
}

/* margin*, padding*, inset*, top/right/bottom/left and border* (except
 * the radius/collapse/spacing properties in the table above). */
static size_t tbox_style_side_fields(tbox_string_view property, tbox_style_field out[TBOX_STYLE_MAX_FIELDS]) {
    static const struct {
        const char *prefix;
        size_t offset;
        tbox_style_group group; /* where `offset` is */
    } families[] = {
        { "margin",         offsetof(tbox_style, margin),                    TBOX_STYLE_GROUP_INLINE },
        { "padding",        offsetof(tbox_style, padding),                   TBOX_STYLE_GROUP_INLINE },
        { "inset",          offsetof(tbox_style, offset),                    TBOX_STYLE_GROUP_INLINE },
        { "scroll-margin",  offsetof(tbox_style_scroll_spacing, scroll_margin),  TBOX_STYLE_GROUP_SCROLL },
        { "scroll-padding", offsetof(tbox_style_scroll_spacing, scroll_padding), TBOX_STYLE_GROUP_SCROLL },
    };
    int sides[4];
    size_t side_count;
    tbox_string_view rest;
    for (size_t f = 0; f < sizeof(families) / sizeof(families[0]); f++) {
        if (tbox_style_has_prefix_ci(property, families[f].prefix, &rest) && (side_count = tbox_style_sides(rest, sides)) > 0) {
            for (size_t i = 0; i < side_count; i++)
                out[i] = (tbox_style_field){ families[f].offset + (size_t)sides[i] * sizeof(tbox_style_length), sizeof(tbox_style_length), families[f].group };
            return side_count;
        }
    }
    static const char *const physical[4] = { "top", "right", "bottom", "left" };
    for (size_t i = 0; i < 4; i++)
        if (tbox_style_equal_ci(property, physical[i])) {
            out[0] = (tbox_style_field){ offsetof(tbox_style, offset) + i * sizeof(tbox_style_length), sizeof(tbox_style_length), TBOX_STYLE_GROUP_INLINE };
            return 1;
        }

    if (!tbox_style_has_prefix_ci(property, "border", &rest))
        return 0;
    /* An optional -width/-style/-color part at the end, sides before it. */
    static const struct {
        const char *suffix;
        size_t offset, size;
    } parts[] = {
        { "-width", offsetof(tbox_style, border_widths), sizeof(double)                  },
        { "-style", offsetof(tbox_style, border_styles), sizeof(tbox_style_border_style) },
        { "-color", offsetof(tbox_style, border_colors), sizeof(tbox_css_rgba)           },
    };
    size_t first_part = 0, part_count = 3;
    for (size_t p = 0; p < 3; p++) {
        size_t length = strlen(parts[p].suffix);
        if (rest.size >= length && tbox_string_view_equal_ascii_ci(tbox_string_view_make(rest.data + rest.size - length, length), tbox_string_view_make(parts[p].suffix, length))) {
            first_part = p;
            part_count = 1;
            rest       = tbox_string_view_make(rest.data, rest.size - length);
            break;
        }
    }
    side_count   = tbox_style_sides(rest, sides);
    size_t count = 0;
    for (size_t p = first_part; p < first_part + part_count; p++)
        for (size_t i = 0; i < side_count; i++)
            out[count++] = (tbox_style_field){ parts[p].offset + (size_t)sides[i] * parts[p].size, parts[p].size, TBOX_STYLE_GROUP_INLINE };
    return count;
}

/* The fields `property` sets and whether it inherits; 0 fields when the
 * property is unknown. */
static size_t tbox_style_property_lookup(tbox_string_view property, tbox_style_field out[TBOX_STYLE_MAX_FIELDS], bool *inherited) {
    *inherited = false;
    for (size_t i = 0; i < sizeof(tbox_style_properties) / sizeof(tbox_style_properties[0]); i++) {
        if (tbox_style_equal_ci(property, tbox_style_properties[i].name)) {
            *inherited   = tbox_style_properties[i].inherited;
            size_t count = 0;
            while (count < TBOX_STYLE_MAX_FIELDS && tbox_style_properties[i].fields[count].size > 0) {
                out[count] = tbox_style_properties[i].fields[count];
                count++;
            }
            return count;
        }
    }
    return tbox_style_side_fields(property, out);
}

/* Logical aliases address the same physical fields for this writing mode. */
static size_t tbox_style_property_mapped_fields(tbox_string_view property, const tbox_style *style,
    tbox_style_field out[TBOX_STYLE_MAX_FIELDS], bool *inherited) {
    size_t count = tbox_style_property_lookup(property, out, inherited);
    if (style == NULL) return count;
    bool logical = false;
    for (size_t i = 0; i < property.size; i++) {
        tbox_string_view tail = tbox_string_view_make(property.data + i, property.size - i);
        logical |= tbox_string_view_starts_with_ascii_ci(tail, "inline") || tbox_string_view_starts_with_ascii_ci(tail, "block");
    }
    tbox_style_units units = {.rtl = style->direction_rtl, .frame = tbox_style_writing_mode_frame(style->writing_mode)};
    static const struct { size_t offset, size; tbox_style_group group; } sides[] = {
        {offsetof(tbox_style, margin), sizeof(tbox_style_length), TBOX_STYLE_GROUP_INLINE},
        {offsetof(tbox_style, padding), sizeof(tbox_style_length), TBOX_STYLE_GROUP_INLINE},
        {offsetof(tbox_style, offset), sizeof(tbox_style_length), TBOX_STYLE_GROUP_INLINE},
        {offsetof(tbox_style, border_widths), sizeof(double), TBOX_STYLE_GROUP_INLINE},
        {offsetof(tbox_style, border_styles), sizeof(tbox_style_border_style), TBOX_STYLE_GROUP_INLINE},
        {offsetof(tbox_style, border_colors), sizeof(tbox_css_rgba), TBOX_STYLE_GROUP_INLINE},
        {offsetof(tbox_style_scroll_spacing, scroll_margin), sizeof(tbox_style_length), TBOX_STYLE_GROUP_SCROLL},
        {offsetof(tbox_style_scroll_spacing, scroll_padding), sizeof(tbox_style_length), TBOX_STYLE_GROUP_SCROLL},
    };
    static const struct { size_t first, second; } dimensions[] = {
        {offsetof(tbox_style, width), offsetof(tbox_style, height)},
        {offsetof(tbox_style, overscroll_x), offsetof(tbox_style, overscroll_y)},
        {offsetof(tbox_style, width_keyword), offsetof(tbox_style, height_keyword)},
        {offsetof(tbox_style, min_width), offsetof(tbox_style, min_height)},
        {offsetof(tbox_style, max_width), offsetof(tbox_style, max_height)},
    };
    if (logical) for (size_t i = 0; i < count; i++) {
        for (size_t j = 0; j < sizeof(sides) / sizeof(sides[0]); j++)
            if (out[i].group == sides[j].group && out[i].offset >= sides[j].offset && out[i].offset < sides[j].offset + 4 * sides[j].size) {
                size_t side = (out[i].offset - sides[j].offset) / sides[j].size;
                out[i].offset = sides[j].offset + tbox_style_logical_side(&units, side) * sides[j].size;
                break;
            }
        if (units.frame != TBOX_STYLE_FRAME_NONE && out[i].group == TBOX_STYLE_GROUP_INLINE)
            for (size_t j = 0; j < sizeof(dimensions) / sizeof(dimensions[0]); j++) {
                if (out[i].offset == dimensions[j].first) { out[i].offset = dimensions[j].second; break; }
                if (out[i].offset == dimensions[j].second) { out[i].offset = dimensions[j].first; break; }
            }
    }
    static const char *const corners[] = {"border-start-start-radius", "border-start-end-radius", "border-end-end-radius", "border-end-start-radius"};
    static const size_t edges[4][2] = {{0,3}, {0,1}, {2,1}, {2,3}};
    static const struct {size_t offset, size;} radii[] = {
        {offsetof(tbox_style, border_radius_corners), sizeof(double)},
        {offsetof(tbox_style, border_radius_percent), sizeof(bool)},
        {offsetof(tbox_style, border_radius_vertical), sizeof(double)},
        {offsetof(tbox_style, border_radius_vertical_percent), sizeof(bool)},
    };
    for (size_t corner = 0; corner < 4; corner++) if (tbox_style_is(property, corners[corner])) {
        size_t a = tbox_style_logical_side(&units, edges[corner][0]), b = tbox_style_logical_side(&units, edges[corner][1]);
        for (size_t physical = 0; physical < 4; physical++)
            if ((a == edges[physical][0] && b == edges[physical][1]) || (a == edges[physical][1] && b == edges[physical][0]))
                for (size_t i = 0; i < count; i++) for (size_t j = 0; j < sizeof(radii) / sizeof(radii[0]); j++)
                    if (out[i].offset == radii[j].offset + corner * radii[j].size) out[i].offset = radii[j].offset + physical * radii[j].size;
    }
    return count;
}

typedef enum tbox_style_keyword_kind {
    TBOX_STYLE_KEYWORD_NONE,
    TBOX_STYLE_KEYWORD_INHERIT,
    TBOX_STYLE_KEYWORD_INITIAL,
    TBOX_STYLE_KEYWORD_UNSET,
} tbox_style_keyword_kind;

static tbox_style_keyword_kind tbox_style_keyword_of(tbox_string_view value) {
    size_t start = 0, end = value.size;
    while (start < end && (value.data[start] == ' ' || value.data[start] == '\t' || value.data[start] == '\n' || value.data[start] == '\r' || value.data[start] == '\f'))
        start++;
    while (end > start && (value.data[end - 1] == ' ' || value.data[end - 1] == '\t' || value.data[end - 1] == '\n' || value.data[end - 1] == '\r' || value.data[end - 1] == '\f'))
        end--;
    tbox_string_view word = tbox_string_view_make(value.data + start, end - start);
    if (tbox_style_equal_ci(word, "inherit"))
        return TBOX_STYLE_KEYWORD_INHERIT;
    if (tbox_style_equal_ci(word, "initial"))
        return TBOX_STYLE_KEYWORD_INITIAL;
    if (tbox_style_equal_ci(word, "unset") || tbox_style_equal_ci(word, "revert") || tbox_style_equal_ci(word, "revert-layer"))
        return TBOX_STYLE_KEYWORD_UNSET; /* fallback for manual styles without candidate history */
    return TBOX_STYLE_KEYWORD_NONE;
}

bool tbox_style_keywords_present(const tbox_css_computed_style *computed) {
    if (computed == NULL)
        return false;
    for (size_t i = 0; i < computed->count; i++)
        if (tbox_style_keyword_of(computed->items[i].value) != TBOX_STYLE_KEYWORD_NONE)
            return true;
    return false;
}

tbox_css_computed_style tbox_style_keywords_strip(const tbox_css_computed_style *computed) {
    tbox_css_computed_style stripped = { NULL, 0, NULL, { 0 } };
    if (computed == NULL || computed->count == 0)
        return stripped;
    stripped.items = (tbox_css_resolved_declaration *)malloc(computed->count * sizeof(tbox_css_resolved_declaration));
    if (stripped.items == NULL)
        return stripped;
    for (size_t i = 0; i < computed->count; i++) {
        const tbox_css_resolved_declaration *decl = &computed->items[i];
        tbox_style_keyword_kind kind              = tbox_style_keyword_of(decl->value);
        if (kind == TBOX_STYLE_KEYWORD_NONE) {
            stripped.items[stripped.count++] = *decl;
        } else if (kind == TBOX_STYLE_KEYWORD_INITIAL && tbox_style_equal_ci(decl->property, "font-size")) {
            stripped.items[stripped.count]       = *decl;
            stripped.items[stripped.count].value = tbox_string_view_from_cstr("medium");
            stripped.count++;
        }
    }
    tbox_css_computed_style_index(&stripped);
    return stripped;
}

void tbox_style_keywords_release(tbox_css_computed_style *stripped) {
    if (stripped == NULL)
        return;
    free(stripped->items);
    stripped->items = NULL;
    stripped->count = 0;
}

static bool tbox_style_fields_overlap(tbox_style_field a, tbox_style_field b) {
    return a.group == b.group && a.offset < b.offset + b.size && b.offset < a.offset + a.size;
}

/* Marks in `overridden` the `fields` that an ordinary (non-keyword)
 * declaration beating `keyword` also sets. One property lookup per
 * declaration, not per field: `font: inherit` alone has 17 fields. */
static void tbox_style_fields_overridden(const tbox_style *style, const tbox_css_computed_style *computed, const tbox_css_resolved_declaration *keyword, const tbox_style_field *fields, size_t field_count, bool overridden[TBOX_STYLE_MAX_FIELDS]) {
    for (size_t i = 0; i < computed->count; i++) {
        const tbox_css_resolved_declaration *other = &computed->items[i];
        if (other == keyword || tbox_style_keyword_of(other->value) != TBOX_STYLE_KEYWORD_NONE || tbox_css_cascade_priority_compare(other, keyword) <= 0)
            continue;
        tbox_style_field other_fields[TBOX_STYLE_MAX_FIELDS];
        bool inherited;
        size_t other_count = tbox_style_property_mapped_fields(other->property, style, other_fields, &inherited);
        for (size_t f = 0; f < field_count; f++)
            for (size_t o = 0; o < other_count && !overridden[f]; o++)
                if (tbox_style_fields_overlap(other_fields[o], fields[f]))
                    overridden[f] = true;
    }
}

/* Copies `property`'s fields for the keyword in `decl` from the parent or
 * the initial style, except fields a higher-priority declaration sets. */
/* What tbox_style_keywords_apply carries across its properties: the
 * groups it already made private to `style` (copied once, then written). */
typedef struct tbox_style_keyword_pass {
    tbox_arena *arena;
    void *owned[TBOX_STYLE_GROUP_COUNT];
    bool touched_borders, touched_radius;
} tbox_style_keyword_pass;

static void tbox_style_keyword_apply_one(tbox_style *style, const tbox_style *parent, const tbox_style *initial, const tbox_css_computed_style *computed, const tbox_css_resolved_declaration *decl, tbox_string_view property, tbox_style_keyword_pass *pass) {
    tbox_style_field fields[TBOX_STYLE_MAX_FIELDS];
    bool inherited;
    size_t field_count           = tbox_style_property_mapped_fields(property, style, fields, &inherited);
    tbox_style_keyword_kind kind = tbox_style_keyword_of(decl->value);
    bool from_parent             = parent != NULL && (kind == TBOX_STYLE_KEYWORD_INHERIT || (kind == TBOX_STYLE_KEYWORD_UNSET && inherited));
    const tbox_style *source     = from_parent ? parent : initial;
    bool overridden[TBOX_STYLE_MAX_FIELDS] = { false };
    tbox_style_fields_overridden(style, computed, decl, fields, field_count, overridden);
    for (size_t f = 0; f < field_count; f++) {
        if (overridden[f])
            continue;
        tbox_style_group group = fields[f].group;
        if (group != TBOX_STYLE_GROUP_INLINE) {
            if (pass->owned[group] == NULL)
                pass->owned[group] = tbox_style_group_edit(style, group, pass->arena);
            if (pass->owned[group] != NULL)
                memcpy((char *)pass->owned[group] + fields[f].offset, (const char *)tbox_style_group_get(source, group) + fields[f].offset, fields[f].size);
            continue;
        }
        memcpy((char *)style + fields[f].offset, (const char *)source + fields[f].offset, fields[f].size);
        if (fields[f].offset >= offsetof(tbox_style, border_widths) && fields[f].offset < offsetof(tbox_style, border_per_side))
            pass->touched_borders = true;
        if (fields[f].offset >= offsetof(tbox_style, border_radius_corners) && fields[f].offset < offsetof(tbox_style, border_radius_corners) + sizeof(style->border_radius_corners))
            pass->touched_radius = true;
    }
}

void tbox_style_keywords_apply(tbox_style *style, const tbox_style *parent, const tbox_style *initial, const tbox_css_computed_style *computed, tbox_arena *arena) {
    if (style == NULL || initial == NULL || computed == NULL)
        return;

    /* Lower-priority keywords first, so a higher one overwrites them. */
    const tbox_css_resolved_declaration **order = tbox_arena_alloc(arena, computed->count * sizeof(*order));
    if (order == NULL) return;
    size_t count = 0;
    for (size_t i = 0; i < computed->count; i++)
        if (tbox_style_keyword_of(computed->items[i].value) != TBOX_STYLE_KEYWORD_NONE)
            order[count++] = &computed->items[i];
    for (size_t i = 1; i < count; i++)
        for (size_t j = i; j > 0 && tbox_css_cascade_priority_compare(order[j - 1], order[j]) > 0; j--) {
            const tbox_css_resolved_declaration *swap = order[j];
            order[j]                                  = order[j - 1];
            order[j - 1]                              = swap;
        }

    tbox_style_keyword_pass pass = { .arena = arena };
    for (size_t k = 0; k < count; k++) {
        const tbox_css_resolved_declaration *decl = order[k];
        if (!tbox_style_equal_ci(decl->property, "all")) {
            tbox_style_keyword_apply_one(style, parent, initial, computed, decl, decl->property, &pass);
            continue;
        }
        /* `all`: every property tbox_style knows (custom properties are
         * not part of it), each still losing to higher-priority
         * declarations of its own. */
        for (size_t i = 0; i < sizeof(tbox_style_properties) / sizeof(tbox_style_properties[0]); i++)
            if (strcmp(tbox_style_properties[i].name, "direction") != 0 && strcmp(tbox_style_properties[i].name, "unicode-bidi") != 0) /* not part of `all` */
                tbox_style_keyword_apply_one(style, parent, initial, computed, decl, tbox_string_view_from_cstr(tbox_style_properties[i].name), &pass);
        static const char *const families[] = { "margin", "padding", "inset", "border", "scroll-margin", "scroll-padding" };
        for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); i++)
            tbox_style_keyword_apply_one(style, parent, initial, computed, decl, tbox_string_view_from_cstr(families[i]), &pass);
    }

    /* Keep the derived uniform fields in step with the per-side arrays. */
    if (pass.touched_borders) {
        style->border_per_side = false;
        for (size_t i = 1; i < 4; i++)
            if (style->border_widths[i] != style->border_widths[0] || style->border_styles[i] != style->border_styles[0] || memcmp(&style->border_colors[i], &style->border_colors[0], sizeof(tbox_css_rgba)) != 0)
                style->border_per_side = true;
        style->border_width = style->border_widths[0];
        style->border_style = style->border_styles[0];
        style->border_color = style->border_colors[0];
    }
    if (pass.touched_radius) {
        const double *c      = style->border_radius_corners;
        style->border_radius = c[0] == c[1] && c[0] == c[2] && c[0] == c[3] ? c[0] : 0.0;
    }
}

typedef struct tbox_style_rollback_candidate {
    tbox_css_resolved_declaration declaration;
    tbox_style_field *fields;
    size_t count;
} tbox_style_rollback_candidate;

typedef struct tbox_style_field_boundary {
    tbox_style_group group;
    size_t offset;
} tbox_style_field_boundary;

static void tbox_style_rollback_fields(tbox_string_view property, tbox_vector *out, const tbox_style *style) {
    if (tbox_style_equal_ci(property, "all")) {
        for (size_t i = 0; i < sizeof(tbox_style_properties) / sizeof(tbox_style_properties[0]); i++) {
            if (strcmp(tbox_style_properties[i].name, "direction") == 0 || strcmp(tbox_style_properties[i].name, "unicode-bidi") == 0) continue;
            for (size_t j = 0; j < TBOX_STYLE_MAX_FIELDS && tbox_style_properties[i].fields[j].size > 0; j++)
                *(tbox_style_field *)tbox_vector_push(out) = tbox_style_properties[i].fields[j];
        }
        static const char *const families[] = {"margin", "padding", "inset", "border", "scroll-margin", "scroll-padding"};
        for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); i++)
            tbox_style_rollback_fields(tbox_string_view_from_cstr(families[i]), out, style);
        return;
    }
    tbox_style_field fields[TBOX_STYLE_MAX_FIELDS];
    bool inherited;
    size_t count = tbox_style_property_mapped_fields(property, style, fields, &inherited);
    for (size_t i = 0; i < count; i++) *(tbox_style_field *)tbox_vector_push(out) = fields[i];
}

static int tbox_style_field_boundary_compare(const void *left, const void *right) {
    const tbox_style_field_boundary *a = left, *b = right;
    if (a->group != b->group) return (a->group > b->group) - (a->group < b->group);
    return (a->offset > b->offset) - (a->offset < b->offset);
}

static bool tbox_style_rollback_covers(const tbox_style_rollback_candidate *candidate, tbox_style_field field) {
    for (size_t i = 0; i < candidate->count; i++)
        if (tbox_style_fields_overlap(candidate->fields[i], field)) return true;
    return false;
}

static bool tbox_style_rollback_property_covers(tbox_string_view property, tbox_style_field field, const tbox_style *style) {
    if (tbox_style_equal_ci(property, "all")) {
        for (size_t i = 0; i < sizeof(tbox_style_properties) / sizeof(tbox_style_properties[0]); i++) {
            if (strcmp(tbox_style_properties[i].name, "direction") == 0 || strcmp(tbox_style_properties[i].name, "unicode-bidi") == 0) continue;
            for (size_t j = 0; j < TBOX_STYLE_MAX_FIELDS && tbox_style_properties[i].fields[j].size > 0; j++)
                if (tbox_style_fields_overlap(tbox_style_properties[i].fields[j], field)) return true;
        }
        static const char *const families[] = {"margin", "padding", "inset", "border", "scroll-margin", "scroll-padding"};
        for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); i++)
            if (tbox_style_rollback_property_covers(tbox_string_view_from_cstr(families[i]), field, style)) return true;
        return false;
    }
    tbox_style_field fields[TBOX_STYLE_MAX_FIELDS];
    bool inherited;
    size_t count = tbox_style_property_mapped_fields(property, style, fields, &inherited);
    for (size_t i = 0; i < count; i++) if (tbox_style_fields_overlap(fields[i], field)) return true;
    return false;
}

static tbox_string_view tbox_style_rollback_property(tbox_style_field field, const tbox_style *style) {
    const char *name = NULL;
    size_t best = SIZE_MAX;
    for (size_t i = 0; i < sizeof(tbox_style_properties) / sizeof(tbox_style_properties[0]); i++) {
        size_t count = 0;
        bool covers = false;
        while (count < TBOX_STYLE_MAX_FIELDS && tbox_style_properties[i].fields[count].size > 0) {
            covers |= tbox_style_fields_overlap(tbox_style_properties[i].fields[count], field);
            count++;
        }
        if (covers && count < best) { name = tbox_style_properties[i].name; best = count; }
    }
    if (name != NULL) return tbox_string_view_from_cstr(name);
    static const char *const families[] = {"margin", "padding", "inset", "border", "scroll-margin", "scroll-padding"};
    for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); i++)
        if (tbox_style_rollback_property_covers(tbox_string_view_from_cstr(families[i]), field, style))
            return tbox_string_view_from_cstr(families[i]);
    return tbox_string_view_make(NULL, 0);
}

/* The highest remaining contribution to one field, including aliases,
 * shorthand components and all. Each rollback moves strictly downward. */
static const tbox_css_resolved_declaration *tbox_style_rollback_winner(
    const tbox_style_rollback_candidate *candidates, size_t count, tbox_style_field field, bool *reverted) {
    const tbox_css_resolved_declaration *boundary = NULL;
    *reverted = false;
    for (size_t step = 0; step <= count; step++) {
        const tbox_css_resolved_declaration *winner = NULL;
        for (size_t i = 0; i < count; i++) {
            const tbox_css_resolved_declaration *d = &candidates[i].declaration;
            if (!tbox_style_rollback_covers(&candidates[i], field) ||
                (boundary != NULL && !tbox_css_cascade_rollback_allows(d, boundary))) continue;
            if (winner == NULL || tbox_css_cascade_priority_compare(d, winner) >= 0) winner = d;
        }
        if (winner == NULL || !tbox_css_cascade_is_rollback(winner->value)) return winner;
        *reverted = true;
        boundary = winner;
    }
    return NULL;
}

static tbox_css_resolved_declaration tbox_style_rollback_seed(const char *name, tbox_string_view value) {
    return (tbox_css_resolved_declaration){.property = tbox_string_view_from_cstr(name), .value = value,
        .origin = TBOX_CSS_ORIGIN_USER_AGENT, .important = true,
        .layer_order = 1, .specificity = {UINT_MAX, UINT_MAX, UINT_MAX}, .source_order = SIZE_MAX};
}

static void tbox_style_rollback_offer(tbox_vector *items, const tbox_css_resolved_declaration *declaration) {
    for (size_t i = 0; i < items->length; i++) {
        tbox_css_resolved_declaration *d = tbox_vector_at(items, i);
        if (tbox_string_view_equal(d->property, declaration->property)) {
            if (tbox_css_cascade_priority_compare(declaration, d) >= 0) *d = *declaration;
            return;
        }
    }
    *(tbox_css_resolved_declaration *)tbox_vector_push(items) = *declaration;
}

/* Keep dependencies of the element when evaluating a reverted component
 * of a shorthand. The field being evaluated is never seeded. */
static void tbox_style_rollback_seeds(tbox_vector *items, const tbox_style *style, const tbox_style *parent,
    const tbox_style_field *field, tbox_arena *arena) {
    char number[64], color[64];
    int n = tbox_number_format(number, sizeof(number), style->font_size / tbox_style_zoom(style), 15);
    tbox_string_builder size;
    tbox_string_builder_init(&size, arena, 32);
    if (n > 0) tbox_string_builder_append_view(&size, tbox_string_view_make(number, (size_t)n));
    tbox_string_builder_append_view(&size, tbox_string_view_from_cstr("px"));
    tbox_string_view font_size = tbox_string_builder_finish(&size);
    tbox_string_builder family;
    tbox_string_builder_init(&family, arena, 64);
    tbox_string_builder_append_view(&family, tbox_string_view_from_cstr("\""));
    for (size_t i = 0; style->font_family[i] != '\0'; i++) {
        if (style->font_family[i] == '\\' || style->font_family[i] == '"')
            tbox_string_builder_append_view(&family, tbox_string_view_from_cstr("\\"));
        tbox_string_builder_append_view(&family, tbox_string_view_make(style->font_family + i, 1));
    }
    tbox_string_builder_append_view(&family, tbox_string_view_from_cstr("\""));
    int c = snprintf(color, sizeof(color), "rgba(%u,%u,%u,", style->color.r, style->color.g, style->color.b);
    tbox_string_builder rgba;
    tbox_string_builder_init(&rgba, arena, 64);
    if (c > 0) tbox_string_builder_append_view(&rgba, tbox_string_view_make(color, (size_t)c));
    n = tbox_number_format(number, sizeof(number), style->color.a / 255.0, 15);
    if (n > 0) tbox_string_builder_append_view(&rgba, tbox_string_view_make(number, (size_t)n));
    tbox_string_builder_append_view(&rgba, tbox_string_view_from_cstr(")"));
    static const char *const modes[] = {"horizontal-tb", "vertical-rl", "vertical-lr", "sideways-rl", "sideways-lr"};
    tbox_css_resolved_declaration seeds[] = {
        tbox_style_rollback_seed("font-size", font_size),
        tbox_style_rollback_seed("font-family", tbox_string_builder_finish(&family)),
        tbox_style_rollback_seed("direction", tbox_string_view_from_cstr(style->direction_rtl ? "rtl" : "ltr")),
        tbox_style_rollback_seed("writing-mode", tbox_string_view_from_cstr(modes[style->writing_mode])),
        tbox_style_rollback_seed("color", tbox_string_builder_finish(&rgba)),
        tbox_style_rollback_seed("color-scheme", tbox_string_view_from_cstr(style->color_scheme_dark ? "dark" : "light")),
    };
    (void)parent;
    for (size_t i = 0; i < sizeof(seeds) / sizeof(seeds[0]); i++)
        if (field == NULL || !tbox_style_rollback_property_covers(seeds[i].property, *field, style))
            tbox_style_rollback_offer(items, &seeds[i]);
}

void tbox_style_rollbacks_apply(tbox_style *style, const tbox_style *parent,
    const tbox_css_computed_style *computed, tbox_arena *arena,
    tbox_style_rollback_resolver resolve, const void *userdata, double width, double height, bool quirks_table_color) {
    tbox_css_cascade_history history = tbox_css_cascade_history_of(computed);
    if (history.count == 0) return;
    tbox_style_rollback_candidate *candidates = tbox_arena_alloc_zero(arena, history.count * sizeof(*candidates));
    if (candidates == NULL) return;
    tbox_vector boundaries;
    tbox_vector_init(&boundaries, arena, sizeof(tbox_style_field_boundary), 0);
    bool rollback = false;
    tbox_style_units units = {style->font_size / tbox_style_zoom(style), style->root_font_size, width, height,
        style->direction_rtl, -1.0, -1.0, 1.0, TBOX_STYLE_FRAME_NONE, style->ex_ratio, style->ch_ratio, tbox_style_writing_mode_frame(style->root_writing_mode)};
    for (size_t i = 0; i < history.count; i++) {
        tbox_style_rollback_candidate *candidate = &candidates[i];
        candidate->declaration = history.items[i];
        tbox_string_view value;
        candidate->declaration.value = tbox_style_vars_value(arena, &units, history.items[i].value, computed,
            parent != NULL ? parent->custom_properties : NULL, &value) ? value : tbox_string_view_from_cstr("unset");
        tbox_vector fields;
        tbox_vector_init(&fields, arena, sizeof(tbox_style_field), 0);
        tbox_style_rollback_fields(candidate->declaration.property, &fields, style);
        candidate->fields = fields.data;
        candidate->count = fields.length;
        rollback |= candidate->count > 0 && tbox_css_cascade_is_rollback(candidate->declaration.value);
        for (size_t j = 0; j < candidate->count; j++) {
            tbox_style_field f = candidate->fields[j];
            *(tbox_style_field_boundary *)tbox_vector_push(&boundaries) = (tbox_style_field_boundary){f.group, f.offset};
            *(tbox_style_field_boundary *)tbox_vector_push(&boundaries) = (tbox_style_field_boundary){f.group, f.offset + f.size};
        }
    }
    if (!rollback) return;
    qsort(boundaries.data, boundaries.length, sizeof(tbox_style_field_boundary), tbox_style_field_boundary_compare);
    /* Font/color dependencies first, then recompute ordinary em/currentColor
     * values once, then project the remaining reverted components. */
    static const char *const dependencies[] = {"direction", "writing-mode", "font-family", "font-size", "color-scheme", "color"};
    for (size_t pass = 0; pass <= sizeof(dependencies) / sizeof(dependencies[0]); pass++) {
        bool final = pass == sizeof(dependencies) / sizeof(dependencies[0]);
        if (final) {
            tbox_vector items;
            tbox_vector_init(&items, arena, sizeof(tbox_css_resolved_declaration), computed->count + 6);
            for (size_t i = 0; i < computed->count; i++) *(tbox_css_resolved_declaration *)tbox_vector_push(&items) = computed->items[i];
            tbox_style_rollback_seeds(&items, style, parent, NULL, arena);
            /* Borrow history for custom-property rollback after var(). The
             * resolver consumes this view without destroying its owner. */
            tbox_css_computed_style base = {.items = items.data, .count = items.length, .reserved_ = computed->reserved_};
            tbox_css_computed_style_index(&base);
            resolve(style, &base, userdata);
        }
        for (size_t k = 1; k < boundaries.length; k++) {
            const tbox_style_field_boundary *a = tbox_vector_at_const(&boundaries, k - 1), *b = tbox_vector_at_const(&boundaries, k);
            if (a->group != b->group || a->offset == b->offset) continue;
            tbox_style_field field = {a->offset, b->offset - a->offset, a->group};
            bool dependency = false;
            for (size_t d = 0; d < sizeof(dependencies) / sizeof(dependencies[0]); d++)
                if (tbox_style_rollback_property_covers(tbox_string_view_from_cstr(dependencies[d]), field, style)) dependency = true;
            if (final ? dependency : !tbox_style_rollback_property_covers(tbox_string_view_from_cstr(dependencies[pass]), field, style)) continue;
            bool reverted;
            const tbox_css_resolved_declaration *winner = tbox_style_rollback_winner(candidates, history.count, field, &reverted);
            if (!reverted) continue;
            tbox_vector items;
            tbox_vector_init(&items, arena, sizeof(tbox_css_resolved_declaration), computed->count + 8);
            for (size_t i = 0; i < computed->count; i++)
                if (!tbox_style_rollback_property_covers(computed->items[i].property, field, style))
                    *(tbox_css_resolved_declaration *)tbox_vector_push(&items) = computed->items[i];
            tbox_css_resolved_declaration selected = winner != NULL ? *winner :
                (tbox_css_resolved_declaration){.value = tbox_string_view_from_cstr("unset")};
            if (winner == NULL && quirks_table_color && field.group == TBOX_STYLE_GROUP_INLINE && field.offset == offsetof(tbox_style, color))
                selected.value = tbox_string_view_from_cstr("initial");
            if (winner == NULL || tbox_style_keyword_of(selected.value) != TBOX_STYLE_KEYWORD_NONE)
                selected.property = tbox_style_rollback_property(field, style);
            *(tbox_css_resolved_declaration *)tbox_vector_push(&items) = selected;
            tbox_style_rollback_seeds(&items, style, parent, &field, arena);
            tbox_css_computed_style filtered = {.items = items.data, .count = items.length, .reserved_ = computed->reserved_};
            tbox_css_computed_style_index(&filtered);
            tbox_style source;
            resolve(&source, &filtered, userdata);
            const char *value = (const char *)tbox_style_group_get(&source, field.group) + field.offset;
            if (field.group == TBOX_STYLE_GROUP_INLINE) memcpy((char *)style + field.offset, value, field.size);
            else tbox_style_group_set(style, field.group, arena, field.offset, value, field.size);
        }
    }
    style->border_per_side = false;
    for (size_t i = 1; i < 4; i++)
        style->border_per_side |= style->border_widths[i] != style->border_widths[0] || style->border_styles[i] != style->border_styles[0] ||
            memcmp(&style->border_colors[i], &style->border_colors[0], sizeof(tbox_css_rgba)) != 0;
    style->border_width = style->border_widths[0]; style->border_style = style->border_styles[0]; style->border_color = style->border_colors[0];
    const double *r = style->border_radius_corners;
    style->border_radius = r[0] == r[1] && r[0] == r[2] && r[0] == r[3] ? r[0] : 0.0;
}
