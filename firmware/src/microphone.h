#pragma once
#include "instrument.h"
#include "ui.h"

void audio_init(void);
unsigned instrument_ui(app_t *a);
void audio_boot_recover(void);
mode_result_t instrument_poll(const sensor_t *online, uint32_t now, unsigned *generation);
