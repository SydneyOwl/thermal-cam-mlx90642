#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef enum { UP, DOWN, CANCEL, LOST, CONNECTED } touch_kind_t;
typedef struct { touch_kind_t kind; int x, y; uint32_t ms; } touch_t;
void touch_init(void);
void touch_poll(uint32_t now);
bool touch_next(touch_t *event);
bool touch_wake_idle(void);
bool touch_wake_prepare(void);
void touch_wake_cancel(void);
