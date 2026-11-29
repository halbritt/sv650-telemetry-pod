#include "rc_ble.h"
#include "ota.h"
#include "racechrono.h"
#include <stdatomic.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

enum { CAN=0, FILTER, GPS, TIME };
static const char *TAG="racechrono";
static const ble_uuid16_t service_uuid=BLE_UUID16_INIT(0x1ff8);
static uint16_t handles[4],conn=BLE_HS_CONN_HANDLE_NONE;
static uint8_t own_address,can_packet[20],can_size;
static bool subscribed[4];
static rc_filter_t filter;
static QueueHandle_t can_queue;
static atomic_bool capture_can;
static atomic_uint dropped;
static struct ble_npl_callout timer;
static portMUX_TYPE gps_lock=portMUX_INITIALIZER_UNLOCKED;
static rc_clock_t gps_clock;
typedef struct {uint8_t main[20],time[3]; int64_t stamp; uint32_t seq; bool valid;} gps_t;
static gps_t latest;
static uint32_t last_main;
static uint8_t last_time[3];
static bool time_sent;
static uint64_t notify_failures;
static uint32_t fixes_queued, skipped_fix_updates;
static int64_t filter_start;

void pod_rc_gps(const uint8_t payload[92])
{
    gps_t next={.stamp=esp_timer_get_time()};
    next.valid=rc_gps(payload,&gps_clock,next.main,next.time);
    portENTER_CRITICAL(&gps_lock);
    next.seq=latest.seq+1;
    latest=next;
    portEXIT_CRITICAL(&gps_lock);
}
void pod_rc_can(const pod_event_t *e)
{
    if(atomic_load(&capture_can) && xQueueSend(can_queue,e,0)!=pdTRUE)atomic_fetch_add(&dropped,1);
}
void pod_rc_can_isr(const pod_event_t *e,BaseType_t *wake)
{
    if(atomic_load(&capture_can) && !(e->flags&2) && e->length &&
       xQueueSendFromISR(can_queue,e,wake)!=pdTRUE) atomic_fetch_add(&dropped,1);
}
static gps_t snapshot(void)
{
    portENTER_CRITICAL(&gps_lock);
    gps_t value=latest;
    portEXIT_CRITICAL(&gps_lock);
    if(esp_timer_get_time()-value.stamp>1000000)value.valid=false;
    return value;
}
static int access_cb(uint16_t c,uint16_t h,struct ble_gatt_access_ctxt *ctxt,void *arg)
{
    (void)c; (void)h;
    uintptr_t which=(uintptr_t)arg;
    if(which==FILTER){
        if(ctxt->op!=BLE_GATT_ACCESS_OP_WRITE_CHR)return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
        uint8_t cmd[7];size_t n=OS_MBUF_PKTLEN(ctxt->om);
        if(n>sizeof(cmd) || os_mbuf_copydata(ctxt->om,0,n,cmd))return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if(!rc_configure(&filter,cmd,n))return BLE_ATT_ERR_UNLIKELY;
        filter_start=esp_timer_get_time();
        return 0;
    }
    if(ctxt->op!=BLE_GATT_ACCESS_OP_READ_CHR)return BLE_ATT_ERR_READ_NOT_PERMITTED;
    if(which==CAN)return os_mbuf_append(ctxt->om,can_packet,can_size)?BLE_ATT_ERR_INSUFFICIENT_RES:0;
    gps_t g=snapshot();
    if(!g.valid)return BLE_ATT_ERR_UNLIKELY;
    return os_mbuf_append(ctxt->om,which==GPS?g.main:g.time,which==GPS?20:3)?BLE_ATT_ERR_INSUFFICIENT_RES:0;
}
#define READ_NOTIFY (BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY)
static const struct ble_gatt_chr_def chars[]={
    {.uuid=BLE_UUID16_DECLARE(1),.access_cb=access_cb,.arg=(void*)CAN,.flags=READ_NOTIFY,.val_handle=&handles[CAN]},
    {.uuid=BLE_UUID16_DECLARE(2),.access_cb=access_cb,.arg=(void*)FILTER,.flags=BLE_GATT_CHR_F_WRITE,.val_handle=&handles[FILTER]},
    {.uuid=BLE_UUID16_DECLARE(3),.access_cb=access_cb,.arg=(void*)GPS,.flags=READ_NOTIFY,.val_handle=&handles[GPS]},
    {.uuid=BLE_UUID16_DECLARE(4),.access_cb=access_cb,.arg=(void*)TIME,.flags=READ_NOTIFY,.val_handle=&handles[TIME]}, {0}};
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&service_uuid.u,.characteristics=chars},{0}};
static bool notify(unsigned which,const uint8_t *data,size_t n)
{
    struct os_mbuf *m=ble_hs_mbuf_from_flat(data,n);
    if(m && ble_gatts_notify_custom(conn,handles[which],m)==0)return true;
    ++notify_failures; return false;
}
static void pump(struct ble_npl_event *event)
{
    (void)event;
    pod_ota_poll();
    if(conn!=BLE_HS_CONN_HANDLE_NONE){
        gps_t g=snapshot();
        if(g.valid){
            if(subscribed[TIME] && (!time_sent || memcmp(g.time,last_time,3)) && notify(TIME,g.time,3)){
                memcpy(last_time,g.time,3);time_sent=true;
            }
            if(subscribed[GPS] && g.seq!=last_main && notify(GPS,g.main,20)){
                if(last_main)skipped_fix_updates+=g.seq-last_main-1;
                last_main=g.seq;++fixes_queued;
            }
        }
        pod_event_t e;
        for(int i=0;i<32 && xQueueReceive(can_queue,&e,0)==pdTRUE;++i){
            if(!subscribed[CAN] || e.time_us<(uint64_t)filter_start)continue;
            rc_rule_t *r=rc_due(&filter,e.id,e.time_us);
            if(!r)continue;
            uint8_t packet[20];size_t n=rc_can(e.id,e.data,e.length,packet);
            if(n && notify(CAN,packet,n)){
                r->last=e.time_us;r->sent=true;
                memcpy(can_packet,packet,n);can_size=n;
            }
        }
    }
    if(conn!=BLE_HS_CONN_HANDLE_NONE && ble_npl_callout_reset(&timer,ble_npl_time_ms_to_ticks32(5)))
        ESP_LOGE(TAG,"BLE notification timer stopped");
}
static void reset_link(void)
{
    pod_ota_link_reset();
    atomic_store(&capture_can,false);conn=BLE_HS_CONN_HANDLE_NONE;
    memset(subscribed,0,sizeof(subscribed));memset(&filter,0,sizeof(filter));
    xQueueReset(can_queue);last_main=0;time_sent=false;can_size=0;
}
static void advertise(void);
static int gap(struct ble_gap_event *e,void *arg)
{
    (void)arg;
    switch(e->type){
    case BLE_GAP_EVENT_CONNECT:
        if(e->connect.status){advertise();break;}
        reset_link();conn=e->connect.conn_handle;
        // Request 7.5–15 ms connection intervals; the phone makes the final decision.
        {
            struct ble_gap_upd_params p={.itvl_min=6,.itvl_max=12,.latency=0,.supervision_timeout=200};
            int rc=ble_gap_update_params(conn,&p);
            if(rc)ESP_LOGW(TAG,"Connection interval request %d",rc);
        }
        pump(NULL);break;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG,"Disconnect: %u queued CAN frames lost, %llu unsuccessful notification attempts",
                 (unsigned)atomic_exchange(&dropped,0),(unsigned long long)notify_failures);
        ESP_LOGI(TAG,"GPS updates queued %u, superseded updates %u",(unsigned)fixes_queued,(unsigned)skipped_fix_updates);
        fixes_queued=0;skipped_fix_updates=0;notify_failures=0;reset_link();advertise();break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        for(unsigned i=0;i<4;i++)if(e->subscribe.attr_handle==handles[i]){
            subscribed[i]=e->subscribe.cur_notify;
            if(i==CAN)atomic_store(&capture_can,subscribed[i]);
            if(i==TIME)time_sent=false;
            if(i==GPS)last_main=0;
        }
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:advertise();break;
    default:break;
    }
    return 0;
}
static void advertise(void)
{
    struct ble_hs_adv_fields f={0};
    const char *name="SV650 Telemetry";
    f.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    f.uuids16=&service_uuid;f.num_uuids16=1;f.uuids16_is_complete=1;
    f.name=(uint8_t*)name;f.name_len=strlen(name);f.name_is_complete=1;
    int rc=ble_gap_adv_set_fields(&f);
    struct ble_gap_adv_params p={.conn_mode=BLE_GAP_CONN_MODE_UND,.disc_mode=BLE_GAP_DISC_MODE_GEN};
    if(!rc)rc=ble_gap_adv_start(own_address,NULL,BLE_HS_FOREVER,&p,gap,NULL);
    if(rc)ESP_LOGE(TAG,"Advertising failed: %d",rc);
    else pod_ota_radio_ready(true);
}
static void sync_host(void)
{
    int rc=ble_hs_id_infer_auto(0,&own_address);
    if(rc){ESP_LOGE(TAG,"No BLE address: %d",rc);return;}
    advertise();
}
static void reset_host(int reason){ESP_LOGW(TAG,"BLE reset %d",reason);pod_ota_radio_ready(false);reset_link();}
static void run_host(void *arg){(void)arg;nimble_port_run();nimble_port_freertos_deinit();}
esp_err_t pod_rc_start(void)
{
    esp_err_t err=nvs_flash_init();
    if(err!=ESP_OK)return err;
    can_queue=xQueueCreate(96,sizeof(pod_event_t));
    if(!can_queue)return ESP_ERR_NO_MEM;
    err=nimble_port_init();
    if(err!=ESP_OK)return err;
    ble_svc_gap_init();ble_svc_gatt_init();
    int rc=ble_svc_gap_device_name_set("SV650 Telemetry");
    if(!rc)rc=ble_gatts_count_cfg(services);
    if(!rc)rc=ble_gatts_add_svcs(services);
    if(!rc)rc=pod_ota_register();
    if(!rc)rc=ble_npl_callout_init(&timer,nimble_port_get_dflt_eventq(),pump,NULL);
    if(rc){ESP_LOGE(TAG,"BLE setup %d",rc);return ESP_FAIL;}
    ble_hs_cfg.sync_cb=sync_host;ble_hs_cfg.reset_cb=reset_host;
    nimble_port_freertos_init(run_host);
    return ESP_OK;
}
