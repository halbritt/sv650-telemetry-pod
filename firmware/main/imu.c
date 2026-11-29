#include "board.h"
#include "download.h"
#include "imu.h"
#include "pod_can.h"
#include "motion.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>

static const char *TAG="pod-imu";
static spi_device_handle_t imu;
static TaskHandle_t worker;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static speed_aid_t aiding;
static int64_t edge_time;
static uint32_t le32(const uint8_t *p)
{return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
void pod_imu_gnss(const uint8_t p[92],uint64_t us)
{
    static uint32_t previous_epoch;
    static float previous_speed,acceleration;
    static bool previous_ok;
    uint32_t epoch=le32(p),delta=(epoch+604800000U-previous_epoch)%604800000U;
    float speed=(int32_t)le32(p+60)*0.001f;
    bool good=(p[21]&1) && (p[20]==2 || p[20]==3 || p[20]==4) && le32(p+68)<=1000 && speed>=0;
    bool pair=good && previous_ok && delta>=20 && delta<=200;
    if(pair){
        float dt=delta*0.001f;
        float a=(speed-previous_speed)/dt;
        if(fabsf(a)>25)pair=false;
        else acceleration+=dt/(dt+0.15f)*(a-acceleration);
    }
    if(!pair)acceleration=0;
    previous_speed=speed;previous_epoch=epoch;previous_ok=good;
    portENTER_CRITICAL(&lock);
    aiding=(speed_aid_t){.valid=pair,.speed=speed,.longitudinal=acceleration,.stamp=us};
    portEXIT_CRITICAL(&lock);
}
static bool transfer(unsigned reg,bool write,uint8_t *buf,size_t n)
{
    spi_transaction_t t={.cmd=reg|(write?0:0x80),.length=n*8};
    if(write)t.tx_buffer=buf;else t.rx_buffer=buf;
    return spi_device_polling_transmit(imu,&t)==ESP_OK;
}
static bool configure(void)
{
    uint8_t v=0;
    if(!transfer(0x0f,false,&v,1) || v!=0x6c)return false;
    v=1;if(!transfer(0x12,true,&v,1))return false;
    for(int i=0;i<50;i++){
        vTaskDelay(pdMS_TO_TICKS(2));
        if(!transfer(0x12,false,&v,1))return false;
        if(!(v&1))break;
    }
    if(v&1)return false;
    // CTRL3 BDU+IF_INC, CTRL4 DRDY mask+gyro LPF1, CTRL6 LPF1 49.4 Hz,
    // CTRL8 XL LPF2 ODR/20, 833 Hz XL ±32 g, gyro ±2000 dps, pulsed gyro DRDY.
    static const uint8_t settings[][2]={{0x12,0x44},{0x13,0x0a},{0x15,0x05},{0x17,0x40},
        {0x0b,0x80},{0x10,0x76},{0x11,0x7c},{0x0d,0x02}};
    for(unsigned i=0;i<sizeof(settings)/sizeof(*settings);i++){
        v=settings[i][1];
        if(!transfer(settings[i][0],true,&v,1) || !transfer(settings[i][0],false,&v,1) || v!=settings[i][1])return false;
    }
    return true;
}
static void edge(void *unused)
{
    (void)unused;BaseType_t wake=pdFALSE;
    portENTER_CRITICAL_ISR(&lock);edge_time=esp_timer_get_time();portEXIT_CRITICAL_ISR(&lock);
    vTaskNotifyGiveFromISR(worker,&wake);if(wake)portYIELD_FROM_ISR();
}
static void diagnostic(uint16_t why,uint32_t count)
{
    pod_event_t e={.type=POD_IMU_STATUS,.flags=why,.id=count,.time_us=esp_timer_get_time()};
    pod_queue_event(&e);
}
static void acquire(void *arg)
{
    (void)arg;worker=xTaskGetCurrentTaskHandle();
    if(gpio_isr_handler_add(PIN_IMU_INT,edge,NULL)!=ESP_OK){diagnostic(1,1);vTaskDelete(NULL);return;}
    for(;;){
        if(!configure()){diagnostic(1,1);vTaskDelay(pdMS_TO_TICKS(1000));continue;}
        vTaskDelay(pdMS_TO_TICKS(80));
        ulTaskNotifyTake(pdTRUE,0);
        motion_t state={0};
        uint64_t last_good=esp_timer_get_time();
        uint32_t lost=0;
        while((uint64_t)esp_timer_get_time()-last_good<100000){
            unsigned pending=ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(10));
            portENTER_CRITICAL(&lock);int64_t ts=edge_time;speed_aid_t aid=aiding;portEXIT_CRITICAL(&lock);
            if(!pending)continue;
            if(pending>1)lost+=pending-1;
            uint8_t status=0,raw[12]={0};
            if(!transfer(0x1e,false,&status,1))break;
            if((status&3)!=3){++lost;continue;}
            if(!transfer(0x22,false,raw,12))break;
            int16_t axes[6];for(int i=0;i<6;i++)axes[i]=(int16_t)(raw[2*i]|(raw[2*i+1]<<8));
            last_good=esp_timer_get_time();motion_output_t out;
            if(!motion_sample(&state,ts,axes,pod_wheels_quiet(1000000),&aid,&out))continue;
            pod_event_t e={.type=POD_IMU,.time_us=ts,.length=16,.flags=out.flags};
            memcpy(e.data,out.axes,12);memcpy(e.data+12,&out.roll,2);memcpy(e.data+14,&out.pitch,2);
            pod_queue_event(&e);
            pod_tx_motion(&out,ts);
            if(lost){diagnostic(2,lost);lost=0;}
        }
        diagnostic(3,1);vTaskDelay(pdMS_TO_TICKS(100));
    }
}
esp_err_t pod_imu_start(void)
{
    spi_device_interface_config_t dev={.clock_speed_hz=1000000,.mode=3,.command_bits=8,.spics_io_num=PIN_IMU_CS,.queue_size=1};
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST,&dev,&imu),TAG,"LSM6DSO32 on shared SPI");
    gpio_config_t pin={.pin_bit_mask=1ULL<<PIN_IMU_INT,.mode=GPIO_MODE_INPUT,.intr_type=GPIO_INTR_POSEDGE};
    ESP_RETURN_ON_ERROR(gpio_config(&pin),TAG,"INT1 input");
    return xTaskCreate(acquire,"imu",4096,NULL,8,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
