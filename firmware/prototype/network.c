// Synthetic Wi-Fi and OTA for the LCD simulator.
#include "network.h"
#include "preview_version.h"
#include "remote_command.h"
#include <arpa/inet.h>
#include <string.h>

enum {
    MOCK_UPDATE, MOCK_CURRENT, MOCK_OFFLINE, MOCK_DENIED, MOCK_INTERRUPTED, MOCK_VERIFY, MOCK_ROLLBACK,
    SCAN_MS=500, CONNECT_MS=1100, CHECK_MS=750, DOWNLOAD_MS=4000, VERIFY_MS=1600,
    PREPARE_MS=300, WRITE_MS=1800, RESTART_MS=1300, SELF_TEST_MS=1700
};
static const char candidate[]=PREVIEW_NEXT_VERSION;
static const char notes[]="新增 Wi-Fi 配网和状态显示\n可在设备上检查并安装更新";
static const wifi_ap_t networks[]={{"Thermal-Lab",true},{"Guest",false},{"Studio-2G",true}};
static int scenario, remembered=-1;
static unsigned pending_ap, wifi_due, ota_since;
static bool wrong_password, rejected;
static uint32_t pairing_until, session_due, execute_until;
// Only the simulator's saved preferences, never a real credential or server.
static struct {
    bool valid, thm, partial, debug;
    prefs_t prefs;
    touch_map_t mapping;
    idle_prefs_t timers;
    int threshold, ap;
    char address[REMOTE_ADDRESS_SIZE];
} snapshot;
static uint32_t backup_since;

bool network_port_parse_ipv4(const char *text,uint32_t *address)
{
    return inet_pton(AF_INET,text,address)==1;
}

static void redraw(app_t *a)
{
    // A release after an asynchronous page or phase transition must be ignored.
    a->pressed=NONE;
    a->count=0;
    a->dirty=true;
}

static void connect(app_t *a,unsigned ap,bool saved)
{
    network_ui_t *n=&a->network;
    pending_ap=ap;
    wrong_password=!saved && networks[ap].secure && strcmp(n->password,"thermal42")!=0;
    wifi_due=a->now+CONNECT_MS;
    n->link=WIFI_CONNECTING;
    n->wifi_error=WIFI_NO_ISSUE;
    if (a->page==WIFI_SCAN) a->page=WIFI_SETTINGS;
}

void mock_network_boot(app_t *a,bool enabled,int saved)
{
    remembered=(unsigned)saved<sizeof networks/sizeof *networks ? saved : -1;
    char address[REMOTE_ADDRESS_SIZE];
    memcpy(address,a->network.remote.address,sizeof address);
    a->network=(network_ui_t){
        .link=enabled ? WIFI_DISCONNECTED : WIFI_OFF,
        .aps=networks,
        .saved_ssid=remembered>=0 ? networks[remembered].ssid : NULL
    };
    memcpy(a->network.remote.address,address,sizeof address);
    wifi_due=ota_since=0;
    pairing_until=session_due=execute_until=0;
    if (enabled && remembered>=0) connect(a,(unsigned)remembered,true);
    redraw(a);
}

int mock_network_saved_ap(void) { return remembered; }

void mock_network_scenario(app_t *a,int value)
{
    network_ui_t *n=&a->network;
    if ((unsigned)value>MOCK_ROLLBACK || value==scenario || ota_installing(n->update) ||
        backup_locked(n->backup)) return;
    scenario=value;
    rejected=false;
    if (scenario==MOCK_OFFLINE && n->link==WIFI_CONNECTED) {
        n->link=WIFI_DISCONNECTED;
        n->wifi_error=WIFI_UNREACHABLE;
    } else if (scenario!=MOCK_OFFLINE && n->link==WIFI_DISCONNECTED && remembered>=0 && !n->scanning &&
               a->page!=WIFI_PASSWORD && a->page!=WIFI_SCAN) {
        connect(a,(unsigned)remembered,true);
    }
    if (n->update==OTA_AVAILABLE && (scenario==MOCK_CURRENT || scenario==MOCK_OFFLINE || scenario==MOCK_DENIED)) {
        n->update=OTA_IDLE;
        n->candidate=NULL;
        if (a->page==OTA_NOTES || a->page==OTA_CONFIRM) a->page=OTA_UPDATE;
    }
    redraw(a);
}

