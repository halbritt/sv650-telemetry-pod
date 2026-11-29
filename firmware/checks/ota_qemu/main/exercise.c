// ESP-IDF OTA, flash, crypto, selection sectors and bootloader are real target code.
// The fixture replaces the radio transport and supplies motion, power and recorder state.
#include "ota_ble.c"
#include "esp_image_format.h"
#include "nimble/nimble_port_freertos.h"
#include "esp_system.h"
#include "nvs.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(cond) do{if(!(cond)){printf("FIXTURE FAILED line %d %s\n",__LINE__,#cond);abort();}}while(0)
static bool parked=true,media=true;
bool pod_parked(void){return parked;}
bool pod_media_ok(void){return media;}
static nvs_handle_t stages;
static uint8_t buf[253];
static os_membuf_t backing[OS_MEMPOOL_SIZE(4,384)];
static struct os_mempool mem;
static struct os_mbuf_pool pool;
static bool write_gatt(const uint8_t *data,size_t n)
{
    struct os_mbuf *mb=os_mbuf_get_pkthdr(&pool,0);CHECK(mb && !os_mbuf_append(mb,data,n));
    struct ble_gatt_access_ctxt ctx={.op=BLE_GATT_ACCESS_OP_WRITE_CHR,.om=mb};
    int rc=chars[0].access_cb(1,1,&ctx,chars[0].arg);
    os_mbuf_free_chain(mb);return rc==0;
}
static void read_gatt(unsigned which,uint8_t *out,unsigned n)
{
    struct os_mbuf *mb=os_mbuf_get_pkthdr(&pool,0);CHECK(mb);
    struct ble_gatt_access_ctxt ctx={.op=BLE_GATT_ACCESS_OP_READ_CHR,.om=mb};
    CHECK(!chars[which].access_cb(1,which+1,&ctx,chars[which].arg));
    CHECK(OS_MBUF_PKTLEN(mb)==n && !os_mbuf_copydata(mb,0,n,out));os_mbuf_free_chain(mb);
}
static bool packet(uint8_t op){return write_gatt(&op,1);}
static void stage(unsigned value)
{ESP_ERROR_CHECK(nvs_set_u32(stages,"stage",value));ESP_ERROR_CHECK(nvs_commit(stages));}
static void manifest(const esp_partition_t *p,uint32_t size,uint8_t hdr[68])
{
    memcpy(hdr,&size,4);
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    CHECK(psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS);
    uint8_t block[1024];
    for(uint32_t at=0;at<size;){
        size_t n=size-at<sizeof(block)?size-at:sizeof(block);
        ESP_ERROR_CHECK(esp_partition_read(p,at,block,n));
        CHECK(psa_hash_update(&hash,block,n)==PSA_SUCCESS);at+=n;
    }
    size_t bytes=0;
    CHECK(psa_hash_finish(&hash,hdr+4,32,&bytes)==PSA_SUCCESS && bytes==32);
    uint8_t key[32];size_t n=32;nvs_handle_t keys;
    ESP_ERROR_CHECK(nvs_open("update",NVS_READONLY,&keys));ESP_ERROR_CHECK(nvs_get_blob(keys,"auth",key,&n));nvs_close(keys);
    psa_key_attributes_t attr=PSA_KEY_ATTRIBUTES_INIT;mbedtls_svc_key_id_t id;
    psa_set_key_type(&attr,PSA_KEY_TYPE_HMAC);psa_set_key_usage_flags(&attr,PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attr,PSA_ALG_HMAC(PSA_ALG_SHA_256));
    CHECK(psa_import_key(&attr,key,32,&id)==PSA_SUCCESS);
    uint8_t msg[68];memcpy(msg,"SV650-BLE-OTA-v1",16);uint8_t state[20];read_gatt(1,state,20);CHECK(state[0]==1 && state[1]==1 && state[2]==1 && state[3]==1);memcpy(msg+16,state+4,16);memcpy(msg+32,hdr,36);
    CHECK(psa_mac_compute(id,PSA_ALG_HMAC(PSA_ALG_SHA_256),msg,sizeof(msg),hdr+36,32,&bytes)==PSA_SUCCESS && bytes==32);
    CHECK(psa_destroy_key(id)==PSA_SUCCESS);
}
static void send_header(const uint8_t *hdr)
{
    for(unsigned at=0;at<68;at+=17){
        uint8_t part[18]={HEADER};memcpy(part+1,hdr+at,17);CHECK(write_gatt(part,sizeof(part)));
    }
}
static void start(const esp_partition_t *p,unsigned size)
{
    uint8_t hdr[68];CHECK(packet(HELLO));manifest(p,size,hdr);send_header(hdr);CHECK(packet(BEGIN));
}
static bool send_data(const esp_partition_t *p,uint32_t at,unsigned n,bool corrupt)
{
    buf[0]=DATA;memcpy(buf+1,&at,4);ESP_ERROR_CHECK(esp_partition_read(p,at,buf+5,n));
    if(corrupt)buf[5+n-1]^=1;
    return write_gatt(buf,n+5);
}
static unsigned image_size(const esp_partition_t *p)
{
    uint32_t n;ESP_ERROR_CHECK(esp_partition_read(p,p->size-4,&n,4));CHECK(n>=288 && n<p->size-4);return n;
}
static void send_all(const esp_partition_t *p,unsigned size,bool corrupt)
{
    for(unsigned at=0;at<size;){
        unsigned n=size-at<248?size-at:248;CHECK(send_data(p,at,n,corrupt && at+n==size));at+=n;
        if(!(at%8192))vTaskDelay(1);
    }
}
void app_main(void)
{
    const esp_partition_t *run=esp_ota_get_running_partition();
    npl_freertos_funcs_init();
    CHECK(!os_mempool_init(&mem,4,384,backing,"ota-test"));CHECK(!os_mbuf_pool_init(&pool,&mem,384,4));
    ESP_ERROR_CHECK(pod_ota_init());ESP_ERROR_CHECK(nvs_open("exercise",NVS_READWRITE,&stages));
    uint32_t step=0;esp_err_t rc=nvs_get_u32(stages,"stage",&step);CHECK(rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND);
    printf("FIXTURE boot stage %lu running %s\n",(unsigned long)step,run->label);fflush(stdout);
    if(step==2 && run->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_1){
        stage(3); // Leave the trial without a healthy recorder, as on a failed first start.
        pod_ota_radio_ready(true);return;
    }
    pod_ota_radio_ready(true);pod_ota_recorder_ready(true);
    for(unsigned i=0;i<100 && !pod_ota_running_valid();i++)vTaskDelay(pdMS_TO_TICKS(100));
    CHECK(pod_ota_running_valid());
    uint8_t identity_read[32];read_gatt(2,identity_read,32);CHECK(!memcmp(identity_read,esp_app_get_description()->app_elf_sha256,32));
    if(step==4){
        CHECK(run->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_1);
        printf("FIXTURE confirmed healthy trial in ota_1\n");
        const esp_partition_t *payload=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,0x80,"payload");
        CHECK(payload);unsigned n=image_size(payload);start(payload,n);send_all(payload,n,false);
        CHECK(packet(FINISH));CHECK(packet(APPLY));CHECK(pod_ota_apply_pending());
        stage(5);printf("FIXTURE activating production binary %u bytes\n",n);fflush(stdout);
        pod_ota_apply_closed();CHECK(false);
    }
    if(step==5){
        CHECK(run->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_1);
        esp_ota_img_states_t state;
        const esp_partition_t *failed=esp_ota_get_last_invalid_partition();CHECK(failed && failed!=run);
        ESP_ERROR_CHECK(esp_ota_get_state_partition(failed,&state));
        CHECK(state==ESP_OTA_IMG_ABORTED || state==ESP_OTA_IMG_INVALID);
        printf("FIXTURE PASS production image rolled back; previous validated slot booted\n");fflush(stdout);return;
    }
    CHECK(run->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_0);
    const esp_partition_t *replica=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,0x81,"replica");CHECK(replica);
    unsigned size=image_size(replica);
    if(step==0){
        uint8_t hdr[68];CHECK(packet(HELLO));manifest(replica,size,hdr);hdr[67]^=1;send_header(hdr);
        CHECK(!packet(BEGIN) && !rx.handle);pod_ota_link_reset();
        CHECK(packet(HELLO));hdr[67]^=1;send_header(hdr);CHECK(!packet(BEGIN));pod_ota_link_reset();
        start(replica,size);CHECK(!send_data(replica,1,128,false));pod_ota_link_reset();
        start(replica,size);CHECK(send_data(replica,0,128,false));CHECK(!packet(FINISH));pod_ota_link_reset();
        start(replica,size);parked=false;pod_ota_poll();CHECK(!rx.handle);parked=true;
        start(replica,size);media=false;pod_ota_poll();CHECK(!rx.handle);media=true;
        start(replica,size);rx.last-=31000000;pod_ota_poll();CHECK(!rx.handle);
        start(replica,size);send_all(replica,size,true);CHECK(!packet(FINISH));pod_ota_link_reset();
        CHECK(esp_ota_get_boot_partition()==run);
        printf("FIXTURE rejected bad key, replay, shifted offset, truncation, motion, loss of medium, timeout and bad digest\n");
        start(replica,size);CHECK(send_data(replica,0,248,false));CHECK(esp_ota_get_boot_partition()==run);
        stage(1);printf("FIXTURE resetting during incomplete transfer\n");fflush(stdout);esp_restart();
    }
    CHECK(step==1 || step==3);
    start(replica,size);send_all(replica,size,false);CHECK(packet(FINISH) && esp_ota_get_boot_partition()==run);
    CHECK(packet(APPLY) && pod_ota_apply_pending());stage(step+1);
    printf("FIXTURE activating test image after stage %lu\n",(unsigned long)step);fflush(stdout);
    pod_ota_apply_closed();
}
