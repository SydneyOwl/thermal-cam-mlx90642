#include "remote_debug.h"
#include "mbedtls/platform_util.h"
#include "remote_command.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
// The ESP32-S3 ROM header pulled in by mbedTLS uses these two UI action names.
#define OK ESP_ROM_OK
#define CANCEL ESP_ROM_CANCEL
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/ssl_ciphersuites.h"
#undef CANCEL
#undef OK
#include "nvs.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

enum { IO_MS=500, OPEN_MS=4500 };
static const char preference_key[]="debugaddr2";
static const unsigned char tls_identity[]="mlx90642-debug-v1";
static const int ciphers[]={MBEDTLS_TLS_ECDHE_PSK_WITH_AES_128_CBC_SHA256,0};

typedef struct {
    char address[REMOTE_ADDRESS_SIZE];
    char code[REMOTE_CODE_DIGITS+1];
    int64_t code_until;
    unsigned epoch;
} connection_t;
typedef struct { remote_state_t state; unsigned epoch; } report_t;
typedef enum {
    REPLY_DONE, REPLY_READ_ONLY, REPLY_BUSY, REPLY_DUPLICATE
} reply_status_t;
typedef struct { unsigned session; uint32_t id; reply_status_t status; } reply_t;
typedef struct {
    char line[REMOTE_COMMAND_LINE];
    size_t length;
    uint32_t last_id;
    int64_t next_request;
} input_t;
typedef struct {
    unsigned session, drops;
    struct {
        unsigned hz, capture, fps, errors, skipped, written, dropped, ota;
        unsigned internal_free, internal_largest;
    } log;
} event_t;

static nvs_handle_t prefs;
static int64_t code_until;
static QueueHandle_t reports,events,commands,feedback;
static connection_t connection;
static atomic_bool worker_busy;
static atomic_uint desired_epoch,active_session,dropped_events;
static atomic_uint execute_lease,execute_session;
static unsigned lease_serial;
static uint32_t execute_ends;
static unsigned last_capture_fps10;
static uint32_t log_at;
static bool running,warnings_only;

bool network_port_parse_ipv4(const char *text,uint32_t *address)
{
    return inet_pton(AF_INET,text,address)==1;
}

static bool endpoint(const char *text,struct sockaddr_in *out)
{
    unsigned port;
    uint32_t address;
    if (!remote_address_parse(text,&address,&port)) return false;
    *out=(struct sockaddr_in){.sin_family=AF_INET,.sin_port=htons(port),.sin_addr.s_addr=address};
    return true;
}

static bool still_wanted(unsigned epoch)
{
    return atomic_load(&desired_epoch)==epoch;
}

static int64_t deadline(unsigned ms) { return esp_timer_get_time()+(int64_t)ms*1000; }
static bool before(int64_t until,unsigned epoch)
{
    return still_wanted(epoch) && esp_timer_get_time()<until;
}

static bool same_subnet(const struct sockaddr_in *target,struct sockaddr_in *local)
{
    esp_netif_ip_info_t info;
    esp_netif_t *sta=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!sta || esp_netif_get_ip_info(sta,&info)!=ESP_OK || !info.ip.addr || !info.netmask.addr) return false;
    uint32_t address=target->sin_addr.s_addr;
    uint32_t network=info.ip.addr&info.netmask.addr;
    if ((address&info.netmask.addr)!=network || address==network ||
        address==(network|~info.netmask.addr) || address==info.ip.addr) return false;
    *local=(struct sockaddr_in){.sin_family=AF_INET,.sin_addr.s_addr=info.ip.addr};
    return true;
}

static bool tcp_connect(mbedtls_net_context *socket_context,const struct sockaddr_in *local,
                        const struct sockaddr_in *target,unsigned epoch,int64_t until)
{
    int fd=socket_context->fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (fd<0 || mbedtls_net_set_nonblock(socket_context)!=0 ||
        bind(fd,(const struct sockaddr *)local,sizeof *local)!=0) return false;
    if (connect(fd,(const struct sockaddr *)target,sizeof *target)==0) return true;
    if (errno!=EINPROGRESS) return false;
    while (before(until,epoch)) {
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(fd,&writable);
        struct timeval wait={.tv_usec=50000};
        int ready=select(fd+1,NULL,&writable,NULL,&wait);
        if (ready<0) return false;
        if (ready>0) {
            int error;
            socklen_t length=sizeof error;
            return getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&length)==0 && !error;
        }
    }
    return false;
}

