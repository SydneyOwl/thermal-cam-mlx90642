#include "rd_ota.h"
#include "rd_http.h"
#include "esp_app_format.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mbedtls/sha256.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    CHECK_TIMEOUT_S=30, BODY_TIMEOUT_MS=1000, IDLE_TIMEOUT_S=15,
    DOWNLOAD_TIMEOUT_S=300, DOWNLOAD_ATTEMPTS=2, CHUNK=4096,
    APP_PREFIX=sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t)
};
_Static_assert(CHUNK>=APP_PREFIX,"The first OTA block must contain the app descriptor");
static const char *const TAG="ota";

bool rd_ota_configured(void)
{
#if defined(RD_OFFLINE_TEST) && RD_OFFLINE_TEST
    ESP_LOGW(TAG,"MLX_RD_OTA_OFFLINE_TEST");
#elif !RD_ENABLED
    ESP_LOGW(TAG,"MLX_RD_PUBLIC");
#endif
    return RD_ENABLED;
}

bool rd_time_ready(void)
{
    const time_t earliest=1735689600; // 2025-01-01 UTC
    if (time(NULL)>=earliest) return true;
    esp_sntp_config_t config=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    if (esp_netif_sntp_init(&config)!=ESP_OK) return false;
    esp_err_t result=esp_netif_sntp_sync_wait(pdMS_TO_TICKS(8000));
    esp_netif_sntp_deinit();
    return result==ESP_OK && time(NULL)>=earliest;
}

static https_result_t request(const char *url,const char *operation,esp_http_client_handle_t *http)
{
    esp_http_client_config_t cfg={.url=url};
    *http=rd_client(&cfg);
    if (!*http) return HTTPS_FAILED;
    https_result_t err=network_open(*http,0,operation);
    if (err!=HTTPS_OK) {
        esp_http_client_cleanup(*http);
        *http=NULL;
    }
    return err;
}

static ota_issue_t status_issue(int status)
{
    return status==401 || status==403 ? OTA_SERVICE_DENIED : OTA_SERVICE;
}

ota_issue_t rd_check(rd_release_t *release)
{
    if (!rd_ota_configured()) return OTA_NO_CONFIG;
    if (!rd_time_ready()) return OTA_CLOCK;
    esp_http_client_handle_t http;
    https_result_t opened=request(RD_ORIGIN "/latest","check",&http);
    if (opened!=HTTPS_OK) return opened==HTTPS_NO_MEMORY ? OTA_NO_MEMORY :
        opened==HTTPS_TIMEOUT ? OTA_TIMEOUT : opened==HTTPS_CERTIFICATE ? OTA_CERTIFICATE : OTA_SERVICE;
    int64_t length=esp_http_client_fetch_headers(http);
    int status=esp_http_client_get_status_code(http);
    ota_issue_t failure=status_issue(status);
    if (length==-ESP_ERR_HTTP_EAGAIN) failure=OTA_TIMEOUT;
    else if (status==204) {
        release->build=0;
        failure=OTA_NO_ISSUE;
    } else if (status==200 && length>=0 && length<=RD_ENVELOPE_MAX) {
        char *data=heap_caps_malloc(RD_ENVELOPE_MAX+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!data) failure=OTA_NO_MEMORY;
        else {
            int64_t deadline=esp_timer_get_time()+CHECK_TIMEOUT_S*INT64_C(1000000);
            size_t received=0;
            int count;
            do {
                count=esp_http_client_read(http,data+received,RD_ENVELOPE_MAX+1-received);
                if (count>0) received+=(size_t)count;
            } while (count>0 && received<=RD_ENVELOPE_MAX && esp_timer_get_time()<deadline);
            if (count==-ESP_ERR_HTTP_EAGAIN || esp_timer_get_time()>=deadline) failure=OTA_TIMEOUT;
            else if (count==0 && esp_http_client_is_complete_data_received(http)) {
                data[received]=0;
                failure=rd_manifest(data,received,rd_public_key,release) ? OTA_NO_ISSUE : OTA_BAD_IMAGE;
            }
            free(data);
        }
    }
    esp_http_client_cleanup(http);
    return failure;
}

