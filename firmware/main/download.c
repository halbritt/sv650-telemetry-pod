#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "bootloader_random.h"
#include "download.h"
#include "download_http.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "pod-download";
static atomic_bool snapshot;

bool pod_parked(void) { return pod_wheels_quiet(30000000); }
bool pod_snapshot_requested(void) { return atomic_exchange(&snapshot, false); }

static void associated(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base; (void)id; (void)data;
    atomic_store(&snapshot, true);
}

bool pod_can_read(void) { return pod_parked() && pod_media_ok(); }

static esp_err_t start_server(httpd_handle_t *server)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.stack_size = 8192;
    cfg.max_open_sockets = 2;
    cfg.send_wait_timeout = 2;
    cfg.recv_wait_timeout = 2;
    ESP_RETURN_ON_ERROR(httpd_start(server, &cfg), TAG, "HTTP start");
    const httpd_uri_t index = {.uri="/", .method=HTTP_GET, .handler=pod_list_logs};
    const httpd_uri_t get = {.uri="/logs/*", .method=HTTP_GET, .handler=pod_get_log};
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(*server, &index), TAG, "log index");
    return httpd_register_uri_handler(*server, &get);
}

static void radio_task(void *unused)
{
    (void)unused;
    httpd_handle_t server = NULL;
    bool radio = false;
    for (;;) {
        if (pod_can_read() && !radio) {
            esp_err_t err = esp_wifi_start();
            radio = err == ESP_OK;
            if (radio) err = start_server(&server);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Parked download disabled: %s", esp_err_to_name(err));
                if (server) httpd_stop(server);
                if (radio) esp_wifi_stop();
                break;
            }
        } else if (!pod_can_read() && radio) {
            esp_err_t err = esp_wifi_stop();
            if (err != ESP_OK) ESP_LOGE(TAG, "Radio stop: %s", esp_err_to_name(err));
            httpd_stop(server);
            server = NULL;
            if (err != ESP_OK) break;
            radio = false;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskDelete(NULL);
}

static esp_err_t read_key(char *key, size_t capacity, bool *created)
{
    *created = false;
    nvs_handle_t store;
    ESP_RETURN_ON_ERROR(nvs_open("parked", NVS_READWRITE, &store), TAG, "key storage");
    size_t size = capacity;
    esp_err_t err = nvs_get_str(store, "key", key, &size);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        uint8_t noise[12];
        bootloader_random_enable();
        esp_fill_random(noise, sizeof(noise));
        bootloader_random_disable();
        for (size_t i = 0; i < sizeof(noise); i++) snprintf(key + 2*i, capacity - 2*i, "%02x", noise[i]);
        err = nvs_set_str(store, "key", key);
        if (err == ESP_OK) err = nvs_commit(store);
        *created = err == ESP_OK;
    }
    nvs_close(store);
    if (err == ESP_OK && strlen(key) != 24) return ESP_ERR_INVALID_STATE;
    return err;
}

esp_err_t pod_download_init(void)
{
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "NVS");
    wifi_config_t config = {0};
    char *key = (char *) config.ap.password;
    bool created;
    ESP_RETURN_ON_ERROR(read_key(key, sizeof(config.ap.password), &created), TAG, "read pairing key");
    uint8_t mac[6];
    ESP_RETURN_ON_ERROR(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP), TAG, "AP address");
    snprintf((char *)config.ap.ssid, sizeof(config.ap.ssid), "SV650-%02X%02X%02X", mac[3], mac[4], mac[5]);
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    config.ap.max_connection = 1;
    config.ap.channel = 1;
    if (created) ESP_LOGI(TAG, "Internal UART provisioning: SSID %s key %s", config.ap.ssid, key);
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "network interface");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    if (!esp_netif_create_default_wifi_ap()) return ESP_ERR_NO_MEM;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "Wi-Fi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "RAM configuration");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "AP mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &config), TAG, "AP configuration");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, associated, NULL), TAG, "association");

    return xTaskCreate(radio_task, "parked", 4096, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
