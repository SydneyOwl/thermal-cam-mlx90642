#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// Owned by the network worker until it hands a verified image to the main task.
typedef struct {
    uint32_t address, size;
    uint8_t data[];
} nvs_image_t;

nvs_image_t *nvs_image_alloc(void);
void nvs_image_free(nvs_image_t *image);
bool nvs_image_valid(const nvs_image_t *image);
bool nvs_image_read(nvs_image_t *image);
// Stop NVS users first. The callback reports completed pages, not readback success.
typedef void (*nvs_write_progress_t)(void *context,unsigned percent);
bool nvs_image_write(const nvs_image_t *image,nvs_write_progress_t progress,void *context);