static void ota_phase(app_t *a,ota_state_t state)
{
    a->network.update=state;
    ota_since=a->now;
    redraw(a);
}

static void check(app_t *a)
{
    a->network.ota_error=OTA_NO_ISSUE;
    a->network.candidate=NULL;
    ota_phase(a,OTA_CHECKING);
}

static void ota_fail(app_t *a,ota_issue_t reason)
{
    a->network.ota_error=reason;
    ota_phase(a,OTA_FAILED);
}

void mock_network_request(app_t *a)
{
    network_ui_t *n=&a->network;
    network_request_t request=n->request;
    n->request=NET_NONE;
    switch (request) {
        case NET_ENABLE:
            n->link=WIFI_DISCONNECTED;
            if (remembered>=0) connect(a,(unsigned)remembered,true);
            break;
        case NET_DISABLE:
        case NET_FORGET:
            if (request==NET_FORGET) {
                remembered=-1;
                n->saved_ssid=NULL;
            }
            if (request==NET_DISABLE) n->link=WIFI_OFF;
            else if (n->link!=WIFI_OFF) n->link=WIFI_DISCONNECTED;
            n->wifi_error=WIFI_NO_ISSUE;
            n->scanning=false;
            wifi_due=0;
            break;
        case NET_SCAN:
            n->scanning=true;
            n->ap_count=0;
            wifi_due=a->now+SCAN_MS;
            break;
        case NET_CONNECT:
            connect(a,n->selected,false);
            break;
        case NET_CHECK:
            check(a);
            break;
        case NET_INSTALL:
            a->page=OTA_UPDATE;
            n->progress=0;
            if (n->link==WIFI_CONNECTED) ota_phase(a,OTA_PREPARING);
            else ota_fail(a,OTA_NO_WIFI);
            break;
        case NET_CANCEL:
            ota_phase(a,OTA_CANCELLED);
            break;
        case NET_BACKUP:
        case NET_RESTORE:
            backup_since=a->now;
            n->backup=request==NET_BACKUP ? BACKUP_SAVING : BACKUP_LISTING;
            redraw(a);
            break;
        case NET_NONE:
        case NET_DISMISS:
        case NET_BOOT_VALID:
            break;
    }
}

static void backup_tick(app_t *a)
{
    network_ui_t *n=&a->network;
    unsigned elapsed=a->now-backup_since;
    if (!backup_locked(n->backup) || elapsed<400) return;
    if (scenario==MOCK_DENIED) n->backup=BACKUP_DISABLED;
    else if (n->restoring && !snapshot.valid) n->backup=BACKUP_MISSING;
    else if (scenario==MOCK_INTERRUPTED && elapsed>=1100) n->backup=BACKUP_TRANSFER;
    else if (elapsed<1900) {
        n->backup=n->restoring ? BACKUP_DOWNLOADING : BACKUP_UPLOADING;
        n->backup_progress=(elapsed-400)*100/1500;
    } else if (elapsed<2350) n->backup=n->restoring ? BACKUP_CHECKING : BACKUP_RECEIPT;
    else if (scenario==MOCK_VERIFY) n->backup=BACKUP_INVALID;
    else if (!n->restoring) {
        snapshot.valid=true;
        snapshot.prefs=a->prefs;
        snapshot.mapping=a->mapping;
        snapshot.timers=a->timers;
        snapshot.thm=a->save_thm;
        snapshot.partial=a->partial_refresh;
        snapshot.debug=a->debug_mode;
        snapshot.threshold=a->watch_threshold;
        snapshot.ap=remembered;
        memcpy(snapshot.address,n->remote.address,sizeof snapshot.address);
        n->backup=BACKUP_SAVED;
    } else if (elapsed<3150) {
        n->backup=BACKUP_WRITING;
        n->backup_progress=(elapsed-2350)*100/800;
    } else if (elapsed<3450) n->backup=BACKUP_READBACK;
    else if (elapsed<4100) n->backup=BACKUP_RESTARTING;
    else {
        a->prefs=a->draft=snapshot.prefs;
        a->flip=a->prefs.mirror;
        a->mapping=snapshot.mapping;
        a->timers=a->draft_timers=snapshot.timers;
        a->save_thm=a->draft_thm=snapshot.thm;
        a->partial_refresh=a->draft_partial_refresh=snapshot.partial;
        a->debug_mode=a->draft_debug=snapshot.debug;
        a->watch_threshold=a->draft_watch_threshold=snapshot.threshold;
        memcpy(n->remote.address,snapshot.address,sizeof snapshot.address);
        a->page=LAUNCHER;
        mock_network_boot(a,true,snapshot.ap);
    }
    redraw(a);
}

