#include "language.h"
#include "media.h"
#include "media_port.h"
#include "archive.h"
#include <stdatomic.h>
#include <stddef.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define PIXEL_BYTES (WIDTH*HEIGHT*sizeof(uint16_t))

static bool worker_ready;
static void (*export_observer)(const char *);
static unsigned last_id;
static uint16_t *bmp;
// Only one job is in flight. The UI consumes these samples before sending another seek.
static sample_t photo;
static thermal_t loaded, check_frame;
static sample_t verify_sample;
static entry_t *entries;
static size_t capacity, used;
static bool catalog_ready;

const thermal_t *media_frame(void) { return &loaded; }

void media_observe_exports(void (*observer)(const char *path)) { export_observer=observer; }

static int by_number(const void *a,const void *b)
{
    unsigned x=((const entry_t *)a)->id,y=((const entry_t *)b)->id;
    if (x!=y) return (x>y)-(x<y);
    return (int)((const entry_t *)a)->video-(int)((const entry_t *)b)->video;
}

static void path(char *p,unsigned id,const char *ext);

static bool scan_camera(const char *folder,bool videos,bool exports,bool recover)
{
    DIR *dir=opendir(folder);
    if (!dir) return false;
    bool ok=true;
    for (;;) {
        errno=0;
        struct dirent *e=readdir(dir);
        if (!e) { ok=errno==0; break; }
        const char *s=e->d_name;
        if (strlen(s)!=12 || (*s!='T' && *s!='t') || s[8]!='.') continue;
        if (strspn(s+1,"0123456789")!=7) continue;
        char *end;
        unsigned id=strtoul(s+1,&end,10);
        if (end!=s+8 || !id || id>9999999) continue;
        if (id>last_id) last_id=id;
        if (exports) continue;
        bool video=!strcasecmp(s+9,"VID") || !strcasecmp(s+9,"REC");
        if (video!=videos) continue;
        bool temporary=recover && (!strcasecmp(s+9,"TMP") || !strcasecmp(s+9,"PIC"));
        if (!video && !temporary && strcasecmp(s+9,"BMP") && strcasecmp(s+9,"THM")) continue;
        if (used==capacity) {
            size_t n=capacity?capacity*2:128;
            entry_t *p=media_port_realloc(entries,n*sizeof(*p));
            if (!p) { ok=false; break; }
            entries=p;
            capacity=n;
        }
        entries[used++]=(entry_t){.id=id,.video=video,.temporary=temporary};
    }
    if (closedir(dir)!=0) ok=false;
    return ok;
}

static bool catalog(unsigned *recovered)
{
    catalog_ready=false;
    used=last_id=0;
    if (!scan_camera(PHOTO_DIR,false,false,recovered!=NULL) ||
        !scan_camera(VIDEO_DIR,true,false,false) || !scan_camera(CAMERA_EXPORTS,false,true,false)) {
        used=0;
        return false;
    }
    if (used>1) qsort(entries,used,sizeof *entries,by_number);
    size_t n=0;
    for (size_t i=0;i<used;) {
        unsigned id=entries[i].id;
        entry_t entry={0};
        bool temporary=false;
        do {
            if (entries[i].temporary) temporary=true;
            else {
                entry.id=id;
                entry.video|=entries[i].video;
            }
            ++i;
        } while (i<used && entries[i].id==id && entries[i].video==entry.video);
        if (temporary && !entry.video) {
            char staged_data[48],staged_image[48],data[48],image[48];
            path(staged_data,id,"TMP"); path(staged_image,id,"PIC");
            path(data,id,"THM"); path(image,id,"BMP");
            if (photo_recover(staged_data,staged_image,data,image,&verify_sample,&check_frame)) {
                entry.id=id;
                ++*recovered;
                media_port_log_recovery(id);
            }
        }
        if (entry.id) entries[n++]=entry;
    }
    used=n;
    catalog_ready=true;
    return true;
}

static bool unmount(void)
{
    catalog_ready=false;
    used=0;
    return media_port_unmount();
}

