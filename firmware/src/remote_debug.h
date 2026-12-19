#pragma once
#include "ui.h"
#include <stddef.h>
#include <stdint.h>

void remote_debug_init(app_t *app,bool load_saved);
void remote_debug_close_settings(void);
void remote_debug_poll(app_t *app);
bool remote_debug_busy(void);
void remote_debug_sample(const app_t *app,unsigned captured_fps10);
