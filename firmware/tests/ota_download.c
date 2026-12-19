#undef NDEBUG
#include "rd_ota.h"
#include "ota_download_stubs.h"
#include "esp_tls_errors.h"
#include "esp_app_format.h"
#include "mbedtls/sha256.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { IMAGE_SIZE=3*4096+321 };
const uint8_t rd_public_key[32]={0};
static const esp_partition_t slot={RD_SLOT_SIZE};
static uint8_t artifact[IMAGE_SIZE+1];
static rd_release_t offer;
static struct {
    bool psram, connected, complete, open_slot, write_failure, image_failure;
    bool checking, scratch_failure;
    int tls_error;
    int64_t now, network_read_us, content_length, cancel_at_us;
    size_t limit, first_limit, active_limit, received, flashed, slice, cancel_after, timeout_after;
    int first_status, read_timeout_ms;
    unsigned stalls_remaining;
    unsigned http_requests, cleanups, begin_calls, verify_calls, abort_calls, writing_updates;
    ota_state_t stage;
    void *scratch;
} mock;

void *heap_caps_malloc(size_t size,uint32_t caps)
{
    if (caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)) {
        assert(mock.connected && size==(mock.checking ? RD_ENVELOPE_MAX+1 : offer.size));
        return mock.psram ? malloc(size) : NULL;
    }
    assert(caps==(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT) && size==4096);
    assert(mock.psram ? !mock.connected && mock.stage==OTA_VERIFYING : mock.connected);
    if (mock.scratch_failure) return NULL;
    mock.scratch=malloc(size);
    return mock.scratch;
}

int64_t esp_timer_get_time(void) { return mock.now; }
static wifi_ps_type_t initial_ps, current_ps;
static bool ps_unavailable;
esp_err_t esp_wifi_get_ps(wifi_ps_type_t *mode)
{
    if (ps_unavailable) return ESP_FAIL;
    *mode=current_ps;
    return ESP_OK;
}
esp_err_t esp_wifi_set_ps(wifi_ps_type_t mode)
{
    assert(!ps_unavailable && mode!=current_ps);
    current_ps=mode;
    return ESP_OK;
}
esp_err_t esp_crt_bundle_attach(void *config) { (void)config; return ESP_OK; }
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config) { (void)config; return ESP_FAIL; }
esp_err_t esp_netif_sntp_sync_wait(unsigned ticks) { (void)ticks; return ESP_FAIL; }
void esp_netif_sntp_deinit(void) {}
void test_ota_log(const char *tag,const char *format,...) { (void)tag; (void)format; }
bool rd_manifest(const char *data,size_t size,const uint8_t key[32],rd_release_t *release)
{
    (void)data; (void)size; (void)key; (void)release;
    assert(false);
    return false;
}

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config)
{
    assert(config->timeout_ms==4500 && config->disable_auto_redirect && config->crt_bundle_attach);
    assert(strstr(config->url,mock.checking ? "/latest" : "/releases/5002/artifact"));
    assert(config->buffer_size==2048 && current_ps==((mock.checking || ps_unavailable) ? initial_ps : WIFI_PS_NONE));
    ++mock.http_requests;
    return &mock;
}

esp_err_t esp_http_client_set_header(esp_http_client_handle_t http,const char *name,const char *value)
{
    assert(http==&mock && !strcmp(name,"Authorization") && !strcmp(value,RD_BEARER));
    return ESP_OK;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t http,int write_length)
{
    assert(http==&mock && !mock.connected && write_length==0);
    if (mock.tls_error) return ESP_FAIL;
    mock.received=0;
    mock.active_limit=mock.http_requests==1 && mock.first_limit<mock.limit ? mock.first_limit : mock.limit;
    mock.connected=true;
    return ESP_OK;
}

esp_err_t esp_http_client_get_and_clear_last_tls_error(esp_http_client_handle_t http,int *code,int *flags)
{
    assert(http==&mock && !mock.connected && flags && mock.tls_error);
    *code=mock.tls_error;
    *flags=0;
    return mock.tls_error==ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT ? mock.tls_error : ESP_FAIL;
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t http)
{
    assert(http==&mock && mock.connected);
    return mock.content_length;
}

