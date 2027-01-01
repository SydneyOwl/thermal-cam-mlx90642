#include "language.h"
#include "ftp_server.h"
#include "media.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static share_view_t snapshot;
static atomic_bool closing,approved;
static esp_netif_ip_info_t bound;
static unsigned checked;

static unsigned now_ms(void) { return (unsigned)(esp_timer_get_time()/1000); }
static void publish(const share_view_t *view)
{
    portENTER_CRITICAL(&lock);
    snapshot=*view;
    portEXIT_CRITICAL(&lock);
}

void card_ftp_prepare(void)
{
    atomic_store(&closing,false);
    atomic_store(&approved,false);
    publish(&(share_view_t){.phase=SHARE_STARTING});
}

void card_ftp_poll(share_ui_t *ui,bool *dirty)
{
    if (ui->stop) atomic_store(&closing,true);
    if (ui->accept) { atomic_store(&approved,true); ui->accept=false; }
    portENTER_CRITICAL(&lock);
    share_view_t next=snapshot;
    portEXIT_CRITICAL(&lock);
    if (memcmp(&next,&ui->view,sizeof next)) { ui->view=next; *dirty=true; }
}

static bool address(esp_netif_ip_info_t *info)
{
    esp_netif_t *net=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    return net && esp_netif_get_ip_info(net,info)==ESP_OK && info->ip.addr && info->netmask.addr;
}

static bool running(void)
{
    if (atomic_load(&closing)) return false;
    if (now_ms()-checked>=250) {
        esp_netif_ip_info_t info;
        if (!address(&info) || info.ip.addr!=bound.ip.addr || info.netmask.addr!=bound.netmask.addr) {
            atomic_store(&closing,true);
            return false;
        }
        checked=now_ms();
    }
    return true;
}

static bool consent(const share_view_t *view)
{
    atomic_store(&approved,false);
    unsigned start=now_ms();
    publish(view);
    while (running() && now_ms()-start<60000) {
        if (atomic_exchange(&approved,false)) return true;
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    return false;
}

const char *card_ftp_run(void)
{
    if (!address(&bound)) return TR("Wi-Fi 未连接","Wi-Fi offline");
    checked=now_ms();
    ftp_host_t host={.root=MEDIA_ROOT,.ip=bound.ip.addr,.mask=bound.netmask.addr,.port=2121,
        .clock_ms=now_ms,.publish=publish,.confirm=consent,.running=running};
    inet_ntop(AF_INET,&host.ip,host.view.address,sizeof host.view.address);
    snprintf(host.view.code,sizeof host.view.code,"%08u",(unsigned)(esp_random()%100000000));
    ftp_result_t result=ftp_serve(&host);
    publish(&(share_view_t){.phase=SHARE_FINISHING});
    memset(&host,0,sizeof host);
    switch (result) {
    case FTP_TIMEOUT: return TR("FTP 超时已关闭","FTP timed out");
    case FTP_LOCKED: return TR("密码错误次数过多","Too many bad passwords");
    case FTP_DENIED: return TR("未授权 FTP 已关闭","FTP closed: no approval");
    case FTP_CLOSED: return TR("FTP 已关闭","FTP closed");
    default: return TR("FTP 服务启动失败","FTP failed to start");
    }
}
