#include "language.h"
#include "ui.h"
#include <stddef.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const setting_t settings[OPT_COUNT]={
    [LIGHT]={TR("屏幕亮度","Brightness"),{{"50%",NULL,50},{"75%",NULL,75},{"100%",NULL,100}}},
    [DIM_DELAY]={TR("自动调暗","Auto dim"),{{TR("关闭","Off"),NULL,0},{TR("30 秒","30 s"),NULL,30},{TR("1 分钟","1 min"),NULL,60},
                              {TR("3 分钟","3 min"),NULL,180},{TR("5 分钟","5 min"),NULL,300}}},
    [STANDBY_DELAY]={TR("自动待机","Auto sleep"),{{TR("关闭","Off"),NULL,0},{TR("3 分钟","3 min"),NULL,180},{TR("5 分钟","5 min"),NULL,300},
                                  {TR("8 分钟","8 min"),NULL,480},{TR("15 分钟","15 min"),NULL,900}}},
    [RATE]={TR("刷新档位","Frame rate"),{{"4 Hz",TR("低速","Low"),4},{"8 Hz",TR("标准","Normal"),8},{"16 Hz",TR("实验档","Test"),16}}},
    [MIRROR]={TR("左右镜像","Mirror"),{{TR("关闭","Off"),NULL,0},{TR("开启","On"),NULL,1}}},
    [ROTATE]={TR("屏幕旋转","Rotation"),{{"0°",NULL,0},{"180°",NULL,1}}},
    [SAVE_THM]={TR("照片格式","Photo type"),{{"BMP + THM",TR("保存图片和温度，支持复测","Image + data for review"),1},
                               {TR("仅 BMP","BMP only"),TR("只保存图片，无法复测","Image only, no readings"),0}}},
    [DEBUG_MODE]={TR("串口输出日志","Serial log"),{{TR("关闭","Off"),NULL,0},{TR("开启","On"),NULL,1}}},
    [REFRESH_MODE]={TR("刷屏模式","Redraw"),{{TR("全屏刷新","Full"),TR("每次重绘传输整屏","Send full screen"),0},{TR("局部刷新","Partial"),TR("传输主屏变化区域","Send changed areas"),1}}}
};

static page_t option_page(option_t option)
{
    switch (option) {
        case LIGHT: case ROTATE: case DIM_DELAY: case STANDBY_DELAY: return SCREEN_SETTINGS;
        case RATE: case SAVE_THM: return THERMAL_SETTINGS;
        case DEBUG_MODE: return MAINTENANCE;
        case MARKERS: return MEASURE;
        default: return DISPLAY;
    }
}

idle_prefs_t idle_defaults(void)
{
    return (idle_prefs_t){.dim_s=180,.standby_s=480};
}

static int choice_index(option_t key,int value)
{
    for (int i=0;i<MAX_CHOICES;++i) {
        const choice_t *c=&settings[key].choices[i];
        if (c->label && c->value==value) return i;
    }
    return -1;
}

bool idle_valid(idle_prefs_t p)
{
    return choice_index(DIM_DELAY,p.dim_s)>=0 && choice_index(STANDBY_DELAY,p.standby_s)>=0;
}

int setting_index(const app_t *a,option_t key,bool draft)
{
    const prefs_t *p=draft ? &a->draft : &a->prefs;
    int value;
    switch (key) {
        case LIGHT: value=p->light; break;
        case DIM_DELAY: value=draft ? a->draft_timers.dim_s : a->timers.dim_s; break;
        case STANDBY_DELAY: value=draft ? a->draft_timers.standby_s : a->timers.standby_s; break;
        case RATE: value=draft ? a->target_hz : a->hz; break;
        case MIRROR: value=p->mirror; break;
        case ROTATE: value=p->rotate; break;
        case SAVE_THM: value=draft ? a->draft_thm : a->save_thm; break;
        case DEBUG_MODE: value=draft ? a->draft_debug : a->debug_mode; break;
        case REFRESH_MODE: value=draft ? a->draft_partial_refresh : a->partial_refresh; break;
        default: return -1;
    }
    return choice_index(key,value); // A probe can also boot at its original 2 Hz.
}

static void choose(app_t *a,int index)
{
    if (!choice_editor(a) || a->reviewing) return;
    const choice_t *c=&settings[a->option].choices[index];
    if (!c->label) return;
    switch (a->option) {
        case LIGHT: a->draft.light=c->value; break;
        case DIM_DELAY: a->draft_timers.dim_s=c->value; break;
        case STANDBY_DELAY: a->draft_timers.standby_s=c->value; break;
        case RATE: a->target_hz=c->value; break;
        case MIRROR: a->draft.mirror=c->value; break;
        case ROTATE: a->draft.rotate=c->value; break;
        case SAVE_THM: a->draft_thm=c->value; break;
        case DEBUG_MODE: a->draft_debug=c->value; break;
        case REFRESH_MODE: a->draft_partial_refresh=c->value; break;
        default: break;
    }
}

prefs_t defaults(void)
{
    return (prefs_t){.low=20,.high=50,.light=100};
}

bool prefs_valid(const prefs_t *p)
{
    return (unsigned)p->color<5 && (unsigned)p->range<3 && p->low>=-45 &&
           p->high<=265 && p->low<p->high && (unsigned)p->smooth<=1 &&
           (p->light==50 || p->light==75 || p->light==100) &&
           (unsigned)p->mirror<=1 && (unsigned)p->rotate<=1 && (unsigned)p->markers<3 &&
           (p->iso==0 || (p->iso>=5 && p->iso<=260 && p->iso%5==0));
}

void app_notice(app_t *a,const char *msg)
{
    a->notice=msg;
    a->until=a->now+1750;
    a->dirty=true;
}

