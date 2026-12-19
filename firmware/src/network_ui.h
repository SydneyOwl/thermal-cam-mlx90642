#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    NET_OPEN=180, NET_RECOVERY, WIFI_OPEN, WIFI_POWER, WIFI_FIND, WIFI_EDIT_FORGET, WIFI_ERASE,
    WIFI_CONNECT, WIFI_CASE, WIFI_MODE, WIFI_DELETE, WIFI_SPACE, WIFI_SHOW,
    OTA_OPEN, OTA_CHECK, OTA_DETAILS, OTA_ASK, OTA_INSTALL, OTA_CANCEL,
    WIFI_PREV, WIFI_NEXT, OTA_NOTES_PREV, OTA_NOTES_NEXT,
    REMOTE_OPEN, REMOTE_EDIT, REMOTE_KEYS, BACKUP_START, RESTORE_START,
    NVS_RETRY, NVS_RESET, NVS_CONFIRM,
    WIFI_AP_BASE=210, WIFI_SCAN_ROWS=3, BACKUP_CONFIRM=WIFI_AP_BASE+WIFI_SCAN_ROWS,
    WIFI_AP_MAX=24, WIFI_KEY_BASE=220, WIFI_KEYS=26, WIFI_PASS_MAX=64
};
enum {
    REMOTE_SAVE=300, REMOTE_PAIR_NEW, REMOTE_TOGGLE, REMOTE_DELETE, REMOTE_EXECUTE,
    REMOTE_DIGIT
};
enum { REMOTE_ADDRESS_SIZE=22, REMOTE_CODE_DIGITS=6, REMOTE_CODE_MS=300000 };
typedef enum {
    REMOTE_OFF, REMOTE_WAIT_WIFI, REMOTE_CONNECTING, REMOTE_ONLINE,
    REMOTE_RETRY, REMOTE_NOT_LOCAL, REMOTE_PAUSED, REMOTE_SAVE_FAILED, REMOTE_NO_MEMORY, REMOTE_CODE_EXPIRED
} remote_state_t;
typedef enum {
    REMOTE_NONE, REMOTE_SAVE_ADDRESS, REMOTE_GENERATE, REMOTE_CHANGE_STATE, REMOTE_GRANT_EXECUTE, REMOTE_REVOKE_EXECUTE
} remote_request_t;
typedef struct {
    remote_state_t state;
    remote_request_t request;
    unsigned session;
    bool enabled, invalid_address, executing;
    char address[REMOTE_ADDRESS_SIZE], draft[REMOTE_ADDRESS_SIZE];
    char code[REMOTE_CODE_DIGITS+1];
} remote_ui_t;

typedef enum { WIFI_OFF, WIFI_CONNECTING, WIFI_CONNECTED, WIFI_DISCONNECTED } wifi_state_t;
typedef enum {
    WIFI_NO_ISSUE, WIFI_SHORT_PASS, WIFI_BAD_PASS, WIFI_UNREACHABLE, WIFI_BAD_PSK,
    WIFI_SCAN_FAILED, WIFI_POWER_FAILED, WIFI_SAVE_FAILED
} wifi_issue_t;
typedef enum {
    OTA_IDLE, OTA_CHECKING, OTA_CURRENT, OTA_AVAILABLE, OTA_FAILED, OTA_PREPARING, OTA_DOWNLOADING,
    OTA_VERIFYING, OTA_WRITING, OTA_RESTARTING, OTA_SELF_TEST, OTA_SUCCESS, OTA_ROLLED_BACK, OTA_CANCELLED
} ota_state_t;
typedef enum {
    OTA_NO_ISSUE, OTA_NO_WIFI, OTA_SERVICE_DENIED, OTA_TRANSFER_LOST, OTA_BAD_IMAGE, OTA_REJECTED_BUILD,
    OTA_NO_CONFIG, OTA_CLOCK, OTA_SERVICE, OTA_LAYOUT, OTA_WRITE_FAILED, OTA_BUSY, OTA_INSTALL_INTERRUPTED,
    OTA_NO_MEMORY, OTA_TIMEOUT, OTA_CERTIFICATE
} ota_issue_t;
typedef enum {
    NET_NONE, NET_ENABLE, NET_DISABLE, NET_SCAN, NET_CONNECT, NET_FORGET, NET_CHECK,
    NET_INSTALL, NET_CANCEL, NET_DISMISS, NET_BOOT_VALID, NET_BACKUP, NET_RESTORE
} network_request_t;

