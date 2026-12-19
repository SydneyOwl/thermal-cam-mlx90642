// Host-side tests. Link the production frame code and Melexis driver to a mock bus.
#include "sensor.h"
#include "instrument.h"
#include <math.h>
#include "ui.h"
#include "archive.h"
#include "MLX90642.h"
// Zig's optimized host mode may predefine NDEBUG. Assertions are the tests.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t image[PIXELS], bad[MAX_BAD];
static uint16_t canvas[WIDTH*HEIGHT];
static thermal_t f;
static app_t app;
static void tap(int x,int y)
{
    ui_draw(&app,&f);
    app_touch(&app,(touch_t){DOWN,x,y,0});
    app_touch(&app,(touch_t){UP,x,y,1});
}

static void test_settings(void)
{
    app_init(&app);
    app.touch=true;
    app.hz=16;
    app.page=DISPLAY;
    tap(230,65); tap(277,90);
    assert(app.draft.color==1 && !app.prefs.color);
    tap(40,200); assert(app.page==DISPLAY && !app.prefs.color);
    tap(230,65); tap(277,90); tap(219,204);
    assert(app.apply && !app.prefs.color);
    app_applied(&app,true);
    assert(app.prefs.color==1 && app.page==HOME);
    thermal_t snapshot=f;
    app.prefs.smooth=1;
    app.prefs.range=2;
    ui_draw(&app,&f);
    assert(app.low==20 && app.high==50 && !memcmp(&snapshot,&f,sizeof f));
    app.prefs.rotate=1;
    app.prefs.light=50;
    app.frozen=true;
    app_action(&app,RESET_PREFS,0,0);
    assert(!app.apply);
    tap(19,229);
    assert(app.page==THERMAL_SETTINGS && !app.apply);
    tap(160,20);
    assert(app.page==RESET_CHECK && !app.apply);
    tap(160,20);
    assert(app.page==RESET_CHECK && !app.apply);
    tap(240,80);
    assert(app.page==THERMAL_SETTINGS && !app.apply && app.prefs.color==1);
    tap(160,20); tap(80,80);
    assert(app.resetting && app.target_hz==8);
    app_applied(&app,false);
    assert(app.page==RESET_CHECK && app.prefs.color==1 && !app.resetting);
    tap(80,80); app_applied(&app,true);
    prefs_t d=defaults();
    d.rotate=1;
    d.light=50;
    assert(!memcmp(&app.prefs,&d,sizeof d) && app.page==HOME && app.frozen);
    d.low=d.high; assert(!prefs_valid(&d));
    uint16_t a[256],b[256];
    ui_palette(a,2); ui_palette(b,3);
    for (int j=0;j<256;++j) assert(a[j]==b[255-j]);
}

static void test_settings_list(void)
{
    const option_t keys[]={LIGHT,RATE,MIRROR,ROTATE,SAVE_THM,DEBUG_MODE};
    const page_t parents[]={SCREEN_SETTINGS,THERMAL_SETTINGS,DISPLAY,SCREEN_SETTINGS,THERMAL_SETTINGS,MAINTENANCE};
    const char *initial[]={"100%","8 Hz","关闭","0°","BMP + THM","关闭"};
    app_init(&app);
    app.hz=8;
    app.touch=true;
    assert(app.page==LAUNCHER && app_instrument_mode(&app)==PAUSED_MODE);
    tap(260,180);
    assert(app.page==SETTINGS && !strcmp(setting_summary(&app,PAGE_BASE+SCREEN_SETTINGS),"亮度、旋转、待机"));
    app_action(&app,EDIT_BASE+RATE,0,0);
    assert(app.page==SETTINGS);
    for (unsigned i=0;i<sizeof keys/sizeof *keys;++i) {
        app.page=parents[i];
        ui_draw(&app,&f);
        assert(app.hits[0].action==BACK);
        int row=1;
        while (row<app.count && app.hits[row].action!=EDIT_BASE+(int)keys[i]) ++row;
        assert(row<app.count);
        hit_t r=app.hits[row];
        assert(r.x==0 && r.w==320 && r.y==36+204*(row-1)/(app.count-1) &&
               r.y+r.h==36+204*row/(app.count-1));
        assert(!strcmp(setting_summary(&app,r.action),initial[i]));
        tap(i%2 ? 319 : 0,r.y);
        assert(app.page==EDIT && app.parent==parents[i] && app.option==keys[i]);
        ui_draw(&app,&f);
        int choices=i<2 ? 3 : 2, h=i==4 ? 56 : 36;
        assert(app.count==choices+2 && app.hits[1].action==APPLY);
        for (int j=0;j<choices;++j) {
            hit_t choice=app.hits[2+j];
            assert(choice.x==0 && choice.y==36+j*h && choice.w==320 && choice.h==h && choice.action==CHOICE_BASE+j);
            tap(j%2 ? 0 : 319,choice.y+choice.h-1);
            assert(setting_index(&app,app.option,true)==j && !app.apply);
            assert(!strcmp(setting_summary(&app,r.action),initial[i]));
        }
        tap(0,0);
        assert(app.page==parents[i] && !app.apply);
    }
    tap(20,18); assert(app.page==SETTINGS);
    app.hz=0;
    tap(9,36); tap(10,50); tap(318,72);
    app.hz=8;
    tap(319,35);
    assert(app.target_hz==app.hz && app_instrument_mode(&app)==PAUSED_MODE);
    assert(app.apply && app.draft.light==75 && app.prefs.light==100);
    app_applied(&app,true);
    assert(app.page==SCREEN_SETTINGS && app.prefs.light==75 && !app.notice);
    tap(9,36); tap(300,20); assert(!app.apply && app.page==SCREEN_SETTINGS);
    tap(15,15); assert(app.page==SETTINGS);
    tap(20,15); tap(50,90); tap(300,12);
    assert(app.page==THERMAL_SETTINGS);
    app.hz=2;
    assert(!strcmp(setting_summary(&app,EDIT_BASE+RATE),"2 Hz"));
    tap(319,126); tap(315,20);
    assert(!app.apply && app.page==THERMAL_SETTINGS && app.hz==2);
    tap(0,126); tap(100,130); tap(310,20);
    assert(app.apply && app.target_hz==16 && app.hz==2);
    app.waiting=true;
    ui_draw(&app,&f);
    assert(!app.count);
    app.hz=16;
    app_applied(&app,true);
    assert(app.page==THERMAL_SETTINGS && !app.waiting && !app.apply);
    tap(0,100); tap(0,185); tap(220,90); tap(280,20); app_applied(&app,true);
    assert(app.prefs.mirror && app.flip && app.page==DISPLAY);
    tap(20,18); tap(20,18); tap(20,12); tap(260,180); tap(10,50);
    tap(319,125); tap(220,90); tap(280,20); app_applied(&app,true);
    assert(app.prefs.rotate && app.page==SCREEN_SETTINGS);
    tap(0,239-125); tap(319,239-36); tap(20,225); app_applied(&app,true);
    assert(!app.prefs.rotate && app.page==SCREEN_SETTINGS);
    ui_draw(&app,&f);
    int row_end=app.hits[2].y+app.hits[2].h;
    app_touch(&app,(touch_t){DOWN,10,row_end-1,0});
    app_touch(&app,(touch_t){UP,10,row_end,1});
    assert(app.page==SCREEN_SETTINGS);
    tap(20,18); tap(160,220);
    assert(app.page==MAINTENANCE);
    tap(160,160); tap(160,90); tap(290,20);
    assert(app.apply && app.draft_debug && !app.debug_mode);
    app_applied(&app,false);
    assert(app.page==EDIT && !app.debug_mode);
    tap(290,20); app_applied(&app,true);
    assert(app.page==MAINTENANCE && app.debug_mode);
    tap(160,160); tap(160,55); tap(20,20);
    assert(app.page==MAINTENANCE && app.debug_mode && !app.apply);

    tap(20,18); tap(20,18); tap(50,90); tap(300,12); tap(160,100);
    assert(app.page==DISPLAY);
    ui_draw(&app,&f);
    hit_t refresh=app.hits[app.count-1];
    assert(refresh.action==EDIT_BASE+REFRESH_MODE && refresh.w==WIDTH && refresh.y+refresh.h<=HEIGHT);
    assert(!strcmp(setting_summary(&app,refresh.action),"全屏刷新"));
    int last_row=refresh.y+refresh.h-1;
    tap(319,last_row); tap(160,90); tap(20,20);
    assert(app.page==DISPLAY && !app.partial_refresh && !app.apply);
    tap(0,last_row); tap(160,90); tap(290,20);
    assert(app.apply && app.draft_partial_refresh && !app.partial_refresh && app.target_hz==app.hz);
    app_applied(&app,true);
    assert(app.page==DISPLAY && app.partial_refresh);
    assert(!strcmp(setting_summary(&app,refresh.action),"局部刷新"));
    tap(20,20);
    assert(app.page==THERMAL_SETTINGS && app.partial_refresh);
    tap(20,20); assert(app.page==HOME);
    tap(290,12);
    assert(app.page==THERMAL_SETTINGS && !app.apply);
    tap(160,220); tap(240,160);
    assert(app.resetting && app.draft_debug && !app.draft_partial_refresh);
    app_applied(&app,true);
    assert(app.debug_mode && !app.partial_refresh);
    puts("PASS: settings rows, drafts, original rate, rotation, debug and refresh mode");
}

static void test_screen_updates(void)
{
    static uint16_t previous[WIDTH*HEIGHT];
    screen_rect_t changed[SCREEN_THERMAL_REGIONS];
    assert(!screen_thermal_changes(previous,canvas,changed));
    for (int y=HEATMAP_TOP;y<HEATMAP_TOP+ROWS*HEATMAP_SCALE;++y)
        for (int x=0;x<COLS*HEATMAP_SCALE;++x) canvas[y*WIDTH+x]=0x5555;
    assert(screen_thermal_changes(previous,canvas,changed)==1);
    assert(changed[0].x0==0 && changed[0].x1==COLS*HEATMAP_SCALE &&
           changed[0].y0==HEATMAP_TOP && changed[0].y1==HEATMAP_TOP+ROWS*HEATMAP_SCALE);
    memcpy(previous,canvas,sizeof canvas);

    canvas[WIDTH-1]=1;
    canvas[HEATMAP_TOP*WIDTH+9]=0;
    canvas[(HEATMAP_TOP+7)*WIDTH+COLS*HEATMAP_SCALE+1]=2;
    canvas[(HEIGHT-1)*WIDTH+1]=3;
    size_t count=screen_thermal_changes(previous,canvas,changed);
    assert(count==SCREEN_THERMAL_REGIONS);
    for (size_t i=0;i<count;++i) {
        screen_rect_t r=changed[i];
        assert(r.x0>=0 && r.x1<=WIDTH && !(r.x0&1) && r.x1==r.x0+2);
        assert(r.y0>=0 && r.y1<=HEIGHT && r.y1==r.y0+1);
        memcpy(previous+r.y0*WIDTH+r.x0,canvas+r.y0*WIDTH+r.x0,2*sizeof *canvas);
    }
    assert(!memcmp(previous,canvas,sizeof canvas));
    assert(!screen_thermal_changes(previous,canvas,changed));
    puts("PASS: heatmap-only transfer, small changes in all four areas, alignment and unchanged frames");
}

static void test_idle(void)
{
    app_init(&app);
    app.touch=true;
    app.hz=8;
    app.page=SETTINGS;
    tap(10,50);
    assert(app.page==SCREEN_SETTINGS && idle_valid(app.timers));
    assert(!strcmp(setting_summary(&app,EDIT_BASE+DIM_DELAY),"3 分钟"));
    assert(!strcmp(setting_summary(&app,EDIT_BASE+STANDBY_DELAY),"8 分钟"));
    assert(!idle_valid((idle_prefs_t){180,42}) && !idle_valid((idle_prefs_t){2,480}));
    for (int k=0;k<2;k++) {
        tap(160,156+k*51);
        assert(app.page==EDIT && app.option==(k?STANDBY_DELAY:DIM_DELAY));
        for (int i=0;i<5;i++) {
            tap(160,54+36*i);
            assert(setting_index(&app,app.option,true)==i && setting_index(&app,app.option,false)==3);
        }
        tap(20,18); assert(app.page==SCREEN_SETTINGS && !app.apply);
        tap(160,156+k*51); tap(14,55); tap(282,18);
        assert(app.apply && !app.waiting);
        app_applied(&app,false);
        assert(app.page==EDIT && setting_index(&app,app.option,false)==3);
        tap(282,18); app_applied(&app,true);
        assert(app.page==SCREEN_SETTINGS && !setting_index(&app,app.option,false));
    }
    tap(19,15); tap(19,15); tap(50,90);
    assert(app.page==HOME && !app.timers.dim_s && !app.timers.standby_s);
    app.now=1000000;
    app_idle_tick(&app); assert(app.idle==SCREEN_AWAKE);
    tap(290,12); tap(160,220); tap(240,160); assert(app.apply && app.resetting);
    app_applied(&app,true);
    assert(!app.timers.dim_s && !app.timers.standby_s);
    app.timers=idle_defaults();
    assert(app.timers.dim_s==180 && app.timers.standby_s==480);
    app.prefs.light=75;
    for (int rot=0;rot<2;rot++) {
        app.prefs.rotate=rot;
        app.now=UINT32_MAX-40000;
        app_activity(&app);
        app.now+=179999; app_idle_tick(&app); assert(app_backlight(&app)==75);
        app.now++; app_idle_tick(&app);
        assert(app_backlight(&app)==20 && app_instrument_mode(&app)==THERMAL_MODE);
        // The first contact is swallowed even across a redraw and a drag.
        int x=rot?29:290,y=rot?227:12;
        app_touch(&app,(touch_t){DOWN,x,y,0});
        ui_draw(&app,&f);
        app_touch(&app,(touch_t){DOWN,x+2,y,0});
        app_touch(&app,(touch_t){UP,x+2,y,0});
        assert(!app.apply && !app.held && !app.wake_contact && app_backlight(&app)==75);
        app.now+=479999; app_idle_tick(&app); assert(app.idle==SCREEN_DIMMED);
        app.now++; app_idle_tick(&app);
        assert(!app_backlight(&app) && app_instrument_mode(&app)==PAUSED_MODE);
        tap(x,y); assert(app_backlight(&app)==75 && !app.apply && !app.held);
        tap(rot?29:290,rot?159:80); assert(app.bar);
        app.bar=false;
    }
    app.timers=(idle_prefs_t){300,180};
    app.now+=180000; app_idle_tick(&app);
    assert(app.idle==SCREEN_STANDBY);
    app_touch(&app,(touch_t){LOST,0,0,0});
    assert(!app.touch && app_backlight(&app)==75);
    app.now+=1000000; app_idle_tick(&app); assert(app.idle==SCREEN_AWAKE);
    app.touch=true;
    app.timers=(idle_prefs_t){30,0};
    app.now+=1000000; app_idle_tick(&app); assert(app.idle==SCREEN_DIMMED);
    app_activity(&app);
    app.timers=(idle_prefs_t){0,180};
    bool *protect[]={&app.recording,&app.starting,&app.stop_pending,&app.playing,&app.held,
                     &app.apply,&app.waiting,&app.cal_save};
    for (unsigned i=0;i<sizeof protect/sizeof *protect;i++) {
        *protect[i]=true;
        app.now+=600000; app_idle_tick(&app); assert(app.idle==SCREEN_AWAKE);
        *protect[i]=false;
        app.now+=179999; app_idle_tick(&app); assert(app.idle==SCREEN_AWAKE);
    }
    app.page=CALIBRATE; app.now+=600000; app_idle_tick(&app); assert(app.idle==SCREEN_AWAKE);
    app.page=HOME;
    app.busy=true; app.now+=180000; app_idle_tick(&app); assert(app.idle==SCREEN_AWAKE);
    app.busy=false; app_idle_tick(&app); assert(app.idle==SCREEN_STANDBY);
    app_activity(&app);
    app.timers.dim_s=0;
    app.page=SPECTRUM; app.now+=180000; app_idle_tick(&app);
    assert(app_instrument_mode(&app)==PAUSED_MODE);
    app_touch(&app,(touch_t){DOWN,120,120,0});
    app_touch(&app,(touch_t){CANCEL,0,0,0});
    assert(app_instrument_mode(&app)==AUDIO_MODE && !app.wake_contact);
    app.page=PLAYER; app.reviewing=true; app.saved_prefs.light=50;
    app.now+=180000; app_idle_tick(&app); assert(!app_backlight(&app));
    tap(160,120); assert(app_backlight(&app)==50 && app_instrument_mode(&app)==PAUSED_MODE);
    app_init(&app);
    app.touch=true;
    app.page=LAUNCHER;
    app.timers=(idle_prefs_t){0};
    app.now=600000;
    app_idle_tick(&app);
    assert(app.idle==SCREEN_AWAKE);
    app.recording=true;
    app_action(&app,SHUTDOWN,0,0);
    assert(app.idle==SCREEN_AWAKE);
    app.recording=false;
    app.busy=true;
    tap(279,20);
    assert(app.idle==SCREEN_STANDBY && app.busy && app_instrument_mode(&app)==PAUSED_MODE);
    app_init(&app);
    puts("PASS: 3/8 minute timers, manual shutdown, storage and recording guards, wake contact and instrument modes");
}

