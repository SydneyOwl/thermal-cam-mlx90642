set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/core_sources.txt")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/core_sources.txt" core_sources)
idf_component_register(SRCS ${core_sources}
                       "main.c" "media_device.c" "preferences.c" "touch.c" "sensor.c" "mlx_bus.c" "screen.c" "screen_regions.c" "debug_serial.c"
                       "microphone.c" "instrument.c" "battery_adc.c"
                       "card_ftp.c" "ftp_server.c" "network_device.c" "network_memory.c" "rd_ota.c" "rd_manifest.c"
                       "remote_debug.c" "rd_backup.c" "nvs_image.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES melexis esp_driver_ledc esp_driver_gpio esp_driver_i2c esp_driver_i2s esp_driver_spi esp_timer
                  esp_driver_sdmmc sdmmc fatfs esp_psram esp_app_format nvs_flash esp_adc esp_driver_usb_serial_jtag
                  esp_event esp_netif esp_wifi esp_http_client esp-tls esp_partition lwip app_update json mbedtls monocypher hal)

target_compile_definitions(${COMPONENT_LIB} PUBLIC UI_NETWORK)
if(NOT CONFIG_FATFS_LFN_HEAP OR NOT CONFIG_FATFS_API_ENCODING_UTF_8 OR CONFIG_FATFS_MAX_LFN LESS 255)
    message(FATAL_ERROR "Regenerate stale sdkconfig from sdkconfig.defaults for UTF-8 FAT paths.")
endif()
if(NOT CONFIG_MBEDTLS_KEY_EXCHANGE_ECDHE_PSK)
    message(FATAL_ERROR "Remote debug needs ECDHE-PSK. Regenerate sdkconfig from sdkconfig.defaults.")
endif()
if(NOT CONFIG_MBEDTLS_DEFAULT_MEM_ALLOC OR NOT CONFIG_SPIRAM_USE_MALLOC OR
   NOT CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN EQUAL 16384 OR
   NOT CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN EQUAL 4096 OR
   NOT CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP OR
   CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL GREATER 1024 OR
   CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL LESS 49152)
    message(FATAL_ERROR "Wi-Fi and TLS need PSRAM preference and an internal DMA reserve. Regenerate stale sdkconfig from sdkconfig.defaults.")
endif()
if(NOT CONFIG_LWIP_TCP_SACK_OUT OR NOT CONFIG_LWIP_TCP_QUEUE_OOSEQ OR
   NOT CONFIG_LWIP_TCP_WND_DEFAULT EQUAL 65535 OR NOT CONFIG_LWIP_TCP_RECVMBOX_SIZE EQUAL 48 OR
   NOT CONFIG_ESP_WIFI_RX_BA_WIN EQUAL 16 OR NOT CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM EQUAL 16 OR
   NOT CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM EQUAL 64)
    message(FATAL_ERROR "Regenerate stale sdkconfig from sdkconfig.defaults for the OTA TCP and Wi-Fi settings.")
endif()
if(NOT CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE OR NOT CONFIG_MBEDTLS_HAVE_TIME_DATE OR NOT CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
    message(FATAL_ERROR "OTA requires bootloader rollback, TLS certificate dates and the certificate bundle. Regenerate sdkconfig from sdkconfig.defaults or enable these three options.")
endif()
if(NOT CONFIG_ESP_CONSOLE_NONE OR NOT CONFIG_ESP_CONSOLE_SECONDARY_NONE OR
   NOT CONFIG_USJ_ENABLE_USB_SERIAL_JTAG OR NOT CONFIG_BOOTLOADER_LOG_LEVEL_NONE OR
   NOT CONFIG_ESP_SYSTEM_PANIC_SILENT_REBOOT OR NOT CONFIG_LOG_DEFAULT_LEVEL_NONE OR
   NOT CONFIG_LOG_MASTER_LEVEL OR NOT CONFIG_LOG_DYNAMIC_LEVEL_CONTROL OR CONFIG_LOG_MAXIMUM_LEVEL LESS 3)
    message(FATAL_ERROR "Debug mode needs a silent bootloader and console with runtime app logging. Regenerate sdkconfig from sdkconfig.defaults.")
endif()

idf_build_get_property(ota_python PYTHON)
idf_build_get_property(ota_build BUILD_DIR)
target_include_directories(${COMPONENT_LIB} PRIVATE "${ota_build}/ota_config")
if("$ENV{MLX_OTA_PIO_PREPARED}" STREQUAL "${ota_build}")
    return()
endif()
# Run for each native IDF build so a previous private header cannot be reused.
set(ota_config "${CMAKE_CURRENT_LIST_DIR}/../../tools/firmware-build/ota_config.py")
add_custom_target(mlx_rd_config
    COMMAND "${ota_python}" -B "${ota_config}"
        --header "${ota_build}/ota_config/rd_config.h" --mode "${ota_build}/rd_build_mode.txt"
    BYPRODUCTS "${ota_build}/ota_config/rd_config.h" "${ota_build}/rd_build_mode.txt"
    VERBATIM)
add_dependencies(${COMPONENT_LIB} mlx_rd_config)
