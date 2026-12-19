#include "media.h"
#include "media_port.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "diskio_sdmmc.h"
#include "card_format.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static QueueHandle_t requests, results, frames;
static portMUX_TYPE capture_lock=portMUX_INITIALIZER_UNLOCKED;
static sdmmc_card_t *card;
static void (*run_job)(media_job_t *);
static bool (*service_frames)(void);

static void worker(void *arg)
{
    (void)arg;
    media_job_t job;
    for (;;) {
        TickType_t wait=service_frames() ? pdMS_TO_TICKS(12) : portMAX_DELAY;
        if (xQueueReceive(requests,&job,wait)!=pdPASS) continue;
        run_job(&job);
        xQueueSend(results,&job,portMAX_DELAY);
    }
}

bool media_port_start(void (*work)(media_job_t *),bool (*service)(void))
{
    run_job=work;
    service_frames=service;
    requests=xQueueCreate(1,sizeof(media_job_t));
    results=xQueueCreate(1,sizeof(media_job_t));
    if (requests && results && xTaskCreatePinnedToCore(worker,"card",10240,NULL,3,NULL,0)==pdPASS) return true;
    if (requests) vQueueDelete(requests);
    if (results) vQueueDelete(results);
    requests=results=NULL;
    return false;
}

bool media_port_submit(const media_job_t *job) { return xQueueSend(requests,job,0)==pdPASS; }

bool media_port_collect(media_job_t *job,uint32_t now)
{
    (void)now;
    return xQueueReceive(results,job,0)==pdPASS;
}

uint32_t media_port_now(void) { return esp_timer_get_time()/1000; }

bool media_port_mount(void)
{
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    host.max_freq_khz=20000;
    sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk=38; slot.cmd=40; slot.d0=39; slot.d1=41; slot.d2=48; slot.d3=47;
    slot.flags|=SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    const esp_vfs_fat_sdmmc_mount_config_t config={
        .format_if_mount_failed=false,.max_files=7,.allocation_unit_size=16384
    };
    for (int width=4;width>=1;width-=3) {
        slot.width=width;
        if (esp_vfs_fat_sdmmc_mount(MEDIA_ROOT,&host,&slot,&config,&card)==ESP_OK) return true;
        card=NULL;
    }
    return false;
}

bool media_port_unmount(void)
{
    if (!card) return true;
    esp_err_t status=esp_vfs_fat_sdcard_unmount(MEDIA_ROOT,card);
    card=NULL;
    return status==ESP_OK;
}

bool media_port_format(void)
{
    if (!media_port_card_ready()) return false;
    return format_mounted_fat(ff_diskio_get_pdrv_card(card));
}

bool media_port_mounted(void) { return card!=NULL; }
bool media_port_card_ready(void)
{
    return card && sdmmc_get_status(card)==ESP_OK;
}

bool media_port_free_bytes(uint64_t *available)
{
    uint64_t total;
    return esp_vfs_fat_info(MEDIA_ROOT,&total,available)==ESP_OK;
}

void *media_port_realloc(void *ptr,size_t size)
{
    return heap_caps_realloc(ptr,size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
}

bool media_port_open_frames(sample_t *storage)
{
    static StaticQueue_t frame_queue;
    if (frames) return false;
    frames=xQueueCreateStatic(MEDIA_FRAME_QUEUE_DEPTH,sizeof(sample_t),(uint8_t *)storage,&frame_queue);
    return frames!=NULL;
}
unsigned media_port_frame_count(void) { return uxQueueMessagesWaiting(frames); }
void media_port_close_frames(void) { vQueueDelete(frames); frames=NULL; }
bool media_port_put_frame(const sample_t *frame) { return xQueueSend(frames,frame,0)==pdPASS; }
bool media_port_get_frame(sample_t *frame) { return xQueueReceive(frames,frame,0)==pdPASS; }
void media_port_lock_capture(void) { portENTER_CRITICAL(&capture_lock); }
void media_port_unlock_capture(void) { portEXIT_CRITICAL(&capture_lock); }
void media_port_wait_capture(void) { vTaskDelay(1); }

void media_port_log_recovery(unsigned id) { ESP_LOGI("card","Recovered photo %u",id); }

void media_port_log_recording(unsigned written,unsigned dropped,unsigned failures)
{
    ESP_LOGI("card","written=%u dropped=%u fault=%u",written,dropped,failures);
}