static void test_album_listing(void)
{
    const entry_t entries[]={
        {.id=1}, {.id=2}, {.id=3,.video=true}, {.id=4},
        {.id=5,.video=true}, {.id=6}, {.id=7,.temporary=true}
    };
    const size_t count=sizeof entries/sizeof *entries;
    album_t album={0};
    archive_list(&album,entries,count);
    assert(album.total==6 && album_pages(&album)==2);
    assert(album.files[0].id==6 && album.files[1].id==5 && album.files[2].id==4);
    album.page=1;
    archive_list(&album,entries,count);
    assert(album.files[0].id==3 && album.files[2].id==1);
    // Files disappeared between showing the navigation button and listing the page.
    archive_list(&album,entries,3);
    assert(album.page==0 && album.total==3 && album.files[0].id==3);
    album.filter=ALBUM_PHOTOS;
    archive_list(&album,entries,count);
    assert(album.total==4 && album.files[0].id==6 && album.files[1].id==4 && album.files[2].id==2);

    app_init(&app);
    app.page=LAUNCHER;
    app.touch=app.mounted=true;
    tap(80,185);
    assert(app.page==ALBUM && app.storage_cmd==LIST);
    app.storage_cmd=0;
    archive_list(&app.album,entries,count);
    tap(251,216);
    assert(app.album.page==1 && app.storage_cmd==LIST && !app.album.files[0].id);
    app.storage_cmd=0;
    archive_list(&app.album,entries,count);
    tap(258,58);
    assert(app.album.filter==ALBUM_VIDEOS && app.album.page==0 && app.storage_cmd==LIST);
    app_action(&app,ITEM_BASE,0,0);
    assert(app.storage_cmd==LIST);
    app.storage_cmd=0;
    archive_list(&app.album,entries,count);
    assert(app.album.total==2 && app.album.files[0].id==5 && app.album.files[1].id==3 && !app.album.files[2].id);
    tap(159,96);
    assert(app.storage_cmd==ITEM_BASE && app.chosen.id==5 && app.chosen.video);
    app.storage_cmd=0;
    tap(30,17);
    tap(80,185);
    assert(app.page==ALBUM && app.album.filter==ALBUM_VIDEOS && app.storage_cmd==LIST);
    archive_list(&app.album,NULL,0);
    assert(!app.album.total && !app.album.page && !app.album.files[0].id);
    puts("PASS: newest-first album, type filters, page clamp, and no stale file selection while listing");
}

static void test_photo_policy(void)
{
    app_init(&app);
    app.touch=app.mounted=true;
    app.hz=8;
    assert(app.save_thm);
    app.page=MAINTENANCE;
    tap(270,60); assert(app.page==INFO);
    tap(20,20); assert(app.page==MAINTENANCE);
    app.page=THERMAL_SETTINGS;
    tap(70,166); assert(app.page==EDIT && app.option==SAVE_THM);
    tap(275,92); assert(!app.draft_thm && app.save_thm);
    tap(60,15); assert(app.page==THERMAL_SETTINGS && app.save_thm && !app.apply);
    tap(70,166); tap(40,120); tap(302,15);
    assert(app.apply && app.save_thm && !app.draft_thm && app.target_hz==8);
    app_applied(&app,false);
    assert(app.save_thm && app.page==EDIT);
    tap(302,15); app_applied(&app,true);
    assert(!app.save_thm && app.page==THERMAL_SETTINGS);
    app.page=DISPLAY;
    tap(230,65); tap(277,90); tap(219,204); app_applied(&app,true);
    assert(!app.save_thm && app.prefs.color==1);
    tap(289,56); tap(290,98); assert(app.frozen);
    tap(289,56); tap(290,154); assert(app.storage_cmd==PHOTO && !app.save_thm);
    app.storage_cmd=0;
    app.frozen=false;
    app.reviewing=true;
    app.page=PREVIEW;
    static uint16_t preview[WIDTH*HEIGHT];
    app.preview=preview;
    ui_draw(&app,&f);
    assert(app.count==1 && app.hits[0].action==BACK);
    tap(285,193); assert(!app.storage_cmd && app.page==PREVIEW);
    tap(30,18); assert(app.page==ALBUM && !app.save_thm);
    tap(30,18); tap(50,90); assert(app.page==HOME);
    tap(288,12); tap(160,220); tap(240,160); assert(app.resetting && app.draft_thm);
    app_applied(&app,true); assert(app.save_thm);
}

static void test_region(void)
{
    thermal_t frame=f;
    frame.raw[0]=(uint16_t)-50; frame.raw[1]=1000; frame.raw[32]=500; frame.raw[33]=4500;
    frame.valid[4]&=~2u;
    region_t r=thermal_region(&frame,33,0);
    assert(r.count==3 && r.lo==-10 && r.mean==97 && r.hi==200);
    assert(thermal_region(&frame,32,1).mean==r.mean);
    assert(thermal_region(&frame,33,33).mean==INVALID_TENTHS);
    assert(!thermal_region(&frame,-1,10).count);
    app_init(&app);
    app.full=app.frozen=app.touch=true;
    app_action(&app,REGION,0,0);
    tap(255,215); tap(0,24);
    assert(app.selected==767 && app.second==0);
    tap(280,81); assert(app.selected<0 && app.second<0);
    tap(8,40); tap(88,70); tap(290,140);
    assert(app.page==HOME && app.full && app.frozen && app.spot==65 && app.corner==171);
    app_action(&app,REGION,0,0); tap(8,46); tap(285,190);
    assert(app.spot==65 && app.corner==171);
    app.prefs.iso=30;
    ui_draw(&app,&f);
    assert(!memcmp(&f.raw[2],&frame.raw[2],sizeof(uint16_t)));
}

static void test_pick_probe_failure(void)
{
    app_init(&app);
    app.touch=app.mounted=true;
    app.page=MEASURE;
    tap(235,75);
    assert(app.page==PICK);
    tap(48,61);
    int selected=app.selected;
    assert(selected>=0);
    ui_draw(&app,&f);
    app_touch(&app,(touch_t){DOWN,288,137,0});
    assert(app.pressed==OK);
    app_probe_ready(&app,false);
    app_touch(&app,(touch_t){UP,288,137,1});
    ui_draw(&app,&f);
    assert(app.page==PICK && app.spot<0 && app.count==1 && app.hits[0].action==CANCEL_PICK);
    assert(app.selected==selected);
    app_probe_ready(&app,true);
    tap(288,137);
    assert(app.page==HOME && app.spot==selected);

    app_probe_ready(&app,false);
    app_action(&app,FREEZE,0,0);
    app_action(&app,PHOTO,0,0);
    app_action(&app,RECORD,0,0);
    assert(!app.frozen && !app.storage_cmd && !app.starting);
    app.recording=true;
    app_probe_ready(&app,false);
    assert(app.stop_pending);
    app.recording=app.stop_pending=false;
    app.frozen=true;
    app_action(&app,PHOTO,0,0);
    assert(app.storage_cmd==PHOTO);
    app_action(&app,SPOT,0,0);
    tap(80,88);
    tap(288,137);
    assert(app.page==HOME && app.frozen && app.spot!=selected);
    puts("PASS: probe failure cancels stale selection and capture; frozen selection and capture remain available");
}

static void test_comparison_readings(void)
{
    thermal_t frame={0};
    frame.valid[0]=3;
    frame.raw[0]=1002;
    frame.raw[1]=1003;
    frame.samples[0]=frame.samples[1]=1500;
    int16_t pixels[]={0,1};
    point_comparison_t measured=thermal_compare(&frame,pixels);
    assert(measured.tenths[0]==200 && measured.tenths[1]==201 && measured.difference==0);
    frame.raw[0]=1501;
    frame.raw[1]=(uint16_t)-124;
    measured=thermal_compare(&frame,pixels);
    assert(measured.tenths[0]==300 && measured.tenths[1]==-25 && measured.difference==-325);
    FILE *file=tmpfile();
    assert(file && write_comparison_csv(file,&measured));
    rewind(file);
    char row[160];
    assert(fgets(row,sizeof row,file) &&
           !strcmp(row,"a_row,a_col,a_temperature_c,b_row,b_col,b_temperature_c,b_minus_a_c\n"));
    assert(fgets(row,sizeof row,file) && !strcmp(row,"1,1,30.0,1,2,-2.5,-32.5\n"));
    fclose(file);

    frame.valid[0]=1;
    frame.overrange[0]=2;
    measured=thermal_compare(&frame,pixels);
    assert(measured.overrange[1] && !measured.overrange[0] && measured.tenths[1]==INVALID_TENTHS &&
           measured.difference==INVALID_TENTHS);
    file=tmpfile();
    assert(file && write_comparison_csv(file,&measured));
    rewind(file);
    assert(fgets(row,sizeof row,file));
    assert(fgets(row,sizeof row,file) && !strcmp(row,"1,1,30.0,1,2,,\n"));
    pixels[1]=-1;
    measured=thermal_compare(NULL,pixels);
    assert(measured.tenths[0]==INVALID_TENTHS && measured.tenths[1]==INVALID_TENTHS);
    assert(!write_comparison_csv(file,&measured));
    fclose(file);
    puts("PASS: two raw points, signed difference, overrange and one-based comparison CSV");
}

static void test_comparison_controls(void)
{
    for (int rotate=0;rotate<2;++rotate) for (int flip=0;flip<4;++flip) {
        app_init(&app);
        app.touch=app.mounted=true;
        app.prefs.rotate=rotate;
        app.flip=flip;
        app.spot=18;
        app.corner=55;
        app.page=MEASURE;
        tap(rotate ? WIDTH-1-237 : 237,rotate ? HEIGHT-1-137 : 137);
        assert(app.page==COMPARE && !app_comparison_ready(&app) && !app.compare_target_b);

        int left=rotate ? WIDTH-1 : 0, top=rotate ? HEIGHT-1-COMPARE_TOP : COMPARE_TOP;
        int right=rotate ? WIDTH-COMPARE_RIGHT : COMPARE_RIGHT-1;
        int bottom=rotate ? HEIGHT-COMPARE_BOTTOM : COMPARE_BOTTOM-1;
        int index=(flip&1 ? COLS-1 : 0)+(flip&2 ? (ROWS-1)*COLS : 0);
        tap(left,top);
        assert(app.compare_points[0]==index && app.compare_points[1]<0 && app.compare_target_b);
        tap(rotate ? WIDTH-1-COMPARE_RIGHT : COMPARE_RIGHT,top);
        assert(app.compare_points[1]<0);
        tap(right,bottom);
        assert(app.compare_points[1]==PIXELS-1-index && app_comparison_ready(&app));

        int footer_y=rotate ? HEIGHT-1-222 : 222;
        tap(rotate ? WIDTH-1-194 : 194,footer_y);
        assert(app.compare_points[1]==index);
        tap(rotate ? WIDTH-1-278 : 278,footer_y);
        assert(app.storage_cmd==COMPARE_EXPORT);
        app_action(&app,COMPARE_SWAP,0,0);
        assert(app.compare_points[1]==index);
        app.storage_cmd=0;
        app.mounted=false;
        app_action(&app,COMPARE_EXPORT,0,0);
        assert(!app.storage_cmd);
        app.mounted=true;

        tap(rotate ? WIDTH-1-273 : 273,rotate ? HEIGHT-1-17 : 17);
        assert(app.frozen && app.page==COMPARE);
        app_probe_ready(&app,false);
        tap(right,bottom);
        assert(app.compare_points[1]==PIXELS-1-index);
        app_action(&app,FREEZE,0,0);
        assert(!app.frozen && !app_comparison_export_ready(&app));
        app_probe_ready(&app,true);
        ui_draw(&app,&f);
        app_touch(&app,(touch_t){DOWN,left,top,0});
        assert(app.pressed==SELECT);
        app_probe_ready(&app,false);
        app_touch(&app,(touch_t){UP,left,top,1});
        assert(app.compare_points[1]==PIXELS-1-index);
        app_action(&app,BACK,0,0);
        assert(app.page==MEASURE && app.spot==18 && app.corner==55);
    }

    app_init(&app);
    app.page=REVIEW_TOOLS;
    app.reviewing=app.touch=true;
    app.live_missing=true;
    tap(268,20);
    assert(app.page==COMPARE && app_instrument_mode(&app)==PAUSED_MODE);
    tap(10,52);
    tap(38,78);
    assert(app.compare_points[0]==65 && app.compare_points[1]==197);
    app_action(&app,FREEZE,0,0);
    assert(!app.frozen);
    tap(32,18);
    assert(app.page==REVIEW_TOOLS && app.reviewing);
    puts("PASS: comparison touch bounds, mirror, rotation, freeze, probe loss, export guard and offline review");
}

