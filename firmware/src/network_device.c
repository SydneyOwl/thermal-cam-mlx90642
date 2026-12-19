#include "network_device.h"
#include "remote_debug.h"
#include "ota_history.h"
#include "rd_ota.h"
#include "rd_backup.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include <stddef.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { GOT_IP=BIT0, LINK_DOWN=BIT1, AUTH_FAILED=BIT2, CANCEL_DOWNLOAD=BIT3,
       SLEEP_REQUEST=BIT4, SLEEP_READY=BIT5, CONNECT_MS=12000, RETRY_MS=15000 };
typedef struct {
    // Retain the layout of the existing wifi1 blob across updates and rollbacks.
    uint8_t enabled, reserved, secure;
    char ssid[33], password[WIFI_PASS_MAX+1];
} wifi_prefs_t;
typedef struct {
    network_request_t action;
    unsigned backup_id;
    unsigned selected;
    char password[WIFI_PASS_MAX+1];
} net_command_t;
typedef struct {
    wifi_state_t link;
    wifi_issue_t wifi_error;
    ota_state_t update;
    ota_issue_t ota_error;
    backup_state_t backup;
    unsigned backup_id, backup_progress;
    nvs_image_t *restore;
    bool scanning;
    unsigned ap_count, progress;
    char saved[33], version[16], notes[sizeof(((rd_release_t *)0)->notes)];
    struct { char ssid[33]; bool secure; } aps[WIFI_AP_MAX];
} net_view_t;

static const char *const TAG="network";
static QueueHandle_t commands, reports;
static EventGroupHandle_t events;
static esp_netif_t *station;
static bool wifi_events, ip_events, wifi_ready, radio_on, retry_saved;
static int64_t retry_at;
static nvs_handle_t nvs;
static wifi_prefs_t prefs;
static ota_history_t history;
static rd_release_t release;
static uint32_t running_build;
static net_view_t view, screen_view;
static wifi_ap_t screen_aps[WIFI_AP_MAX];
static bool preparing;
static network_request_t pending_backup;
static unsigned backup_id;
static uint32_t prepare_at;
static bool boot_pending;
static bool load_saved_wifi;
static int64_t boot_since;
static esp_timer_handle_t boot_timer;

static void send_view(void)
{
    xQueueOverwrite(reports,&view);
}

static void wifi_event(void *arg,esp_event_base_t base,int32_t id,void *payload)
{
    (void)arg;
    if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(events,GOT_IP);
    } else if (base==IP_EVENT && id==IP_EVENT_STA_LOST_IP) {
        xEventGroupClearBits(events,GOT_IP);
    } else if (base==WIFI_EVENT && (id==WIFI_EVENT_STA_DISCONNECTED || id==WIFI_EVENT_STA_STOP)) {
        xEventGroupClearBits(events,GOT_IP);
        EventBits_t bits=LINK_DOWN;
        if (id==WIFI_EVENT_STA_DISCONNECTED) {
            const wifi_event_sta_disconnected_t *down=payload;
            if (down->reason==WIFI_REASON_AUTH_FAIL || down->reason==WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                down->reason==WIFI_REASON_HANDSHAKE_TIMEOUT || down->reason==WIFI_REASON_MIC_FAILURE)
                bits|=AUTH_FAILED;
        }
        xEventGroupSetBits(events,bits);
    }
}

static bool init_wifi(void)
{
    if (wifi_ready) return true;
    if (!station) {
        esp_err_t e=esp_netif_init();
        if (e!=ESP_OK && e!=ESP_ERR_INVALID_STATE) return false;
        e=esp_event_loop_create_default();
        if (e!=ESP_OK && e!=ESP_ERR_INVALID_STATE) return false;
        station=esp_netif_create_default_wifi_sta();
        if (!station) return false;
    }
    if (!wifi_events) {
        if (esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL)!=ESP_OK) return false;
        wifi_events=true;
    }
    if (!ip_events) {
        if (esp_event_handler_register(IP_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL)!=ESP_OK) return false;
        ip_events=true;
    }
    wifi_init_config_t config=WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable=0;
    if (esp_wifi_init(&config)!=ESP_OK) return false;
    wifi_ready=esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK && esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK;
    if (!wifi_ready) esp_wifi_deinit();
    return wifi_ready;
}

