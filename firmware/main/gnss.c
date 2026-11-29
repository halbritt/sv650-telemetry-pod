#include "board.h"
#include "ubx.h"
#include "imu.h"
#include "pod_can.h"
#include "rc_ble.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "freertos/task.h"

static const char *TAG = "pod-gnss";
static const uart_port_t port = UART_NUM_1;
enum { CFG_ACCEPTED=1, CFG_REJECTED, STREAM_TIMEOUT, EPOCH_DELTA, BAD_FRAME, UART_ERROR, BAD_EPOCH };
typedef struct {
    int64_t last_pvt;
    uint32_t previous;
    unsigned irregular;
    bool have_epoch, acknowledged;
} receiver_t;
static void status(unsigned code, uint32_t detail)
{
    pod_event_t e={.type=POD_GNSS_STATUS,.time_us=esp_timer_get_time(),.flags=code,.id=detail};
    pod_queue_event(&e);
}
static void message(void *ctx, uint8_t cls, uint8_t id, const uint8_t *p, size_t n)
{
    receiver_t *r=ctx;
    if (cls==5 && (id==0 || id==1) && n==2 && p[0]==6 && p[1]==0x8a) {
        r->acknowledged=id==1;
        status(id==1 ? CFG_ACCEPTED : CFG_REJECTED,0);
        return;
    }
    if (cls!=1 || id!=7 || n!=UBX_PVT_SIZE) return;
    pod_event_t data[3];
    int64_t now=esp_timer_get_time();
    if (!ubx_events(p,now,data)) { status(BAD_EPOCH,0); return; }
    if (r->have_epoch) {
        uint32_t delta=ubx_epoch_delta(r->previous,data[0].id);
        if (delta!=40) {
            status(EPOCH_DELTA,delta);
            if (r->irregular < 5) ++r->irregular;
        } else r->irregular=0;
    }
    pod_imu_gnss(p,now);
    pod_tx_navigation(p,now);
    pod_rc_gps(p);
    r->last_pvt=now;
    r->previous=data[0].id;
    r->have_epoch=true;
    for (unsigned i=0;i<3;++i) pod_queue_event(&data[i]);
}
static void gnss_task(void *unused)
{
    (void)unused;
    ubx_reader_t reader={0};
    receiver_t r={0};
    uint8_t command[64], bytes[256];
    size_t length=ubx_configure(command);
    int64_t next_attempt=0;
    for (;;) {
        int64_t now=esp_timer_get_time();
        if (now>=next_attempt && (!r.acknowledged || !r.have_epoch || r.irregular>=5 || now-r.last_pvt>2000000)) {
            if (next_attempt && (!r.have_epoch || now-r.last_pvt>2000000)) status(STREAM_TIMEOUT,0);
            r.acknowledged=false;
            r.irregular=0;
            if (uart_write_bytes(port,command,length)!=(int)length) status(UART_ERROR,0);
            next_attempt=now+5000000;
        }
        int count=uart_read_bytes(port,bytes,sizeof(bytes),pdMS_TO_TICKS(20));
        if (count<0) { status(UART_ERROR,0); vTaskDelay(pdMS_TO_TICKS(100)); continue; }
        for (int i=0;i<count;++i) ubx_feed(&reader,bytes[i],message,&r);
        if (reader.checksum_errors) { status(BAD_FRAME,reader.checksum_errors); reader.checksum_errors=0; }
    }
}
static void pps_edge(void *unused)
{
    (void)unused;
    static uint32_t sequence;
    pod_event_t e={.type=POD_GNSS_PPS,.id=++sequence,.time_us=esp_timer_get_time()};
    pod_queue_isr_event(&e);
}
esp_err_t pod_gnss_start(void)
{
    uart_config_t cfg={.baud_rate=38400,.data_bits=UART_DATA_8_BITS,.parity=UART_PARITY_DISABLE,
        .stop_bits=UART_STOP_BITS_1,.flow_ctrl=UART_HW_FLOWCTRL_DISABLE,.source_clk=UART_SCLK_DEFAULT};
    ESP_RETURN_ON_ERROR(uart_driver_install(port,4096,0,0,NULL,0),TAG,"UART driver");
    ESP_RETURN_ON_ERROR(uart_param_config(port,&cfg),TAG,"38400 8N1");
    ESP_RETURN_ON_ERROR(uart_set_pin(port,PIN_GNSS_TX,PIN_GNSS_RX,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE),TAG,"UART pins");
    gpio_config_t pps={.pin_bit_mask=1ULL<<PIN_GNSS_PPS,.mode=GPIO_MODE_INPUT,.intr_type=GPIO_INTR_POSEDGE};
    ESP_RETURN_ON_ERROR(gpio_config(&pps),TAG,"PPS input");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(PIN_GNSS_PPS,pps_edge,NULL),TAG,"PPS interrupt");
    return xTaskCreate(gnss_task,"gnss",4096,NULL,6,NULL)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
