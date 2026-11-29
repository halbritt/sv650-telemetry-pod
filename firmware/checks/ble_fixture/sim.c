#include "rc_ble.h"
#include "sdk.h"
#include <stdio.h>
#include <stdlib.h>
struct cfg ble_hs_cfg;
static int64_t now;
static const struct ble_gatt_chr_def *chars;
static struct ble_npl_callout *timer;
static int (*event_cb)(struct ble_gap_event*,void*);
static struct os_mbuf mb;
static unsigned sent[5],advertisements,queued,head;
static uint8_t last[5][20];
static unsigned rpm_count,lean_count;
static uint16_t active=31;
static pod_event_t queue[96];
int64_t esp_timer_get_time(void){return now;}
void *xQueueCreate(size_t slots,size_t item){assert(slots==96 && item==sizeof(queue[0]));return queue;}
int xQueueSendFromISR(void *q,const void *p,int*w){assert(q==queue);if(queued==96)return 0;
 queue[(head+queued++)%96]=*(const pod_event_t*)p;*w=1;return 1;}
int xQueueReceive(void *q,void*out,int w){assert(q==queue && !w);if(!queued)return 0;
 *(pod_event_t*)out=queue[head];head=(head+1)%96;queued--;return 1;}
void xQueueReset(void*q){assert(q==queue);head=queued=0;}
int os_mbuf_copydata(const struct os_mbuf*m,size_t off,size_t n,void*out){assert(n+off<=m->len);memcpy(out,m->bytes+off,n);return 0;}
int os_mbuf_append(struct os_mbuf*m,const void*p,size_t n){assert(m->len+n<=64);memcpy(m->bytes+m->len,p,n);m->len+=n;return 0;}
struct os_mbuf *ble_hs_mbuf_from_flat(const void*p,size_t n){mb.len=0;os_mbuf_append(&mb,p,n);return &mb;}
int ble_gatts_notify_custom(uint16_t c,uint16_t h,struct os_mbuf*m){assert(c==active && h>=1 && h<=4 && m->len<=20);
 assert(m->len==(h==1?12:h==3?20:3));sent[h]++;
 if(h==1){
    unsigned id=m->bytes[0]|(m->bytes[1]<<8);
    if(id==0x201){assert(m->bytes[4]==0x50 && m->bytes[5]==0x14);rpm_count++;}
    else{assert(id==0x301 && m->bytes[8]==0xac && m->bytes[9]==0x0d);lean_count++;}
 }
 memcpy(last[h],m->bytes,m->len);return 0;}
int ble_npl_callout_init(struct ble_npl_callout*c,void*q,void(*fn)(struct ble_npl_event*),void*arg){(void)q;(void)arg;c->fn=fn;timer=c;return 0;}
int ble_npl_callout_reset(struct ble_npl_callout*c,int ticks){assert(c==timer && ticks==5);return 0;}
int ble_npl_time_ms_to_ticks32(int n){return n;}
int ble_gap_update_params(uint16_t c,const struct ble_gap_upd_params*p){assert(c==active && p->itvl_max==12);return 0;}
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields*f){assert(f->num_uuids16==1 && f->uuids16->value==0x1ff8 && f->name_len==15);return 0;}
int ble_gap_adv_start(int a,void*b,int t,const struct ble_gap_adv_params*p,int(*fn)(struct ble_gap_event*,void*),void*z){
 (void)a;(void)b;(void)t;(void)p;(void)z;event_cb=fn;advertisements++;return 0;}
int ble_hs_id_infer_auto(int a,uint8_t*out){(void)a;*out=0;return 0;}
int nvs_flash_init(void){return 0;}int nimble_port_init(void){return 0;}
void ble_svc_gap_init(void){}void ble_svc_gatt_init(void){}
int ble_svc_gap_device_name_set(const char*s){return strcmp(s,"SV650 Telemetry");}
int ble_gatts_count_cfg(const struct ble_gatt_svc_def*s){assert(((const ble_uuid16_t*)s[0].uuid)->value==0x1ff8 && !s[1].type);return 0;}
int ble_gatts_add_svcs(const struct ble_gatt_svc_def*s){chars=s[0].characteristics;
 for(unsigned i=0;i<4;i++){assert(((const ble_uuid16_t*)chars[i].uuid)->value==i+1);
 assert(chars[i].flags==(i==1?BLE_GATT_CHR_F_WRITE:BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY));*chars[i].val_handle=i+1;}
 assert(!chars[4].uuid);return 0;}
