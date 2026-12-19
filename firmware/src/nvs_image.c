#include "nvs_image.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "mbedtls/platform_util.h"
#include <stdlib.h>
#include <string.h>

// ESP-IDF NVS v1/v2 page layout. Check the original bytes without mounting
// the downloaded image (mounting may repair pages and modify flash).
enum { PAGE_BYTES=4096, ENTRY_BYTES=32, ENTRIES=126, MAX_BYTES=256*1024 };

static const esp_partition_t *settings(void)
{
    esp_partition_iterator_t it=esp_partition_find(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_NVS,NULL);
    if (!it) return NULL;
    const esp_partition_t *part=esp_partition_get(it);
    it=esp_partition_next(it);
    if (it) { esp_partition_iterator_release(it); return NULL; }
    if (!part || strcmp(part->label,"nvs") || part->encrypted || part->readonly ||
        part->size<3*PAGE_BYTES || part->size>MAX_BYTES || part->size%PAGE_BYTES) return NULL;
    return part;
}

nvs_image_t *nvs_image_alloc(void)
{
    const esp_partition_t *part=settings();
    if (!part) return NULL;
    nvs_image_t *image=heap_caps_malloc(sizeof *image+part->size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (image) {
        image->address=part->address;
        image->size=part->size;
    }
    return image;
}

void nvs_image_free(nvs_image_t *image)
{
    if (image) mbedtls_platform_zeroize(image->data,image->size);
    free(image);
}

static uint32_t word(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

static unsigned state(const uint8_t *page,unsigned entry)
{
    return (page[32+entry/4]>>(2*(entry%4)))&3;
}

static bool valid_page(const uint8_t *page,unsigned *thermal,unsigned *network)
{
    uint32_t status=word(page);
    if ((status!=0xfffffffe && status!=0xfffffffc) || page[8]<0xfe ||
        esp_rom_crc32_le(UINT32_MAX,page+4,24)!=word(page+28)) return false;
    for (unsigned i=0;i<ENTRIES;) {
        unsigned bits=state(page,i);
        if (bits==1) return false;
        if (bits!=2) { ++i; continue; } // Preserve empty and deleted entries verbatim.
        const uint8_t *item=page+64+i*ENTRY_BYTES;
        unsigned type=item[1], span=item[2];
        uint32_t crc=esp_rom_crc32_le(UINT32_MAX,item,4);
        if (!span || span>ENTRIES-i || !memchr(item+8,0,16) ||
            esp_rom_crc32_le(crc,item+8,24)!=word(item+4)) return false;
        for (unsigned j=1;j<span;++j)
            if (state(page,i+j)!=2) return false;
        if (type==0x21 || type==0x41 || type==0x42) { // String, blob, blob chunk
            unsigned bytes=item[24]+256u*item[25];
            if (1+(bytes+ENTRY_BYTES-1)/ENTRY_BYTES!=span ||
                esp_rom_crc32_le(UINT32_MAX,item+ENTRY_BYTES,bytes)!=word(item+28)) return false;
        } else if (span!=1) return false;
        if (type==0x48 && (item[3]!=0xff || (item[29]!=0 && item[29]!=0x80))) return false;
        if (!item[0] && type==1) {
            const char *name=(const char *)item+8;
            if (!strcmp(name,"thermal")) *thermal=item[24];
            if (!strcmp(name,"network")) *network=item[24];
        }
        i+=span;
    }
    return true;
}

bool nvs_image_valid(const nvs_image_t *image)
{
    if (!image || image->size<3*PAGE_BYTES || image->size>MAX_BYTES || image->size%PAGE_BYTES) return false;
    unsigned thermal=0, network=0, free_pages=0;
    for (unsigned off=0;off<image->size;off+=PAGE_BYTES) {
        const uint8_t *page=image->data+off;
        if (word(page)==UINT32_MAX) {
            for (unsigned j=4;j<PAGE_BYTES;++j) if (page[j]!=0xff) return false;
            ++free_pages;
        } else if (!valid_page(page,&thermal,&network)) return false;
    }
    if (!free_pages || !thermal || !network || thermal==network) return false;
    // Namespace definitions may follow their values after garbage collection.
    // Never replay a pending factory erase or an unfinished OTA transition.
    for (unsigned off=0;off<image->size;off+=PAGE_BYTES) {
        const uint8_t *page=image->data+off;
        if (word(page)==UINT32_MAX) continue;
        for (unsigned i=0;i<ENTRIES;) {
            if (state(page,i)!=2) { ++i; continue; }
            const uint8_t *item=page+64+i*ENTRY_BYTES;
            const char *key=(const char *)item+8;
            if (item[0]==thermal && !strcmp(key,"factory1") && (item[1]!=1 || item[24])) return false;
            if (item[0]==network && !strcmp(key,"ota1") &&
                (item[1]==0x41 || (item[1]==0x42 && (item[3]&0x7f)==0)) &&
                (item[2]<2 || word(item+ENTRY_BYTES))) return false;
            i+=item[2];
        }
    }
    return true;
}

static bool matches(const esp_partition_t *part,const nvs_image_t *image)
{
    return part && image && part->address==image->address && part->size==image->size;
}

static bool compare(const esp_partition_t *part,const nvs_image_t *image)
{
    uint8_t check[512];
    bool ok=true;
    for (unsigned i=0;i<image->size;i+=sizeof check)
        if (esp_partition_read(part,i,check,sizeof check)!=ESP_OK ||
            memcmp(check,image->data+i,sizeof check)) { ok=false; break; }
    mbedtls_platform_zeroize(check,sizeof check);
    return ok;
}

bool nvs_image_read(nvs_image_t *image)
{
    const esp_partition_t *part=settings();
    return matches(part,image) &&
        esp_partition_read(part,0,image->data,image->size)==ESP_OK &&
        compare(part,image) && nvs_image_valid(image);
}

bool nvs_image_write(const nvs_image_t *image,nvs_write_progress_t progress,void *context)
{
    const esp_partition_t *part=settings();
    if (!matches(part,image) || !nvs_image_valid(image)) return false;
    // Use internal stack RAM while flash writes disable the PSRAM cache.
    uint8_t block[512];
    bool ok=esp_partition_erase_range(part,0,image->size)==ESP_OK;
    for (unsigned i=0;ok && i<image->size;i+=sizeof block) {
        memcpy(block,image->data+i,sizeof block);
        ok=esp_partition_write(part,i,block,sizeof block)==ESP_OK;
        unsigned written=i+sizeof block;
        if (ok && written%PAGE_BYTES==0) progress(context,100*written/image->size);
    }
    mbedtls_platform_zeroize(block,sizeof block);
    return ok && compare(part,image);
}
