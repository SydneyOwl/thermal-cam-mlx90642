// Browser-only board adapter. It feeds simulated peripherals to the firmware.
#include "archive.h"
#include "card.h"
#include "media.h"
#include "network.h"
#include "preview_version.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define API(name) __attribute__((export_name(#name))) name
static app_t a;
static uint16_t lcd[WIDTH*HEIGHT];
static thermal_t live, sampled;
static thermal_scale_t scale;
static fft_t fft;
static levels_t levels;
static spectrum_t bins;
enum { MOCK_CROSSED_FRAME=2, MOCK_STALLED=4 };
static int scene, source, probe_fault;
static unsigned frame_no, captured_at, next_frame, next_fft, wake_at, sample_no;
static double phase;
static unsigned seed=42;
static bool reduced_motion, prior_full;
static int prior_hz;
static const char *const pages[]={"主屏","热像设置","测温","热像显示","主页","相册","存储管理","系统设置",
    "选点","调整","设备信息","照片复测","复测工具","预览","录像回放","触摸校准","频谱仪","屏幕与待机","电池诊断"};
static char labels[MAX_HITS][96];

static void preview_label(int index,const char *text)
{
    if ((unsigned)index<MAX_HITS) snprintf(labels[index],sizeof labels[index],"%s",text);
}

static bool editing_setting(void)
{
    return choice_editor(&a);
}

static int hit_choice(int i)
{
    if (!editing_setting() || (unsigned)i>=(unsigned)a.count) return -1;
    int choice=a.hits[i].action-CHOICE_BASE;
    return (unsigned)choice<MAX_CHOICES ? choice : -1;
}

const char *API(hit_description)(int i)
{
    if ((unsigned)i>=(unsigned)a.count) return "";
    if (settings_page(a.page)) return setting_summary(&a,a.hits[i].action);
    int id=a.hits[i].action;
    if (id==WIFI_OPEN && a.page==NETWORK_SETTINGS) return wifi_status(a.network.link);
    int choice=hit_choice(i);
    const char *note=choice<0 ? NULL : settings[a.option].choices[choice].note;
    return note ? note : "";
}

int API(hit_selected)(int i)
{
    if (a.page==COMPARE && (unsigned)i<(unsigned)a.count) {
        int id=a.hits[i].action;
        if (id==COMPARE_A || id==COMPARE_B) return (id==COMPARE_B)==a.compare_target_b;
    }
    if (a.page==ALBUM && (unsigned)i<(unsigned)a.count) {
        int id=a.hits[i].action;
        if (id>=ALBUM_FILTER_ALL && id<=ALBUM_FILTER_VIDEOS)
            return (album_filter_t)(id-ALBUM_FILTER_ALL)==a.album.filter;
    }
    int choice=hit_choice(i);
    return choice<0 ? -1 : choice==setting_index(&a,a.option,true);
}

const char *API(hit_label)(int i)
{
    if ((unsigned)i>=(unsigned)a.count) return "";
    int id=a.hits[i].action;
    if (labels[i][0]) return labels[i];
    if (id==NET_OPEN) return "联网与更新";
    if (id==PAGE_BASE+SCREEN_SETTINGS) return "屏幕与待机";
    if (settings_page(a.page) && id>=EDIT_BASE && id<EDIT_BASE+OPT_COUNT)
        return settings[id-EDIT_BASE].title;
    int choice=hit_choice(i);
    if (choice>=0) return settings[a.option].choices[choice].label;
    switch (id) {
        case BACK: return editing_setting() ? "取消" : "返回";
        case SHOW_INFO: return "设备信息";
        case CAL_START: return "触摸校准";
        case FACTORY_OPEN: return "恢复出厂设置";
        case APPLY: return "保存";
        case RESET_PREFS: return "确认重置";
        case DIAG_RESET: return "重测";
        case TOGGLE: return a.recording ? (a.bar?"隐藏停止键":"显示停止键") :
                            a.bar?"收起快捷栏":a.full?"展开快捷栏":"温度条，展开快捷栏";
        case STOP_VIDEO: return "停止录像";
        case PLAY_SEEK: return "录像进度";
        case SELECT:
            if (a.page==COMPARE) return a.compare_target_b ? "在热图选择 B 点" : "在热图选择 A 点";
            return a.selecting_region ? "选择区域角点" : "选择测温点";
        case CAL_POINT: return "校准十字中心";
        case SOUND_CURSOR: return "选择频谱游标";
        default: return "操作";
    }
}

