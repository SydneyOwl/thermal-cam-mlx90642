#include "language.h"
#include "sensor.h"
#include "microphone.h"
#include "ui.h"
#include "preferences.h"
#include "media.h"
#include "network_device.h"
#include "network_memory.h"
#include "debug_serial.h"
#include "remote_debug.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <math.h>
#include <stdatomic.h>

static const char *TAG = "thermal";
static QueueHandle_t latest, requests, replies;
typedef struct { int hz, original; bool ok; } rate_reply_t;
static uint16_t *canvas;
static atomic_uint capture_activity, paused_generation, sleep_ready_generation;
static atomic_bool park_capture, capture_parked;
enum { FACTORY_RESULT_WAIT, FACTORY_RESULT_OK, FACTORY_RESULT_RATE, FACTORY_RESULT_NVS };
enum { SLEEP_PREPARE_MS=8000, TOUCH_RELEASE_MS=120 };
static atomic_int factory_result;

typedef struct {
    thermal_t frame;
    uint32_t seq, read_ms, time;
    unsigned generation;
    unsigned errors, overlaps, rejected, i2c, range_changes;
    int fault, hz, address, original;
    int recover;
    uint16_t before, after;
} capture_t;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time()/1000);
}

static const char *reason(int rc)
{
    switch (rc) {
        case SENSOR_ABSENT: return TR("未检测到探头","No sensor found");
        case SENSOR_CONFIG: return TR("探头配置异常","Sensor setup error");
        case SENSOR_FORMAT: return TR("请切换至物温输出模式","Select object temp mode");
        case SENSOR_INIT: return TR("探头初始化失败","Sensor init failed");
        case SENSOR_OVERLAP: return TR("探头数据跨帧","Mixed sensor frames");
        case SENSOR_INVALID: return TR("温度帧无效","Invalid frame");
        case SENSOR_WAIT: return TR("读取探头超时","Sensor timeout");
        default: return TR("I2C 通信错误","I2C error");
    }
}

static const thermal_t *live_capture(const capture_t *capture,uint32_t now,unsigned generation)
{
    return capture->fault==SENSOR_FRAME && capture->generation==generation && sensor_frame_fresh(now,capture->time)
        ? &capture->frame : NULL;
}

