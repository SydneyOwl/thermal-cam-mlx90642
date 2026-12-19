#pragma once
#include "ff.h"
#include <stdbool.h>
#include <stdlib.h>

// Called only by the confirmed format job on a mounted, idle FAT card.
static inline bool format_mounted_fat(BYTE drive)
{
    // Keep ownership of the driver and VFS even if the post-format mount
    // fails. The card worker owns the volume and has no open files here.
    if (drive>=FF_VOLUMES) return false;
    char spec[3]={(char)('0'+drive),':',0};
    FATFS *fs=NULL;
    DWORD free_clusters;
    if (f_getfree(spec,&free_clusters,&fs)!=FR_OK || !fs) return false;
    void *work=malloc(4096);
    if (!work) return false;
    MKFS_PARM options={.fmt=FM_FAT|FM_FAT32,.n_fat=2,.au_size=16384};
    bool ok=false;
    if (f_mount(NULL,spec,0)==FR_OK) {
        FRESULT result=f_mkfs(spec,&options,work,4096);
        ok=f_mount(fs,spec,1)==FR_OK && result==FR_OK;
    }
    free(work);
    return ok;
}
