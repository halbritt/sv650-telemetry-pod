#include "board.h"
#include "rc_ble.h"
#include "imu.h"
#include "pod_can.h"
#include "pod_can_driver.h"
#include "download.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "esp_timer.h"
#include "esp_check.h"
#include "freertos/task.h"
#include <string.h>
#include <stdatomic.h>

static const char *TAG = "pod-input";
static QueueHandle_t events;
static atomic_bool recording;
void pod_recording_enable(bool enabled) { atomic_store(&recording,enabled); }
static portMUX_TYPE count_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t dropped;
static spi_device_handle_t adc;

uint32_t pod_take_drop_count(void)
{
    portENTER_CRITICAL(&count_lock);
    uint32_t result = dropped;
    dropped = 0;
    portEXIT_CRITICAL(&count_lock);
    return result;
}

void pod_queue_event(const pod_event_t *event)
{
    if (atomic_load(&recording) && xQueueSend(events, event, 0) != pdTRUE) {
        portENTER_CRITICAL(&count_lock);
        ++dropped;
        portEXIT_CRITICAL(&count_lock);
    }
}

static bool can_rx(twai_node_handle_t node, const twai_rx_done_event_data_t *info, void *ctx)
{
    (void)info;
    (void)ctx;
    pod_event_t e = {.type=POD_CAN, .time_us=(uint64_t)esp_timer_get_time()};
    twai_frame_t frame = {.buffer=e.data, .buffer_len=8};
    BaseType_t wake = pdFALSE;
    if (twai_node_receive_from_isr(node, &frame) != ESP_OK) {
        portENTER_CRITICAL_ISR(&count_lock);
        ++dropped;
        portEXIT_CRITICAL_ISR(&count_lock);
        return false;
    }
    e.id = frame.header.id;
    e.flags = (frame.header.ide ? 1U : 0) | (frame.header.rtr ? 2U : 0) |
              ((frame.header.dlc & 15U) << 8);
    e.length = frame.header.rtr ? 0 : (frame.header.dlc > 8 ? 8 : frame.header.dlc);
    pod_rc_can_isr(&e,&wake);
    if (atomic_load(&recording) && xQueueSendFromISR(events, &e, &wake) != pdTRUE) {
        portENTER_CRITICAL_ISR(&count_lock);
        ++dropped;
        portEXIT_CRITICAL_ISR(&count_lock);
    }
    return wake == pdTRUE;
}

void pod_queue_isr_event(const pod_event_t *event)
{
    BaseType_t wake = pdFALSE;
    if (atomic_load(&recording) && xQueueSendFromISR(events, event, &wake) != pdTRUE) {
        portENTER_CRITICAL_ISR(&count_lock);
        ++dropped;
        portEXIT_CRITICAL_ISR(&count_lock);
    }
    if (wake) portYIELD_FROM_ISR();
}

static void wheel_edge(void *ctx)
{
    pod_wheel_activity((uintptr_t)ctx);
}

static void sample_task(void *unused)
{
    const TickType_t period = pdMS_TO_TICKS(5);
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        pod_event_t event = {.time_us=(uint64_t)esp_timer_get_time(), .type=POD_ANALOG, .length=16};
        for (unsigned ch = 0; ch < 8; ++ch) {
            spi_transaction_t t = {.length=24, .flags=SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA};
            t.tx_data[0] = 6 | (ch >> 2);
            t.tx_data[1] = (ch & 3) << 6;
            if (spi_device_polling_transmit(adc, &t) != ESP_OK) {
                event.flags |= (uint16_t)(1U << ch);
                continue;
            }
            event.data[2 * ch] = t.rx_data[2];
            event.data[2 * ch + 1] = t.rx_data[1] & 15;
        }
        pod_queue_event(&event);
        pod_tx_analog(&event);
        TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= period) {
            uint32_t missed = elapsed / period;
            pod_event_t gap = {.type=POD_ADC_MISSED, .id=missed, .time_us=(uint64_t)esp_timer_get_time()};
            pod_queue_event(&gap);
            start += missed * period;
        }
        xTaskDelayUntil(&start, period);
    }
}

esp_err_t pod_sources_start(QueueHandle_t queue)
{
    events = queue;
    pod_wheels_init_clock();
    gpio_config_t wheels = {.pin_bit_mask=(1ULL<<PIN_WHEEL_FRONT)|(1ULL<<PIN_WHEEL_REAR),
                            .mode=GPIO_MODE_INPUT, .intr_type=GPIO_INTR_POSEDGE};
    ESP_RETURN_ON_ERROR(gpio_config(&wheels), TAG, "wheel inputs");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(PIN_WHEEL_FRONT, wheel_edge, NULL), TAG, "front wheel");
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(PIN_WHEEL_REAR, wheel_edge, (void *)1), TAG, "rear wheel");
    ESP_RETURN_ON_ERROR(pod_wheel_tasks_start(), TAG, "wheel capture");
    // Both other peripherals share the ADC's MISO. Deselect them before clocking it.
    const gpio_num_t selects[] = {PIN_IMU_CS, PIN_TIRE_CS, PIN_ADC_CS};
    for (unsigned i = 0; i < sizeof(selects)/sizeof(selects[0]); i++) {
        ESP_RETURN_ON_ERROR(gpio_set_level(selects[i], 1), TAG, "chip select level");
        ESP_RETURN_ON_ERROR(gpio_set_direction(selects[i], GPIO_MODE_OUTPUT), TAG, "chip select direction");
    }
    spi_bus_config_t bus = {.mosi_io_num=PIN_SPI_MOSI, .miso_io_num=PIN_SPI_MISO,
                            .sclk_io_num=PIN_SPI_CLK, .quadwp_io_num=-1, .quadhd_io_num=-1,
                            .data4_io_num=-1, .data5_io_num=-1, .data6_io_num=-1, .data7_io_num=-1};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED), TAG, "SPI bus");
    spi_device_interface_config_t device = {.clock_speed_hz=250000, .mode=0, .spics_io_num=PIN_ADC_CS,
                                             .queue_size=1};
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &device, &adc), TAG, "MCP3208");
    twai_onchip_node_config_t cfg = {
        .io_cfg={.tx=PIN_CAN_TX, .rx=PIN_CAN_RX, .quanta_clk_out=-1, .bus_off_indicator=-1},
        .bit_timing={.bitrate=500000}, .tx_queue_depth=1, .fail_retry_cnt=0
    };
    twai_node_handle_t node;
    ESP_RETURN_ON_ERROR(twai_new_node_onchip(&cfg, &node), TAG, "CAN1");
    twai_event_callbacks_t cb = {.on_rx_done=can_rx,.on_tx_done=pod_tx_done};
    ESP_RETURN_ON_ERROR(twai_node_register_event_callbacks(node, &cb, NULL), TAG, "CAN1 callbacks");
    ESP_RETURN_ON_ERROR(twai_node_enable(node), TAG, "CAN1 receive");
    ESP_RETURN_ON_ERROR(pod_tx_init(node),TAG,"CAN1 transmitter");
    ESP_RETURN_ON_ERROR(pod_imu_start(),TAG,"IMU driver");
    ESP_RETURN_ON_ERROR(pod_tire_start(),TAG,"tire CAN receiver");
    ESP_RETURN_ON_ERROR(pod_gnss_start(), TAG, "GNSS UART/PPS");
    return xTaskCreate(sample_task, "analog", 4096, NULL, 7, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
