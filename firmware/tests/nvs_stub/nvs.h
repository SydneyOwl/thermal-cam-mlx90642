#pragma once
#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;
typedef int nvs_handle_t;
enum { ESP_OK, ESP_ERR_NVS_NOT_FOUND, MOCK_NVS_ERROR, NVS_READWRITE };
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *handle);
void nvs_close(nvs_handle_t handle);
esp_err_t nvs_get_blob(nvs_handle_t handle,const char *key,void *data,size_t *size);
esp_err_t nvs_set_blob(nvs_handle_t handle,const char *key,const void *data,size_t size);
esp_err_t nvs_get_u8(nvs_handle_t handle,const char *key,uint8_t *value);
esp_err_t nvs_set_u8(nvs_handle_t handle,const char *key,uint8_t value);
esp_err_t nvs_get_u16(nvs_handle_t handle,const char *key,uint16_t *value);
esp_err_t nvs_set_u16(nvs_handle_t handle,const char *key,uint16_t value);
esp_err_t nvs_erase_key(nvs_handle_t handle,const char *key);
esp_err_t nvs_commit(nvs_handle_t handle);
