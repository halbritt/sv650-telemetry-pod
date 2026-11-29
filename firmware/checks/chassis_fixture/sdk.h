#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef int esp_err_t,BaseType_t,portMUX_TYPE;
typedef void *QueueHandle_t,*TaskHandle_t,*spi_device_handle_t,*twai_node_handle_t;
enum {pdFALSE=0,pdTRUE=1,pdPASS=1,ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NO_MEM=-2,
 portMUX_INITIALIZER_UNLOCKED=0,GPIO_MODE_INPUT=1,GPIO_INTR_POSEDGE=1,SPI2_HOST=2,TWAI_ERROR_BUS_OFF=4};
#define pdMS_TO_TICKS(x) (x)
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
#define portENTER_CRITICAL_ISR(x) ((void)(x))
#define portEXIT_CRITICAL_ISR(x) ((void)(x))
#define portYIELD_FROM_ISR() ((void)0)
#define ESP_RETURN_ON_ERROR(e,tag,...) do{(void)(tag);int result=(e);if(result)return result;}while(0)
static inline void hostlog(const char *tag,const char *fmt,...){(void)tag;(void)fmt;}
#define ESP_LOGW hostlog
typedef struct {int clock_speed_hz,mode,command_bits,spics_io_num,queue_size;} spi_device_interface_config_t;
typedef struct {unsigned cmd,length;void *rx_buffer;const void *tx_buffer;} spi_transaction_t;
typedef struct {uint64_t pin_bit_mask;int mode,intr_type;} gpio_config_t;
typedef struct {struct {unsigned id,dlc;}header;uint8_t *buffer;size_t buffer_len;} twai_frame_t;
typedef struct {bool is_tx_success;const twai_frame_t *done_tx_frame;} twai_tx_done_event_data_t;
typedef struct {int state;} twai_node_status_t;
int spi_bus_add_device(int,const spi_device_interface_config_t*,spi_device_handle_t*);
int spi_device_polling_transmit(spi_device_handle_t,spi_transaction_t*);
int gpio_config(const gpio_config_t*),gpio_get_level(int),gpio_isr_handler_add(int,void(*)(void*),void*);
int xTaskCreate(void(*)(void*),const char*,int,void*,int,TaskHandle_t*);
void vTaskDelay(int),vTaskDelete(TaskHandle_t),vTaskNotifyGiveFromISR(TaskHandle_t,int*);
unsigned ulTaskNotifyTake(int,int);
TaskHandle_t xTaskGetCurrentTaskHandle(void);
QueueHandle_t xQueueCreate(unsigned,unsigned);
int xQueueSend(QueueHandle_t,const void*,int),xQueueReceive(QueueHandle_t,void*,int);
int64_t esp_timer_get_time(void);
int twai_node_transmit(twai_node_handle_t,const twai_frame_t*,int),twai_node_transmit_wait_all_done(twai_node_handle_t,int);
int twai_node_get_info(twai_node_handle_t,twai_node_status_t*,void*);
int twai_node_recover(twai_node_handle_t);
