#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define RD_ENABLED 1
#define RD_BASE_URL "https://updates.example.org"
#define RD_BEARER "Bearer unit-test-client"
typedef int esp_err_t;
enum { ESP_ERR_HTTP_EAGAIN=0x7007, ESP_OK, ESP_FAIL, ESP_ERR_NO_MEM=0x101, ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, MALLOC_CAP_SPIRAM=4,
       MALLOC_CAP_8BIT=8, HTTP_EVENT_ON_HEADER, HTTP_METHOD_GET, HTTP_METHOD_POST };
typedef struct {
    const char *label;
    uint32_t address,size;
    bool encrypted,readonly;
} esp_partition_t;
typedef const esp_partition_t *esp_partition_iterator_t;
esp_partition_iterator_t esp_partition_find(int type,int subtype,const char *label);
esp_partition_iterator_t esp_partition_next(esp_partition_iterator_t it);
const esp_partition_t *esp_partition_get(esp_partition_iterator_t it);
void esp_partition_iterator_release(esp_partition_iterator_t it);
esp_err_t esp_partition_read(const esp_partition_t *,size_t,void *,size_t);
esp_err_t esp_partition_write(const esp_partition_t *,size_t,const void *,size_t);
esp_err_t esp_partition_erase_range(const esp_partition_t *,size_t,size_t);
uint32_t esp_rom_crc32_le(uint32_t,const uint8_t *,uint32_t);
void *heap_caps_malloc(size_t,unsigned);
esp_err_t esp_efuse_mac_get_default(uint8_t *out);
void esp_fill_random(void *out,size_t size);
int64_t esp_timer_get_time(void);

typedef void *esp_http_client_handle_t;
typedef struct {
    int event_id;
    void *user_data;
    const char *header_key,*header_value;
} esp_http_client_event_t;
typedef struct {
    const char *url;
    esp_err_t (*crt_bundle_attach)(void *);
    esp_err_t (*event_handler)(esp_http_client_event_t *);
    void *user_data;
    bool disable_auto_redirect;
    int timeout_ms,buffer_size,buffer_size_tx,method;
} esp_http_client_config_t;
esp_err_t esp_crt_bundle_attach(void *);
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t,const char *,const char *);
esp_err_t esp_http_client_open(esp_http_client_handle_t,int);
esp_err_t esp_http_client_get_and_clear_last_tls_error(esp_http_client_handle_t,int *,int *);
int esp_http_client_write(esp_http_client_handle_t,const char *,int);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t);
int esp_http_client_get_status_code(esp_http_client_handle_t);
int esp_http_client_read(esp_http_client_handle_t,char *,int);
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t);