void app_applied(app_t *a,bool success)
{
    a->apply=a->waiting=false;
    if (success) {
        a->prefs=a->draft;
        a->save_thm=a->draft_thm;
        a->debug_mode=a->draft_debug;
        a->partial_refresh=a->draft_partial_refresh;
        a->timers=a->draft_timers;
        a->flip=a->prefs.mirror;
        if (a->resetting) {
            a->spot=a->corner=-1;
            a->bar=false;
        }
        if (choice_editor(a)) {
            a->page=a->parent;
            a->notice=NULL;
            a->dirty=true;
        } else {
            a->page=HOME;
            app_notice(a,a->resetting ? TR("热像设置已重置","Thermal settings reset") : TR("设置已保存","Settings saved"));
        }
    } else app_notice(a,TR("设置失败 请检查设备","Check device settings"));
    a->resetting=false;
}

void app_cal_saved(app_t *a, bool ok)
{
    a->cal_save=false;
    if (ok) {
        a->mapping=a->cal.candidate;
        a->page=MAINTENANCE;
    }
    app_notice(a,ok ? TR("触摸校准已保存","Calibration saved") : TR("保存失败 请重试","Save failed. Try again"));
}

bool app_factory_ready(const app_t *a)
{
#ifdef UI_NETWORK
    if (ota_installing(a->network.update) || backup_locked(a->network.backup)) return false;
#endif
    return a->touch && !factory_busy(a) && !a->recording && !a->starting && !a->stop_pending &&
        !a->reviewing && !a->busy && !a->storage_cmd && !a->apply && !a->waiting && !a->cal_save;
}

void app_factory_finished(app_t *a,bool ok)
{
    a->factory=ok ? FACTORY_IDLE : FACTORY_FAILED;
    a->page=ok ? (a->touch ? LAUNCHER : HOME) : FACTORY_SETTINGS;
    a->pressed=NONE;
    a->count=0;
    if (ok) {
        a->prefs=a->draft=defaults();
        a->save_thm=a->draft_thm=true;
        a->debug_mode=a->draft_debug=false;
        a->partial_refresh=a->draft_partial_refresh=false;
        a->timers=a->draft_timers=idle_defaults();
        a->mapping=(touch_map_t){0};
        a->cal=(calibration_t){0};
        a->watch_threshold=a->draft_watch_threshold=WATCH_DEFAULT_C;
        a->watch=(hot_monitor_t){0};
        a->spot=a->corner=a->second=a->selected=-1;
        a->flip=0;
        a->full=a->frozen=a->bar=false;
        app_activity(a);
    }
    app_notice(a,ok ? TR("已恢复出厂设置","Factory reset done") : TR("恢复未完成 请重试","Reset failed. Retry"));
}

static void adjust(app_t *a,int d)
{
    prefs_t *p=&a->draft;
    switch (a->option) {
        case MARKERS: p->markers=(p->markers+d+3)%3; break;
        case ISO:
            if (!p->iso) p->iso=d>0?30:260;
            else p->iso=(p->iso+5*d+265)%265;
            break;
        case PALETTE: p->color=(p->color+d+5)%5; break;
        case RANGE:
            p->range=(p->range+d+3)%3;
            if (p->range==1) { p->low=a->low; p->high=a->high; }
            break;
        case SMOOTH: p->smooth^=1; break;
        default: break;
    }
}

void app_init(app_t *a)
{
    *a = (app_t){.page=LAUNCHER, .prefs=defaults(), .save_thm=true, .draft_thm=true,
#ifdef UI_NETWORK
                 .network_parent=SETTINGS, // Boot self-test has no originating page.
#endif
                 .timers=idle_defaults(), .draft_timers=idle_defaults(),
                 .watch_threshold=WATCH_DEFAULT_C, .draft_watch_threshold=WATCH_DEFAULT_C,
                 .spot=-1, .corner=-1, .selected=-1, .second=-1, .fps10=-1, .dirty=true};
}

void app_activity(app_t *a)
{
    a->last_activity=a->now;
    if (a->idle!=SCREEN_AWAKE) {
        a->idle=SCREEN_AWAKE;
        a->dirty=true;
    }
}

int app_backlight(const app_t *a)
{
    if (a->idle==SCREEN_STANDBY) return 0;
    if (a->idle==SCREEN_DIMMED) return DIM_PERCENT;
    return a->reviewing ? a->saved_prefs.light : a->prefs.light;
}

static bool sleep_blocked(const app_t *a)
{
    return !a->touch || a->held || a->wake_contact || a->recording || a->starting ||
           a->stop_pending || a->playing || a->page==CALIBRATE || a->cal_save ||
           hot_monitor_page(a->page) ||
#ifdef UI_NETWORK
           a->share.view.phase!=SHARE_IDLE || backup_locked(a->network.backup) ||
           ota_installing(a->network.update) || a->network.update==OTA_CHECKING ||
#endif
           a->apply || a->waiting || factory_busy(a);
}

static void enter_standby(app_t *a)
{
    a->idle=SCREEN_STANDBY;
    a->charge.prompt=false;
    if (a->page==FORMAT_CHECK || a->page==FORMAT_FINAL) a->page=STORAGE;
    if (a->page==BATTERY_DIAG) *a->diag=(battery_diag_t){0};
    if (a->page==SPECTRUM && !a->sound.paused && a->sound.data)
        a->sound.data->count=a->sound.data->head=0;
    a->count=0;
    a->pressed=NONE;
    a->dirty=true;
}

static bool charge_sleep_blocked(const app_t *a)
{
    return sleep_blocked(a) || a->busy || a->storage_cmd;
}

static void show_charge_prompt(app_t *a,bool show)
{
    a->charge.prompt=show;
    a->count=0;
    a->pressed=NONE;
    a->dirty=true;
}

