#pragma once
#include "ui.h"

void mock_network_boot(app_t *a,bool enabled,int remembered);
int mock_network_saved_ap(void);
void mock_network_scenario(app_t *a,int value);
void mock_network_request(app_t *a);
void mock_network_tick(app_t *a);
