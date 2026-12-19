#include "debug_serial.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/usb_serial_jtag_ll.h"
#include <stdio.h>

static FILE *output;
static bool serial_enabled;

static int write_usb(void *cookie, const char *text, int size)
{
    (void)cookie;
    int sent = 0;
    int64_t deadline = esp_timer_get_time() + 20000;
    while (sent < size && usb_serial_jtag_is_connected()) {
        if (usb_serial_jtag_ll_txfifo_writable()) {
            sent += usb_serial_jtag_ll_write_txfifo((const uint8_t *)text + sent, size - sent);
            usb_serial_jtag_ll_txfifo_flush();
        } else {
            if (esp_timer_get_time() >= deadline) break;
            vTaskDelay(1);
        }
    }
    // A stalled host can drop debug output without queuing bytes for later.
    return size;
}

static int serial_vprintf(const char *format, va_list args)
{
    flockfile(output);
    int count = serial_enabled ? vfprintf(output, format, args) : 0;
    funlockfile(output);
    return count;
}

bool debug_serial_init(bool enabled)
{
    output = fwopen(NULL, write_usb);
    if (!output) return false;
    setvbuf(output, NULL, _IONBF, 0);
    esp_log_set_vprintf(serial_vprintf);
    esp_log_level_set("*", ESP_LOG_INFO);
    // IDF includes the full URL on parse errors. XC paths and queries both
    // contain credentials. Service-specific failures are reported by callers.
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_NONE);
    debug_serial_set_enabled(enabled);
    return true;
}

void debug_serial_set_enabled(bool enabled)
{
    if (!output) return;
    if (!enabled) esp_log_set_level_master(ESP_LOG_NONE);
    flockfile(output);
    serial_enabled = enabled;
    funlockfile(output);
    if (enabled) esp_log_set_level_master(ESP_LOG_INFO);
}
