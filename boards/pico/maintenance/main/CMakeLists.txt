get_filename_component(repo "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
idf_component_register(SRCS "maintenance.c" "maintenance_online.c" "${repo}/boards/pico/src/main/ota_release.c"
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "${repo}/main" "${repo}/components/read_pico_transfer"
    REQUIRES read_pico read_pico_pmu app_update bootloader_support nvs_flash
    esp_http_server esp_http_client esp_wifi esp_event esp_netif esp_timer esp_driver_usb_serial_jtag lwip mbedtls espressif__cjson
    EMBED_TXTFILES "update.html")
target_compile_definitions(${COMPONENT_LIB} PRIVATE PICO_MAINTENANCE_OTA=1)
