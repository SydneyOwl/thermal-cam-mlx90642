#include "rd_backup.h"
#include "rd_http.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "mbedtls/gcm.h"
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define BACKUPS RD_ORIGIN "/backups"
#define CONFIG_VERSION "mlx-nvs-1"
enum { JSON_LIMIT=96*1024, ID_LEN=24, SALT=16, NONCE=12, TAG=16, FILE_LEN=48 };
typedef struct {
    // Fixed little-endian header, authenticated with the encrypted image.
    uint8_t magic[8], address[4], size[4], build[4], salt[SALT], nonce[NONCE];
    uint8_t ciphertext[];
} envelope_t;
_Static_assert(sizeof(envelope_t)==48,"Backup format v1");
typedef struct {
    char filename[FILE_LEN], id[ID_LEN+1], sha[65];
    size_t size;
} record_t;

static void hex_string(char *out,const uint8_t *data,size_t size)
{
    static const char hex[]="0123456789abcdef";
    for (size_t i=0;i<size;++i) {
        out[2*i]=hex[data[i]>>4];
        out[2*i+1]=hex[data[i]&15];
    }
    out[2*size]=0;
}

static bool digest(const void *data,size_t size,char sha[65])
{
    uint8_t hash[32];
    if (mbedtls_sha256(data,size,hash,0)!=0) return false;
    hex_string(sha,hash,sizeof hash);
    return true;
}

// RFC 5869, SHA-256, one expansion block. Keep the firmware's existing
// mbedTLS configuration, which provides HMAC but may omit MBEDTLS_HKDF_C.
static bool derive(const uint8_t salt[SALT],uint8_t key[32])
{
    const mbedtls_md_info_t *md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    const char *client=RD_BEARER;
    client+=sizeof("Bearer ")-1;
    uint8_t prk[32];
    uint8_t info[sizeof(RD_PROJECT "/" CONFIG_VERSION)+6+1]=RD_PROJECT "/" CONFIG_VERSION;
    info[sizeof info-1]=1;
    bool ok=md && esp_efuse_mac_get_default(info+sizeof info-7)==ESP_OK &&
        mbedtls_md_hmac(md,salt,SALT,(const uint8_t *)client,strlen(client),prk)==0 &&
        mbedtls_md_hmac(md,prk,sizeof prk,info,sizeof info,key)==0;
    mbedtls_platform_zeroize(prk,sizeof prk);
    return ok;
}

static bool board_filename(char filename[FILE_LEN])
{
    static const uint8_t domain[SALT]="mlx-backup-id";
    uint8_t id[32];
    bool ok=derive(domain,id);
    if (ok) {
        memcpy(filename,"mlx-",4);
        hex_string(filename+4,id,16);
        strcat(filename,".nvs");
    }
    mbedtls_platform_zeroize(id,sizeof id);
    return ok;
}

static void put32(uint8_t *p,uint32_t value)
{
    for (int i=0;i<4;++i) p[i]=(uint8_t)(value>>(8*i));
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static backup_state_t crypt_image(bool restore,nvs_image_t *image,envelope_t *file,uint32_t build)
{
    static const uint8_t magic[8]="MLXNVS1";
    if (!restore) {
        memcpy(file->magic,magic,sizeof magic);
        put32(file->address,image->address);
        put32(file->size,image->size);
        put32(file->build,build);
        esp_fill_random(file->salt,SALT);
        esp_fill_random(file->nonce,NONCE);
    } else if (memcmp(file->magic,magic,sizeof magic) || get32(file->address)!=image->address ||
               get32(file->size)!=image->size || !get32(file->build) || get32(file->build)>build) {
        return BACKUP_LAYOUT;
    }
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    uint8_t key[32], *tag=file->ciphertext+image->size;
    bool ok=derive(file->salt,key) &&
        mbedtls_gcm_setkey(&gcm,MBEDTLS_CIPHER_ID_AES,key,256)==0;
    mbedtls_platform_zeroize(key,sizeof key);
    if (ok && restore)
        ok=mbedtls_gcm_auth_decrypt(&gcm,image->size,file->nonce,NONCE,
            (const uint8_t *)file,sizeof *file,tag,TAG,file->ciphertext,image->data)==0 &&
            nvs_image_valid(image);
    else if (ok)
        ok=mbedtls_gcm_crypt_and_tag(&gcm,MBEDTLS_GCM_ENCRYPT,image->size,file->nonce,NONCE,
            (const uint8_t *)file,sizeof *file,image->data,file->ciphertext,TAG,tag)==0;
    mbedtls_gcm_free(&gcm);
    return ok ? BACKUP_IDLE : BACKUP_INVALID;
}

static const char *field(const cJSON *item,const char *name)
{
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item,name));
}

