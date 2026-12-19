#pragma once
#include <stdbool.h>

#if defined(ESP_PLATFORM) || defined(NETWORK_MEMORY_TEST)
void network_memory_init(void);
void network_memory(const char *operation,const char *phase);
// Compare snapshots around one blocking operation. A failure in an unrelated
// task (or an interrupt on the same core) must not change its result.
unsigned network_dma_mark(void);
bool network_dma_failed(unsigned mark);
#else
static inline void network_memory(const char *op,const char *phase) { (void)op; (void)phase; }
static inline unsigned network_dma_mark(void) { return 0; }
static inline bool network_dma_failed(unsigned mark) { (void)mark; return false; }
#endif
