#include "sensor.h"
#include "MLX90642.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t device;
static uint8_t selected;
static unsigned failures;
static const char *TAG = "P4";

unsigned bus_errors(void)
{
    return failures;
}

void bus_release(void)
{
    if (device) {
        ESP_ERROR_CHECK(i2c_master_bus_rm_device(device));
        device = NULL;
    }
    selected = 0;
}

i2c_master_bus_handle_t board_bus(void)
{
    if (!bus) {
        const i2c_master_bus_config_t cfg = {
            .i2c_port = I2C_NUM_0, .sda_io_num = SENSOR_SDA, .scl_io_num = SENSOR_SCL,
            .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));
    }
    return bus;
}

bool bus_select(uint8_t addr)
{
    bus_release();
    board_bus();
    // IDF's bus probe runs at 100 kHz. Only address the two documented candidates.
    esp_err_t err = i2c_master_probe(bus, addr, 40);
    if (err != ESP_OK) {
        if (err == ESP_ERR_TIMEOUT) {
            ++failures;
            ESP_LOGW(TAG, "probe timeout, check SDA/SCL and pull-ups");
            i2c_master_bus_reset(bus);
        }
        return false;
    }
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr, .scl_speed_hz = 400000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &cfg, &device));
    selected = addr;
    return true;
}

static int status(esp_err_t err)
{
    if (err == ESP_OK) return 0;
    ++failures;
    ESP_LOGW(TAG, "0x%02x %s", selected, esp_err_to_name(err));
    if (err == ESP_ERR_TIMEOUT) {
        i2c_master_bus_reset(bus);
        return -MLX90642_TIMEOUT_ERR;
    }
    return -MLX90642_NACK_ERR;
}

int MLX90642_I2CRead(uint8_t addr, uint16_t reg, uint16_t words, uint16_t *data)
{
    if (!device || selected != addr || !data || !words || words > PIXELS + 1)
        return -MLX90642_INVAL_VAL_ERR;
    const uint8_t index[] = {reg >> 8, reg & 255};
    int err = status(i2c_master_transmit_receive(device, index, sizeof(index),
                                                (uint8_t *)data, 2 * words, 100));
    if (err) return err;
    for (int i = 0; i < words; ++i) data[i] = __builtin_bswap16(data[i]);
    return 0;
}

int MLX90642_I2CCmd(uint8_t addr, uint16_t cmd)
{
    if (!device || addr != selected ||
        (cmd != MLX90642_START_SYNC_MEAS_CMD && cmd != MLX90642_SLEEP_CMD))
        return -MLX90642_INVAL_VAL_ERR;
    const uint8_t bytes[] = {MLX90642_CMD_OPCODE >> 8, MLX90642_CMD_OPCODE & 255,
                             cmd >> 8, cmd & 255};
    return status(i2c_master_transmit(device, bytes, sizeof(bytes), 40));
}

// The only permitted EEPROM word is the refresh setting.
int MLX90642_Config(uint8_t addr, uint16_t reg, uint16_t value)
{
    if (!device || selected != addr || reg != MLX90642_REFRESH_RATE_ADDRESS)
        return -MLX90642_INVAL_VAL_ERR;
    const uint8_t bytes[] = {MLX90642_CONFIG_OPCODE >> 8, MLX90642_CONFIG_OPCODE & 255,
                             reg >> 8, reg & 255, value >> 8, value & 255};
    return status(i2c_master_transmit(device, bytes, sizeof(bytes), 40));
}

int MLX90642_WakeUp(uint8_t addr)
{
    if (!device || addr != selected) return -MLX90642_INVAL_VAL_ERR;
    // MLX90642 Rev 003, figure 11. Wake is a single addressed byte.
    const uint8_t wake = 0x57;
    return status(i2c_master_transmit(device, &wake, 1, 40));
}

void MLX90642_Wait_ms(uint16_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}