static void test_temperature_trend(void)
{
    app_init(&app);
    app.touch=app.frozen=true;
    app.page=MEASURE;
    tap(80,207);
    assert(app.page==TEMP_TREND && app_instrument_mode(&app)==THERMAL_MODE);
    thermal_t frame=f;
    frame.center_tenths=-12;
    app.now=100;
    app_trend_tick(&app,&frame,1);
    assert(app.trend.count==1 && app.trend.values[TREND_POINTS-1]==-12);
    app.now=950;
    app_trend_tick(&app,&frame,2);
    assert(app.trend.count==1);
    app.now=1100;
    app_trend_tick(&app,&frame,1);
    assert(app.trend.count==2 && app.trend.values[TREND_POINTS-1]==INVALID_TENTHS);
    frame.center_tenths=303;
    app.now=4102;
    app_trend_tick(&app,&frame,2);
    assert(app.trend.count==5 && app.trend.values[TREND_POINTS-1]==303);
    assert(app.trend.values[TREND_POINTS-5]==-12 && app.trend.values[TREND_POINTS-3]==INVALID_TENTHS);
    int low,high;
    assert(trend_bounds(&app.trend,&low,&high) && low==-12 && high==303);
    app_action(&app,TREND_EXPORT,0,0);
    assert(!app.storage_cmd);
    app.mounted=app.busy=true;
    app_action(&app,TREND_EXPORT,0,0);
    assert(!app.storage_cmd);
    app.busy=false;
    tap(265,216);
    assert(app.storage_cmd==TREND_EXPORT && app.trend.count==5);
    app.storage_cmd=0;
    app.now=71000;
    app_trend_tick(&app,NULL,2);
    assert(app.trend.count==TREND_POINTS);
    for (int i=0;i<TREND_POINTS;i++) assert(app.trend.values[i]==INVALID_TENTHS);
    app_action(&app,TREND_EXPORT,0,0);
    assert(!app.storage_cmd);

    tap(104,215);
    assert(app.trend_peak && !app.trend.count);
    frame.peak=3501;
    app_trend_tick(&app,&frame,2);
    assert(app.trend.values[TREND_POINTS-1]==700);
    tap(189,216);
    assert(app.trend_peak && !app.trend.count);
    tap(36,17);
    assert(app.page==MEASURE && app.frozen);
    app.spot=0;
    app.corner=32;
    tap(80,207);
    frame.raw[0]=1250;
    frame.raw[32]=1500;
    app_trend_tick(&app,&frame,3);
    assert(!app.trend_peak && app.trend.values[TREND_POINTS-1]==275);
    puts("PASS: trend sources, temperature range, sampling gaps, export guards and frozen view");
}

static void test_overrange(void)
{
    thermal_t frame, restored;
    uint16_t raw[PIXELS];
    const uint16_t defects[MAX_BAD]={12,UINT16_MAX};
    for (int i=0;i<PIXELS;++i) raw[i]=25*50;
    raw[0]=251*50;
    raw[13]=THERMAL_MAX_C*50;
    assert(thermal_process(raw,defects,&frame));
    assert(!frame.overrange_count && thermal_point(&frame,0)==2510 && thermal_point(&frame,13)==2600);
    for (int i=1;i<=12;++i) raw[i]=THERMAL_MAX_C*50+1;
    int center=(ROWS/2-1)*COLS+COLS/2-1;
    raw[center]=270*50;
    assert(thermal_process(raw,defects,&frame));
    assert(frame.overrange_count==12 && frame.repaired==1 && frame.peak==260*50);
    assert(overrange_at(&frame,1) && !valid_at(&frame,1) && !overrange_at(&frame,12));
    assert(thermal_point(&frame,0)==2510 && thermal_point(&frame,1)==INVALID_TENTHS);
    assert(thermal_point_overrange(&frame,-1) && thermal_point(&frame,-1)==INVALID_TENTHS);
    region_t region=thermal_region(&frame,0,13);
    assert(region.overrange && region.count==2 && region.lo==2510 && region.hi==2600);

    app_init(&app);
    app.page=HOME;
    sample_t saved;
    sample_encode(&saved,&app,&frame,0);
    assert(saved.raw[12]==NO_TEMP && saved.raw[1]==raw[1]);
    assert(sample_decode(&saved,&restored));
    assert(restored.overrange_count==frame.overrange_count &&
           !memcmp(restored.overrange,frame.overrange,sizeof frame.overrange));
    FILE *file=tmpfile();
    assert(file && write_csv(file,&saved));
    rewind(file);
    char row[256];
    assert(fgets(row,sizeof row,file) && !strncmp(row,"251.00,,",8) &&
           strstr(row,",260.00,") && !strstr(row,"260.02"));
    fclose(file);

    uint16_t palette[256];
    ui_palette(palette,0);
    thermal_draw(canvas,WIDTH,&frame,HEATMAP_SCALE,1,palette,40);
    int x=(COLS-1-1)*HEATMAP_SCALE;
    assert(canvas[x]==0xf81f && canvas[x+2]==0x4809);

    for (int i=0;i<PIXELS;++i) raw[i]=280*50;
    assert(thermal_process(raw,defects,&frame));
    assert(frame.overrange_count==PIXELS-1 && frame.peak_index<0 && frame.cold_index<0);
    thermal_scale_t scale={.low=20*50,.high=30*50};
    thermal_stabilize(&scale,&frame);
    assert(scale.low==0 && scale.high==0 && frame.high>frame.low);
    sample_encode(&saved,&app,&frame,0);
    assert(sample_decode(&saved,&restored) && restored.overrange_count==PIXELS-1 && restored.peak_index<0);
    app.page=TEMP_TREND;
    app.trend_peak=true;
    app_watch_tick(&app,&frame,1,app.now);
    app_trend_tick(&app,&frame,1);
    assert(app.trend.values[TREND_POINTS-1]==INVALID_TENTHS && !app.watch.ready);
    for (int i=0;i<PIXELS;++i) raw[i]=24*50;
    assert(thermal_process(raw,defects,&frame) && !frame.overrange_count && frame.peak==24*50);
    thermal_stabilize(&scale,&frame);
    assert(scale.low<24*50 && scale.high>24*50);
    for (int i=0;i<=MAX_BAD;++i) raw[i]=NO_TEMP;
    assert(!thermal_process(raw,defects,&frame));
    puts("PASS: 251 C, exact upper limit, partial/full overrange, recovery, archive, CSV and real invalid frames");
}

static void test_hot_monitor(void)
{
    app_init(&app);
    app.page=WATCH_SETTINGS;
    app.draft_watch_threshold=-37;
    app_action(&app,WATCH_MINUS_FIVE,0,0);
    assert(app.draft_watch_threshold==-38 && !watch_threshold_valid(-39));
    app_action(&app,WATCH_SAVE,0,0);
    app_watch_saved(&app,true);
    thermal_t edge=f;
    edge.peak=-38*50;
    app.now=100;
    app_watch_tick(&app,&edge,1,app.now-1000u);
    assert(!app.watch.ready && !app.watch.have_peak);
    app_watch_tick(&app,&edge,1,app.now-WATCH_STALE_MS);
    assert(!app.watch.ready);
    for (unsigned i=0;i<6;++i) {
        if (i==3) edge.peak=-40*50;
        app.now+=250;
        app_watch_tick(&app,&edge,i+2,app.now);
        assert(app.watch.alerted==(i>=2 && i<5));
    }
    uint32_t last=app.now;
    app.now+=WATCH_STALE_MS;
    app_watch_tick(&app,&edge,7,last);
    assert(!app.watch.ready && app.watch.have_peak);
    puts("PASS: stale entry across clock wrap, minimum threshold alarm and release");
    thermal_t frame=f;
    hot_monitor_t monitor={0};
    frame.peak=51*50;
    assert(hot_monitor_update(&monitor,&frame,1,0,50) && monitor.pending && !monitor.alerted);
    assert(!hot_monitor_update(&monitor,&frame,1,600,50) && !monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,2,700,50) && !monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,3,950,50) && !monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,4,1200,50) && monitor.alerted);
    frame.peak=49*50;
    assert(hot_monitor_update(&monitor,&frame,5,1450,50) && monitor.alerted && !monitor.pending);
    frame.peak=48*50;
    assert(hot_monitor_update(&monitor,&frame,6,1700,50) && monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,7,1950,50) && monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,8,2200,50) && !monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,8,2950,50) && !monitor.ready && monitor.peak==51*50);
    assert(!hot_monitor_update(&monitor,&frame,8,3000,50) && !monitor.ready);
    frame.peak_index=-1;
    frame.overrange_count=PIXELS;
    assert(hot_monitor_update(&monitor,&frame,9,3050,50) && monitor.ready && monitor.current_overrange);
    assert(hot_monitor_update(&monitor,&frame,10,3300,50) && !monitor.alerted);
    assert(hot_monitor_update(&monitor,&frame,11,3550,50) && monitor.alerted && monitor.peak_overrange);
    assert(hot_monitor_update(&monitor,NULL,11,3600,50) && !monitor.alerted && !monitor.ready &&
           monitor.peak_overrange);

    for (int rotate=0;rotate<2;++rotate) {
        app_init(&app);
        app.touch=app.frozen=true;
        app.prefs.rotate=rotate;
        app.page=MEASURE;
        tap(rotate ? WIDTH-1-237 : 237,rotate ? HEIGHT-1-206 : 206);
        assert(app.page==HOT_MONITOR && app.frozen && app_instrument_mode(&app)==THERMAL_MODE);
        app.now=900000;
        app_idle_tick(&app);
        assert(app.idle==SCREEN_AWAKE);
        app_watch_tick(&app,&f,1,app.now);
        assert(app.watch.have_peak);
        tap(rotate ? WIDTH-1-80 : 80,rotate ? HEIGHT-1-221 : 221);
        assert(app.page==WATCH_SETTINGS && app.draft_watch_threshold==WATCH_DEFAULT_C);
        tap(rotate ? WIDTH-1-274 : 274,rotate ? HEIGHT-1-126 : 126);
        assert(app.draft_watch_threshold==WATCH_DEFAULT_C+5);
        tap(rotate ? WIDTH-1-40 : 40,rotate ? HEIGHT-1-17 : 17);
        assert(app.page==HOT_MONITOR && app.watch_threshold==WATCH_DEFAULT_C);
        app_action(&app,WATCH_EDIT,0,0);
        app_action(&app,WATCH_PLUS_FIVE,0,0);
        app_action(&app,WATCH_SAVE,0,0);
        assert(app.watch_save);
        app_watch_saved(&app,false);
        assert(app.page==WATCH_SETTINGS && app.watch_threshold==WATCH_DEFAULT_C);
        app_action(&app,WATCH_SAVE,0,0);
        app_watch_saved(&app,true);
        assert(app.page==HOT_MONITOR && app.watch_threshold==WATCH_DEFAULT_C+5 && app.watch.have_peak);
        app_action(&app,BACK,0,0);
        app.now+=181000;
        app_idle_tick(&app);
        assert(app.page==MEASURE && app.idle==SCREEN_DIMMED && app.frozen);
        app_activity(&app);
        app_action(&app,WATCH_OPEN,0,0);
        assert(!app.watch.have_peak && app.watch_threshold==WATCH_DEFAULT_C+5);
    }
    puts("PASS: hot monitor dwell, hysteresis, stale frames, saturation, settings and standby in both rotations");
}

static void test_trend_csv(void)
{
    trend_t data={0};
    FILE *fp=tmpfile();
    assert(fp);
    trend_push(&data,100,TREND_INTERVAL_MS,INVALID_TENTHS);
    assert(!write_trend_csv(fp,&data,TREND_PEAK) && ftell(fp)==0);
    trend_push(&data,1100,TREND_INTERVAL_MS,-3);
    trend_push(&data,3100,TREND_INTERVAL_MS,233);
    assert(write_trend_csv(fp,&data,TREND_PEAK));
    rewind(fp);
    char csv[180];
    size_t n=fread(csv,1,sizeof csv-1,fp);
    csv[n]='\0';
    assert(!strcmp(csv,"seconds_from_latest,temperature_c,source\n"
        "-3,,frame_max\n-2,-0.3,frame_max\n-1,,frame_max\n0,23.3,frame_max\n"));
    fclose(fp);
    puts("PASS: trend CSV timing, missing readings, negative decimals and source");
}

static void test_notice_contact(void)
{
    for (int rotate=0;rotate<2;rotate++) {
        app_init(&app);
        app.touch=true;
        app.page=PICK;
        app.frozen=true;
        app.prefs.rotate=rotate;
        int x=rotate ? 219 : 100,y=rotate ? 49 : 190;
        ui_draw(&app,&f);
        app_touch(&app,(touch_t){DOWN,x,y,0});
        assert(app.pressed==SELECT);
        app_notice(&app,"设置已保存");
        ui_draw(&app,&f);
        app.notice=NULL;
        ui_draw(&app,&f);
        app_touch(&app,(touch_t){UP,x,y,2000});
        assert(!app.held && app.selected<0);
        app_notice(&app,"设置已保存");
        ui_draw(&app,&f);
        app_touch(&app,(touch_t){DOWN,x,y,2010});
        app_touch(&app,(touch_t){.kind=CANCEL});
        assert(!app.held && !app.notice_contact);
        app_touch(&app,(touch_t){DOWN,x,rotate ? 139 : 100,2020});
        app_touch(&app,(touch_t){UP,x,rotate ? 139 : 100,2030});
        assert(app.selected>=0);
    }
    puts("PASS: notice appears mid-contact, expiry, cancel and unaffected point selection in both rotations");
}

