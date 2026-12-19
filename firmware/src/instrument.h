#pragma once
#include "sensor.h"

typedef enum { THERMAL_MODE, AUDIO_MODE, PAUSED_MODE } instrument_mode_t;
typedef struct {
    bool asleep, listening;
    uint8_t address;
    uint32_t ready_at;
} instrument_t;
typedef enum { MODE_OK, SETTLING, THERMAL_SUSPENDED, PAUSE_READY, SLEEP_FAILED, MIC_FAILED, WAKING, WAKE_FAILED } mode_result_t;

// All transitions run on the I2C owner. The clock must stop before waking the array.
mode_result_t instrument_switch(instrument_t *state, instrument_mode_t target,
                                const sensor_t *online, uint32_t now);
bool mic_start(void);
void mic_stop(void);
