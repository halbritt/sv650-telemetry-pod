#include "ota_internal.h"
#include "esp_app_desc.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "psa/crypto.h"
#include <string.h>

// 419a000N-85d5-4dcd-aade-0b58f7918cf0, N=0 service, 1 control, 2 state, 3 identity.
#define UPDATE_UUID(n) BLE_UUID128_INIT(0xf0,0x8c,0x91,0xf7,0x58,0x0b,0xde,0xaa,0xcd,0x4d,0xd5,0x85,n,0,0x9a,0x41)
static const ble_uuid128_t service=UPDATE_UUID(0),cmd=UPDATE_UUID(1),info=UPDATE_UUID(2),identity=UPDATE_UUID(3);
enum {IDLE,MANIFEST,RECEIVING,VERIFIED};
enum {HELLO=1,HEADER,BEGIN,DATA,FINISH,APPLY,CANCEL};
static struct {
    uint8_t phase,nonce[16],manifest[68]; // LE length, SHA-256, HMAC-SHA256
    size_t filled;
    uint32_t written,expected;
    int64_t last;
    esp_ota_handle_t handle;
    const esp_partition_t *slot;
    psa_hash_operation_t hash;
} rx;
static uint32_t le32(const uint8_t *p)
{
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
void pod_ota_link_reset(void)
{
    if(rx.handle)esp_ota_abort(rx.handle);
    psa_hash_abort(&rx.hash);
    memset(&rx,0,sizeof(rx));
}
void pod_ota_poll(void)
{
    if(rx.phase && (!pod_ota_allowed() || esp_timer_get_time()-rx.last>30000000))pod_ota_link_reset();
}
static bool begin(void)
{
    if(rx.phase!=MANIFEST || rx.filled!=sizeof(rx.manifest))return false;
    static const uint8_t domain[]="SV650-BLE-OTA-v1";
    uint8_t msg[sizeof(domain)-1+16+36];
    memcpy(msg,domain,sizeof(domain)-1);
    memcpy(msg+sizeof(domain)-1,rx.nonce,16);
    memcpy(msg+sizeof(domain)-1+16,rx.manifest,36);
    if(!pod_ota_authorized(msg,sizeof(msg),rx.manifest+36))return false;
    rx.slot=esp_ota_get_next_update_partition(NULL);rx.expected=le32(rx.manifest);
    if(!rx.slot || rx.slot==esp_ota_get_running_partition() || rx.expected<288 || rx.expected>rx.slot->size)return false;
    if(psa_hash_setup(&rx.hash,PSA_ALG_SHA_256)!=PSA_SUCCESS)return false;
    if(esp_ota_begin(rx.slot,OTA_WITH_SEQUENTIAL_WRITES,&rx.handle)!=ESP_OK)return false;
    rx.phase=RECEIVING;return true;
}
static bool command(const uint8_t *p,size_t n)
{
    uint8_t op=*p++;--n;
    if(op==CANCEL && n==0){pod_ota_link_reset();return true;}
    if(!pod_ota_allowed() || pod_ota_apply_pending())return false;
    rx.last=esp_timer_get_time();
    switch(op){
    case HELLO:
        if(n)return false;
        pod_ota_link_reset();esp_fill_random(rx.nonce,sizeof(rx.nonce));
        rx.phase=MANIFEST;rx.last=esp_timer_get_time();return true;
    case HEADER:
        if(rx.phase!=MANIFEST || !n || n>sizeof(rx.manifest)-rx.filled)return false;
        memcpy(rx.manifest+rx.filled,p,n);rx.filled+=n;return true;
    case BEGIN:return !n && begin();
    case DATA:
        if(rx.phase!=RECEIVING || n<=4 || le32(p)!=rx.written || n-4>rx.expected-rx.written)return false;
        if(esp_ota_write(rx.handle,p+4,n-4)!=ESP_OK || psa_hash_update(&rx.hash,p+4,n-4)!=PSA_SUCCESS)return false;
        rx.written+=n-4;return true;
    case FINISH:{
        if(n || rx.phase!=RECEIVING || rx.written!=rx.expected ||
           psa_hash_verify(&rx.hash,rx.manifest+4,32)!=PSA_SUCCESS)return false;
        esp_err_t e=esp_ota_end(rx.handle);rx.handle=0;
        esp_app_desc_t desc;
        if(e!=ESP_OK || esp_ota_get_partition_description(rx.slot,&desc)!=ESP_OK ||
           strncmp(desc.project_name,esp_app_get_description()->project_name,sizeof(desc.project_name)))return false;
        rx.phase=VERIFIED;return true;
    }
    case APPLY:
        if(n || rx.phase!=VERIFIED || !pod_ota_request_boot(rx.slot))return false;
        pod_ota_link_reset();return true;
    default:return false;
    }
}
static int access(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctx,void *arg)
{
    (void)conn;(void)attr;
    uintptr_t which=(uintptr_t)arg;
    pod_ota_poll();
    if(which==1 && ctx->op==BLE_GATT_ACCESS_OP_WRITE_CHR){
        uint8_t p[253];size_t n=OS_MBUF_PKTLEN(ctx->om);
        if(!n || n>sizeof(p) || os_mbuf_copydata(ctx->om,0,n,p))return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if(command(p,n))return 0;
        pod_ota_link_reset();return BLE_ATT_ERR_UNLIKELY;
    }
    if(ctx->op!=BLE_GATT_ACCESS_OP_READ_CHR)return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    if(which==3){
        const esp_app_desc_t *desc=esp_app_get_description();
        return os_mbuf_append(ctx->om,desc->app_elf_sha256,32)?BLE_ATT_ERR_INSUFFICIENT_RES:0;
    }
    if(which!=2)return BLE_ATT_ERR_READ_NOT_PERMITTED;
    uint8_t state[20]={1,rx.phase,pod_ota_running_valid(),pod_ota_allowed()};
    memcpy(state+4,rx.nonce,16);
    return os_mbuf_append(ctx->om,state,sizeof(state))?BLE_ATT_ERR_INSUFFICIENT_RES:0;
}
static const struct ble_gatt_chr_def chars[]={
    {.uuid=&cmd.u,.access_cb=access,.arg=(void*)1,.flags=BLE_GATT_CHR_F_WRITE},
    {.uuid=&info.u,.access_cb=access,.arg=(void*)2,.flags=BLE_GATT_CHR_F_READ},
    {.uuid=&identity.u,.access_cb=access,.arg=(void*)3,.flags=BLE_GATT_CHR_F_READ},{0}};
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&service.u,.characteristics=chars},{0}};
int pod_ota_register(void)
{
    int rc=ble_gatts_count_cfg(services);
    return rc?rc:ble_gatts_add_svcs(services);
}
