#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct { int16_t x, y; } touch_point_t;
// Signed raw-coordinate offsets at the four reference lines. Zero is identity.
typedef struct { int16_t left, right, top, bottom; } touch_map_t;
enum { CAL_REVIEW=5, CAL_CLEAR=6, CAL_RADIUS=30, CAL_SAMPLES=7 };
typedef struct {
    int step;
    bool retry;
    int samples;
    touch_point_t corners[4], down, contact[CAL_SAMPLES], center;
    touch_map_t candidate;
} calibration_t;

extern const touch_point_t cal_targets[5];
bool touch_map_valid(const touch_map_t *m);
touch_point_t touch_correct(const touch_map_t *m, touch_point_t raw);
touch_point_t cal_median(const calibration_t *c);
bool cal_sample(calibration_t *c, touch_point_t raw, bool rotated);