static bool battery_changed_on_screen(const app_t *a,battery_t before,battery_t after)
{
    if (before.mv==after.mv && before.charge==after.charge && before.usb_host==after.usb_host)
        return false;
    if (a->page==BATTERY_DIAG) return true;
    bool label=a->page==LAUNCHER || (a->page==HOME && (!a->full || !app_pick_ready(a))) ||
               (a->page==PICK && !a->reviewing && app_pick_ready(a));
    if (!label) return false;
    if (before.usb_host!=after.usb_host || (before.charge==CHARGE_ACTIVE)!=(after.charge==CHARGE_ACTIVE))
        return true;
    return after.charge!=CHARGE_ACTIVE && ((before.mv+5)/10!=(after.mv+5)/10 ||
                                          battery_percent(before)!=battery_percent(after));
}

void app_battery(app_t *a,battery_t battery)
{
    enum { USB_GRACE_MS=2000 };
    battery_t previous=a->battery;
    a->battery=battery;
    if (battery_changed_on_screen(a,previous,battery)) a->dirty=true;

    if (battery.charge!=CHARGE_ACTIVE) {
        if (a->charge.prompt) show_charge_prompt(a,false);
        if (battery.charge==CHARGE_IDLE) {
            a->charge.handled=false;
            a->charge.after_sleep=false;
        }
        return;
    }
    if (previous.charge!=CHARGE_ACTIVE) a->charge.since=a->now;
    // A USB host remains associated with this charge even if the bus suspends.
    if (battery.usb_host || a->charge.after_sleep) {
        a->charge.handled=true;
        a->charge.after_sleep=false;
        if (a->charge.prompt) show_charge_prompt(a,false);
    }
    if (a->charge.handled || a->idle==SCREEN_STANDBY || charge_sleep_blocked(a) ||
        a->now-a->charge.since<USB_GRACE_MS) return;
    a->charge.handled=true;
    app_activity(a);
    show_charge_prompt(a,true);
}

void app_idle_tick(app_t *a)
{
    // Only input and protected operations restart the clock. Periodic card
    // checks, frame arrivals and redraws are not user activity.
    if (sleep_blocked(a)) {
        app_activity(a);
        return;
    }
    if (a->idle==SCREEN_STANDBY || a->busy || a->storage_cmd) return;
    uint32_t elapsed=a->now-a->last_activity;
    if (a->timers.standby_s && elapsed>=1000u*a->timers.standby_s) {
        enter_standby(a);
        return;
    }
    if (!a->timers.dim_s || elapsed<1000u*a->timers.dim_s || a->idle==SCREEN_DIMMED)
        return;
    a->idle=SCREEN_DIMMED;
    a->count=0;
    a->pressed=NONE;
    a->dirty=true;
}

void app_probe_ready(app_t *a,bool ready)
{
    if (!ready && a->recording) a->stop_pending=true;
    if (a->live_missing==!ready) return;
    a->live_missing=!ready;
    if (a->page==HOME && !a->frozen && !a->reviewing) {
        a->count=0;
        a->pressed=NONE;
        a->recover_hz=0;
        a->dirty=true;
    }
    if ((a->page==PICK || a->page==COMPARE) && !a->frozen && !a->reviewing) {
        if (!ready) a->pressed=NONE;
        a->dirty=true;
    }
}

void app_trend_tick(app_t *a,const thermal_t *frame,uint32_t seq)
{
    trend_t *t=&a->trend;
    if (a->page!=TEMP_TREND || !trend_due(t,a->now,TREND_INTERVAL_MS)) return;
    int value=INVALID_TENTHS;
    if (frame && (!t->count || seq!=a->trend_seq)) {
        a->trend_seq=seq;
        trend_source_t source=app_trend_source(a);
        if (source==TREND_PEAK) {
            if (frame->peak_index>=0 && !frame->overrange_count) value=thermal_tenths(frame->peak);
        } else if (source==TREND_REGION) {
            region_t region=thermal_region(frame,a->spot,a->corner);
            if (!region.overrange) value=region.mean;
        }
        else value=thermal_point(frame,a->spot);
    }
    trend_push(t,a->now,TREND_INTERVAL_MS,value);
    a->dirty=true;
}

void app_watch_tick(app_t *a,const thermal_t *frame,uint32_t seq,uint32_t captured_at)
{
    if (!hot_monitor_page(a->page)) return;
    // A newly opened page can receive a frame that predates this session.
    if (a->now-captured_at>=WATCH_STALE_MS) frame=NULL;
    if (hot_monitor_update(&a->watch,frame,seq,captured_at,a->watch_threshold))
        a->dirty=true;
}

void app_watch_saved(app_t *a,bool ok)
{
    a->watch_save=false;
    if (ok) {
        a->watch_threshold=a->draft_watch_threshold;
        a->watch.alerted=a->watch.pending=false;
        if (a->page==WATCH_SETTINGS) a->page=HOT_MONITOR;
    } else app_notice(a,TR("阈值保存失败","Limit save failed"));
    a->dirty=true;
}

instrument_mode_t app_instrument_mode(const app_t *a)
{
    if (a->recording || a->starting || a->stop_pending) return THERMAL_MODE;
#ifdef UI_NETWORK
    if (ota_pauses_capture(a->network.update)) return PAUSED_MODE;
    if (a->network.update==OTA_SELF_TEST) return THERMAL_MODE;
#endif
    // Only live thermal pages need the array. Archive editors share page IDs.
    if (a->idle==SCREEN_STANDBY || a->reviewing) return PAUSED_MODE;
    if (a->factory==FACTORY_BOOT) return THERMAL_MODE;
    if (a->page==SPECTRUM && a->touch)
        return a->sound.paused || a->sound.error ? PAUSED_MODE : AUDIO_MODE;
    page_t page=a->page==EDIT ? a->parent : a->page;
    switch (page) {
        case HOME: case THERMAL_SETTINGS: case RESET_CHECK: case DISPLAY:
        case MEASURE: case PICK: case COMPARE: case TEMP_TREND:
        case HOT_MONITOR: case WATCH_SETTINGS: return THERMAL_MODE;
        default: return PAUSED_MODE;
    }
}

