#include "sensor.h"
#include "MLX90642.h"
#ifdef ESP_PLATFORM
#include "esp_log.h"
#endif

_Static_assert(PIXELS == MLX90642_TOTAL_NUMBER_OF_PIXELS, "MLX90642 frame size");

static int configure(sensor_t *s, uint8_t addr)
{
    // Verify the stored address and firmware before sending an addressed sync.
    uint16_t sa, fw[2], mode;
    if (MLX90642_I2CRead(addr, MLX90642_I2C_SA_ADDRESS, 1, &sa) ||
        MLX90642_I2CRead(addr, MLX90642_FW_VER_ADDRESS1, 2, fw) ||
        MLX90642_I2CRead(addr, MLX90642_APPLICATION_CONFIG_ADDRESS, 1, &mode))
        return SENSOR_IO;
    sa &= MLX90642_I2C_SA_MASK;
    if ((sa ? sa : 0x33) != addr || !(fw[0] >> 8) || (fw[0] >> 8) == 255)
        return SENSOR_CONFIG;
    int rate = MLX90642_GetRefreshRate(addr);
    if (rate < 0) return SENSOR_IO;
    if (rate > MLX90642_REF_RATE_16HZ) return SENSOR_CONFIG;
    s->writable = ((fw[0] >> 8) << 16 | (fw[1] & 255) << 8 | (fw[1] >> 8)) >= 0x011005;
    s->address = addr;
    s->hz = 1 << (rate - 1);
    s->step = (mode & MLX90642_MEAS_MODE_MASK) != 0;
#ifdef ESP_PLATFORM
    ESP_LOGI("sensor", "MLX90642 addr=0x%02X fw=%d.%d.%d mode=0x%04X rate=%uHz %s",
             addr, fw[0] >> 8, fw[1] & 255, fw[1] >> 8, mode, s->hz,
             s->step ? "step" : "continuous");
#endif
    if (mode & MLX90642_OUTPUT_FORMAT_MASK) return SENSOR_FORMAT;
    if (MLX90642_I2CRead(addr, 0xf078, MAX_BAD, s->defects)) return SENSOR_IO;
    for (int i = 0; i < MAX_BAD && s->defects[i] != UINT16_MAX; ++i) {
        if ((s->defects[i] & 0x7fff) >= PIXELS) return SENSOR_CONFIG;
    }
    int result = MLX90642_Init(addr);
    if (result < 0) {
#ifdef ESP_PLATFORM
        ESP_LOGW("sensor", "MLX90642_Init failed rc=%d", result);
#endif
        return SENSOR_INIT;
    }
    return SENSOR_WAIT;
}

int sensor_open(sensor_t *s)
{
    const uint8_t candidates[] = {SA_90642_DEFAULT, 0x33};
    int result = SENSOR_ABSENT;
    for (unsigned i = 0; i < sizeof(candidates); ++i) {
        if (!bus_select(candidates[i])) continue;
        result = configure(s, candidates[i]);
        if (result == SENSOR_WAIT) return result;
        bus_release();
    }
    return result;
}

// MLX90642 Rev 003, table 24 and figure 30. BUSY covers the entire DSP
// calculation. Only bit 9 indicates an update of the image RAM.
enum { FRAME_UPDATE = 1u << 9 };

int sensor_read(sensor_t *s, uint16_t *raw)
{
    if (MLX90642_I2CRead(s->address, MLX90642_FLAGS_ADDRESS, 1, &s->before))
        return SENSOR_IO;
    if (!(s->before & MLX90642_FLAGS_READY_MASK) || (s->before & FRAME_UPDATE))
        return SENSOR_WAIT;
    // At 16 Hz the DSP is idle for only ~2 ms. A ready frame can still
    // be read while it computes the next one. Check for rollover below.
    if ((s->step || s->hz != 16) && (s->before & MLX90642_FLAGS_BUSY_MASK))
        return SENSOR_WAIT;
    if (MLX90642_GetImage(s->address, raw) < 0) return SENSOR_IO;
    s->after = 0;
    if (s->step) {
        if (MLX90642_StartSync(s->address) < 0) return SENSOR_IO;
    } else {
        // The first pixel at 0x342C clears READY. A new READY means an
        // update finished during readout, even if bit 9 is already clear.
        if (MLX90642_I2CRead(s->address, MLX90642_FLAGS_ADDRESS, 1, &s->after))
            return SENSOR_IO;
        if (s->after & (MLX90642_FLAGS_READY_MASK | FRAME_UPDATE))
            return SENSOR_OVERLAP;
    }
    return SENSOR_FRAME;
}

int sensor_recovery(const sensor_t *s, int fault, int original)
{
    if (!s->writable || (fault!=SENSOR_WAIT && fault!=SENSOR_OVERLAP && fault!=SENSOR_INVALID))
        return 0;
    if (original!=s->hz && (original==2 || original==4 || original==8 || original==16))
        return original;
    // Retain the explicit escape from 16 Hz when no useful original is stored.
    return s->hz==16 && !s->step ? 8 : 0;
}

bool sensor_rate(sensor_t *s, unsigned hz, bool (*save_original)(uint16_t word))
{
    int rate = hz == 16 ? 5 : hz == 8 ? 4 : hz == 4 ? 3 : hz == 2 ? 2 : 0;
    uint16_t old, actual;
    if (!rate || MLX90642_I2CRead(s->address, MLX90642_REFRESH_RATE_ADDRESS, 1, &old))
        return false;
    uint16_t target = (old & ~MLX90642_REFRESH_RATE_MASK) | rate;
    if (old == target) { s->hz = hz; return true; }
    if (!s->writable || !save_original(old)) return false;
    int rc = MLX90642_SetRefreshRate(s->address, rate);
    // The internal MCU may defer the write until the measuring cycle ends.
    // Only poll for completion. Never repeat a write on a timeout.
    for (int i = 0; i < 22; ++i) {
        MLX90642_Wait_ms(25);
        if (MLX90642_I2CRead(s->address, MLX90642_REFRESH_RATE_ADDRESS, 1, &actual)) continue;
        unsigned bits = actual & MLX90642_REFRESH_RATE_MASK;
        if (bits >= 2 && bits <= 5) s->hz = 1u << (bits - 1);
        if (actual == target) return rc == 0;
    }
    return false;
}
