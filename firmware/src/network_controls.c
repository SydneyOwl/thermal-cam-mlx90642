#include "ui.h"
#include <ctype.h>
#include <string.h>

const char *const wifi_keys[2][2]={
    {"qwertyuiopasdfghjklzxcvbnm","QWERTYUIOPASDFGHJKLZXCVBNM"},
    {"1234567890!@#$%^&*()-_=+[]","{}\\|;:'\",.<>/?`~"}
};

const char *wifi_status(wifi_state_t link)
{
    static const char *const names[]={"已关闭","连接中","已连接","未连接"};
    return names[link];
}

const char *wifi_issue(wifi_issue_t error)
{
    static const char *const messages[]={
        "","密码至少需要 8 位","密码错误 请重试","网络不可用","64 位密钥须为十六进制",
        "扫描失败 请重试","Wi-Fi 初始化失败","无法保存 Wi-Fi 设置"
    };
    return messages[error];
}

const char *ota_status(ota_state_t update)
{
    static const char *const names[]={
        "检查更新","正在检查","已是最新版本","发现新版本","更新失败","正在准备安装","正在下载",
        "正在校验","正在写入","正在重启","启动自检","更新成功","已回退到原版本","已取消下载"
    };
    return names[update];
}

const char *ota_issue(ota_issue_t error)
{
    static const char *const messages[]={
        "","未连接 Wi-Fi","更新服务拒绝访问","连接中断 下载失败","签名或镜像校验失败","此版本自检失败，已跳过",
        "未配置更新密钥","无法同步时间","更新服务暂不可用","升级分区不可用","写入失败 请重试","请等待设备空闲",
        "安装中断 可重新检查","可用内存不足","网络请求超时","证书校验失败"
    };
    return messages[error];
}

const char *network_page_name(page_t page)
{
    if (page==BACKUP_STATUS) return "备份与还原";
    static const char *const names[]={
        "联网与更新","Wi-Fi 设置","选择网络","输入 Wi-Fi 密码","忘记网络",
        "固件更新","版本说明","确认安装","远程调试","电脑地址","设备配对"
    };
    return names[page-NETWORK_SETTINGS];
}

bool remote_address_parse(const char *text,uint32_t *ipv4,unsigned *port)
{
    char ip[16];
    size_t length=strcspn(text,":");
    if (!length || length>=sizeof ip) return false;
    memcpy(ip,text,length);
    ip[length]=0;
    unsigned value=8765;
    if (text[length]==':') {
        const char *p=text+length+1;
        if (!*p || strlen(p)>5) return false;
        value=0;
        for (;*p;++p) {
            if (*p<'0' || *p>'9') return false;
            value=10*value+(unsigned)(*p-'0');
        }
        if (!value || value>65535) return false;
    }
    uint32_t address;
    if (!network_port_parse_ipv4(ip,&address)) return false;
    const unsigned char *octets=(const unsigned char *)&address;
    if (!address || octets[0]==127 || octets[0]>=224) return false;
    *ipv4=address;
    *port=value;
    return true;
}

static void begin_backup(app_t *a,bool confirmed)
{
    network_ui_t *n=&a->network;
    a->page=BACKUP_STATUS;
    n->backup_progress=0;
    if (n->request!=NET_NONE || n->scanning || n->update==OTA_CHECKING || ota_installing(n->update) ||
        a->busy || a->storage_cmd || a->recording ||
        a->share.view.phase!=SHARE_IDLE ||
        a->factory!=FACTORY_IDLE || n->remote.request!=REMOTE_NONE) {
        n->backup=BACKUP_BUSY;
    } else if (n->link!=WIFI_CONNECTED) n->backup=BACKUP_OFFLINE;
    else if (!confirmed) n->backup=BACKUP_ASK;
    else {
        n->backup=BACKUP_WAIT;
        n->request=n->restoring ? NET_RESTORE : NET_BACKUP;
    }
}