static bool layout(unsigned *recovered)
{
    // Includes fresh mounts, formatting and return from external card access.
    static const char *const folders[]={CAMERA_ROOT,PHOTO_DIR,VIDEO_DIR,CAMERA_EXPORTS};
    for (unsigned i=0;i<sizeof folders/sizeof folders[0];i++)
        if (mkdir(folders[i],0777)) {
            struct stat st;
            if (errno!=EEXIST || stat(folders[i],&st) || !S_ISDIR(st.st_mode)) return false;
        }
    return catalog(recovered);
}

static bool mount_card(unsigned *recovered)
{
    if (!unmount() || !media_port_mount()) return false;
    if (layout(recovered)) {
        return true;
    }
    unmount();
    return false;
}

static void path(char *p,unsigned id,const char *ext)
{
    const char *folder=(!strcmp(ext,"VID") || !strcmp(ext,"REC")) ? VIDEO_DIR :
        !strcmp(ext,"CSV") ? CAMERA_EXPORTS : PHOTO_DIR;
    snprintf(p,48,"%s/T%07u.%s",folder,id,ext);
}

static FILE *create(const char *name)
{
    int fd=open(name,O_CREAT|O_WRONLY|O_EXCL,0666);
    if (fd<0) return NULL;
    FILE *fp=fdopen(fd,"wb");
    if (!fp) { close(fd); unlink(name); }
    return fp;
}

static bool finish(FILE *fp,bool ok)
{
    if (fflush(fp) || fsync(fileno(fp))) ok=false;
    return fclose(fp)==0 && ok;
}

static bool load_data(const char *name,sample_t *s,thermal_t *f)
{
    FILE *fp=fopen(name,"rb");
    if (!fp) return false;
    bool ok=read_photo(fp,s,f);
    fclose(fp);
    return ok;
}

static bool load_preview(const char *name)
{
    FILE *fp=fopen(name,"rb");
    if (!fp) return false;
    bool ok=read_bmp(fp,bmp);
    fclose(fp);
    return ok;
}

static const char *save_photo(unsigned id,bool save_thm)
{
    if (save_thm) {
        char staged[48],data[48];
        path(staged,id,"TMP"); path(data,id,"THM");
        FILE *fp=create(staged);
        if (!fp) return NULL;
        bool ok=write_header(fp,false) && fwrite(&photo,sizeof photo,1,fp)==1;
        if (!finish(fp,ok) || !load_data(staged,&verify_sample,&check_frame) ||
            memcmp(&photo,&verify_sample,sizeof photo) || rename(staged,data)) return NULL;
    }
    char image[48],staged[48];
    path(image,id,"BMP"); path(staged,id,"PIC");
    uint32_t crc=checksum(0,bmp,PIXEL_BYTES);
    FILE *fp=create(staged);
    bool saved=fp && finish(fp,write_bmp(fp,bmp)) && load_preview(staged) &&
               checksum(0,bmp,PIXEL_BYTES)==crc && rename(staged,image)==0;
    if (saved) return save_thm ? TR("已保存 BMP + THM","BMP + THM saved") : TR("已保存 BMP","BMP saved");
    return save_thm ? TR("测温已保存 图片写入失败","Data saved. BMP failed") : NULL;
}

static bool csv_request(int cmd)
{
    return cmd==EXPORT || cmd==TREND_EXPORT || cmd==COMPARE_EXPORT;
}

static bool export_csv(const media_job_t *j)
{
    char work[48],file[48];
    snprintf(work,sizeof work,CAMERA_EXPORTS "/T%07u.TMP",j->id); path(file,j->id,"CSV");
    FILE *fp=create(work);
    if (!fp) return false;
    bool ok;
    if (j->cmd==TREND_EXPORT) ok=write_trend_csv(fp,&j->trend,j->trend_source);
    else if (j->cmd==COMPARE_EXPORT) ok=write_comparison_csv(fp,&j->comparison);
    else ok=write_csv(fp,&photo);
    if (finish(fp,ok) && !rename(work,file)) return true;
    unlink(work);
    return false;
}

static bool space(media_job_t *j,uint64_t need)
{
    uint64_t available;
    if (!media_port_free_bytes(&available)) return false;
    j->free_mb=available/(1024*1024);
    if (available<need) { j->message=TR("存储卡空间不足","SD card full"); return false; }
    return true;
}

