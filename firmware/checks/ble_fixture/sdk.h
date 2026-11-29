#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
typedef int esp_err_t,BaseType_t,portMUX_TYPE;
typedef void *QueueHandle_t;
enum {ESP_OK=0,ESP_FAIL=-1,ESP_ERR_NO_MEM=24,pdTRUE=1,portMUX_INITIALIZER_UNLOCKED=0};
#define portENTER_CRITICAL(m) ((void)m)
#define portEXIT_CRITICAL(m) ((void)m)
static inline void fixture_log(const char *tag,const char *fmt,...) {(void)tag;(void)fmt;}
#define ESP_LOGI fixture_log
#define ESP_LOGE fixture_log
#define ESP_LOGW fixture_log
int64_t esp_timer_get_time(void);
void *xQueueCreate(size_t slots,size_t item);
int xQueueSend(void *q,const void *p,int timeout);
int xQueueSendFromISR(void *q,const void *data,int *wake);
int xQueueReceive(void *q,void *out,int wait);
void xQueueReset(void *q);
typedef struct {uint8_t type;} ble_uuid_t;
typedef struct {ble_uuid_t u;uint16_t value;} ble_uuid16_t;
#define BLE_UUID16_INIT(v) {{16},v}
#define BLE_UUID16_DECLARE(v) (&((const ble_uuid16_t)BLE_UUID16_INIT(v)).u)
enum {BLE_HS_CONN_HANDLE_NONE=65535,BLE_GATT_CHR_F_READ=2,BLE_GATT_CHR_F_WRITE=8,
 BLE_GATT_CHR_F_NOTIFY=16,BLE_GATT_ACCESS_OP_READ_CHR=1,BLE_GATT_ACCESS_OP_WRITE_CHR=2,
 BLE_ATT_ERR_WRITE_NOT_PERMITTED=3,BLE_ATT_ERR_READ_NOT_PERMITTED=2,BLE_ATT_ERR_UNLIKELY=14,
 BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN=13,BLE_ATT_ERR_INSUFFICIENT_RES=17,BLE_GATT_SVC_TYPE_PRIMARY=1,
 BLE_GAP_EVENT_CONNECT=1,BLE_GAP_EVENT_DISCONNECT,BLE_GAP_EVENT_SUBSCRIBE,BLE_GAP_EVENT_ADV_COMPLETE,
 BLE_HS_ADV_F_DISC_GEN=2,BLE_HS_ADV_F_BREDR_UNSUP=4,BLE_GAP_CONN_MODE_UND=2,BLE_GAP_DISC_MODE_GEN=2,
 BLE_HS_FOREVER=-1};
struct os_mbuf {uint8_t bytes[64];size_t len;};
#define OS_MBUF_PKTLEN(m) ((m)->len)
struct ble_gatt_access_ctxt {int op;struct os_mbuf *om;};
struct ble_gatt_chr_def {const ble_uuid_t *uuid;int(*access_cb)(uint16_t,uint16_t,struct ble_gatt_access_ctxt*,void*);
 void *arg;int flags;uint16_t *val_handle;};
struct ble_gatt_svc_def {int type;const ble_uuid_t *uuid;const struct ble_gatt_chr_def *characteristics;};
struct ble_gap_event {int type;struct{int status;uint16_t conn_handle;}connect;
 struct{uint16_t attr_handle;bool cur_notify;}subscribe;};
struct ble_gap_upd_params {unsigned itvl_min,itvl_max,latency,supervision_timeout;};
struct ble_hs_adv_fields {int flags;const ble_uuid16_t *uuids16;unsigned num_uuids16,uuids16_is_complete;
 uint8_t *name;unsigned name_len,name_is_complete;};
struct ble_gap_adv_params {int conn_mode,disc_mode;};
struct ble_npl_event;
struct ble_npl_callout {void(*fn)(struct ble_npl_event*);};
struct ble_npl_event {int dummy;};
extern struct cfg {void(*sync_cb)(void);void(*reset_cb)(int);} ble_hs_cfg;
int os_mbuf_copydata(const struct os_mbuf*,size_t,size_t,void*);
int os_mbuf_append(struct os_mbuf*,const void*,size_t);
struct os_mbuf *ble_hs_mbuf_from_flat(const void*,size_t);
int ble_gatts_notify_custom(uint16_t,uint16_t,struct os_mbuf*);
int ble_npl_callout_init(struct ble_npl_callout*,void*,void(*)(struct ble_npl_event*),void*);
int ble_npl_callout_reset(struct ble_npl_callout*,int);
int ble_npl_time_ms_to_ticks32(int);
int ble_gap_update_params(uint16_t,const struct ble_gap_upd_params*);
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields*);
int ble_gap_adv_start(int,void*,int,const struct ble_gap_adv_params*,int(*)(struct ble_gap_event*,void*),void*);
int ble_hs_id_infer_auto(int,uint8_t*);
int nvs_flash_init(void);
int nimble_port_init(void);
void ble_svc_gap_init(void);
void ble_svc_gatt_init(void);
int ble_svc_gap_device_name_set(const char*);
int ble_gatts_count_cfg(const struct ble_gatt_svc_def*);
int ble_gatts_add_svcs(const struct ble_gatt_svc_def*);
void *nimble_port_get_dflt_eventq(void);
void nimble_port_freertos_init(void(*)(void*));
void nimble_port_freertos_deinit(void);
void nimble_port_run(void);