static bool save_wifi(const wifi_prefs_t *next)
{
    if (!nvs || nvs_set_blob(nvs,"wifi1",next,sizeof *next)!=ESP_OK || nvs_commit(nvs)!=ESP_OK) {
        view.wifi_error=WIFI_SAVE_FAILED;
        return false;
    }
    prefs=*next;
    memcpy(view.saved,prefs.ssid,sizeof view.saved);
    return true;
}

static bool save_history(ota_history_t next)
{
    if (!nvs || nvs_set_blob(nvs,"ota1",&next,sizeof next)!=ESP_OK || nvs_commit(nvs)!=ESP_OK)
        return false;
    history=next;
    return true;
}

static bool rejected_slot(const esp_partition_t *slot)
{
    esp_ota_img_states_t state;
    return slot && esp_ota_get_state_partition(slot,&state)==ESP_OK &&
           (state==ESP_OTA_IMG_INVALID || state==ESP_OTA_IMG_ABORTED);
}

static bool pending_rolled_back(void)
{
    if (!history.subtype || history.subtype>UINT8_MAX) return false;
    const esp_partition_t *slot=esp_partition_find_first(ESP_PARTITION_TYPE_APP,history.subtype,NULL);
    esp_app_desc_t desc;
    uint32_t build;
    return rejected_slot(slot) && esp_ota_get_partition_description(slot,&desc)==ESP_OK &&
           memchr(desc.version,0,sizeof desc.version) && rd_version_build(desc.version,&build) &&
           build==history.pending;
}

static bool power_on(void)
{
    if (radio_on) return true;
    if (!init_wifi() || esp_wifi_start()!=ESP_OK) {
        view.wifi_error=WIFI_POWER_FAILED;
        return false;
    }
    radio_on=true;
    view.link=WIFI_DISCONNECTED;
    view.wifi_error=WIFI_NO_ISSUE;
    return true;
}

static void disconnect(void)
{
    wifi_ap_record_t current;
    bool associated=esp_wifi_sta_get_ap_info(&current)==ESP_OK;
    xEventGroupClearBits(events,GOT_IP|LINK_DOWN|AUTH_FAILED);
    if (esp_wifi_disconnect()==ESP_OK && associated)
        xEventGroupWaitBits(events,LINK_DOWN,pdFALSE,pdFALSE,pdMS_TO_TICKS(500));
    xEventGroupClearBits(events,GOT_IP|LINK_DOWN|AUTH_FAILED);
}

static void connect_station(const wifi_prefs_t *profile,bool remember)
{
    if (!radio_on) return;
    view.link=WIFI_CONNECTING;
    view.wifi_error=WIFI_NO_ISSUE;
    send_view();
    disconnect();
    wifi_config_t config={0};
    memcpy(config.sta.ssid,profile->ssid,strnlen(profile->ssid,sizeof config.sta.ssid));
    memcpy(config.sta.password,profile->password,strnlen(profile->password,sizeof config.sta.password));
    config.sta.threshold.authmode=profile->secure ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    config.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method=WIFI_CONNECT_AP_BY_SIGNAL;
    config.sta.pmf_cfg.capable=true;
    EventBits_t result=0;
    if (esp_wifi_set_config(WIFI_IF_STA,&config)==ESP_OK && esp_wifi_connect()==ESP_OK)
        result=xEventGroupWaitBits(events,GOT_IP|AUTH_FAILED|SLEEP_REQUEST,pdFALSE,pdFALSE,pdMS_TO_TICKS(CONNECT_MS));
    mbedtls_platform_zeroize(&config,sizeof config);
    if ((result&GOT_IP) && (xEventGroupGetBits(events)&GOT_IP)) {
        view.link=WIFI_CONNECTED;
        if (remember) retry_saved=save_wifi(profile);
    } else {
        disconnect();
        view.link=WIFI_DISCONNECTED;
        view.wifi_error=result&SLEEP_REQUEST ? WIFI_NO_ISSUE : result&AUTH_FAILED ? WIFI_BAD_PASS : WIFI_UNREACHABLE;
    }
    retry_at=esp_timer_get_time()+RETRY_MS*INT64_C(1000);
    send_view();
}

