#pragma once
#include "network_ui.h"
#include "nvs_image.h"

typedef void (*backup_report_t)(backup_state_t stage,unsigned percent);

// Only a fully authenticated, compatible restore yields an image.
backup_state_t rd_backup(bool restore,const char *version,uint32_t build,
                         backup_report_t stage,nvs_image_t **output);