static void test_taps(void)
{
    app_init(&app);
    app.page=HOME;
    app_touch(&app,(touch_t){.kind=CONNECTED});
    assert(app.page==LAUNCHER && app.touch && !app.count);
    tap(50,90); assert(app.page==HOME);
    tap(128,120); assert(!app.bar);
    tap(300,80); assert(app.bar);
    tap(300,48); assert(app.full && !app.bar);
    tap(319,239); assert(app.bar && app.full);
    tap(4,20); assert(!app.bar);
    tap(290,18); tap(290,90); assert(app.frozen && app.bar);
    tap(290,30); assert(!app.full && !app.bar && app.frozen);
    tap(290,50); tap(290,12); assert(app.page==THERMAL_SETTINGS && !app.bar);
    tap(60,65); tap(225,60); assert(app.page==PICK);
    tap(255,215); assert(app.selected==767 && !app.bar);
    tap(283,130); assert(app.spot==767 && app.page==HOME);
    assert(pixel_at(0,24,3)==767 && pixel_at(256,24,0)==-1);
    ui_draw(&app,&f);
    app_touch(&app,(touch_t){DOWN,300,30,0});
    app_touch(&app,(touch_t){DOWN,123,100,0});
    app_touch(&app,(touch_t){UP,300,30,0});
    assert(!app.bar);
    app_touch(&app,(touch_t){LOST,0,0,0});
    assert(!app.touch && !app.frozen && app.page==LAUNCHER);
    app_init(&app);
    app.touch=true;
}
static unsigned config = 0xa004, writes;
static bool backup(uint16_t word) { return word == config; }
static bool deny(uint16_t word) { (void)word; return false; }
static bool sleeping, mic_on, fail_sleep, fail_start, fail_wake;
static int starts, stops;
bool mic_start(void)
{
    assert(sleeping && !mic_on);
    ++starts;
    mic_on=!fail_start;
    return mic_on;
}
void mic_stop(void)
{
    assert(sleeping && mic_on);
    ++stops;
    mic_on=false;
}
static int address = 0x66, syncs, mode, after, status, broken;

bool bus_select(uint8_t a) { return a == address; }
void bus_release(void) {}
void MLX90642_Wait_ms(uint16_t ms) { (void)ms; }
int MLX90642_Config(uint8_t a,uint16_t r,uint16_t v)
{
    assert(a == address && r == 0x11f0 && (v & ~7) == 0xa000);
    ++writes;
    config = v;
    return 0;
}
int MLX90642_I2CCmd(uint8_t a, uint16_t cmd)
{
    assert(a==address && !mic_on && !sleeping);
    if (cmd==MLX90642_SLEEP_CMD) {
        if (fail_sleep) return -1;
        sleeping=true;
        return 0;
    }
    assert(cmd == MLX90642_START_SYNC_MEAS_CMD);
    ++syncs;
    status = 0x0100;
    return 0;
}
int MLX90642_WakeUp(uint8_t a)
{
    assert(a==address && !mic_on && sleeping);
    if (fail_wake) return -1;
    sleeping=false;
    return 0;
}
int MLX90642_I2CRead(uint8_t a, uint16_t r, uint16_t n, uint16_t *out)
{
    assert(a == address);
    if (broken) return -1;
    switch (r) {
    case 0x11fe: *out = address == 0x33 ? 0 : address; break;
    case 0xfff8: assert(n == 2); out[0] = 0x0100; out[1] = 0x0510; break;
    case 0x11f4: *out = mode; break;
    case 0x11f0: *out = config; break;
    case 0xf078: assert(n == 4); memcpy(out, bad, sizeof bad); break;
    case 0x3c14: *out = status; break;
    case 0x342c:
        assert(n == 1 || n == PIXELS);
        memcpy(out, image, n*2);
        status = n == 1 ? 0 : after;
        break;
    default: assert(0 && "unexpected register");
    }
    return 0;
}

static void test_bus(void)
{
    sensor_t s;
    uint16_t data[PIXELS];
    address = -1;
    assert(sensor_open(&s) == SENSOR_ABSENT);
    address = 0x66;
    mode = 0x0100;
    assert(sensor_open(&s) == SENSOR_FORMAT && syncs == 0);
    mode = 0;
    assert(sensor_open(&s) == SENSOR_WAIT && s.address == 0x66 && s.hz == 8);
    assert(sensor_read(&s, data) == SENSOR_FRAME && !memcmp(image,data,sizeof image));
    assert(sensor_read(&s, data) == SENSOR_WAIT);
    assert(!writes && sensor_rate(&s, 8, backup) && !writes);
    assert(!sensor_rate(&s, 16, deny) && !writes);
    assert(!sensor_rate(&s, 32, backup) && !writes);
    assert(sensor_rate(&s, 16, backup) && s.hz == 16);
    // Continuous 16 Hz has a very short DSP-idle window.
    status = 0x101;
    after = 1;
    assert(sensor_read(&s, data) == SENSOR_FRAME && s.before == 0x101 && s.after == 1);
    status = 0x300;
    assert(sensor_read(&s, data) == SENSOR_WAIT && status == 0x300);
    status = 0x100;
    after = 0x201;
    assert(sensor_read(&s, data) == SENSOR_OVERLAP);
    status = 0x100;
    after = 0x200;
    assert(sensor_read(&s, data) == SENSOR_OVERLAP);
    status = 0x100;
    after = 0x101;
    assert(sensor_read(&s, data) == SENSOR_OVERLAP);
    assert(sensor_rate(&s, 4, backup) && s.hz == 4);
    assert(sensor_rate(&s, 8, backup) && s.hz == 8 && writes == 3);
    status = 0x101;
    assert(sensor_read(&s, data) == SENSOR_WAIT);
    status = 0x100;
    after = 0x100;
    assert(sensor_read(&s, data) == SENSOR_OVERLAP);
    after = 1;
    assert(sensor_read(&s, data) == SENSOR_FRAME);
    broken = 1;
    assert(sensor_read(&s, data) == SENSOR_IO);
    assert(sensor_open(&s) == SENSOR_IO);
    broken = after = 0;
    address = 0x33;
    mode = 0x0800;
    assert(sensor_open(&s) == SENSOR_WAIT && s.address == 0x33 && s.step);
    assert(sensor_read(&s, data) == SENSOR_FRAME && syncs == 3);
}

static void test_instrument(void)
{
    unsigned saved=writes;
    sensor_t s={.hz=8,.address=address};
    instrument_t m={0};
    assert(instrument_switch(&m,AUDIO_MODE,NULL,0)==SLEEP_FAILED);
    fail_sleep=true;
    assert(instrument_switch(&m,AUDIO_MODE,&s,0)==SLEEP_FAILED);
    assert(!sleeping && !starts);
    fail_sleep=false;
    assert(instrument_switch(&m,AUDIO_MODE,&s,0)==SETTLING);
    assert(sleeping && !starts);
    assert(instrument_switch(&m,THERMAL_MODE,&s,60)==WAKING);
    assert(!sleeping && !starts);
    assert(instrument_switch(&m,AUDIO_MODE,&s,100)==SETTLING);
    assert(instrument_switch(&m,AUDIO_MODE,&s,235)==MODE_OK);
    assert(instrument_switch(&m,AUDIO_MODE,&s,260)==MODE_OK);
    assert(starts==1 && mic_on && sleeping);
    assert(instrument_switch(&m,PAUSED_MODE,&s,300)==MODE_OK);
    assert(!mic_on && sleeping && stops==1);
    fail_start=true;
    assert(instrument_switch(&m,AUDIO_MODE,&s,350)==MIC_FAILED);
    assert(!mic_on && sleeping);
    fail_start=false;
    assert(instrument_switch(&m,AUDIO_MODE,&s,400)==MODE_OK);
    fail_wake=true;
    assert(instrument_switch(&m,THERMAL_MODE,&s,500)==WAKE_FAILED);
    assert(sleeping && !mic_on && stops==2);
    fail_wake=false;
    assert(instrument_switch(&m,THERMAL_MODE,&s,600)==WAKING);
    assert(!sleeping && !mic_on && writes==saved);
    assert(instrument_switch(&m,THERMAL_MODE,&s,700)==MODE_OK);
    // A timer wrap during a slow measurement must not start the ADC early.
    s.hz=2;
    assert(instrument_switch(&m,AUDIO_MODE,&s,UINT32_MAX-100)==SETTLING);
    assert(instrument_switch(&m,AUDIO_MODE,&s,408)==SETTLING);
    assert(instrument_switch(&m,AUDIO_MODE,&s,409)==MODE_OK);
    assert(instrument_switch(&m,THERMAL_MODE,&s,500)==WAKING);
    assert(!sleeping && !mic_on && writes==saved);
    puts("PASS: MLX sleep before mic, cancel, pause, retry, mic off before wake, no EEPROM writes");
}

static void test_album_sleep(void)
{
    unsigned saved=writes;
    sensor_t sensor={.hz=16,.address=address};
    instrument_t m={0};
    app_t a;
    app_init(&a);
    a.touch=a.mounted=true;
    a.page=LAUNCHER;
    app_action(&a,PAGE_BASE+ALBUM,0,0);
    assert(a.page==ALBUM && a.storage_cmd==LIST && app_instrument_mode(&a)==PAUSED_MODE);
    fail_sleep=true;
    assert(instrument_switch(&m,app_instrument_mode(&a),&sensor,0)==SLEEP_FAILED);
    assert(!sleeping && !mic_on);
    fail_sleep=false;
    assert(instrument_switch(&m,app_instrument_mode(&a),&sensor,1)==MODE_OK && sleeping);
    a.storage_cmd=0;
    // File open, video pause, review submenus, shared pick/editor pages and
    // returning to the list must not trigger a second sleep or an early wake.
    const page_t pages[]={PREVIEW,PLAYER,REVIEW,REVIEW_TOOLS,PICK,EDIT};
    for (unsigned i=0;i<sizeof pages/sizeof *pages;i++) {
        a.page=pages[i];
        a.reviewing=true;
        a.playing=a.page==PLAYER;
        assert(app_instrument_mode(&a)==PAUSED_MODE);
        assert(instrument_switch(&m,app_instrument_mode(&a),&sensor,100+i)==MODE_OK);
        assert(sleeping && !mic_on);
    }
    review_leave(&a);
    assert(a.page==ALBUM && app_instrument_mode(&a)==PAUSED_MODE);
    app_action(&a,BACK,0,0);
    assert(a.page==LAUNCHER && app_instrument_mode(&a)==PAUSED_MODE);
    app_action(&a,PAGE_BASE+HOME,0,0);
    assert(a.page==HOME && app_instrument_mode(&a)==THERMAL_MODE);
    fail_wake=true;
    assert(instrument_switch(&m,app_instrument_mode(&a),&sensor,120)==WAKE_FAILED && sleeping);
    fail_wake=false;
    assert(instrument_switch(&m,app_instrument_mode(&a),&sensor,1120)==WAKING && !sleeping);
    assert(writes==saved);
    a.page=PICK; assert(app_instrument_mode(&a)==THERMAL_MODE);
    a.page=EDIT; assert(app_instrument_mode(&a)==THERMAL_MODE);
    a.page=LAUNCHER; assert(app_instrument_mode(&a)==PAUSED_MODE);
    a.page=SPECTRUM; assert(app_instrument_mode(&a)==AUDIO_MODE);
    a.sound.paused=true; assert(app_instrument_mode(&a)==PAUSED_MODE);
    a.page=ALBUM;
    a.recording=true; assert(app_instrument_mode(&a)==THERMAL_MODE);
    a.recording=false; a.starting=true; assert(app_instrument_mode(&a)==THERMAL_MODE);
    a.starting=false; a.stop_pending=true; assert(app_instrument_mode(&a)==THERMAL_MODE);
    puts("PASS: archive sleep across playback, preview, measurement, sleep/wake failures and recording lock");
}

static void test_spectrum(void)
{
    static fft_t fft;
    static levels_t data;
    int16_t input[AUDIO_BLOCK][2];
    spectrum_t row;
    app_init(&app);
    app.touch=true;
    assert(app.page==LAUNCHER);
    app.recording=true;
    tap(230,75);
    assert(app.page==LAUNCHER);
    app.recording=false;
    tap(159,75); // The gutter does not select either instrument.
    assert(app.page==LAUNCHER);
    tap(230,75);
    assert(app.page==SPECTRUM && app.sound.cursor==-1);
    sound_t *v=&app.sound;
    v->data=&data;
    assert(sound_end(v)==256 && bin_hz(sound_end(v))==2000);
    tap(40,213); tap(235,166);
    assert(!v->choosing && sound_end(v)==256);
    for (int ch=0;ch<2;++ch) {
        fft_init(&fft);
        int frames=0;
        for (int i=0;i<100;++i) {
            for (int j=0;j<AUDIO_BLOCK;++j) {
                double phase=6.283185307179586*(i*AUDIO_BLOCK+j)/SAMPLE_HZ;
                input[j][ch]=3000+(int16_t)lround(16384*sin(1000*phase)+4096*cos(250*phase));
                input[j][1-ch]=123;
            }
            if (fft_feed(&fft,input,&row)) {
                ++frames;
                assert(row.db10[128]==-60 && row.db10[32]==-181);
                assert(row.db10[0]==-1200);
                sound_push(v,&row);
                assert(sound_peak(v)==128 && bin_hz(sound_peak(v))==1000);
            }
        }
        assert(frames==9);
    }
    tap(200,210);
    assert(v->hold);
    fft_init(&fft);
    memset(input,0,sizeof input);
    for (int i=0;i<13;++i) assert(fft_feed(&fft,input,&row)==(i==12));
    sound_push(v,&row);
    assert(sound_peak(v)<0 && data.peak.db10[128]==-60);
    tap(200,210);
    assert(!v->hold && data.peak.db10[128]==-1200);
    tap(170,49);
    assert(v->cursor==-1); // The readout row is outside the plot.
    tap(170,98);
    assert(v->cursor==128 && bin_hz(v->cursor)==1000);
    tap(200,210);
    assert(v->cursor==-1);
    tap(115,215);
    assert(v->water);
    tap(200,210);
    assert(v->four_seconds);
    for (int i=0;i<95;++i) sound_push(v,&row);
    assert(data.count==HISTORY && data.history[0][0]==120);
    tap(276,215);
    unsigned head=data.head;
    sound_push(v,&row);
    assert(v->paused && data.head==head);
    const int expected_hz[]={500,1000,2000,4000,8000};
    for (int i=4;i>=0;--i) {
        tap(40,213);
        assert(v->choosing);
        tap(80+156*(i%2),66+49*(i/2));
        assert(!v->choosing && v->span==i && v->paused);
        tap(282,102);
        assert(bin_hz(v->cursor)==expected_hz[i]);
        tap(116,215);
        ui_draw(&app,&f);
        tap(116,215);
    }
    tap(280,218);
    assert(!v->paused);
    v->error="error";
    tap(150,162);
    assert(!v->error);
    tap(75,18); // The full standard back target is available.
    assert(app.page==LAUNCHER);
    tap(230,75);
    assert(app.page==SPECTRUM && bin_hz(sound_end(v))==2000);
    app_touch(&app,(touch_t){LOST,0,0,0});
    assert(app.page==LAUNCHER && !app.touch);
    app_init(&app);
    app.touch=true;
    puts("PASS: 16 kHz stereo slots, DC, 2048 FFT, 1 kHz -6.0 dBFS, 250 Hz -18.1 dBFS, 2 kHz default, five spans, hold, cursor, waterfall, pause and touch loss");
}