static int heatmap_pixel_at(int x,int y,int flip,int scale,int top)
{
    if (x<0 || x>=COLS*scale || y<top || y>=top+ROWS*scale) return -1;
    int col=x/scale, row=(y-top)/scale;
    return (flip&1 ? COLS-1-col : col) + (flip&2 ? ROWS-1-row : row)*COLS;
}

int pixel_at(int x,int y,int flip)
{
    return heatmap_pixel_at(x,y,flip,HEATMAP_SCALE,HEATMAP_TOP);
}

void review_leave(app_t *a)
{
    if (!a->reviewing) return;
    a->prefs=a->saved_prefs;
    a->flip=a->prefs.mirror;
    a->spot=a->saved_spot;
    a->corner=a->saved_corner;
    a->reviewing=a->video=a->playing=false;
    a->preview=NULL;
    a->page=ALBUM;
    a->bar=false;
    a->dirty=true;
}

static void sound_action(app_t *a, int action, int x)
{
    sound_t *v=&a->sound;
    if (action==BACK) {
        a->page=LAUNCHER;
        return;
    }
    if (v->error) {
        if (action==SOUND_RETRY) v->error=NULL;
        return;
    }
    if (action==SOUND_PICK) v->choosing=!v->choosing;
    else if (v->choosing) {
        if (action>=SOUND_RANGE && action<SOUND_RANGE+5) {
            v->span=action-SOUND_RANGE;
            if (v->cursor>sound_end(v)) v->cursor=-1;
            v->choosing=false;
        }
    } else if (action==SOUND_VIEW) v->water=!v->water;
    else if (action==SOUND_PAUSE) v->paused=!v->paused;
    else if (action==SOUND_CURSOR && v->data && v->data->count)
        v->cursor=sound_bin(v,x);
    else if (action==SOUND_MARK) {
        if (v->cursor>=0) v->cursor=-1;
        else if (v->water) v->four_seconds=!v->four_seconds;
        else {
            v->hold=!v->hold;
            if (v->data) v->data->peak=v->data->live;
        }
    }
}

static uint32_t playback_delay(const app_t *a)
{
    if (a->playback_speed==PLAYBACK_FAST) return (a->delay_ms+1)/2;
    if (a->playback_speed==PLAYBACK_SLOW) return a->delay_ms*2;
    return a->delay_ms;
}

void app_playback_frame(app_t *a,uint32_t delay,bool opening)
{
    a->delay_ms=delay;
    if (opening) {
        a->playback_speed=PLAYBACK_NORMAL;
        a->playing=a->touch;
    }
    if (a->index+1>=a->length) a->playing=false;
    uint32_t interval=playback_delay(a);
    // Keep the recorded timing after small read delays. Rebase after a stall
    // that already consumed the next frame's entire display interval.
    if (opening || !a->playing || !a->index || (int32_t)(a->now-(a->due+interval))>=0)
        a->due=a->now;
    a->due+=interval;
}

static void playback_change_speed(app_t *a)
{
    uint32_t delay=playback_delay(a);
    int32_t remaining=(int32_t)(a->due-a->now);
    a->playback_speed=(a->playback_speed+1)%PLAYBACK_SPEED_COUNT;
    if (a->playing && remaining>0 && delay)
        a->due=a->now+((uint64_t)remaining*playback_delay(a)+delay-1)/delay;
}

static uint32_t timeline_target(uint32_t duration,int x,int left,int width)
{
    int offset=x-left;
    if (offset<0) offset=0;
    if (offset>=width) offset=width-1;
    return (uint64_t)duration*offset/(width-1);
}

static uint32_t playback_target(const app_t *a,int action,int x)
{
    if (action==PLAY_SEEK) return timeline_target(a->duration,x,PLAYER_TRACK_X,PLAYER_TRACK_W);
    uint32_t position=a->play_ms<a->duration ? a->play_ms : a->duration;
    if (action==JUMP_BACK) return position>5000 ? position-5000 : 0;
    return a->duration-position>5000 ? position+5000 : a->duration;
}

static void watch_action(app_t *a,int action)
{
    if (a->page==HOT_MONITOR) {
        if (action==BACK) a->page=MEASURE;
        if (action==WATCH_RESET) {
            a->watch.have_peak=a->watch.ready && a->watch.have_current;
            a->watch.peak_overrange=a->watch.ready && a->watch.current_overrange;
            a->watch.peak=a->watch.current;
        }
        if (action==WATCH_EDIT) {
            a->draft_watch_threshold=a->watch_threshold;
            a->page=WATCH_SETTINGS;
        }
        return;
    }
    int step;
    switch (action) {
        case BACK: a->page=HOT_MONITOR; return;
        case WATCH_SAVE:
            if (a->draft_watch_threshold==a->watch_threshold) a->page=HOT_MONITOR;
            else a->watch_save=true;
            return;
        case WATCH_MINUS_FIVE: step=-5; break;
        case LESS: step=-1; break;
        case MORE: step=1; break;
        case WATCH_PLUS_FIVE: step=5; break;
        default: return;
    }
    int threshold=a->draft_watch_threshold+step;
    if (threshold<WATCH_MIN_C) threshold=WATCH_MIN_C;
    if (threshold>THERMAL_MAX_C) threshold=THERMAL_MAX_C;
    a->draft_watch_threshold=threshold;
}