static int rng(void *unused,unsigned char *out,size_t length)
{
    (void)unused;
    esp_fill_random(out,length);
    return 0;
}

static bool would_block(int status)
{
    return status==MBEDTLS_ERR_SSL_WANT_READ || status==MBEDTLS_ERR_SSL_WANT_WRITE;
}

static bool handshake(mbedtls_ssl_context *tls,unsigned epoch,int64_t until)
{
    while (before(until,epoch)) {
        int rc=mbedtls_ssl_handshake(tls);
        if (!rc) return true;
        if (!would_block(rc)) return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}

static bool send_line(mbedtls_ssl_context *tls,const char *line,unsigned epoch)
{
    size_t left=strlen(line);
    int64_t until=deadline(IO_MS);
    while (left && before(until,epoch)) {
        int sent=mbedtls_ssl_write(tls,(const unsigned char *)line,left);
        if (sent>0) { line+=sent; left-=(size_t)sent; }
        else if (would_block(sent)) vTaskDelay(pdMS_TO_TICKS(10));
        else return false;
    }
    return !left;
}

static void report(unsigned epoch,remote_state_t state)
{
    report_t message={.state=state,.epoch=epoch};
    xQueueOverwrite(reports,&message);
}

static void encode(const event_t *event,char out[512])
{
    snprintf(out,512,"{\"type\":\"log\",\"hz\":%u,\"capture_fps10\":%u,\"display_fps10\":%u,"
             "\"probe_errors\":%u,\"display_skipped\":%u,\"recorded\":%u,\"record_dropped\":%u,\"ota\":%u,"
             "\"heap_internal\":%u,\"heap_largest\":%u,\"log_dropped\":%u}\n",
             event->log.hz,event->log.capture,event->log.fps,event->log.errors,event->log.skipped,
             event->log.written,event->log.dropped,event->log.ota,event->log.internal_free,
             event->log.internal_largest,event->drops);
}

static bool send_reply(mbedtls_ssl_context *tls,unsigned epoch,const reply_t *reply)
{
    static const char *const statuses[]={
        "done","read-only","busy","duplicate"
    };
    char line[128];
    snprintf(line,sizeof line,"{\"type\":\"result\",\"id\":%lu,\"status\":\"%s\"}\n",
             (unsigned long)reply->id,statuses[reply->status]);
    return send_line(tls,line,epoch);
}

static unsigned session_lease(unsigned session)
{
    return session && session==atomic_load(&active_session) && session==atomic_load(&execute_session)
        ? atomic_load(&execute_lease) : 0;
}

static bool read_commands(mbedtls_ssl_context *tls,input_t *input,unsigned epoch,unsigned session,unsigned announced)
{
    unsigned char bytes[96];
    int length=mbedtls_ssl_read(tls,bytes,sizeof bytes);
    if (length<=0) return would_block(length);
    for (int i=0;i<length;++i) {
        if (bytes[i]!='\n') {
            if (input->length==sizeof input->line) return false;
            input->line[input->length++]=(char)bytes[i];
            continue;
        }
        remote_command_t command={.session=session};
        if (!remote_command_parse(input->line,input->length,&command)) return false;
        input->length=0;
        reply_t reply={.session=session,.id=command.id};
        int64_t now=esp_timer_get_time();
        if (command.id<=input->last_id) reply.status=REPLY_DUPLICATE;
        else {
            input->last_id=command.id;
            if (command.lease!=announced || announced!=session_lease(session)) reply.status=REPLY_READ_ONLY;
            else if (now<input->next_request || xQueueSend(commands,&command,0)!=pdPASS) reply.status=REPLY_BUSY;
            else { input->next_request=now+250000; continue; }
        }
        if (!send_reply(tls,epoch,&reply)) return false;
    }
    return true;
}

static void stream(mbedtls_ssl_context *tls,unsigned epoch)
{
    static unsigned serial;
    if (!send_line(tls,"{\"type\":\"hello\",\"protocol\":1}\n",epoch)) return;
    if (++serial==0) ++serial;
    atomic_store(&dropped_events,0);
    atomic_store(&active_session,serial);
    report(epoch,REMOTE_ONLINE);
    input_t input={0};
    unsigned announced=0;
    while (still_wanted(epoch)) {
        unsigned lease=session_lease(serial);
        if (lease!=announced) {
            char line[64];
            snprintf(line,sizeof line,"{\"type\":\"permission\",\"lease\":%u}\n",lease);
            if (!send_line(tls,line,epoch)) break;
            announced=lease;
        }
        if (!read_commands(tls,&input,epoch,serial,announced)) break;
        reply_t reply;
        if (xQueueReceive(feedback,&reply,0)==pdPASS && reply.session==serial &&
            !send_reply(tls,epoch,&reply)) break;
        event_t event;
        if (xQueueReceive(events,&event,pdMS_TO_TICKS(30))!=pdPASS || event.session!=serial) continue;
        char line[512];
        event.drops=atomic_load(&dropped_events);
        encode(&event,line);
        if (!send_line(tls,line,epoch)) break;
    }
    atomic_store(&active_session,0);
}

static void connect_once(const connection_t *job)
{
    unsigned epoch=job->epoch;
    struct sockaddr_in target,local;
    if (!endpoint(job->address,&target) || !same_subnet(&target,&local)) {
        report(epoch,REMOTE_NOT_LOCAL);
        return;
    }
    report(epoch,REMOTE_CONNECTING);
    mbedtls_net_context socket_context;
    mbedtls_ssl_context tls;
    mbedtls_ssl_config config;
    mbedtls_net_init(&socket_context);
    mbedtls_ssl_init(&tls);
    mbedtls_ssl_config_init(&config);
    int64_t until=deadline(OPEN_MS);
    if (until>job->code_until) until=job->code_until;
    if (!tcp_connect(&socket_context,&local,&target,epoch,until)) goto done;
    if (mbedtls_ssl_config_defaults(&config,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT)!=0) goto done;
    mbedtls_ssl_conf_min_tls_version(&config,MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&config,MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_ciphersuites(&config,ciphers);
    mbedtls_ssl_conf_rng(&config,rng,NULL);
    // The only configured ciphersuite authenticates both peers with the paired PSK.
    mbedtls_ssl_conf_authmode(&config,MBEDTLS_SSL_VERIFY_NONE);
    if (mbedtls_ssl_conf_psk(&config,(const unsigned char *)job->code,REMOTE_CODE_DIGITS,
                             tls_identity,sizeof tls_identity-1)!=0 ||
        mbedtls_ssl_setup(&tls,&config)!=0) goto done;
    mbedtls_ssl_set_bio(&tls,&socket_context,mbedtls_net_send,mbedtls_net_recv,NULL);
    if (handshake(&tls,epoch,until) && before(until,epoch)) stream(&tls,epoch);
done:
    mbedtls_ssl_free(&tls);
    mbedtls_ssl_config_free(&config);
    mbedtls_net_free(&socket_context);
    report(epoch,REMOTE_RETRY);
}

bool remote_debug_busy(void) { return atomic_load(&worker_busy); }

// One worker per enabled session. Only the worker frees its sockets and TLS
// objects. The UI cannot reuse the connection while the worker is retiring.
static void worker(void *unused)
{
    (void)unused;
    while (before(connection.code_until,connection.epoch)) {
        connect_once(&connection);
        for (int i=0;i<30 && before(connection.code_until,connection.epoch);++i)
            vTaskDelay(pdMS_TO_TICKS(100));
    }
    mbedtls_platform_zeroize(&connection,sizeof connection);
    atomic_store(&worker_busy,false);
    vTaskDelete(NULL);
}

static bool ensure_queues(void)
{
    if (reports) return true;
    reports=xQueueCreate(1,sizeof(report_t));
    events=xQueueCreate(24,sizeof(event_t));
    commands=xQueueCreate(4,sizeof(remote_command_t));
    feedback=xQueueCreate(8,sizeof(reply_t));
    if (reports && events && commands && feedback) return true;
    if (reports) vQueueDelete(reports);
    if (events) vQueueDelete(events);
    if (commands) vQueueDelete(commands);
    if (feedback) vQueueDelete(feedback);
    reports=events=commands=feedback=NULL;
    return false;
}

static bool save_address(remote_ui_t *view)
{
    char next[REMOTE_ADDRESS_SIZE]={0};
    strcpy(next,view->draft);
    if (!prefs || nvs_set_blob(prefs,preference_key,next,sizeof next)!=ESP_OK || nvs_commit(prefs)!=ESP_OK) {
        view->state=REMOTE_SAVE_FAILED;
        return false;
    }
    memcpy(view->address,next,sizeof view->address);
    code_until=0;
    memset(view->code,0,sizeof view->code);
    view->state=REMOTE_OFF;
    return true;
}

void remote_debug_close_settings(void)
{
    if (prefs) nvs_close(prefs);
    prefs=0;
}

void remote_debug_init(app_t *app,bool load_saved)
{
    if (nvs_open("network",NVS_READWRITE,&prefs)!=ESP_OK) return;
    if (!load_saved) return;
    char *address=app->network.remote.address;
    size_t size=REMOTE_ADDRESS_SIZE;
    if (nvs_get_blob(prefs,preference_key,address,&size)!=ESP_OK || size!=REMOTE_ADDRESS_SIZE) {
        // Read the address from the old address/key blob and leave the old key unused.
        char legacy[REMOTE_ADDRESS_SIZE+16+1];
        size=sizeof legacy;
        if (nvs_get_blob(prefs,"debugnet1",legacy,&size)==ESP_OK && size==sizeof legacy)
            memcpy(address,legacy,REMOTE_ADDRESS_SIZE);
        else address[0]=0;
    }
    struct sockaddr_in target;
    if (address[REMOTE_ADDRESS_SIZE-1] || !endpoint(address,&target)) memset(address,0,REMOTE_ADDRESS_SIZE);
}

static bool device_busy(const app_t *app)
{
    return app->recording || app->starting || app->stop_pending || app->busy || app->storage_cmd ||
           app->reviewing || factory_busy(app) || ota_installing(app->network.update) ||
           app->network.request==NET_INSTALL || backup_locked(app->network.backup);
}

static void reply_to(const remote_command_t *command,reply_status_t status)
{
    reply_t reply={.session=command->session,.id=command->id,.status=status};
    xQueueSend(feedback,&reply,0);
}

static bool allowed(const remote_command_t *command,unsigned session,uint32_t now)
{
    return command->session==session && command->lease && command->lease==session_lease(session) &&
           remote_command_authorized(session,atomic_load(&execute_session),now,execute_ends);
}

static void send_sample(const app_t *app,unsigned captured_fps10);

static void dispatch(const app_t *app,unsigned session,uint32_t now)
{
    remote_command_t command;
    if (!commands || xQueueReceive(commands,&command,0)!=pdPASS || command.session!=session) return;
    reply_status_t status=REPLY_DONE;
    if (!allowed(&command,session,now)) status=REPLY_READ_ONLY;
    else if (device_busy(app)) status=REPLY_BUSY;
    else if (command.operation==COMMAND_SAMPLE) send_sample(app,last_capture_fps10);
    else if (command.operation==COMMAND_NORMAL || command.operation==COMMAND_WARNINGS)
        warnings_only=command.operation==COMMAND_WARNINGS;
    else status=REPLY_READ_ONLY;
    reply_to(&command,status);
}

void remote_debug_poll(app_t *app)
{
    network_ui_t *network=&app->network;
    remote_ui_t *view=&network->remote;
    remote_state_t previous=view->state;
    remote_request_t request=view->request;
    view->request=REMOTE_NONE;
    int64_t now_us=esp_timer_get_time();
    if (code_until && now_us>=code_until) {
        code_until=0;
        memset(view->code,0,sizeof view->code);
        if (!view->enabled) view->state=REMOTE_CODE_EXPIRED;
        if (network_page(app->page)) app->dirty=true;
    }
    if (request!=REMOTE_NONE) app->dirty=true;
    if (request==REMOTE_SAVE_ADDRESS && !view->enabled) {
        struct sockaddr_in target;
        view->invalid_address=!endpoint(view->draft,&target);
        if (!view->invalid_address && (!strcmp(view->draft,view->address) || save_address(view)))
            app->page=REMOTE_DEBUG;
    } else if (request==REMOTE_GENERATE && !view->enabled && network->link==WIFI_CONNECTED && view->address[0]) {
        const uint32_t codes=1000000;
        const uint32_t limit=UINT32_MAX-UINT32_MAX%codes;
        uint32_t draw;
        do { draw=esp_random(); } while (draw>=limit);
        snprintf(view->code,sizeof view->code,"%06u",(unsigned)(draw%codes));
        code_until=now_us+(int64_t)REMOTE_CODE_MS*1000;
        view->state=REMOTE_OFF;
    } else if (request==REMOTE_CHANGE_STATE) {
        if (view->enabled) {
            view->enabled=false;
            view->state=REMOTE_OFF;
        } else if (code_until) {
            if (ensure_queues()) view->enabled=true;
            else view->state=REMOTE_NO_MEMORY;
        }
    }
    report_t state;
    if (reports && xQueueReceive(reports,&state,0)==pdPASS && running && view->enabled &&
        state.epoch==atomic_load(&desired_epoch)) view->state=state.state;
    if (view->enabled && !code_until && (!running || !atomic_load(&active_session))) {
        view->enabled=false;
        view->state=REMOTE_CODE_EXPIRED;
    }
    bool paused=
                app->share.view.phase!=SHARE_IDLE || ota_installing(network->update) || network->request==NET_INSTALL ||
                backup_locked(network->backup) || app->idle==SCREEN_STANDBY || factory_busy(app);
    bool ready=view->enabled && !paused && network->link==WIFI_CONNECTED &&
               network->request!=NET_DISABLE && network->request!=NET_FORGET;
    if (running && !ready) {
        atomic_fetch_add(&desired_epoch,1);
        running=false;
    }
    if (ready && !running && !remote_debug_busy()) {
        connection.code_until=code_until;
        connection.epoch=atomic_fetch_add(&desired_epoch,1)+1;
        memcpy(connection.address,view->address,sizeof connection.address);
        memcpy(connection.code,view->code,sizeof connection.code);
        atomic_store(&worker_busy,true);
        if (xTaskCreate(worker,"remote_debug",8192,NULL,2,NULL)==pdPASS) {
            running=true;
            view->state=REMOTE_CONNECTING;
        } else {
            mbedtls_platform_zeroize(&connection,sizeof connection);
            atomic_store(&worker_busy,false);
            view->enabled=false;
            view->state=REMOTE_NO_MEMORY;
        }
    } else if (view->enabled && !ready) view->state=paused ? REMOTE_PAUSED : REMOTE_WAIT_WIFI;
    unsigned session=running && ready && view->state==REMOTE_ONLINE ? atomic_load(&active_session) : 0;
    uint32_t now=(uint32_t)(now_us/1000);
    bool granted=remote_command_authorized(session,atomic_load(&execute_session),now,execute_ends);
    if (request==REMOTE_GRANT_EXECUTE && session && session==view->session && !granted) {
        if (++lease_serial==0) ++lease_serial;
        execute_ends=now+REMOTE_EXECUTE_MS;
        atomic_store(&execute_session,session);
        atomic_store(&execute_lease,lease_serial);
        granted=true;
    } else if (!granted || request==REMOTE_REVOKE_EXECUTE) {
        atomic_store(&execute_lease,0);
        atomic_store(&execute_session,0);
        warnings_only=false;
        granted=false;
    }
    if ((previous!=view->state || granted!=view->executing) && network_page(app->page)) app->dirty=true;
    view->executing=granted;
    view->session=session;
    dispatch(app,session,now);
}

static void publish(event_t *event)
{
    if (xQueueSend(events,event,0)!=pdPASS) atomic_fetch_add(&dropped_events,1);
}

static void send_sample(const app_t *app,unsigned captured_fps10)
{
    unsigned session=atomic_load(&active_session);
    if (!session) return;
    event_t event={.session=session,.log={
        .hz=app->hz,.capture=captured_fps10,.fps=app->fps10>0 ? app->fps10 : 0,
        .errors=app->errors,.skipped=app->skipped,.written=app->written,.dropped=app->dropped,
        .ota=app->network.update,.internal_free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        .internal_largest=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
    }};
    publish(&event);
    log_at=app->now;
}

void remote_debug_sample(const app_t *app,unsigned captured_fps10)
{
    static unsigned prior_probe_errors,prior_record_drops;
    last_capture_fps10=captured_fps10;
    bool warning=app->errors>prior_probe_errors || app->dropped>prior_record_drops ||
                 app->network.update==OTA_FAILED;
    prior_probe_errors=app->errors;
    prior_record_drops=app->dropped;
    if (!warnings_only || warning || app->now-log_at>=6000) send_sample(app,captured_fps10);
}