// Capture is the sole producer and never waits for the filesystem. Metadata
// is copied under the capture lock. Compression, CRC and queue copies run outside.
static bool accepting, producing;
// Copy only the fields used by the thermal recorder while holding the capture lock.
typedef struct { prefs_t prefs; int spot,corner; bool full; } capture_meta_t;
static capture_meta_t meta;
static uint32_t epoch;
static atomic_uint written, dropped, failures;
static unsigned consecutive;
static FILE *stream;
static unsigned video_id, segment_count;
static uint32_t segment_start, synced;
// PSRAM is needed only while recording. The producer owns view and packet,
// the card worker owns batch, and the queue owns its payload until drained.
typedef struct {
    app_t view;
    sample_t packet,batch[4],queued[MEDIA_FRAME_QUEUE_DEPTH];
} recorder_t;
static recorder_t *recorder;

static void publish_view(const app_t *a)
{
    media_port_lock_capture();
    meta.prefs=a->prefs;
    meta.spot=a->spot;
    meta.corner=a->corner;
    meta.full=a->full;
    media_port_unlock_capture();
}

void media_capture(const thermal_t *f,uint32_t ms,int hz,int address)
{
    media_port_lock_capture();
    if (!accepting) { media_port_unlock_capture(); return; }
    producing=true;
    recorder_t *r=recorder;
    capture_meta_t snapshot=meta;
    uint32_t elapsed=ms-epoch;
    media_port_unlock_capture();
    r->view.prefs=snapshot.prefs;
    r->view.spot=snapshot.spot;
    r->view.corner=snapshot.corner;
    r->view.full=snapshot.full;
    r->view.hz=hz;
    r->view.address=address;
    sample_encode(&r->packet,&r->view,f,(int32_t)elapsed<0 ? 0 : elapsed);
    if (!media_port_put_frame(&r->packet)) {
        ++dropped;
        if (++consecutive>=8) atomic_store(&failures,1);
    } else consecutive=0;
    media_port_lock_capture();
    producing=false;
    media_port_unlock_capture();
}

static bool begin_segment(uint32_t first)
{
    if (last_id>=9999999) return false;
    char temp[48];
    video_id=++last_id;
    path(temp,video_id,"REC");
    stream=create(temp);
    if (!stream) return false;
    catalog_ready=false;
    segment_start=synced=first;
    segment_count=0;
    if (write_header(stream,true)) return true;
    fclose(stream);
    stream=NULL;
    return false;
}

static bool close_segment(void)
{
    if (!stream) return false;
    bool ok=finish(stream,true);
    stream=NULL;
    char temp[48],name[48];
    path(temp,video_id,"REC");
    path(name,video_id,"VID");
    if (!segment_count) { unlink(temp); return ok; }
    // Leave the recoverable .REC file in place on any failure.
    if (!ok) return false;
    FILE *fp=fopen(temp,"rb");
    if (!fp) return false;
    ok=movie_count(fp,&verify_sample)==segment_count;
    fclose(fp);
    return ok && !rename(temp,name);
}

static bool drain(void)
{
    sample_t *batch=recorder->batch;
    unsigned n=0;
    while (n<4 && media_port_get_frame(&batch[n])) ++n;
    if (!n) return true;
    if (!stream) { atomic_fetch_add(&dropped,n); return false; }
    for (unsigned i=0;i<n;++i) {
        sample_t *p=&batch[i];
        if (p->ms-segment_start>=MOVIE_SEGMENT_MS) {
            if (!close_segment() || !begin_segment(p->ms)) goto failed;
        }
        uint32_t now=p->ms;
        p->ms-=segment_start;
        p->crc=checksum(0,p,offsetof(sample_t,crc));
        if (fwrite(p,sizeof *p,1,stream)!=1) goto failed;
        ++segment_count;
        ++written;
        if (now-synced>=1000) {
            if (fflush(stream) || fsync(fileno(stream))) goto failed;
            synced=now;
        }
        continue;
failed:
        atomic_fetch_add(&dropped,n-i);
        return false;
    }
    return true;
}

static void halt_producer(void)
{
    for (;;) {
        media_port_lock_capture();
        accepting=false;
        bool busy=producing;
        media_port_unlock_capture();
        if (!busy) break;
        media_port_wait_capture();
    }
}