static float noise(void)
{
    seed=seed*1664525u+1013904223u;
    return ((seed>>8)/16777216.0f)-0.5f;
}

void API(reduced)(int on) { reduced_motion=on!=0; }

static void capture(bool update_view)
{
    static uint16_t raw[PIXELS];
    static const uint16_t bad[MAX_BAD]={UINT16_MAX,UINT16_MAX,UINT16_MAX,UINT16_MAX};
    float t=reduced_motion ? 0 : a.now/1000.0f;
    float cx=11+2.6f*sinf(.63f*t),cy=10+1.5f*sinf(.83f*t);
    for (int i=0;i<PIXELS;++i) {
        int x=i%COLS, y=i/COLS;
        float dx=(x-cx)/5.3f,dy=(y-cy)/4.3f;
        float core=expf(-dx*dx-dy*dy);
        float trail=expf(-((x-7)*(x-7)/121.f+(y-12)*(y-12)/100.f));
        float v=21.45f+3.5f*trail+(15.1f+1.15f*sinf(t))*core+.35f*sinf(x*.2f+y*.14f+t*.34f);
        if (scene==1) v=27+.58f*cosf(.17f*x+.1f*y)+.15f*sinf(t*2)+.16f*noise();
        if (scene==3) v=31+246*core;
        raw[i]=(uint16_t)lroundf(v*50);
    }
    if (!thermal_process(raw,bad,&sampled)) return;
    thermal_stabilize(&scale,&sampled);
    if (update_view) live=sampled;
    captured_at=a.now;
    ++frame_no;
    a.fps10=a.hz==16 ? 150 : a.hz==8 ? 75+(int)(frame_no/16%4) : 39;
    unsigned period=(10000+a.fps10/2)/a.fps10;
    next_frame=(next_frame<=a.now && a.now-next_frame<period ? next_frame : a.now)+period;
}

static void reset_audio(void)
{
    fft_init(&fft);
    sample_no=0;
    phase=0;
    next_fft=a.now;
}

static void audio_frame(void)
{
    // Simulate PCM, including all four source choices from the audio mockup.
    // No browser microphone, audio output or network connection is needed.
    int16_t block[AUDIO_BLOCK][2];
    do {
        for (int i=0;i<AUDIO_BLOCK;++i) {
            double t=sample_no++/(double)SAMPLE_HZ;
            double hz=source==0 ? 234.375+3*sin(.8*t) :
                      source==1 ? 174+26*sin(2.4*t)+11*sin(4.3*t) :
                      source==2 ? 1000 : 85+865*(1-cos(.68*t));
            phase+=6.283185307179586*hz/SAMPLE_HZ;
            if (phase>6.283185307179586) phase-=6.283185307179586;
            double v=0;
            if (source==0) {
                for (int k=1;k<=8;++k) v+=.125*sin(k*phase)/(k*k);
                v+=.009*sin(314.16*t)+.012*noise();
            } else if (source==1) {
                for (int k=1;k<=18;++k) {
                    double d=(hz*k-670)/260,e=(hz*k-1440)/330;
                    v+=(.072/k+.036*exp(-d*d)+.017*exp(-e*e))*sin(k*phase);
                }
                v=v*(.65+.32*sin(t*5))+.008*noise();
            } else if (source==2) v=.25118864*sin(phase);
            else v=.16*sin(phase)+.005*noise();
            block[i][0]=(int16_t)lround(v*32767);
            block[i][1]=0;
        }
    } while (!fft_feed(&fft,block,&bins));
    sound_push(&a.sound,&bins);
    next_fft=(a.now-next_fft<100 ? next_fft : a.now)+100;
}

static int16_t saved[34];
_Static_assert(sizeof(prefs_t)==10*sizeof(int16_t) && sizeof(touch_map_t)==4*sizeof(int16_t),
               "Review the prototype preferences snapshot");

// Seed only the browser's virtual card. Use the same stored pixels / encoded
// samples as a normal capture, so playback, measurement and CSV all work.
static void seed_job(int command)
{
    a.storage_cmd=command;
    media_poll(&a,&live);
    media_poll(&a,&live);
}

