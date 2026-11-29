#include "board.h"
#include "download.h"
#include "wheel_capture.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "freertos/task.h"

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static wheel_capture_t wheels[2];
static int64_t last_activity;
static i2c_master_dev_handle_t adc;

void pod_wheels_init_clock(void) { last_activity = esp_timer_get_time(); }

void pod_wheel_activity(unsigned index)
{
    portENTER_CRITICAL_ISR(&lock);
    last_activity = esp_timer_get_time();
    wheel_edge_at(&wheels[index], last_activity);
    portEXIT_CRITICAL_ISR(&lock);
}

bool pod_wheels_quiet(int64_t us)
{
    portENTER_CRITICAL(&lock);
    int64_t elapsed = esp_timer_get_time() - last_activity;
    portEXIT_CRITICAL(&lock);
    return elapsed >= us;
}

static bool read_supply(unsigned index, int16_t *code)
{
    // ADS1119 AIN0/1 vs AGND, gain 4, 330 SPS, single shot, internal Vref.
    const uint8_t config[] = {0x40, (uint8_t)(0x78 + (index << 5))};
    const uint8_t start = 0x08, status = 0x24, data = 0x10, read_config = 0x20;
    uint8_t result[2], reg;
    // Drain any unread conversion before starting, including after a bus fault.
    if (i2c_master_transmit_receive(adc, &data, 1, result, 2, 8) != ESP_OK ||
        i2c_master_transmit(adc, config, 2, 8) != ESP_OK ||
        i2c_master_transmit(adc, &start, 1, 8) != ESP_OK)
        return false;
    vTaskDelay(pdMS_TO_TICKS(5));
    if (i2c_master_transmit_receive(adc, &status, 1, &reg, 1, 8) != ESP_OK || !(reg & 0x80) ||
        i2c_master_transmit_receive(adc, &read_config, 1, &reg, 1, 8) != ESP_OK || reg != config[1] ||
        i2c_master_transmit_receive(adc, &data, 1, result, 2, 8) != ESP_OK)
        return false;
    *code = (int16_t)((result[0] << 8) | result[1]);
    return true;
}

static void monitor_task(void *arg)
{
    (void)arg;
    for (;;) {
        for (unsigned i=0; i<2; i++) {
            int16_t code=0;
            int64_t started=esp_timer_get_time();
            bool ok=read_supply(i,&code);
            portENTER_CRITICAL(&lock);
            int64_t now=esp_timer_get_time();
            wheel_supply_at(&wheels[i],now,ok && now-started <= 20000,code);
            portEXIT_CRITICAL(&lock);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void sample_task(void *arg)
{
    (void)arg;
    TickType_t last=xTaskGetTickCount();
    for (;;) {
        pod_event_t sample[2];
        portENTER_CRITICAL(&lock);
        uint64_t now=esp_timer_get_time();
        for (unsigned i=0; i<2; i++)
            sample[i]=wheel_sample(&wheels[i],i,now);
        portEXIT_CRITICAL(&lock);
        pod_queue_event(&sample[0]);
        pod_queue_event(&sample[1]);
        if (xTaskGetTickCount()-last >= pdMS_TO_TICKS(10))
            last=xTaskGetTickCount();
        xTaskDelayUntil(&last,pdMS_TO_TICKS(10));
    }
}

esp_err_t pod_wheel_tasks_start(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t cfg = {.i2c_port=I2C_NUM_0, .sda_io_num=PIN_DIAG_SDA,
        .scl_io_num=PIN_DIAG_SCL, .clk_source=I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt=7};
    i2c_device_config_t device = {.dev_addr_length=I2C_ADDR_BIT_LEN_7,
        .device_address=0x44, .scl_speed_hz=100000};
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&cfg,&bus),"wheels","I2C bus");
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus,&device,&adc),"wheels","U29");
    if (xTaskCreate(monitor_task,"wheel-supply",3072,NULL,4,NULL)!=pdPASS)
        return ESP_ERR_NO_MEM;
    return xTaskCreate(sample_task,"wheel-sample",3072,NULL,6,NULL)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
