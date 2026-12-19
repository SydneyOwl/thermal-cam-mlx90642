#include "backup_stubs.h"
#include "rd_backup.h"
#include "rd_http.h"
#include "mbedtls/sha256.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SIZE=20480, PACKAGE=SIZE+64 };
static uint8_t flash[SIZE], original[SIZE], server[PACKAGE], upload[PACKAGE];
static const esp_partition_t part={.label="nvs",.address=0x9000,.size=SIZE};
static unsigned erases, reads, uploads, downloads, stages;
static bool fail_write, fail_erase, bad_read, no_memory, no_clock;
static int tls_error;
static uint8_t board=6;
static const char *const id="abcde_fghijklmnopqr-0123";

esp_partition_iterator_t esp_partition_find(int type,int subtype,const char *name)
{
    assert(type==ESP_PARTITION_TYPE_DATA && subtype==ESP_PARTITION_SUBTYPE_DATA_NVS && !name);
    return &part;
}
esp_partition_iterator_t esp_partition_next(esp_partition_iterator_t it) { assert(it==&part); return NULL; }
const esp_partition_t *esp_partition_get(esp_partition_iterator_t it) { return it; }
void esp_partition_iterator_release(esp_partition_iterator_t it) { (void)it; }
esp_err_t esp_partition_read(const esp_partition_t *p,size_t off,void *out,size_t size)
{
    assert(p==&part && off+size<=SIZE);
    memcpy(out,flash+off,size);
    if (bad_read && size<SIZE) ((uint8_t *)out)[0]^=1;
    ++reads;
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p,size_t off,const void *data,size_t size)
{
    assert(p==&part && off+size<=SIZE);
    if (fail_write && off==512) return ESP_FAIL;
    memcpy(flash+off,data,size);
    return ESP_OK;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *p,size_t off,size_t size)
{
    assert(p==&part && !off && size==SIZE);
    ++erases;
    if (fail_erase) return ESP_FAIL;
    memset(flash,0xff,SIZE);
    return ESP_OK;
}
uint32_t esp_rom_crc32_le(uint32_t crc,const uint8_t *data,uint32_t size)
{
    crc=~crc;
    while (size--) {
        crc^=*data++;
        for (unsigned i=0;i<8;++i) crc=(crc>>1)^((crc&1) ? 0xedb88320 : 0);
    }
    return ~crc;
}
void *heap_caps_malloc(size_t n,unsigned caps)
{
    assert(caps==(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    return no_memory ? NULL : malloc(n);
}
esp_err_t esp_efuse_mac_get_default(uint8_t *out)
{
    memcpy(out,(uint8_t[]){1,2,3,4,5,board},6);
    return ESP_OK;
}
void esp_fill_random(void *out,size_t size)
{
    static uint8_t byte;
    while (size--) ((uint8_t *)out)[size]=++byte;
}
bool rd_time_ready(void) { return !no_clock; }
int64_t esp_timer_get_time(void) { static int64_t ticks; return ++ticks; }
esp_err_t esp_crt_bundle_attach(void *config) { (void)config; return ESP_OK; }

static void store32(uint8_t *out,uint32_t value) { memcpy(out,&value,4); }
static void page(uint8_t *p,int index)
{
    store32(p,index==3 ? 0xfffffffe : 0xfffffffc);
    store32(p+4,index);
    p[8]=0xfe;
    store32(p+28,esp_rom_crc32_le(UINT32_MAX,p+4,24));
}
static void finish_entry(uint8_t *e)
{
    store32(e+4,esp_rom_crc32_le(esp_rom_crc32_le(UINT32_MAX,e,4),e+8,24));
}
static void entry(uint8_t *p,unsigned slot,unsigned ns,const char *key,unsigned value,const char *blob)
{
    uint8_t *e=p+64+32*slot;
    e[0]=ns;
    e[1]=blob ? 0x41 : 1;
    e[2]=blob ? 2 : 1;
    memcpy(e+8,key,strlen(key)+1);
    e[24]=value;
    if (blob) {
        size_t len=strlen(blob)+1;
        assert(len<=32);
        memcpy(e+32,blob,len);
        e[24]=(uint8_t)len;
        e[25]=0;
        store32(e+28,esp_rom_crc32_le(UINT32_MAX,e+32,len));
    }
    finish_entry(e);
    for (unsigned i=slot;i<slot+e[2];++i) p[32+i/4]&=~(1u<<(2*(i%4)));
}
static void fixture(void)
{
    memset(flash,0xff,SIZE);
    for (int i=0;i<4;++i) page(flash+4096*i,i);
    entry(flash,0,0,"thermal",1,NULL);
    entry(flash,1,0,"network",2,NULL);
    entry(flash,2,0,"unknown",3,NULL);
    entry(flash,3,1,"touch1",0,"test calibration");
    entry(flash,5,1,"rate01234567",4,NULL);
    entry(flash,6,2,"debugaddr2",0,"test address");
    // Current IDF stores a blob as data chunk(s) plus a versioned index.
    for (unsigned i=0;i<2;++i) {
        const char *key=i ? "ota1" : "wifi1";
        unsigned slot=i ? 14 : 8, length=i ? 12 : 101, parts=(length+31)/32;
        for (unsigned j=0;j<=parts+1;++j) entry(flash,slot+j,2,key,0,NULL);
        uint8_t *e=flash+64+slot*32;
        e[1]=0x42;
        e[2]=1+parts;
        e[3]=0x80;
        e[24]=length;
        e[25]=0;
        memset(e+32,0,parts*32);
        if (!i) {
            e[32]=e[34]=1;
            strcpy((char *)e+35,"test SSID");
            strcpy((char *)e+68,"test passphrase");
        }
        store32(e+28,esp_rom_crc32_le(UINT32_MAX,e+32,length));
        finish_entry(e);
        e+=32*(parts+1);
        e[1]=0x48;
        store32(e+24,length);
        e[28]=1;
        e[29]=0x80;
        finish_entry(e);
    }
    for (unsigned i=17;i<4*126-1;++i) {
        char key[16];
        snprintf(key,sizeof key,"future%u",i);
        entry(flash+(i/126)*4096,i%126,3,key,i&255,NULL);
    }
    // A deleted record must round-trip without becoming live.
    flash[32+20/4]&=~3;
}

static enum { NORMAL, DUPLICATE, BAD_RECEIPT, LOST_RECEIPT, EMPTY, BAD_ID, BAD_HEADER,
              WRONG_LAYOUT, CUT, FAKE_HASH, DISABLED, DENIED, LIMIT, REDIRECT } scenario;
static struct {
    esp_http_client_config_t cfg;
    const uint8_t *body;
    size_t size,offset,sent;
    int status;
    char json[1536],name[48],sha[65];
    bool auth,content,version,schema,post,download;
} req;
static char name[48],hash[65];

static void sha256(const uint8_t *buffer,char sha[65])
{
    uint8_t digest[32];
    assert(!mbedtls_sha256(buffer,PACKAGE,digest,0));
    for (unsigned i=0;i<32;++i) sprintf(sha+2*i,"%02x",digest[i]);
}

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *cfg)
{
    memset(&req,0,sizeof req);
    req.cfg=*cfg;
    assert(cfg->disable_auto_redirect && cfg->crt_bundle_attach==esp_crt_bundle_attach);
    assert(cfg->buffer_size==2048 && cfg->buffer_size_tx==1024);
    req.post=cfg->method==HTTP_METHOD_POST;
    req.download=strcmp(cfg->url,RD_ORIGIN "/backups")!=0;
    if (req.download) {
        assert(!req.post && !strcmp(cfg->url,RD_ORIGIN "/backups/abcde_fghijklmnopqr-0123/download"));
        ++downloads;
    }
    return &req;
}
esp_err_t esp_http_client_set_header(esp_http_client_handle_t h,const char *key,const char *value)
{
    assert(h==&req);
    if (!strcmp(key,"Authorization")) req.auth=!strcmp(value,RD_BEARER);
    else if (!strcmp(key,"X-Backup-Filename")) strcpy(req.name,value);
    else if (!strcmp(key,"X-SHA256")) strcpy(req.sha,value);
    else if (!strcmp(key,"Content-Type")) req.content=!strcmp(value,"application/octet-stream");
    else if (!strcmp(key,"X-Software-Version")) req.version=!strcmp(value,"0.19.0");
    else if (!strcmp(key,"X-Config-Version")) req.schema=!strcmp(value,"mlx-nvs-1");
    else assert(0);
    return ESP_OK;
}
esp_err_t esp_http_client_open(esp_http_client_handle_t h,int size)
{
    assert(h==&req && req.auth);
    if (req.post) assert(size==PACKAGE && req.content && req.version && req.schema);
    else assert(!size);
    return tls_error ? ESP_FAIL : ESP_OK;
}
esp_err_t esp_http_client_get_and_clear_last_tls_error(esp_http_client_handle_t h,int *code,int *flags)
{
    assert(h==&req && tls_error && flags);
    *code=tls_error;
    *flags=0;
    return tls_error==ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT ? tls_error : ESP_FAIL;
}
int esp_http_client_write(esp_http_client_handle_t h,const char *p,int n)
{
    assert(h==&req && req.post && req.sent+n<=PACKAGE);
    if (n>337) n=337;
    memcpy(upload+req.sent,p,n);
    req.sent+=n;
    return n;
}
static void header(const char *key,const char *value)
{
    esp_http_client_event_t e={HTTP_EVENT_ON_HEADER,req.cfg.user_data,key,value};
    assert(req.cfg.event_handler(&e)==ESP_OK);
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t h)
{
    assert(h==&req);
    req.status=scenario==DISABLED ? 403 : scenario==DENIED ? 401 : scenario==LIMIT ? 409 :
        scenario==REDIRECT ? 302 : 200;
    if (req.status!=200) return 0;
    if (req.post) {
        ++uploads;
        assert(req.sent==PACKAGE && strlen(req.name)==40);
        if (scenario==LOST_RECEIPT && uploads==2) assert(!memcmp(server,upload,PACKAGE));
        memcpy(server,upload,PACKAGE);
        strcpy(name,req.name);
        sha256(server,hash);
        assert(!strcmp(hash,req.sha));
        if (scenario==LOST_RECEIPT && uploads==1) return -1;
        if (scenario!=DUPLICATE && scenario!=LOST_RECEIPT) req.status=201;
    }
    if (req.download) {
        header("X-Backup-Id",scenario==BAD_HEADER ? "other" : id);
        header("x-sha256",hash);
        req.body=server;
        req.size=PACKAGE;
        return PACKAGE;
    }
    char meta[640];
    snprintf(meta,sizeof meta,
        "{\"id\":\"%s\",\"filename\":\"%s\",\"size\":%d,\"sha256\":\"%s\","
        "\"configVersion\":\"%s\",\"duplicate\":%s}",
        scenario==BAD_ID ? "../other" : id,name,PACKAGE,
        scenario==BAD_RECEIPT || scenario==FAKE_HASH ? "bad" : hash,
        scenario==WRONG_LAYOUT ? "v2" : "mlx-nvs-1",req.status==200 ? "true" : "false");
    if (req.post) strcpy(req.json,meta);
    else if (scenario==EMPTY) strcpy(req.json,"{\"items\":[]}");
    else snprintf(req.json,sizeof req.json,"{\"items\":[{\"filename\":\"other.nvs\"},%s]}",meta);
    req.body=(const uint8_t *)req.json;
    req.size=strlen(req.json);
    return req.post ? (int64_t)req.size : 0; // Chunked list.
}
int esp_http_client_get_status_code(esp_http_client_handle_t h) { assert(h==&req); return req.status; }
int esp_http_client_read(esp_http_client_handle_t h,char *data,int size)
{
    assert(h==&req);
    size_t limit=req.size-(scenario==CUT && req.download);
    size_t n=limit-req.offset;
    if (n>179) n=179;
    if (n>(size_t)size) n=size;
    memcpy(data,req.body+req.offset,n);
    req.offset+=n;
    return (int)n;
}
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t h)
{
    assert(h==&req);
    return req.offset==req.size;
}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t h) { assert(h==&req); return ESP_OK; }