static bool personal(wifi_auth_mode_t auth)
{
    return auth==WIFI_AUTH_OPEN || auth==WIFI_AUTH_WPA_PSK || auth==WIFI_AUTH_WPA2_PSK ||
        auth==WIFI_AUTH_WPA_WPA2_PSK || auth==WIFI_AUTH_WPA3_PSK || auth==WIFI_AUTH_WPA2_WPA3_PSK;
}

static void scan(void)
{
    view.ap_count=0;
    view.scanning=true;
    send_view();
    uint16_t count=WIFI_AP_MAX*2;
    wifi_ap_record_t *records=calloc(count,sizeof *records);
    if (radio_on && records && esp_wifi_scan_start(NULL,true)==ESP_OK &&
        esp_wifi_scan_get_ap_records(&count,records)==ESP_OK) {
        view.wifi_error=WIFI_NO_ISSUE;
        for (unsigned i=0;i<count && view.ap_count<WIFI_AP_MAX;++i) {
            const wifi_ap_record_t *ap=&records[i];
            if (!ap->ssid[0] || !personal(ap->authmode)) continue;
            size_t length=strnlen((const char *)ap->ssid,32);
            unsigned j=0;
            for (;j<view.ap_count;++j)
                if (strlen(view.aps[j].ssid)==length && !memcmp(view.aps[j].ssid,ap->ssid,length) &&
                    view.aps[j].secure==(ap->authmode!=WIFI_AUTH_OPEN)) break;
            if (j!=view.ap_count) continue;
            memcpy(view.aps[j].ssid,ap->ssid,length);
            view.aps[j].ssid[length]=0;
            view.aps[j].secure=ap->authmode!=WIFI_AUTH_OPEN;
            ++view.ap_count;
        }
    } else {
        view.wifi_error=WIFI_SCAN_FAILED;
        if (radio_on) esp_wifi_clear_ap_list();
    }
    free(records);
    view.scanning=false;
    send_view();
}

static void update_stage(ota_state_t state,unsigned progress)
{
    view.update=state;
    view.progress=progress;
    send_view();
}

static void fail_update(ota_issue_t issue)
{
    view.ota_error=issue;
    update_stage(OTA_FAILED,0);
}

static void check_updates(void)
{
    view.ota_error=OTA_NO_ISSUE;
    view.version[0]=view.notes[0]=0;
    update_stage(OTA_CHECKING,0);
    if (!(xEventGroupGetBits(events)&GOT_IP)) { fail_update(OTA_NO_WIFI); return; }
    ota_issue_t issue=rd_check(&release);
    if (issue) fail_update(issue);
    else if (release.build<=running_build) update_stage(OTA_CURRENT,0);
    else if (release.build==history.rejected) fail_update(OTA_REJECTED_BUILD);
    else {
        memcpy(view.version,release.version,sizeof view.version);
        memcpy(view.notes,release.notes,sizeof view.notes);
        update_stage(OTA_AVAILABLE,0);
    }
}

static bool cancelled(void)
{
    return (xEventGroupGetBits(events)&CANCEL_DOWNLOAD)!=0;
}

