#pragma once
#include "network_ui.h"
#include <stdint.h>

// The first two fields match the original ota1 blob. A zero subtype means
// there is no trustworthy slot record for deciding whether to reject a build.
typedef struct { uint32_t pending, rejected, subtype; } ota_history_t;

static inline ota_state_t ota_history_reconcile(ota_history_t *history,uint32_t running,
                                                bool target_rolled_back)
{
    if (!history->pending) return OTA_IDLE;
    ota_state_t result=OTA_FAILED;
    if (history->pending==running) result=OTA_SUCCESS;
    else if (history->subtype && target_rolled_back) {
        history->rejected=history->pending;
        result=OTA_ROLLED_BACK;
    }
    history->pending=history->subtype=0;
    return result;
}