static bool partial_upload, partial_download, retry, receipt, checking;
static void stage(backup_state_t step,unsigned percent)
{
    network_ui_t n={.backup=step,.backup_progress=percent};
    assert(backup_locked(step) && percent<=100 && backup_percent(&n)>=0 && backup_percent(&n)<100);
    if (step==BACKUP_UPLOADING || step==BACKUP_REUPLOADING) {
        if (percent) assert(percent==100*req.sent/PACKAGE);
        if (percent && percent<100) partial_upload=true;
        if (step==BACKUP_REUPLOADING) retry=true;
    } else if (step==BACKUP_RECEIPT) {
        assert(req.sent==PACKAGE && backup_percent(&n)==90);
        receipt=true;
    } else if (step==BACKUP_DOWNLOADING) {
        if (percent) assert(percent==100*req.offset/PACKAGE);
        if (percent && percent<100) partial_download=true;
    } else if (step==BACKUP_CHECKING) {
        assert(req.offset==PACKAGE && backup_percent(&n)==65);
        checking=true;
    }
    ++stages;
}
static nvs_image_t *run(bool restore,backup_state_t expected)
{
    nvs_image_t *out=NULL;
    unsigned before=erases;
    partial_upload=partial_download=retry=receipt=checking=false;
    // Restore a v0.19.0 fixture with the updated firmware.
    backup_state_t result=restore ? rd_backup(true,"0.19.1",19001,stage,&out) :
                                   rd_backup(false,"0.19.0",19000,stage,&out);
    if (result!=expected) fprintf(stderr,"scenario %d, expected %d got %d\n",scenario,expected,result);
    assert(result==expected && !!out==(result==BACKUP_WRITING) && erases==before);
    if (result==BACKUP_SAVED || result==BACKUP_DUPLICATE) {
        assert(partial_upload && receipt && backup_percent(&(network_ui_t){.backup=result})==100);
    }
    if (out) assert(partial_download && checking);
    return out;
}

