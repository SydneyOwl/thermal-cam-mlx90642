#undef NDEBUG
#include "screen.h"
#include "screen_spi_stubs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static spi_transaction_t *pending[2];
static size_t queued_bits[HEIGHT];
static unsigned pending_count, queued_count, allocations;
static bool bus_acquired;

void screen_spi_check(int result, const char *call)
{
    if (result == ESP_OK) return;
    fprintf(stderr, "%s returned 0x%x\n", call, result);
    exit(EXIT_FAILURE);
}

void *heap_caps_malloc(size_t size, unsigned caps)
{
    static uint16_t buffers[2][WIDTH * HEIGHT];
    assert(size == sizeof buffers[0] && (caps & MALLOC_CAP_SPIRAM) && allocations < 2);
    return buffers[allocations++];
}

int spi_bus_initialize(int host, const spi_bus_config_t *config, int dma)
{
    assert(host == SPI2_HOST && config->max_transfer_sz == 3840 && dma == SPI_DMA_CH_AUTO);
    return ESP_OK;
}

int spi_bus_add_device(int host, const spi_device_interface_config_t *config, spi_device_handle_t *handle)
{
    assert(host == SPI2_HOST && config->queue_size == 2);
    *handle = 1;
    return ESP_OK;
}

int spi_device_acquire_bus(spi_device_handle_t handle, uint32_t ticks)
{
    assert(handle == 1 && ticks == portMAX_DELAY && !bus_acquired);
    bus_acquired = true;
    return ESP_OK;
}

void spi_device_release_bus(spi_device_handle_t handle)
{
    assert(handle == 1 && bus_acquired && !pending_count);
    bus_acquired = false;
}

int spi_device_polling_transmit(spi_device_handle_t handle, spi_transaction_t *tx)
{
    assert(handle == 1 && tx->length > 0 && !pending_count);
    return ESP_OK;
}

int spi_device_queue_trans(spi_device_handle_t handle, spi_transaction_t *tx, uint32_t ticks)
{
    assert(handle == 1 && bus_acquired && ticks == portMAX_DELAY && pending_count < 2);
    for (unsigned i = 0; i < pending_count; ++i) assert(pending[i] != tx);
    // ESP-IDF's full-duplex validator fills rxlength even for a write-only transfer.
    if (tx->rxlength > tx->length) return ESP_ERR_INVALID_ARG;
    if (!tx->rxlength) tx->rxlength = tx->length;
    assert(tx->tx_buffer && tx->length > 0 && queued_count < HEIGHT);
    pending[pending_count++] = tx;
    queued_bits[queued_count++] = tx->length;
    return ESP_OK;
}

int spi_device_get_trans_result(spi_device_handle_t handle, spi_transaction_t **done, uint32_t ticks)
{
    assert(handle == 1 && bus_acquired && ticks == portMAX_DELAY && pending_count > 0);
    *done = pending[0];
    pending[0] = pending[1];
    --pending_count;
    return ESP_OK;
}

void test_screen_spi(void)
{
    uint16_t *canvas = screen_init();
    assert(screen_present_thermal(canvas));
    assert(queued_count == 40);
    for (unsigned i=0;i<queued_count;++i) assert(queued_bits[i] == WIDTH*6*16);
    queued_count = 0;
    for (int y = HEATMAP_TOP + 5; y < HEATMAP_TOP + 30; ++y) canvas[y * WIDTH + 3] = 0x3724;
    assert(screen_present_thermal(canvas));
    // Two pixels wide, four full strips followed by one row reusing slot 0.
    assert(queued_count == 5 && queued_bits[4] == 32);
    for (unsigned i=0;i<4;++i) assert(queued_bits[i] == 192);
    assert(!screen_present_thermal(canvas) && queued_count == 5);
    puts("PASS: 40 single-descriptor LCD strips, partial redraw and shorter final strip");
}
