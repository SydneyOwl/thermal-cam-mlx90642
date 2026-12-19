#include "screen.h"
#include "thermal.h"
#include <string.h>

size_t screen_thermal_changes(const uint16_t *previous, const uint16_t *canvas,
                              screen_rect_t changed[SCREEN_THERMAL_REGIONS])
{
    enum { RIGHT = COLS * HEATMAP_SCALE, BOTTOM = HEATMAP_TOP + ROWS * HEATMAP_SCALE };
    static const screen_rect_t regions[SCREEN_THERMAL_REGIONS] = {
        {0, 0, WIDTH, HEATMAP_TOP},
        {0, HEATMAP_TOP, RIGHT, BOTTOM},
        {RIGHT, HEATMAP_TOP, WIDTH, BOTTOM},
        {0, BOTTOM, WIDTH, HEIGHT},
    };
    size_t count = 0;
    for (size_t i = 0; i < SCREEN_THERMAL_REGIONS; ++i) {
        screen_rect_t area = regions[i];
        screen_rect_t dirty = {area.x1, area.y1, area.x0, area.y0};
        size_t row_bytes = (area.x1 - area.x0) * sizeof *canvas;
        for (int y = area.y0; y < area.y1; ++y) {
            const uint16_t *before = previous + y * WIDTH;
            const uint16_t *after = canvas + y * WIDTH;
            if (!memcmp(before + area.x0, after + area.x0, row_bytes)) continue;

            int left = area.x0, right = area.x1 - 1;
            while (before[left] == after[left]) ++left;
            while (before[right] == after[right]) --right;
            if (left < dirty.x0) dirty.x0 = left;
            if (right >= dirty.x1) dirty.x1 = right + 1;
            if (y < dirty.y0) dirty.y0 = y;
            dirty.y1 = y + 1;
        }
        if (dirty.y0 < dirty.y1) {
            // Keep every RGB565 DMA row a multiple of four bytes.
            dirty.x0 &= ~1;
            dirty.x1 = (dirty.x1 + 1) & ~1;
            changed[count++] = dirty;
        }
    }
    return count;
}
