#include "battery.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

enum { IO2_SETTLE_US = 300, IO2_SAMPLES = 8 };
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t bat_cal, io2_cal;

static esp_err_t init_channel(adc_channel_t input, adc_atten_t atten, adc_cali_handle_t *cal)
{
    const adc_oneshot_chan_cfg_t channel = {
        .atten = atten, .bitwidth = ADC_BITWIDTH_12,
    };
    const adc_cali_curve_fitting_config_t curve = {
        .unit_id = ADC_UNIT_1, .chan = input,
        .atten = atten, .bitwidth = ADC_BITWIDTH_12,
    };
    esp_err_t err = adc_oneshot_config_channel(adc, input, &channel);
    return err == ESP_OK ? adc_cali_create_scheme_curve_fitting(&curve, cal) : err;
}

void battery_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit = {.unit_id = ADC_UNIT_1};
    esp_err_t err = adc_oneshot_new_unit(&unit, &adc);
    if (err != ESP_OK) {
        ESP_LOGW("battery", "ADC1 unavailable: %s", esp_err_to_name(err));
        return;
    }
    // ES3C28P / ES3N28P V1.0: BAT_ADC is GPIO9. CHRG can be wired to GPIO2.
    err = init_channel(ADC_CHANNEL_8, ADC_ATTEN_DB_12, &bat_cal);
    if (err != ESP_OK) ESP_LOGW("battery", "BAT_ADC unavailable: %s", esp_err_to_name(err));
    err = init_channel(ADC_CHANNEL_1, ADC_ATTEN_DB_6, &io2_cal);
    if (err != ESP_OK) ESP_LOGW("battery", "IO2 ADC unavailable: %s", esp_err_to_name(err));
    if (!bat_cal && !io2_cal) {
        adc_oneshot_del_unit(adc);
        adc = NULL;
    }
}

static bool read_batch(int samples[BAT_BATCH])
{
    int raw;
    // Discard the first conversion after idle on the high-impedance divider.
    if (!bat_cal || adc_oneshot_read(adc, ADC_CHANNEL_8, &raw) != ESP_OK) return false;
    for (int i = 0; i < BAT_BATCH; ++i) {
        if (adc_oneshot_read(adc, ADC_CHANNEL_8, &raw) != ESP_OK ||
            adc_cali_raw_to_voltage(bat_cal, raw, &samples[i]) != ESP_OK) return false;
    }
    return true;
}

static bool read_io2(int *mv)
{
    if (!io2_cal || gpio_pullup_en(GPIO_NUM_2) != ESP_OK) return false;
    esp_rom_delay_us(IO2_SETTLE_US);
    esp_err_t err = ESP_OK;
    int sum = 0;
    // Discard the first conversion after switching from BAT_ADC.
    for (int i = 0; i <= IO2_SAMPLES; ++i) {
        int raw;
        err = adc_oneshot_read(adc, ADC_CHANNEL_1, &raw);
        if (err != ESP_OK) break;
        if (i) sum += raw;
    }
    gpio_pullup_dis(GPIO_NUM_2);
    if (err != ESP_OK || adc_cali_raw_to_voltage(io2_cal, (sum + IO2_SAMPLES/2)/IO2_SAMPLES, mv) != ESP_OK)
        return false;
    if (*mv < 0) *mv = 0;
    return true;
}

battery_t battery_poll(uint32_t now_ms,battery_diag_t *diag)
{
    static battery_t state;
    static charge_filter_t charge;
    static uint32_t last, last_io2;
    static bool sampled, io2_sampled;
    static int io2_mv = -1;
    bool usb = usb_serial_jtag_is_connected();
    bool voltage_due = !sampled || usb != state.usb_host || now_ms - last >= 1000;
    if (voltage_due || diag) {
        int samples[BAT_BATCH];
        bool valid = read_batch(samples);
        if (voltage_due) {
            int previous = usb != state.usb_host ? 0 : state.mv;
            state.mv = valid ? battery_filter_mv(previous,samples,BAT_BATCH) : 0;
            last = now_ms;
            sampled = true;
        }
        if (diag) battery_diag_push(diag,now_ms,usb,valid ? samples : NULL);
    }
    if (!io2_sampled || now_ms - last_io2 >= BAT_PERIOD) {
        int mv;
        io2_mv = read_io2(&mv) ? mv : -1;
        charge_filter_push(&charge,io2_mv);
        last_io2 = now_ms;
        io2_sampled = true;
    }
    if (diag) {
        diag->io2_mv = io2_mv;
        diag->io2_valid = io2_mv >= 0;
    }
    state.usb_host = usb;
    state.charge = charge.state;
    return state;
}
