#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { CHARGE_UNKNOWN, CHARGE_IDLE, CHARGE_ACTIVE } charge_state_t;
typedef struct {
    charge_state_t state, candidate;
    unsigned samples;
} charge_filter_t;

typedef struct {
    int mv;         // Voltage at BAT+, or zero if the measurement is unavailable.
    bool usb_host;  // USB bus activity only.
    charge_state_t charge;
} battery_t;

void battery_init(void);
int battery_percent(battery_t battery);
int battery_filter_mv(int previous, const int *pin_mv, int count);
void charge_filter_push(charge_filter_t *filter, int io2_mv);

// One horizontal pixel per quarter second, including both time endpoints.
enum { BAT_BATCH=16, BAT_HZ=4, BAT_PERIOD=1000/BAT_HZ, BAT_POINTS=60*BAT_HZ+1 };
typedef struct {
    int16_t mv[BAT_POINTS]; // BAT+ batch averages, newest last. -1 marks a gap.
    int16_t low[BAT_HZ], high[BAT_HZ];
    int ripple, count, continuous, io2_mv;
    uint32_t last;
    bool host, io2_valid;
} battery_diag_t;

static inline bool battery_diag_due(const battery_diag_t *d,uint32_t now)
{
    return !d->count || now-d->last>=BAT_PERIOD;
}
battery_t battery_poll(uint32_t now_ms, battery_diag_t *diag);
void battery_diag_push(battery_diag_t *d,uint32_t now,bool host,const int *pin_mv);