static void wifi_tick(app_t *a)
{
    network_ui_t *n=&a->network;
    if (!wifi_due || a->now<wifi_due) return;
    wifi_due=0;
    if (n->scanning) {
        n->scanning=false;
        n->ap_count=scenario==MOCK_OFFLINE ? 0 : sizeof networks/sizeof *networks;
    } else if (scenario==MOCK_OFFLINE || wrong_password) {
        n->link=WIFI_DISCONNECTED;
        n->wifi_error=scenario==MOCK_OFFLINE ? WIFI_UNREACHABLE : WIFI_BAD_PASS;
    } else {
        n->link=WIFI_CONNECTED;
        remembered=(int)pending_ap;
        n->saved_ssid=networks[pending_ap].ssid;
        memset(n->password,0,sizeof n->password);
        if (a->page==WIFI_PASSWORD) a->page=WIFI_SETTINGS;
    }
    redraw(a);
}

// The demo reports connection status to the same UI without opening a socket.
static void remote_tick(app_t *a)
{
    network_ui_t *n=&a->network;
    remote_ui_t *r=&n->remote;
    remote_request_t request=r->request;
    remote_state_t previous=r->state;
    bool previous_permission=r->executing;
    r->request=REMOTE_NONE;
    if (pairing_until && (int32_t)(a->now-pairing_until)>=0) {
        pairing_until=0;
        r->code[0]=0;
        if (r->state!=REMOTE_ONLINE) { r->enabled=false; r->state=REMOTE_CODE_EXPIRED; }
        a->dirty=true;
    }
    if (request==REMOTE_SAVE_ADDRESS && !r->enabled) {
        uint32_t ipv4;
        unsigned port;
        r->invalid_address=!remote_address_parse(r->draft,&ipv4,&port);
        if (!r->invalid_address) {
            if (strcmp(r->draft,r->address)) {
                strcpy(r->address,r->draft);
                pairing_until=0;
                r->code[0]=0;
                r->state=REMOTE_OFF;
            }
            a->page=REMOTE_DEBUG;
        }
    } else if (request==REMOTE_GENERATE && !r->enabled && n->link==WIFI_CONNECTED && r->address[0]) {
        strcpy(r->code,"123456");
        pairing_until=a->now+REMOTE_CODE_MS;
        r->state=REMOTE_OFF;
    } else if (request==REMOTE_CHANGE_STATE && (r->enabled || pairing_until)) {
        r->enabled=!r->enabled;
        r->state=REMOTE_OFF;
    }
    if (r->enabled) {
        if (!pairing_until && r->state!=REMOTE_ONLINE) {
            r->enabled=false;
            r->state=REMOTE_CODE_EXPIRED;
        } else if (ota_installing(n->update) ||
                   backup_locked(n->backup) || a->idle==SCREEN_STANDBY) r->state=REMOTE_PAUSED;
        else if (n->link!=WIFI_CONNECTED) r->state=REMOTE_WAIT_WIFI;
        else if (r->state==REMOTE_CONNECTING) {
            if ((int32_t)(a->now-session_due)>=0) r->state=REMOTE_ONLINE;
        } else if (r->state!=REMOTE_ONLINE) {
            r->state=REMOTE_CONNECTING;
            session_due=a->now+CONNECT_MS;
        }
    }
    r->session=r->state==REMOTE_ONLINE;
    if (!r->session || request==REMOTE_REVOKE_EXECUTE) execute_until=0;
    else if (request==REMOTE_GRANT_EXECUTE) execute_until=a->now+REMOTE_EXECUTE_MS;
    r->executing=execute_until && remote_command_authorized(r->session,1,a->now,execute_until);
    if (request!=REMOTE_NONE || previous!=r->state || previous_permission!=r->executing) redraw(a);
}

