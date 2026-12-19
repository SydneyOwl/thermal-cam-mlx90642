#include "screen.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

// A full-width strip fits one SPI DMA descriptor. Keep two buffers so
// the next strip can be prepared while the preceding transfer is in flight.
enum { CS = 10, MOSI = 11, SCK = 12, MISO = 13, BL = 45, DC = 46, LINES = 6 };
static spi_device_handle_t lcd;
static DMA_ATTR uint16_t strip[2][WIDTH * LINES];
_Static_assert(sizeof strip[0]<=4092,"LCD strip exceeds a single DMA descriptor");
static uint16_t *presented;
static bool presented_valid;

static void transfer(bool data, const void *p, size_t count)
{
    gpio_set_level(DC, data);
    spi_transaction_t t = { .length = count * 8, .tx_buffer = p };
    if (count <= 4) {
        t.flags = SPI_TRANS_USE_TXDATA;
        memcpy(t.tx_data, p, count);
    }
    ESP_ERROR_CHECK(spi_device_polling_transmit(lcd, &t));
}

static void cmd(uint8_t op, const uint8_t *data, size_t len)
{
    transfer(false, &op, 1);
    if (len) transfer(true, data, len);
}

void screen_rotate(bool upside_down)
{
    uint8_t madctl = upside_down ? 0xe8 : 0x28;
    cmd(0x36, &madctl, 1);
    presented_valid = false;
}

uint16_t *screen_init(void)
{
    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << BL) | (1ULL << DC), .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&pins));
    gpio_set_level(BL, 0);
    const spi_bus_config_t bus = {
        .mosi_io_num = MOSI, .miso_io_num = MISO, .sclk_io_num = SCK,
        .quadhd_io_num = -1, .quadwp_io_num = -1, .max_transfer_sz = sizeof(strip[0]),
    };
    const spi_device_interface_config_t dev = {
        .mode = 0, .clock_speed_hz = 40000000, .spics_io_num = CS, .queue_size = 2,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &lcd));

    // LCDWiki ES3C28P / ES3N28P V1.0 IDF demo, ILI9341V IPS, inversion on.
    static const struct { uint8_t op, len, data[15]; } init[] = {
        {0xcf,3,{0x00,0xc1,0x30}}, {0xed,4,{0x64,0x03,0x12,0x81}},
        {0xe8,3,{0x85,0x00,0x78}}, {0xcb,5,{0x39,0x2c,0x00,0x34,0x02}},
        {0xf7,1,{0x20}}, {0xea,2,{0,0}}, {0xc0,1,{0x13}}, {0xc1,1,{0x13}},
        {0xc5,2,{0x22,0x35}}, {0xc7,1,{0xbd}}, {0x21,0,{0}},
        {0xb6,2,{0x0a,0x82}}, {0x3a,1,{0x55}}, {0xf6,2,{0x01,0x30}},
        {0xb1,2,{0x00,0x1b}}, {0xf2,1,{0}}, {0x26,1,{1}},
        {0xe0,15,{0x0f,0x35,0x31,0x0b,0x0f,0x06,0x49,0xa7,0x33,0x07,0x0f,0x03,0x0c,0x0a,0}},
        {0xe1,15,{0,0x0a,0x0f,0x04,0x11,0x08,0x36,0x58,0x4d,0x07,0x10,0x0c,0x32,0x34,0x0f}},
    };
    cmd(0x01, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(150));
    for (unsigned i = 0; i < sizeof(init)/sizeof(*init); i++)
        cmd(init[i].op, init[i].data, init[i].len);
    screen_rotate(false);
    cmd(0x11, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(130));
    cmd(0x29, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(25));
    size_t size = WIDTH * HEIGHT * sizeof(uint16_t);
    uint16_t *canvas = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!canvas) canvas = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(canvas ? ESP_OK : ESP_ERR_NO_MEM);
    presented = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const ledc_timer_config_t timer={.speed_mode=LEDC_LOW_SPEED_MODE,.timer_num=LEDC_TIMER_0,
        .duty_resolution=LEDC_TIMER_10_BIT,.freq_hz=5000,.clk_cfg=LEDC_AUTO_CLK};
    const ledc_channel_config_t bl={.gpio_num=BL,.speed_mode=LEDC_LOW_SPEED_MODE,
        .channel=LEDC_CHANNEL_0,.timer_sel=LEDC_TIMER_0,.duty=0};
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ESP_ERROR_CHECK(ledc_channel_config(&bl));
    return canvas;
}