static void release_recorder(void)
{
    media_port_close_frames();
    free(recorder);
    recorder=NULL;
}

static void start_video(media_job_t *j)
{
    if (recorder || !space(j,512*1024)) {
        if (!j->message) j->message=TR("无法开始录像","Cannot record");
        return;
    }
    recorder=media_port_realloc(NULL,sizeof *recorder);
    if (!recorder || !media_port_open_frames(recorder->queued)) {
        free(recorder);
        recorder=NULL;
        j->message=TR("录像内存不足","Low memory for video");
        return;
    }
    // Clear view state and all packet padding before the first capture.
    memset(recorder,0,offsetof(recorder_t,batch));
    if (!begin_segment(0)) {
        release_recorder();
        j->message=TR("无法开始录像","Cannot record");
        return;
    }
    written=dropped=failures=consecutive=0;
    j->ok=true;
    j->start=media_port_now();
    media_port_lock_capture();
    epoch=j->start;
    accepting=true;
    media_port_unlock_capture();
}

static void stop_video(media_job_t *j)
{
    if (!recorder) { j->message=TR("未开始录像","Recording not started"); return; }
    halt_producer();
    while (media_port_frame_count()) {
        if (!drain()) { failures=2; break; }
    }
    atomic_fetch_add(&dropped,media_port_frame_count());
    bool closed=close_segment();
    release_recorder();
    j->ok=closed && !failures;
    j->message=!closed || failures==2 ? TR("写卡异常 已停止录像","SD error. Video stopped") :
               failures==1 ? TR("卡速不足 已停止录像","Slow SD. Video stopped") :
               !written ? TR("未采集到录像帧","No frames captured") : dropped ? TR("录像已保存 有丢帧","Saved with frame loss") : TR("录像已保存","Video saved");
    media_port_log_recording(written,dropped,failures);
}