enum example { MUG, HAND, MOVING, BOTTLE, CHIP, FINS };
static const struct { const char *name; int palette; unsigned seconds; } examples[]={
    [MUG]={"热饮杯",0,0}, [HAND]={"手掌",1,0}, [MOVING]={"移动热源",0,12},
    [BOTTLE]={"冷水瓶",2,0}, [CHIP]={"芯片升温",4,8}, [FINS]={"散热片",1,0}
};
enum { EXAMPLE_COUNT=sizeof examples/sizeof *examples };

static float oval(float x,float y,float rx,float ry)
{
    x/=rx; y/=ry;
    return fminf(1,fmaxf(0,2.5f-2*(x*x+y*y)));
}

static float example_temperature(enum example kind,float x,float y,float t)
{
    float room=22+.04f*x+.3f*cosf(.4f*y);
    switch (kind) {
        case MUG: {
            float rim=oval(x-13,y-6,7,2.4f);
            float handle=oval(x-20,y-12,5,5)-oval(x-20,y-12,3,3);
            float wall=oval(x-13,y-17,6,2);
            if (y>=6 && y<17 && fabsf(x-13)<7-.08f*(y-6)) wall=1;
            return room+fmaxf(40*rim,fmaxf((32-.9f*(y-6))*wall,12*handle));
        }
        case HAND: {
            float palm=oval(x-16,y-15,7,6);
            float fingers=oval(x-16,y-6,1.6f,5.6f);
            fingers=fmaxf(fingers,oval(x-12,y-7,1.6f,5));
            fingers=fmaxf(fingers,oval(x-20,y-7,1.6f,4.8f));
            fingers=fmaxf(fingers,oval(x-23.5f,y-10,1.5f,4));
            fingers=fmaxf(fingers,oval(x-8-.8f*(y-12),y-12,2,4));
            return room+fmaxf(9*fingers,fmaxf(12*palm,10*oval(x-16,y-22,4.5f,5)));
        }
        case MOVING: {
            float dx=x-15.5f+10.5f*cosf(.52f*t),dy=y-11.5f-5*sinf(1.04f*t);
            return room+26*expf(-(dx*dx+dy*dy)/14)+6*oval(x-24,y-7,3,3);
        }
        case BOTTLE: {
            float dx=fabsf(x-15.5f);
            if (dx<2.5f && y>=2 && y<6) return 15;
            if (y>=5 && y<=21 && dx<fminf(5,y-2)) return 6+.2f*dx*dx+.25f*(21-y);
            return room;
        }
        case CHIP: {
            float dx=fabsf(x-15),dy=fabsf(y-12);
            float core=dx<=4 && dy<=4 ? 1 : 0;
            float pins=dx<=7 && dy<=4 && ((int)y%2==0) ? .38f : 0;
            return room+(6+4*t)*(.65f*fmaxf(core,pins)+.35f*expf(-(dx*dx+dy*dy)/76));
        }
        case FINS:
            if (x<4 || x>27 || y<4 || y>20) return room;
            return room+(y>17 || (int)x%4<2 ? 1 : .32f)*(8+y+9*oval(x-12,y-16,6,8));
    }
    return room;
}

static void seed_album(void)
{
    static bool seeded;
    if (seeded || !a.mounted) return;
    seeded=true;
    const app_t initial=a;
    const uint16_t bad[MAX_BAD]={UINT16_MAX,UINT16_MAX,UINT16_MAX,UINT16_MAX};
    uint16_t raw[PIXELS];
    for (int k=0;k<EXAMPLE_COUNT;++k) {
        a=initial;
        a.prefs.color=examples[k].palette;
        a.save_thm=k!=HAND;
        a.fps10=80;
        if (k==BOTTLE) a.prefs.markers=1;
        if (k==FINS) { a.spot=6*COLS+8; a.corner=18*COLS+17; }
        // Keep the same colors throughout the heating sequence.
        if (k==CHIP) { a.prefs.range=1; a.prefs.low=20; a.prefs.high=65; }
        unsigned duration=examples[k].seconds*1000;
        if (duration) seed_job(RECORD);
        for (unsigned ms=0;ms<=duration;ms+=125) {
            for (int i=0;i<PIXELS;++i)
                raw[i]=(uint16_t)lroundf(50*example_temperature(k,i%COLS,i/COLS,ms*.001f));
            if (!thermal_process(raw,bad,&live)) break;
            if (duration) {
                a.now=ms;
                media_capture(&live,ms,a.hz,a.address);
                media_poll(&a,&live);
            } else seed_job(PHOTO);
        }
        if (duration) seed_job(STOP_VIDEO);
    }
    a=initial;
}

