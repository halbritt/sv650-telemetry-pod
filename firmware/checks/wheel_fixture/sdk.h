#pragma once
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
typedef void *QueueHandle_t;
typedef void *i2c_master_bus_handle_t;
typedef void *i2c_master_dev_handle_t;
typedef int esp_err_t;
typedef int portMUX_TYPE;
typedef uint32_t TickType_t;
typedef struct { int i2c_port,sda_io_num,scl_io_num,clk_source,glitch_ignore_cnt; } i2c_master_bus_config_t;
typedef struct { int dev_addr_length,device_address,scl_speed_hz; } i2c_device_config_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL_ISR(p) ((void)(p))
#define portEXIT_CRITICAL_ISR(p) ((void)(p))
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define pdMS_TO_TICKS(n) (n)
#define pdPASS 1
#define ESP_OK 0
#define ESP_ERR_NO_MEM -10
#define I2C_NUM_0 0
#define I2C_CLK_SRC_DEFAULT 0
#define I2C_ADDR_BIT_LEN_7 7
#define ESP_RETURN_ON_ERROR(call,tag,msg) do {int e=(call);if(e)return e;} while(0)
int64_t esp_timer_get_time(void);
int i2c_master_transmit_receive(void*,const uint8_t*,size_t,uint8_t*,size_t,int);
int i2c_master_transmit(void*,const uint8_t*,size_t,int);
int i2c_new_master_bus(const i2c_master_bus_config_t*,void**);
int i2c_master_bus_add_device(void*,const i2c_device_config_t*,void**);
void vTaskDelay(uint32_t);
int xTaskCreate(void (*task)(void*),const char*,int,void*,int,void*);
uint32_t xTaskGetTickCount(void);
void xTaskDelayUntil(uint32_t*,uint32_t);
