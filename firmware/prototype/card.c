// The WASI volume is session memory. Firmware stdio never reaches the browser's filesystem.
#include "card.h"
#include "media.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wasi/api.h>

#define WASI(name) __imported_wasi_snapshot_preview1_##name
#define API(name) __attribute__((export_name(#name))) name
#define AT(type, address) ((type *)(uintptr_t)(address))
enum { CARD_BYTES=32*1024*1024, ROOT_FD=3, FD_COUNT=16, NAME_BYTES=64 };

typedef struct file {
    struct file *next;
    char name[NAME_BYTES];
    unsigned char *data;
    size_t size, capacity;
} file_t;

typedef struct {
    file_t *file;
    size_t offset;
    __wasi_rights_t rights;
    __wasi_fdflags_t flags;
    unsigned directory;
} descriptor_t;

static file_t *files, *last_export;
static descriptor_t descriptors[FD_COUNT];
static size_t bytes_used;
static unsigned export_count,format_count;
static unsigned created;

uint64_t preview_card_available(void) { return CARD_BYTES-bytes_used; }

static descriptor_t *descriptor(int fd)
{
    if (fd<=ROOT_FD || fd>=FD_COUNT) return NULL;
    descriptor_t *d=&descriptors[fd];
    return d->file || d->directory ? d : NULL;
}

static const char *const dirs[]={NULL,CAMERA_ROOT,PHOTO_DIR,VIDEO_DIR,CAMERA_EXPORTS};
static unsigned directory_path(int fd,const char *path,size_t len)
{
    if (fd==ROOT_FD)
        for (unsigned i=1;i<sizeof dirs/sizeof dirs[0];i++) {
            const char *name=dirs[i]+sizeof MEDIA_ROOT;
            if (strlen(name)==len && !memcmp(path,name,len)) return i;
        }
    return 0;
}

static bool file_path(int fd,const char *path,size_t len,char name[NAME_BYTES])
{
    unsigned dir;
    if (fd==ROOT_FD) {
        size_t split=len;
        while (split && path[split-1]!='/') --split;
        if (!split) return false;
        dir=directory_path(fd,path,split-1);
        path+=split;
        len-=split;
    } else {
        descriptor_t *d=descriptor(fd);
        dir=d ? d->directory : 0;
    }
    if (!dir || !(created&(1u<<dir)) || !len || len>12 || memchr(path,'/',len) || memchr(path,0,len) ||
        (path[0]=='.' && (len==1 || (len==2 && path[1]=='.')))) return false;
    strcpy(name,dirs[dir]);
    size_t start=strlen(name);
    name[start++]='/';
    memcpy(name+start,path,len);
    name[start+len]=0;
    return true;
}

static file_t *find_file(const char *name)
{
    for (file_t *f=files;f;f=f->next)
        if (!strcasecmp(f->name,name)) return f;
    return NULL;
}

static bool resize(file_t *file,size_t size)
{
    if (size>file->size && size-file->size>preview_card_available()) return false;
    if (size>file->capacity) {
        size_t capacity=file->capacity ? file->capacity*2 : 256;
        if (capacity<size) capacity=size;
        unsigned char *p=realloc(file->data,capacity);
        if (!p) return false;
        file->data=p;
        file->capacity=capacity;
    }
    if (size>file->size) memset(file->data+file->size,0,size-file->size);
    bytes_used=bytes_used-file->size+size;
    file->size=size;
    return true;
}

static bool remove_file(file_t *file)
{
    for (int fd=ROOT_FD+1;fd<FD_COUNT;++fd)
        if (descriptors[fd].file==file) return false;
    file_t **p=&files;
    while (*p!=file) p=&(*p)->next;
    *p=file->next;
    if (last_export==file) last_export=NULL;
    bytes_used-=file->size;
    free(file->data);
    free(file);
    return true;
}

int32_t WASI(fd_prestat_get)(int32_t fd,int32_t result)
{
    if (fd!=ROOT_FD) return __WASI_ERRNO_BADF;
    *AT(__wasi_prestat_t,result)=(__wasi_prestat_t){.tag=__WASI_PREOPENTYPE_DIR,
        .u.dir.pr_name_len=sizeof MEDIA_ROOT-1};
    return 0;
}

int32_t WASI(fd_prestat_dir_name)(int32_t fd,int32_t name,int32_t len)
{
    if (fd!=ROOT_FD) return __WASI_ERRNO_BADF;
    if (len<(int32_t)(sizeof MEDIA_ROOT-1)) return __WASI_ERRNO_NAMETOOLONG;
    memcpy(AT(char,name),MEDIA_ROOT,sizeof MEDIA_ROOT-1);
    return 0;
}

int32_t WASI(path_create_directory)(int32_t fd,int32_t path,int32_t len)
{
    unsigned dir=directory_path(fd,AT(char,path),len);
    if (!dir) return __WASI_ERRNO_NOENT;
    if (created&(1u<<dir)) return __WASI_ERRNO_EXIST;
    created|=1u<<dir;
    return 0;
}