static bool read_video(media_job_t *j)
{
    char name[48];
    path(name,j->id,"VID");
    FILE *fp=fopen(name,"rb");
    if (!fp) { path(name,j->id,"REC"); fp=fopen(name,"rb"); }
    if (!fp) return false;
    if (j->cmd==ITEM_BASE) {
        j->length=movie_count(fp,&verify_sample);
        if (j->length) j->duration=verify_sample.ms;
        j->index=0;
    }
    unsigned requested=j->index;
    bool ok=j->length && requested<j->length;
    if (ok) {
        ok=j->seek ? movie_seek(fp,j->length,j->target,&j->index,&photo)
                   : movie_find(fp,j->length,&j->index,j->reverse,&photo);
    }
    if (ok) ok=sample_decode(&photo,&check_frame);
    if (ok) {
        unsigned next=j->index+1;
        if (movie_find(fp,j->length,&next,false,&verify_sample) && verify_sample.ms>=photo.ms)
            j->delay=verify_sample.ms-photo.ms;
        if (!j->seek && requested!=j->index) j->message=TR("录像有坏帧 已跳过","Bad frames skipped");
    }
    fclose(fp);
    return ok;
}
static void work(media_job_t *j)
{
#ifdef ESP_PLATFORM
    if (j->cmd==SHARE_JOB) {
        j->message=card_ftp_run();
        j->mounted=media_port_card_ready() && layout(NULL) && space(j,0);
        archive_list(&j->album,entries,j->mounted ? used : 0);
        if (!j->mounted) { unmount(); j->message=TR("存储卡已断开","SD disconnected"); }
        return;
    }
#endif
    if (j->cmd==STOP_VIDEO) {
        stop_video(j);
    } else if (j->cmd==REMOUNT) {
        j->ok=mount_card(&j->recovered);
        j->message=j->ok?TR("存储卡已就绪","SD card ready"):TR("无卡或挂载失败","SD missing or failed");
    } else if (j->cmd==FORMAT_JOB) {
        j->ok=media_port_format() && layout(NULL);
        j->message=j->ok ? TR("格式化完成","Format complete") : TR("格式化失败 请重新检测","Format failed. Rescan");
        if (!j->ok) unmount();
    } else if (j->cmd==EJECT) {
        j->ok=unmount();
        j->message=j->ok?TR("可以取卡","Safe to remove"):TR("卸载失败 请勿拔卡","Eject failed. Keep card in");
    } else if (!media_port_card_ready()) {
        unmount();
        j->message=TR("存储卡已断开","SD disconnected");
    } else if (j->cmd==RECORD) {
        start_video(j);
    } else if (j->cmd==CHECK_CARD) {
        j->ok=true;
    } else if (j->cmd==FRAME_LOAD || (j->cmd==ITEM_BASE && j->video)) {
        j->ok=read_video(j);
        if (!j->ok) j->message=TR("录像帧损坏或缺失","Bad or missing frame");
    } else if (j->cmd==LIST) {
        j->ok=catalog_ready || catalog(NULL);
        if (!j->ok) j->message=TR("读取目录失败","Cannot list files");
    } else if (j->cmd==ITEM_BASE) {
        char file[48];
        path(file,j->id,"THM");
        j->ok=load_data(file,&photo,&check_frame);
        if (!j->ok) {
            path(file,j->id,"BMP");
            j->ok=j->preview=load_preview(file);
            if (!j->ok) j->message=TR("文件损坏或缺失","Bad or missing file");
        }
    } else if (j->cmd==PHOTO || csv_request(j->cmd)) {
        if (last_id>=9999999) j->message=TR("文件编号已满","No free file IDs");
        else if (space(j,j->cmd==PHOTO ? 320*1024 : 32768)) {
            j->id=++last_id;
            if (j->cmd==PHOTO) {
                catalog_ready=false;
                j->message=save_photo(j->id,j->save_thm);
                j->ok=j->message!=NULL;
            } else j->ok=export_csv(j);
        }
        if (!j->ok && !j->message) j->message=TR("写卡失败 请检查空间","Write failed. Check space");
    }
    if (media_port_mounted() && j->cmd!=FRAME_LOAD && j->cmd!=RECORD && !space(j,0)) {
        unmount();
        j->message=TR("存储卡读取失败","SD read failed");
        j->ok=false;
    }
    j->mounted=media_port_mounted();
    if (j->cmd==LIST || j->cmd==REMOUNT || j->cmd==FORMAT_JOB || j->cmd==SHARE_JOB || !j->mounted) {
        archive_list(&j->album,entries,j->mounted ? used : 0);
    }
}

static bool service_frames(void)
{
    if (stream && !failures && media_port_frame_count() && !drain()) failures=2;
    if (failures && stream) halt_producer();
    return stream!=NULL;
}

void media_init(app_t *a)
{
    bmp=media_port_realloc(NULL,PIXEL_BYTES);
    worker_ready=bmp && media_port_start(work,service_frames);
    if (worker_ready) a->storage_cmd=REMOUNT;
}

static void review(app_t *a,const media_job_t *j)
{
    if (!a->reviewing) {
        a->saved_prefs=a->prefs;
        a->saved_spot=a->spot;
        a->saved_corner=a->corner;
        a->current_id=j->id;
        a->reviewing=true;
    }
    a->video=j->video;
    if (j->preview) {
        a->preview=bmp;
        a->page=PREVIEW;
        return;
    }
    loaded=check_frame;
    a->prefs=photo.prefs;
    a->prefs.rotate=a->saved_prefs.rotate;
    a->flip=a->prefs.mirror;
    a->spot=photo.spot;
    a->corner=photo.corner;
    a->page=j->video?PLAYER:REVIEW;
    if (j->video) {
        a->index=j->index;
        a->length=j->length;
        a->duration=j->duration;
        a->play_ms=photo.ms;
        app_playback_frame(a,j->delay,j->cmd==ITEM_BASE);
    }
}

