#include "language.h"
#include "microphone.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "MLX90642.h"
#include <stdatomic.h>
#include <string.h>

extern i2c_master_bus_handle_t board_bus(void);
static const char *TAG="audio";
static i2s_chan_handle_t rx;
static i2c_master_dev_handle_t codec;
static bool identified, enabled;
static fft_t *fft;
static uint32_t last_block;
static unsigned flat_blocks, frames, preroll;
static instrument_t instrument;
static RTC_NOINIT_ATTR uint32_t sleep_cookie;
enum { COOKIE=0x42831100, ES8311=0x18 };

// The UI owns history. The acquisition task owns PCM, FFT and both I2C devices.
// The low two bits select the mode, the generation rejects late spectra.
static atomic_uint request;
typedef struct { unsigned ticket; const char *error; spectrum_t frame; } message_t;
static QueueHandle_t results;
static message_t output;

static bool reg_is(uint8_t reg, uint8_t value)
{
    uint8_t got;
    return i2c_master_transmit_receive(codec,&reg,1,&got,1,30)==ESP_OK && got==value;
}

static bool put(uint8_t reg,uint8_t value)
{
    const uint8_t bytes[]={reg,value};
    return i2c_master_transmit(codec,bytes,2,30)==ESP_OK;
}

void mic_stop(void)
{
    if (identified) {
        // Mute ADC output and power down the analog path before stopping MCLK.
        bool muted=put(0x0a,0x4c);
        bool off=put(0x0e,0x6a);
        bool bias=put(0x0d,0xfc);
        bool reset=put(0x00,0x1f);
        if (!muted || !off || !bias || !reset) ESP_LOGW(TAG,"codec shutdown NACK");
        identified=false;
    }
    if (enabled) {
        i2s_channel_disable(rx);
        enabled=false;
    }
    if (rx) { i2s_del_channel(rx); rx=NULL; }
    if (codec) { i2c_master_bus_rm_device(codec); codec=NULL; }
    if (fft) {
        memset(fft->pcm,0,sizeof fft->pcm);
        heap_caps_free(fft);
        fft=NULL;
    }
    ESP_LOGI(TAG,"mic off, FFT frames=%u",frames);
}

bool mic_start(void)
{
    frames=flat_blocks=0;
    preroll=10; // discard 100 ms of clock startup and bias settling
    fft=heap_caps_malloc(sizeof *fft,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!fft) goto fail;
    fft_init(fft);
    i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7,
                             .device_address=ES8311,.scl_speed_hz=400000};
    if (i2c_master_probe(board_bus(),ES8311,30)!=ESP_OK ||
        i2c_master_bus_add_device(board_bus(),&dev,&codec)!=ESP_OK) goto fail;
    i2s_chan_config_t chan=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1,I2S_ROLE_MASTER);
    chan.dma_desc_num=10;
    chan.dma_frame_num=AUDIO_BLOCK;
    i2s_std_config_t cfg={
        .clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_HZ),
        .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
        .gpio_cfg={.mclk=GPIO_NUM_4,.bclk=GPIO_NUM_5,.ws=GPIO_NUM_7,
                   .dout=I2S_GPIO_UNUSED,.din=GPIO_NUM_6},
    };
    cfg.clk_cfg.mclk_multiple=I2S_MCLK_MULTIPLE_384;
    if (i2s_new_channel(&chan,NULL,&rx)!=ESP_OK ||
        i2s_channel_init_std_mode(rx,&cfg)!=ESP_OK || i2s_channel_enable(rx)!=ESP_OK) goto fail;
    enabled=true;
    if (!reg_is(0xfd,0x83) || !reg_is(0xfe,0x11)) goto fail;
    identified=true;
    if (!put(0,0x1f)) goto fail;
    vTaskDelay(pdMS_TO_TICKS(20));
    // ES3C28P Example 17, 6.144 MHz / 16 kHz. Only the analog ADC is used.
    static const uint8_t setup[][2]={
        {0,0x00},{0,0x80},{1,0x3f},{2,0x48},{3,0x10},{4,0x10},
        {5,0},{6,3},{7,0},{8,0xff},{9,0x4c},{0x0a,0x0c},
        {0x0d,0x01},{0x0e,0x02},{0x12,0x02},{0x1c,0x6a},
        {0x17,0xc8},{0x14,0x1a}
    };
    for (unsigned i=0;i<sizeof setup/sizeof *setup;++i)
        if (!put(setup[i][0],setup[i][1])) goto fail;
    if (!reg_is(0x0a,0x0c) || !reg_is(0x14,0x1a)) goto fail;
    last_block=(uint32_t)(esp_timer_get_time()/1000);
    ESP_LOGI(TAG,"mic on ES8311 ADC %d Hz FFT=%d",SAMPLE_HZ,FFT_N);
    return true;
fail:
    ESP_LOGW(TAG,"ES8311 or I2S initialization failed");
    mic_stop();
    return false;
}