static void comparison_action(app_t *a,int action,int x,int y)
{
    // Keep the points intact until the next storage poll snapshots the request.
    if (a->storage_cmd==COMPARE_EXPORT) return;
    switch (action) {
        case BACK:
            a->page=a->reviewing ? REVIEW_TOOLS : MEASURE;
            break;
        case COMPARE_A: case COMPARE_B:
            a->compare_target_b=action==COMPARE_B;
            break;
        case SELECT: {
            if (!app_pick_ready(a)) break;
            int pixel=heatmap_pixel_at(x,y,a->flip,COMPACT_HEATMAP_SCALE,COMPARE_TOP);
            if (pixel<0) break;
            bool target=a->compare_target_b;
            a->compare_points[target]=pixel;
            if (a->compare_points[!target]<0) a->compare_target_b=!target;
            break;
        }
        case COMPARE_SWAP: {
            if (!app_comparison_ready(a)) break;
            int16_t first=a->compare_points[0];
            a->compare_points[0]=a->compare_points[1];
            a->compare_points[1]=first;
            break;
        }
        case FREEZE:
            if (!a->reviewing && app_pick_ready(a)) a->frozen=!a->frozen;
            break;
        case COMPARE_EXPORT:
            if (app_comparison_export_ready(a)) a->storage_cmd=COMPARE_EXPORT;
            break;
        default: break;
    }
}

