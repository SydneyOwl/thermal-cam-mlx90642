#pragma once
#include "thermal.h"

enum { SENSOR_SDA = 16, SENSOR_SCL = 15, SENSOR_FRAME_TIMEOUT_MS = 1250 };
typedef struct {
    uint8_t address;
    uint8_t hz;
    bool step, writable;
    uint16_t before, after;
    uint16_t defects[MAX_BAD];
} sensor_t;

enum {
    SENSOR_WAIT, SENSOR_FRAME, SENSOR_OVERLAP, SENSOR_INVALID,
    SENSOR_ABSENT, SENSOR_CONFIG, SENSOR_FORMAT, SENSOR_INIT, SENSOR_IO
};

static inline bool sensor_frame_fresh(uint32_t now,uint32_t captured_at)
{
    return now-captured_at<SENSOR_FRAME_TIMEOUT_MS;
}

// Probe and attach are implemented by the board port. Only one sensor is active.
bool bus_select(uint8_t addr);
void bus_release(void);
unsigned bus_errors(void);
int sensor_open(sensor_t *s);
int sensor_read(sensor_t *s, uint16_t *raw);
int sensor_recovery(const sensor_t *s, int fault, int original);
bool sensor_rate(sensor_t *s, unsigned hz, bool (*save_original)(uint16_t word));
