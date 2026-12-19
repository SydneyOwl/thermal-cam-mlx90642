#include "battery.h"
#include <string.h>

int battery_filter_mv(int previous, const int *pin_mv, int count)
{
    if (count < 1) return 0;
    int lo = pin_mv[0], hi = lo, sum = 0;
    for (int i = 0; i < count; ++i) {
        if (pin_mv[i] < lo) lo = pin_mv[i];
        if (pin_mv[i] > hi) hi = pin_mv[i];
        sum += pin_mv[i];
    }
    // R14 and R15 are both 200 kOhm. Reject unstable or implausible batches.
    int mv = (2 * sum + count / 2) / count;
    if (hi - lo > 75 || mv < 2500 || mv > 4300) return 0;
    return previous ? (3 * previous + mv + 2) / 4 : mv;
}

int battery_percent(battery_t battery)
{
    // Generic 4.2 V single-cell Li-ion estimate, in coarse 10% steps.
    // A USB-powered board can show charger voltage even with an empty socket.
    if (battery.mv == 0 || battery.usb_host) return -1;
    static const int mv[] = {3300, 3550, 3650, 3710, 3750, 3800,
                             3850, 3910, 3990, 4080, 4200};
    for (int i = 0; i < 10; ++i)
        if (2 * battery.mv < mv[i] + mv[i+1]) return 10 * i;
    return 100;
}

void charge_filter_push(charge_filter_t *filter,int io2_mv)
{
    enum { START_MV=200, STOP_MV=400, STABLE_SAMPLES=3 };
    // CHRG was measured at 0 mV while charging and 703 mV when released.
    if (io2_mv>START_MV && io2_mv<STOP_MV) {
        filter->samples=0;
        return;
    }
    charge_state_t candidate=io2_mv<0 ? CHARGE_UNKNOWN : io2_mv<=START_MV ? CHARGE_ACTIVE : CHARGE_IDLE;
    if (candidate!=filter->candidate) {
        filter->candidate=candidate;
        filter->samples=0;
    }
    if (candidate!=filter->state && ++filter->samples>=STABLE_SAMPLES) {
        filter->state=candidate;
        filter->samples=0;
    }
}

void battery_diag_push(battery_diag_t *d,uint32_t now,bool host,const int *pin_mv)
{
    if (host!=d->host) *d=(battery_diag_t){.host=host};
    if (!battery_diag_due(d,now)) return;
    uint32_t ticks=d->count ? (now-d->last)/BAT_PERIOD : 1;
    d->last=d->count ? d->last+ticks*BAT_PERIOD : now;
    // Keep the time axis honest after a delayed UI tick. Never backfill data.
    int shift=ticks>=BAT_POINTS ? BAT_POINTS : (int)ticks;
    memmove(d->mv,d->mv+shift,(BAT_POINTS-shift)*sizeof d->mv[0]);
    for (int i=BAT_POINTS-shift;i<BAT_POINTS;i++) d->mv[i]=-1;
    d->count+=shift;
    if (d->count>BAT_POINTS) d->count=BAT_POINTS;
    d->ripple=-1;
    if (shift>1 || !pin_mv) d->continuous=0;
    if (!pin_mv) return;

    // Unlike the home indicator, retain both noisy and out-of-range batches.
    int lo=2*pin_mv[0],hi=lo,sum=0;
    for (int i=0;i<BAT_BATCH;i++) {
        int v=2*pin_mv[i];
        if (v<lo) lo=v;
        if (v>hi) hi=v;
        sum+=v;
    }
    d->mv[BAT_POINTS-1]=(sum+BAT_BATCH/2)/BAT_BATCH;
    memmove(d->low,d->low+1,(BAT_HZ-1)*sizeof d->low[0]);
    memmove(d->high,d->high+1,(BAT_HZ-1)*sizeof d->high[0]);
    d->low[BAT_HZ-1]=lo;
    d->high[BAT_HZ-1]=hi;
    if (d->continuous<BAT_POINTS) ++d->continuous;
    if (d->continuous<BAT_HZ) return;
    for (int i=0;i<BAT_HZ-1;i++) {
        if (d->low[i]<lo) lo=d->low[i];
        if (d->high[i]>hi) hi=d->high[i];
    }
    d->ripple=hi-lo;
}
