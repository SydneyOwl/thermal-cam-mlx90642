#include "instrument.h"
#include "MLX90642.h"

mode_result_t instrument_switch(instrument_t *s, instrument_mode_t target,
                                const sensor_t *online, uint32_t now)
{
    if (target != AUDIO_MODE && s->listening) {
        mic_stop();
        s->listening = false;
    }
    if (target == THERMAL_MODE) {
        if (!s->asleep) return MODE_OK;
        if (MLX90642_WakeUp(s->address) < 0) return WAKE_FAILED;
        MLX90642_Wait_ms(80);
        s->asleep = false;
        return WAKING; // Re-read the configuration and start a fresh frame.
    }
    if (!s->asleep) {
        if (!online || !online->hz || MLX90642_GotoSleep(online->address) < 0) return SLEEP_FAILED;
        s->address = online->address;
        s->asleep = true;
        // Allow the in-progress conversion to finish before enabling the microphone.
        s->ready_at = now + 1000 / online->hz + 10;
    }
    if (target == AUDIO_MODE && !s->listening) {
        if ((int32_t)(now-s->ready_at)<0) return SETTLING;
        if (!mic_start()) return MIC_FAILED;
        s->listening = true;
    }
    return MODE_OK;
}