bool network_action(app_t *a,int action)
{
    network_ui_t *n=&a->network;
    if (a->page==BACKUP_STATUS) {
        if (n->backup==BACKUP_ASK && action==BACKUP_CONFIRM) {
            // The connection or another task may have changed while the prompt was open.
            begin_backup(a,true);
        } else if (n->backup==BACKUP_NVS_ERROR || n->backup==BACKUP_RESET_FAILED) {
            if (action==NVS_RESET) n->backup=BACKUP_RESET_ASK;
            if (action==NVS_RETRY) n->backup=BACKUP_RETRYING;
        } else if (n->backup==BACKUP_RESET_ASK) {
            if (action==BACK) n->backup=BACKUP_NVS_ERROR;
            if (action==NVS_CONFIRM) n->backup=BACKUP_RESETTING;
        } else if (!backup_locked(n->backup) && (action==BACK || action==WIFI_OPEN)) {
            n->backup=BACKUP_IDLE;
            a->page=action==BACK ? NETWORK_SETTINGS : WIFI_SETTINGS;
        }
        return true;
    }
    if ((action==NET_OPEN && a->page==SETTINGS) || (action==NET_RECOVERY && a->page==HOME)) {
        a->network_parent=a->page;
        a->page=NETWORK_SETTINGS;
        return true;
    }
    if (action==REMOTE_OPEN && a->page==MAINTENANCE) {
        a->page=REMOTE_DEBUG;
        return true;
    }
    if (!network_page(a->page)) return false;
    if (ota_installing(n->update)) {
        if (action==OTA_CANCEL && n->update==OTA_DOWNLOADING) n->request=NET_CANCEL;
        return true;
    }
    switch (a->page) {
        case NETWORK_SETTINGS:
            if (action==BACK) a->page=a->network_parent;
            if (action==WIFI_OPEN) a->page=WIFI_SETTINGS;
            if (action==BACKUP_START || action==RESTORE_START) {
                n->restoring=action==RESTORE_START;
                begin_backup(a,false);
            }
            if (action==OTA_OPEN) {
                a->page=OTA_UPDATE;
                if (n->update==OTA_IDLE) n->request=NET_CHECK;
            }
            break;
        case WIFI_SETTINGS:
            if (action==BACK) a->page=NETWORK_SETTINGS;
            if (action==WIFI_POWER) n->request=n->link==WIFI_OFF ? NET_ENABLE : NET_DISABLE;
            if (action==WIFI_FIND && n->link!=WIFI_OFF && n->link!=WIFI_CONNECTING) {
                a->page=WIFI_SCAN;
                n->ap_page=0;
                n->scanning=true;
                n->ap_count=0;
                n->request=NET_SCAN;
            }
            if (action==WIFI_EDIT_FORGET && n->saved_ssid) a->page=WIFI_FORGET;
            break;
        case WIFI_SCAN: {
            if (action==BACK) a->page=WIFI_SETTINGS;
            if (action==WIFI_FIND && !n->scanning) {
                n->ap_page=0;
                n->scanning=true;
                n->ap_count=0;
                n->request=NET_SCAN;
            }
            if (action==WIFI_NEXT && (n->ap_page+1)*WIFI_SCAN_ROWS<n->ap_count) ++n->ap_page;
            if (action==WIFI_PREV && n->ap_page) --n->ap_page;
            unsigned row=(unsigned)(action-WIFI_AP_BASE);
            unsigned selected=n->ap_page*WIFI_SCAN_ROWS+row;
            if (!n->scanning && row<WIFI_SCAN_ROWS && selected<n->ap_count) {
                n->selected=selected;
                n->symbols=n->alternate=n->reveal=false;
                memset(n->password,0,sizeof n->password);
                n->wifi_error=WIFI_NO_ISSUE;
                if (n->aps[n->selected].secure) a->page=WIFI_PASSWORD;
                else n->request=NET_CONNECT;
            }
            break;
        }
        case WIFI_PASSWORD: {
            if (n->link==WIFI_CONNECTING) break;
            size_t len=strlen(n->password);
            if (action==BACK) {
                memset(n->password,0,sizeof n->password);
                n->wifi_error=WIFI_NO_ISSUE;
                a->page=WIFI_SCAN;
            } else if (action==WIFI_CONNECT) {
                if (len<8) n->wifi_error=WIFI_SHORT_PASS;
                else {
                    bool valid=true;
                    if (len==WIFI_PASS_MAX)
                        for (size_t i=0;i<len;++i) valid &= isxdigit((unsigned char)n->password[i])!=0;
                    if (valid) n->request=NET_CONNECT;
                    else n->wifi_error=WIFI_BAD_PSK;
                }
            } else if (action==WIFI_SHOW) n->reveal=!n->reveal;
            else if (action==WIFI_CASE) n->alternate=!n->alternate;
            else if (action==WIFI_MODE) { n->symbols=!n->symbols; n->alternate=false; }
            else if (action==WIFI_DELETE && len) { n->password[len-1]=0; n->wifi_error=WIFI_NO_ISSUE; }
            else {
                const char *keys=wifi_keys[n->symbols][n->alternate];
                unsigned key=(unsigned)(action-WIFI_KEY_BASE);
                if (len<WIFI_PASS_MAX && (action==WIFI_SPACE || key<strlen(keys))) {
                    n->password[len]=action==WIFI_SPACE ? ' ' : keys[key];
                    n->password[len+1]=0;
                    n->wifi_error=WIFI_NO_ISSUE;
                }
            }
            break;
        }
        case WIFI_FORGET:
            if (action==BACK || action==WIFI_ERASE) a->page=WIFI_SETTINGS;
            if (action==WIFI_ERASE) n->request=NET_FORGET;
            break;
        case OTA_UPDATE:
            if (action==BACK) {
                if (n->update==OTA_SUCCESS || n->update==OTA_ROLLED_BACK) {
                    n->update=OTA_IDLE;
                    n->request=NET_DISMISS;
                }
                a->page=NETWORK_SETTINGS;
            }
            if (action==WIFI_OPEN) a->page=WIFI_SETTINGS;
            if (action==OTA_CHECK && n->update!=OTA_CHECKING) n->request=NET_CHECK;
            if (action==OTA_DETAILS && n->update==OTA_AVAILABLE) { n->notes_page=0; a->page=OTA_NOTES; }
            if (action==OTA_ASK && n->update==OTA_AVAILABLE) a->page=OTA_CONFIRM;
            break;
        case OTA_NOTES:
            if (action==BACK) a->page=OTA_UPDATE;
            if (action==OTA_ASK && n->update==OTA_AVAILABLE) a->page=OTA_CONFIRM;
            if (action==OTA_NOTES_PREV && n->notes_page) --n->notes_page;
            if (action==OTA_NOTES_NEXT) ++n->notes_page;
            break;
        case OTA_CONFIRM:
            if (action==BACK) a->page=OTA_UPDATE;
            if (action==OTA_INSTALL && n->update==OTA_AVAILABLE && !a->busy && !a->storage_cmd)
                n->request=NET_INSTALL;
            break;
        case REMOTE_DEBUG:
            if (action==BACK) a->page=MAINTENANCE;
            if (action==REMOTE_EDIT && !n->remote.enabled) {
                memcpy(n->remote.draft,n->remote.address,sizeof n->remote.draft);
                n->remote.invalid_address=false;
                a->page=REMOTE_ADDRESS;
            }
            if (action==REMOTE_KEYS && !n->remote.enabled) a->page=REMOTE_PAIR;
            if (action==REMOTE_TOGGLE && (n->remote.enabled || n->remote.code[0]))
                n->remote.request=REMOTE_CHANGE_STATE;
            if (action==REMOTE_EXECUTE && n->remote.state==REMOTE_ONLINE)
                n->remote.request=n->remote.executing ? REMOTE_REVOKE_EXECUTE : REMOTE_GRANT_EXECUTE;
            break;
        case REMOTE_ADDRESS: {
            remote_ui_t *r=&n->remote;
            size_t length=strlen(r->draft);
            const char *keys="123456789.0:";
            unsigned index=(unsigned)(action-REMOTE_DIGIT);
            if (action==BACK) a->page=REMOTE_DEBUG;
            else if (action==REMOTE_SAVE) r->request=REMOTE_SAVE_ADDRESS;
            else if (action==REMOTE_DELETE && length) r->draft[length-1]=0;
            else if (index<strlen(keys) && length+1<sizeof r->draft) {
                r->draft[length]=keys[index];
                r->draft[length+1]=0;
            }
            if (action!=REMOTE_SAVE) r->invalid_address=false;
            break;
        }
        case REMOTE_PAIR:
            if (action==BACK) a->page=REMOTE_DEBUG;
            if (action==REMOTE_PAIR_NEW && n->link==WIFI_CONNECTED && n->remote.address[0])
                n->remote.request=REMOTE_GENERATE;
            break;
        default: break;
    }
    return true;
}