static backup_state_t metadata(const char *json,size_t bytes,record_t *record,bool receipt,int status)
{
    if (!bytes || memchr(json,0,bytes)) return BACKUP_INVALID;
    cJSON *root=cJSON_ParseWithLengthOpts(json,bytes+1,NULL,true);
    backup_state_t result=BACKUP_INVALID;
    const cJSON *items=cJSON_GetObjectItemCaseSensitive(root,"items");
    const cJSON *item=root;
    if (!receipt) {
        if (!cJSON_IsArray(items)) goto done;
        cJSON_ArrayForEach(item,items) {
            const char *name=field(item,"filename");
            if (name && !strcmp(name,record->filename)) break;
        }
        if (!item) { result=BACKUP_MISSING; goto done; }
    }
    const char *id=field(item,"id"), *hash=field(item,"sha256"), *version=field(item,"configVersion");
    const char *name=field(item,"filename");
    if (!id || strlen(id)!=ID_LEN ||
        strspn(id,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")!=ID_LEN ||
        !hash || strlen(hash)!=64 || strspn(hash,"0123456789abcdef")!=64 ||
        !name || strcmp(name,record->filename)) goto done;
    if (!version || strcmp(version,CONFIG_VERSION) ||
        cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item,"size"))!=(double)record->size) {
        result=BACKUP_LAYOUT;
        goto done;
    }
    if (receipt) {
        const cJSON *duplicate=cJSON_GetObjectItemCaseSensitive(root,"duplicate");
        if (strcmp(hash,record->sha) || !cJSON_IsBool(duplicate) ||
            (status==200)!=!!cJSON_IsTrue(duplicate)) goto done;
        result=status==201 ? BACKUP_SAVED : BACKUP_DUPLICATE;
    } else {
        strcpy(record->id,id);
        strcpy(record->sha,hash);
        result=BACKUP_IDLE;
    }
done:
    cJSON_Delete(root);
    return result;
}

typedef struct {
    const record_t *expected;
    bool id, sha, invalid;
} headers_t;

static esp_err_t response_header(esp_http_client_event_t *event)
{
    headers_t *h=event->user_data;
    if (event->event_id!=HTTP_EVENT_ON_HEADER || !h || !h->expected) return ESP_OK;
    if (!event->header_key || !event->header_value) { h->invalid=true; return ESP_OK; }
    if (!strcasecmp(event->header_key,"X-Backup-ID")) {
        if (h->id || strcmp(h->expected->id,event->header_value)) h->invalid=true;
        h->id=true;
    } else if (!strcasecmp(event->header_key,"X-SHA256")) {
        if (h->sha || strcmp(h->expected->sha,event->header_value)) h->invalid=true;
        h->sha=true;
    }
    return ESP_OK;
}

static backup_state_t response_error(int status)
{
    switch (status) {
        case 401: return BACKUP_DENIED;
        case 403: return BACKUP_DISABLED;
        case 404: return BACKUP_MISSING;
        case 409: return BACKUP_LIMIT;
        case 413: return BACKUP_LAYOUT;
        case 400: case 415: return BACKUP_INVALID;
        default: return BACKUP_SERVICE;
    }
}

typedef enum { UPLOAD, REUPLOAD, LIST, DOWNLOAD } operation_t;

