#include "ota_internal.h"
#include "download.h"
#include "bootloader_random.h"
#include "esp_check.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "psa/crypto.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char *TAG="pod-ota";
static mbedtls_svc_key_id_t auth_key;
static atomic_bool keyed,radio_ready,recorder_ready,valid;
static _Atomic(const esp_partition_t *) pending;
static esp_err_t provision(void)
{
    nvs_handle_t store;
    ESP_RETURN_ON_ERROR(nvs_open("update",NVS_READWRITE,&store),TAG,"open update credential");
    uint8_t secret[32];size_t size=sizeof(secret);
    esp_err_t e=nvs_get_blob(store,"auth",secret,&size);
    if(e==ESP_ERR_NVS_NOT_FOUND){
        bootloader_random_enable();esp_fill_random(secret,sizeof(secret));bootloader_random_disable();
        e=nvs_set_blob(store,"auth",secret,sizeof(secret));
        if(e==ESP_OK)e=nvs_commit(store);
        if(e==ESP_OK){
            char hex[65];
            for(unsigned i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",secret[i]);
            ESP_LOGI(TAG,"Factory UART only. Retain this pod's BLE update key: %s",hex);
            explicit_bzero(hex,sizeof(hex));
        }
    }else if(e==ESP_OK && size!=sizeof(secret))e=ESP_ERR_INVALID_SIZE;
    nvs_close(store);
    if(e==ESP_OK){
        psa_key_attributes_t attr=PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attr,PSA_KEY_TYPE_HMAC);
        psa_set_key_usage_flags(&attr,PSA_KEY_USAGE_VERIFY_MESSAGE);
        psa_set_key_algorithm(&attr,PSA_ALG_HMAC(PSA_ALG_SHA_256));
        if(psa_crypto_init()!=PSA_SUCCESS || psa_import_key(&attr,secret,sizeof(secret),&auth_key)!=PSA_SUCCESS)e=ESP_FAIL;
        psa_reset_key_attributes(&attr);
    }
    explicit_bzero(secret,sizeof(secret));
    atomic_store(&keyed,e==ESP_OK);
    return e;
}
bool pod_ota_authorized(const uint8_t *msg,size_t n,const uint8_t tag[32])
{
    return atomic_load(&keyed) && psa_mac_verify(auth_key,PSA_ALG_HMAC(PSA_ALG_SHA_256),msg,n,tag,32)==PSA_SUCCESS;
}
bool pod_ota_running_valid(void){return atomic_load(&valid);}
bool pod_ota_allowed(void)
{
    return pod_ota_running_valid() && atomic_load(&keyed) && atomic_load(&recorder_ready) && pod_parked() && pod_media_ok();
}
void pod_ota_radio_ready(bool ready){atomic_store(&radio_ready,ready);}
void pod_ota_recorder_ready(bool ready){atomic_store(&recorder_ready,ready);}
static void check_startup(void *arg)
{
    (void)arg;
    const esp_partition_t *run=esp_ota_get_running_partition();
    esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;
    esp_err_t e=esp_ota_get_state_partition(run,&state);
    bool trial=e==ESP_OK && state==ESP_OTA_IMG_PENDING_VERIFY;
    for(unsigned i=0;!trial || i<300;i++){
        if(atomic_load(&radio_ready) && atomic_load(&recorder_ready) && atomic_load(&keyed) && pod_media_ok()){
            // Factory UART installation may start with blank OTA selection sectors.
            if(e==ESP_ERR_NOT_FOUND && esp_ota_get_boot_partition()==run)e=esp_ota_set_boot_partition(run);
            if(e==ESP_OK && esp_ota_get_boot_partition()==run){
                e=esp_ota_mark_app_valid_cancel_rollback();
                if(e==ESP_OK && esp_ota_get_state_partition(run,&state)==ESP_OK && state==ESP_OTA_IMG_VALID){
                    atomic_store(&valid,true);break;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if(!pod_ota_running_valid()){
        if(esp_ota_get_state_partition(run,&state)==ESP_OK && state==ESP_OTA_IMG_PENDING_VERIFY){
            esp_err_t rollback=esp_ota_mark_app_invalid_rollback_and_reboot();
            ESP_LOGE(TAG,"Trial image failed startup; rollback returned %s",esp_err_to_name(rollback));
        }else ESP_LOGW(TAG,"Updater waiting for a healthy card, radio and recorder at startup");
    }
    vTaskDelete(NULL);
}
esp_err_t pod_ota_init(void)
{
    esp_err_t e=nvs_flash_init();
    if(e==ESP_OK)e=provision();
    if(xTaskCreate(check_startup,"ota-boot",4096,NULL,4,NULL)!=pdPASS)return ESP_ERR_NO_MEM;
    return e;
}
bool pod_ota_apply_pending(void){return atomic_load(&pending)!=NULL;}
bool pod_ota_request_boot(const esp_partition_t *slot)
{
    const esp_partition_t *empty=NULL;
    return slot && pod_ota_allowed() && atomic_compare_exchange_strong(&pending,&empty,slot);
}
void pod_ota_apply_closed(void)
{
    const esp_partition_t *slot=atomic_load(&pending);
    if(!slot)return;
    if(pod_ota_allowed()){
        esp_err_t e=esp_ota_set_boot_partition(slot);
        if(e==ESP_OK)esp_restart();
        ESP_LOGE(TAG,"Selecting verified application: %s",esp_err_to_name(e));
    }
    atomic_store(&pending,NULL);
}
