#pragma once
#include "log_format.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_err.h"

enum {
    PIN_DIAG_SDA = 14, PIN_DIAG_SCL = 21, PIN_GNSS_TX = 17, PIN_GNSS_RX = 18, PIN_GNSS_PPS = 7, PIN_WHEEL_FRONT = 1, PIN_WHEEL_REAR = 2, PIN_POWER_FAIL = 8, PIN_SD_CD = 35, PIN_SD_CLK = 38, PIN_SD_CMD = 39,
    PIN_SD_D0 = 40, PIN_SD_D1 = 41, PIN_SD_D2 = 42, PIN_SD_D3 = 47,
    PIN_SPI_CLK = 12, PIN_SPI_MOSI = 11, PIN_SPI_MISO = 13,
    PIN_SENSOR_FAULT = 48, PIN_IMU_INT = 6, PIN_ADC_CS = 9, PIN_IMU_CS = 10, PIN_TIRE_CS = 15, PIN_TIRE_INT = 16, PIN_CAN_TX = 4, PIN_CAN_RX = 5
};
esp_err_t pod_wheel_tasks_start(void);
esp_err_t pod_sources_start(QueueHandle_t queue);
uint32_t pod_take_drop_count(void);

esp_err_t pod_tire_start(void);
esp_err_t pod_gnss_start(void);
void pod_queue_event(const pod_event_t *event);
void pod_queue_isr_event(const pod_event_t *event);
void pod_recording_enable(bool enabled);