static void test_recovery(void)
{
    uint32_t captured=UINT32_MAX-500;
    assert(sensor_frame_fresh(captured+SENSOR_FRAME_TIMEOUT_MS-1,captured));
    assert(!sensor_frame_fresh(captured+SENSOR_FRAME_TIMEOUT_MS,captured));
    app_t a;
    app_init(&a);
    a.page=HOME;
    a.hz=16;
    a.touch=true;
    a.prefs.color=2;
    sensor_t s={.writable=true,.hz=16};
    assert(sensor_recovery(&s,SENSOR_OVERLAP,0)==8);
    assert(sensor_recovery(&s,SENSOR_WAIT,4)==4);
    assert(sensor_recovery(&s,SENSOR_IO,8)==0);
    assert(sensor_recovery(&s,SENSOR_ABSENT,8)==0);
    s.hz=4;
    assert(sensor_recovery(&s,SENSOR_INVALID,8)==8);
    assert(sensor_recovery(&s,SENSOR_WAIT,4)==0);
    assert(sensor_recovery(&s,SENSOR_WAIT,0)==0);
    s.writable=false;
    assert(sensor_recovery(&s,SENSOR_WAIT,8)==0);
    app_probe_ready(&a,false);
    ui_fault(&a,"timeout",0);
    assert(a.count==2 && a.hits[0].action==BACK && a.hits[1].action==OPEN && !a.apply);
    app_touch(&a,(touch_t){DOWN,30,12,0});
    app_touch(&a,(touch_t){UP,30,12,1});
    assert(a.page==LAUNCHER && a.live_missing);
    a.mounted=true;
    app_action(&a,PAGE_BASE+ALBUM,0,0);
    assert(a.page==ALBUM && a.storage_cmd==LIST);
    a.storage_cmd=0;
    a.page=HOME;
    a.recording=true;
    ui_fault(&a,"timeout",8);
    assert(!a.count);
    a.recording=false;
    ui_fault(&a,"timeout",8);
    assert(a.count==3 && !a.apply);
    app_touch(&a,(touch_t){DOWN,80,202,0});
    app_touch(&a,(touch_t){UP,160,115,1});
    assert(!a.apply);
    ui_fault(&a,"timeout",8);
    app_touch(&a,(touch_t){DOWN,80,202,2});
    app_touch(&a,(touch_t){UP,80,202,3});
    assert(a.apply && a.target_hz==8 && !a.resetting && a.draft.color==2);
    a.waiting=true;
    ui_fault(&a,"timeout",8);
    assert(!a.count);
    app_applied(&a,false);
    ui_fault(&a,"timeout",8);
    assert(a.count==3 && !a.apply);
    a.hz=8;
    ui_fault(&a,"timeout",8);
    assert(a.count==2 && a.hits[0].action==BACK && a.hits[1].action==OPEN);
    a.original_hz=4;
    ui_fault(&a,"timeout",4);
    app_touch(&a,(touch_t){DOWN,80,202,4});
    app_probe_ready(&a,true);
    ui_draw(&a,&f);
    app_touch(&a,(touch_t){UP,80,202,5});
    assert(!a.apply && !a.recover_hz);
    app_action(&a,RECOVER_RATE,0,0);
    assert(!a.apply);
    ui_fault(&a,"timeout",4);
    app_touch(&a,(touch_t){DOWN,80,202,6});
    app_touch(&a,(touch_t){UP,80,202,7});
    assert(a.apply && a.target_hz==4 && a.draft.color==2);
    puts("PASS: frame timeout and wrap, tools and album while offline, explicit rate fallback and stale release");
}

static void target_tap(int i,int dx,int dy)
{
    touch_point_t t=cal_targets[i];
    tap((app.prefs.rotate ? WIDTH-1-t.x : t.x)+dx,
        (app.prefs.rotate ? HEIGHT-1-t.y : t.y)+dy);
}

static void test_calibration(void)
{
    touch_map_t identity={0};
    assert(touch_map_valid(&identity));
    assert(!touch_map_valid(&(touch_map_t){.left=30000}));
    assert(!touch_map_valid(&(touch_map_t){.top=-20,.bottom=20}));
    for (int i=0;i<WIDTH*HEIGHT;++i) {
        touch_point_t p={i%WIDTH,i/WIDTH},q=touch_correct(&identity,p);
        assert(q.x==p.x && q.y==p.y);
    }
    touch_map_t scaled={8,-8,6,-6};
    for (int k=0;k<4;++k) {
        touch_point_t t=cal_targets[k],r=t;
        r.x+=t.x<160 ? 8 : -8;
        r.y+=t.y<120 ? 6 : -6;
        touch_point_t q=touch_correct(&scaled,r);
        assert(q.x==t.x && q.y==t.y);
    }
    touch_point_t p=touch_correct(&scaled,(touch_point_t){0,239});
    assert(p.x==0 && p.y==239);
    for (int rotate=0;rotate<=1;++rotate) {
        app_init(&app);
        app.touch=true;
        app.page=MAINTENANCE;
        app.original_hz=4;
        app.hz=16;
        app.prefs.rotate=rotate;
        app.mapping=(touch_map_t){-4,-4,3,3};
        int sx=rotate ? 79 : 240,sy=rotate ? 19 : 220;
        tap(sx,rotate ? 139 : 100);
        assert(app.page==CALIBRATE && app.cal.step==0 && !app.apply);
        tap(40,120);
        assert(!app.cal.step);
        for (int i=0;i<5;++i) target_tap(i,7,-5);
        assert(app.cal.step==CAL_REVIEW && !app.cal_save && app.mapping.left==-4);
        assert(app.cal.candidate.left==7 && app.cal.candidate.right==7 &&
               app.cal.candidate.top==-5 && app.cal.candidate.bottom==-5);
        tap(rotate ? 59 : 260,sy);
        assert(app.cal_save && !app.apply);
        app_cal_saved(&app,false);
        assert(app.page==CALIBRATE && app.mapping.left==-4 && !app.cal_save);
        tap(rotate ? 59 : 260,sy);
        assert(app.cal_save);
        app_cal_saved(&app,true);
        assert(app.page==MAINTENANCE && app.mapping.left==7 && app.hz==16 && !app.apply);
        app.page=PICK;
        tap((rotate ? 319-80 : 80)+7,(rotate ? 239-96 : 96)-5);
        assert(app.selected==pixel_at(80,96,0));
        app.page=MAINTENANCE;
        tap(sx,rotate ? 139 : 100);
        for (int i=0;i<4;++i) target_tap(i,7,-5);
        target_tap(4,24,-5);
        assert(app.cal.step==4 && app.cal.retry && !app.cal_save && app.mapping.left==7);
        target_tap(4,7,-5);
        assert(app.cal.step==CAL_REVIEW && !app.cal.retry && !app.cal_save);
        tap(rotate ? 269 : 50,sy);
        assert(app.page==MAINTENANCE && app.mapping.left==7);
        tap(sx,rotate ? 139 : 100);
        tap(rotate ? 119 : 200,sy);
        assert(app.cal.step==CAL_CLEAR && !app.cal_save && app.mapping.left==7);
        tap(rotate ? 59 : 260,sy);
        assert(app.cal_save);
        app_cal_saved(&app,true);
        assert(!memcmp(&app.mapping,&identity,sizeof identity));
    }
    app.page=MAINTENANCE;
    app.prefs.rotate=false;
    tap(240,100);
    ui_draw(&app,&f);
    app_touch(&app,(touch_t){DOWN,32,32,0});
    app_touch(&app,(touch_t){UP,49,32,1});
    assert(!app.cal.step);
    target_tap(0,0,0);
    assert(app.cal.step==1);
    app_touch(&app,(touch_t){LOST,0,0,0});
    assert(!app.touch && app.page==LAUNCHER && !app.cal_save);
    app_init(&app);
    puts("PASS: calibration, 76800 identity points, scale, rotation, validation, cancel, save failure and reset");
}

static void test_corner_retry(void)
{
    // ES3C28P panel trace. The two vertical offsets used to differ by
    // 37 px, exceeding the old 24 px span check at tap four.
    const touch_point_t measured[]={{36,52},{286,55},{280,194},{36,189},{154,129}};
    calibration_t trace={0};
    for (int i=0;i<5;++i) {
        assert(cal_sample(&trace,measured[i],false));
        assert(trace.step==i+1 && !trace.retry);
    }
    assert(trace.candidate.left==4 && trace.candidate.right==-4 &&
           trace.candidate.top==15 && trace.candidate.bottom==-9);
    for (int rot=0;rot<=1;++rot) {
        app_init(&app);
        app.touch=true;
        app.prefs.rotate=rot;
        app.page=MAINTENANCE;
        // v0.2.2 rejected these on the fourth tap: the measured vertical
        // span differed by 28 px, or the diagonal residual exceeded 9 px.
        app_action(&app,CAL_START,0,0);
        for (int i=0;i<4;++i) target_tap(i,0,(i<2 ? 14 : -14)*(rot ? -1 : 1));
        assert(app.cal.step==4 && touch_map_valid(&app.cal.candidate));
        assert(app.cal.candidate.top==12 && app.cal.candidate.bottom==-12);
        target_tap(4,0,0);
        assert(app.cal.step==CAL_REVIEW);
        app_action(&app,CAL_START,0,0);
        for (int i=0;i<4;++i) target_tap(i,i%2?8:-8,i%2?8:-8);
        assert(app.cal.step==4);
        target_tap(4,0,0);
        assert(app.cal.step==CAL_REVIEW);
        for (int bad=0;bad<4;++bad) {
            app_action(&app,CAL_START,0,0);
            for (int i=0;i<4;++i) target_tap(i,i==bad ? 26 : 0,i==bad ? -25 : 0);
            assert(app.cal.step==bad && app.cal.retry && !app.cal_save);
            app_action(&app,CAL_SAVE,0,0);
            assert(!app.cal_save);
            target_tap(bad,0,0);
            assert(!app.cal.retry && app.cal.step==4);
            target_tap(4,-18,0);
            assert(app.cal.step==4 && app.cal.retry);
            target_tap(4,0,0);
            assert(app.cal.step==CAL_REVIEW && !app.cal.retry);
        }
    }
    app_init(&app);
    app.touch=true;
    app.page=MAINTENANCE;
    app_action(&app,CAL_START,0,0);
    ui_draw(&app,&f);
    app_touch(&app,(touch_t){DOWN,32,32,0});
    app_touch(&app,(touch_t){DOWN,33,31,1});
    app_touch(&app,(touch_t){DOWN,42,22,2});
    app_touch(&app,(touch_t){UP,42,22,3});
    assert(app.cal.step==1 && app.cal.corners[0].x==33 && app.cal.corners[0].y==31);
    app_init(&app);
    puts("PASS: fourth-tap regression, bounded scale, median contact, single corner and center retry, both orientations");
}

static void test_isotherm(void)
{
    const int hot=7*COLS+5, broken_cell=9*COLS+8;
    for (int i=0;i<PIXELS;i++) image[i]=20*50;
    image[hot]=40*50;
    image[0]=35*50;
    image[PIXELS-1]=35*50-1;
    image[broken_cell]=80*50;
    image[COLS-1]=(uint16_t)(-10*50);
    uint16_t defects[MAX_BAD]={broken_cell,UINT16_MAX};
    thermal_t frame;
    assert(thermal_process(image,defects,&frame));
    assert(frame.peak==40*50 && frame.peak_index==hot && !valid_at(&frame,broken_cell));
    thermal_t original=frame;
    app_t a;
    app_init(&a);
    a.page=HOME;
    a.prefs.iso=35;
    a.prefs.markers=2;
    for (int scale=8;scale<=10;scale+=2) for (int flip=0;flip<4;flip++) {
        a.full=scale==10;
        a.flip=flip;
        int x=(flip&1 ? COLS-1-hot%COLS : hot%COLS)*scale;
        int y=(flip&2 ? ROWS-1-hot/COLS : hot/COLS)*scale+(a.full?0:24);
        for (int smooth=0;smooth<2;smooth++) {
            a.prefs.smooth=smooth;
            ui_draw(&a,&frame);
            for (int dy=0;dy<scale;dy++) for (int dx=0;dx<scale;dx++)
                assert(canvas[(y+dy)*WIDTH+x+dx]==0x07ef);
            assert(!memcmp(&frame,&original,sizeof frame));
        }
        // Force all display samples high. Only valid measurements at or above
        // the threshold may light up, even when a repaired cell looks hot.
        thermal_t view=frame;
        for (int i=0;i<PIXELS;i++) view.samples[i]=50*50;
        uint16_t lut[256]={0};
        memset(canvas,0xff,sizeof canvas);
        thermal_draw(canvas,WIDTH,&view,scale,flip,lut,35);
        for (int py=0;py<HEIGHT;py++) for (int px=0;px<WIDTH;px++) {
            int col=px/scale, row=py/scale;
            if (col>=COLS || row>=ROWS) { assert(canvas[py*WIDTH+px]==0xffff); continue; }
            int cell=(flip&2 ? ROWS-1-row : row)*COLS+(flip&1 ? COLS-1-col : col);
            assert(canvas[py*WIDTH+px]==(cell==hot || cell==0 ? 0x07ef : 0));
        }
        thermal_draw(canvas,WIDTH,&view,scale,flip,lut,0);
        assert(canvas[0]==0 && canvas[(y-(a.full?0:24))*WIDTH+x]==0);
    }
    puts("PASS: raw isotherm mask, 40 C hot spot, exact threshold, invalid and negative cells, 8x/10x mirrors");
}

