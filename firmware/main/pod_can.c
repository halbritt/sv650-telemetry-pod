#include "pod_can.h"
#include "pod_can_driver.h"
#include "chassis.h"
#include "rc_ble.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>

#ifndef POD_SUSP_PATH
#define POD_SUSP_PATH "/sd/SUSP.CAL"
#endif

static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static QueueHandle_t frames;
static TaskHandle_t tx_task;
static twai_node_handle_t bus;
static pod_event_t analog;
static travel_cal_t travel;
static atomic_uint rejected,failed,expired,busoff;
static void submit(unsigned id,const uint8_t bytes[8],uint64_t us)
{
    pod_event_t frame={.type=POD_CAN_LOCAL,.id=id,.time_us=us,.length=8,.flags=8<<8};
    memcpy(frame.data,bytes,8);
    pod_queue_event(&frame);
    pod_rc_can(&frame);
    if(xQueueSend(frames,&frame,0)!=pdTRUE)atomic_fetch_add(&rejected,1);
}
void pod_load_travel_cal(void)
{
    FILE *f=fopen(POD_SUSP_PATH,"r");
    if(!f){ESP_LOGW("pod-can","Travel requires installed endpoints in SUSP.CAL");return;}
    char buf[64];size_t n=fread(buf,1,sizeof(buf)-1,f);
    bool ok=feof(f) && !ferror(f) && n>0 && !memchr(buf,0,n);fclose(f);buf[n]=0;
    travel_cal_t value;
    if(!ok || !travel_config(&value,buf)){ESP_LOGW("pod-can","SUSP.CAL needs four 0..4095 endpoint codes");return;}
    portENTER_CRITICAL(&lock);travel=value;portEXIT_CRITICAL(&lock);
}
void pod_tx_analog(const pod_event_t *a)
{
    uint8_t bytes[8];
    bool rails=gpio_get_level(PIN_SENSOR_FAULT) && gpio_get_level(PIN_POWER_FAIL);
    portENTER_CRITICAL(&lock);analog=*a;
    bool ready=false;
    if(rails)ready=travel_frame(&travel,a,bytes);
    else {analog.flags|=15;travel.have_prev=false;}
    portEXIT_CRITICAL(&lock);
    if(ready)submit(0x300,bytes,a->time_us);
}
void pod_tx_motion(const motion_output_t *m,uint64_t us)
{
    if(!gpio_get_level(PIN_POWER_FAIL))return;
    uint8_t bytes[8];
    static const unsigned ids[]={0x174,0x178,0x17c};
    for(int i=0;i<3;i++){mm_frame(m,ids[i],bytes);submit(ids[i],bytes,us);}
    portENTER_CRITICAL(&lock);pod_event_t a=analog;portEXIT_CRITICAL(&lock);
    // Analog and IMU timestamps mark their acquisition instants, and either can arrive first.
    uint64_t age=us>a.time_us?us-a.time_us:a.time_us-us;
    if(age<=15000 && gpio_get_level(PIN_SENSOR_FAULT) && brake_frame(&a,m,bytes))submit(0x301,bytes,us);
}
void pod_tx_navigation(const uint8_t p[92],uint64_t us)
{
    uint8_t bytes[8];if(gpio_get_level(PIN_POWER_FAIL) && nav_frame(p,bytes))submit(0x302,bytes,us);
}
bool pod_tx_done(twai_node_handle_t node,const twai_tx_done_event_data_t *ev,void *ctx)
{
    (void)node;(void)ctx;BaseType_t wake=pdFALSE;
    if(!ev->is_tx_success)atomic_fetch_add(&failed,1);
    if(tx_task)vTaskNotifyGiveFromISR(tx_task,&wake);
    return wake==pdTRUE;
}
static void recover(void)
{
    twai_node_status_t s;
    if(twai_node_get_info(bus,&s,NULL)==ESP_OK && s.state==TWAI_ERROR_BUS_OFF &&
       twai_node_recover(bus)==ESP_OK)atomic_fetch_add(&busoff,1);
}
static void counts(void)
{
    const unsigned n[]={atomic_exchange(&rejected,0),atomic_exchange(&failed,0),
                        atomic_exchange(&expired,0),atomic_exchange(&busoff,0)};
    for(int i=0;i<4;i++)if(n[i]){
        pod_event_t e={.type=POD_CAN_STATUS,.flags=i+1,.id=n[i],.time_us=esp_timer_get_time()};
        pod_queue_event(&e);
        ESP_LOGW("pod-can","TX diagnostic %d count %u",i+1,n[i]);
    }
}
static void send_task(void *arg)
{
    (void)arg;tx_task=xTaskGetCurrentTaskHandle();uint64_t next=0;
    pod_event_t e;
    for(;;){
        bool have=xQueueReceive(frames,&e,pdMS_TO_TICKS(100))==pdTRUE;
        uint64_t now=esp_timer_get_time();if(now>=next){counts();recover();next=now+1000000;}
        if(!have)continue;
        if(!gpio_get_level(PIN_POWER_FAIL) || now-e.time_us>20000){atomic_fetch_add(&expired,1);continue;}
        twai_frame_t tx={.header={.id=e.id,.dlc=8},.buffer=e.data,.buffer_len=8};
        if(twai_node_transmit(bus,&tx,0)!=ESP_OK){atomic_fetch_add(&failed,1);continue;}
        // The native driver borrows tx and its buffer until completion. Never reuse on timeout.
        while(!ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(100))){
            recover();counts();
            if(twai_node_transmit_wait_all_done(bus,0)==ESP_OK){
                // A bus-off recovery can discard an in-flight frame. Driver-confirmed
                // idle releases its borrowed buffer even if the callback never ran.
                if(!ulTaskNotifyTake(pdTRUE,0))atomic_fetch_add(&failed,1);
                break;
            }
        }
    }
}
esp_err_t pod_tx_init(twai_node_handle_t node)
{
    bus=node;frames=xQueueCreate(48,sizeof(pod_event_t));
    if(!frames)return ESP_ERR_NO_MEM;
    gpio_config_t pins={.mode=GPIO_MODE_INPUT,.pin_bit_mask=1ULL<<PIN_SENSOR_FAULT};
    esp_err_t err=gpio_config(&pins);if(err!=ESP_OK)return err;
    return xTaskCreate(send_task,"can-tx",4096,NULL,7,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
