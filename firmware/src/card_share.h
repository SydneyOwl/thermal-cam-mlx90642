#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    SHARE_IDLE, SHARE_STARTING, SHARE_LISTEN, SHARE_PAIR, SHARE_ONLINE, SHARE_FINISHING
} share_phase_t;
typedef struct {
    share_phase_t phase;
    char address[16],peer[16],code[9];
    uint64_t sent,received;
} share_view_t;
typedef struct {
    share_view_t view;
    bool accept,stop;
    uint32_t changed;
} share_ui_t;

#ifdef ESP_PLATFORM
void card_ftp_prepare(void);
void card_ftp_poll(share_ui_t *ui,bool *dirty);
const char *card_ftp_run(void);
#endif
