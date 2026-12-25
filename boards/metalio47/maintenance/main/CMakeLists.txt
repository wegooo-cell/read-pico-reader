get_filename_component(repo "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(maintenance "${repo}/boards/pico/maintenance/main")
idf_component_register(SRCS "${maintenance}/maintenance.c" "${maintenance}/maintenance_online.c" "${repo}/main/ota_release.c"
    INCLUDE_DIRS "${maintenance}"
    PRIV_INCLUDE_DIRS "${repo}/main" "${repo}/components/read_pico_transfer"
    REQUIRES read_pico read_pico_pmu app_update bootloader_support nvs_flash kiiko_locale
    esp_http_client esp_wifi esp_event esp_netif esp_timer esp_driver_usb_serial_jtag lwip mbedtls espressif__cjson)