typedef enum {
    BACKUP_IDLE, BACKUP_ASK, BACKUP_WAIT, BACKUP_SAVING, BACKUP_UPLOADING,
    BACKUP_REUPLOADING, BACKUP_RECEIPT, BACKUP_LISTING, BACKUP_DOWNLOADING,
    BACKUP_CHECKING, BACKUP_WRITING, BACKUP_READBACK, BACKUP_RESTARTING,
    BACKUP_SAVED, BACKUP_DUPLICATE, BACKUP_OFFLINE,
    BACKUP_BUSY, BACKUP_NO_CONFIG, BACKUP_CLOCK, BACKUP_DENIED, BACKUP_DISABLED,
    BACKUP_MISSING, BACKUP_LIMIT, BACKUP_SERVICE, BACKUP_TRANSFER, BACKUP_NO_MEMORY,
    BACKUP_TIMEOUT, BACKUP_CERTIFICATE, BACKUP_INVALID, BACKUP_LAYOUT, BACKUP_READ_ERROR,
    BACKUP_NVS_ERROR, BACKUP_RESET_ASK, BACKUP_RESETTING, BACKUP_RETRYING, BACKUP_RESET_FAILED
} backup_state_t;

static inline bool backup_locked(backup_state_t state) {
    return (state>=BACKUP_WAIT && state<=BACKUP_RESTARTING) || state>=BACKUP_NVS_ERROR;
}

typedef struct {
    const char *ssid;
    bool secure;
} wifi_ap_t;

typedef struct {
    wifi_state_t link;
    ota_state_t update;
    backup_state_t backup;
    unsigned backup_progress; // Byte percentage within the current transfer or flash write.
    bool restoring;
    network_request_t request;
    bool scanning;
    const wifi_ap_t *aps;
    unsigned ap_count, ap_page, selected, progress, notes_page;
    const char *saved_ssid, *candidate, *notes;
    wifi_issue_t wifi_error;
    ota_issue_t ota_error;
    char password[WIFI_PASS_MAX+1];
    bool symbols, alternate, reveal;
    remote_ui_t remote;
} network_ui_t;

extern const char *const wifi_keys[2][2];
const char *wifi_status(wifi_state_t link);
const char *wifi_issue(wifi_issue_t error);
const char *ota_status(ota_state_t update);
const char *ota_issue(ota_issue_t error);
const char *backup_status(const network_ui_t *n);
// Weight each phase separately. Only a verified receipt or readback reaches 100%.
static inline int backup_percent(const network_ui_t *n) {
    unsigned part=n->backup_progress;
    switch (n->backup) {
        case BACKUP_WAIT: return 0;
        case BACKUP_SAVING: case BACKUP_LISTING: return 5;
        case BACKUP_UPLOADING: case BACKUP_REUPLOADING: return 10+80*part/100;
        case BACKUP_RECEIPT: return 90;
        case BACKUP_DOWNLOADING: return 10+55*part/100;
        case BACKUP_CHECKING: return 65;
        case BACKUP_WRITING: return 70+25*part/100;
        case BACKUP_READBACK: return 95;
        case BACKUP_RESTARTING: case BACKUP_SAVED: case BACKUP_DUPLICATE: return 100;
        default: return -1;
    }
}
// The network port returns IPv4 in network byte order.
bool network_port_parse_ipv4(const char *text,uint32_t *address);
bool remote_address_parse(const char *text,uint32_t *ipv4,unsigned *port);
static inline bool ota_installing(ota_state_t update) {
    return update>=OTA_PREPARING && update<=OTA_SELF_TEST;
}
static inline bool ota_pauses_capture(ota_state_t update) {
    // After reboot the UI stays locked, but capture must be free to open the probe.
    return update>=OTA_PREPARING && update<=OTA_RESTARTING;
}
