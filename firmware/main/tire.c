#include "board.h"
#include "tire_controller.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/task.h"

static spi_device_handle_t controller;
static bool exchange(const uint8_t *tx,uint8_t *rx,size_t n)
{
    if(spi_device_acquire_bus(controller,portMAX_DELAY)!=ESP_OK)return false;
    spi_transaction_t t={.length=n*8,.tx_buffer=tx,.rx_buffer=rx};
    esp_err_t status=spi_device_polling_transmit(controller,&t);
    esp_rom_delay_us(2); // MCP2518FD SDO high impedance, two periods at 1 MHz.
    spi_device_release_bus(controller);
    return status==ESP_OK;
}
static void delay_us(unsigned us){vTaskDelay(pdMS_TO_TICKS((us+999)/1000));}
static uint64_t now_us(void){return esp_timer_get_time();}
static void wake(void *task)
{
    BaseType_t higher=pdFALSE;
    vTaskNotifyGiveFromISR((TaskHandle_t)task,&higher);
    if(higher)portYIELD_FROM_ISR();
}
static void diagnostic(tire_result_t why,unsigned detail)
{
    pod_event_t e={.time_us=now_us(),.type=POD_TIRE_STATUS,.flags=why,.id=detail};
    pod_queue_event(&e);
}
static void receiver(void *arg)
{
    (void)arg;
    const tire_bus_t bus={exchange,delay_us,now_us};
    if(gpio_isr_handler_add(PIN_TIRE_INT,wake,xTaskGetCurrentTaskHandle())!=ESP_OK){
        diagnostic(TIRE_CONFIGURATION,1);vTaskDelete(NULL);return;
    }
    for(;;){
        if(!tire_configure(&bus)){
            diagnostic(TIRE_CONFIGURATION,1);vTaskDelay(pdMS_TO_TICKS(1000));continue;
        }
        uint64_t last[8]={0},next_report=now_us()+1000000;
        for(;;){
            if(gpio_get_level(PIN_TIRE_INT))ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(2));
            tire_result_t result=TIRE_EMPTY;
            for(unsigned i=0;i<8;i++){
                pod_event_t e;
                result=tire_next(&bus,&e);
                if(result==TIRE_INVALID){diagnostic(result,1);continue;}
                if(result!=TIRE_FRAME)break;
                last[(e.id>=0x350?4:0)+(e.id&3)]=e.time_us;pod_queue_event(&e);
            }
            if(result>TIRE_INVALID){diagnostic(result,1);break;}
            uint64_t now=now_us();
            if(now>=next_report){
                unsigned missing=tire_missing_groups(last,now);
                if(missing)diagnostic(TIRE_MISSING,missing);
                next_report=now+1000000;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
esp_err_t pod_tire_start(void)
{
    spi_device_interface_config_t config={.clock_speed_hz=1000000,.mode=0,.spics_io_num=PIN_TIRE_CS,
        .queue_size=1,.cs_ena_pretrans=1,.cs_ena_posttrans=1};
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST,&config,&controller),"pod-tire","CAN2 SPI");
    gpio_config_t pin={.pin_bit_mask=1ULL<<PIN_TIRE_INT,.mode=GPIO_MODE_INPUT,.intr_type=GPIO_INTR_NEGEDGE};
    ESP_RETURN_ON_ERROR(gpio_config(&pin),"pod-tire","CAN2 interrupt");
    return xTaskCreate(receiver,"tire-rx",4096,NULL,6,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
