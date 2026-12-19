#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { TREND_POINTS=61, INVALID_TENTHS=-9999 };
typedef struct {
    uint32_t last;
    int16_t values[TREND_POINTS];
    unsigned count;
} trend_t;

static inline bool trend_due(const trend_t *t,uint32_t now,uint32_t interval_ms)
{
    return !t->count || now-t->last>=interval_ms;
}

void trend_push(trend_t *t,uint32_t now,uint32_t interval_ms,int value);
bool trend_bounds(const trend_t *t,int *low,int *high);
