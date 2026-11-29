#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef int BaseType_t;
typedef int esp_err_t;
typedef int uart_port_t;
typedef void *QueueHandle_t;
typedef struct {int baud_rate,data_bits,parity,stop_bits,flow_ctrl,source_clk;} uart_config_t;
typedef struct {uint64_t pin_bit_mask; int mode,intr_type;} gpio_config_t;
enum { UART_NUM_1=1, UART_DATA_8_BITS=8, UART_PARITY_DISABLE=0, UART_STOP_BITS_1=1,
       UART_HW_FLOWCTRL_DISABLE=0, UART_SCLK_DEFAULT=0, UART_PIN_NO_CHANGE=-1,
       GPIO_MODE_INPUT=1, GPIO_INTR_POSEDGE=1, pdPASS=1, ESP_OK=0, ESP_ERR_NO_MEM=-2 };
#define pdMS_TO_TICKS(n) (n)
#define ESP_RETURN_ON_ERROR(expr,tag,fmt) do { (void)(tag); int result=(expr); if(result) return result; } while(0)
int uart_driver_install(int,int,int,int,void*,int);
int uart_param_config(int,const uart_config_t*);
int uart_set_pin(int,int,int,int,int);
int gpio_config(const gpio_config_t*);
int gpio_isr_handler_add(int,void(*)(void*),void*);
int xTaskCreate(void(*)(void*),const char*,int,void*,int,void*);
int uart_read_bytes(int,uint8_t*,size_t,int);
int uart_write_bytes(int,const void*,size_t);
int64_t esp_timer_get_time(void);
void vTaskDelay(int);
