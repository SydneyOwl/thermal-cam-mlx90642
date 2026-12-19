// ESP-IDF FatFs, with sectors backed solely by process memory.
#undef NDEBUG
#include "card_format.h"
#include "diskio.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { SECTORS=131072, SECTOR=512 };
static BYTE *ram;
static unsigned writes;
static bool fail;
PARTITION VolToPart[FF_VOLUMES]={{0,0},{1,0}};
void *ff_memalloc(UINT n) { return malloc(n); }
void ff_memfree(void *p) { free(p); }
int ff_mutex_create(int i) { (void)i; return 1; }
void ff_mutex_delete(int i) { (void)i; }
int ff_mutex_take(int i) { (void)i; return 1; }
void ff_mutex_give(int i) { (void)i; }
DWORD get_fattime(void) { return 0x58010000; }
DSTATUS disk_status(BYTE d) { return d ? STA_NOINIT : 0; }
DSTATUS disk_initialize(BYTE d) { return disk_status(d); }
DRESULT disk_read(BYTE d,BYTE *out,LBA_t start,UINT n)
{
    assert(!d && start<SECTORS && n<=SECTORS-start);
    memcpy(out,ram+start*SECTOR,n*SECTOR);
    return RES_OK;
}
DRESULT disk_write(BYTE d,const BYTE *in,LBA_t start,UINT n)
{
    assert(!d && start<SECTORS && n<=SECTORS-start);
    if (fail) return RES_ERROR;
    writes++;
    memcpy(ram+start*SECTOR,in,n*SECTOR);
    return RES_OK;
}
DRESULT disk_ioctl(BYTE d,BYTE cmd,void *p)
{
    assert(!d);
    switch (cmd) {
        case GET_SECTOR_SIZE: *(WORD *)p=SECTOR; break;
        case GET_SECTOR_COUNT: *(LBA_t *)p=SECTORS; break;
        case GET_BLOCK_SIZE: *(DWORD *)p=1; break;
        case CTRL_TRIM: case CTRL_SYNC: break;
        default: return RES_PARERR;
    }
    return RES_OK;
}

int main(void)
{
    ram=calloc(SECTORS,SECTOR);
    assert(ram && !format_mounted_fat(0) && !format_mounted_fat(255) && !writes);
    BYTE work[4096];
    FATFS fs;
    assert(f_mkfs("0:",NULL,work,sizeof work)==FR_OK);
    assert(f_mount(&fs,"0:",1)==FR_OK);
    assert(f_mkdir("0:/thermal-cam")==FR_OK);
    assert(f_mkdir("0:/thermal-cam/热像样片")==FR_OK);
    assert(f_stat("0:/thermal-cam/热像样片",NULL)==FR_OK);
    assert(format_mounted_fat(0));
    assert(f_stat("0:/thermal-cam",NULL)==FR_NO_FILE);
    assert(f_mkdir("0:/export")==FR_OK);
    assert(f_mkdir("0:/export/photos")==FR_OK);
    assert(f_mkdir("0:/export/charts")==FR_OK);
    fail=true;
    assert(!format_mounted_fat(0));
    assert(f_mount(NULL,"0:",0)==FR_OK);
    free(ram);
    puts("PASS: ESP-IDF FatFs RAM disk, UTF-8 long names, format, remount, new folders, write failure");
}