static unsigned directory_opens;
unsigned API(directory_opens_count)(void) { return directory_opens; }

int32_t WASI(path_open)(int32_t fd,int32_t lookup,int32_t path,int32_t len,int32_t oflags,
                       int64_t rights,int64_t inherited,int32_t fdflags,int32_t result)
{
    (void)lookup;
    (void)inherited;
    int slot=ROOT_FD+1;
    while (slot<FD_COUNT && descriptor(slot)) ++slot;
    if (slot==FD_COUNT) return __WASI_ERRNO_MFILE;
    descriptor_t opened={.rights=rights,.flags=fdflags};
    opened.directory=directory_path(fd,AT(char,path),len);
    if (opened.directory) {
        if (!(created&(1u<<opened.directory))) return __WASI_ERRNO_NOENT;
        ++directory_opens;
    } else {
        char name[NAME_BYTES];
        if (!file_path(fd,AT(char,path),len,name)) return __WASI_ERRNO_NOENT;
        if (oflags&__WASI_OFLAGS_DIRECTORY) return __WASI_ERRNO_NOTDIR;
        file_t *file=find_file(name);
        if (file && (oflags&__WASI_OFLAGS_CREAT) && (oflags&__WASI_OFLAGS_EXCL))
            return __WASI_ERRNO_EXIST;
        if (!file) {
            if (!(oflags&__WASI_OFLAGS_CREAT)) return __WASI_ERRNO_NOENT;
            file=calloc(1,sizeof *file);
            if (!file) return __WASI_ERRNO_NOMEM;
            strcpy(file->name,name);
            file->next=files;
            files=file;
        }
        if (oflags&__WASI_OFLAGS_TRUNC) resize(file,0);
        opened.file=file;
    }
    descriptors[slot]=opened;
    *AT(__wasi_fd_t,result)=slot;
    return 0;
}

int32_t WASI(fd_close)(int32_t fd)
{
    descriptor_t *d=descriptor(fd);
    if (!d) return __WASI_ERRNO_BADF;
    *d=(descriptor_t){0};
    return 0;
}

int32_t WASI(fd_fdstat_get)(int32_t fd,int32_t result)
{
    descriptor_t *d=descriptor(fd);
    __wasi_fdstat_t *info=AT(__wasi_fdstat_t,result);
    if (!d) {
        if (fd!=ROOT_FD) return __WASI_ERRNO_BADF;
        *info=(__wasi_fdstat_t){.fs_filetype=__WASI_FILETYPE_DIRECTORY,
            .fs_rights_base=UINT64_MAX,.fs_rights_inheriting=UINT64_MAX};
        return 0;
    }
    *info=(__wasi_fdstat_t){.fs_filetype=d->directory ? __WASI_FILETYPE_DIRECTORY : __WASI_FILETYPE_REGULAR_FILE,
        .fs_flags=d->flags,.fs_rights_base=d->rights};
    return 0;
}

int32_t WASI(fd_fdstat_set_flags)(int32_t fd,int32_t flags)
{
    descriptor_t *d=descriptor(fd);
    if (!d) return __WASI_ERRNO_BADF;
    d->flags=flags;
    return 0;
}

int32_t WASI(path_filestat_get)(int32_t fd,int32_t flags,int32_t path,int32_t len,int32_t result)
{
    (void)flags;
    __wasi_filestat_t *info=AT(__wasi_filestat_t,result);
    if (created&(1u<<directory_path(fd,AT(char,path),len))) {
        *info=(__wasi_filestat_t){.filetype=__WASI_FILETYPE_DIRECTORY,.nlink=1};
        return 0;
    }
    char name[NAME_BYTES];
    file_t *f=file_path(fd,AT(char,path),len,name) ? find_file(name) : NULL;
    if (!f) return __WASI_ERRNO_NOENT;
    *info=(__wasi_filestat_t){.filetype=__WASI_FILETYPE_REGULAR_FILE,.nlink=1,.size=f->size};
    return 0;
}

int32_t WASI(fd_readdir)(int32_t fd,int32_t out,int32_t size,int64_t cookie,int32_t result)
{
    descriptor_t *d=descriptor(fd);
    if (!d || !d->directory) return __WASI_ERRNO_BADF;
    file_t *file=files;
    const char *folder=dirs[d->directory];
    size_t prefix=strlen(folder);
    int64_t skip=cookie;
    size_t used=0;
    while (file && (size_t)size-used>=sizeof(__wasi_dirent_t)) {
        if (strncmp(file->name,folder,prefix) || file->name[prefix]!='/') { file=file->next; continue; }
        if (skip) { --skip; file=file->next; continue; }
        const char *leaf=file->name+prefix+1;
        __wasi_dirent_t entry={.d_next=++cookie,.d_namlen=strlen(leaf),
            .d_type=__WASI_FILETYPE_REGULAR_FILE};
        memcpy(AT(char,out)+used,&entry,sizeof entry);
        used+=sizeof entry;
        size_t n=entry.d_namlen<(size_t)size-used ? entry.d_namlen : (size_t)size-used;
        memcpy(AT(char,out)+used,leaf,n);
        used+=n;
        file=file->next;
    }
    // WASI signals a full buffer (including a partial final entry) with size.
    *AT(size_t,result)=file ? (size_t)size : used;
    return 0;
}