static unsigned written;
static void write_progress(void *context,unsigned percent)
{
    assert(context==original && percent==written+20);
    assert(!memcmp(flash,original,SIZE*percent/100));
    network_ui_t n={.backup=BACKUP_WRITING,.backup_progress=percent};
    assert(backup_percent(&n)==70+(int)percent/4);
    written=percent;
}

static bool write_image(const nvs_image_t *image)
{
    written=0;
    return nvs_image_write(image,write_progress,original);
}
static void save_fixture(const char *file,const void *data,size_t size)
{
    FILE *f=fopen(file,"wb");
    assert(f && fwrite(data,1,size,f)==size && !fclose(f));
}

int main(void)
{
    fixture();
    memcpy(original,flash,SIZE);
    no_memory=true; run(false,BACKUP_NO_MEMORY); no_memory=false;
    no_clock=true; run(false,BACKUP_CLOCK); no_clock=false;
    bad_read=true; run(false,BACKUP_READ_ERROR); bad_read=false;
    flash[28]^=1;
    run(false,BACKUP_READ_ERROR);
    flash[28]^=1;
    entry(flash+3*4096,125,1,"factory1",1,NULL);
    run(false,BACKUP_READ_ERROR);
    memcpy(flash,original,SIZE);
    uint8_t *ota=flash+64+14*32;
    store32(ota+32,19001);
    store32(ota+28,esp_rom_crc32_le(UINT32_MAX,ota+32,12));
    finish_entry(ota);
    run(false,BACKUP_READ_ERROR);
    memcpy(flash,original,SIZE);
    assert(!uploads);
    tls_error=0x7f00;
    run(false,BACKUP_NO_MEMORY);
    assert(!retry && !uploads && !req.sent);
    run(true,BACKUP_NO_MEMORY);
    tls_error=ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT;
    run(false,BACKUP_TIMEOUT);
    assert(retry && !uploads && !req.sent);
    run(true,BACKUP_TIMEOUT);
    tls_error=0x2700;
    run(false,BACKUP_CERTIFICATE);
    assert(!retry && !uploads && !req.sent);
    run(true,BACKUP_CERTIFICATE);
    tls_error=0x3000;
    run(false,BACKUP_TRANSFER);
    assert(retry && !uploads && !req.sent);
    tls_error=0;
    scenario=LOST_RECEIPT; run(false,BACKUP_DUPLICATE);
    assert(uploads==2 && retry);
    scenario=BAD_RECEIPT; run(false,BACKUP_INVALID);
    scenario=NORMAL; run(false,BACKUP_SAVED);
    save_fixture(".pio/host/test-backup.nvs",server,sizeof server);
    save_fixture(".pio/host/test-input.nvs",original,SIZE);
    puts("PASS: full snapshot, CRC, pending reset, changed reads, encryption and lost upload receipt");
    memset(flash,0xa5,SIZE);
    scenario=EMPTY; run(true,BACKUP_MISSING);
    scenario=DISABLED; run(true,BACKUP_DISABLED);
    scenario=DENIED; run(true,BACKUP_DENIED);
    scenario=REDIRECT; run(true,BACKUP_SERVICE);
    scenario=LIMIT; run(true,BACKUP_LIMIT);
    scenario=WRONG_LAYOUT; run(true,BACKUP_LAYOUT);
    scenario=BAD_ID; run(true,BACKUP_INVALID);
    scenario=FAKE_HASH; run(true,BACKUP_INVALID);
    scenario=NORMAL; board=8; run(true,BACKUP_MISSING); board=6;
    assert(!downloads);
    scenario=BAD_HEADER; run(true,BACKUP_INVALID);
    scenario=CUT; run(true,BACKUP_TRANSFER);
    assert(partial_download && !checking);
    scenario=NORMAL;
    server[140]^=1;
    run(true,BACKUP_INVALID);
    sha256(server,hash); // A matching unkeyed digest cannot bypass AEAD verification.
    run(true,BACKUP_INVALID);
    server[140]^=1;
    sha256(server,hash);
    assert(!erases && flash[0]==0xa5);
    puts("PASS: scoped history, pinned ID, HTTP failures, truncated download, SHA and AES-GCM rejection");
    nvs_image_t *image=run(true,BACKUP_WRITING);
    assert(!memcmp(image->data,original,SIZE));
    image->address++;
    assert(!write_image(image) && !erases && !written);
    image->address--;
    image->data[64+10*32]^=1;
    assert(!write_image(image) && !erases && !written);
    image->data[64+10*32]^=1;
    fail_erase=true; assert(!write_image(image) && !written); fail_erase=false;
    fail_write=true; assert(!write_image(image) && !written); fail_write=false;
    bad_read=true; assert(!write_image(image) && written==100); bad_read=false;
    assert(write_image(image) && written==100 && !memcmp(flash,original,SIZE) && reads && stages);
    nvs_image_free(image);
    puts("PASS: byte and page progress, partition bounds, erase/write/readback failures and 20480-byte restore");
    return 0;
}