static void install(void)
{
    if (cancelled()) { update_stage(OTA_CANCELLED,0); return; }
    if (view.update!=OTA_AVAILABLE || release.build<=running_build || release.build==history.rejected) {
        fail_update(OTA_BAD_IMAGE);
        return;
    }
    if (!(xEventGroupGetBits(events)&GOT_IP)) { fail_update(OTA_NO_WIFI); return; }
    view.ota_error=OTA_NO_ISSUE;
    update_stage(OTA_DOWNLOADING,0);
    const esp_partition_t *slot;
    bool was_cancelled;
    ota_issue_t error=rd_download(&release,&slot,&was_cancelled,cancelled,update_stage);
    if (was_cancelled) update_stage(OTA_CANCELLED,0);
    else if (error) fail_update(error);
    else {
        // esp_ota_begin usually clears old inactive slot metadata. If an old
        // rejection remains, trust this slot only after the boot switch succeeds.
        ota_history_t next={.pending=release.build,.rejected=history.rejected,
                            .subtype=rejected_slot(slot) ? 0 : slot->subtype};
        if (!save_history(next)) fail_update(OTA_WRITE_FAILED);
        else if (esp_ota_set_boot_partition(slot)!=ESP_OK) {
            save_history((ota_history_t){.rejected=history.rejected});
            fail_update(OTA_WRITE_FAILED);
        } else {
            if (!next.subtype) {
                next.subtype=slot->subtype;
                if (!save_history(next)) ESP_LOGW(TAG,"Could not record OTA boot slot");
            }
            update_stage(OTA_RESTARTING,100);
            vTaskDelay(pdMS_TO_TICKS(900));
            esp_restart();
        }
    }
    ESP_LOGI(TAG,"internal free=%u largest=%u worker stack=%u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

static void backup_stage(backup_state_t stage,unsigned progress)
{
    // A lost receipt can replay the same ciphertext. Keep the high-water mark.
    if (stage==BACKUP_REUPLOADING && progress<view.backup_progress) progress=view.backup_progress;
    if (view.backup==stage && view.backup_progress==progress) return;
    view.backup=stage;
    view.backup_progress=progress;
    send_view();
}

static void backup_request(bool restore)
{
    view.backup=BACKUP_IDLE;
    if (!(xEventGroupGetBits(events)&GOT_IP)) { backup_stage(BACKUP_OFFLINE,0); return; }
    if (!nvs || history.pending || view.update==OTA_CHECKING || ota_installing(view.update)) {
        backup_stage(BACKUP_BUSY,0);
        return;
    }
    nvs_image_t *image=NULL;
    backup_state_t result=rd_backup(restore,esp_app_get_description()->version,running_build,
                                    backup_stage,&image);
    if (image) {
        // The last report transfers exclusive ownership. No reconnects or
        // NVS accesses from this worker are allowed after the handoff.
        if (esp_wifi_stop()!=ESP_OK) {
            nvs_image_free(image);
            backup_stage(BACKUP_BUSY,0);
            return;
        }
        nvs_close(nvs);
        nvs=0;
        mbedtls_platform_zeroize(&prefs,sizeof prefs);
        view.link=WIFI_OFF;
        view.restore=image;
        backup_stage(BACKUP_WRITING,0);
        vTaskDelete(NULL);
    }
    backup_stage(result,0);
}

static void handle(const net_command_t *cmd)
{
    if (cmd->action==NET_BACKUP || cmd->action==NET_RESTORE) {
        view.backup_id=cmd->backup_id;
        backup_request(cmd->action==NET_RESTORE);
        return;
    }
    wifi_prefs_t next=prefs;
    switch (cmd->action) {
        case NET_ENABLE:
            if (power_on()) {
                next.enabled=1;
                bool saved=save_wifi(&next);
                retry_saved=next.ssid[0]!=0;
                if (retry_saved) connect_station(&next,false);
                if (!saved) view.wifi_error=WIFI_SAVE_FAILED;
            }
            break;
        case NET_DISABLE:
        case NET_FORGET:
            if (cmd->action==NET_DISABLE) {
                if (radio_on && esp_wifi_stop()!=ESP_OK) { view.wifi_error=WIFI_POWER_FAILED; break; }
                next.enabled=0;
                radio_on=false;
            } else {
                if (radio_on) disconnect();
                mbedtls_platform_zeroize(next.ssid,sizeof next.ssid);
                mbedtls_platform_zeroize(next.password,sizeof next.password);
                next.secure=0;
            }
            view.link=radio_on ? WIFI_DISCONNECTED : WIFI_OFF;
            view.wifi_error=WIFI_NO_ISSUE;
            retry_saved=false;
            save_wifi(&next);
            break;
        case NET_SCAN:
            scan();
            break;
        case NET_CONNECT:
            if (cmd->selected<view.ap_count && radio_on) {
                memcpy(next.ssid,view.aps[cmd->selected].ssid,sizeof next.ssid);
                memcpy(next.password,cmd->password,sizeof next.password);
                next.enabled=1;
                next.secure=view.aps[cmd->selected].secure;
                retry_saved=false;
                connect_station(&next,true);
            }
            break;
        case NET_CHECK:
            check_updates();
            break;
        case NET_INSTALL:
            install();
            break;
        case NET_DISMISS:
            view.update=OTA_IDLE;
            view.ota_error=OTA_NO_ISSUE;
            break;
        case NET_BOOT_VALID:
            if (history.pending) save_history((ota_history_t){.rejected=history.rejected});
            view.update=OTA_SUCCESS;
            send_view();
            if (prefs.enabled && power_on()) {
                retry_saved=prefs.ssid[0]!=0;
                if (retry_saved) connect_station(&prefs,false);
            }
            break;
        default:
            break;
    }
    mbedtls_platform_zeroize(&next,sizeof next);
    send_view();
}

static void worker(void *arg)
{
    bool testing=(bool)(uintptr_t)arg;
    if (nvs_open("network",NVS_READWRITE,&nvs)==ESP_OK) {
        size_t size=sizeof prefs;
        if (!load_saved_wifi || nvs_get_blob(nvs,"wifi1",&prefs,&size)!=ESP_OK || size!=sizeof prefs ||
            prefs.enabled>1 || prefs.secure>1 || prefs.ssid[32] || prefs.password[WIFI_PASS_MAX])
            mbedtls_platform_zeroize(&prefs,sizeof prefs);
        size=sizeof history;
        if (nvs_get_blob(nvs,"ota1",&history,&size)!=ESP_OK ||
            (size!=sizeof history && size!=offsetof(ota_history_t,subtype)))
            history=(ota_history_t){0};
    }
    prefs.reserved=0;
    memcpy(view.saved,prefs.ssid,sizeof view.saved);
    if (testing) view.update=OTA_SELF_TEST;
    else if (history.pending) {
        ota_history_t resolved=history;
        view.update=ota_history_reconcile(&resolved,running_build,pending_rolled_back());
        if (view.update==OTA_FAILED) view.ota_error=OTA_INSTALL_INTERRUPTED;
        if (!save_history(resolved)) {
            history=resolved;
            ESP_LOGW(TAG,"Could not persist OTA startup result");
        }
    }
    send_view();
    if (!testing && prefs.enabled && power_on()) {
        retry_saved=prefs.ssid[0]!=0;
        if (retry_saved) connect_station(&prefs,false);
    }
    send_view();
    bool suspended=false, resume_radio=false;
    for (;;) {
        if (xEventGroupGetBits(events)&SLEEP_REQUEST) {
            if (!suspended && (!radio_on || esp_wifi_stop()==ESP_OK)) {
                resume_radio=radio_on;
                radio_on=false;
                view.link=WIFI_OFF;
                xEventGroupClearBits(events,GOT_IP|LINK_DOWN|AUTH_FAILED);
                send_view();
                suspended=true;
            }
            if (suspended) xEventGroupSetBits(events,SLEEP_READY);
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        if (suspended) {
            xEventGroupClearBits(events,SLEEP_READY);
            suspended=false;
            if (resume_radio && power_on()) retry_at=0;
            send_view();
        }
        net_command_t cmd;
        if (xQueueReceive(commands,&cmd,pdMS_TO_TICKS(150))==pdPASS) {
            handle(&cmd);
            mbedtls_platform_zeroize(&cmd,sizeof cmd);
        }
        if (view.link==WIFI_CONNECTED && !(xEventGroupGetBits(events)&GOT_IP)) {
            view.link=WIFI_DISCONNECTED;
            view.wifi_error=WIFI_UNREACHABLE;
            retry_at=esp_timer_get_time()+RETRY_MS*INT64_C(1000);
            send_view();
        }
        if (radio_on && retry_saved && view.link==WIFI_DISCONNECTED && esp_timer_get_time()>=retry_at)
            connect_station(&prefs,false);
    }
}

static void boot_timeout(void *arg)
{
    (void)arg;
    ESP_LOGE(TAG,"OTA startup self-test timed out");
    esp_restart(); // The rollback bootloader marks the pending image aborted.
}

void network_boot_begin(void)
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)==ESP_OK &&
        state==ESP_OTA_IMG_PENDING_VERIFY) {
        boot_pending=true;
        boot_since=esp_timer_get_time();
        const esp_timer_create_args_t timer={.callback=boot_timeout,.name="ota-selftest"};
        ESP_ERROR_CHECK(esp_timer_create(&timer,&boot_timer));
        ESP_ERROR_CHECK(esp_timer_start_once(boot_timer,15000000));
    }
}