const char *API(example_name)(void)
{
    return a.reviewing && a.current_id && a.current_id<=EXAMPLE_COUNT
        ? examples[a.current_id-1].name : "";
}

static void enter_audio(void)
{
    memset(&levels,0,sizeof levels);
    a.sound.data=&levels;
    reset_audio();
    audio_frame();
}

// Synthetic ADC input only. The board and preview share the same voltage sampling logic.
static int profile;
static unsigned profile_start;

static void mock_battery(unsigned ms)
{
    unsigned tick=(ms-profile_start)/BAT_PERIOD;
    int dv=(int)(tick/4);
    int mv=4180;
    if (profile==1) mv=3980-(dv>280 ? 560 : 2*dv);
    if (profile==2) mv=3740+(dv>220 ? 440 : 2*dv);
    if (profile==3) mv=tick%4 ? 4180 : 3680;
    int pin[BAT_BATCH];
    for (int i=0;i<BAT_BATCH;i++) pin[i]=mv/2+(int)((tick*7+i*5)%13)-6+(int)(tick%3)-1;
    battery_diag_push(a.diag,ms,profile!=1,profile==4 ? NULL : pin);
}

static void seed_battery(int scenario)
{
    profile=scenario;
    profile_start=a.now-60000u;
    *a.diag=(battery_diag_t){0};
    for (int i=0;i<BAT_POINTS;i++) mock_battery(profile_start+i*BAT_PERIOD);
}

// Persist preferences and navigation only. Do not serialize recordings or
// pointers into the host's small interaction-state envelope.
int16_t *API(snapshot)(void)
{
    memcpy(saved,a.reviewing ? &a.saved_prefs : &a.prefs,sizeof(prefs_t));
    memcpy(saved+10,&a.mapping,sizeof(touch_map_t));
    saved[14]=probe_fault==MOCK_CROSSED_FRAME ? prior_hz : a.hz;
    saved[15]=scene;
    saved[16]=source;
    saved[17]=editing_setting() ? a.parent : a.page;
    saved[18]=probe_fault==MOCK_CROSSED_FRAME ? prior_full : a.full;
    saved[19]=a.bar && !a.recording;
    saved[20]=a.sound.span;
    saved[21]=a.sound.water;
    saved[22]=a.sound.four_seconds;
    saved[23]=a.sound.hold;
    saved[24]=a.sound.cursor;
    saved[25]=a.sound.paused;
    saved[26]=a.mounted;
    saved[27]=a.save_thm;
    saved[28]=editing_setting() ? (int)a.option : a.page==BATTERY_DIAG ? profile : -1;
    saved[29]=editing_setting() ? setting_index(&a,a.option,true) : -1;
    saved[30]=a.timers.dim_s;
    saved[31]=a.timers.standby_s;
    saved[32]=a.partial_refresh;
    saved[33]=a.watch_threshold;
    return saved;
}