int esp_http_client_get_status_code(esp_http_client_handle_t http)
{
    assert(http==&mock && mock.connected);
    return mock.http_requests==1 ? mock.first_status : 200;
}

esp_err_t esp_http_client_set_timeout_ms(esp_http_client_handle_t http,int timeout_ms)
{
    assert(http==&mock && mock.connected && timeout_ms==1000);
    mock.read_timeout_ms=timeout_ms;
    return ESP_OK;
}

int esp_http_client_read(esp_http_client_handle_t http,char *data,int size)
{
    assert(http==&mock && mock.connected && size>0 && mock.read_timeout_ms);
    mock.now+=mock.network_read_us;
    if (mock.received>=mock.timeout_after && mock.stalls_remaining) {
        --mock.stalls_remaining;
        mock.now+=mock.read_timeout_ms*INT64_C(1000);
        return -ESP_ERR_HTTP_EAGAIN;
    }
    size_t count=mock.active_limit-mock.received;
    if (count>(size_t)size) count=(size_t)size;
    if (count>mock.slice) count=mock.slice;
    memcpy(data,artifact+mock.received,count);
    mock.received+=count;
    return (int)count;
}

bool esp_http_client_is_complete_data_received(esp_http_client_handle_t http)
{
    assert(http==&mock && mock.connected);
    return mock.complete && mock.received==mock.limit;
}

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t http)
{
    assert(http==&mock && (mock.connected || mock.tls_error));
    ++mock.cleanups;
    mock.connected=false;
    return ESP_OK;
}

const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *partition)
{
    assert(partition==NULL);
    return &slot;
}

esp_err_t esp_ota_begin(const esp_partition_t *partition,size_t size,esp_ota_handle_t *handle)
{
    assert(partition==&slot && !mock.open_slot);
    if (mock.psram) {
        assert(mock.stage==OTA_WRITING && size==IMAGE_SIZE);
        assert(mock.received==IMAGE_SIZE && !mock.connected);
    } else {
        assert(mock.stage==OTA_DOWNLOADING && size==OTA_WITH_SEQUENTIAL_WRITES);
        assert(mock.received<IMAGE_SIZE && mock.connected);
    }
    mock.open_slot=true;
    mock.flashed=0;
    ++mock.begin_calls;
    *handle=1;
    return ESP_OK;
}

esp_err_t esp_ota_write(esp_ota_handle_t handle,const void *data,size_t size)
{
    assert(mock.open_slot && handle==1 && data==mock.scratch);
    assert(size>0 && mock.flashed+size<=IMAGE_SIZE);
    assert(!memcmp(data,artifact+mock.flashed,size));
    if (mock.write_failure) return ESP_FAIL;
    mock.flashed+=size;
    return ESP_OK;
}