static void test_interpolation(void)
{
    // A linear temperature ramp has a closed-form value at every display pixel.
    // Distinct slopes catch transposed axes. Clamp at the outer sample centers.
    for (int i = 0; i < PIXELS; ++i)
        image[i] = 1000 + 16 * (i % COLS) + 32 * (i / COLS);
    assert(thermal_process(image, bad, &f));
    for (int y = 0; y < 192; ++y) {
        for (int x = 0; x < 256; ++x) {
            int u = x < 4 ? 0 : x >= 252 ? 496 : 2*x - 7;
            int v = y < 4 ? 0 : y >= 188 ? 368 : 2*y - 7;
            int expected = (1000 + u + 2*v - f.low) * 255 / (f.high - f.low);
            assert(thermal_color_index(&f, x, y) == expected);
        }
    }
    uint16_t lut[256];
    for (int i=0;i<256;++i) lut[i]=i;
    for (int flip=0;flip<4;++flip) {
        thermal_draw(canvas, WIDTH, &f, 8, flip, lut, 0);
        for (int y=0;y<192;++y)
            for (int x=0;x<256;++x)
                assert(canvas[y*WIDTH+x] == thermal_color_index(&f,flip&1 ? 255-x:x,flip&2 ? 191-y:y));
    }
    // A single hot sample requires both horizontal and vertical weighting.
    for (int i = 0; i < PIXELS; ++i) image[i] = 1000;
    image[COLS + 1] = 1800;
    assert(thermal_process(image, bad, &f));
    assert(thermal_color_index(&f, 7, 8) == (800 * 7 * 9 / 256) * 255 / 800);
    assert(f.peak == 1800 && f.center_tenths == 200);
}

static void test_auto_scale(void)
{
    thermal_scale_t s={0};
    thermal_t keep;
    unsigned jumps=0,stable_jumps=0;
    for (int start=-1;start<=1;start+=2) {
        s=(thermal_scale_t){0};
        for (int i=0;i<PIXELS;++i) image[i]=1350;
        int last=0,previous=0,base_color=0;
        for (int k=0;k<240;++k) {
            // A quiet scene with an unchanged 27 C center. The padded low
            // edge alternates between 23.98 and 24.02 C, including long runs.
            int noise=((k<120 ? k : k/5)&1) ? -start : start;
            image[0]=1300+noise;
            image[PIXELS-1]=1400+noise;
            assert(thermal_process(image,bad,&f));
            assert(f.low==(noise<0 ? 23 : 24)*50 && f.center_tenths==270);
            if (k && last!=f.low) ++jumps;
            last=f.low;
            keep=f;
            thermal_stabilize(&s,&f);
            if (k && previous!=f.low) ++stable_jumps;
            previous=f.low;
            if (!k) base_color=thermal_color_index(&f,80,80);
            assert(thermal_color_index(&f,80,80)==base_color);
            keep.low=f.low;
            keep.high=f.high;
            assert(!memcmp(&keep,&f,sizeof f));
        }
    }
    assert(jumps>240 && !stable_jumps);
    printf("PASS: 480 low-contrast frames, 23/24 C low-edge changes %u -> %u, stable center color\n",
           jumps,stable_jumps);

    int lo=s.low, hi=s.high;
    image[0]=68*50;
    assert(thermal_process(image,bad,&f));
    thermal_stabilize(&s,&f);
    assert(f.low==lo && f.high==hi && f.peak==3400 && f.peak_index==0);
    assert(thermal_color_index(&f,0,0)==255);
    sample_t saved;
    app_init(&app);
    app.page=HOME;
    app.hz=8;
    sample_encode(&saved,&app,&f,0);
    assert(sample_decode(&saved,&keep) && keep.peak==3400 && keep.high==hi);
    assert(saved.raw[0]==3400 && keep.low==lo);
    for (int range=1;range<=2;++range) {
        app.prefs.range=range;
        app.prefs.low=19; app.prefs.high=47;
        ui_draw(&app,&f);
        assert(app.low==19 && app.high==47);
    }
    // The same small, persistent source expands the scale on the second frame.
    assert(thermal_process(image,bad,&f));
    thermal_stabilize(&s,&f);
    assert(f.high==3400);
    for (int i=0;i<PIXELS;++i) image[i]=(uint16_t)(-10*50);
    assert(thermal_process(image,bad,&f));
    thermal_stabilize(&s,&f);
    assert(f.low==-650 && f.high==-350);
    image[0]=(uint16_t)(-40*50);
    assert(thermal_process(image,bad,&f));
    thermal_stabilize(&s,&f);
    assert(f.low==-650 && thermal_color_index(&f,0,0)==0);
    s=(thermal_scale_t){0};
    assert(thermal_process(image,bad,&f));
    thermal_stabilize(&s,&f);
    assert(f.low==-2000);
    app_init(&app);
    puts("PASS: one-frame spike, real hot spot, cold scene change, reset, locked/manual ranges and archive");
}

static void feed_voltage(battery_diag_t *d,int mv,bool host)
{
    int pin[BAT_BATCH];
    for (int i=0;i<BAT_BATCH;i++) pin[i]=mv/2;
    battery_diag_push(d,d->last+BAT_PERIOD,host,pin);
}

static void test_battery_diag(void)
{
    battery_diag_t d={0};
    int pin[BAT_BATCH];
    for (int i=0;i<BAT_BATCH;i++) pin[i]=1900;
    pin[0]=1800;
    pin[1]=2000;
    assert(!battery_filter_mv(0,pin,BAT_BATCH));
    battery_diag_push(&d,UINT32_MAX-119,false,pin);
    assert(d.count==1 && d.mv[BAT_POINTS-1]==3800 && d.ripple<0);
    assert(!battery_diag_due(&d,129) && battery_diag_due(&d,130));
    battery_diag_push(&d,129,false,NULL);
    assert(d.count==1 && d.continuous==1);
    for (int i=1;i<BAT_HZ;i++) feed_voltage(&d,3800,false);
    assert(d.ripple==400 && d.continuous==BAT_HZ);
    feed_voltage(&d,3800,false);
    assert(d.ripple==0);
    for (int i=0;i<300;i++) feed_voltage(&d,4200,true);
    assert(d.count==BAT_POINTS && d.host && d.mv[0]==4200 && d.mv[BAT_POINTS-1]==4200);
    // Restart the time series on USB transitions and keep abrupt changes visible.
    feed_voltage(&d,4200,false);
    assert(!d.host && d.count==1 && d.ripple<0);
    for (int i=0;i<80;i++) feed_voltage(&d,i<40 ? 3700 : 4150,false);
    assert(d.mv[BAT_POINTS-41]==3700 && d.mv[BAT_POINTS-40]==4150);
    for (int i=0;i<80;i++) feed_voltage(&d,3700+2*(i/4),false);
    assert(d.mv[BAT_POINTS-80]==3700 && d.mv[BAT_POINTS-1]==3738);
    battery_diag_push(&d,d.last+BAT_PERIOD,false,NULL);
    assert(!d.continuous && d.ripple<0 && d.mv[BAT_POINTS-1]<0);
    for (int i=0;i<80;i++) feed_voltage(&d,4020-2*(i/4),true);
    assert(d.mv[BAT_POINTS-80]==4020 && d.mv[BAT_POINTS-1]==3982);
    battery_diag_push(&d,d.last+2*BAT_PERIOD,true,pin);
    assert(d.continuous==1 && d.ripple<0 && d.mv[BAT_POINTS-2]<0);
    for (int i=0;i<20;i++) feed_voltage(&d,i%4 ? 4180 : 3660,true);
    assert(d.ripple==520);
    battery_diag_push(&d,d.last+90000,true,pin);
    for (int i=0;i<BAT_POINTS-1;i++) assert(d.mv[i]<0);
    assert(d.continuous==1 && d.mv[BAT_POINTS-1]==3800);

    for (int rotate=0;rotate<2;rotate++) {
        app_init(&app);
        app.touch=true;
        app.prefs.rotate=rotate;
        app.page=SETTINGS;
        int row=rotate ? HEIGHT-1-142 : 142, y=rotate ? HEIGHT-1-18 : 18;
        int right=rotate ? 39 : 280, left=WIDTH-1-right;
        app.recording=true;
        tap(160,row);
        assert(app.page==SETTINGS);
        app.recording=false;
        tap(160,row);
        assert(app.page==BATTERY_DIAG);
        assert(app_instrument_mode(&app)==PAUSED_MODE && !app.diag->count);
        // The plot now reaches the former status area. A missing reading
        // breaks the trace, and the time axis stays inside the display.
        feed_voltage(app.diag,4200,true);
        for (int i=0;i<10;i++) feed_voltage(app.diag,3800,true);
        battery_diag_push(app.diag,app.diag->last+BAT_PERIOD,true,NULL);
        for (int i=0;i<6;i++) feed_voltage(app.diag,3800,true);
        ui_draw(&app,&f);
        assert(app.count==2 && canvas[208*WIDTH+100]==0x2187);
        assert(canvas[205*WIDTH+290]==0x5f5b && canvas[205*WIDTH+295]==0x0862);
        int axis_pixels=0;
        for (int j=219;j<235;j++) for (int i=284;i<318;i++)
            if (canvas[j*WIDTH+i]==0xadf9) ++axis_pixels;
        assert(axis_pixels>20);
        // A valid 0 mV CHRG reading is shown as a measurement.
        assert(!app.diag->io2_valid && !app.diag->io2_mv);
        app.diag->io2_valid=true;
        ui_draw(&app,&f);
        int io2_pixels=0;
        for (int j=80;j<94;j++) for (int i=100;i<220;i++)
            if (canvas[j*WIDTH+i]==0x5f5b) ++io2_pixels;
        assert(io2_pixels>20);
        tap(right,y);
        feed_voltage(app.diag,4200,true);
        tap(160,row);
        assert(app.page==BATTERY_DIAG && app.diag->count==1);
        tap(right,y);
        assert(!app.diag->count && !app.diag->io2_valid && !app.apply);
        feed_voltage(app.diag,3900,false);
        app.now=app.timers.standby_s*1000u;
        app_idle_tick(&app);
        assert(app.idle==SCREEN_STANDBY && !app.diag->count);
        tap(left,y);
        assert(app.page==BATTERY_DIAG && app.idle==SCREEN_AWAKE);
        tap(left,y);
        assert(app.page==SETTINGS && app_instrument_mode(&app)==PAUSED_MODE);
    }
    puts("PASS: expanded voltage chart, time axis, USB isolation, gaps, ADC ripple, rotation and standby");
}

static void test_battery(void)
{
    const int stable[] = {1890, 1900, 1900, 1910};
    const int noisy[] = {1750, 2100, 1750, 2100};
    const int absent[] = {0, 1, 2, 0};
    const int high[] = {2250, 2250};
    assert(battery_filter_mv(0, stable, 4) == 3800);
    assert(battery_filter_mv(4000, stable, 4) == 3950);
    assert(battery_filter_mv(3800, noisy, 4) == 0);
    assert(battery_filter_mv(0, absent, 4) == 0);
    assert(battery_filter_mv(0, high, 2) == 0);
    assert(battery_percent((battery_t){0}) == -1);
    assert(battery_percent((battery_t){.mv=4200,.usb_host=true}) == -1);
    assert(battery_percent((battery_t){.mv=3300}) == 0);
    assert(battery_percent((battery_t){.mv=3800}) == 50);
    assert(battery_percent((battery_t){.mv=4200}) == 100);
    int last = 0;
    for (int v = 2500; v <= 4300; ++v) {
        int pct = battery_percent((battery_t){.mv=v});
        assert(pct >= last && pct <= 100 && pct % 10 == 0);
        last = pct;
    }
}

static void test_charge_filter(void)
{
    charge_filter_t filter={0};
    charge_filter_push(&filter,703);
    charge_filter_push(&filter,703);
    assert(filter.state==CHARGE_UNKNOWN);
    charge_filter_push(&filter,703);
    assert(filter.state==CHARGE_IDLE);

    charge_filter_push(&filter,0);
    charge_filter_push(&filter,0);
    charge_filter_push(&filter,300);
    charge_filter_push(&filter,200);
    charge_filter_push(&filter,0);
    assert(filter.state==CHARGE_IDLE);
    charge_filter_push(&filter,0);
    assert(filter.state==CHARGE_ACTIVE);

    for (int i=0;i<4;i++) charge_filter_push(&filter,300);
    assert(filter.state==CHARGE_ACTIVE);
    charge_filter_push(&filter,400);
    charge_filter_push(&filter,703);
    assert(filter.state==CHARGE_ACTIVE);
    charge_filter_push(&filter,703);
    assert(filter.state==CHARGE_IDLE);

    for (int i=0;i<3;i++) charge_filter_push(&filter,-1);
    assert(filter.state==CHARGE_UNKNOWN);
}

static void charging_at(uint32_t now,charge_state_t state,bool usb)
{
    app.now=now;
    app_battery(&app,(battery_t){.mv=3910,.usb_host=usb,.charge=state});
}

static void test_launcher_battery(void)
{
    app_init(&app);
    app.touch=true;
    assert(app.page==LAUNCHER);
    uint16_t header[40*WIDTH];
    const battery_t cases[]={
        {.mv=3910}, {.mv=3550}, {.mv=0}, {.mv=3910,.usb_host=true}, {.mv=3910,.charge=CHARGE_ACTIVE}
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        app.dirty=false;
        app_battery(&app,cases[i]);
        assert(app.dirty);
        ui_draw(&app,&f);
        if (i) assert(memcmp(header,canvas,sizeof header)!=0);
        memcpy(header,canvas,sizeof header);
    }
    app_notice(&app,"设置已保存");
    ui_draw(&app,&f);
    assert(!memcmp(header,canvas,sizeof header));
    puts("PASS: launcher battery changes, unknown voltage, USB, charging and notice placement");

    app_init(&app);
    app_battery(&app,(battery_t){.mv=3910});
    app.dirty=false;
    app_battery(&app,(battery_t){.mv=3911});
    assert(!app.dirty && app.battery.mv==3911);
    app_battery(&app,(battery_t){.mv=3915});
    assert(app.dirty);
    app_battery(&app,(battery_t){.mv=3949});
    app.dirty=false;
    app_battery(&app,(battery_t){.mv=3950});
    assert(app.dirty && battery_percent(app.battery)==80);
    app.page=SETTINGS;
    app.dirty=false;
    app_battery(&app,(battery_t){.mv=3810});
    assert(!app.dirty && app.battery.mv==3810);
    app.page=BATTERY_DIAG;
    app_battery(&app,(battery_t){.mv=3811});
    assert(app.dirty);
    puts("PASS: battery level and rounded voltage redraw only when visible, raw updates retained");
}