void API(restore)(void)
{
    prefs_t p;
    touch_map_t map;
    memcpy(&p,saved,sizeof p);
    memcpy(&map,saved+10,sizeof map);
    if (!prefs_valid(&p) || !touch_map_valid(&map) ||
        (saved[14]!=4 && saved[14]!=8 && saved[14]!=16) ||
        (unsigned)saved[15]>3 || saved[15]==2 || (unsigned)saved[16]>3 || (unsigned)saved[20]>=5 ||
        (unsigned)saved[27]>1 || (unsigned)saved[32]>1) return;
    idle_prefs_t timers={saved[30],saved[31]};
    if (a.reviewing || a.recording || a.busy || wake_at || a.held || !idle_valid(timers)) return;
    a.timers=a.draft_timers=timers;
    app_activity(&a);
    probe_fault=0;
    a.sound=(sound_t){0};
    a.frozen=false;
    a.notice=NULL;
    a.album.page=0;
    a.prefs=p;
    a.flip=p.mirror;
    a.mapping=map;
    a.hz=saved[14];
    scene=saved[15];
    source=saved[16];
    a.full=saved[18]!=0;
    if (a.mounted!=(saved[26]!=0)) seed_job(saved[26] ? REMOUNT : EJECT);
    a.save_thm=a.draft_thm=saved[27]!=0;
    a.partial_refresh=a.draft_partial_refresh=saved[32]!=0;
    if (saved[33]>=THERMAL_MIN_C && saved[33]<WATCH_MIN_C) saved[33]=WATCH_MIN_C;
    if (watch_threshold_valid(saved[33])) a.watch_threshold=a.draft_watch_threshold=saved[33];
    a.page=((unsigned)saved[17]<=SETTINGS || saved[17]==SCREEN_SETTINGS ||
            saved[17]==MAINTENANCE) ? (page_t)saved[17] : LAUNCHER;
    if (saved[17]==TEMP_TREND) {
        a.page=MEASURE;
        app_action(&a,TREND_OPEN,0,0);
    }
    if (hot_monitor_page((page_t)saved[17])) {
        a.page=MEASURE;
        app_action(&a,WATCH_OPEN,0,0);
    }
    if (saved[17]==BATTERY_DIAG && (unsigned)saved[28]<=4) {
        a.page=SETTINGS;
        app_action(&a,DIAG_OPEN,0,0);
        if (a.page==BATTERY_DIAG) seed_battery(saved[28]);
    }
    a.bar=a.page==HOME && saved[19]!=0;
    if (settings_page(a.page) && (unsigned)saved[28]<OPT_COUNT && settings[saved[28]].title &&
        (unsigned)saved[29]<MAX_CHOICES && settings[saved[28]].choices[saved[29]].label) {
        app_action(&a,EDIT_BASE+saved[28],0,0);
        app_action(&a,CHOICE_BASE+saved[29],0,0);
    }
    scale=(thermal_scale_t){0};
    if (app_instrument_mode(&a)==THERMAL_MODE && saved[17]!=SPECTRUM) capture(true);
    if (saved[17]==SPECTRUM) {
        a.page=LAUNCHER;
        app_action(&a,SOUND_OPEN,0,0);
        enter_audio();
        a.sound.span=saved[20];
        a.sound.water=saved[21]!=0;
        a.sound.four_seconds=saved[22]!=0;
        a.sound.hold=saved[23]!=0;
        a.sound.cursor=(unsigned)saved[24]<=(unsigned)sound_end(&a.sound) ? saved[24] : -1;
        a.sound.paused=saved[25]!=0;
    }
    a.dirty=true;
}

static void apply_actions(page_t before,bool paused)
{
    if (a.page==SPECTRUM && before!=SPECTRUM) enter_audio();
    if (a.page==BATTERY_DIAG && before!=BATTERY_DIAG) seed_battery(profile);
    if (before==SPECTRUM && a.page!=SPECTRUM) a.sound.data=NULL;
    if (before==LAUNCHER && a.page==HOME) {
        wake_at=a.now+320;
        scale=(thermal_scale_t){0};
        a.count=0;
    } else if (a.page==SPECTRUM && paused && !a.sound.paused) {
        fft_init(&fft);
        next_fft=a.now;
    }
    if (a.apply) {
        if (a.target_hz!=a.hz) scale=(thermal_scale_t){0};
        a.hz=a.target_hz;
        if (probe_fault==MOCK_CROSSED_FRAME) probe_fault=0;
        app_applied(&a,true);
    }
    if (a.cal_save) app_cal_saved(&a,true);
    if (a.watch_save) app_watch_saved(&a,true);
    if (a.factory==FACTORY_REQUESTED) {
        a.hz=DEFAULT_REFRESH_HZ;
        a.original_hz=DEFAULT_REFRESH_HZ;
        scale=(thermal_scale_t){0};
        a.network.remote.address[0]=0;
        mock_network_boot(&a,false,-1);
        app_factory_finished(&a,true);
    }
    mock_network_request(&a);
}

void API(touch)(int kind,int x,int y)
{
    if (wake_at && !a.wake_contact) return;
    page_t before=a.page;
    bool standby=a.idle==SCREEN_STANDBY;
    bool paused=a.sound.paused;
    app_touch(&a,(touch_t){kind,x,y,a.now});
    if (standby && a.idle==SCREEN_AWAKE) {
        if (a.reviewing) review_leave(&a);
        a.page=LAUNCHER;
        a.full=a.bar=a.frozen=false;
        a.notice=NULL;
        scale=(thermal_scale_t){0};
        wake_at=0;
        mock_network_boot(&a,a.network.link!=WIFI_OFF,mock_network_saved_ap());
    }
    apply_actions(before,paused);
}