static backup_state_t transfer(operation_t op,record_t *record,const char *version,envelope_t *file,
                               backup_report_t stage)
{
    bool upload=op==UPLOAD || op==REUPLOAD;
    backup_state_t phase=op==LIST ? BACKUP_LISTING : op==DOWNLOAD ? BACKUP_DOWNLOADING :
                         op==REUPLOAD ? BACKUP_REUPLOADING : BACKUP_UPLOADING;
    stage(phase,0);
    char url[sizeof(BACKUPS)+ID_LEN+12]=BACKUPS;
    if (op==DOWNLOAD) snprintf(url,sizeof url,BACKUPS "/%s/download",record->id);
    headers_t headers={.expected=op==DOWNLOAD ? record : NULL};
    esp_http_client_config_t cfg={
        .url=url,.buffer_size_tx=1024,
        .method=upload ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .event_handler=response_header,.user_data=&headers
    };
    esp_http_client_handle_t http=rd_client(&cfg);
    if (!http) return BACKUP_SERVICE;
    backup_state_t result=BACKUP_TRANSFER;
    char *json=NULL;
    int64_t deadline=esp_timer_get_time()+INT64_C(30000000);
    if (upload &&
        (esp_http_client_set_header(http,"Content-Type","application/octet-stream")!=ESP_OK ||
         esp_http_client_set_header(http,"X-Software-Version",version)!=ESP_OK ||
         esp_http_client_set_header(http,"X-Config-Version",CONFIG_VERSION)!=ESP_OK ||
         esp_http_client_set_header(http,"X-Backup-Filename",record->filename)!=ESP_OK ||
         esp_http_client_set_header(http,"X-SHA256",record->sha)!=ESP_OK)) goto done;
    https_result_t opened=network_open(http,upload ? (int)record->size : 0,upload ? "backup" : "restore");
    if (opened!=HTTPS_OK) {
        if (opened==HTTPS_NO_MEMORY) result=BACKUP_NO_MEMORY;
        else if (opened==HTTPS_TIMEOUT) result=BACKUP_TIMEOUT;
        else if (opened==HTTPS_CERTIFICATE) result=BACKUP_CERTIFICATE;
        goto done;
    }
    if (upload) {
        size_t written=0;
        while (written<record->size) {
            if (esp_timer_get_time()>=deadline) goto done;
            size_t remaining=record->size-written;
            int n=esp_http_client_write(http,(const char *)file+written,remaining>2048 ? 2048 : remaining);
            if (n<=0) goto done;
            written+=n;
            stage(phase,100*written/record->size);
        }
        stage(BACKUP_RECEIPT,100);
    }
    int64_t length=esp_http_client_fetch_headers(http);
    int status=esp_http_client_get_status_code(http);
    if (length==-ESP_ERR_HTTP_EAGAIN) result=BACKUP_TIMEOUT;
    if (length<0) goto done;
    if (status!=200 && !(upload && status==201)) {
        result=response_error(status);
        goto done;
    }
    size_t limit=op==DOWNLOAD ? record->size : JSON_LIMIT;
    if (length>(int64_t)limit || (op==DOWNLOAD &&
        (length!=(int64_t)limit || headers.invalid || !headers.id || !headers.sha))) {
        result=BACKUP_INVALID;
        goto done;
    }
    if (op!=DOWNLOAD) {
        size_t capacity=length>0 ? (size_t)length : limit;
        json=heap_caps_malloc(capacity+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!json) { result=BACKUP_NO_MEMORY; goto done; }
        limit=capacity;
    }
    char *body=json ? json : (char *)file;
    size_t received=0;
    while (received<limit) {
        if (esp_timer_get_time()>=deadline) goto done;
        size_t remaining=limit-received;
        int n=esp_http_client_read(http,body+received,remaining>2048 ? 2048 : remaining);
        if (n==-ESP_ERR_HTTP_EAGAIN) result=BACKUP_TIMEOUT;
        if (n<0) goto done;
        if (!n) break;
        received+=n;
        if (op==DOWNLOAD) stage(phase,100*received/record->size);
    }
    if (!esp_http_client_is_complete_data_received(http) ||
        (length>0 && received!=(size_t)length)) goto done;
    if (op==DOWNLOAD) {
        stage(BACKUP_CHECKING,0);
        char sha[65];
        result=digest(file,record->size,sha) && !strcmp(sha,record->sha) ?
            BACKUP_IDLE : BACKUP_INVALID;
    } else {
        json[received]=0;
        result=metadata(json,received,record,upload,status);
    }
done:
    if (result==BACKUP_TRANSFER && esp_timer_get_time()>=deadline) result=BACKUP_TIMEOUT;
    free(json);
    esp_http_client_cleanup(http);
    network_memory(upload ? "backup" : "restore","closed");
    return result;
}

backup_state_t rd_backup(bool restore,const char *version,uint32_t build,
                         backup_report_t stage,nvs_image_t **output)
{
    *output=NULL;
    if (!RD_ENABLED) return BACKUP_NO_CONFIG;
    if (!rd_time_ready()) return BACKUP_CLOCK;
    record_t record={0};
    if (!board_filename(record.filename)) return BACKUP_INVALID;
    nvs_image_t *image=nvs_image_alloc();
    if (!image) return BACKUP_NO_MEMORY;
    record.size=sizeof(envelope_t)+image->size+TAG;
    envelope_t *file=heap_caps_malloc(record.size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    backup_state_t result=BACKUP_NO_MEMORY;
    if (file && restore) {
        result=transfer(LIST,&record,version,file,stage);
        if (result==BACKUP_IDLE) result=transfer(DOWNLOAD,&record,version,file,stage);
        if (result==BACKUP_IDLE) {
            result=crypt_image(true,image,file,build);
            if (result==BACKUP_IDLE) {
                *output=image;
                image=NULL;
                result=BACKUP_WRITING;
            }
        }
    } else if (file) {
        stage(BACKUP_SAVING,0);
        if (!nvs_image_read(image)) result=BACKUP_READ_ERROR;
        else {
            result=crypt_image(false,image,file,build);
            if (result==BACKUP_IDLE) {
                if (!digest(file,record.size,record.sha)) result=BACKUP_INVALID;
                else {
                    result=transfer(UPLOAD,&record,version,file,stage);
                    // A lost receipt can be retried with the exact same ciphertext.
                    if (result==BACKUP_TRANSFER || result==BACKUP_TIMEOUT)
                        result=transfer(REUPLOAD,&record,version,file,stage);
                }
            }
        }
    }
    nvs_image_free(image);
    free(file);
    return result;
}