void app_action(app_t *a, int action, int x, int y)
{
    a->dirty = true;
    if (a->charge.prompt) {
        if (action==CHARGE_CONTINUE) show_charge_prompt(a,false);
        if (action==CHARGE_SLEEP && !charge_sleep_blocked(a)) enter_standby(a);
        return;
    }
    if (a->waiting || a->apply || a->cal_save || a->watch_save || factory_busy(a)) return;
    // Enforce the recording lock independently of the rendered hit targets.
    if (a->starting || a->stop_pending) return;
    if (!app_card_slot_free(a) && a->page==ALBUM && action!=BACK) return;
    if (a->recording) {
        if (action==TOGGLE && a->full) a->bar=!a->bar;
        if (action==STOP_VIDEO && (!a->full || a->bar)) {
            a->stop_pending=true;
            a->bar=false;
        }
        return;
    }
    a->notice=NULL;
#ifdef UI_NETWORK
    if (a->page==BACKUP_STATUS) { network_action(a,action); return; }
    if (a->share.view.phase!=SHARE_IDLE) {
        if (action==BACK || action==SHARE_CLOSE) a->share.stop=true;
        if (action==SHARE_ALLOW && a->share.view.phase==SHARE_PAIR)
            a->share.accept=true;
        return;
    }
    if (action==SHARE_OPEN && (a->page==LAUNCHER || a->page==STORAGE) && !a->reviewing &&
        !ota_installing(a->network.update)) {
        a->share_parent=a->page;
        a->page=CARD_SHARE;
        return;
    }
    if (a->page==CARD_SHARE) {
        if (action==BACK) a->page=a->share_parent;
        else if (action==SHARE_WIFI) { a->network_parent=CARD_SHARE; a->page=NETWORK_SETTINGS; }
        else if (action==SHARE_START && a->touch && a->mounted && !a->playing && !a->busy &&
                 !a->storage_cmd && a->network.link==WIFI_CONNECTED && !a->network.request &&
                 a->network.update!=OTA_CHECKING && !ota_installing(a->network.update)) {
            a->share=(share_ui_t){.view.phase=SHARE_STARTING,.changed=a->now};
#ifndef __wasm__
            a->storage_cmd=SHARE_JOB;
#endif
        }
        return;
    }
    if (network_action(a,action)) return;
#endif
    if (a->page==FORMAT_BUSY) return;
    if (action==FORMAT_OPEN || a->page==FORMAT_CHECK || a->page==FORMAT_FINAL) {
        if (action==BACK) { a->page=STORAGE; return; }
        if (!a->mounted || !a->touch || a->busy || a->storage_cmd || a->reviewing || a->playing) return;
#ifdef UI_NETWORK
        if (ota_installing(a->network.update) || a->network.update==OTA_CHECKING) return;
#endif
        if (action==FORMAT_OPEN && a->page==STORAGE) a->page=FORMAT_CHECK;
        else if (action==FORMAT_NEXT && a->page==FORMAT_CHECK) a->page=FORMAT_FINAL;
        else if (action==FORMAT_CONFIRM && a->page==FORMAT_FINAL) {
            a->page=FORMAT_BUSY;
            a->storage_cmd=FORMAT_JOB;
        }
        return;
    }
    if (a->page==RESET_CHECK && action!=BACK && action!=RESET_PREFS) return;
    if (a->page==FACTORY_SETTINGS) {
        if (action==BACK) a->page=MAINTENANCE;
        if (action==FACTORY_CONFIRM && app_factory_ready(a)) a->factory=FACTORY_REQUESTED;
        return;
    }
    if (a->page==BATTERY_DIAG) {
        if (action==DIAG_RESET || action==BACK) *a->diag=(battery_diag_t){0};
        if (action==BACK) a->page=SETTINGS;
        return;
    }
    if (a->page==TEMP_TREND) {
        if (action==TREND_SOURCE) a->trend_peak=!a->trend_peak;
        if (action==TREND_SOURCE || action==TREND_RESET) {
            a->trend=(trend_t){0};
            a->trend_seq=0;
        }
        if (action==TREND_EXPORT && a->mounted && !a->busy && !a->storage_cmd &&
            trend_bounds(&a->trend,NULL,NULL)) a->storage_cmd=TREND_EXPORT;
        if (action==BACK) a->page=MEASURE;
        return;
    }
    if (hot_monitor_page(a->page)) {
        watch_action(a,action);
        return;
    }
    if (a->page==COMPARE) {
        comparison_action(a,action,x,y);
        return;
    }
    if (action==DIAG_OPEN) {
        if (a->page==SETTINGS && a->touch && !a->reviewing) {
            // Only the LCD task needs this buffer. Keep it out of archive copies.
            static battery_diag_t history;
            history=(battery_diag_t){0};
            a->diag=&history;
            a->page=BATTERY_DIAG;
        }
        return;
    }
    if (a->page==SPECTRUM) {
        sound_action(a,action,x);
        return;
    }
    if (action==SOUND_OPEN) {
        if (a->page==LAUNCHER && a->touch && !a->reviewing) {
            a->sound=(sound_t){.span=2,.cursor=-1}; // 0-2 kHz
            a->page=SPECTRUM;
        }
        return;
    }
    if (action>=ALBUM_FILTER_ALL && action<=ALBUM_FILTER_VIDEOS) {
        album_filter_t filter=(album_filter_t)(action-ALBUM_FILTER_ALL);
        if (a->page==ALBUM && a->mounted && app_card_slot_free(a) && a->album.filter!=filter) {
            a->album=(album_t){.filter=filter};
            a->storage_cmd=LIST;
        }
        return;
    }
    if (action>=ITEM_BASE && action<ITEM_BASE+PAGE_SIZE) {
        entry_t entry=a->album.files[action-ITEM_BASE];
        if (a->page==ALBUM && app_card_slot_free(a) && a->mounted && entry.id) {
            a->chosen=entry;
            a->storage_cmd=ITEM_BASE;
        }
        return;
    }
    if (action>=CHOICE_BASE && action<CHOICE_BASE+MAX_CHOICES) {
        choose(a,action-CHOICE_BASE);
        return;
    }
    if (action>=EDIT_BASE && action<EDIT_BASE+OPT_COUNT) {
        option_t key=(option_t)(action-EDIT_BASE);
        if (a->reviewing) {
            if ((a->page!=REVIEW && a->page!=REVIEW_TOOLS) || (key!=PALETTE && key!=RANGE)) return;
        } else if (a->page!=option_page(key)) return;
        a->option=key;
        a->draft=a->prefs;
        a->draft_thm=a->save_thm;
        a->draft_debug=a->debug_mode;
        a->draft_partial_refresh=a->partial_refresh;
        a->draft_timers=a->timers;
        a->target_hz=a->hz;
        a->parent=a->page;
        a->page=EDIT;
        return;
    }
    switch (action) {
        case PAGE_BASE+ALBUM:
            if (a->page==LAUNCHER && app_card_slot_free(a)) {
                a->album=(album_t){.filter=a->album.filter};
                a->page=ALBUM;
                if (a->mounted) a->storage_cmd=LIST;
            }
            break;
        case TREND_OPEN:
            if (a->page==MEASURE && !a->reviewing) {
                a->trend=(trend_t){0};
                a->trend_seq=0;
                a->trend_peak=false;
                a->page=TEMP_TREND;
            }
            break;
        case WATCH_OPEN:
            if (a->page==MEASURE && a->touch && !a->reviewing) {
                a->watch=(hot_monitor_t){0};
                a->page=HOT_MONITOR;
            }
            break;
        case COMPARE_OPEN:
            if (a->touch && (a->page==MEASURE || (a->page==REVIEW_TOOLS && a->reviewing))) {
                a->compare_points[0]=a->compare_points[1]=-1;
                a->compare_target_b=false;
                a->page=COMPARE;
            }
            break;
        case RECORD:
            if (!app_card_slot_free(a) || !a->mounted || a->reviewing || a->live_missing) break;
            a->storage_cmd=RECORD;
            a->starting=true;
            a->bar=false;
            a->page=HOME;
            break;
        case PLAY:
            if (a->page!=PLAYER || (!a->playing && !app_playback_ready(a))) break;
            a->playing=!a->playing;
            a->due=a->now+playback_delay(a);
            if (a->playing && a->index+1>=a->length) {
                a->wanted=0;
                a->storage_cmd=FRAME_LOAD;
            }
            break;
        case PLAY_SPEED:
            if (a->page==PLAYER && a->mounted && a->length>1) playback_change_speed(a);
            break;
        case STEP_NEXT: case STEP_BACK: case JUMP_NEXT: case JUMP_BACK: case PLAY_SEEK: {
            if (!app_playback_ready(a)) break;
            bool seek=action==JUMP_NEXT || action==JUMP_BACK || action==PLAY_SEEK;
            if (seek && !a->duration) break;
            if (action==STEP_NEXT && a->index+1>=a->length) break;
            if (action==STEP_BACK && !a->index) break;
            a->playing=false;
            a->seek=seek;
            if (seek) a->target_ms=playback_target(a,action,x);
            a->wanted=a->index;
            if (action==STEP_NEXT) ++a->wanted;
            if (action==STEP_BACK) --a->wanted;
            a->storage_cmd=FRAME_LOAD;
            break;
        }
        case RECHECK: if (a->page==PLAYER && !a->busy && !a->storage_cmd && !a->playing) a->page=REVIEW; break;
        case TOOLS: a->page=REVIEW_TOOLS; break;
        case PHOTO:
            if (!a->mounted || !app_card_slot_free(a) || a->reviewing || !app_pick_ready(a)) break;
            a->storage_cmd=PHOTO;
            if (a->page!=HOME || !a->full) a->bar=false;
            a->page=HOME;
            break;
        case EJECT:
            if (!a->busy) a->storage_cmd=EJECT;
            break;
        case EXPORT: case REMOUNT:
            if (!a->busy) a->storage_cmd=action;
            break;
        case NEXT_PAGE: case PREV_PAGE:
            if (a->page!=ALBUM || !app_card_slot_free(a) || !a->mounted) break;
            if (action==PREV_PAGE && a->album.page) --a->album.page;
            else if (action==NEXT_PAGE && a->album.page+1<album_pages(&a->album)) ++a->album.page;
            else break;
            memset(a->album.files,0,sizeof a->album.files);
            a->storage_cmd=LIST;
            break;
        case MAINTENANCE_OPEN: if (a->page==SETTINGS) a->page=MAINTENANCE; break;
        case RESET_OPEN: if (a->page==THERMAL_SETTINGS) a->page=RESET_CHECK; break;
        case SHOW_INFO: if (a->page==MAINTENANCE) a->page=INFO; break;
        case SHUTDOWN:
            if (a->page==LAUNCHER && !sleep_blocked(a)) enter_standby(a);
            break;
        case FACTORY_OPEN:
            if (a->page==MAINTENANCE && a->touch && !a->reviewing) a->page=FACTORY_SETTINGS;
            break;
        case CAL_START:
            if ((a->page==MAINTENANCE || a->page==CALIBRATE) && a->touch && !a->reviewing) {
                a->cal=(calibration_t){0};
                a->page=CALIBRATE;
            }
            break;
        case CAL_POINT:
            if (a->page==CALIBRATE)
                cal_sample(&a->cal,(touch_point_t){x,y},a->prefs.rotate);
            break;
        case CAL_RESET:
            if (a->page==CALIBRATE) a->cal=(calibration_t){.step=CAL_CLEAR};
            break;
        case CAL_SAVE:
            if (a->page==CALIBRATE && (a->cal.step==CAL_REVIEW || a->cal.step==CAL_CLEAR))
                a->cal_save=true;
            break;
        case RECOVER_RATE:
            if (a->page!=HOME || a->frozen || a->reviewing || !a->recover_hz ||
                a->recover_hz==a->hz) break;
            a->draft=a->prefs;
            a->draft_thm=a->save_thm;
            a->draft_debug=a->debug_mode;
            a->draft_partial_refresh=a->partial_refresh;
            a->draft_timers=a->timers;
            a->target_hz=a->recover_hz;
            a->bar=false;
            a->apply=true;
            break;
        case RESET_PREFS:
            if (a->page!=RESET_CHECK || a->reviewing) break;
            a->draft=defaults();
            a->draft.light=a->prefs.light;
            a->draft.rotate=a->prefs.rotate;
            a->draft_thm=true;
            a->draft_debug=a->debug_mode;
            a->draft_partial_refresh=false;
            a->draft_timers=a->timers;
            a->target_hz=DEFAULT_REFRESH_HZ;
            a->resetting=a->apply=true;
            break;
        case APPLY:
            if (a->page==EDIT && prefs_valid(&a->draft)) {
                // The boot probe can report its rate while a system editor is open.
                // Only a rate edit may request a change on the capture queue.
                if (a->option!=RATE) a->target_hz=a->hz;
                if (choice_editor(a) && setting_index(a,a->option,true)==setting_index(a,a->option,false))
                    a->page=a->parent;
                else if (a->reviewing) { a->prefs=a->draft; a->page=REVIEW; }
                else a->apply=true;
            }
            break;
        case LESS: case MORE: adjust(a,action==MORE ? 1 : -1); break;
        case LOW_DOWN: if (a->draft.low>-40) --a->draft.low; break;
        case LOW_UP: if (a->draft.low+1<a->draft.high) ++a->draft.low; break;
        case HIGH_DOWN: if (a->draft.high-1>a->draft.low) --a->draft.high; break;
        case HIGH_UP: if (a->draft.high<260) ++a->draft.high; break;
        case OPEN:
            if (a->page==HOME && (!a->full || !app_pick_ready(a))) {
                a->page=THERMAL_SETTINGS;
                a->full=a->bar=false;
            }
            break;
        case TOGGLE: a->bar=!a->bar; break;
        case FULL: a->full=!a->full; a->bar=false; a->page=HOME; break;
        case FREEZE:
            if (!app_pick_ready(a)) break;
            a->frozen=!a->frozen;
            if (!a->full || a->page!=HOME) a->bar=false;
            a->page=HOME;
            break;
        case BACK:
            if (a->page==EDIT) a->page=a->parent;
            else if (a->page==REVIEW_TOOLS) a->page=REVIEW;
            else if (a->page==REVIEW && a->video) a->page=PLAYER;
            else if (a->page==PLAYER || a->page==REVIEW || a->page==PREVIEW) review_leave(a);
            else if (a->page==INFO || a->page==CALIBRATE) a->page=MAINTENANCE;
            else if (a->page==SCREEN_SETTINGS || a->page==STORAGE || a->page==MAINTENANCE) a->page=SETTINGS;
            else if (a->page==MEASURE || a->page==DISPLAY || a->page==RESET_CHECK) a->page=THERMAL_SETTINGS;
            else if (a->page==THERMAL_SETTINGS) a->page=HOME;
            else {
                a->page=LAUNCHER;
                a->full=a->frozen=false;
            }
            a->bar=false;
            break;
        case CENTER: a->spot=a->corner=-1; a->page=a->reviewing?REVIEW:HOME; break;
        case REGION: case SPOT:
            a->selecting_region=action==REGION;
            a->selected=a->second=-1;
            a->page=PICK;
            break;
        case RESELECT: a->selected=a->second=-1; break;
        case SELECT: {
            if (!app_pick_ready(a)) break;
            int pixel=pixel_at(x,y,a->flip);
            if (!a->selecting_region || a->selected<0) a->selected=pixel;
            else if (a->second<0) a->second=pixel;
            break;
        }
        case OK:
            if (!app_pick_ready(a) || a->selected<0 || (a->selecting_region && a->second<0)) return;
            a->spot=a->selected;
            a->corner=a->selecting_region ? a->second : -1;
            a->page=a->reviewing?REVIEW:HOME;
            break;
        case CANCEL_PICK: a->page=a->reviewing?REVIEW:HOME; break;
        default:
            if ((a->page==LAUNCHER && (action==PAGE_BASE+HOME || action==PAGE_BASE+SETTINGS)) ||
                (a->page==THERMAL_SETTINGS && (action==PAGE_BASE+MEASURE || action==PAGE_BASE+DISPLAY)) ||
                (a->page==SETTINGS && (action==PAGE_BASE+SCREEN_SETTINGS || action==PAGE_BASE+STORAGE)))
                a->page=(page_t)(action-PAGE_BASE);
            break;
    }
}