static bool scene_enabled(void)
{
    return !a.recording && (a.page==TEMP_TREND || hot_monitor_page(a.page) ||
        (!a.frozen && (a.page==HOME || ((a.page==PICK || a.page==COMPARE) && !a.reviewing))));
}

void API(input)(int value)
{
    if (a.idle!=SCREEN_AWAKE) return;
    if (a.page==BATTERY_DIAG) {
        if ((unsigned)value>4) return;
        app_activity(&a);
        seed_battery(value);
    } else if (a.page==SPECTRUM) {
        if ((unsigned)value>3 || a.sound.paused || value==source) return;
        source=value;
        reset_audio();
        audio_frame();
    } else if (scene_enabled() && (unsigned)value<=MOCK_STALLED) {
        if (value==(probe_fault ? probe_fault : scene)) return;
        if (probe_fault==MOCK_CROSSED_FRAME) {
            a.hz=prior_hz;
            a.full=prior_full;
        }
        probe_fault=0;
        if (value==MOCK_CROSSED_FRAME) {
            prior_hz=a.hz;
            prior_full=a.full;
            probe_fault=value;
            a.original_hz=8;
            a.hz=16;
            if (a.page==HOME) a.bar=a.full=false;
        } else if (value==MOCK_STALLED) {
            probe_fault=value;
        } else {
            scene=value;
            scale=(thermal_scale_t){0};
            capture(!a.frozen);
        }
    }
    a.dirty=true;
}

void API(init)(int entry)
{
    app_init(&a);
    a.version=PREVIEW_VERSION;
    a.touch=true;
    a.address=0x66;
    a.hz=a.original_hz=8;
    a.battery=(battery_t){.mv=3910};
    mock_network_boot(&a,false,-1);
    ui_init(lcd);
    ui_observe_hit_labels(preview_label);
    media_observe_exports(preview_card_export);
    media_init(&a);
    seed_job(REMOUNT);
    seed_album();
    seed_job(LIST);
    if (entry==3) { a.page=HOME; capture(true); }
    if (entry==1) { app_action(&a,SOUND_OPEN,0,0); enter_audio(); }
    if (entry==2) a.page=SETTINGS;
}

uint16_t *API(draw)(unsigned ms)
{
    a.now=ms;
    mock_network_tick(&a);
    if (wake_at) app_activity(&a);
    else app_idle_tick(&a);
    media_poll(&a,&live);
    // Unless a test delays the virtual card, probes complete in this LCD tick.
    if (a.card_check && a.checked==ms) media_poll(&a,&live);
    // Offline simulation only. No listener, device credentials or filesystem.
    if (a.share.view.phase!=SHARE_IDLE) {
        share_view_t *v=&a.share.view;
        unsigned age=ms-a.share.changed;
        if (a.share.stop || a.network.link!=WIFI_CONNECTED || !a.touch) {
            a.share=(share_ui_t){0};
        } else if (v->phase==SHARE_STARTING) {
            *v=(share_view_t){.phase=SHARE_LISTEN,.address="192.0.2.1",.code="12345678",.peer="192.0.2.2"};
        } else if (v->phase==SHARE_LISTEN && age>4000) v->phase=SHARE_PAIR;
        else if (v->phase==SHARE_PAIR && a.share.accept) {
            v->phase=SHARE_ONLINE; a.share.accept=false; a.share.changed=ms;
        } else if (v->phase==SHARE_ONLINE) {
            v->received=age*1024u;
            v->sent=age*128u;
        }
        a.dirty=true;
    }
    if (a.idle==SCREEN_STANDBY) {
        if (!a.dirty) return NULL;
        a.dirty=false;
        a.count=0;
        memset(lcd,0,sizeof lcd);
        return lcd;
    }
    if (wake_at && ms<wake_at) {
        ui_status("正在唤醒探头",false,a.battery);
        return lcd;
    }
    if (wake_at) { wake_at=0; next_frame=ms; a.dirty=true; }
    if (a.notice && ms>=a.until) { a.notice=NULL; a.dirty=true; }
    if (a.page==BATTERY_DIAG && battery_diag_due(a.diag,ms)) {
        mock_battery(ms);
        a.dirty=true;
    } else if (a.page==SPECTRUM) {
        if (!a.sound.paused && ms>=next_fft) {
            audio_frame();
            a.dirty=true;
        }
    } else if (app_instrument_mode(&a)==THERMAL_MODE && !probe_fault && ms>=next_frame &&
               (!a.frozen || a.page==TEMP_TREND || hot_monitor_page(a.page))) {
        capture(!a.frozen);
        media_capture(&sampled,captured_at,a.hz,a.address);
        if (!a.reviewing && (a.page==HOME || a.page==PICK || a.page==COMPARE)) a.dirty=true;
    }
    bool ready=!probe_fault || (probe_fault==MOCK_STALLED && sensor_frame_fresh(ms,captured_at));
    app_probe_ready(&a,ready);
    app_trend_tick(&a,ready ? &sampled : NULL,frame_no);
    app_watch_tick(&a,ready ? &sampled : NULL,frame_no,captured_at);
    if (!a.dirty) return NULL;
    a.dirty=false;
    memset(labels,0,sizeof labels);
    if (a.page==HOME && !app_pick_ready(&a))
        ui_fault(&a,probe_fault==MOCK_CROSSED_FRAME ? "探头数据跨帧" : "读取探头超时",
                 probe_fault==MOCK_CROSSED_FRAME ? 8 : 0);
    else ui_draw(&a,a.reviewing ? media_frame() : a.page==HOT_MONITOR ? &sampled : &live);
    return lcd;
}

