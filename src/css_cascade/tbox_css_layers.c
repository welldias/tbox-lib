#include "tbox_css_cascade_internal.h"

#include "base/tbox_string.h"
#include "css_parser/tbox_css_stylesheet.h"

typedef struct tbox_css_joint_layer {
    tbox_string_view name;
    size_t parent;
    tbox_css_origin origin;
    unsigned rank;
} tbox_css_joint_layer;

static size_t tbox_css_joint_layer_child(tbox_vector *layers, size_t parent, tbox_css_origin origin, tbox_string_view name) {
    for (size_t i = 0; name.size > 0 && i < layers->length; i++) {
        const tbox_css_joint_layer *node = tbox_vector_at_const(layers, i);
        if (node->parent == parent && node->origin == origin && tbox_string_view_equal(node->name, name)) return i + 1;
    }
    size_t id = layers->length + 1;
    tbox_css_joint_layer *node = tbox_vector_push(layers);
    if (node == NULL) return 0;
    *node = (tbox_css_joint_layer){ .name = name, .parent = parent, .origin = origin };
    return id;
}

/* Postorder without C recursion: a dotted layer name can be very deep. */
static bool tbox_css_joint_layer_ranks(tbox_arena *arena, tbox_vector *layers) {
    typedef struct { size_t parent, next; } tbox_css_layer_visit;
    tbox_css_layer_visit *stack = tbox_arena_alloc_zero(arena, (layers->length + 1) * sizeof(*stack));
    if (stack == NULL) return false;
    size_t depth = 1;
    unsigned rank = 0;
    while (depth > 0) {
        tbox_css_layer_visit *visit = &stack[depth - 1];
        bool child = false;
        while (visit->next < layers->length) {
            size_t i = visit->next++;
            const tbox_css_joint_layer *node = tbox_vector_at_const(layers, i);
            if (node->parent == visit->parent) {
                stack[depth++] = (tbox_css_layer_visit){i + 1, 0};
                child = true;
                break;
            }
        }
        if (child) continue;
        if (visit->parent != 0) {
            tbox_css_joint_layer *node = tbox_vector_at(layers, visit->parent - 1);
            node->rank = ++rank;
        }
        depth--;
    }
    return true;
}

/* Container conditions can differ per element, so their layer mentions
 * participate globally. Document-wide media ancestors still constrain them. */
static bool tbox_css_layer_event_active(const tbox_css_media_condition *media,
    double width, double height, bool reduced_motion) {
    for (; media != NULL; media = media->parent) {
        if (media->container) continue;
        tbox_css_media_condition condition = *media;
        condition.parent = NULL;
        if (!tbox_css_cascade_media_matches(&condition, width, height, reduced_motion)) return false;
    }
    return true;
}

const tbox_css_cascade_source *tbox_css_cascade_prepare_layers(tbox_arena *arena,
    const tbox_css_cascade_source *sources, size_t count, double width, double height, bool reduced_motion) {
    size_t sheets[4] = {0};
    bool missing[4] = {false};
    bool conditional[4] = {false};
    for (size_t i = 0; i < count; i++) {
        const tbox_css_stylesheet *sheet = sources[i].stylesheet;
        if (sheet == NULL || sheet->layer_count == 0) continue;
        sheets[sources[i].origin]++;
        conditional[sources[i].origin] |= sheet->conditional_layers;
        missing[sources[i].origin] |= sheet->linked_layers == NULL || (sheet->conditional_layers &&
            (sheet->layer_width != width || sheet->layer_height != height || sheet->layer_reduced_motion != reduced_motion));
    }
    bool merge = false;
    for (size_t i = 0; i < 4; i++) merge |= (sheets[i] > 1 || conditional[i]) && missing[i];
    if (!merge) return sources;

    tbox_css_cascade_source *prepared = tbox_arena_alloc(arena, count * sizeof(*prepared));
    size_t **ids = tbox_arena_alloc_zero(arena, count * sizeof(*ids));
    if (prepared == NULL || ids == NULL) return sources;
    tbox_vector layers;
    tbox_vector_init(&layers, arena, sizeof(tbox_css_joint_layer), 0);
    for (size_t i = 0; i < count; i++) {
        const tbox_css_stylesheet *sheet = sources[i].stylesheet;
        prepared[i] = sources[i];
        if (sheet == NULL || sheet->layer_count == 0) continue;
        ids[i] = tbox_arena_alloc_zero(arena, (sheet->layer_count + 1) * sizeof(**ids));
        if (ids[i] == NULL) return sources;
        for (size_t j = 0; j < sheet->layer_event_count; j++) {
            const tbox_css_layer_event *event = &sheet->layer_events[j];
            if (ids[i][event->layer] != 0 || !tbox_css_layer_event_active(event->media, width, height, reduced_motion)) continue;
            const tbox_css_layer_node *node = &sheet->layers[event->layer - 1];
            /* Prefix mentions precede child mentions in every layer path. */
            if (node->parent != 0 && ids[i][node->parent] == 0) return sources;
            ids[i][event->layer] = tbox_css_joint_layer_child(&layers, ids[i][node->parent], sources[i].origin, node->name);
            if (ids[i][event->layer] == 0) return sources;
        }
    }
    if (!tbox_css_joint_layer_ranks(arena, &layers)) return sources;
    for (size_t i = 0; i < count; i++) {
        const tbox_css_stylesheet *sheet = sources[i].stylesheet;
        if (sheet == NULL || sheet->layer_count == 0) continue;
        unsigned *ranks = tbox_arena_alloc_zero(arena, (sheet->layer_count + 1) * sizeof(*ranks));
        tbox_css_stylesheet *copy = tbox_arena_alloc(arena, sizeof(*copy));
        if (ranks == NULL || copy == NULL) return sources;
        for (size_t j = 0; j < sheet->layer_count; j++) {
            if (ids[i][j + 1] == 0) continue; /* all mentions globally inactive */
            const tbox_css_joint_layer *joint = tbox_vector_at_const(&layers, ids[i][j + 1] - 1);
            if (sheet->layers[j].rank > 0) ranks[sheet->layers[j].rank] = joint->rank;
        }
        *copy = *sheet;
        copy->linked_layers = ranks;
        copy->layer_width = width;
        copy->layer_height = height;
        copy->layer_reduced_motion = reduced_motion;
        prepared[i].stylesheet = copy;
    }
    return prepared;
}
