#pragma once
#include "esp_partition.h"
#include "network_ui.h"
#include "rd_manifest.h"

bool rd_ota_configured(void);
ota_issue_t rd_check(rd_release_t *release);
ota_issue_t rd_download(const rd_release_t *release,const esp_partition_t **written,bool *cancelled,
                        bool (*cancel)(void),void (*stage)(ota_state_t,unsigned));