void *nimble_port_get_dflt_eventq(void){return NULL;}
void nimble_port_run(void){}void nimble_port_freertos_deinit(void){}
void nimble_port_freertos_init(void(*entry)(void*)){assert(entry && ble_hs_cfg.sync_cb);ble_hs_cfg.sync_cb();}
int pod_ota_register(void){return 0;}
void pod_ota_poll(void){}
void pod_ota_link_reset(void){}
void pod_ota_radio_ready(bool ready){(void)ready;}
static void connect(void){struct ble_gap_event e={.type=BLE_GAP_EVENT_CONNECT,.connect={.conn_handle=active}};event_cb(&e,NULL);}
static void subscribe(unsigned ch){struct ble_gap_event e={.type=BLE_GAP_EVENT_SUBSCRIBE,.subscribe={.attr_handle=ch,.cur_notify=true}};event_cb(&e,NULL);}
static int access(unsigned ch,int op,struct os_mbuf*m){struct ble_gatt_access_ctxt c={.op=op,.om=m};
 return chars[ch-1].access_cb(active,ch,&c,chars[ch-1].arg);}
int main(void){
 assert(pod_rc_start()==0 && advertisements==1);connect();subscribe(1);subscribe(3);subscribe(4);
 struct os_mbuf cmd={.len=7,.bytes={2,0,20,0,0,2,1}};assert(access(2,BLE_GATT_ACCESS_OP_WRITE_CHR,&cmd)==0);
 cmd.bytes[2]=40;cmd.bytes[5]=3;assert(!access(2,BLE_GATT_ACCESS_OP_WRITE_CHR,&cmd));
 uint8_t p[92]={0};p[4]=0xe8;p[5]=7;p[6]=6;p[7]=1;p[11]=7;p[20]=3;p[21]=1;p[23]=12;
 int wake=0;
 for(unsigned i=0;i<1000;i++){
     now=i*5000;if(i%8==0){p[10]=i/200;int32_t ns=(i%200)*5000000;memcpy(p+16,&ns,4);pod_rc_gps(p);}
     pod_event_t rpm={.id=0x201,.time_us=now,.type=POD_CAN,.length=8,.data={0x50,0x14}};
     pod_rc_can_isr(&rpm,&wake);rpm.id=0x202;pod_rc_can_isr(&rpm,&wake);
     pod_event_t lean={.id=0x301,.time_us=now,.type=POD_CAN_LOCAL,.length=8,.data={0x88,0x13,0,0,0xac,0x0d,0,0}};
     if(i%2==0)pod_rc_can(&lean);
     timer->fn(NULL);
 }
 assert(wake && sent[1]==375 && rpm_count==250 && lean_count==125 && sent[3]==125 && sent[4]==1);
 struct os_mbuf read={0};assert(!access(3,BLE_GATT_ACCESS_OP_READ_CHR,&read)&&read.len==20 && !memcmp(read.bytes,last[3],20));
 read.len=0;assert(!access(4,BLE_GATT_ACCESS_OP_READ_CHR,&read)&&read.len==3 && !memcmp(read.bytes,last[4],3));
 now+=1000001;read.len=0;assert(access(3,BLE_GATT_ACCESS_OP_READ_CHR,&read)!=0);
 struct ble_gap_event end={.type=BLE_GAP_EVENT_DISCONNECT};event_cb(&end,NULL);assert(advertisements==2);
 active=77;connect();subscribe(1);pod_event_t rpm={.id=513,.type=POD_CAN,.length=8,.time_us=now};pod_rc_can_isr(&rpm,&wake);timer->fn(NULL);assert(sent[1]==375 && rpm_count==250 && lean_count==125);
 puts("{\"simulated_link_s\":5,\"gps_notifications\":125,\"filtered_rpm_notifications\":250,\"lean_notifications\":125,\"hour_notifications\":1,\"stale_and_reconnect_checks\":true}");
}

int xQueueSend(void*q,const void*p,int t){assert(!t);int w=0;return xQueueSendFromISR(q,p,&w);}
