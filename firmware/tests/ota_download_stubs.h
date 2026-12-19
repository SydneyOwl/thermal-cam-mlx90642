#pragma once
#include "esp_app_desc.h"

typedef enum { WIFI_PS_NONE, WIFI_PS_MIN_MODEM, WIFI_PS_MAX_MODEM } wifi_ps_type_t;
esp_err_t esp_wifi_get_ps(wifi_ps_type_t *mode);
esp_err_t esp_wifi_set_ps(wifi_ps_type_t mode);

#define RD_ENABLED 1
#define RD_BASE_URL "https://updates.example.org"
#define RD_BEARER "Bearer offline-test"
extern const uint8_t rd_public_key[32];

enum { MALLOC_CAP_SPIRAM=1, MALLOC_CAP_INTERNAL=2, MALLOC_CAP_8BIT=4 };
void *heap_caps_malloc(size_t size,uint32_t caps);
int64_t esp_timer_get_time(void);

typedef struct { size_t size; } esp_partition_t;
typedef uint32_t esp_ota_handle_t;
#define OTA_WITH_SEQUENTIAL_WRITES 0xfffffffeu
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *partition);
esp_err_t esp_ota_begin(const esp_partition_t *partition,size_t size,esp_ota_handle_t *handle);
esp_err_t esp_ota_write(esp_ota_handle_t handle,const void *data,size_t size);
esp_err_t esp_ota_end(esp_ota_handle_t handle);
esp_err_t esp_ota_abort(esp_ota_handle_t handle);

typedef void *esp_http_client_handle_t;
typedef struct {
    const char *url;
    esp_err_t (*crt_bundle_attach)(void *);
    bool disable_auto_redirect;
    int timeout_ms, buffer_size;
} esp_http_client_config_t;
enum { ESP_ERR_HTTP_EAGAIN=0x7007 };
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config);
esp_err_t esp_http_client_open(esp_http_client_handle_t http,int write_length);
esp_err_t esp_http_client_get_and_clear_last_tls_error(esp_http_client_handle_t http,int *code,int *flags);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t http,const char *name,const char *value);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t http);
int esp_http_client_get_status_code(esp_http_client_handle_t http);
esp_err_t esp_http_client_set_timeout_ms(esp_http_client_handle_t http,int timeout_ms);
int esp_http_client_read(esp_http_client_handle_t http,char *data,int size);
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t http);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t http);
esp_err_t esp_crt_bundle_attach(void *config);

typedef struct { const char *host; } esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(server) { .host=server }
#define pdMS_TO_TICKS(ms) (ms)
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config);
esp_err_t esp_netif_sntp_sync_wait(unsigned ticks);
void esp_netif_sntp_deinit(void);

void test_ota_log(const char *tag,const char *format,...);
#define ESP_LOGI test_ota_log
#define ESP_LOGW test_ota_log