static void present_rect(const uint16_t *canvas, screen_rect_t area)
{
    int right = area.x1 - 1, bottom = area.y1 - 1;
    const uint8_t xs[] = {area.x0 >> 8, area.x0 & 255, right >> 8, right & 255};
    const uint8_t ys[] = {area.y0 >> 8, area.y0 & 255, bottom >> 8, bottom & 255};
    cmd(0x2a, xs, 4);
    cmd(0x2b, ys, 4);
    cmd(0x2c, NULL, 0);
    gpio_set_level(DC, 1);
    spi_transaction_t tx[2];
    spi_transaction_t *done;
    int width = area.x1 - area.x0;
    int sent = 0;
    for (int y = area.y0; y < area.y1; y += LINES, ++sent) {
        int slot = sent & 1;
        if (sent >= 2) ESP_ERROR_CHECK(spi_device_get_trans_result(lcd, &done, portMAX_DELAY));
        int rows = area.y1 - y;
        if (rows > LINES) rows = LINES;
        for (int row = 0; row < rows; ++row) {
            const uint16_t *source = canvas + (y + row) * WIDTH + area.x0;
            uint16_t *dest = strip[slot] + row * width;
            for (int x = 0; x < width; ++x) dest[x] = __builtin_bswap16(source[x]);
        }
        // The SPI driver fills rxlength. Start each strip with a fresh descriptor.
        tx[slot] = (spi_transaction_t){
            .length = width * rows * sizeof(uint16_t) * 8,
            .tx_buffer = strip[slot],
        };
        ESP_ERROR_CHECK(spi_device_queue_trans(lcd, &tx[slot], portMAX_DELAY));
    }
    for (int i = 0; i < sent && i < 2; ++i)
        ESP_ERROR_CHECK(spi_device_get_trans_result(lcd, &done, portMAX_DELAY));
}

void screen_present(const uint16_t *canvas)
{
    presented_valid = false;
    ESP_ERROR_CHECK(spi_device_acquire_bus(lcd, portMAX_DELAY));
    present_rect(canvas, (screen_rect_t){0, 0, WIDTH, HEIGHT});
    spi_device_release_bus(lcd);
}

bool screen_present_thermal(const uint16_t *canvas)
{
    if (!presented_valid) {
        screen_present(canvas);
        if (presented) {
            memcpy(presented, canvas, WIDTH * HEIGHT * sizeof *canvas);
            presented_valid = true;
        }
        return true;
    }
    screen_rect_t changes[SCREEN_THERMAL_REGIONS];
    size_t count = screen_thermal_changes(presented, canvas, changes);
    if (!count) return false;

    ESP_ERROR_CHECK(spi_device_acquire_bus(lcd, portMAX_DELAY));
    for (size_t i = 0; i < count; ++i) present_rect(canvas, changes[i]);
    spi_device_release_bus(lcd);
    for (size_t i = 0; i < count; ++i) {
        screen_rect_t area = changes[i];
        for (int y = area.y0; y < area.y1; ++y) {
            int offset = y * WIDTH + area.x0;
            memcpy(presented + offset, canvas + offset, (area.x1 - area.x0) * sizeof *canvas);
        }
    }
    return true;
}

void screen_brightness(int percent)
{
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,1023*percent/100));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0));
}

void screen_sleep(bool asleep)
{
    if (asleep) {
        cmd(0x28,NULL,0);
        cmd(0x10,NULL,0);
        vTaskDelay(pdMS_TO_TICKS(20));
    } else {
        cmd(0x11,NULL,0);
        vTaskDelay(pdMS_TO_TICKS(130));
        cmd(0x29,NULL,0);
    }
}
