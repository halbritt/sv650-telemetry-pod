set(pod "${CMAKE_CURRENT_LIST_DIR}/../../../main")
idf_component_register(SRCS "exercise.c" "${pod}/ota_boot.c" INCLUDE_DIRS "${pod}"
    REQUIRES app_update mbedtls bt esp_timer esp_hw_support nvs_flash bootloader_support)