int32_t WASI(fd_read)(int32_t fd,int32_t vectors,int32_t count,int32_t result)
{
    descriptor_t *d=descriptor(fd);
    if (!d || !d->file || !(d->rights&__WASI_RIGHTS_FD_READ)) return __WASI_ERRNO_BADF;
    const __wasi_iovec_t *iov=AT(__wasi_iovec_t,vectors);
    size_t read=0;
    for (int i=0;i<count && d->offset<d->file->size;++i) {
        size_t remaining=d->file->size-d->offset;
        size_t n=iov[i].buf_len<remaining ? iov[i].buf_len : remaining;
        if (n) memcpy(iov[i].buf,d->file->data+d->offset,n);
        d->offset+=n;
        read+=n;
    }
    *AT(size_t,result)=read;
    return 0;
}

int32_t WASI(fd_seek)(int32_t fd,int64_t offset,int32_t whence,int32_t result)
{
    descriptor_t *d=descriptor(fd);
    if (!d || !d->file) return __WASI_ERRNO_BADF;
    int64_t base=whence==__WASI_WHENCE_SET ? 0 : whence==__WASI_WHENCE_CUR ? d->offset : d->file->size;
    if ((unsigned)whence>__WASI_WHENCE_END || offset<-base || offset>CARD_BYTES-base) return __WASI_ERRNO_INVAL;
    d->offset=base+offset;
    *AT(__wasi_filesize_t,result)=d->offset;
    return 0;
}

int32_t WASI(fd_write)(int32_t fd,int32_t vectors,int32_t count,int32_t result)
{
    descriptor_t *d=descriptor(fd);
    if (!d || !d->file || !(d->rights&__WASI_RIGHTS_FD_WRITE)) return __WASI_ERRNO_BADF;
    const __wasi_ciovec_t *iov=AT(__wasi_ciovec_t,vectors);
    size_t start=d->flags&__WASI_FDFLAGS_APPEND ? d->file->size : d->offset;
    size_t end=start;
    for (int i=0;i<count;++i) {
        if (iov[i].buf_len>CARD_BYTES-end) return __WASI_ERRNO_NOSPC;
        end+=iov[i].buf_len;
    }
    if (end>start && end>d->file->size && !resize(d->file,end)) return __WASI_ERRNO_NOSPC;
    *AT(size_t,result)=end-start;
    for (int i=0;i<count;++i) {
        if (iov[i].buf_len) memcpy(d->file->data+start,iov[i].buf,iov[i].buf_len);
        start+=iov[i].buf_len;
    }
    d->offset=end;
    return 0;
}

int32_t WASI(fd_sync)(int32_t fd)
{
    return descriptor(fd) ? 0 : __WASI_ERRNO_BADF;
}

int32_t WASI(path_rename)(int32_t from_fd,int32_t from,int32_t from_len,
                          int32_t to_fd,int32_t to,int32_t to_len)
{
    char old[NAME_BYTES], name[NAME_BYTES];
    if (!file_path(from_fd,AT(char,from),from_len,old) ||
        !file_path(to_fd,AT(char,to),to_len,name)) return __WASI_ERRNO_NOENT;
    file_t *f=find_file(old), *replaced=find_file(name);
    if (!f) return __WASI_ERRNO_NOENT;
    if (replaced && replaced!=f && !remove_file(replaced)) return __WASI_ERRNO_BUSY;
    strcpy(f->name,name);
    return 0;
}

int32_t WASI(path_unlink_file)(int32_t fd,int32_t path,int32_t len)
{
    char name[NAME_BYTES];
    file_t *f=file_path(fd,AT(char,path),len,name) ? find_file(name) : NULL;
    if (!f) return __WASI_ERRNO_NOENT;
    return remove_file(f) ? 0 : __WASI_ERRNO_BUSY;
}

_Noreturn void WASI(proc_exit)(int32_t status)
{
    (void)status;
    __builtin_trap();
}

void preview_card_export(const char *path)
{
    file_t *f=find_file(path);
    if (!f) return;
    last_export=f;
    ++export_count;
}

unsigned API(exports)(void) { return export_count; }
const char *API(csv_name)(void) { return last_export ? strrchr(last_export->name,'/')+1 : ""; }
const unsigned char *API(csv_data)(void) { return last_export ? last_export->data : NULL; }
unsigned API(csv_size)(void) { return last_export ? last_export->size : 0; }

unsigned API(formats)(void) { return format_count; }

void preview_card_format(void)
{
    ++format_count;
    while (files) {
        file_t *next=files->next;
        free(files->data);
        free(files);
        files=next;
    }
    last_export=NULL;
    created=bytes_used=0;
}
