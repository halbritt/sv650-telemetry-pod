#include <dirent.h>
#include <errno.h>
#include <stdatomic.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "board.h"
#include "ota.h"
#include "pod_can.h"
#include "download.h"
#include "rc_ble.h"
#include "log_writer.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

static const char *TAG = "pod-log";
static atomic_bool media_interrupted, card_indexed;
static pod_writer_t writer;
static int log_fd = -1;
static uint32_t next_number;
// Only numbers below this threshold were closed or found at mount. It advances
// monotonically and never exposes the currently open file to an HTTP reader.
static atomic_uint closed_before;
bool pod_log_visible(unsigned number) { return number < atomic_load(&closed_before); }

static void interrupted(void *ctx) { (void)ctx; atomic_store(&media_interrupted, true); }

static bool pins_ok(void)
{
    return gpio_get_level(PIN_POWER_FAIL) && !gpio_get_level(PIN_SD_CD);
}
static bool available(void *ctx) { (void)ctx; return !atomic_load(&media_interrupted) && pins_ok(); }
bool pod_media_ok(void) { return atomic_load(&card_indexed) && available(NULL); }
static bool append(void *ctx, const uint8_t *data, size_t n)
{
    (void)ctx;
    return write(log_fd, data, n) == (ssize_t)n;
}
static bool sync_log(void *ctx) { (void)ctx; return fsync(log_fd) == 0; }

// A removed card must never receive FAT metadata cached for another card. On a rail
// or detect edge discard the in-RAM mount by restarting after the inputs settle.
static void wait_for_stable_inputs(void)
{
    unsigned stable = 0;
    while (stable < 20) {
        vTaskDelay(pdMS_TO_TICKS(50));
        stable = pins_ok() ? stable + 1 : 0;
    }
}
static void wait_after_error(const char *reason)
{
    pod_ota_recorder_ready(false);
    pod_recording_enable(false);
    ESP_LOGE(TAG, "%s (errno %d). Recording stopped", reason, errno);
    while (available(NULL)) vTaskDelay(pdMS_TO_TICKS(100));
    wait_for_stable_inputs();
    esp_restart();
}
static bool scan_log_names(void)
{
    DIR *dir = opendir("/sd");
    if (!dir) return false;
    struct dirent *entry;
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry) break;
        int number = pod_log_number(entry->d_name);
        if (number >= 0 && (unsigned)number >= next_number) next_number = (unsigned)number + 1;
    }
    bool ok = errno == 0;
    return closedir(dir) == 0 && ok;
}
static bool new_log(pod_io_t io)
{
    char name[32];
    while (next_number <= 9999999 && available(NULL)) {
        uint32_t number = next_number++;
        snprintf(name,sizeof(name),"/sd/L%07" PRIu32 ".BIN",number);
        log_fd=open(name,O_WRONLY|O_CREAT|O_EXCL,0666);
        if (log_fd<0) { if (errno==EEXIST) continue; return false; }
        uint64_t session=((uint64_t)esp_random()<<32)|esp_random();
        uint64_t now=esp_timer_get_time();
        pod_writer_begin(&writer,io,session,now);
        pod_event_t start={.type=POD_START,.id=number,.time_us=now};
        ESP_LOGI(TAG,"Recording %s",name);
        return pod_writer_add(&writer,&start) && pod_writer_tick(&writer,now,true);
    }
    return false;
}
void app_main(void)
{
    esp_err_t update=pod_ota_init();
    if(update!=ESP_OK)ESP_LOGE(TAG,"Field update initialization: %s",esp_err_to_name(update));
    gpio_config_t detect={.pin_bit_mask=(1ULL<<PIN_POWER_FAIL)|(1ULL<<PIN_SD_CD),.mode=GPIO_MODE_INPUT};
    ESP_ERROR_CHECK(gpio_config(&detect));
    // A missing card prevents recording, but the phone can still receive live telemetry.
    while (!gpio_get_level(PIN_POWER_FAIL)) vTaskDelay(pdMS_TO_TICKS(50));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_set_intr_type(PIN_POWER_FAIL,GPIO_INTR_NEGEDGE));
    ESP_ERROR_CHECK(gpio_set_intr_type(PIN_SD_CD,GPIO_INTR_POSEDGE));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_POWER_FAIL,interrupted,NULL));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_SD_CD,interrupted,NULL));
    QueueHandle_t q=xQueueCreate(1024,sizeof(pod_event_t));
    if (!q || pod_sources_start(q)!=ESP_OK) wait_after_error("Source initialization failed");
    esp_err_t wireless = pod_download_init();
    if (wireless != ESP_OK) ESP_LOGE(TAG, "Wireless unavailable: %s", esp_err_to_name(wireless));
    esp_err_t ble=pod_rc_start();
    if (ble!=ESP_OK) ESP_LOGE(TAG,"RaceChrono unavailable: %s",esp_err_to_name(ble));
    wait_for_stable_inputs();
    if (!available(NULL)) wait_after_error("Supply or card unavailable");
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    host.max_freq_khz=10000;
    sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width=4; slot.clk=PIN_SD_CLK; slot.cmd=PIN_SD_CMD;
    slot.d0=PIN_SD_D0; slot.d1=PIN_SD_D1; slot.d2=PIN_SD_D2; slot.d3=PIN_SD_D3;
    esp_vfs_fat_sdmmc_mount_config_t mount={.format_if_mount_failed=false,.max_files=5};
    sdmmc_card_t *card=NULL;
    esp_err_t err=esp_vfs_fat_sdmmc_mount("/sd",&host,&slot,&mount,&card);
    if (err!=ESP_OK) { ESP_LOGE(TAG,"Card mount: %s",esp_err_to_name(err)); wait_after_error("Mount failed"); }
    pod_load_travel_cal();
    if (!scan_log_names()) wait_after_error("Cannot enumerate log files");
    pod_io_t io={.available=available,.write=append,.sync=sync_log};
    atomic_store(&closed_before, next_number);
    atomic_store(&card_indexed,true);
    if (!new_log(io)) wait_after_error("Cannot start a fresh file");
    pod_recording_enable(true);
    pod_ota_recorder_ready(true);
    for (;;) {
        pod_event_t event;
        if (xQueueReceive(q,&event,pdMS_TO_TICKS(25))==pdTRUE && !pod_writer_add(&writer,&event))
            wait_after_error("Card unavailable or write incomplete");
        uint64_t now=esp_timer_get_time();
        uint32_t lost=pod_take_drop_count();
        if (lost) {
            pod_event_t gap={.type=POD_LOST,.time_us=now,.id=lost};
            if (!pod_writer_add(&writer,&gap)) wait_after_error("Cannot record queue loss");
        }
        if (!pod_writer_tick(&writer,now,false)) wait_after_error("Card unavailable or sync incomplete");
        // Keep files comfortably below FAT32's per-file size limit on long recordings.
        if (writer.page.seq >= 131072 || pod_snapshot_requested() || pod_ota_apply_pending()) {
            if (!pod_writer_tick(&writer,now,true) || !available(NULL) || close(log_fd)!=0)
                wait_after_error("Segment rollover failed");
            atomic_store(&closed_before, next_number);
            pod_ota_apply_closed();
            if (!new_log(io)) wait_after_error("Cannot start next segment");
        }
    }
}