void network_device_init(app_t *app,bool load_wifi)
{
    load_saved_wifi=load_wifi;
    app->network.aps=screen_aps;
    if (boot_pending) {
        app->network.update=OTA_SELF_TEST;
        app->page=OTA_UPDATE;
    }
    events=xEventGroupCreate();
    commands=xQueueCreate(2,sizeof(net_command_t));
    reports=xQueueCreate(1,sizeof(net_view_t));
    if (!events || !commands || !reports || !rd_version_build(app->version,&running_build) ||
        xTaskCreate(worker,"network",14336,(void *)(uintptr_t)boot_pending,3,NULL)!=pdPASS) {
        commands=NULL;
        reports=NULL;
        app->network.wifi_error=WIFI_POWER_FAILED;
    }
}

bool network_sleep(bool prepare)
{
    if (!commands) return true;
    if (!prepare) {
        xEventGroupClearBits(events,SLEEP_REQUEST|SLEEP_READY);
        return true;
    }
    return (xEventGroupSetBits(events,SLEEP_REQUEST)&SLEEP_READY)!=0;
}

static void apply_view(app_t *app)
{
    network_ui_t *n=&app->network;
    wifi_state_t prior_link=n->link;
    ota_state_t prior_update=n->update;
    backup_state_t prior_backup=n->backup;
    if (app->page==BACKUP_STATUS && backup_locked(n->backup) &&
        screen_view.backup_id==backup_id && screen_view.backup!=BACKUP_IDLE) {
        n->backup=screen_view.backup;
        n->backup_progress=screen_view.backup_progress;
    }
    n->link=screen_view.link;
    n->wifi_error=screen_view.wifi_error;
    n->scanning=screen_view.scanning;
    n->ap_count=screen_view.ap_count;
    for (unsigned i=0;i<n->ap_count;++i)
        screen_aps[i]=(wifi_ap_t){screen_view.aps[i].ssid,screen_view.aps[i].secure};
    n->saved_ssid=*screen_view.saved ? screen_view.saved : NULL;
    n->candidate=*screen_view.version ? screen_view.version : NULL;
    n->notes=screen_view.notes;
    n->update=boot_pending ? OTA_SELF_TEST : preparing ? OTA_PREPARING : screen_view.update;
    n->ota_error=screen_view.ota_error;
    n->progress=screen_view.progress;
    if (app->page==WIFI_PASSWORD && prior_link==WIFI_CONNECTING && n->link==WIFI_CONNECTED) {
        mbedtls_platform_zeroize(n->password,sizeof n->password);
        n->reveal=false;
        app->page=WIFI_SETTINGS;
    }
    if (prior_update!=n->update || prior_link!=n->link || prior_backup!=n->backup || app->page==WIFI_SCAN) {
        app->count=0;
        app->pressed=NONE;
    }
    app->dirty=true;
}