static void completed(app_t *a,const media_job_t *j)
{
    a->busy=a->card_check=false;
    if (j->cmd==CHECK_CARD && j->mounted && a->mounted && j->ok && !j->message) {
        if (a->check_drawn || (a->page==STORAGE && a->free_mb!=j->free_mb)) a->dirty=true;
        a->free_mb=j->free_mb;
        a->check_drawn=false;
        return;
    }
#ifdef ESP_PLATFORM
    if (j->cmd==SHARE_JOB) {
        a->share=(share_ui_t){0};
        a->checked=a->now;
    }
#endif
    if (j->cmd==FORMAT_JOB || (!j->mounted && (a->page==FORMAT_CHECK || a->page==FORMAT_FINAL)))
        a->page=STORAGE;
    if (j->cmd==FORMAT_JOB || j->cmd==SHARE_JOB) {
        a->chosen=(entry_t){0};
    }
    a->mounted=j->mounted;
    if (j->cmd!=FRAME_LOAD && j->cmd!=RECORD) a->free_mb=j->free_mb;
    a->dirty=true;
    if (export_observer && j->ok && csv_request(j->cmd)) {
        char file[48];
        path(file,j->id,"CSV");
        export_observer(file);
    }
    if (j->ok && csv_request(j->cmd)) {
        static char saved[48];
        snprintf(saved,sizeof saved,TR("已导出 T%07u.CSV","Saved T%07u.CSV"),j->id);
        app_notice(a,saved);
    } else if (j->ok && j->recovered) {
        static char recovered[48];
        snprintf(recovered,sizeof recovered,TR("已恢复 %u 张照片","Recovered %u photos"),j->recovered);
        app_notice(a,recovered);
    } else if (j->message && (j->cmd!=REMOUNT || !j->ok || a->page==STORAGE)) {
        // A successful automatic mount must not cover the launcher's tiles.
        app_notice(a,j->message);
    }
    if (j->cmd==LIST || j->cmd==REMOUNT || j->cmd==FORMAT_JOB || j->cmd==SHARE_JOB || !j->mounted) {
        a->album=j->album;
    }
    if (j->cmd==RECORD) {
        a->starting=false;
        if (!j->ok && !j->message) app_notice(a,TR("无法启动录像","Cannot start video"));
    }
    if (j->cmd==RECORD && j->ok) {
        a->frozen=a->bar=false;
        a->page=HOME;
        a->count=0;
        a->started=(int32_t)(a->now-j->start)<0 ? a->now : j->start;
        a->notice=NULL;
        a->written=a->dropped=0;
        a->recording=true;
    }
    if (j->cmd==STOP_VIDEO) {
        a->written=written;
        a->dropped=dropped;
        a->recording=a->stop_pending=false;
        a->bar=false;
        a->count=0;
    }
    if (j->cmd==ITEM_BASE && j->ok && a->page==ALBUM) review(a,j);
    if (j->cmd==FRAME_LOAD && a->page==PLAYER) {
        if (!j->ok) a->playing=false;
        else if (!j->while_playing || a->playing) review(a,j);
    }
}

static void stage_photo(app_t *a,const thermal_t *visible)
{
    if (a->save_thm) sample_encode(&photo,a,visible,0);
    ui_snapshot(a,visible,bmp);
    a->photo_staged=true;
    app_notice(a,TR("正在保存","Saving"));
}

// Keep the image from the release tick, not a newer one from the end of
// the SD probe. A failed probe, page change or touch loss cancels the slot.
static void pending_card_action(app_t *a,const thermal_t *visible)
{
    int cmd=a->storage_cmd;
    bool capture=cmd==PHOTO || cmd==RECORD;
    if (!capture && cmd!=LIST && cmd!=ITEM_BASE) return;
    if (!a->mounted || !a->touch || a->page!=(capture ? HOME : ALBUM) ||
        (cmd==RECORD && a->live_missing)) {
        if (cmd==RECORD) a->starting=false;
        if (capture && a->mounted) app_notice(a,TR("操作已取消","Cancelled"));
        a->photo_staged=false;
        a->storage_cmd=0;
        a->dirty=true;
    } else if (cmd==PHOTO && !a->photo_staged) stage_photo(a,visible);
}

