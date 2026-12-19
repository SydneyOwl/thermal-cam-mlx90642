#pragma once
#include "ui.h"

typedef enum { PREFS_NORMAL, PREFS_FACTORY_READY, PREFS_FACTORY_ERROR, PREFS_STORAGE_ERROR } prefs_boot_t;
prefs_boot_t prefs_load(app_t *a);
void prefs_close(void);
bool prefs_request_factory_reset(void);
bool prefs_finish_factory_reset(void);
bool prefs_save(const app_t *a);
bool calibration_save(const touch_map_t *map);
bool watch_threshold_save(int16_t threshold);
int original_rate(uint8_t address);
bool save_rate(uint16_t word);