void audio_init(void)
{
    // GPIO1 is the active-low speaker amplifier enable. Hold it high in deep sleep too.
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_1,1));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_1,GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_hold_en(GPIO_NUM_1));
    results=xQueueCreate(1,sizeof(message_t));
}

void audio_boot_recover(void)
{
    // A software reset can leave the separately powered array asleep.
    if (sleep_cookie==COOKIE+0x66 || sleep_cookie==COOKIE+0x33) {
        uint8_t addr=(uint8_t)sleep_cookie;
        if (bus_select(addr)) {
            if (MLX90642_WakeUp(addr)==0) MLX90642_Wait_ms(80);
            bus_release();
        }
    }
    sleep_cookie=0;
}

unsigned instrument_ui(app_t *a)
{
    static message_t m;
    static bool standby;
    sound_t *v=&a->sound;
    bool page=a->page==SPECTRUM && a->touch && !a->recording;
    if (page && !v->data && !v->error) {
        if (results) v->data=heap_caps_calloc(1,sizeof *v->data,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!v->data) v->error=TR("频谱内存不足","Low memory for FFT");
    }
    unsigned mode=app_instrument_mode(a);
    unsigned ticket=atomic_load(&request);
    bool preparing_sleep=a->idle==SCREEN_STANDBY;
    if ((ticket&3)!=mode || standby!=preparing_sleep) {
        standby=preparing_sleep;
        ticket=((ticket&~3u)+4)|mode;
        atomic_store(&request,ticket);
    }
    if (!page) {
        if (mode==PAUSED_MODE && results && xQueueReceive(results,&m,0)==pdPASS &&
            m.ticket==ticket && m.error) {
            app_activity(a);
            app_notice(a,m.error);
        }
        if (v->data) { heap_caps_free(v->data); v->data=NULL; }
        return ticket;
    }
    if (results && xQueueReceive(results,&m,0)==pdPASS && m.ticket==ticket) {
        if (m.error) {
            v->error=m.error;
            v->paused=v->choosing=false;
            a->pressed=NONE;
            a->count=0;
        } else sound_push(v,&m.frame);
        a->dirty=true;
    }
    return ticket;
}

static bool receive_audio(uint32_t now)
{
    int16_t block[AUDIO_BLOCK][2];
    for (int i=0;i<10;++i) {
        size_t n=0;
        esp_err_t e=i2s_channel_read(rx,block,sizeof block,&n,0);
        if (e==ESP_ERR_TIMEOUT && !n) break;
        if (e!=ESP_OK || n!=sizeof block) return false;
        last_block=now;
        if (preroll) { --preroll; continue; }
        bool flat=true;
        for (int k=1;k<AUDIO_BLOCK && flat;++k)
            flat=block[k][0]==block[0][0] && block[k][1]==block[0][1];
        flat_blocks=flat ? flat_blocks+1 : 0;
        if (flat_blocks>=100) return false;
        if (fft_feed(fft,block,&output.frame)) {
            xQueueOverwrite(results,&output);
            if (++frames%20==0) ESP_LOGI(TAG,"FFT frames=%u",frames);
        }
    }
    return (int32_t)(now-last_block)<500;
}

mode_result_t instrument_poll(const sensor_t *online, uint32_t now, unsigned *generation)
{
    static unsigned failed;
    unsigned ticket=atomic_load(&request);
    *generation=ticket;
    instrument_mode_t mode=(instrument_mode_t)(ticket&3);
    if (mode==THERMAL_MODE && !instrument.asleep) return MODE_OK;
    if (mode!=THERMAL_MODE && ticket==failed) return THERMAL_SUSPENDED;
    bool was_asleep=instrument.asleep;
    if (!was_asleep && online) sleep_cookie=COOKIE+online->address;
    mode_result_t rc=instrument_switch(&instrument,mode,online,now);
    if (!instrument.asleep) sleep_cookie=0;
    if (!was_asleep && instrument.asleep) ESP_LOGI(TAG,"MLX90642 sleep acknowledged");
    if (mode==THERMAL_MODE) {
        if (rc==WAKING) ESP_LOGI(TAG,"MLX90642 wake acknowledged");
        return rc;
    }
    if (rc==SETTLING) return rc;
    if (mode==PAUSED_MODE && rc==MODE_OK) return PAUSE_READY;
    output.ticket=ticket;
    output.error=NULL;
    if (rc==SLEEP_FAILED) output.error=mode==PAUSED_MODE ? TR("探头休眠失败","Sensor sleep failed") : TR("探头休眠失败 麦克风未开","Sleep failed. Mic off");
    else if (rc==MIC_FAILED) output.error=TR("麦克风启动失败","Mic start failed");
    else if (instrument.listening && !receive_audio(now)) {
        instrument_switch(&instrument,PAUSED_MODE,online,now);
        output.error=TR("麦克风没有有效数据","No valid mic data");
    }
    if (output.error) {
        failed=ticket;
        ESP_LOGW(TAG,"%s",output.error);
        if (results) xQueueOverwrite(results,&output);
    }
    return THERMAL_SUSPENDED;
}