// Only this task owns I2C. A one-element mailbox publishes complete frames by
// value, so no writer can overwrite the renderer's copy during a DMA transfer.
static void acquire(void *arg)
{
    static capture_t out;
    static uint16_t raw[PIXELS];
    sensor_t sensor = {0};
    thermal_scale_t scale = {0};
    bool online = false;
    bool restore_rate=arg!=NULL;
    uint32_t last = 0, retry = 0;
    int issue = SENSOR_WAIT;
    audio_boot_recover();
    // Even if the launcher has already requested PAUSED_MODE, the first
    // sensor_open must discover the address and rate before we can sleep it.
    bool first_probe=true;
    uint32_t wake_retry=0;
    for (;;) {
        // Finish the current I2C transaction before the last step into sleep.
        if (atomic_load(&park_capture)) {
            atomic_store(&capture_parked,true);
            do { vTaskDelay(1); } while (atomic_load(&park_capture));
            atomic_store(&capture_parked,false);
        }
        uint32_t start = now_ms();
        touch_poll(start);
        atomic_store(&capture_activity,start);
        if (wake_retry && (int32_t)(start-wake_retry)<0) {
            vTaskDelay(1);
            continue;
        }
        wake_retry=0;
        mode_result_t mode=first_probe ? MODE_OK : instrument_poll(online ? &sensor : NULL,start,&out.generation);
        // Stop frame production even when a missing probe cannot enter sleep.
        if ((out.generation&3)==PAUSED_MODE && mode!=SETTLING)
            atomic_store(&paused_generation,out.generation);
        if (mode==PAUSE_READY)
            atomic_store(&sleep_ready_generation,out.generation);
        if (mode==WAKING) {
            // Never publish the pre-sleep frame as a new measurement.
            bus_release();
            online=false;
            retry=last=start=now_ms();
            issue=SENSOR_WAIT;
        } else if (mode!=MODE_OK) {
            if (mode==WAKE_FAILED) {
                int target;
                if (xQueueReceive(requests,&target,0)==pdPASS) {
                    rate_reply_t result={sensor.hz,out.original,false};
                    xQueueOverwrite(replies,&result);
                }
                wake_retry=start+1000;
                out.fault=SENSOR_IO;
                out.recover=0;
                ++out.errors;
                xQueueOverwrite(latest,&out);
            }
            // Album playback still needs touch polling when both sensors are idle.
            vTaskDelay((out.generation&3)==PAUSED_MODE ? pdMS_TO_TICKS(10) : 1);
            continue;
        }
        int target;
        if (xQueueReceive(requests,&target,0)==pdPASS) {
            scale=(thermal_scale_t){0};
            bool ok=online && sensor_rate(&sensor,target,save_rate);
            if (online) out.original=original_rate(sensor.address);
            rate_reply_t result={sensor.hz,out.original,ok};
            xQueueOverwrite(replies,&result);
            if (!ok && online) { bus_release(); online=false; }
            last=start=now_ms();
            issue=SENSOR_WAIT;
        }
        if (!online && (int32_t)(start - retry) < 0) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        int rc;
        if (!online) {
            scale=(thermal_scale_t){0};
            rc = sensor_open(&sensor);
            online = rc == SENSOR_WAIT;
            if (online) out.original=original_rate(sensor.address);
            if (restore_rate) {
                restore_rate=false;
                bool rate_ok=true;
                if (online && sensor.hz!=DEFAULT_REFRESH_HZ) {
                    rate_ok=sensor_rate(&sensor,DEFAULT_REFRESH_HZ,save_rate);
                    if (rate_ok) out.original=original_rate(sensor.address);
                    else { online=false; rc=SENSOR_IO; }
                }
                int result=prefs_finish_factory_reset() ?
                    (rate_ok ? FACTORY_RESULT_OK : FACTORY_RESULT_RATE) : FACTORY_RESULT_NVS;
                atomic_store(&factory_result,result);
                ESP_LOGI(TAG,"factory reset result=%d",result);
            }
            if (first_probe && online) {
                out.hz=sensor.hz;
                out.address=sensor.address;
                out.fault=SENSOR_WAIT;
                xQueueOverwrite(latest,&out);
            }
            first_probe=false;
            last = now_ms();
            issue = SENSOR_WAIT;
        } else {
            rc = sensor_read(&sensor, raw);
        }
        uint32_t end = now_ms();
        if (online) out.hz=sensor.hz;
        if (rc == SENSOR_FRAME || rc == SENSOR_OVERLAP) {
            out.before=sensor.before;
            out.after=sensor.after;
        }
        if (rc == SENSOR_FRAME && !thermal_process(raw, sensor.defects, &out.frame)) {
            ++out.rejected;
            rc = SENSOR_INVALID;
        }
        if (rc == SENSOR_FRAME) {
            int lo=scale.low,hi=scale.high;
            thermal_stabilize(&scale,&out.frame);
            if (hi>lo && (scale.low!=lo || scale.high!=hi)) ++out.range_changes;
            last = out.time = end;
            issue = SENSOR_WAIT;
            out.fault = SENSOR_FRAME;
            out.address = sensor.address;
            out.recover = 0;
            out.i2c = bus_errors();
            out.read_ms += end - start;
            ++out.seq;
            media_capture(&out.frame,end,out.hz,out.address);
            xQueueOverwrite(latest, &out);
        } else {
            if (rc == SENSOR_OVERLAP) ++out.overlaps;
            if (rc != SENSOR_WAIT) issue = rc;
            if (!online || rc == SENSOR_IO || !sensor_frame_fresh(end,last)) {
                // Keep the bus attached only when a manual recovery is available.
                out.recover = online ? sensor_recovery(&sensor,issue,out.original) : 0;
                if (!out.recover) {
                    online = false;
                    bus_release();
                    retry = end + 1000;
                }
                ++out.errors;
                out.i2c = bus_errors();
                out.fault = issue;
                xQueueOverwrite(latest, &out);
                ESP_LOGW(TAG, "%s errors=%u i2c=%u overlap=%u flags=%04x/%04x",
                         reason(issue),out.errors,out.i2c,out.overlaps,out.before,out.after);
                last=end;
                issue=SENSOR_WAIT;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

static esp_err_t sleep_now(int backlight)
{
    if (!touch_wake_prepare()) return ESP_ERR_INVALID_STATE;
    screen_brightness(0);
    screen_sleep(true);
    gpio_deep_sleep_hold_en();
    esp_err_t rc=touch_wake_idle() ? esp_deep_sleep_try_to_start() : ESP_ERR_SLEEP_REJECT;
    // A new touch can arrive between the idle check and sleep entry.
    gpio_deep_sleep_hold_dis();
    touch_wake_cancel();
    screen_sleep(false);
    screen_brightness(backlight);
    return rc;
}

static void restore_progress(void *context,unsigned percent)
{
    app_t *a=context;
    // Avoid a full LCD transfer on every page of a fast flash write.
    uint32_t now=now_ms();
    if (percent<100 && now-a->now<100) return;
    a->now=now;
    a->network.backup=percent==100 ? BACKUP_READBACK : BACKUP_WRITING;
    a->network.backup_progress=percent;
    ui_draw(a,NULL);
    screen_present(canvas);
}

// At boot the capture task doesn't exist yet. After a restore it continues
// polling touch in PAUSED_MODE while the network worker has terminated.
static void settings_recovery(app_t *a,nvs_image_t *image)
{
    bool boot=!image;
    prefs_close();
    remote_debug_close_settings();
    a->page=BACKUP_STATUS;
    a->notice=NULL;
    a->charge.prompt=false;
    a->network.backup=boot ? BACKUP_NVS_ERROR : BACKUP_WRITING;
    a->dirty=true;
    a->count=0;
    a->pressed=NONE;
    if (boot) {
        screen_rotate(false);
        screen_brightness(100);
    }
    for (;;) {
        if (a->dirty) {
            a->dirty=false;
            ui_draw(a,NULL);
            screen_present(canvas);
        }
        backup_state_t state=a->network.backup;
        if (state==BACKUP_RESETTING || state==BACKUP_WRITING || state==BACKUP_RETRYING) {
            if (state==BACKUP_RESETTING) {
                nvs_image_free(image);
                image=NULL;
                if (nvs_flash_erase()==ESP_OK) esp_restart();
                a->network.backup=BACKUP_RESET_FAILED;
            } else {
                if (!image) esp_restart(); // Retry normal initialization without erasing anything.
                esp_err_t rc=nvs_flash_deinit();
                if ((rc==ESP_OK || rc==ESP_ERR_NVS_NOT_INITIALIZED) &&
                    nvs_image_write(image,restore_progress,a)) {
                    nvs_image_free(image);
                    a->network.backup=BACKUP_RESTARTING;
                    ui_draw(a,NULL);
                    screen_present(canvas);
                    vTaskDelay(pdMS_TO_TICKS(650));
                    esp_restart();
                }
                a->network.backup=BACKUP_NVS_ERROR;
            }
            a->count=0;
            a->pressed=NONE;
            a->dirty=true;
            continue;
        }
        a->now=now_ms();
        if (boot) touch_poll(a->now);
        touch_t event;
        while (touch_next(&event)) app_touch(a,event);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void)
{
    gpio_deep_sleep_hold_dis();
    network_boot_begin();
    static app_t app;
    static thermal_t visible;
    app_init(&app);
    app.charge.after_sleep=esp_reset_reason()==ESP_RST_DEEPSLEEP;
    app.version=esp_app_get_description()->version;
    prefs_boot_t prefs=prefs_load(&app);
    const bool debug_available=debug_serial_init(app.debug_mode);
    ESP_LOGI(TAG, "MLX90642BCB %s / ES3C28P ES3N28P / PSRAM=%u KiB / SDA=%d SCL=%d",
             app.version, (unsigned)(esp_psram_get_size()/1024),
             SENSOR_SDA, SENSOR_SCL);
    network_memory_init();
    canvas = screen_init();
    ui_init(canvas);
    battery_init();
    app.battery=battery_poll(now_ms(),NULL);
    touch_init();
    // Probe once before handing the I2C bus to the capture task. A board
    // without a touch controller can only display the passive thermal view.
    touch_poll(now_ms());
    touch_t initial;
    if (touch_next(&initial)) app_touch(&app,initial);
    if (prefs==PREFS_STORAGE_ERROR) settings_recovery(&app,NULL);
    if (!app.touch) app.page=HOME;
    media_init(&app);
    audio_init();
    if (prefs==PREFS_FACTORY_READY) {
        app.factory=FACTORY_BOOT;
        app.page=FACTORY_SETTINGS;
    } else if (prefs==PREFS_FACTORY_ERROR) app_factory_finished(&app,false);
    network_device_init(&app,prefs!=PREFS_FACTORY_ERROR);
    int backlight=app_backlight(&app);
    screen_rotate(app.prefs.rotate);
    if (app.page==HOME) ui_status(TR("正在检测探头","Checking sensor"),false,app.battery);
    else ui_draw(&app,&visible);
    screen_present(canvas);
    screen_brightness(backlight);
    requests=xQueueCreate(1,sizeof(int));
    replies=xQueueCreate(1,sizeof(rate_reply_t));
    ESP_ERROR_CHECK(requests && replies ? ESP_OK : ESP_ERR_NO_MEM);
    latest = xQueueCreate(1, sizeof(capture_t));
    unsigned generation=instrument_ui(&app);
    void *restore_rate=prefs==PREFS_FACTORY_READY ? &app : NULL;
    ESP_ERROR_CHECK(latest && xTaskCreatePinnedToCore(acquire, "capture", 7168, restore_rate, 6,
                    NULL, 1) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    remote_debug_init(&app,prefs!=PREFS_FACTORY_ERROR);
    static capture_t in;
    uint32_t report = now_ms(), seq = 0, reads = 0;
    unsigned shown = 0, skipped = 0, draw = 0, spi = 0;
    uint32_t visible_seq=0, sent=0, pressed_at=0;
    unsigned taps=0, slow=0, max_ms=0;
    bool timing=false, resuming=false, display_ready=false, sleep_pending=false;
    uint32_t sleep_started=0, touch_quiet_since=0;
    for (;;) {
        bool fresh=xQueueReceive(latest,&in,pdMS_TO_TICKS(app.idle==SCREEN_STANDBY ? 40 : 10))==pdPASS;
        uint32_t start=now_ms();
        app.now=start;
        nvs_image_t *restore=network_device_poll(&app,(generation&3)==PAUSED_MODE &&
                                               atomic_load(&paused_generation)==generation);
        if (restore) settings_recovery(&app,restore);
        if (app.factory==FACTORY_BOOT) {
            int result=atomic_load(&factory_result);
            if (result!=FACTORY_RESULT_WAIT) {
                app_factory_finished(&app,result!=FACTORY_RESULT_NVS);
                if (result==FACTORY_RESULT_RATE) app_notice(&app,TR("设置已恢复 探头切档失败","Reset OK. Rate failed"));
            }
        }
        uint32_t activity=atomic_load(&capture_activity);
        network_boot_poll(display_ready,activity && (uint32_t)(now_ms()-activity)<750);
        if (app.notice && (int32_t)(start-app.until)>=0) { app.notice=NULL; app.dirty=true; }
        if (fresh && (in.fault==SENSOR_FRAME || in.recover || (in.fault==SENSOR_WAIT && !in.seq && in.hz))) {
            app.address=in.address;
            app.hz=in.hz;
            app.original_hz=in.original;
        }
        // Invalidate an old fault button before consuming queued releases.
        if (fresh && app.recover_hz && app.recover_hz!=in.recover) {
            app.recover_hz=0;
            app.count=0;
            app.pressed=NONE;
        }
        const thermal_t *live=live_capture(&in,start,generation);
        app_probe_ready(&app,live!=NULL);
        if (app.idle!=SCREEN_STANDBY) {
            battery_diag_t *diag=NULL;
            if (app.page==BATTERY_DIAG && battery_diag_due(app.diag,start)) {
                diag=app.diag;
                app.dirty=true;
            }
            app_battery(&app,battery_poll(start,diag));
        }
        touch_t event;
        while (touch_next(&event)) {
            bool down=app.held;
            bool sample=app.page==CALIBRATE && app.pressed==CAL_POINT && event.kind==UP;
            int step=app.cal.step;
            app_touch(&app,event);
            if (sample) {
                const calibration_t *c=&app.cal;
                ESP_LOGI(TAG,"cal tap=%d next=%d retry=%d rot=%d points=%d,%d %d,%d %d,%d %d,%d center=%d,%d",
                         step+1,c->step+1,c->retry,app.prefs.rotate,
                         c->corners[0].x,c->corners[0].y,c->corners[1].x,c->corners[1].y,
                         c->corners[2].x,c->corners[2].y,c->corners[3].x,c->corners[3].y,
                         c->center.x,c->center.y);
            }
            if (!down && app.held && app.pressed!=NONE) { pressed_at=event.ms; timing=true; }
        }
        if (app.factory==FACTORY_REQUESTED) {
            if (prefs_request_factory_reset()) {
                ui_draw(&app,&visible);
                screen_present(canvas);
                vTaskDelay(pdMS_TO_TICKS(350));
                esp_restart();
            }
            app_factory_finished(&app,false);
        }
        app_idle_tick(&app);
        media_poll(&app,&visible);
        remote_debug_poll(&app);
        unsigned previous=generation;
        generation=instrument_ui(&app);
        int light=app_backlight(&app);
        if (app.idle==SCREEN_STANDBY) {
            if (!sleep_pending) {
                sleep_pending=true;
                sleep_started=touch_quiet_since=start;
            }
            if (!touch_wake_idle()) {
                touch_quiet_since=start;
                atomic_store(&park_capture,false);
            }
            if (app.busy || app.storage_cmd) {
                atomic_store(&park_capture,false);
                sleep_started=start;
                continue;
            }
            if (start-sleep_started>=SLEEP_PREPARE_MS) {
                atomic_store(&park_capture,false);
                app_activity(&app);
                app_notice(&app,TR("关机准备超时 请重试","Shutdown timed out. Retry"));
            } else if ((generation&3)==PAUSED_MODE && atomic_load(&sleep_ready_generation)==generation &&
                       network_sleep(true) && start-touch_quiet_since>=TOUCH_RELEASE_MS) {
                atomic_store(&park_capture,true);
                if (atomic_load(&capture_parked)) {
                    esp_err_t rc=sleep_now(backlight);
                    atomic_store(&park_capture,false);
                    ESP_LOGW(TAG,"Deep sleep returned: %s",esp_err_to_name(rc));
                    app_activity(&app);
                    app_notice(&app,TR("未能进入深睡 请重试","Sleep failed. Retry"));
                }
            }
            continue;
        }
        if (sleep_pending) {
            atomic_store(&park_capture,false);
            network_sleep(false);
            sleep_pending=false;
            timing=false;
        }
        if ((previous&3)!=THERMAL_MODE && (generation&3)==THERMAL_MODE) {
            // Keep pre-sleep temperatures out of live view and new captures.
            resuming=true;
            app.count=0;
            app.pressed=NONE;
            app.fps10=-1;
            app.dirty=true;
        }
        if (backlight && light!=backlight) screen_brightness(backlight=light);
        if (resuming && fresh && in.generation==generation) {
            resuming=false;
            app.dirty=true;
        }
        live=live_capture(&in,start,generation);
        app_probe_ready(&app,live!=NULL);
        app_trend_tick(&app,live,in.seq);
        app_watch_tick(&app,live,in.seq,in.time);
        if (app.cal_save) {
            bool saved=calibration_save(&app.cal.candidate);
            app_cal_saved(&app,saved);
            ESP_LOGI(TAG,"cal saved=%d map=%d,%d,%d,%d",saved,app.mapping.left,
                     app.mapping.right,app.mapping.top,app.mapping.bottom);
        }
        if (app.watch_save) app_watch_saved(&app,watch_threshold_save(app.draft_watch_threshold));
        if (app.apply && !app.waiting && app.target_hz!=app.hz) {
            xQueueOverwrite(requests,&app.target_hz);
            app.waiting=true;
            app_notice(&app,TR("正在切档 请保持供电","Switching. Keep power on"));
        }
        rate_reply_t result;
        if (app.apply && (!app.waiting || xQueueReceive(replies,&result,0)==pdPASS)) {
            bool ok=!app.waiting || result.ok;
            if (app.waiting) { app.hz=result.hz; app.original_hz=result.original; }
            bool debug_changed=app.debug_mode!=app.draft_debug;
            ok=ok && (!debug_changed || !app.draft_debug || debug_available) && prefs_save(&app);
            app_applied(&app,ok);
            if (ok) {
                if (debug_changed) {
                    debug_serial_set_enabled(app.debug_mode);
                    if (app.debug_mode) ESP_LOGI(TAG,"MLX90642BCB %s debug mode enabled",app.version);
                }
                screen_brightness(backlight=app_backlight(&app));
                screen_rotate(app.prefs.rotate);
            }
        }
        if (app.page==HOME && !app_pick_ready(&app)) {
            timing=false;
            if (fresh || app.dirty) {
                app.dirty=false;
                bool active_error=in.generation==generation && in.fault!=SENSOR_FRAME;
                const char *status=resuming ? TR("正在唤醒探头","Waking sensor") : !in.errors && !in.seq ? TR("正在检测探头","Checking sensor") :
                    reason(active_error ? in.fault : SENSOR_WAIT);
                ui_fault(&app,status,!resuming && active_error ? in.recover : 0);
                screen_present(canvas);
                display_ready=true;
            }
            app.fps10=-1;
            continue;
        }
        if (!app.frozen && live && in.seq!=visible_seq) {
            visible=*live;
            visible_seq=in.seq;
            if (!app.reviewing && (app.page==HOME || app.page==PICK || app.page==COMPARE)) app.dirty=true;
        }
        app.errors=in.i2c;
        app.skipped=skipped;
        if (app.dirty && (visible_seq || app.page!=HOME)) {
            app.dirty=false;
            ui_draw(&app,app.reviewing ? media_frame() : app.page==HOT_MONITOR ? live : &visible);
            uint32_t rendered=now_ms();
            bool presented=true;
            if (app.partial_refresh && app.page==HOME && !app.full) presented=screen_present_thermal(canvas);
            else screen_present(canvas);
            display_ready=true;
            if (!backlight && light) screen_brightness(backlight=light);
            if (timing) {
                unsigned latency=now_ms()-pressed_at;
                if (latency>max_ms) max_ms=latency;
                ++taps;
                if (latency>100) ++slow;
                timing=false;
            }
            if (!app.frozen && app.page==HOME && sent!=visible_seq) {
                skipped+=visible_seq-sent-1;
                sent=visible_seq;
                if (presented) {
                    ++shown;
                    draw+=rendered-start;
                    spi+=now_ms()-rendered;
                }
            }
        }
        uint32_t end=now_ms();
        uint32_t dt = end - report;
        if (dt >= 2000) {
            unsigned captured = in.seq - seq;
            int fps10 = (shown * 10000u + dt / 2) / dt;
            int battery_mv=app.page==BATTERY_DIAG ? app.diag->mv[BAT_POINTS-1] : app.battery.mv;
            ESP_LOGI(TAG, "set=%dHz capture=%.1f fps=%.1f frames=%u read=%ums draw=%ums spi=%ums "
                     "ctr=%.1f errors=%u i2c=%u rejected=%u overlap=%u skipped=%u bat_mv=%d flags=%04x/%04x "
                     "min=%.2f max=%.2f auto=%d..%d auto_changes=%u overrange=%u",
                     in.hz, captured*1000.0/dt, fps10/10.0, (unsigned)in.seq,
                     captured ? (unsigned)(in.read_ms-reads)/captured : 0,
                     shown ? draw/shown : 0, shown ? spi/shown : 0,
                     in.frame.center_tenths!=INVALID_TENTHS ? in.frame.center_tenths/10.0 : NAN,
                     in.errors, in.i2c, in.rejected, in.overlaps, skipped, battery_mv, in.before, in.after,
                     in.frame.cold_index>=0 ? in.frame.minimum/50.0 : NAN,
                     in.frame.peak_index>=0 ? in.frame.peak/50.0 : NAN,in.frame.low/50,in.frame.high/50,
                     in.range_changes,in.frame.overrange_count);
            ESP_LOGI(TAG,"page=%d full=%d frozen=%d recording=%d touch_n=%u touch_ms_max=%u "
                     "touch_gt100=%u stack_free=%u",app.page,app.full,app.frozen,app.recording,
                     taps,max_ms,slow,(unsigned)uxTaskGetStackHighWaterMark(NULL));
            taps=max_ms=slow=0;
            if (app.recording) ESP_LOGI(TAG,"recorded=%u dropped=%u",app.written,app.dropped);
            app.fps10=shown ? fps10 : -1;
            remote_debug_sample(&app,(captured*10000u+dt/2)/dt);
            report = end;
            seq = in.seq;
            reads = in.read_ms;
            draw = spi = shown = 0;
        }
    }
}