esp_err_t esp_ota_end(esp_ota_handle_t handle)
{
    assert(mock.open_slot && handle==1 && mock.flashed==IMAGE_SIZE && !mock.connected);
    mock.open_slot=false;
    ++mock.verify_calls;
    return mock.image_failure ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_ota_abort(esp_ota_handle_t handle)
{
    assert(mock.open_slot && handle==1);
    mock.open_slot=false;
    ++mock.abort_calls;
    return ESP_OK;
}

static void prepare(bool psram)
{
    ps_unavailable=false;
    initial_ps=current_ps=WIFI_PS_MAX_MODEM;
    memset(&mock,0,sizeof mock);
    mock.psram=psram;
    mock.complete=true;
    mock.limit=mock.content_length=IMAGE_SIZE;
    mock.first_limit=SIZE_MAX;
    mock.first_status=200;
    mock.slice=997;
    mock.cancel_after=mock.timeout_after=SIZE_MAX;
    mock.cancel_at_us=INT64_MAX;
    mock.stalls_remaining=UINT_MAX;
    mock.stage=OTA_DOWNLOADING;
    offer=(rd_release_t){.build=5002,.size=IMAGE_SIZE,.version="0.5.2"};
    const esp_image_header_t header={.magic=ESP_IMAGE_HEADER_MAGIC,.segment_count=1,
        .spi_size=ESP_IMAGE_FLASH_SIZE_16MB,.chip_id=ESP_CHIP_ID_ESP32S3,.hash_appended=1};
    const esp_app_desc_t app={.magic_word=ESP_APP_DESC_MAGIC_WORD,.version="0.5.2",.project_name=RD_APP};
    memset(artifact,0x39,sizeof artifact);
    memcpy(artifact,&header,sizeof header);
    memcpy(artifact+sizeof header+sizeof(esp_image_segment_header_t),&app,sizeof app);
    assert(mbedtls_sha256(artifact,offer.size,offer.sha256,0)==0);
}

static bool cancel(void) { return mock.received>=mock.cancel_after || mock.now>=mock.cancel_at_us; }

static void set_stage(ota_state_t stage,unsigned progress)
{
    assert(progress<=100);
    if (stage==OTA_VERIFYING) {
        assert(current_ps==initial_ps);
        assert(mock.stage==OTA_DOWNLOADING && mock.received==IMAGE_SIZE && !mock.connected);
        assert(mock.psram ? mock.begin_calls==0 : mock.flashed==IMAGE_SIZE);
    }
    if (stage==OTA_WRITING) {
        assert(mock.psram && (mock.stage==OTA_VERIFYING || mock.stage==OTA_WRITING));
        ++mock.writing_updates;
    }
    mock.stage=stage;
}

static void download(ota_issue_t expected,bool expect_cancelled,unsigned attempts)
{
    const esp_partition_t *written=&slot;
    bool cancelled=!expect_cancelled;
    assert(rd_download(&offer,&written,&cancelled,cancel,set_stage)==expected);
    assert(current_ps==initial_ps);
    assert(written==(expected==OTA_NO_ISSUE && !expect_cancelled ? &slot : NULL));
    assert(cancelled==expect_cancelled && !mock.connected && !mock.open_slot && mock.http_requests==attempts);
    assert(mock.cleanups==attempts);
}

int main(void)
{
    prepare(true);
    mock.checking=true;
    mock.tls_error=0x7f00;
    assert(rd_check(&offer)==OTA_NO_MEMORY && mock.cleanups==1);
    prepare(false);
    mock.checking=true;
    assert(rd_check(&offer)==OTA_NO_MEMORY && mock.cleanups==1);

    prepare(true);
    mock.tls_error=0x7f00;
    download(OTA_NO_MEMORY,false,1);
    assert(!mock.begin_calls && mock.received==0);
    prepare(true);
    mock.tls_error=ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT;
    download(OTA_TIMEOUT,false,2);
    assert(!mock.begin_calls);
    prepare(true);
    mock.tls_error=0x2700;
    download(OTA_CERTIFICATE,false,1);
    assert(!mock.begin_calls);
    prepare(true);
    mock.checking=true;
    mock.tls_error=ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT;
    assert(rd_check(&offer)==OTA_TIMEOUT && mock.cleanups==1);
    prepare(true);
    mock.checking=true;
    mock.tls_error=0x2700;
    assert(rd_check(&offer)==OTA_CERTIFICATE && mock.cleanups==1);
    prepare(true);
    mock.tls_error=0x3000;
    download(OTA_TRANSFER_LOST,false,2);
    assert(!mock.begin_calls);
    prepare(true);
    mock.scratch_failure=true;
    download(OTA_NO_MEMORY,false,1);
    assert(mock.received==IMAGE_SIZE && !mock.begin_calls);
    prepare(false);
    mock.scratch_failure=true;
    download(OTA_NO_MEMORY,false,1);
    assert(!mock.received && !mock.begin_calls);

    prepare(true);
    initial_ps=current_ps=WIFI_PS_NONE;
    download(OTA_NO_ISSUE,false,1);
    prepare(true);
    ps_unavailable=true;
    download(OTA_NO_ISSUE,false,1);
    prepare(true);
    download(OTA_NO_ISSUE,false,1);
    assert(mock.begin_calls==1 && mock.verify_calls==1 && mock.writing_updates>1 && !mock.abort_calls);
    prepare(true);
    mock.content_length=0;
    download(OTA_NO_ISSUE,false,1);
    assert(mock.begin_calls==1 && mock.verify_calls==1);

    prepare(true);
    mock.timeout_after=2048;
    mock.stalls_remaining=2;
    download(OTA_NO_ISSUE,false,1);
    assert(mock.now==2000000 && mock.begin_calls==1 && mock.verify_calls==1);

    prepare(true);
    mock.first_limit=5000;
    download(OTA_NO_ISSUE,false,2);
    assert(mock.begin_calls==1 && mock.verify_calls==1 && !mock.abort_calls);

    prepare(false);
    mock.first_limit=5000;
    download(OTA_NO_ISSUE,false,2);
    assert(mock.begin_calls==2 && mock.abort_calls==1 && mock.verify_calls==1);

    prepare(true);
    mock.first_status=503;
    download(OTA_NO_ISSUE,false,2);
    assert(mock.verify_calls==1);

    prepare(true);
    mock.first_status=403;
    download(OTA_SERVICE_DENIED,false,1);
    assert(!mock.begin_calls);

    prepare(true);
    offer.sha256[31]^=1;
    download(OTA_BAD_IMAGE,false,1);
    assert(!mock.begin_calls && !mock.scratch);
    prepare(true);
    strcpy(offer.version,"0.5.3");
    download(OTA_BAD_IMAGE,false,1);
    assert(!mock.begin_calls);

    prepare(true);
    mock.cancel_after=1024;
    download(OTA_TRANSFER_LOST,true,1);
    assert(!mock.begin_calls);
    prepare(true);
    mock.cancel_after=IMAGE_SIZE;
    download(OTA_TRANSFER_LOST,true,1);
    assert(!mock.begin_calls);
    prepare(true);
    mock.timeout_after=2048;
    mock.cancel_at_us=2000000;
    download(OTA_TRANSFER_LOST,true,1);
    assert(mock.now==2000000 && !mock.begin_calls);
    prepare(true);
    mock.timeout_after=2048;
    download(OTA_TIMEOUT,false,2);
    assert(mock.now==30000000 && !mock.begin_calls);
    prepare(true);
    mock.slice=31;
    mock.network_read_us=1000000;
    download(OTA_TIMEOUT,false,1);
    assert(mock.now==300000000 && mock.received<IMAGE_SIZE && !mock.begin_calls);
    prepare(true);
    mock.slice=31;
    mock.first_limit=6200;
    mock.network_read_us=1000000;
    download(OTA_TIMEOUT,false,2);
    assert(mock.now==300000000 && mock.received<IMAGE_SIZE && !mock.begin_calls);

    prepare(true);
    mock.limit=IMAGE_SIZE-1;
    download(OTA_TRANSFER_LOST,false,2);
    assert(!mock.begin_calls);
    prepare(true);
    mock.content_length=0;
    mock.limit=sizeof artifact;
    download(OTA_TRANSFER_LOST,false,1);
    assert(!mock.begin_calls);
    prepare(true);
    mock.complete=false;
    download(OTA_TRANSFER_LOST,false,2);
    assert(!mock.begin_calls);

    prepare(false);
    download(OTA_NO_ISSUE,false,1);
    assert(mock.begin_calls==1 && mock.verify_calls==1 && !mock.writing_updates);
    prepare(false);
    mock.cancel_after=8192;
    download(OTA_TRANSFER_LOST,true,1);
    assert(mock.begin_calls==1 && mock.abort_calls==1 && !mock.verify_calls);
    prepare(false);
    offer.sha256[0]^=1;
    download(OTA_BAD_IMAGE,false,1);
    assert(mock.begin_calls==1 && mock.abort_calls==1 && !mock.verify_calls);

    prepare(true);
    mock.write_failure=true;
    download(OTA_WRITE_FAILED,false,1);
    assert(mock.begin_calls==1 && mock.abort_calls==1 && !mock.verify_calls);
    prepare(true);
    mock.image_failure=true;
    download(OTA_BAD_IMAGE,false,1);
    assert(mock.begin_calls==1 && mock.verify_calls==1 && !mock.abort_calls);

    puts("OTA download tests passed");
    return 0;
}
