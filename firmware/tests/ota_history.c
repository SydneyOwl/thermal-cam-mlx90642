#include "ota_history.h"
#include "ui.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// The OTA fixture links the shared network UI without the device socket port.
bool network_port_parse_ipv4(const char *text,uint32_t *address)
{
    (void)text;
    (void)address;
    assert(!"Unexpected remote address edit in OTA test");
    return false;
}

int main(void)
{
    const uint32_t running=12004, candidate=12005, prior_rejected=12003;
    const ota_history_t staged={candidate,prior_rejected,0x11};
    ota_history_t history=staged;
    assert(ota_history_reconcile(&history,running,false)==OTA_FAILED);
    assert(!history.pending && !history.subtype && history.rejected==prior_rejected);
    assert(ota_history_reconcile(&history,running,false)==OTA_IDLE);

    history=staged;
    assert(ota_history_reconcile(&history,running,true)==OTA_ROLLED_BACK);
    assert(!history.pending && !history.subtype && history.rejected==candidate);

    history=staged;
    assert(ota_history_reconcile(&history,candidate,false)==OTA_SUCCESS);
    assert(!history.pending && !history.subtype && history.rejected==prior_rejected);

    // Old blobs and the fallback for a slot with stale rejection metadata
    // carry a build but lack a trustworthy target. Keep that build retryable.
    uint32_t legacy[]={candidate,prior_rejected};
    assert(sizeof legacy==offsetof(ota_history_t,subtype));
    history=(ota_history_t){0};
    memcpy(&history,legacy,sizeof legacy);
    assert(ota_history_reconcile(&history,running,true)==OTA_FAILED);
    assert(!history.pending && history.rejected==prior_rejected);

    static app_t app;
    app_init(&app);
    app.page=OTA_UPDATE;
    for (int state=OTA_PREPARING; state<=OTA_RESTARTING; ++state) {
        app.network.update=state;
        assert(app_instrument_mode(&app)==PAUSED_MODE);
    }
    app.network.update=OTA_SELF_TEST;
    assert(app_instrument_mode(&app)==THERMAL_MODE);
    assert(network_action(&app,BACK) && app.page==OTA_UPDATE);
    app.network.update=OTA_SUCCESS;
    assert(app_instrument_mode(&app)==PAUSED_MODE);
    assert(network_action(&app,BACK) && app.page==NETWORK_SETTINGS);
    assert(network_action(&app,BACK) && app.page==SETTINGS);
    app_action(&app,BACK,0,0);
    assert(app.page==LAUNCHER && app_instrument_mode(&app)==PAUSED_MODE);
    app.page=OTA_UPDATE;
    puts("PASS: OTA capture mode and self-test UI lock");

    app.network.update=OTA_FAILED;
    app.network.ota_error=OTA_INSTALL_INTERRUPTED;
    assert(!strcmp(ota_issue(app.network.ota_error),"安装中断 可重新检查"));
    assert(!strcmp(ota_issue(OTA_CERTIFICATE),"证书校验失败"));
    assert(!strcmp(ota_issue(OTA_TIMEOUT),"网络请求超时"));
    assert(!strcmp(ota_issue(OTA_NO_MEMORY),"可用内存不足"));
    assert(network_action(&app,OTA_CHECK) && app.network.request==NET_CHECK);
    puts("PASS: OTA interruption before boot selection, real rollback, confirmed boot, legacy history and retry UI");
    app_init(&app);
    app.touch=true;
    app.page=NETWORK_SETTINGS;
    app.network.link=WIFI_CONNECTED;
    app.network.update=OTA_CHECKING;
    app_action(&app,RESTORE_START,0,0);
    assert(app.network.backup==BACKUP_BUSY && !app.network.request);
    app_action(&app,BACK,0,0);
    app.network.update=OTA_IDLE;
    app_action(&app,BACKUP_CONFIRM,0,0);
    assert(app.page==NETWORK_SETTINGS && !app.network.request);
    app_action(&app,BACKUP_START,0,0);
    assert(app.page==BACKUP_STATUS && app.network.backup==BACKUP_ASK && !app.network.request);
    app_action(&app,BACK,0,0);
    assert(app.page==NETWORK_SETTINGS && !app.network.request);
    app_action(&app,BACKUP_START,0,0);
    app.busy=true;
    app_action(&app,BACKUP_CONFIRM,0,0);
    assert(app.network.backup==BACKUP_BUSY && !app.network.request);
    app.busy=false;
    app_action(&app,BACK,0,0);
    app_action(&app,BACKUP_START,0,0);
    app_action(&app,BACKUP_CONFIRM,0,0);
    assert(app.network.backup==BACKUP_WAIT && app.network.request==NET_BACKUP);
    app.network.request=NET_NONE;
    app_action(&app,BACKUP_CONFIRM,0,0);
    assert(app.network.backup==BACKUP_WAIT && !app.network.request);
    app.network.backup=BACKUP_SAVED;
    app_action(&app,BACK,0,0);
    app_action(&app,RESTORE_START,0,0);
    assert(app.network.backup==BACKUP_ASK && !app.network.request);
    app_action(&app,NVS_CONFIRM,0,0);
    assert(app.network.backup==BACKUP_ASK && !app.network.request);
    app_action(&app,BACK,0,0);
    assert(app.page==NETWORK_SETTINGS && !app.network.request);
    app_action(&app,RESTORE_START,0,0);
    app_action(&app,BACKUP_CONFIRM,0,0);
    assert(app.page==BACKUP_STATUS && app.network.request==NET_RESTORE);
    puts("PASS: backup/restore confirmation, busy recheck, cancellation and repeated taps");
    app.network.backup=BACKUP_DOWNLOADING;
    app.now=1000000;
    app_idle_tick(&app);
    app_action(&app,BACK,0,0);
    app_action(&app,BACKUP_START,0,0);
    assert(app.idle==SCREEN_AWAKE && app.page==BACKUP_STATUS && app.network.request==NET_RESTORE);
    app.network.backup=BACKUP_NVS_ERROR;
    app_action(&app,NVS_CONFIRM,0,0);
    assert(app.network.backup==BACKUP_NVS_ERROR);
    app_action(&app,NVS_RESET,0,0);
    assert(app.network.backup==BACKUP_RESET_ASK);
    app_action(&app,BACK,0,0);
    assert(app.network.backup==BACKUP_NVS_ERROR);
    app_action(&app,NVS_RESET,0,0);
    app_action(&app,NVS_CONFIRM,0,0);
    assert(app.network.backup==BACKUP_RESETTING && app.factory==FACTORY_IDLE);
    puts("PASS: restore UI lock, OTA exclusion, independent fault reset and cancellation");
    return 0;
}