nvs_image_t *network_device_poll(app_t *app,bool acquisition_paused)
{
    network_ui_t *n=&app->network;
    if (n->request==NET_BACKUP || n->request==NET_RESTORE) ++backup_id;
    if (reports && xQueueReceive(reports,&screen_view,0)==pdPASS) {
        apply_view(app);
        if (screen_view.restore) return screen_view.restore;
    }
    network_request_t action=n->request;
    n->request=NET_NONE;
    const uint32_t prepare_timeout=4000;
    if (action==NET_BACKUP || action==NET_RESTORE) {
        pending_backup=action;
        prepare_at=app->now;
        action=NET_NONE;
    }
    if (pending_backup) {
        if (acquisition_paused && !app->busy && !app->storage_cmd && !app->recording &&
            app->share.view.phase==SHARE_IDLE) {
            action=pending_backup;
            pending_backup=NET_NONE;
        } else if (app->now-prepare_at>=prepare_timeout) {
            pending_backup=NET_NONE;
            n->backup=BACKUP_BUSY;
            app->dirty=true;
        }
    }
    if (action==NET_INSTALL) {
        app->page=OTA_UPDATE;
        n->update=OTA_PREPARING;
        preparing=true;
        prepare_at=app->now;
        app->dirty=true;
        action=NET_NONE;
    }
    if (preparing && acquisition_paused && !app->busy && !app->storage_cmd && !app->recording) {
        preparing=false;
        n->update=OTA_DOWNLOADING;
        n->progress=0;
        if (events) xEventGroupClearBits(events,CANCEL_DOWNLOAD);
        action=NET_INSTALL;
        app->dirty=true;
    } else if (preparing && app->now-prepare_at>=prepare_timeout) {
        preparing=false;
        n->update=OTA_FAILED;
        n->ota_error=OTA_BUSY;
        app->dirty=true;
    }
    if (action==NET_NONE) return NULL;
    if (action==NET_CANCEL && events) {
        xEventGroupSetBits(events,CANCEL_DOWNLOAD);
        return NULL;
    }
    net_command_t cmd={.action=action,.selected=n->selected,.backup_id=backup_id};
    if (action==NET_CONNECT && app->page==WIFI_PASSWORD) memcpy(cmd.password,n->password,sizeof cmd.password);
    if (commands && xQueueSend(commands,&cmd,0)==pdPASS) {
        if (action==NET_CONNECT && app->page==WIFI_SCAN) app->page=WIFI_SETTINGS;
        if (action==NET_CONNECT) n->link=WIFI_CONNECTING;
        if (action==NET_SCAN) n->scanning=true;
        if (action==NET_CHECK) { n->update=OTA_CHECKING; n->ota_error=OTA_NO_ISSUE; }
    } else if (action==NET_BACKUP || action==NET_RESTORE) {
        n->backup=BACKUP_BUSY;
    } else if (action==NET_CHECK || action==NET_INSTALL) {
        n->update=OTA_FAILED;
        n->ota_error=commands ? OTA_BUSY : OTA_LAYOUT;
    } else {
        if (action==NET_SCAN) n->scanning=false;
        n->wifi_error=action==NET_SCAN ? WIFI_SCAN_FAILED : commands ? WIFI_SAVE_FAILED : WIFI_POWER_FAILED;
    }
    mbedtls_platform_zeroize(&cmd,sizeof cmd);
    app->dirty=true;
    return NULL;
}

void network_boot_poll(bool display_ready,bool acquisition_alive)
{
    if (!boot_pending || !commands || !display_ready || !acquisition_alive ||
        esp_timer_get_time()-boot_since<2000000) return;
    if (esp_ota_mark_app_valid_cancel_rollback()!=ESP_OK) return;
    boot_pending=false;
    esp_timer_stop(boot_timer);
    esp_timer_delete(boot_timer);
    const net_command_t cmd={.action=NET_BOOT_VALID};
    if (xQueueSend(commands,&cmd,0)!=pdPASS) ESP_LOGW(TAG,"Startup result queue unavailable");
    ESP_LOGI(TAG,"OTA startup self-test passed");
}
