#pragma once
#include <stdint.h>

uint64_t preview_card_available(void);
void preview_card_export(const char *path);
unsigned exports(void);
void preview_card_format(void);