static void test_charge_prompt(void)
{
    app_init(&app);
    app.page=HOME;
    app.touch=true;
    charging_at(10,CHARGE_IDLE,false);
    ui_draw(&app,&f);
    uint16_t header[24*WIDTH];
    memcpy(header,canvas,sizeof header);
    charging_at(100,CHARGE_ACTIVE,false);
    ui_draw(&app,&f);
    assert(!app.charge.prompt && memcmp(header,canvas,sizeof header)!=0);
    memcpy(header,canvas,sizeof header);
    charging_at(2099,CHARGE_ACTIVE,false);
    assert(!app.charge.prompt);
    app.recording=true;
    charging_at(2100,CHARGE_ACTIVE,false);
    assert(!app.charge.prompt);
    app.recording=false;
    charging_at(2200,CHARGE_ACTIVE,false);
    ui_draw(&app,&f);
    assert(app.charge.prompt && memcmp(header,canvas,sizeof header)==0);
    assert(app.count==2 && app.hits[0].action==CHARGE_CONTINUE && app.hits[1].action==CHARGE_SLEEP);
    tap(290,12);
    assert(app.charge.prompt && !app.apply && app.page==HOME);
    tap(100,155);
    assert(!app.charge.prompt && app.idle==SCREEN_AWAKE);
    charging_at(6000,CHARGE_ACTIVE,false);
    assert(!app.charge.prompt);

    charging_at(6100,CHARGE_IDLE,false);
    charging_at(6200,CHARGE_ACTIVE,true);
    ui_draw(&app,&f);
    assert(app.battery.charge==CHARGE_ACTIVE && app.battery.usb_host && !app.charge.prompt);
    assert(memcmp(header,canvas,sizeof header)!=0);
    charging_at(8300,CHARGE_ACTIVE,false);
    assert(!app.charge.prompt);

    charging_at(8400,CHARGE_IDLE,false);
    charging_at(8500,CHARGE_ACTIVE,false);
    charging_at(10500,CHARGE_ACTIVE,false);
    assert(app.charge.prompt);
    ui_fault(&app,"正在检测探头",8);
    assert(app.count==2 && app.hits[1].action==CHARGE_SLEEP);
    app_touch(&app,(touch_t){DOWN,220,155,10500});
    charging_at(10510,CHARGE_ACTIVE,true);
    app_touch(&app,(touch_t){UP,220,155,10512});
    assert(!app.charge.prompt && app.idle==SCREEN_AWAKE);

    charging_at(11000,CHARGE_IDLE,false);
    charging_at(11100,CHARGE_ACTIVE,false);
    charging_at(13100,CHARGE_ACTIVE,false);
    assert(app.charge.prompt);
    app.prefs.rotate=1;
    tap(WIDTH-1-220,HEIGHT-1-155);
    assert(!app.charge.prompt && app.idle==SCREEN_STANDBY);

    app_init(&app);
    app.touch=true;
    app.charge.after_sleep=true;
    charging_at(100,CHARGE_ACTIVE,false);
    charging_at(2200,CHARGE_ACTIVE,false);
    assert(!app.charge.prompt);
    charging_at(2300,CHARGE_IDLE,false);
    charging_at(2400,CHARGE_ACTIVE,false);
    charging_at(4400,CHARGE_ACTIVE,false);
    assert(app.charge.prompt);
    puts("PASS: charging thresholds, USB host suppression, once per charge and rotated sleep action");
}

static void test_frame(void)
{
    for (int i=0; i<PIXELS; ++i) image[i] = (uint16_t)-125;
    assert(thermal_process(image,bad,&f));
    assert(f.peak == -125 && f.center_tenths == -25 && f.high-f.low >= 300);
    image[11*32+15] = 125;
    assert(thermal_process(image,bad,&f) && f.center_tenths == -13);
    bad[0] = 0x8000;
    bad[1] = 11*32+15;
    image[0] = 13000;
    image[767] = NO_TEMP;
    assert(thermal_process(image,bad,&f) && f.peak == -125 && f.repaired == 3);
    assert(f.center_tenths == -25 && f.samples[0] == -125 && f.samples[767] == -125);
    bad[0] = 768;
    assert(!thermal_process(image,bad,&f));
    memset(bad,0xff,sizeof bad);
    for (int i=0; i<PIXELS; ++i) image[i] = NO_TEMP;
    assert(!thermal_process(image,bad,&f));
    for (int i=0; i<PIXELS; ++i) image[i] = (uint16_t)-2000;
    image[767] = 13000;
    assert(thermal_process(image,bad,&f));
    assert(f.peak_index == 767 && thermal_color_index(&f,255,191) == 255);
    assert(thermal_color_index(&f,0,0) == 0);
    assert(valid_at(&f,767) && !valid_at(&f,768));
    test_settings();
    test_settings_list();
    test_idle();
    test_photo_policy();
    test_region();
    test_notice_contact();
    test_taps();
}

static void test_player_layout(void)
{
    static const int actions[]={PLAY,STEP_BACK,STEP_NEXT,RECHECK};
    static uint16_t heatmap[ROWS*PLAYER_SCALE*WIDTH];
    uint16_t palette[256];
    for (int rotated=0;rotated<=1;++rotated) {
        app_init(&app);
        app.page=PLAYER;
        app.touch=app.reviewing=app.video=app.mounted=true;
        app.prefs.rotate=rotated;
        app.length=97;
        app.index=8;
        app.play_ms=1000;
        app.duration=(PLAYER_TRACK_W-1)*100;
        app.prefs.smooth=0;
        app.prefs.markers=2;
        ui_draw(&app,&f);
        ui_palette(palette,app.prefs.color);
        thermal_draw(heatmap,WIDTH,&f,PLAYER_SCALE,0,palette,0);
        assert(!memcmp(canvas+PLAYER_TOP*WIDTH,heatmap,PLAYER_RIGHT*sizeof *heatmap));
        assert(!memcmp(canvas+(PLAYER_FOOTER_Y-1)*WIDTH,heatmap+(ROWS*PLAYER_SCALE-1)*WIDTH,
                       PLAYER_RIGHT*sizeof *heatmap));
        assert(app.count==9);
        assert(app.hits[0].action==BACK && app.hits[0].h==PLAYER_TOP);
        assert(app.hits[1].action==PLAY_SPEED && app.hits[1].h==PLAYER_TOP);
        int bottom=PLAYER_TOP;
        for (int i=0;i<4;++i) {
            hit_t r=app.hits[i+2];
            assert(r.action==actions[i] && r.x==PLAYER_RIGHT && r.w==WIDTH-PLAYER_RIGHT && r.y==bottom);
            assert(r.h>=30);
            bottom+=r.h;
        }
        assert(PLAYER_FOOTER_Y-bottom>=3*16);
        for (int i=6;i<8;++i) {
            hit_t r=app.hits[i];
            assert(r.action==(i==6 ? JUMP_BACK : JUMP_NEXT));
            assert(r.y==PLAYER_FOOTER_Y && r.y+r.h==HEIGHT);
        }
        hit_t timeline=app.hits[8];
        assert(timeline.action==PLAY_SEEK && timeline.y==PLAYER_FOOTER_Y && timeline.y+timeline.h==HEIGHT);
        assert(timeline.x==PLAYER_SKIP_W && timeline.w==WIDTH-2*PLAYER_SKIP_W);
        tap(rotated ? WIDTH-1-274 : 274,rotated ? HEIGHT-1-17 : 17);
        assert(app.playback_speed==PLAYBACK_FAST);
        int x=rotated ? WIDTH-1-284 : 284;
        int last=rotated ? HEIGHT-bottom : bottom-1, first=rotated ? HEIGHT-1-bottom : bottom;
        app_touch(&app,(touch_t){DOWN,x,last,0});
        app_touch(&app,(touch_t){UP,x,first,1});
        assert(app.page==PLAYER && !app.storage_cmd);
        app.playing=true;
        tap(x,last);
        assert(app.page==PLAYER && app.playing && !app.storage_cmd);
        app.playing=false;
        tap(x,last);
        assert(app.page==REVIEW && !app.storage_cmd);
        tap(rotated ? WIDTH-1-32 : 32,rotated ? HEIGHT-1-12 : 12);
        assert(app.page==PLAYER && app.index==8 && app.playback_speed==PLAYBACK_FAST);
        tap(x,rotated ? HEIGHT-1-PLAYER_FOOTER_Y : PLAYER_FOOTER_Y);
        assert(app.page==PLAYER && app.storage_cmd==FRAME_LOAD && app.seek && app.target_ms==6000);
        app.storage_cmd=0;
        app.playing=true;
        int mid=rotated ? WIDTH-1-160 : 160;
        int y=rotated ? HEIGHT-1-229 : 229;
        tap(mid,y);
        assert(!app.playing && app.storage_cmd==FRAME_LOAD && app.seek && app.target_ms==7600);
        app.storage_cmd=0;
        ui_draw(&app,&f);
        app_touch(&app,(touch_t){DOWN,mid,y,0});
        app_touch(&app,(touch_t){UP,x,y,1});
        assert(!app.storage_cmd);
        int left=rotated ? WIDTH-1-PLAYER_TRACK_X : PLAYER_TRACK_X;
        int right=rotated ? PLAYER_TRACK_X : WIDTH-1-PLAYER_TRACK_X;
        tap(left,y);
        assert(app.storage_cmd==FRAME_LOAD && app.target_ms==0);
        app.storage_cmd=0;
        tap(right,y);
        assert(app.storage_cmd==FRAME_LOAD && app.target_ms==app.duration);
        app.storage_cmd=0;
        app.play_ms=app.duration-100;
        tap(x,y);
        assert(app.storage_cmd==FRAME_LOAD && app.target_ms==app.duration);
        app.storage_cmd=0;
        app.busy=true;
        tap(mid,y);
        tap(x,y);
        assert(!app.storage_cmd);
        ui_draw(&app,&f);
        assert(app.count==2 && app.hits[0].action==BACK && app.hits[1].action==PLAY_SPEED);
    }
    puts("PASS: complete playback heatmap, controls, timeline and touch bounds in both rotations");
}

static void test_playback_clock(void)
{
    app_t a;
    app_init(&a);
    a.page=PLAYER;
    a.mounted=a.touch=true;
    a.length=4;
    a.now=500;
    a.playback_speed=PLAYBACK_SLOW;
    app_playback_frame(&a,125,true);
    assert(a.playing && a.playback_speed==PLAYBACK_NORMAL && a.due==625);

    a.now=550;
    app_action(&a,PLAY_SPEED,0,0);
    assert(a.playback_speed==PLAYBACK_FAST && a.due==588);
    a.now=587;
    assert(!app_playback_due(&a));
    a.now=588;
    assert(app_playback_due(&a));
    a.busy=true;
    assert(!app_playback_due(&a));
    a.busy=false;
    a.now=590;
    a.index=1;
    app_playback_frame(&a,125,false);
    assert(a.due==651);

    a.now=630;
    app_action(&a,PLAY_SPEED,0,0);
    assert(a.playback_speed==PLAYBACK_SLOW && a.due==714);
    a.now=650;
    app_action(&a,PLAY,0,0);
    assert(!a.playing && !app_playback_due(&a));
    a.now=660;
    app_action(&a,PLAY,0,0);
    assert(a.playing && a.due==910);

    a.now=1200;
    a.index=2;
    app_playback_frame(&a,125,false);
    assert(a.due==1450);
    a.now=1450;
    a.index=3;
    app_playback_frame(&a,0,false);
    assert(!a.playing && !app_playback_due(&a));
    app_action(&a,PLAY,0,0);
    assert(a.playing && a.wanted==0 && a.storage_cmd==FRAME_LOAD && !app_playback_due(&a));
    a.now=1455;
    a.storage_cmd=0;
    a.index=0;
    app_playback_frame(&a,125,false);
    assert(a.playback_speed==PLAYBACK_SLOW && a.due==1705);

    a.now=UINT32_MAX-31;
    app_playback_frame(&a,125,true);
    assert(a.playback_speed==PLAYBACK_NORMAL && a.due==93);
    a.now=92;
    assert(!app_playback_due(&a));
    a.now=93;
    assert(app_playback_due(&a));
    a.length=1;
    app_playback_frame(&a,0,true);
    app_action(&a,PLAY_SPEED,0,0);
    assert(!a.playing && a.playback_speed==PLAYBACK_NORMAL);
    puts("PASS: playback pacing, speed change mid-frame, late reads, restart, single frame and timer wrap");
}

static void test_movie(void)
{
    app_init(&app);
    app.hz=16;
    FILE *fp=tmpfile();
    assert(fp && write_header(fp,true));
    const unsigned ms[]={0,66,132,335,403,5012,6024};
    sample_t rec;
    for (unsigned i=0;i<7;++i) {
        sample_encode(&rec,&app,&f,ms[i]);
        assert(fwrite(&rec,sizeof rec,1,fp)==1);
    }
    rec.crc^=1;
    assert(fwrite(&rec,sizeof rec,1,fp)==1);
    assert(fwrite(&rec,19,1,fp)==1);
    assert(movie_count(fp,&rec)==7 && rec.ms==6024);
    unsigned ix;
    assert(movie_seek(fp,7,150,&ix,&rec) && ix==3 && rec.ms==335);
    assert(movie_seek(fp,7,8000,&ix,&rec) && ix==6);
    assert(movie_read(fp,2,&rec) && rec.ms==132);
    assert(!movie_read(fp,7,&rec) && !movie_read(fp,8,&rec));
    fclose(fp);

    fp=tmpfile();
    assert(fp && write_header(fp,true));
    for (unsigned i=0;i<7;++i) {
        sample_encode(&rec,&app,&f,ms[i]);
        if (i==1 || i==2 || i==3 || i==5) rec.crc^=1;
        assert(fwrite(&rec,sizeof rec,1,fp)==1);
    }
    assert(movie_count(fp,&rec)==7);
    ix=0;
    assert(movie_find(fp,7,&ix,false,&rec) && ix==0);
    ix=1;
    assert(movie_find(fp,7,&ix,false,&rec) && ix==4 && rec.ms==403);
    ix=3;
    assert(movie_find(fp,7,&ix,true,&rec) && ix==0);
    assert(movie_seek(fp,7,0,&ix,&rec) && ix==0);
    assert(movie_seek(fp,7,132,&ix,&rec) && ix==4);
    assert(movie_seek(fp,7,5000,&ix,&rec) && ix==6);
    assert(movie_seek(fp,7,9000,&ix,&rec) && ix==6);
    fclose(fp);

    fp=tmpfile();
    assert(fp && write_header(fp,true));
    const uint32_t times[]={0,MOVIE_SEGMENT_MS+1,MOVIE_SEGMENT_MS,UINT32_MAX};
    for (unsigned i=0;i<sizeof times/sizeof *times;++i) {
        sample_encode(&rec,&app,&f,times[i]);
        assert(fwrite(&rec,sizeof rec,1,fp)==1);
    }
    assert(movie_count(fp,&rec)==3 && rec.ms==MOVIE_SEGMENT_MS);
    assert(!movie_read(fp,1,&rec));
    assert(movie_seek(fp,3,1,&ix,&rec) && ix==2 && rec.ms==MOVIE_SEGMENT_MS);
    fclose(fp);
    puts("PASS: recording seek, reverse steps, damaged frames, truncated tail and out-of-range timestamps");
    app.touch=app.mounted=app.frozen=true;
    app_action(&app,RECORD,0,0);
    assert(app.starting && app.page==HOME && app.storage_cmd==RECORD);
    app_action(&app,OPEN,0,0); assert(app.page==HOME);
    app.starting=app.frozen=false;
    app.storage_cmd=0;
    app.recording=true;
    const int forbidden[]={OPEN,FREEZE,FULL,PHOTO,RECORD,SPOT,REGION,RESET_PREFS,CHOICE_BASE,APPLY,
                           PAGE_BASE+ALBUM,EDIT_BASE+RATE,EDIT_BASE+SAVE_THM,EJECT,EXPORT,REMOUNT,RECOVER_RATE,CAL_START,CAL_RESET,CAL_SAVE,SOUND_OPEN,SOUND_PAUSE};
    for (unsigned k=0;k<sizeof forbidden/sizeof *forbidden;++k) {
        app_action(&app,forbidden[k],0,0);
        assert(!app.frozen && !app.full && app.page==HOME && !app.storage_cmd &&
               !app.apply && !app.stop_pending && app.recording);
    }
    tap(294,12); tap(280,60); tap(290,124);
    assert(!app.bar && !app.frozen && !app.apply && app.recording);
    ui_draw(&app,&f);
    assert(app.count==1 && app.hits[0].action==STOP_VIDEO);
    tap(289,188); assert(app.stop_pending);
    app.stop_pending=false;
    app.full=true;
    tap(289,202); assert(app.bar && !app.stop_pending);
    tap(80,80); assert(!app.bar && !app.stop_pending);
    tap(289,202); tap(289,202); assert(app.stop_pending);
    app.stop_pending=false;
    app_touch(&app,(touch_t){LOST,0,0,0});
    assert(app.stop_pending && !app.frozen);
    app_init(&app);
    app.touch=app.reviewing=app.video=app.playing=true;
    app.page=PLAYER; app.length=7; app.index=3;
    // Pausing stays available even during a read or after card removal.
    tap(285,50); assert(!app.playing);
    tap(285,50); assert(!app.playing);
    app.mounted=true;
    tap(284,141); assert(app.page==REVIEW);
    tap(32,12); assert(app.page==PLAYER && app.index==3);
    tap(284,81); assert(app.wanted==2 && app.storage_cmd==FRAME_LOAD);
}

