#include "network_memory.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>

// The allocation failure hook can run in an ISR or with caches disabled.
// Record only numbers and the calling task. No logging, heap calls or strings.
static portMUX_TYPE gate=portMUX_INITIALIZER_UNLOCKED;
static atomic_uint failures;
static TaskHandle_t owner;
static size_t requested;

static void IRAM_ATTR allocation_failed(size_t size,uint32_t caps,const char *function)
{
    (void)function;
    if (!(caps&MALLOC_CAP_DMA)) return;
    TaskHandle_t task=xPortInIsrContext() ? NULL : xTaskGetCurrentTaskHandle();
    portENTER_CRITICAL_SAFE(&gate);
    owner=task;
    requested=size;
    ++failures;
    portEXIT_CRITICAL_SAFE(&gate);
}

void network_memory_init(void)
{
    if (heap_caps_register_failed_alloc_callback(allocation_failed)!=ESP_OK)
        ESP_LOGW("net_mem","DMA allocation diagnostics unavailable");
}

unsigned network_dma_mark(void) { return failures; }

bool network_dma_failed(unsigned mark)
{
    if (mark==failures) return false;
    TaskHandle_t task=xTaskGetCurrentTaskHandle();
    portENTER_CRITICAL(&gate);
    bool match=owner==task;
    portEXIT_CRITICAL(&gate);
    return match;
}

// Use fixed operation names only. Never log a URL, request header or payload.
void network_memory(const char *operation,const char *phase)
{
    const unsigned caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    const unsigned dma=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
    portENTER_CRITICAL(&gate);
    unsigned count=failures,bytes=requested;
    portEXIT_CRITICAL(&gate);
    ESP_LOGI("net_mem","op=%s phase=%s internal=%u largest=%u psram=%u dma=%u dma_largest=%u dma_fails=%u dma_last=%u",
             operation,phase,(unsigned)heap_caps_get_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_free_size(dma),(unsigned)heap_caps_get_largest_free_block(dma),
             count,bytes);
}
