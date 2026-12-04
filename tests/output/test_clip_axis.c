#include "test_support.h"
#include <string.h>
#include <tbox/tbox.h>

int tbox_test_clip_axis_run(void) {
    int failures = 0;
    enum {
        width  = 100,
        height = 80
    };
    uint32_t pixels[width * height], partial[width * height];
    tbox_paint_op op = {
        .kind = TBOX_PAINT_FILL_RECT, .rect = { 0,   0,  width, height },
             .color = { 255, 0,  0,     255    },
             .has_clip = true, .clip = { 10,  10, 20,    20     },
             .clip_axis = TBOX_PAINT_CLIP_X
    };
    tbox_display_list list = { &op, 1 };
    for (size_t i = 0; i < width * height; i++)
        pixels[i] = 0xffffffffu;
    tbox_raster_display_list(pixels, width, height, &list);
    TBOX_TEST_ASSERT(pixels[60 * width + 15] == 0xffff0000u && pixels[15 * width + 5] == 0xffffffffu);
    tbox_damage_tracker *tracker = tbox_damage_tracker_create();
    TBOX_TEST_REQUIRE(tracker != NULL);
    tbox_damage damage = tbox_damage_tracker_update(tracker, &list, width, height);
    tbox_raster_display_list_damaged(partial, width, height, &list, &damage);
    op.clip_axis = TBOX_PAINT_CLIP_Y;
    damage       = tbox_damage_tracker_update(tracker, &list, width, height);
    TBOX_TEST_ASSERT(damage.full || damage.count != 0);
    tbox_raster_display_list_damaged(partial, width, height, &list, &damage);
    for (size_t i = 0; i < width * height; i++)
        pixels[i] = 0xffffffffu;
    tbox_raster_display_list(pixels, width, height, &list);
    TBOX_TEST_ASSERT(pixels[15 * width + 60] == 0xffff0000u && pixels[60 * width + 15] == 0xffffffffu);
    TBOX_TEST_ASSERT(memcmp(pixels, partial, sizeof(pixels)) == 0);
    tbox_damage_tracker_destroy(tracker);
    for (int transformed = 0; transformed < 2; transformed++) {
        tbox_paint_op ops[] = {
            { .kind = TBOX_PAINT_LAYER_BEGIN, .color = { 0, 0, 0, 128 }, .has_clip = true, .clip = { 10, 0, 20, 0 }, .clip_axis = TBOX_PAINT_CLIP_X, .has_transform = transformed != 0, .transform = { 0, 1, -1, 0, 80, 0 } },
            { .kind = TBOX_PAINT_FILL_RECT, .rect = { 0, 0, 80, 80 }, .color = { 255, 0, 0, 255 } },
            { .kind = TBOX_PAINT_LAYER_END },
        };
        list = (tbox_display_list){ ops, 3 };
        for (size_t i = 0; i < width * height; i++)
            pixels[i] = 0xffffffffu;
        tbox_raster_display_list(pixels, width, height, &list);
        TBOX_TEST_ASSERT(pixels[60 * width + 15] != 0xffffffffu);
        TBOX_TEST_ASSERT(pixels[60 * width + 5] == 0xffffffffu);
    }
    return failures;
}
