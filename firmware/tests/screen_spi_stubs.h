#pragma once
#include <stddef.h>
#include <stdint.h>

enum {
    ESP_OK = 0, ESP_ERR_NO_MEM = 0x101, ESP_ERR_INVALID_ARG = 0x102,
    GPIO_MODE_OUTPUT = 1, SPI2_HOST = 1, SPI_DMA_CH_AUTO = 1, SPI_TRANS_USE_TXDATA = 1,
    MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_INTERNAL = 2, MALLOC_CAP_8BIT = 4,
    LEDC_LOW_SPEED_MODE = 0, LEDC_TIMER_10_BIT = 10, LEDC_TIMER_0 = 0,
    LEDC_AUTO_CLK = 0, LEDC_CHANNEL_0 = 0,
};
#define DMA_ATTR _Alignas(4)
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(ms) (ms)
#define ESP_ERROR_CHECK(call) screen_spi_check((call), #call)

typedef struct { uint64_t pin_bit_mask; int mode; } gpio_config_t;
typedef struct { int speed_mode, duty_resolution, timer_num, freq_hz, clk_cfg; } ledc_timer_config_t;
typedef struct { int gpio_num, speed_mode, channel, timer_sel, duty; } ledc_channel_config_t;
typedef struct {
    int mosi_io_num, miso_io_num, sclk_io_num, quadhd_io_num, quadwp_io_num;
    size_t max_transfer_sz;
} spi_bus_config_t;
typedef struct { int mode, clock_speed_hz, spics_io_num, queue_size; } spi_device_interface_config_t;
typedef int spi_device_handle_t;
typedef struct {
    unsigned flags;
    size_t length, rxlength;
    union { const void *tx_buffer; uint8_t tx_data[4]; };
} spi_transaction_t;

static inline int gpio_config(const gpio_config_t *config) { (void)config; return ESP_OK; }
static inline void gpio_set_level(int pin, int level) { (void)pin; (void)level; }
static inline void vTaskDelay(uint32_t ticks) { (void)ticks; }
static inline int ledc_timer_config(const ledc_timer_config_t *config) { (void)config; return ESP_OK; }
static inline int ledc_channel_config(const ledc_channel_config_t *config) { (void)config; return ESP_OK; }
static inline int ledc_set_duty(int mode, int channel, int duty)
{
    (void)mode; (void)channel; (void)duty;
    return ESP_OK;
}
static inline int ledc_update_duty(int mode, int channel) { (void)mode; (void)channel; return ESP_OK; }

void screen_spi_check(int result, const char *call);
void *heap_caps_malloc(size_t size, unsigned caps);
int spi_bus_initialize(int host, const spi_bus_config_t *config, int dma);
int spi_bus_add_device(int host, const spi_device_interface_config_t *config, spi_device_handle_t *handle);
int spi_device_acquire_bus(spi_device_handle_t handle, uint32_t ticks);
void spi_device_release_bus(spi_device_handle_t handle);
int spi_device_polling_transmit(spi_device_handle_t handle, spi_transaction_t *tx);
int spi_device_queue_trans(spi_device_handle_t handle, spi_transaction_t *tx, uint32_t ticks);
int spi_device_get_trans_result(spi_device_handle_t handle, spi_transaction_t **done, uint32_t ticks);
