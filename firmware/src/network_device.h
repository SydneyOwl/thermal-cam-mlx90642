#pragma once
#include "ui.h"
#include "nvs_image.h"

void network_boot_begin(void);
void network_device_init(app_t *app,bool load_wifi);
nvs_image_t *network_device_poll(app_t *app,bool acquisition_paused);
void network_boot_poll(bool display_ready,bool acquisition_alive);
bool network_sleep(bool prepare);