hit_t *API(targets)(void) { return a.hits; }
int API(card_check_pending)(void) { return a.card_check; }
uint32_t API(thermal_crc)(void)
{
    const thermal_t *view=a.reviewing ? media_frame() : &live;
    return checksum(0,view->raw,sizeof view->raw);
}
const char *API(page_name)(void)
{
    if (a.idle==SCREEN_STANDBY) return "待机";
    if (a.page==MAINTENANCE) return "系统维护";
    if (a.page==RESET_CHECK) return "重置热像设置？";
    if (a.page==FACTORY_SETTINGS) return "恢复出厂设置";
    if (a.page==TEMP_TREND) return "温度趋势";
    if (a.page==COMPARE) return "两点温差";
    if (a.page==HOT_MONITOR) return "高温监测";
    if (a.page==WATCH_SETTINGS) return "高温阈值";
    if (a.page==REVIEW && a.video) return "录像复测";
    if (a.page==EDIT && a.option==SMOOTH) return "降噪";
    if (editing_setting()) return settings[a.option].title;
    if (a.page==CARD_SHARE) return "FTP 传输";
    if (a.page==FORMAT_CHECK || a.page==FORMAT_FINAL || a.page==FORMAT_BUSY) return "格式化 SD 卡";
    if (network_page(a.page)) return network_page_name(a.page);
    return wake_at ? "唤醒探头" : a.page==HOME && !app_pick_ready(&a) ? "探头故障" :
           a.page==HOME && a.full ? "全屏" : (unsigned)a.page<sizeof pages/sizeof *pages ? pages[a.page] : "";
}