static bool matches_app(const uint8_t *data,const rd_release_t *release)
{
    esp_image_header_t image;
    esp_app_desc_t app;
    memcpy(&image,data,sizeof image);
    memcpy(&app,data+sizeof image+sizeof(esp_image_segment_header_t),sizeof app);
    return image.magic==ESP_IMAGE_HEADER_MAGIC && image.chip_id==ESP_CHIP_ID_ESP32S3 &&
        image.spi_size==ESP_IMAGE_FLASH_SIZE_16MB && image.hash_appended && image.segment_count>0 &&
        image.segment_count<=ESP_IMAGE_MAX_SEGMENTS && app.magic_word==ESP_APP_DESC_MAGIC_WORD &&
        strnlen(app.project_name,sizeof app.project_name)==strlen(RD_APP) &&
        !memcmp(app.project_name,RD_APP,strlen(RD_APP)) &&
        strnlen(app.version,sizeof app.version)==strlen(release->version) &&
        !memcmp(app.version,release->version,strlen(release->version));
}

static bool receiving(bool (*cancel)(void),int64_t deadline)
{
    return !cancel() && esp_timer_get_time()<deadline;
}

static int read_block(esp_http_client_handle_t http,uint8_t *data,size_t size,int64_t *receive_us,
                      int64_t deadline,bool (*cancel)(void))
{
    int64_t idle=esp_timer_get_time()+IDLE_TIMEOUT_S*INT64_C(1000000);
    if (idle<deadline) deadline=idle;
    int count=-ESP_ERR_HTTP_EAGAIN;
    while (count==-ESP_ERR_HTTP_EAGAIN && receiving(cancel,deadline)) {
        int64_t started=esp_timer_get_time();
        count=esp_http_client_read(http,(char *)data,size);
        *receive_us+=esp_timer_get_time()-started;
    }
    return count;
}