void mock_network_tick(app_t *a)
{
    wifi_tick(a);
    backup_tick(a);
    remote_tick(a);
    network_ui_t *n=&a->network;
    unsigned elapsed=a->now-ota_since;
    switch (n->update) {
        case OTA_CHECKING:
            if (elapsed<CHECK_MS) break;
            if (n->link!=WIFI_CONNECTED) ota_fail(a,OTA_NO_WIFI);
            else if (scenario==MOCK_DENIED) ota_fail(a,OTA_SERVICE_DENIED);
            else if (rejected) ota_fail(a,OTA_REJECTED_BUILD);
            else if (scenario==MOCK_CURRENT || strcmp(a->version,candidate)==0) ota_phase(a,OTA_CURRENT);
            else {
                n->candidate=candidate;
                n->notes=notes;
                ota_phase(a,OTA_AVAILABLE);
            }
            break;
        case OTA_PREPARING:
            if (n->link!=WIFI_CONNECTED) ota_fail(a,OTA_NO_WIFI);
            else if (!a->busy && !a->storage_cmd && !a->recording && elapsed>=PREPARE_MS)
                ota_phase(a,OTA_DOWNLOADING);
            break;
        case OTA_DOWNLOADING: {
            if (scenario==MOCK_INTERRUPTED && elapsed>=DOWNLOAD_MS/2) {
                n->link=WIFI_DISCONNECTED;
                n->wifi_error=WIFI_UNREACHABLE;
                ota_fail(a,OTA_TRANSFER_LOST);
            } else if (elapsed>=DOWNLOAD_MS) ota_phase(a,OTA_VERIFYING);
            else {
                unsigned progress=elapsed*100/DOWNLOAD_MS;
                if (progress!=n->progress) { n->progress=progress; a->dirty=true; }
            }
            break;
        }
        case OTA_VERIFYING:
            if (elapsed>=VERIFY_MS) {
                if (scenario==MOCK_VERIFY) ota_fail(a,OTA_BAD_IMAGE);
                else {
                    n->progress=0;
                    ota_phase(a,OTA_WRITING);
                }
            }
            break;
        case OTA_WRITING:
            if (elapsed>=WRITE_MS) ota_phase(a,OTA_RESTARTING);
            else {
                unsigned progress=elapsed*100/WRITE_MS;
                if (progress!=n->progress) { n->progress=progress; a->dirty=true; }
            }
            break;
        case OTA_RESTARTING:
            if (elapsed>=RESTART_MS) ota_phase(a,OTA_SELF_TEST);
            break;
        case OTA_SELF_TEST:
            if (elapsed<SELF_TEST_MS) break;
            if (scenario==MOCK_ROLLBACK) {
                rejected=true;
                ota_phase(a,OTA_ROLLED_BACK);
            } else {
                a->version=candidate;
                ota_phase(a,OTA_SUCCESS);
            }
            break;
        default: break;
    }
}
