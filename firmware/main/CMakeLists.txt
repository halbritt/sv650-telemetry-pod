idf_component_register(SRCS "pod_main.c" "ota_boot.c" "ota_ble.c" "sources.c" "wheel_capture.c" "wheels.c" "motion.c" "chassis.c" "pod_can.c" "imu.c" "tire.c" "tire_controller.c" "rc_ble.c" "racechrono.c" "gnss.c" "ubx.c" "download.c" "download_http.c" "log_name.c" "log_format.c" "log_writer.c"
    INCLUDE_DIRS "." REQUIRES app_update mbedtls bt esp_driver_i2c esp_driver_uart esp_driver_gpio esp_driver_spi esp_driver_sdmmc
    esp_driver_twai esp_timer esp_system esp_hw_support fatfs sdmmc esp_wifi esp_netif esp_http_server nvs_flash bootloader_support esp_event)
