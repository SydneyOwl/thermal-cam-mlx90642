#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "trend.h"

enum { COLS = 32, ROWS = 24, PIXELS = COLS * ROWS, MAX_BAD = 4, NO_TEMP = 0xcaa6 };
enum { THERMAL_MIN_C=-40, THERMAL_MAX_C=260 };

typedef struct {
    int16_t samples[PIXELS];  // Repaired, signed, in units of 0.02 C
    uint16_t raw[PIXELS];
    uint8_t valid[PIXELS/8], overrange[PIXELS/8];
    int16_t low, high, peak, minimum;
    int cold_index;
    int peak_index;
    int center_tenths;
    unsigned repaired, overrange_count;
} thermal_t;

// Owned by the capture task. Only automatic color limits have a time history.
typedef struct {
    int16_t low, high;
    int16_t mins[2], peaks[2];
} thermal_scale_t;

bool thermal_process(const uint16_t *raw, const uint16_t *defects, thermal_t *out);
void thermal_stabilize(thermal_scale_t *s, thermal_t *f);
uint8_t thermal_color_index(const thermal_t *frame, int x, int y);
void thermal_draw(uint16_t *dst, int stride, const thermal_t *f,
                  int scale, int flip, const uint16_t *palette, int iso);
static inline bool valid_at(const thermal_t *f, int i)
{
    return (unsigned)i < PIXELS && (f->valid[i/8] & (1u << (i%8)));
}
static inline bool raw_overrange(uint16_t value) { return (int16_t)value>THERMAL_MAX_C*50; }
static inline bool overrange_at(const thermal_t *f,int i)
{
    return (unsigned)i<PIXELS && (f->overrange[i/8] & (1u << (i%8)));
}
static inline int thermal_tenths(int sample)
{
    return (sample+(sample<0 ? -2 : 2))/5;
}
static inline int thermal_point(const thermal_t *f,int index)
{
    if (index<0) return f->center_tenths;
    return valid_at(f,index) ? thermal_tenths(f->samples[index]) : INVALID_TENTHS;
}
bool thermal_point_overrange(const thermal_t *f,int index);
typedef struct {
    int16_t pixel[2], tenths[2], difference;
    bool overrange[2];
} point_comparison_t;
point_comparison_t thermal_compare(const thermal_t *f,const int16_t pixels[2]);
typedef struct { int lo, mean, hi, count; bool overrange; } region_t;
region_t thermal_region(const thermal_t *f,int a,int b);

enum { WATCH_DEFAULT_C=50, WATCH_CONFIRM_MS=500, WATCH_CLEAR_C=2, WATCH_MIN_C=THERMAL_MIN_C+WATCH_CLEAR_C,
       WATCH_MAX_GAP_MS=400, WATCH_STALE_MS=750 };
typedef struct {
    uint32_t sequence, received, pending_since;
    int16_t current, peak; // Raw units of 0.02 C.
    bool have_frame, ready, have_current, have_peak, current_overrange, peak_overrange, alerted, pending;
} hot_monitor_t;
static inline bool watch_threshold_valid(int threshold)
{
    return threshold>=WATCH_MIN_C && threshold<=THERMAL_MAX_C;
}
bool hot_monitor_update(hot_monitor_t *m,const thermal_t *frame,uint32_t sequence,uint32_t now,int threshold);

enum { TREND_INTERVAL_MS=1000 };
typedef enum { TREND_CENTER, TREND_POINT, TREND_REGION, TREND_PEAK } trend_source_t;