void media_poll(app_t *a,const thermal_t *visible)
{
    if (!a->busy && (a->idle==SCREEN_STANDBY ? !a->storage_cmd :
#ifdef UI_NETWORK
        ota_installing(a->network.update) || backup_locked(a->network.backup) ||
#endif
        factory_busy(a))) return;
    media_job_t job;
    if (!worker_ready) {
        if (a->storage_cmd) app_notice(a,TR("存储缓冲区不可用","No storage buffer"));
#ifdef ESP_PLATFORM
        if (a->storage_cmd==SHARE_JOB) a->share=(share_ui_t){0};
#endif
        if (a->storage_cmd==FORMAT_JOB) a->page=STORAGE;
        a->storage_cmd=0;
        return;
    }
#ifdef ESP_PLATFORM
    if (a->busy && a->share.view.phase!=SHARE_IDLE) {
        if (!a->touch || a->page!=CARD_SHARE || a->network.link!=WIFI_CONNECTED) a->share.stop=true;
        card_ftp_poll(&a->share,&a->dirty);
    }
#endif
    bool checking=a->card_check;
    if (media_port_collect(&job,a->now)) completed(a,&job);
    if (checking && a->storage_cmd) pending_card_action(a,visible);
    if (a->recording) {
        publish_view(a);
        if (a->tick!=(a->now-a->started)/500) {
            a->tick=(a->now-a->started)/500;
            a->dirty=true;
        }
        a->written=written;
        if (a->dropped!=dropped) { a->dropped=dropped; app_notice(a,TR("存储卡慢 录像丢帧","Slow SD. Frames lost")); }
        if (!a->touch || !a->mounted || failures) a->stop_pending=true;
        if (a->stop_pending && !a->busy) a->storage_cmd=STOP_VIDEO;
    }
    if (a->busy) return;
    if (app_playback_due(a)) {
        a->wanted=a->index+1;
        a->storage_cmd=FRAME_LOAD;
    }
    if (a->idle!=SCREEN_STANDBY && !a->storage_cmd && a->mounted && !a->recording &&
        !a->playing && !a->held && a->now-a->checked>=3000) {
        a->checked=a->now;
        a->storage_cmd=CHECK_CARD;
    }
    if (!a->storage_cmd) return;
    job=(media_job_t){.cmd=a->storage_cmd,.id=a->chosen.id,.album=a->album,
                .video=a->chosen.video,.index=a->wanted,.length=a->length,
                .duration=a->duration,.target=a->target_ms,.seek=a->seek};
    job.reverse=job.cmd==FRAME_LOAD && !a->playing && a->wanted<a->index;
    job.while_playing=job.cmd==FRAME_LOAD && a->playing;
    a->seek=false;
    a->storage_cmd=0;
    if (job.cmd==EXPORT) {
        // A failed playback read may have replaced the worker's scratch sample.
        // Always export the last successful frame still on screen.
        sample_encode(&photo,a,&loaded,a->play_ms);
    }
    if (job.cmd==TREND_EXPORT) {
        job.trend=a->trend;
        job.trend_source=app_trend_source(a);
        app_notice(a,TR("正在导出","Exporting"));
    }
    if (job.cmd==COMPARE_EXPORT) {
        job.comparison=thermal_compare(a->reviewing ? &loaded : visible,a->compare_points);
        app_notice(a,TR("正在导出","Exporting"));
    }
    if (job.cmd==PHOTO) {
        job.save_thm=a->save_thm;
        if (!a->photo_staged) stage_photo(a,visible);
        a->photo_staged=false;
    }
    if (job.cmd==REMOUNT) job.album.page=0;
    if (job.cmd==RECORD) { publish_view(a); app_notice(a,TR("正在开始录像","Starting video")); }
    if (job.cmd==STOP_VIDEO) {
        halt_producer();
        app_notice(a,TR("正在结束录像","Finishing video"));
    }
#ifdef ESP_PLATFORM
    if (job.cmd==SHARE_JOB) card_ftp_prepare();
#endif
    a->busy=true;
    a->card_check=job.cmd==CHECK_CARD;
    a->check_drawn=false;
    if (job.cmd!=FRAME_LOAD && job.cmd!=CHECK_CARD) a->dirty=true;
    if (!media_port_submit(&job)) {
#ifdef ESP_PLATFORM
        if (job.cmd==SHARE_JOB) a->share=(share_ui_t){0};
#endif
        if (job.cmd==FORMAT_JOB) a->page=STORAGE;
        if (job.cmd==RECORD) a->starting=false;
        a->busy=a->card_check=false;
        app_notice(a,TR("存储任务繁忙 请重试","SD busy. Retry"));
    }
}
