#include "touch.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdatomic.h>

extern i2c_master_bus_handle_t board_bus(void);
enum { TOUCH_INT=GPIO_NUM_17, TOUCH_RST=GPIO_NUM_18 };
static const gpio_config_t interrupt_pin={.pin_bit_mask=1ULL<<TOUCH_INT,.mode=GPIO_MODE_INPUT,
    .pull_up_en=GPIO_PULLUP_ENABLE,.intr_type=GPIO_INTR_NEGEDGE};
static QueueHandle_t events;
static i2c_master_dev_handle_t dev;
static atomic_bool pending;
static bool connected, down, block;
static int x, y;
static uint32_t due;
static unsigned errors;

static void irq(void *arg) { atomic_store(&pending, true); }

void touch_init(void)
{
    events = xQueueCreate(16, sizeof(touch_t));
    ESP_ERROR_CHECK(events ? ESP_OK : ESP_ERR_NO_MEM);
    block=esp_sleep_get_wakeup_cause()==ESP_SLEEP_WAKEUP_EXT1;
    gpio_reset_pin(TOUCH_RST);
    gpio_set_level(TOUCH_RST,0);
    gpio_set_direction(TOUCH_RST,GPIO_MODE_OUTPUT);
    gpio_hold_dis(TOUCH_RST);
    vTaskDelay(pdMS_TO_TICKS(12));
    gpio_set_level(TOUCH_RST,1);
    ESP_ERROR_CHECK(rtc_gpio_deinit(TOUCH_INT));
    ESP_ERROR_CHECK(gpio_config(&interrupt_pin));
    esp_err_t e = gpio_install_isr_service(0);
    if (e == ESP_OK || e == ESP_ERR_INVALID_STATE)
        ESP_ERROR_CHECK(gpio_isr_handler_add(TOUCH_INT, irq, NULL));
    vTaskDelay(pdMS_TO_TICKS(180));
}

bool touch_wake_idle(void)
{
    return gpio_get_level(TOUCH_INT)!=0;
}

bool touch_wake_prepare(void)
{
    if (esp_sleep_enable_ext1_wakeup_io(1ULL<<TOUCH_INT,ESP_EXT1_WAKEUP_ANY_LOW)!=ESP_OK)
        return false;
    // Keep the touch controller out of reset while the CPU is asleep.
    if (gpio_hold_en(TOUCH_RST)==ESP_OK) return true;
    esp_sleep_disable_ext1_wakeup_io(1ULL<<TOUCH_INT);
    return false;
}

void touch_wake_cancel(void)
{
    esp_sleep_disable_ext1_wakeup_io(1ULL<<TOUCH_INT);
    rtc_gpio_hold_dis(TOUCH_INT);
    rtc_gpio_deinit(TOUCH_INT);
    gpio_config(&interrupt_pin);
    gpio_hold_dis(TOUCH_RST);
}

static void send(touch_kind_t kind, uint32_t ms)
{
    touch_t event = {kind, x, y, ms};
    if (xQueueSend(events, &event, 0) != pdPASS) {
        xQueueReset(events);
        event.kind = CANCEL;
        xQueueSend(events, &event, 0);
        block = true;
    }
}

bool touch_next(touch_t *event) { return xQueueReceive(events, event, 0) == pdPASS; }

// Called exclusively between sensor transactions. IRQ speeds up a press,
// periodic sampling also detects releases and disconnected controllers.
void touch_poll(uint32_t now)
{
    bool interrupt = atomic_exchange(&pending, false);
    if ((int32_t)(now-due) < 0 && (!connected || !interrupt)) return;
    if (!dev) {
        i2c_device_config_t cfg = {.device_address=0x38, .scl_speed_hz=400000,
                                  .dev_addr_length=I2C_ADDR_BIT_LEN_7};
        if (i2c_master_probe(board_bus(), 0x38, 15) != ESP_OK ||
            i2c_master_bus_add_device(board_bus(), &cfg, &dev) != ESP_OK) {
            due = now + 2000;
            return;
        }
    }
    uint8_t reg=2, b[5];
    if (i2c_master_transmit_receive(dev, &reg, 1, b, sizeof b, 15) != ESP_OK) {
        if (down) send(CANCEL, now);
        down = false;
        block = true;
        due = now + 25;
        if (++errors >= 3) {
            if (connected) send(LOST, now);
            connected = false;
            i2c_master_bus_rm_device(dev);
            dev = NULL;
            due = now + 1500;
        }
        return;
    }
    if (!connected) send(CONNECTED, now);
    errors = 0;
    connected = true;
    int count = b[0]&15;
    due = now + (count ? 12 : 35);
    if (!count) {
        if (down && !block) send(UP, now);
        down = block = false;
        return;
    }
    int rx = ((b[1]&15)<<8) | b[2], ry = ((b[3]&15)<<8) | b[4];
    if (count != 1 || rx >= 240 || ry >= 320) {
        if (down) send(CANCEL, now);
        block = true;
        return;
    }
    if (block) return;
    if (!down || x != ry || y != 239-rx) {
        x = ry;
        y = 239-rx;
        send(DOWN, now);
    }
    down = true;
}