// Named metadata is the only interface from the mock board to the browser.
const char *API(status)(void)
{
    static char json[1024];
    const battery_diag_t *d=a.page==BATTERY_DIAG ? a.diag : NULL;
    sound_t *s=&a.sound;
    int bin=s->cursor>=0 ? s->cursor : sound_peak(s);
    const thermal_t *comparison_frame=a.page==COMPARE && app_pick_ready(&a) ? (a.reviewing ? media_frame() : &live) : NULL;
    point_comparison_t comparison=thermal_compare(comparison_frame,a.compare_points);
    snprintf(json,sizeof json,
        "{\"page\":%d,\"count\":%d,\"rotate\":%d,\"light\":%d,\"palette\":%d,\"idle\":%d,"
        "\"full\":%d,\"bar\":%d,\"frozen\":%d,\"recording\":%d,\"mounted\":%d,\"batteryPercent\":%d,"
        "\"scene\":%d,\"audio\":%d,\"source\":%d,\"paused\":%d,\"water\":%d,"
        "\"span\":%d,\"cursor\":%d,\"hz\":%d,\"hold\":%d,\"seconds\":%d,"
        "\"files\":%u,\"exports\":%u,\"rate\":%d,\"index\":%u,\"playing\":%d,"
        "\"step\":%d,\"low\":%d,\"high\":%d,\"busy\":%d,\"fault\":%d,\"thm\":%d,\"setting\":%d,"
        "\"profile\":%d,\"mv\":%d,\"ripple\":%d,\"host\":%d,\"sceneReady\":%d,\"trend\":%d,"
        "\"overrange\":%u,\"watchReady\":%d,"
        "\"watchAlert\":%d,\"watchPeakOver\":%d,\"watchLimit\":%d,"
        "\"compareA\":%d,\"compareB\":%d,\"compareDelta\":%d}",
        a.page,a.count,a.prefs.rotate,app_backlight(&a),a.prefs.color,a.idle,a.full,a.bar,a.frozen,
        a.recording,a.mounted,battery_percent(a.battery),probe_fault ? probe_fault : scene,a.page==SPECTRUM,source,s->paused,s->water,
        bin_hz(sound_end(s)),s->cursor,bin<0?-1:bin_hz(bin),s->hold,s->four_seconds?4:8,
        a.album.total,exports(),a.hz,a.index,a.playing,a.cal.step,a.low,a.high,wake_at!=0,
        a.live_missing,a.save_thm,editing_setting(),
        profile,d && d->continuous ? d->mv[BAT_POINTS-1] : -1,d ? d->ripple : -1,d && d->host,
        scene_enabled(),a.page==TEMP_TREND,
        a.reviewing ? media_frame()->overrange_count : hot_monitor_page(a.page) ?
            (a.watch.ready ? sampled.overrange_count : 0) : a.live_missing && !a.frozen ? 0 : live.overrange_count,
        a.watch.ready,a.watch.alerted,a.watch.peak_overrange,a.watch_threshold,
        comparison.tenths[0],comparison.tenths[1],comparison.difference);
    return json;
}

static bool can_reboot(void)
{
    return !a.share.view.phase && !ota_installing(a.network.update) && !a.reviewing && !a.recording && !a.starting &&
        !a.stop_pending && !a.held && !a.busy && !a.storage_cmd && !a.apply && !a.waiting && !a.cal_save &&
        !a.watch_save && !factory_busy(&a) &&
        a.network.update!=OTA_CHECKING && !backup_locked(a.network.backup);
}

void API(network_scenario)(int value) { mock_network_scenario(&a,value); }

void API(network_restore)(int enabled,int remembered)
{
    mock_network_boot(&a,enabled==1,remembered);
}

void API(network_boot)(void)
{
    if (!can_reboot()) return;
    page_t before=a.page;
    app_activity(&a);
    a.page=LAUNCHER;
    wake_at=0;
    a.count=0;
    a.dirty=true;
    a.full=a.bar=a.frozen=false;
    a.notice=NULL;
    mock_network_boot(&a,a.network.link!=WIFI_OFF,mock_network_saved_ap());
    apply_actions(before,false);
}

const char *API(network_status)(void)
{
    static char json[560];
    network_ui_t *n=&a.network;
    const char *message=a.page==BACKUP_STATUS ? backup_status(n) :
        a.page==OTA_UPDATE ? (n->ota_error ? ota_issue(n->ota_error) : ota_status(n->update)) :
        n->wifi_error && (a.page==WIFI_SETTINGS || a.page==WIFI_PASSWORD) ? wifi_issue(n->wifi_error) : "";
    snprintf(json,sizeof json,
        "{\"active\":%d,\"settings\":%d,\"password\":%d,\"installing\":%d,\"bootable\":%d,"
        "\"link\":\"%s\",\"update\":\"%s\",\"message\":\"%s\",\"version\":\"%s\",\"progress\":%d,"
        "\"enabled\":%d,\"saved\":%d}",
        network_page(a.page),a.page==SETTINGS,a.page==WIFI_PASSWORD,ota_installing(n->update),can_reboot(),
        wifi_status(n->link),ota_status(n->update),message,a.version,
        a.page==BACKUP_STATUS ? backup_percent(n) : (int)n->progress,
        n->link!=WIFI_OFF,mock_network_saved_ap());
    return json;
}