static void test_photo_recovery(void)
{
    const char *image_path=".pio/host/photo-recovery/T0000001.BMP";
    const char *data_path=".pio/host/photo-recovery/T0000001.THM";
    const char *staged_data=".pio/host/photo-recovery/T0000001.TMP";
    const char *staged_image=".pio/host/photo-recovery/T0000001.PIC";
    remove(image_path); remove(data_path); remove(staged_data); remove(staged_image);
    app_init(&app);
    sample_t original,loaded;
    thermal_t frame;
    sample_encode(&original,&app,&f,0);

    FILE *file=fopen(staged_data,"wb");
    assert(file && write_header(file,false) && fwrite(&original,sizeof original,1,file)==1);
    assert(!fclose(file));
    assert(photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    assert(!fopen(staged_data,"rb") && !fopen(image_path,"rb"));
    file=fopen(data_path,"rb");
    assert(file && read_photo(file,&loaded,&frame) && !memcmp(&original,&loaded,sizeof loaded) &&
           !memcmp(frame.raw,f.raw,sizeof f.raw));
    assert(!fclose(file) && !remove(data_path));

    canvas[0]=0xf800;
    file=fopen(staged_image,"wb");
    assert(file && write_bmp(file,canvas) && !fclose(file));
    assert(photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    assert(!fopen(staged_image,"rb") && !fopen(data_path,"rb"));

    file=fopen(staged_data,"wb");
    assert(file && write_header(file,false) && fwrite(&original,sizeof original,1,file)==1 && !fclose(file));
    assert(photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));

    // Complete staging files that collide with committed files must stay put.
    app.prefs.color=app.prefs.color==0 ? 1 : 0;
    sample_t alternate;
    sample_encode(&alternate,&app,&f,0);
    assert(memcmp(&alternate,&original,sizeof original));
    file=fopen(staged_data,"wb");
    assert(file && write_header(file,false) && fwrite(&alternate,sizeof alternate,1,file)==1 && !fclose(file));
    canvas[0]=0x07e0;
    file=fopen(staged_image,"wb");
    assert(file && write_bmp(file,canvas) && !fclose(file));
    assert(!photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    file=fopen(data_path,"rb");
    assert(file && read_photo(file,&loaded,&frame) && !memcmp(&original,&loaded,sizeof loaded));
    assert(!fclose(file));
    file=fopen(image_path,"rb");
    assert(file && read_bmp(file,canvas) && canvas[0]==0xf800 && !fclose(file));

    assert(!remove(data_path) && !remove(image_path));
    assert(photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    assert(!photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    file=fopen(data_path,"rb");
    assert(file && read_photo(file,&loaded,&frame) && !memcmp(&alternate,&loaded,sizeof loaded) && !fclose(file));
    file=fopen(image_path,"rb");
    assert(file && read_bmp(file,canvas) && canvas[0]==0x07e0 && !fclose(file));
    uint8_t prefix[64];
    file=fopen(image_path,"rb");
    assert(file && fread(prefix,sizeof prefix,1,file)==1 && !fclose(file));
    assert(!remove(data_path) && !remove(image_path));

    file=fopen(staged_image,"wb");
    assert(file && fwrite(prefix,sizeof prefix,1,file)==1 && !fclose(file));
    file=fopen(staged_data,"wb");
    assert(file && fputs("seconds_from_latest,temperature_c,humidity_rh_percent\n",file)>=0 && !fclose(file));
    assert(!photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    file=fopen(staged_data,"wb");
    assert(file && write_header(file,false) && fwrite(&original,sizeof original,1,file)==1);
    assert(fputc(0,file)==0 && !fclose(file));
    assert(!photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    original.crc^=1;
    file=fopen(staged_data,"wb");
    assert(file && write_header(file,false) && fwrite(&original,sizeof original,1,file)==1 && !fclose(file));
    assert(!photo_recover(staged_data,staged_image,data_path,image_path,&loaded,&frame));
    assert(!fopen(data_path,"rb") && !fopen(image_path,"rb"));
    assert(!remove(staged_data) && !remove(staged_image));
    puts("PASS: independent staged THM and BMP recovery, idempotence, collision protection, and damaged file rejection");
}

static void test_review_auto_scale(void)
{
    uint16_t raw[PIXELS];
    for (int i=0;i<PIXELS;++i) raw[i]=30*50;
    thermal_t source,loaded;
    assert(thermal_process(raw,bad,&source));
    for (int mode=1;mode<=2;++mode) {
        app_t review;
        app_init(&review);
        review.prefs.range=mode;
        review.prefs.low=0;
        review.prefs.high=200;
        sample_t stored;
        sample_encode(&stored,&review,&source,0);
        assert(sample_decode(&stored,&loaded));
        review.page=REVIEW;
        review.reviewing=true;
        ui_draw(&review,&loaded);
        assert(review.low==0 && review.high==200);
        app_action(&review,EDIT_BASE+RANGE,0,0);
        app_action(&review,mode==1 ? LESS : MORE,0,0);
        app_action(&review,APPLY,0,0);
        assert(review.page==REVIEW && !review.prefs.range);
        ui_draw(&review,&loaded);
        assert(review.low==27 && review.high==33);
    }
    puts("PASS: saved manual or locked range displays as saved and can return to automatic during review");
}

static void test_archive(void)
{
    app_init(&app);
    app.page=HOME;
    app.hz=8; app.address=0x66; app.spot=10; app.corner=62; app.frozen=true;
    sample_t p;
    thermal_t restored;
    sample_encode(&p,&app,&f,126);
    assert(sample_decode(&p,&restored) && !memcmp(restored.raw,f.raw,sizeof f.raw));
    assert(p.spot==10 && p.corner==62 && p.ms==126 && p.frozen);
    p.raw[170]^=1; assert(!sample_decode(&p,&restored)); p.raw[170]^=1;
    assert(checksum(0,"123456789",9)==0xcbf43926u);
    FILE *fp=tmpfile();
    assert(fp && write_header(fp,false) && check_header(fp,false) && !check_header(fp,true));
    fclose(fp);
    fp=tmpfile();
    assert(fp);
    static uint16_t original[WIDTH*HEIGHT];
    ui_snapshot(&app,&f,original);
    assert(write_bmp(fp,original) && ftell(fp)==230454);
    rewind(fp);
    assert(read_bmp(fp,canvas) && !memcmp(original,canvas,sizeof canvas));
    fclose(fp);
    fp=tmpfile();
    p.valid[0]&=~1u;
    p.raw[1]=(uint16_t)-1;
    assert(fp && write_csv(fp,&p));
    rewind(fp);
    char line[512];
    int rows=0;
    while (fgets(line,sizeof line,fp)) {
        if (!rows) assert(!strncmp(line,",-0.02,",7));
        int n=0;
        for (char *q=line;*q;++q) n+=*q==',';
        assert(n==31);
        ++rows;
    }
    assert(rows==24);
    fclose(fp);
    app.touch=true;
    tap(289,56); tap(290,154); assert(!app.storage_cmd);
    app.mounted=true;
    tap(290,154); assert(app.storage_cmd==PHOTO && !app.bar);
    app_init(&app);
    app.touch=true;
}

static void stress_frames(void)
{
    thermal_t decoded;
    thermal_scale_t scale={0};
    uint16_t defects[MAX_BAD]={367,368,399,400};
    sample_t p;
    app_init(&app);
    app.page=HOME;
    app.touch=true;
    app.hz=16;
    assert(thermal_process(image,defects,&decoded));
    assert(decoded.center_tenths==INVALID_TENTHS);
    for (int k=0;k<27000;++k) {
        for (int i=0;i<PIXELS;++i) image[i]=(uint16_t)(((i*67+k*17)%15001)-2000);
        image[(k*47)%PIXELS]=NO_TEMP;
        assert(thermal_process(image,bad,&f));
        thermal_stabilize(&scale,&f);
        assert(f.high-f.low>=300 && f.high%50==0 && f.low%50==0);
        app.spot=k%PIXELS;
        app.corner=PIXELS-1-app.spot;
        app.prefs.color=k%5;
        app.prefs.range=k%3;
        app.prefs.smooth=k&1;
        app.prefs.mirror=app.flip=(k/2)&1;
        app.full=(k/3)&1;
        sample_encode(&p,&app,&f,(k%9000)*66u);
        assert(sample_decode(&p,&decoded));
        assert(!memcmp(decoded.raw,f.raw,sizeof f.raw));
        assert(!memcmp(decoded.valid,f.valid,sizeof f.valid));
        assert(decoded.minimum==f.minimum && decoded.peak==f.peak);
        region_t x=thermal_region(&decoded,app.spot,app.corner);
        region_t y=thermal_region(&f,app.corner,app.spot);
        assert(x.count==y.count && x.lo==y.lo && x.mean==y.mean && x.hi==y.hi);
        if (!(k%101)) ui_draw(&app,&decoded);
    }
    puts("PASS: 27000 synthetic frames, raw/validity round trips, reversed ROI, invalid center");
}

static void stress_controls(void)
{
    for (int rotate=0;rotate<2;++rotate) for (int full=0;full<2;++full) {
        app_init(&app);
        app.page=HOME;
        app.touch=app.mounted=app.recording=true;
        app.full=full;
        app.prefs.rotate=rotate;
        for (int y=0;y<240;y+=11) for (int x=0;x<320;x+=13) {
            app.bar=false;
            app.stop_pending=false;
            tap(rotate?319-x:x,rotate?239-y:y);
            assert(app.recording && !app.frozen && app.page==HOME && app.full==full &&
                   !app.storage_cmd && !app.apply);
            assert(app.stop_pending==(!full && x>=256 && y>=161 && y<215));
            if (full) assert(app.bar);
        }
    }
    puts("PASS: 2200 recording touch locations, normal/full screen and both rotations");
}

void test_factory(void);
void test_screen_spi(void);

void test_remote_command(void);

int main(int argc, char **argv)
{
    test_remote_command();
    test_factory();
    test_screen_updates();
    test_screen_spi();
    memset(bad,0xff,sizeof bad);
    ui_init(canvas);
    app_init(&app);
    ui_status("NO SENSOR", true, (battery_t){0});
    test_battery();
    test_charge_filter();
    test_battery_diag();
    test_interpolation();
    test_isotherm();
    test_auto_scale();
    test_review_auto_scale();
    test_frame();
    test_bus();
    test_instrument();
    test_album_sleep();
    test_spectrum();
    test_recovery();
    test_calibration();
    test_corner_retry();
    for (int i=0; i<PIXELS; ++i) {
        int x = i%32-20, y = i/32-10;
        image[i] = 1060 + (i%32)*3 + 17500/(21+x*x+2*y*y);
    }
    assert(thermal_process(image,bad,&f));
    test_album_listing();
    test_pick_probe_failure();
    test_comparison_readings();
    test_comparison_controls();
    test_temperature_trend();
    test_overrange();
    test_hot_monitor();
    test_trend_csv();
    test_launcher_battery();
    test_charge_prompt();
    test_player_layout();
    test_playback_clock();
    test_movie();
    test_photo_recovery();
    test_archive();
    app.page=HOME;
    const battery_t cases[] = {{.mv=3910}, {.mv=4070,.usb_host=true}, {.mv=3480}, {0}};
    static uint16_t reference[WIDTH * HEIGHT];
    for (int i = 0; i < 4; ++i) {
        app.battery=cases[i];
        app.fps10=79;
        app.hz=8;
        ui_draw(&app,&f);
        if (i == 0) memcpy(reference, canvas, sizeof canvas);
        else {
            assert(memcmp(reference, canvas, 24*WIDTH*sizeof(*canvas)) != 0);
            assert(memcmp(reference + 24*WIDTH, canvas + 24*WIDTH,
                          (HEIGHT-24)*WIDTH*sizeof(*canvas)) == 0);
        }
        if (argc > i+1) {
            FILE *fp = fopen(argv[i+1],"wb");
            assert(fp && fwrite(canvas, sizeof canvas, 1, fp) == 1);
            fclose(fp);
        }
    }
    puts("PASS: sensor, battery, interpolation, menus, BMP, CSV, CRC, playback and recording lock");
    stress_frames();
    stress_controls();
    return 0;
}
