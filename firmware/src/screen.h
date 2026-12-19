#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { WIDTH = 320, HEIGHT = 240, HEATMAP_TOP = 24, HEATMAP_SCALE = 8,
       COMPACT_HEATMAP_SCALE = 7, SCREEN_THERMAL_REGIONS = 4 };
typedef struct { int x0, y0, x1, y1; } screen_rect_t; // Right and bottom are exclusive.

size_t screen_thermal_changes(const uint16_t *previous, const uint16_t *canvas,
                              screen_rect_t changed[SCREEN_THERMAL_REGIONS]);
uint16_t *screen_init(void);
void screen_present(const uint16_t *canvas);
bool screen_present_thermal(const uint16_t *canvas);
void screen_rotate(bool upside_down);
void screen_brightness(int percent);
void screen_sleep(bool asleep);