static ota_issue_t download_attempt(const rd_release_t *release,const esp_partition_t *slot,
                                    int64_t deadline,bool *cancelled,bool *retryable,
                                    bool (*cancel)(void),void (*stage)(ota_state_t,unsigned))
{
    *retryable=false;
    const size_t size=release->size;
    size_t received=0;
    uint8_t *image=NULL, *block=NULL;
    esp_ota_handle_t ota=0;
    bool locked=false;
    int status=0, last_read=0;
    struct { int64_t response, receive, sha, write, validate; } elapsed_us={0};
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    ota_issue_t failure=OTA_TRANSFER_LOST;

    char url[sizeof(RD_ORIGIN "/releases/4294967295/artifact")];
    snprintf(url,sizeof url,RD_ORIGIN "/releases/%" PRIu32 "/artifact",release->build);
    int64_t started=esp_timer_get_time();
    wifi_ps_type_t saved_ps;
    bool restore_ps=esp_wifi_get_ps(&saved_ps)==ESP_OK && saved_ps!=WIFI_PS_NONE &&
                    esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK;
    esp_http_client_handle_t http;
    https_result_t opened=request(url,"download",&http);
    int64_t length=http ? esp_http_client_fetch_headers(http) : -1;
    elapsed_us.response=esp_timer_get_time()-started;
    if (opened!=HTTPS_OK) {
        if (opened==HTTPS_NO_MEMORY) failure=OTA_NO_MEMORY;
        else if (opened==HTTPS_CERTIFICATE) failure=OTA_CERTIFICATE;
        else {
            if (opened==HTTPS_TIMEOUT) failure=OTA_TIMEOUT;
            *retryable=true;
        }
        goto finish;
    }
    if (length==-ESP_ERR_HTTP_EAGAIN) {
        failure=OTA_TIMEOUT;
        *retryable=true;
        goto finish;
    }
    status=esp_http_client_get_status_code(http);
    if (status!=200) {
        if (status>0) failure=status_issue(status);
        *retryable=status<=0 || status==408 || status==502 || status==503 || status==504;
        goto finish;
    }
    if (length<0) {
        *retryable=true;
        goto finish;
    }
    if ((length && length!=release->size) || esp_http_client_set_timeout_ms(http,BODY_TIMEOUT_MS)!=ESP_OK)
        goto finish;

    image=heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!image) {
        // Only the streaming fallback writes flash while TLS is still active.
        block=heap_caps_malloc(CHUNK,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
        if (!block) {
            failure=OTA_NO_MEMORY;
            goto finish;
        }
        if (mbedtls_sha256_starts(&sha,0)!=0) {
            failure=OTA_BAD_IMAGE;
            goto finish;
        }
    }
    network_memory("download",image ? "psram" : "stream");

    unsigned previous=0;
    while (received<size) {
        size_t count=size-received;
        if (count>CHUNK) count=CHUNK;
        uint8_t *destination=image ? image+received : block;
        for (size_t filled=0;filled<count;) {
            last_read=read_block(http,destination+filled,count-filled,&elapsed_us.receive,deadline,cancel);
            if (last_read<=0) {
                *retryable=true;
                goto finish;
            }
            if ((size_t)last_read>count-filled) goto finish;
            filled+=(size_t)last_read;
            received+=(size_t)last_read;
        }
        if (!receiving(cancel,deadline)) goto finish;
        if (!image) {
            if (!ota && !matches_app(block,release)) {
                failure=OTA_BAD_IMAGE;
                goto finish;
            }
            started=esp_timer_get_time();
            esp_err_t result=ota ? ESP_OK : esp_ota_begin(slot,OTA_WITH_SEQUENTIAL_WRITES,&ota);
            if (result==ESP_OK) result=esp_ota_write(ota,block,count);
            elapsed_us.write+=esp_timer_get_time()-started;
            if (result!=ESP_OK) {
                failure=OTA_WRITE_FAILED;
                goto finish;
            }
            started=esp_timer_get_time();
            int hash_result=mbedtls_sha256_update(&sha,block,count);
            elapsed_us.sha+=esp_timer_get_time()-started;
            if (hash_result!=0) {
                failure=OTA_BAD_IMAGE;
                goto finish;
            }
        }
        unsigned percent=(unsigned)(received*100/size);
        if (percent!=previous) { stage(OTA_DOWNLOADING,percent); previous=percent; }
    }
    if (!receiving(cancel,deadline)) goto finish;
    uint8_t extra;
    last_read=read_block(http,&extra,1,&elapsed_us.receive,deadline,cancel);
    if (last_read<0 || (last_read==0 && !esp_http_client_is_complete_data_received(http))) {
        *retryable=true;
        goto finish;
    }
    if (last_read!=0 || !receiving(cancel,deadline)) goto finish;
    locked=true;
    esp_http_client_cleanup(http);
    http=NULL;
    if (restore_ps && esp_wifi_set_ps(saved_ps)==ESP_OK) restore_ps=false;

    stage(OTA_VERIFYING,100);
    uint8_t digest[32];
    if (image && !matches_app(image,release)) {
        failure=OTA_BAD_IMAGE;
        goto finish;
    }
    started=esp_timer_get_time();
    int hash_result=image ? mbedtls_sha256(image,size,digest,0) : mbedtls_sha256_finish(&sha,digest);
    elapsed_us.sha+=esp_timer_get_time()-started;
    if (hash_result!=0 || memcmp(digest,release->sha256,sizeof digest)) {
        failure=OTA_BAD_IMAGE;
        goto finish;
    }

    if (image) {
        // Release TLS and validate the entire image before reserving internal
        // staging memory. A failed allocation must leave the slot untouched.
        block=heap_caps_malloc(CHUNK,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
        if (!block) {
            failure=OTA_NO_MEMORY;
            goto finish;
        }
        network_memory("download","writing");
        stage(OTA_WRITING,0);
        previous=0;
        started=esp_timer_get_time();
        // Erase only the image's range. Stage each write in internal RAM for cache-off flash access.
        esp_err_t result=esp_ota_begin(slot,size,&ota);
        for (size_t offset=0;result==ESP_OK && offset<size;) {
            size_t count=size-offset;
            if (count>CHUNK) count=CHUNK;
            memcpy(block,image+offset,count);
            result=esp_ota_write(ota,block,count);
            if (result!=ESP_OK) break;
            offset+=count;
            unsigned percent=(unsigned)(offset*100/size);
            if (percent!=previous) { stage(OTA_WRITING,percent); previous=percent; }
        }
        elapsed_us.write=esp_timer_get_time()-started;
        if (result!=ESP_OK) {
            failure=OTA_WRITE_FAILED;
            goto finish;
        }
    }

    started=esp_timer_get_time();
    esp_err_t valid=esp_ota_end(ota);
    elapsed_us.validate=esp_timer_get_time()-started;
    ota=0; // esp_ota_end consumes the handle even if validation fails.
    if (valid!=ESP_OK) {
        failure=OTA_BAD_IMAGE;
        goto finish;
    }
    failure=OTA_NO_ISSUE;

finish:
    if (ota) esp_ota_abort(ota);
    *cancelled=!locked && cancel();
    if (!*cancelled && failure==OTA_TRANSFER_LOST &&
        (last_read==-ESP_ERR_HTTP_EAGAIN || esp_timer_get_time()>=deadline)) failure=OTA_TIMEOUT;
    ESP_LOGI(TAG,"build=%" PRIu32 " mode=%s http=%d read=%d bytes=%zu/%zu response=%" PRId64
             "ms download=%" PRId64 "ms sha=%" PRId64 "ms flash=%" PRId64 "ms image=%" PRId64
             "ms result=%u cancelled=%d",release->build,image ? "psram" : block ? "stream" : "none",
             status,last_read,received,size,elapsed_us.response/1000,elapsed_us.receive/1000,
             elapsed_us.sha/1000,elapsed_us.write/1000,elapsed_us.validate/1000,(unsigned)failure,*cancelled);
    free(image);
    free(block);
    mbedtls_sha256_free(&sha);
    if (http) esp_http_client_cleanup(http);
    if (restore_ps && esp_wifi_set_ps(saved_ps)!=ESP_OK) ESP_LOGW(TAG,"Wi-Fi power save restore failed");
    return failure;
}

ota_issue_t rd_download(const rd_release_t *release,const esp_partition_t **written,bool *cancelled,
                        bool (*cancel)(void),void (*stage)(ota_state_t,unsigned))
{
    *written=NULL;
    *cancelled=false;
    if (!RD_ENABLED) return OTA_NO_CONFIG;
    if (cancel()) { *cancelled=true; return OTA_NO_ISSUE; }
    const esp_partition_t *slot=esp_ota_get_next_update_partition(NULL);
    if (!slot || slot->size!=RD_SLOT_SIZE || release->size>slot->size) return OTA_LAYOUT;
    if (release->size<APP_PREFIX) return OTA_BAD_IMAGE;

    int64_t deadline=esp_timer_get_time()+DOWNLOAD_TIMEOUT_S*INT64_C(1000000);
    ota_issue_t result=OTA_TRANSFER_LOST;
    for (unsigned attempt=0;attempt<DOWNLOAD_ATTEMPTS;++attempt) {
        if (attempt) {
            if (!receiving(cancel,deadline)) { *cancelled=cancel(); break; }
            ESP_LOGW(TAG,"Restarting download of build %" PRIu32,release->build);
            stage(OTA_DOWNLOADING,0);
        }
        bool retryable;
        result=download_attempt(release,slot,deadline,cancelled,&retryable,cancel,stage);
        if (result==OTA_NO_ISSUE) *written=slot;
        if (!retryable || *cancelled) break;
    }
    return result;
}
