#include "trend.h"
#include <string.h>

void trend_push(trend_t *t,uint32_t now,uint32_t interval_ms,int value)
{
    if (!interval_ms) return;
    uint32_t elapsed=t->count ? (now-t->last)/interval_ms : 1;
    if (!elapsed) return;
    t->last=t->count ? t->last+elapsed*interval_ms : now;
    unsigned shift=elapsed<TREND_POINTS ? elapsed : TREND_POINTS;
    // The rightmost sample is newest. Missed intervals have no reading.
    memmove(t->values,t->values+shift,(TREND_POINTS-shift)*sizeof t->values[0]);
    for (unsigned i=TREND_POINTS-shift;i<TREND_POINTS-1;++i) t->values[i]=INVALID_TENTHS;
    t->values[TREND_POINTS-1]=value;
    t->count+=shift;
    if (t->count>TREND_POINTS) t->count=TREND_POINTS;
}

bool trend_bounds(const trend_t *t,int *low,int *high)
{
    int minimum=INT16_MAX,maximum=INT16_MIN;
    for (unsigned i=TREND_POINTS-t->count;i<TREND_POINTS;++i) {
        int v=t->values[i];
        if (v==INVALID_TENTHS) continue;
        if (v<minimum) minimum=v;
        if (v>maximum) maximum=v;
    }
    if (low) *low=minimum;
    if (high) *high=maximum;
    return minimum<=maximum;
}