static int hit(const app_t *a, int x, int y)
{
    for (int i=a->count-1;i>=0;--i) {
        hit_t r=a->hits[i];
        if (x>=r.x && y>=r.y && x<r.x+r.w && y<r.y+r.h) return r.action;
    }
    return NONE;
}

void app_touch(app_t *a, touch_t e)
{
    if (e.kind==LOST || e.kind==CONNECTED || e.kind==CANCEL) {
        a->notice_contact=false;
        if (e.kind!=CANCEL || a->wake_contact) app_activity(a);
        a->wake_contact=false;
        // A slow controller may come online after the first boot probe.
        if (e.kind==CONNECTED && !a->touch && a->page==HOME && !a->recording &&
            !a->starting && !a->stop_pending && !a->waiting) {
            a->page=LAUNCHER;
            a->count=0;
        }
        if (e.kind!=CANCEL) a->touch=e.kind==CONNECTED;
        if (e.kind==LOST) {
            if (a->charge.prompt) show_charge_prompt(a,false);
            a->playing=false;
            if (a->recording) a->stop_pending=true;
#ifdef UI_NETWORK
            if (a->share.view.phase!=SHARE_IDLE) a->share.stop=true;
            memset(a->network.password,0,sizeof a->network.password);
            a->network.reveal=false;
#endif
        }
        if (e.kind==LOST && a->page!=FORMAT_BUSY && !a->reviewing && !factory_busy(a)
#ifdef UI_NETWORK
            && !ota_installing(a->network.update) && !backup_locked(a->network.backup)
#endif
        ) {
            a->page=a->recording || a->starting || a->waiting ? HOME : LAUNCHER;
            a->bar=a->full=a->frozen=false;
        }
        a->held=false;
        a->pressed=NONE;
        a->dirty=true;
        return;
    }
    if (!a->touch) return;
    // Consume the entire wake contact, including motion samples and release.
    if (e.kind==DOWN && a->idle!=SCREEN_AWAKE) a->wake_contact=true;
    if (a->wake_contact) {
        app_activity(a);
        a->count=0;
        a->pressed=NONE;
        a->held=false;
        if (e.kind==UP) { a->wake_contact=false; a->dirty=true; }
        return;
    }
    if (a->idle!=SCREEN_AWAKE) return;
    app_activity(a);
    touch_point_t raw={e.x,e.y};
    touch_point_t point=touch_correct(&a->mapping,raw);
    e.x=a->prefs.rotate ? WIDTH-1-point.x : point.x;
    e.y=a->prefs.rotate ? HEIGHT-1-point.y : point.y;
    a->contact=(touch_point_t){e.x,e.y};
    // Ignore the entire contact when a notice obscures the control.
    if (a->notice_contact || notice_covers_contact(a)) {
        if (a->pressed!=NONE) a->dirty=true;
        a->pressed=NONE;
        a->held=a->notice_contact=e.kind==DOWN;
        return;
    }
    int id=hit(a,e.x,e.y);
    if (a->page==CALIBRATE && a->cal.step<CAL_REVIEW) {
        // Recalibration samples must never include the previous correction.
        int rx=a->prefs.rotate ? WIDTH-1-raw.x : raw.x;
        int ry=a->prefs.rotate ? HEIGHT-1-raw.y : raw.y;
        if (hit(a,rx,ry)==CAL_POINT) id=CAL_POINT;
        else if (id==CAL_POINT) id=NONE;
        if (id==CAL_POINT) {
            if (!a->held) { a->cal.down=raw; a->cal.samples=0; }
            if (abs(raw.x-a->cal.down.x)>10 || abs(raw.y-a->cal.down.y)>10) {
                id=NONE;
                app_notice(a,TR("请轻点十字 不要滑动","Tap cross. Do not drag"));
            } else {
                // UP repeats the last controller sample. Do not double-weight it.
                if (e.kind==DOWN && a->cal.samples<CAL_SAMPLES)
                    a->cal.contact[a->cal.samples++]=raw;
                if (e.kind==UP && a->held && a->pressed==CAL_POINT) {
                    touch_point_t sample=cal_median(&a->cal);
                    e.x=sample.x;
                    e.y=sample.y;
                }
            }
        }
    }
    if (e.kind==DOWN) {
        if (!a->held) { a->held=true; a->pressed=id; a->dirty=true; }
        else if (id!=a->pressed && a->pressed!=NONE) { a->pressed=NONE; a->dirty=true; }
    } else if (e.kind==UP && a->held) {
        int action=a->pressed;
        a->pressed=NONE;
        a->held=false;
        a->dirty=true;
        if (action!=NONE && action==id) app_action(a,action,e.x,e.y);
        a->count=0; // Ignore queued touches until the next page has been painted.
    }
}
